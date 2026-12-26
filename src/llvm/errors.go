package llvm

import (
	"fmt"
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) errorInstruction(in ir.Instruction, args []operand) {
	name := valueName(in.ID)
	switch in.Op {
	case ir.OpErrClear:
		f.line("call void @vbv_err_clear()")
	case ir.OpErrGet:
		f.line("%s = call i32 @vbv_err_get(ptr %%call%d, i32 %s)", name, in.ID, args[0].text)
		f.pending(in)
	case ir.OpErrSet:
		f.line("%s = call i32 @vbv_err_set(i32 %s, ptr %s, %s)", name, args[0].text, f.memory[in.Args[1]], f.locale(in))
		f.pending(in)
	case ir.OpErrRaise:
		var parameters []string
		for _, id := range in.Args {
			parameters = append(parameters, "ptr "+f.memory[id])
		}
		parameters = append(parameters, fmt.Sprintf("ptr @vba.err.source%d", f.procedure.ID))
		f.line("%s = call i32 @vbv_err_raise(%s, %s)", name, strings.Join(parameters, ", "), f.locale(in))
		f.pending(in)
		r := f.results[in.ID]
		r.preserveErr = true
		f.results[in.ID] = r
	case ir.OpWithCheck:
		f.line("%%with.ptr%d = load ptr, ptr %s", in.ID, f.slots[in.Slot])
		condition := fmt.Sprintf("%%with.missing%d", in.ID)
		f.line("%s = icmp eq ptr %%with.ptr%d, null", condition, in.ID)
		f.results[in.ID] = result{condition: condition, status: "91", recordError: true, source: in.Source}
	}
}
func (f *function) errorPolicy(s *ir.Statement) {
	f.line("call void @vbv_err_clear()")
	if !f.handlerState {
		return
	}
	switch s.ErrorMode {
	case 1:
		f.line("store i32 0, ptr %%handler")
	case 2:
		f.line("store i32 %d, ptr %%handler", s.Handler)
	case 3:
		f.line("store i32 -1, ptr %%handler")
	case 4:
		f.line("store i1 false, ptr %%handler.active")
	}
}

// Disabling or resetting a handler still clears ambient Err, but needs no
// activation state when this procedure can never enable one. A standalone
// Resume keeps state so it can diagnose the absence of an active error.
func needsHandlerState(p *ir.Procedure) bool {
	for _, s := range p.Statements {
		if s.ErrorMode == 2 || s.ErrorMode == 3 || s.End == ir.Resume {
			return true
		}
	}
	return false
}

// recordError writes the private error provenance record in one store. The
// procedure, statement, and offset are constants; only the status may vary.
func (f *function) recordError(name, status string, procedure ir.ProcedureID, statement ir.StatementID, offset int) {
	f.recordErrorAt(name, procedure, status, strconv.Itoa(int(statement)), strconv.Itoa(offset))
}

// recordErrorAt also accepts a computed statement and offset, as an origin
// tail receives them through phis. Constant fields stay in the aggregate
// constant; each computed field is inserted over its zero.
func (f *function) recordErrorAt(name string, procedure ir.ProcedureID, status, statement, offset string) {
	fields := []string{status, strconv.Itoa(int(procedure)), statement, offset}
	constants := make([]string, len(fields))
	for i, field := range fields {
		constants[i] = field
		if _, err := strconv.Atoi(field); err != nil {
			constants[i] = "0"
		}
	}
	record := "{ i32 " + strings.Join(constants, ", i32 ") + " }"
	for i, field := range fields {
		if field == constants[i] {
			continue
		}
		f.line("%%%s.%d = insertvalue %%vba.error %s, i32 %s, %d", name, i, record, field, i)
		record = fmt.Sprintf("%%%s.%d", name, i)
	}
	f.line("store %%vba.error %s, ptr %%error, align 1", record)
}

// A failureTail is a shared block entered with a status from several
// failure sites; its status phi is added once every site is known.
type failureTail struct {
	block  *block
	inputs []string
}

func (t *failureTail) enter(f *function, status string) {
	t.inputs = append(t.inputs, fmt.Sprintf("[ %s, %%%s ]", status, f.current.label))
	f.current.jump(t.block.label)
}

// branch ends the current block with a conditional failure edge into the
// tail, so the failing site itself needs no block of its own.
func (t *failureTail) branch(f *function, condition, status, success string) {
	t.inputs = append(t.inputs, fmt.Sprintf("[ %s, %%%s ]", status, f.current.label))
	f.current.branch(condition, t.block.label, success)
}

// fail continues at region s's shared failure tail.
func (f *function) fail(s *ir.Statement, status string) {
	f.failureTail(s).enter(f, status)
}

