package llvm

import (
	"fmt"
	"sort"
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/ir/identity"
)

// An arraySnapshot caches one typed array's descriptor pointer, data pointer,
// rank, lock count, storage flags, and leading bounds in a private alloca. SROA
// promotes it to registers, so element stores cannot clobber it and LLVM can
// hoist and fold the checks. Identity analysis decides where it must be reloaded.
type arraySnapshot struct {
	slot   ir.SlotID
	fields []snapshotField // UDT field chain from the slot to the array.
	rank   int             // Stored bounds; at least every index rank through it.
	name   string
	// Ephemeral snapshots serve one locate whose array has no stable root
	// (class fields, ParamArrays, UDTs reached through elements or With). They
	// are filled from the evaluated reference immediately before the locate.
	ephemeral bool
}

type snapshotField struct {
	offset uint64
	index  uint32
}

type arrayAccessPlan struct {
	snapshot int
}

type snapshotRefresh struct {
	snapshot int
	full     bool // Reload the shape, not only the lock count.
}

type snapshotPoint struct {
	statement ir.StatementID
	index     int
}

func (m *module) nativeArrayElementSize(t ir.Type) int {
	if t.Scalar == ir.LongPtr {
		return int(m.target.pointerBytes())
	}
	switch t.Scalar {
	case ir.FixedString:
		return int(t.StringLength) * 2
	case ir.String, ir.Object, ir.ObjectDeclaredAs, ir.ObjectViewOf, ir.ObjectInstanceOf:
		return int(m.target.pointerBytes())
	case ir.Variant:
		return int(m.target.variantBytes())
	case ir.Record:
		return int(m.recordLayouts[t.Record].size)
	case ir.Byte:
		return 1
	case ir.Boolean, ir.Integer:
		return 2
	case ir.Long, ir.Single:
		return 4
	case ir.Double, ir.Date, ir.Currency, ir.LongLong, ir.LongPtr:
		return 8
	}
	return 0
}

// Identity retention analysis proves snapshot validity and unnecessary element
// locks. It is computed only for programs with inline candidates.
func (m *module) identityAnalysis() *identity.Analysis {
	if m.identity == nil {
		m.identity = identity.Analyze(m.program)
	}
	return m.identity
}

// planArrayAccess selects typed array accesses for direct access through
// snapshots and places snapshot reloads.
// The typed storage invariant holds for every root: ByRef arrays bind only to
// storage of exactly their declared type.
func (f *function) planArrayAccess() {
	f.arrayAccess = make(map[ir.ValueID]arrayAccessPlan)
	f.arrayReferences = make(map[ir.ValueID]ir.ArrayReference)
	f.arrayDescriptors = make(map[ir.ValueID]bool)
	f.arrayTokens = make(map[ir.ValueID]bool)
	f.indexTokens = make(map[ir.ValueID]ir.ValueID)
	f.locations = make(map[ir.ValueID]arrayLocation)
	f.elementPointers = make(map[ir.ValueID]string)
	f.arrayElementMemory = make(map[string]bool)
	f.entryRefresh = make(map[ir.StatementID][]snapshotRefresh)
	f.afterRefresh = make(map[snapshotPoint][]snapshotRefresh)
	keys := make(map[string]int)
	for _, s := range f.procedure.Statements {
		paths := make(map[ir.ValueID]arraySnapshot)
		types := make(map[ir.ValueID]ir.Type)
		for i, in := range s.Instructions {
			types[in.ID] = in.Type
			var receiver ir.Type
			if len(in.Args) > 0 {
				receiver = types[in.Args[0]]
			}
			if array, ok := ir.DescribeArrayReference(f.module.program, f.procedure, in, receiver); ok {
				f.arrayReferences[in.ID] = array
			}
			switch in.Op {
			case ir.OpAddress:
				// A persistent snapshot can read the slot before its use-site check.
				if !f.nullableCallbackSlot(in.Slot) {
					paths[in.ID] = arraySnapshot{slot: in.Slot}
				}
			case ir.OpFieldRef:
				field := f.module.program.Records[receiver.Record-1].Fields[in.Field]
				if base, ok := paths[in.Args[0]]; ok && receiver.Form == ir.Reference && len(field.Bounds) == 0 {
					offset := f.module.recordLayouts[receiver.Record].offsets[in.Field]
					base.fields = append(append([]snapshotField(nil), base.fields...), snapshotField{offset: offset, index: in.Field})
					paths[in.ID] = base
				}
			}
			for _, arg := range in.Args {
				array := f.arrayReferences[arg]
				if !array.Inline || in.Op == ir.OpArrayBound || in.Op == ir.OpArrayLocateRef {
					continue
				}
				f.arrayDescriptors[arg] = true
			}
			if in.Op == ir.OpArrayRefAcquire {
				token := s.Instructions[i+1].ID
				f.indexTokens[in.ID] = token
				f.arrayTokens[token] = true
				continue
			}
			if in.Op != ir.OpArrayBound && in.Op != ir.OpArrayLocateRef {
				continue
			}
			if len(f.arrayReferences[in.Args[0]].Bounds) != 0 {
				continue
			}
			rank := 1
			if in.Op == ir.OpArrayLocateRef {
				rank = len(in.Args) - 1
			}
			path, ok := paths[in.Args[0]]
			if t := types[in.Args[0]]; !ok || !ir.Array(t) || t.Form != ir.Reference || path.slot == 0 || f.procedure.Slots[path.slot-1].ParamArray {
				if in.Op == ir.OpArrayLocateRef {
					k := len(f.arraySnapshots)
					f.arraySnapshots = append(f.arraySnapshots, &arraySnapshot{rank: rank, name: fmt.Sprintf("%%snapshot%d", k), ephemeral: true})
					f.arrayAccess[in.ID] = arrayAccessPlan{snapshot: k}
				}
				continue
			}
			key := strconv.Itoa(int(path.slot))
			for _, field := range path.fields {
				key += "." + strconv.Itoa(int(field.index))
			}
			k, ok := keys[key]
			if !ok {
				k = len(f.arraySnapshots)
				keys[key] = k
				path.name = fmt.Sprintf("%%snapshot%d", k)
				f.arraySnapshots = append(f.arraySnapshots, &path)
			}
			f.arraySnapshots[k].rank = max(f.arraySnapshots[k].rank, rank)
			f.arrayAccess[in.ID] = arrayAccessPlan{snapshot: k}
		}
	}
	// With and For Each can move a token into a scope-owned slot. Such a slot
	// can use the same direct cleanup only when every stored token is typed.
	slots := make(map[ir.SlotID]bool)
	for _, s := range f.procedure.Statements {
		for _, in := range s.Instructions {
			if in.Op == ir.OpKeepElement {
				array, seen := slots[in.Slot]
				slots[in.Slot] = (!seen || array) && f.arrayTokens[in.Args[0]]
			}
		}
	}
	for slot, array := range slots {
		if array {
			f.arrayElementMemory[fmt.Sprintf("%%slot%d", slot)] = true
		}
	}
	if len(f.arraySnapshots) == 0 {
		return
	}
	f.planSnapshotRefresh()
	for _, snapshot := range f.arraySnapshots {
		f.module.snapshotRanks[snapshot.rank] = true
		f.line("%s = alloca %%vba.array.snapshot.%d", snapshot.name, snapshot.rank)
		f.line("store %%vba.array.snapshot.%d zeroinitializer, ptr %s", snapshot.rank, snapshot.name)
	}
}

