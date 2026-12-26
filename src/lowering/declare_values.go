package lowering

import "sihlfall.ch/vambas-vai/ir"

// Paths are captured as references are constructed. Each argument owns its
// element steps; stable roots and evaluated indices survive foreign reentry.
type declareDestinationStep struct {
	ref, index, tried ir.Instruction
	acquire           ir.Instruction
}
type declareDestination struct {
	root   ir.ValueID
	steps  []declareDestinationStep // root to leaf
	tokens []ir.ValueID             // outermost first
}
type declareVariantSnapshot struct {
	statement *ir.Statement
	load      ir.Instruction
	at        int
	epoch     uint64
}

// Track only construction facts needed by Declare lowering, without a later
// definition/use scan or a completed-statement rewrite.
func (b *procedureBuilder) trackDeclareValue(in ir.Instruction) {
	if b.guardedReferences == 0 {
		return // Ordinary references use shared provider links, not copied ABI paths.
	}
	switch in.Op {
	case ir.OpLoad, ir.OpLoadManaged, ir.OpAddress, ir.OpConstant, ir.OpTry, ir.OpReadReference:
	default:
		b.declareEpoch++
	}
	instructions := b.statement.Instructions
	if in.Op == ir.OpTry && in.Type.Scalar == ir.Variant && len(instructions) > 1 {
		previous := instructions[len(instructions)-2]
		if previous.Op == ir.OpLoadManaged && len(in.Args) == 1 && in.Args[0] == previous.ID {
			if b.declareSnapshots == nil {
				b.declareSnapshots = make(map[ir.ValueID]declareVariantSnapshot)
			}
			b.declareSnapshots[in.ID] = declareVariantSnapshot{b.statement, previous, len(instructions) - 2, b.declareEpoch}
		}
	}
	if in.Op == ir.OpReleaseElement && len(in.Args) == 1 {
		if b.declareReleased == nil {
			b.declareReleased = make(map[ir.ValueID]bool)
		}
		b.declareReleased[in.Args[0]] = true
	}
	var path declareDestination
	switch in.Op {
	case ir.OpAddress, ir.OpWithReference:
		path.root = in.ID
	case ir.OpFieldRef:
		if len(in.Args) != 1 {
			return
		}
		base, ok := b.declarePaths[in.Args[0]]
		if !ok {
			return
		}
		path = base
		path.steps = append(append([]declareDestinationStep(nil), base.steps...), declareDestinationStep{ref: in})
	case ir.OpTry:
		if len(instructions) >= 2 && instructions[len(instructions)-2].Op == ir.OpArrayLocateRef {
			index := instructions[len(instructions)-2]
			base, ok := b.declarePaths[index.Args[0]]
			if !ok {
				return
			}
			path = base
			path.steps = append(append([]declareDestinationStep(nil), base.steps...), declareDestinationStep{index: index, ref: in})
			break
		}
		if len(instructions) >= 2 && instructions[len(instructions)-2].Op == ir.OpArrayRefAcquire {
			acquire := instructions[len(instructions)-2]
			base, ok := b.declarePaths[acquire.Args[0]]
			if !ok || len(base.steps) == 0 {
				return
			}
			path = base
			path.steps = append([]declareDestinationStep(nil), base.steps...)
			path.steps[len(path.steps)-1].acquire = acquire
			path.steps[len(path.steps)-1].tried = in
			path.tokens = append(append([]ir.ValueID(nil), base.tokens...), in.ID)
			b.declarePaths[acquire.Args[0]] = path
			break
		}
		if !ir.Element(in.Type) || len(instructions) < 2 {
			return
		}
		step := declareDestinationStep{index: instructions[len(instructions)-2], tried: in}
		if step.index.Op != ir.OpArrayIndex {
			return
		}
		if len(step.index.Args) < 2 {
			return
		}
		base, ok := b.declarePaths[step.index.Args[0]]
		if !ok {
			return
		}
		path = base
		path.steps = append(append([]declareDestinationStep(nil), base.steps...), step)
		path.tokens = append(append([]ir.ValueID(nil), base.tokens...), in.ID)
	case ir.OpElementRef:
		if len(in.Args) != 1 {
			return
		}
		base, ok := b.declarePaths[in.Args[0]]
		if !ok || len(base.steps) == 0 {
			return
		}
		path = base
		path.steps = append([]declareDestinationStep(nil), base.steps...)
		path.steps[len(path.steps)-1].ref = in
	default:
		return
	}
	if b.declarePaths == nil {
		b.declarePaths = make(map[ir.ValueID]declareDestination)
	}
	b.declarePaths[in.ID] = path
}

func (b *procedureBuilder) protectDeclareDestination(ref ir.ValueID) {
	path, ok := b.declarePaths[ref]
	if !ok {
		return
	}
	path.steps = append([]declareDestinationStep(nil), path.steps...)
	for i := range path.steps {
		step := &path.steps[i]
		if step.index.Op != ir.OpArrayLocateRef {
			continue
		}
		if guarded, ok := b.declarePaths[step.ref.ID]; ok && len(guarded.steps) != 0 {
			last := guarded.steps[len(guarded.steps)-1]
			step.acquire, step.tried = last.acquire, last.tried
		}
	}
	path.tokens = append([]ir.ValueID(nil), b.referenceTokens[ref]...)
	b.declarePaths[ref] = path
}