// failureTail returns where region s's failures continue. The region's cleanup
// and handler routing do not depend on the failing instruction, so each region
// emits them once. Cleanup clears all of the region's values; unacquired ones
// are still zero. A region with nothing to clean and no handler to route to
// continues directly at the activation's unwind tail.
func (f *function) failureTail(s *ir.Statement) *failureTail {
	if f.failureTails == nil {
		f.failureTails = make(map[ir.StatementID]*failureTail)
	}
	tail := f.failureTails[s.ID]
	if tail != nil {
		return tail
	}
	tail = &failureTail{block: f.newBlock(fmt.Sprintf("fail.s%d", s.ID))}
	site := f.current
	f.current = tail.block
	if f.handlerState {
		f.routeFailure(s, "%"+tail.block.label+".status", tail.block.label)
	} else {
		f.cleanupValues(s.Cleanup)
		f.cleanupTemporarySlots(s)
		if f.current == tail.block && len(tail.block.lines) == 0 && f.blocks[len(f.blocks)-1] == tail.block {
			f.blocks = f.blocks[:len(f.blocks)-1]
			tail = f.unwindTail()
		} else {
			f.propagate("%" + tail.block.label + ".status")
		}
	}
	f.failureTails[s.ID] = tail
	f.current = site
	return tail
}

// An originTail records provenance and updates Err for failures that
// originate in the procedure and continue at the same failure tail. A site
// supplies its status, statement and source offset through phis and branches
// here directly, so it needs no block of its own.
type originTail struct {
	block      *block
	origin     origin
	statuses   []string
	statements []string
	offsets    []string
}

// An origin describes what the shared tail commits for a failure.
type origin struct {
	capture string // Err update entry; empty when Err needs no update.
	record  bool   // Write the provenance record.
	runtime bool   // Only when the runtime has not already supplied one.
}

type originKey struct {
	continuation *failureTail
	origin       origin
}

// failOrigin ends the current block with the failure edge of an operation that
// originates an error at offset in region s. Like a site-local record, the
// tail commits provenance and Err before the region's cleanup and handler
// routing.
func (f *function) failOrigin(s *ir.Statement, condition, status string, offset int, o origin, success string) {
	continuation := f.failureTail(s)
	key := originKey{continuation, o}
	if f.originTails == nil {
		f.originTails = make(map[originKey]*originTail)
	}
	tail := f.originTails[key]
	if tail == nil {
		tail = &originTail{block: f.newBlock(originLabel(continuation, o)), origin: o}
		f.originTails[key] = tail
		site := f.current
		f.current = tail.block
		f.commitOrigin(tail.block.label, o)
		continuation.enter(f, "%"+tail.block.label+".status")
		f.current = site
	}
	from := f.current.label
	tail.statuses = append(tail.statuses, fmt.Sprintf("[ %s, %%%s ]", status, from))
	tail.statements = append(tail.statements, fmt.Sprintf("[ %d, %%%s ]", s.ID, from))
	tail.offsets = append(tail.offsets, fmt.Sprintf("[ %d, %%%s ]", offset, from))
	f.current.branch(condition, tail.block.label, success)
}

func originLabel(continuation *failureTail, o origin) string {
	label := continuation.block.label + ".origin"
	switch o.capture {
	case "vbv_err_capture":
	case "":
		label += ".uncaptured"
	default:
		label += "." + strings.TrimPrefix(o.capture, "vbv_err_")
	}
	if !o.record {
		label += ".unrecorded"
	}
	if o.runtime {
		label += ".runtime"
	}
	return label
}

// commitOrigin emits an origin tail's provenance record and Err update from
// its phis. A runtime origin commits them only when the failing call left the
// record empty.
func (f *function) commitOrigin(label string, o origin) {
	status := "%" + label + ".status"
	if o.runtime {
		f.line("%%%s.number = load i32, ptr %%error", label)
		f.line("%%%s.missing = icmp eq i32 %%%s.number, 0", label, label)
		f.current.branch("%"+label+".missing", label+".record", label+".ready")
		f.current = f.newBlock(label + ".record")
	}
	if o.record {
		f.recordErrorAt(label+".error", f.procedure.ID, status, "%"+label+".statement", "%"+label+".offset")
	}
	if o.capture != "" {
		f.line("call void @%s(i32 %s, ptr @vba.err.source%d)", o.capture, status, f.procedure.ID)
	}
	if o.runtime {
		f.current.jump(label + ".ready")
		f.current = f.newBlock(label + ".ready")
	}
}