type freshness struct{ shape, locks bool }

var fresh = freshness{true, true}

func (a freshness) and(b freshness) freshness {
	return freshness{a.shape && b.shape, a.locks && b.locks}
}

type regionFreshness struct {
	end      freshness
	failures map[int]freshness
	entry    *snapshotRefresh
	after    map[int]snapshotRefresh
}

// planSnapshotRefresh places reloads so every inline access sees a current
// snapshot. The prologue loads every snapshot. After an instruction that may
// invalidate the array or change a lock count, the snapshot is reloaded on the
// success path. A region reloads on entry when some incoming edge, including
// error, Resume, and GoSub edges, may carry a stale snapshot. This is a must-
// analysis over the region graph, so loops without such events reload nothing.
func (f *function) planSnapshotRefresh() {
	p := f.procedure
	if len(p.Statements) == 0 {
		return
	}
	analysis := f.module.identityAnalysis()
	edges := analysis.Graph(p).Edges
	scopes := false
	for _, scope := range p.Scopes {
		scopes = scopes || len(scope.Cleanup) > 0
	}
	// Real lock acquisitions and releases change the count; region cleanup
	// releases on every exit, and leaving a resource scope releases its locks.
	lockEvents := make(map[snapshotPoint]bool)
	endLockStale := make(map[ir.StatementID]bool)
	endMayTerminate := make(map[ir.StatementID]bool)
	for _, s := range p.Statements {
		// Normal primitive-token cleanup cannot run a destructor. Keep scope
		// releases conservative, as well as failure cleanup below.
		endMayTerminate[s.ID] = scopes || ir.RegionMayInvokeTermination(p, s)
		locks := false
		for i, in := range s.Instructions {
			event := in.Op == ir.OpTry && ir.Element(in.Type) ||
				in.Op == ir.OpReleaseElement ||
				ir.EachStateOperation(in.Op) || in.Op == ir.OpInvocationCapture
			lockEvents[snapshotPoint{s.ID, i}] = event
			locks = locks || event
		}
		endLockStale[s.ID] = locks || scopes && (s.Scope != 0 || s.End == ir.Resume)
	}
	successors := make(map[ir.StatementID][]ir.StatementID)
	predecessors := make(map[ir.StatementID][]identity.Edge)
	for _, e := range edges {
		successors[e.From] = append(successors[e.From], e.To)
		predecessors[e.To] = append(predecessors[e.To], e)
	}
	first := p.Statements[0].ID
	reachable := map[ir.StatementID]bool{first: true}
	for queue := []ir.StatementID{first}; len(queue) > 0; queue = queue[1:] {
		for _, next := range successors[queue[0]] {
			if !reachable[next] {
				reachable[next] = true
				queue = append(queue, next)
			}
		}
	}
	for k, snapshot := range f.arraySnapshots {
		if snapshot.ephemeral {
			continue // Filled at its single locate.
		}
		released := analysis.ReleaseInvalidates(p, snapshot.slot)
		uses := make(map[ir.StatementID]bool)
		for _, s := range p.Statements {
			for _, in := range s.Instructions {
				if plan, ok := f.arrayAccess[in.ID]; ok && plan.snapshot == k {
					uses[s.ID] = true
				}
			}
		}
		invalidates := make(map[snapshotPoint]bool)
		for _, s := range p.Statements {
			for i := range s.Instructions {
				invalidates[snapshotPoint{s.ID, i}] = analysis.Invalidates(p, s, i, snapshot.slot)
			}
		}
		transfer := func(s *ir.Statement, in freshness) regionFreshness {
			r := regionFreshness{failures: make(map[int]freshness), after: make(map[int]snapshotRefresh)}
			st := in
			if uses[s.ID] && st != fresh {
				r.entry = &snapshotRefresh{snapshot: k, full: !st.shape}
				st = fresh
			}
			pending := false
			for i, ins := range s.Instructions {
				point := snapshotPoint{s.ID, i}
				if ins.Op == ir.OpTry {
					failed := st
					failed.locks = failed.locks && !endLockStale[s.ID]
					failed.shape = failed.shape && !released
					r.failures[i] = failed
				}
				if invalidates[point] {
					st, pending = freshness{}, true
				}
				if lockEvents[point] {
					st.locks, pending = false, true
				}
				if pending && !ins.Type.IsResult() { // Reload after the Try.
					r.after[i] = snapshotRefresh{snapshot: k, full: !st.shape}
					st, pending = fresh, false
				}
			}
			r.end = st
			r.end.locks = r.end.locks && !endLockStale[s.ID]
			r.end.shape = r.end.shape && !(released && endMayTerminate[s.ID])
			return r
		}
		in := make(map[ir.StatementID]freshness)
		for _, s := range p.Statements {
			in[s.ID] = fresh
			if !reachable[s.ID] {
				in[s.ID] = freshness{} // Never trust edges the analysis did not see.
			}
		}
		for changed := true; changed; {
			changed = false
			out := make(map[ir.StatementID]regionFreshness)
			for _, s := range p.Statements {
				out[s.ID] = transfer(s, in[s.ID])
			}
			for _, s := range p.Statements {
				if !reachable[s.ID] {
					continue
				}
				state := fresh // The prologue loads every snapshot before the first region.
				for _, e := range predecessors[s.ID] {
					if e.Failure < 0 {
						state = state.and(out[e.From].end)
					} else if failed, ok := out[e.From].failures[e.Failure]; ok {
						state = state.and(failed)
					} else {
						state = freshness{}
					}
				}
				if state != in[s.ID] {
					in[s.ID], changed = state, true
				}
			}
		}
		for _, s := range p.Statements {
			r := transfer(s, in[s.ID])
			if r.entry != nil {
				f.entryRefresh[s.ID] = append(f.entryRefresh[s.ID], *r.entry)
			}
			for i, refresh := range r.after {
				point := snapshotPoint{s.ID, i}
				f.afterRefresh[point] = append(f.afterRefresh[point], refresh)
			}
		}
	}
}