func (b *procedureBuilder) declareDestination(ref ir.ValueID) (declareDestination, bool) {
	path, ok := b.declarePaths[ref]
	if !ok || len(path.tokens) == 0 {
		return path, false
	}
	for _, token := range path.tokens {
		if b.declareReleased[token] {
			return path, false
		}
	}
	return path, true
}

// Converted destinations release their element locks after preparation. Direct
// arguments keep theirs. Publication reconstructs converted references from
// the saved root and indices, diagnosing missing elements at that point.
func (call *declareCall) releaseEarly(path declareDestination, source ir.Source, emit func(ir.Instruction) ir.ValueID) {
	if call.released == nil {
		call.released = make(map[ir.ValueID]bool)
	}
	for i := len(path.tokens) - 1; i >= 0; i-- {
		token := path.tokens[i]
		emit(ir.Instruction{Op: ir.OpReleaseElement, Type: ir.Type{Scalar: ir.Void}, Effects: ir.ManagesLifetime, Args: []ir.ValueID{token}, Source: source})
		call.released[token] = true
	}
}
func rebuildDeclareDestination(path declareDestination, emit func(ir.Instruction) ir.ValueID) (ir.ValueID, []ir.ValueID) {
	current := path.root
	var tokens []ir.ValueID
	for _, step := range path.steps {
		if step.ref.Op == ir.OpFieldRef {
			ref := step.ref
			ref.ID, ref.Args = 0, []ir.ValueID{current}
			current = emit(ref)
			continue
		}
		index := step.index
		index.ID, index.Args = 0, append([]ir.ValueID{current}, index.Args[1:]...)
		indexed := emit(index)
		if step.index.Op == ir.OpArrayLocateRef {
			ref := step.ref
			ref.ID, ref.Args = 0, []ir.ValueID{indexed}
			current = emit(ref)
			if step.acquire.Op == ir.OpArrayRefAcquire {
				acquire := step.acquire
				acquire.ID, acquire.Args = 0, []ir.ValueID{current}
				tried := step.tried
				tried.ID, tried.Args = 0, []ir.ValueID{emit(acquire)}
				tokens = append(tokens, emit(tried))
			}
			continue
		}
		tried := step.tried
		tried.ID, tried.Args = 0, []ir.ValueID{indexed}
		token := emit(tried)
		tokens = append(tokens, token)
		ref := step.ref
		ref.ID, ref.Args = 0, []ir.ValueID{token}
		current = emit(ref)
	}
	return current, tokens
}
func releaseDeclareDestination(tokens []ir.ValueID, source ir.Source, emit func(ir.Instruction) ir.ValueID) {
	for i := len(tokens) - 1; i >= 0; i-- {
		emit(ir.Instruction{Op: ir.OpReleaseElement, Type: ir.Type{Scalar: ir.Void}, Effects: ir.ManagesLifetime, Args: []ir.ValueID{tokens[i]}, Source: source})
	}
}

// A source-stable Variant lends its header while its existing payload owner
// remains live. All pure preparations can share this path. Converted records
// that can invoke user code require owning evaluated snapshots throughout.
func (b *procedureBuilder) borrowDeclareVariant(values []ir.ValueID, x ir.ExternalProcedure) {
	for _, p := range x.Parameters {
		t, _ := ir.ExternalNativeType(p.Type)
		if t.Scalar == ir.Record && !p.Array && ir.DeclareAnsiRecordFields(b.program.Records, t.Record) && ir.ReferenceValueMayReenter(b.program, t) {
			return
		}
	}
	borrow := make(map[ir.ValueID]declareVariantSnapshot)
	for i, p := range x.Parameters {
		t, _ := ir.ExternalNativeType(p.Type)
		if t.Scalar != ir.Variant || p.ByRef || p.Array {
			continue
		}
		value := values[i]
		snapshot, ok := b.declareSnapshots[value]
		if !ok || snapshot.statement != b.statement || snapshot.epoch != b.declareEpoch {
			continue
		}
		uses := 0
		for _, v := range values {
			if v == value {
				uses++
			}
		}
		if uses == 1 {
			borrow[value] = snapshot
		}
	}
	out := b.statement.Instructions[:0]
	for i := 0; i < len(b.statement.Instructions); i++ {
		in := b.statement.Instructions[i]
		if i+1 < len(b.statement.Instructions) {
			value := b.statement.Instructions[i+1].ID
			if snapshot, ok := borrow[value]; ok && in.ID == snapshot.load.ID {
				typ := ir.Type{Scalar: ir.Variant, Form: ir.Reference}
				out = append(out, ir.Instruction{ID: value, Op: ir.OpAddress, Slot: snapshot.load.Slot, Type: typ, Source: snapshot.load.Source})
				b.types[value] = typ
				delete(b.types, snapshot.load.ID)
				i++
				continue
			}
		}
		out = append(out, in)
	}
	b.statement.Instructions = out
	cleanup := b.statement.Cleanup[:0]
	for _, id := range b.statement.Cleanup {
		if _, ok := borrow[id]; !ok {
			cleanup = append(cleanup, id)
		}
	}
	b.statement.Cleanup = cleanup
}