// errUpdate names the runtime entry that publishes an originating failure to
// Err, or is empty when Err needs no update. Err.Raise has already committed
// its properties unless its own preparation failed.
func (f *function) errUpdate(r result) string {
	if !f.module.errors || r.capturedErr {
		return ""
	}
	if r.preserveErr {
		return "vbv_err_raise_failure"
	}
	return "vbv_err_capture"
}

// failSite emits a failure needing work of its own before the shared tails:
// the division error-side Double write, the out-of-memory status mapping, or
// provenance recorded only when the runtime did not supply it.
func (f *function) failSite(in ir.Instruction, s *ir.Statement, r result, status string, record bool, success string) {
	failure := fmt.Sprintf("fail%d", in.ID)
	f.current.branch(r.condition, failure, success)
	f.current = f.newBlock(failure)
	if r.errorStore != "" {
		commit, report := fmt.Sprintf("commit.error%d", in.ID), fmt.Sprintf("report.error%d", in.ID)
		f.current.branch(r.storeWhen, commit, report)
		f.current = f.newBlock(commit)
		f.line("store double %s, ptr %s, align 1", r.errorValue, r.errorStore)
		f.current.jump(report)
		f.current = f.newBlock(report)
	}
	if in.OnError == ir.PropagateOutOfMemory {
		f.line("%%allocation.error%d = icmp eq i32 %s, 14", in.ID, status)
		f.line("%%allocation.status%d = select i1 %%allocation.error%d, i32 7, i32 %s", in.ID, in.ID, status)
		status = fmt.Sprintf("%%allocation.status%d", in.ID)
		f.line("store i32 %s, ptr %%error", status)
	}
	if r.runtimeOrigin {
		f.line("%%origin.number%d = load i32,ptr %%error", in.ID)
		f.line("%%origin.missing%d = icmp eq i32 %%origin.number%d,0", in.ID, in.ID)
		f.current.branch(fmt.Sprintf("%%origin.missing%d", in.ID), fmt.Sprintf("origin.record%d", in.ID), fmt.Sprintf("origin.ready%d", in.ID))
		f.current = f.newBlock(fmt.Sprintf("origin.record%d", in.ID))
	}
	if record {
		f.recordError(fmt.Sprintf("error%d", in.ID), status, f.procedure.ID, s.ID, r.source.Range.Pos())
	}
	if r.runtimeOrigin {
		if f.module.errors && !r.capturedErr {
			f.line("call void @vbv_err_capture(i32 %s,ptr @vba.err.source%d)", status, f.procedure.ID)
		}
		f.current.jump(fmt.Sprintf("origin.ready%d", in.ID))
		f.current = f.newBlock(fmt.Sprintf("origin.ready%d", in.ID))
	} else if capture := f.errUpdate(r); record && capture != "" {
		f.line("call void @%s(i32 %s, ptr @vba.err.source%d)", capture, status, f.procedure.ID)
	}
	f.fail(s, status)
}

// propagate leaves the activation with status through its shared unwind block,
// which releases activation owners once for every propagating failure.
func (f *function) propagate(status string) {
	f.unwindTail().enter(f, status)
}

func (f *function) unwindTail() *failureTail {
	if f.unwind == nil {
		f.unwind = &failureTail{block: f.newBlock("unwind")}
		site := f.current
		f.current = f.unwind.block
		f.cleanupSlots(nil)
		f.current.end = "ret i32 %unwind.status"
		f.current = site
	}
	return f.unwind
}

func (f *function) finishFailureTails() {
	// Regions without cleanup or routing share the unwind tail.
	tails := map[*failureTail]bool{}
	if f.unwind != nil {
		tails[f.unwind] = true
	}
	for _, tail := range f.failureTails {
		tails[tail] = true
	}
	for tail := range tails {
		phi := fmt.Sprintf("%%%s.status = phi i32 %s", tail.block.label, strings.Join(tail.inputs, ", "))
		tail.block.lines = append([]string{phi}, tail.block.lines...)
	}
	for _, tail := range f.originTails {
		label := tail.block.label
		phis := []string{fmt.Sprintf("%%%s.status = phi i32 %s", label, strings.Join(tail.statuses, ", "))}
		if tail.origin.record {
			phis = append(phis,
				fmt.Sprintf("%%%s.statement = phi i32 %s", label, strings.Join(tail.statements, ", ")),
				fmt.Sprintf("%%%s.offset = phi i32 %s", label, strings.Join(tail.offsets, ", ")),
			)
		}
		tail.block.lines = append(phis, tail.block.lines...)
	}
}