func (f *function) refreshSnapshot(r snapshotRefresh) {
	snapshot := f.arraySnapshots[r.snapshot]
	if !r.full {
		f.module.snapshotLocks[snapshot.rank] = true
		f.line("call void @vba.array.snapshot.locks.%d(ptr %s)", snapshot.rank, snapshot.name)
		return
	}
	storage := f.slots[snapshot.slot]
	for _, field := range snapshot.fields {
		f.snapshotFields++
		name := fmt.Sprintf("%%snapshot.field%d", f.snapshotFields)
		f.line("%s = getelementptr i8, ptr %s, i64 %d", name, storage, field.offset)
		storage = name
	}
	f.line("call void @vba.array.snapshot.%d(ptr %s, ptr %s)", snapshot.rank, storage, snapshot.name)
}

func (f *function) refreshAllSnapshots() {
	for k, snapshot := range f.arraySnapshots {
		if snapshot.ephemeral {
			continue
		}
		f.refreshSnapshot(snapshotRefresh{snapshot: k, full: true})
	}
}

func (f *function) inlineArrayBound(in ir.Instruction, args []operand) {
	var source string
	stored := 0
	if plan, ok := f.arrayAccess[in.ID]; ok {
		snapshot := f.arraySnapshots[plan.snapshot]
		source, stored = snapshot.name, snapshot.rank
	} else {
		// Read the current descriptor after the dimension expression has run.
		source = fmt.Sprintf("%%array.bound.descriptor%d", in.ID)
		f.line("%s = load ptr, ptr %s, align 1", source, args[0].text)
	}
	f.module.arrayBounds[stored] = true
	f.line("%%array.bound.result%d = call { i32, i32 } %s(ptr %s, i32 %s, i32 %s)", in.ID, arrayBoundHelperName(stored), source, args[1].text, args[2].text)
	f.line("%s = extractvalue { i32, i32 } %%array.bound.result%d, 0", valueName(in.ID), in.ID)
	f.line("%%array.bound.value%d = extractvalue { i32, i32 } %%array.bound.result%d, 1", in.ID, in.ID)
	f.line("%%array.bound.failed%d = icmp ne i32 %s, 0", in.ID, valueName(in.ID))
	f.results[in.ID] = result{condition: fmt.Sprintf("%%array.bound.failed%d", in.ID), status: valueName(in.ID), value: fmt.Sprintf("%%array.bound.value%d", in.ID), direct: true, recordError: true, source: in.Source}
}

// arrayLocation is what a locate leaves for its acquisition: how to reach
// the descriptor and the captured element address.
type arrayLocation struct {
	arrayType  ir.Type
	snapshot   *arraySnapshot // Nil for declared fixed geometry.
	descriptor string         // Captured descriptor SSA, or a fixed field's borrowed descriptor.
	invalid    bool           // Statically out of range; never acquired.
}

// A borrow can be wrapped as a Variant before its later promotion. Bind owner
// metadata before emitting instructions, so those earlier wrappers and native
// forwarding calls still name the guard's activation-local SSA resource cell.
func (f *function) planReferenceOwners() {
	if f.variantOwners == nil {
		f.variantOwners = make(map[ir.ValueID]string)
	}
	for _, s := range f.procedure.Statements {
		for i, in := range s.Instructions {
			if in.Op != ir.OpArrayRefAcquire {
				continue
			}
			ref, owner := in.Args[0], f.memory[s.Instructions[i+1].ID]
			switch f.valueTypes[ref].Scalar {
			case ir.Variant:
				f.variantOwners[ref] = owner
			}
		}
	}
}

func (f *function) inlineArrayLocate(in ir.Instruction, args []operand) {
	plan := f.arrayAccess[in.ID]
	snapshot := f.arraySnapshots[plan.snapshot]
	if snapshot.ephemeral {
		f.line("call void @vba.array.snapshot.%d(ptr %s, ptr %s)", snapshot.rank, args[0].text, snapshot.name)
	}
	rank := len(args) - 1
	f.module.snapshotIndexes[[2]int{rank, snapshot.rank}] = true
	element := ir.ElementType(args[0].typ)
	size := fmt.Sprint(f.module.nativeArrayElementSize(element))

	parameters := []string{"ptr " + snapshot.name, "i64 " + size}
	for _, arg := range args[1:] {
		parameters = append(parameters, "i32 "+arg.text)
	}
	f.line("%%array.locate.result%d = call { i32, ptr } @vba.array.snapshot.locate.%d.%d(%s)", in.ID, rank, snapshot.rank, strings.Join(parameters, ", "))
	f.line("%s = extractvalue { i32, ptr } %%array.locate.result%d, 0", valueName(in.ID), in.ID)
	f.line("%%array.cell%d = extractvalue { i32, ptr } %%array.locate.result%d, 1", in.ID, in.ID)
	f.located(in, fmt.Sprintf("%%array.cell%d", in.ID))
	f.locations[in.ID] = arrayLocation{arrayType: args[0].typ, snapshot: snapshot}
	// Capture the allocation now. A later acquisition must not reload a
	// mutable descriptor slot or snapshot after evaluating another index.
	descriptor := fmt.Sprintf("%%array.owner%d", in.ID)
	f.line("%s = load ptr, ptr %s, align 1", descriptor, snapshot.name)
	location := f.locations[in.ID]
	location.descriptor = descriptor
	f.locations[in.ID] = location
}

// located records a locate's status (valueName) and cell for its Try.
func (f *function) located(in ir.Instruction, cell string) {
	f.line("%%array.unlocated%d = icmp ne i32 %s, 0", in.ID, valueName(in.ID))
	f.results[in.ID] = result{condition: fmt.Sprintf("%%array.unlocated%d", in.ID), status: valueName(in.ID), value: cell, direct: true, recordError: true, source: in.Source}
}