func (f *function) routeFailure(s *ir.Statement, status, label string) {
	f.cleanupValues(s.Cleanup)
	f.cleanupTemporarySlots(s)
	f.line("%%%s.handler = load i32, ptr %%handler", label)
	f.line("%%%s.active = load i1, ptr %%handler.active", label)
	f.line("%%%s.enabled = icmp ne i32 %%%s.handler, 0", label, label)
	f.line("%%%s.inactive = xor i1 %%%s.active, true", label, label)
	f.line("%%%s.handle = and i1 %%%s.enabled, %%%s.inactive", label, label, label)
	f.current.branch("%"+label+".handle", label+".dispatch", label+".propagate")
	f.current = f.newBlock(label + ".propagate")
	f.propagate(status)
	f.current = f.newBlock(label + ".dispatch")
	f.line("%%%s.inline = icmp eq i32 %%%s.handler, -1", label, label)
	f.current.branch("%"+label+".inline", label+".next", label+".goto")
	f.current = f.newBlock(label + ".next")
	next := s.Next
	if next == 0 {
		next = f.procedure.Statements[len(f.procedure.Statements)-1].ID
	}
	current := f.current
	destination := f.resourceEdge(s, next, label+".next", true)
	current.jump(destination)
	f.current = f.newBlock(label + ".goto")
	f.line("store i1 true, ptr %%handler.active")
	f.line("store i32 %d, ptr %%resume.retry", s.Retry)
	f.line("store i32 %d, ptr %%resume.next", next)
	var cases []switchCase
	seen := map[ir.StatementID]bool{}
	for _, region := range f.procedure.Statements {
		if region.ErrorMode == 2 && !seen[region.Handler] {
			seen[region.Handler] = true
			cases = append(cases, switchCase{strconv.Itoa(int(region.Handler)), fmt.Sprintf("s%d", region.Handler)})
		}
	}
	f.current.switchOn("i32", "%"+label+".handler", label+".propagate", cases)
}
func (f *function) resumeStatement(s *ir.Statement) {
	label := fmt.Sprintf("resume%d", s.ID)
	f.line("%%%s.active = load i1, ptr %%handler.active", label)
	f.current.branch("%"+label+".active", label+".valid", label+".invalid")
	f.current = f.newBlock(label + ".invalid")
	f.line("call void @vbv_err_capture(i32 20, ptr @vba.err.source%d)", f.procedure.ID)
	f.recordError(label+".err", "20", f.procedure.ID, s.ID, s.Source.Range.Pos())
	f.fail(s, "20")
	f.current = f.newBlock(label + ".valid")
	f.line("store i1 false, ptr %%handler.active")
	f.line("call void @vbv_err_clear()")
	selector := fmt.Sprintf("%%%s.target", label)
	if s.ResumeMode == 2 {
		f.line("%s = add i32 0, %d", selector, s.Target)
	} else {
		slot := "%resume.retry"
		if s.ResumeMode == 1 {
			slot = "%resume.next"
		}
		f.line("%s = load i32, ptr %s", selector, slot)
	}
	dispatch := f.current
	var cases []switchCase
	for _, target := range f.procedure.Statements {
		name := fmt.Sprintf("%s.to%d", label, target.ID)
		f.current = f.newBlock(name)
		ancestors := map[ir.ScopeID]bool{0: true}
		for scope := target.Scope; scope != 0; scope = f.procedure.Scopes[scope-1].Parent {
			ancestors[scope] = true
		}
		for i := len(f.procedure.Scopes) - 1; i >= 0; i-- {
			scope := f.procedure.Scopes[i]
			if !ancestors[scope.ID] && !(s.ResumeMode == 1 && scope.KeepOnError) {
				for j := len(scope.Cleanup) - 1; j >= 0; j-- {
					id := scope.Cleanup[j]
					f.clear(f.slots[id], f.procedure.Slots[id-1].Type)
				}
			}
		}
		f.current.jump(fmt.Sprintf("s%d", target.ID))
		cases = append(cases, switchCase{strconv.Itoa(int(target.ID)), name})
	}
	dispatch.switchOn("i32", selector, fmt.Sprintf("s%d", f.procedure.Statements[len(f.procedure.Statements)-1].ID), cases)
}
func (f *function) errorReturn(s *ir.Statement) {
	// Returning from an active GoTo handler clears Err. A Resume Next
	// procedure preserves it on both fallthrough and explicit Exit.
	label := fmt.Sprintf("return.err%d", s.ID)
	f.line("%%%s.active = load i1, ptr %%handler.active", label)
	f.current.branch("%"+label+".active", label+".clear", label+".done")
	f.current = f.newBlock(label + ".clear")
	f.line("call void @vbv_err_clear()")
	f.current.jump(label + ".done")
	f.current = f.newBlock(label + ".done")
}