// arrayReferenceCheck retains the observable saturation error of typed element
// access without acquiring a lock. Inline fields used only for direct borrows
// have no descriptor, and hence no lock count that could be saturated.
func (f *function) arrayReferenceCheck(in ir.Instruction) {
	if in.Integer != 0 || len(f.arrayReferences[in.Args[0]].Bounds) != 0 {
		return // Fixed arrays never have real or virtual locks.
	}
	location := f.locations[in.ID]
	if location.invalid {
		return
	}
	locks := fmt.Sprintf("%%array.borrow.locks%d", in.ID)
	if snapshot := location.snapshot; snapshot != nil {
		f.line("%%array.borrow.lockslot%d = getelementptr %%vba.array.snapshot.%d, ptr %s, i32 0, i32 3", in.ID, snapshot.rank, snapshot.name)

	} else {
		return
	}
	f.line("%s = load i32, ptr %%array.borrow.lockslot%d, align 1", locks, in.ID)
	f.line("%%array.borrow.full%d = icmp uge i32 %s, 65535", in.ID, locks)
	snapshot := location.snapshot
	f.line("%%array.borrow.flagslot%d = getelementptr %%vba.array.snapshot.%d, ptr %s, i32 0, i32 5", in.ID, snapshot.rank, snapshot.name)
	f.line("%%array.borrow.flags%d = load i16, ptr %%array.borrow.flagslot%d, align 1", in.ID, in.ID)
	f.line("%%array.borrow.fixedbit%d = and i16 %%array.borrow.flags%d, 16", in.ID, in.ID)
	f.line("%%array.borrow.dynamic%d = icmp eq i16 %%array.borrow.fixedbit%d, 0", in.ID, in.ID)
	f.line("%%array.borrow.saturated%d = and i1 %%array.borrow.full%d, %%array.borrow.dynamic%d", in.ID, in.ID, in.ID)
	f.line("%%array.borrow.saturation%d = select i1 %%array.borrow.saturated%d, i32 10, i32 0", in.ID, in.ID)
	f.line("%%array.borrow.status%d = select i1 %%array.unlocated%d, i32 %s, i32 %%array.borrow.saturation%d", in.ID, in.ID, valueName(in.ID), in.ID)
	f.line("%%array.borrow.failed%d = icmp ne i32 %%array.borrow.status%d, 0", in.ID, in.ID)
	r := f.results[in.ID]
	r.status = fmt.Sprintf("%%array.borrow.status%d", in.ID)
	r.condition = fmt.Sprintf("%%array.borrow.failed%d", in.ID)
	f.results[in.ID] = r
}

// elementAcquire locks the captured allocation and builds its element token.
func (f *function) elementAcquire(in ir.Instruction, args []operand) {
	location := f.locations[in.Args[0]]
	f.module.arrayLocking = true
	f.line("%s = call i32 @vba.array.lock(ptr %s)", valueName(in.ID), location.descriptor)
	f.arrayIndexResult(in, location.descriptor, args[0].text)
}

func (f *function) arrayIndexResult(in ir.Instruction, descriptor, pointer string) {
	token := f.indexTokens[in.ID]
	element := ir.ElementType(in.Type)
	f.elementPointers[token] = pointer
	f.line("%%array.failed%d = icmp ne i32 %s, 0", in.ID, valueName(in.ID))
	r := result{condition: fmt.Sprintf("%%array.failed%d", in.ID), status: valueName(in.ID), recordError: true, source: in.Source}
	// Keep the evaluated owner compatible with scope storage, Declare
	// Variant-element validation, and ordinary failure cleanup.
	f.line("%%array.locked%d = select i1 %%array.failed%d, ptr null, ptr %s", in.ID, in.ID, descriptor)
	f.line("%%array.token%d = insertvalue %%vba.element zeroinitializer, ptr %%array.locked%d, 0", in.ID, in.ID)
	f.line("%%array.cell%d = insertvalue %%vba.element %%array.token%d, ptr %s, 1", in.ID, in.ID, pointer)
	cell := fmt.Sprintf("%%array.cell%d", in.ID)
	if ir.Managed(element) {
		f.line("%%array.address%d = ptrtoint ptr %s to i64", in.ID, pointer)
		f.line("%%array.reference%d = insertvalue %%vba.variant %s, i64 %%array.address%d, 4", in.ID, f.module.variantLiteral(int64(0x4000|f.module.variantTag(element)), 0), in.ID)
		// An Object element view names no class or interface, as in VBA.
		reference := fmt.Sprintf("%%array.reference%d", in.ID)
		f.line("%%array.view%d = insertvalue %%vba.element %s, %%vba.variant %s, 2", in.ID, cell, reference)
		cell = fmt.Sprintf("%%array.view%d", in.ID)
	}
	f.line("store %%vba.element %s, ptr %%call%d, align 1", cell, in.ID)
	r.callSlot = fmt.Sprintf("%%call%d", in.ID)
	f.results[in.ID] = r
}

func sortedRanks(set map[int]bool) []int {
	ranks := make([]int, 0, len(set))
	for rank := range set {
		ranks = append(ranks, rank)
	}
	sort.Ints(ranks)
	return ranks
}

func (m *module) arrayAccessHelpers() string {
	var out strings.Builder
	if m.eachArrays || m.arrayLocking || m.arrayElementClear || len(m.snapshotRanks) > 0 || m.arrayBounds[0] || len(m.arrayOperationTypes) > 0 {
		out.WriteString("%vba.array = type { i16, i16, i32, i32, ptr, [0 x %vba.array.bound] }\n")
	}
	if m.arrayLocking || m.arrayElementClear {
		out.WriteString(arrayLockHelpers)
	}
	// Snapshot fields: descriptor, data, rank, lock count, leading bounds in
	// descriptor order (the last subscript's bound first), and storage flags.
	for _, m := range sortedRanks(m.snapshotRanks) {
		fmt.Fprintf(&out, "%%vba.array.snapshot.%d = type { ptr, ptr, i32, i32, [%d x %%vba.array.bound], i16 }\n", m, m)
		fmt.Fprintf(&out, "define internal void @vba.array.snapshot.%d(ptr %%storage, ptr %%snapshot) alwaysinline nounwind {\nentry:\n", m)
		fmt.Fprintf(&out, "  %%array = load ptr, ptr %%storage, align 1\n  store ptr %%array, ptr %%snapshot\n  %%rank.slot = getelementptr %%vba.array.snapshot.%d, ptr %%snapshot, i32 0, i32 2\n", m)
		out.WriteString("  %null = icmp eq ptr %array, null\n  br i1 %null, label %empty, label %fill\nempty:\n  store i32 0, ptr %rank.slot\n  ret void\nfill:\n")
		out.WriteString("  %rank.ptr = getelementptr %vba.array, ptr %array, i32 0, i32 0\n  %rank16 = load i16, ptr %rank.ptr, align 1\n  %rank = zext i16 %rank16 to i32\n  store i32 %rank, ptr %rank.slot\n")
		fmt.Fprintf(&out, "  %%features.ptr = getelementptr %%vba.array, ptr %%array, i32 0, i32 1\n  %%features = load i16, ptr %%features.ptr, align 1\n  %%features.slot = getelementptr %%vba.array.snapshot.%d, ptr %%snapshot, i32 0, i32 5\n  store i16 %%features, ptr %%features.slot\n", m)
		fmt.Fprintf(&out, "  %%data.ptr = getelementptr %%vba.array, ptr %%array, i32 0, i32 4\n  %%data = load ptr, ptr %%data.ptr, align 1\n  %%data.slot = getelementptr %%vba.array.snapshot.%d, ptr %%snapshot, i32 0, i32 1\n  store ptr %%data, ptr %%data.slot\n", m)
		fmt.Fprintf(&out, "  %%locks.ptr = getelementptr %%vba.array, ptr %%array, i32 0, i32 3\n  %%locks = load i32, ptr %%locks.ptr, align 1\n  %%locks.slot = getelementptr %%vba.array.snapshot.%d, ptr %%snapshot, i32 0, i32 3\n  store i32 %%locks, ptr %%locks.slot\n  br label %%dim0\n", m)
		for k := 0; k < m; k++ {
			fmt.Fprintf(&out, "dim%d:\n  %%has%d = icmp ugt i32 %%rank, %d\n  br i1 %%has%d, label %%load%d, label %%done\nload%d:\n", k, k, k, k, k, k)
			for field, name := range []string{"count", "lower"} {
				fmt.Fprintf(&out, "  %%%s.ptr%d = getelementptr %%vba.array, ptr %%array, i32 0, i32 5, i64 %d, i32 %d\n  %%%s%d = load i32, ptr %%%s.ptr%d, align 1\n", name, k, k, field, name, k, name, k)
				fmt.Fprintf(&out, "  %%%s.slot%d = getelementptr %%vba.array.snapshot.%d, ptr %%snapshot, i32 0, i32 4, i64 %d, i32 %d\n  store i32 %%%s%d, ptr %%%s.slot%d\n", name, k, m, k, field, name, k, name, k)
			}
			next := fmt.Sprintf("dim%d", k+1)
			if k+1 == m {
				next = "done"
			}
			fmt.Fprintf(&out, "  br label %%%s\n", next)
		}
		out.WriteString("done:\n  ret void\n}\n")
	}
	for _, m := range sortedRanks(m.snapshotLocks) {
		fmt.Fprintf(&out, "define internal void @vba.array.snapshot.locks.%d(ptr %%snapshot) alwaysinline nounwind {\nentry:\n", m)
		out.WriteString("  %array = load ptr, ptr %snapshot\n  %null = icmp eq ptr %array, null\n  br i1 %null, label %done, label %load\nload:\n")
		fmt.Fprintf(&out, "  %%locks.ptr = getelementptr %%vba.array, ptr %%array, i32 0, i32 3\n  %%locks = load i32, ptr %%locks.ptr, align 1\n  %%locks.slot = getelementptr %%vba.array.snapshot.%d, ptr %%snapshot, i32 0, i32 3\n  store i32 %%locks, ptr %%locks.slot\n  br label %%done\ndone:\n  ret void\n}\n", m)
	}
	indexes := make([][2]int, 0, len(m.snapshotIndexes))
	for key := range m.snapshotIndexes {
		indexes = append(indexes, key)
	}
	sort.Slice(indexes, func(i, j int) bool {
		return indexes[i][0] < indexes[j][0] || indexes[i][0] == indexes[j][0] && indexes[i][1] < indexes[j][1]
	})
	for _, key := range indexes {
		out.WriteString(snapshotLocateHelper(key[0], key[1]))
	}
	for _, stored := range sortedRanks(m.arrayBounds) {
		out.WriteString(arrayBoundHelper(stored))
	}
	if m.arrayElementClear {
		out.WriteString(`define internal void @vba.element.array.clear(ptr %element) alwaysinline nounwind {
entry:
  %array.ptr = getelementptr %vba.element, ptr %element, i32 0, i32 0
  %array = load ptr, ptr %array.ptr, align 1
  call void @vba.array.unlock(ptr %array)
  store %vba.element zeroinitializer, ptr %element, align 1
  ret void
}
`)
	}
	return out.String()
}

// Keep the live descriptor count visible to LLVM without changing the resource
// lifetime chosen by lowering. Match OleAut32's 65535 ceiling on every target.
const arrayLockHelpers = `define internal i32 @vba.array.lock(ptr %array) alwaysinline nounwind {
entry:
  %empty = icmp eq ptr %array, null
  br i1 %empty, label %done, label %flags
flags:
  %features.ptr = getelementptr %vba.array, ptr %array, i32 0, i32 1
  %features = load i16, ptr %features.ptr, align 1
  %fixed.bit = and i16 %features, 16
  %fixed = icmp ne i16 %fixed.bit, 0
  br i1 %fixed, label %done, label %count
count:
  %locks.ptr = getelementptr %vba.array, ptr %array, i32 0, i32 3
  %locks = load i32, ptr %locks.ptr, align 1
  %full = icmp uge i32 %locks, 65535
  br i1 %full, label %failure, label %increment
increment:
  %next = add i32 %locks, 1
  store i32 %next, ptr %locks.ptr, align 1
  br label %done
failure:
  ret i32 10
done:
  ret i32 0
}
define internal void @vba.array.unlock(ptr %array) alwaysinline nounwind {
entry:
  %empty = icmp eq ptr %array, null
  br i1 %empty, label %done, label %flags
flags:
  %features.ptr = getelementptr %vba.array, ptr %array, i32 0, i32 1
  %features = load i16, ptr %features.ptr, align 1
  %fixed.bit = and i16 %features, 16
  %fixed = icmp ne i16 %fixed.bit, 0
  br i1 %fixed, label %done, label %count
count:
  %locks.ptr = getelementptr %vba.array, ptr %array, i32 0, i32 3
  %locks = load i32, ptr %locks.ptr, align 1
  %unlocked = icmp eq i32 %locks, 0
  br i1 %unlocked, label %done, label %decrement
decrement:
  %next = sub i32 %locks, 1
  store i32 %next, ptr %locks.ptr, align 1
  br label %done
done:
  ret void
}
`

// snapshotLocateHelper checks allocation, rank and subscripts against a
// snapshot of at least rank stored bounds and returns the cell's address. It
// reads only; the element's acquisition is separate.
func snapshotLocateHelper(rank, stored int) string {
	var out strings.Builder
	snapshot := fmt.Sprintf("%%vba.array.snapshot.%d", stored)
	parameters := []string{"ptr %snapshot", "i64 %size"}
	for i := 0; i < rank; i++ {
		parameters = append(parameters, fmt.Sprintf("i32 %%i%d", i))
	}
	fmt.Fprintf(&out, "define internal { i32, ptr } @vba.array.snapshot.locate.%d.%d(%s) alwaysinline nounwind {\nentry:\n", rank, stored, strings.Join(parameters, ", "))
	out.WriteString("  %array = load ptr, ptr %snapshot\n  %null = icmp eq ptr %array, null\n  br i1 %null, label %bounds.error, label %rank.check\nrank.check:\n")
	fmt.Fprintf(&out, "  %%rank.slot = getelementptr %s, ptr %%snapshot, i32 0, i32 2\n  %%rank = load i32, ptr %%rank.slot\n  %%rank.ok = icmp eq i32 %%rank, %d\n  br i1 %%rank.ok, label %%dim0, label %%bounds.error\n", snapshot, rank)
	line := func(format string, args ...any) { fmt.Fprintf(&out, "  "+format+"\n", args...) }
	dimensions := make([]arrayDimension, rank)
	indices := make([]string, rank)
	out.WriteString("dim0:\n")
	for i := 0; i < rank; i++ {
		line("%%count.ptr%d = getelementptr %s, ptr %%snapshot, i32 0, i32 4, i64 %d, i32 0", i, snapshot, rank-i-1)
		line("%%lower.ptr%d = getelementptr %s, ptr %%snapshot, i32 0, i32 4, i64 %d, i32 1", i, snapshot, rank-i-1)
		line("%%count%d = load i32, ptr %%count.ptr%d", i, i)
		line("%%lower%d = load i32, ptr %%lower.ptr%d", i, i)
		line("%%count.wide%d = zext i32 %%count%d to i64", i, i)
		line("%%lower.wide%d = sext i32 %%lower%d to i64", i, i)
		dimensions[i] = arrayDimension{lower: fmt.Sprintf("%%lower.wide%d", i), count: fmt.Sprintf("%%count.wide%d", i)}
		indices[i] = fmt.Sprintf("%%i%d", i)
	}
	valid, offset := emitArrayOffset(line, "array", "", indices, dimensions, "%size")
	line("br i1 %s, label %%success, label %%bounds.error", valid)
	fmt.Fprintf(&out, "success:\n  %%data.slot = getelementptr %s, ptr %%snapshot, i32 0, i32 1\n  %%data = load ptr, ptr %%data.slot\n", snapshot)
	line("%%bytes = add i64 %s, 0", offset)
	out.WriteString("  %cell = getelementptr i8, ptr %data, i64 %bytes\n  %result = insertvalue { i32, ptr } zeroinitializer, ptr %cell, 1\n  ret { i32, ptr } %result\nbounds.error:\n  ret { i32, ptr } { i32 9, ptr null }\n}\n")
	return out.String()
}

func arrayBoundHelperName(stored int) string {
	if stored == 0 {
		return "@vba.array.descriptor.bound"
	}
	return fmt.Sprintf("@vba.array.snapshot.bound.%d", stored)
}

// arrayBoundHelper reads rank and bounds from the live descriptor or a
// snapshot. Constant snapshot indices keep its bounds promotable. A dimension
// beyond the stored bounds reads the descriptor.
func arrayBoundHelper(stored int) string {
	var out strings.Builder
	snapshot := fmt.Sprintf("%%vba.array.snapshot.%d", stored)
	source := "%array"
	if stored > 0 {
		source = "%snapshot"
	}
	fmt.Fprintf(&out, "define internal { i32, i32 } %s(ptr %s, i32 %%dimension, i32 %%upper) alwaysinline nounwind {\nentry:\n", arrayBoundHelperName(stored), source)
	if stored > 0 {
		out.WriteString("  %array = load ptr, ptr %snapshot\n")
	}
	out.WriteString("  %null = icmp eq ptr %array, null\n  br i1 %null, label %bounds.error, label %dimension.check\ndimension.check:\n")
	if stored > 0 {
		fmt.Fprintf(&out, "  %%rank.slot = getelementptr %s, ptr %%snapshot, i32 0, i32 2\n  %%rank = load i32, ptr %%rank.slot\n", snapshot)
	} else {
		out.WriteString("  %rank.ptr = getelementptr %vba.array, ptr %array, i32 0, i32 0\n  %rank16 = load i16, ptr %rank.ptr, align 1\n  %rank = zext i16 %rank16 to i32\n")
	}
	out.WriteString("  %positive = icmp sgt i32 %dimension, 0\n  %within = icmp ule i32 %dimension, %rank\n  %valid = and i1 %positive, %within\n  br i1 %valid, label %value, label %bounds.error\nvalue:\n  %index = sub i32 %rank, %dimension\n")
	count, lower := "%count.desc", "%lower.desc"
	if stored > 0 {
		fmt.Fprintf(&out, "  %%cached = icmp ult i32 %%index, %d\n  br i1 %%cached, label %%stored, label %%descriptor\nstored:\n", stored)
		count, lower = "0", "0"
		for k := 0; k < stored; k++ {
			fmt.Fprintf(&out, "  %%count.ptr%d = getelementptr %s, ptr %%snapshot, i32 0, i32 4, i64 %d, i32 0\n  %%count%d = load i32, ptr %%count.ptr%d\n", k, snapshot, k, k, k)
			fmt.Fprintf(&out, "  %%lower.ptr%d = getelementptr %s, ptr %%snapshot, i32 0, i32 4, i64 %d, i32 1\n  %%lower%d = load i32, ptr %%lower.ptr%d\n", k, snapshot, k, k, k)
			fmt.Fprintf(&out, "  %%is%d = icmp eq i32 %%index, %d\n  %%count.select%d = select i1 %%is%d, i32 %%count%d, i32 %s\n  %%lower.select%d = select i1 %%is%d, i32 %%lower%d, i32 %s\n", k, k, k, k, k, count, k, k, k, lower)
			count, lower = fmt.Sprintf("%%count.select%d", k), fmt.Sprintf("%%lower.select%d", k)
		}
		out.WriteString("  br label %compute\ndescriptor:\n")
	}
	out.WriteString(`  %index.wide = zext i32 %index to i64
  %count.desc.ptr = getelementptr %vba.array, ptr %array, i32 0, i32 5, i64 %index.wide, i32 0
  %lower.desc.ptr = getelementptr %vba.array, ptr %array, i32 0, i32 5, i64 %index.wide, i32 1
  %count.desc = load i32, ptr %count.desc.ptr, align 1
  %lower.desc = load i32, ptr %lower.desc.ptr, align 1
`)
	if stored > 0 {
		out.WriteString("  br label %compute\ncompute:\n")
		fmt.Fprintf(&out, "  %%count = phi i32 [ %s, %%stored ], [ %%count.desc, %%descriptor ]\n  %%lower = phi i32 [ %s, %%stored ], [ %%lower.desc, %%descriptor ]\n", count, lower)
		count, lower = "%count", "%lower"
	}
	line := func(format string, args ...any) { fmt.Fprintf(&out, "  "+format+"\n", args...) }
	line("%%count.wide = zext i32 %s to i64", count)
	line("%%lower.wide = sext i32 %s to i64", lower)
	value, overflow := emitArrayBoundValue(line, "%bound", arrayDimension{lower: "%lower.wide", count: "%count.wide"}, "%upper")
	line("br i1 %s, label %%overflow.error, label %%success", overflow)
	out.WriteString("success:\n")
	line("%%result = insertvalue { i32, i32 } zeroinitializer, i32 %s, 1", value)
	out.WriteString("  ret { i32, i32 } %result\nbounds.error:\n  ret { i32, i32 } { i32 9, i32 0 }\noverflow.error:\n  ret { i32, i32 } { i32 6, i32 0 }\n}\n")

	return out.String()
}
