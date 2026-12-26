package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

const nullString = "zeroinitializer"

// The compiler knows that every ordinary String is a BSTR value.
func (f *function) stringView(in ir.Instruction, source operand) {
	source = f.stringValue(in.ID, source)
	f.line("%%view.length%d = call i32 @vba.str.len(%%vba.string %s)", in.ID, source.text)
	f.line("%%view.data%d = extractvalue %%vba.string %s, 0", in.ID, source.text)
	f.line("%%view.partial%d = insertvalue %%vba.string.view poison, i32 %%view.length%d, 0", in.ID, in.ID)
	f.line("%s = insertvalue %%vba.string.view %%view.partial%d, ptr %%view.data%d, 1", valueName(in.ID), in.ID, in.ID)
}

// Loading a BSTR pointer from a reference borrows storage; it never acquires an
// owned String value. Semantic IR selects this form only at its consumer.
func (f *function) stringValue(id ir.ValueID, source operand) operand {
	if source.typ.Form == ir.Reference {
		name := fmt.Sprintf("%%string.borrow%d", id)
		f.line("%s = load %%vba.string, ptr %s, align 1", name, source.text)
		return operand{text: name, typ: ir.Type{Scalar: ir.String}}
	}
	return source
}

func (f *function) stringViewAscW(in ir.Instruction, source operand) {
	f.line("%%ascw.length%d = extractvalue %%vba.string.view %s, 0", in.ID, source.text)
	f.line("%%ascw.empty%d = icmp eq i32 %%ascw.length%d, 0", in.ID, in.ID)
	f.line("%%ascw.data%d = extractvalue %%vba.string.view %s, 1", in.ID, source.text)
	// Empty views may have a null pointer. OpTry emits the load only on its
	// success edge; i16 already has the signed VBA Integer representation.
	f.results[in.ID] = result{
		condition: fmt.Sprintf("%%ascw.empty%d", in.ID), status: "5",
		conversion: fmt.Sprintf("load i16, ptr %%ascw.data%d, align 1", in.ID),
		source:     in.Source, recordError: true,
	}
}

func (f *function) stringFirstByte(in ir.Instruction, source operand) {
	length := fmt.Sprintf("%%first.byte.length%d", in.ID)
	data := fmt.Sprintf("%%first.byte.data%d", in.ID)
	empty := fmt.Sprintf("%%first.byte.empty%d", in.ID)
	switch source.typ.Scalar {
	case ir.StringLiteral:
		f.line("%s = extractvalue %%vba.string.view %s, 0", length, source.text)
		f.line("%s = extractvalue %%vba.string.view %s, 1", data, source.text)
	case ir.FixedString:
		length = fmt.Sprint(source.typ.StringLength)
		data = f.memory[in.Args[0]]
	default:
		source = f.stringValue(in.ID, source)
		// An odd BSTR may have a byte but no complete UTF-16 code unit.
		f.line("%s = call i32 @vba.str.bytes(%%vba.string %s)", length, source.text)
		f.line("%s = extractvalue %%vba.string %s, 0", data, source.text)
	}
	f.line("%s = icmp eq i32 %s, 0", empty, length)
	f.results[in.ID] = result{
		condition: empty, status: "5",
		conversion: fmt.Sprintf("load i8, ptr %s, align 1", data),
		source:     in.Source, recordError: true,
	}
}

func (f *function) stringViewCompare(in ir.Instruction, args []operand) {
	if in.TextCompare {
		f.module.intrinsics["vbv_string_compare_text"] = "declare i32 @vbv_string_compare_text(ptr, ptr, ptr, i32, ptr)"
		op := map[ir.Op]int{ir.OpEqual: 1, ir.OpNotEqual: 2, ir.OpLess: 3, ir.OpLessEqual: 4, ir.OpGreater: 5, ir.OpGreaterEqual: 6}[in.Op]
		locale := f.locale(in)
		f.line("%s = call i32 @vbv_string_compare_text(ptr %%call%d, ptr %s, ptr %s, i32 %d, %s)", valueName(in.ID), in.ID, f.memory[in.Args[0]], f.memory[in.Args[1]], op, locale)
		f.pending(in)
		return
	}
	f.module.intrinsics["vbv_string_view_compare"] = "declare i32 @vbv_string_view_compare(ptr, ptr, i32)"
	mode := "0"
	if len(args) == 3 {
		mode = args[2].text
	}
	f.line("%%order%d = call i32 @vbv_string_view_compare(ptr %s, ptr %s, i32 %s)", in.ID, f.memory[in.Args[0]], f.memory[in.Args[1]], mode)
	predicate := map[ir.Op]string{ir.OpEqual: "eq", ir.OpNotEqual: "ne", ir.OpLess: "slt", ir.OpLessEqual: "sle", ir.OpGreater: "sgt", ir.OpGreaterEqual: "sge"}[in.Op]
	f.line("%%compare%d = icmp %s i32 %%order%d, 0", in.ID, predicate, in.ID)
	f.line("%s = sext i1 %%compare%d to i16", valueName(in.ID), in.ID)
}

// Acquire an independent BSTR snapshot from an ordinary String slot.
func (f *function) loadString(status, destination, source string) {
	name := "%string.source." + strings.TrimPrefix(status, "%")
	f.line("%s = load %%vba.string, ptr %s, align 1", name, source)
	f.line("%s = call i32 @vba.str.copy(ptr %s, %%vba.string %s)", status, destination, name)
}

func zero(t ir.Type) string {
	if ir.SuccessType(t).Form == ir.Reference {
		return "null"
	}
	if t.Scalar == ir.FixedString {
		return "zeroinitializer"
	}
	if ir.IsObject(t) || t.Scalar == ir.Receiver || t.Scalar == ir.GosubAddress || t.Scalar == ir.DispatchRef || t.Scalar == ir.CallNames {
		return "null"
	}
	if ir.Floating(t) || t.Scalar == ir.Date {
		return "0.000000e+00"
	}
	if t.Scalar == ir.String {
		return nullString
	}
	if t.Scalar == ir.StringView || t.Scalar == ir.Variant || t.Scalar == ir.Enumerator || t.Scalar == ir.Record || ir.InternalResource(t) {
		return "zeroinitializer"
	}
	if ir.Array(t) {
		return "null"
	}
	if ir.Element(t) {
		return "zeroinitializer"
	}
	return "0"
}

// Immutable compiler error-source metadata uses a statically prefixed BSTR.
// It is borrowed by Err state and never participates in String ownership.
func (m *module) stringLiteral(units []uint16) string {
	m.strings = true
	name := fmt.Sprintf("@vba.literal.%d", len(m.literals))
	values := make([]string, 0, len(units)+1)
	for _, unit := range units {
		values = append(values, fmt.Sprintf("i16 %d", unit))
	}
	values = append(values, "i16 0")
	typ := fmt.Sprintf("{i32,[%d x i16]}", len(values))
	m.literals = append(m.literals, fmt.Sprintf("%s = private constant %s {i32 %d,[%d x i16] [%s]}, align 4", name, typ, len(units)*2, len(values), strings.Join(values, ", ")))
	return fmt.Sprintf("{ptr getelementptr (%s, ptr %s, i32 0, i32 1, i32 0)}", typ, name)
}

// moveString installs a moved String operand's own BSTR in a dynamic String
// destination and empties its owner, so region cleanup finds nothing to
// release. Nothing can fail between taking the value and publishing it.
func (f *function) moveString(in ir.Instruction, destination string, operand int) {
	value := f.values[in.Args[operand]].text
	f.line("%%move.old%d = load %%vba.string, ptr %s, align 1", in.ID, destination)
	f.line("store %%vba.string %s, ptr %s, align 1", value, destination)
	f.line("store %%vba.string zeroinitializer, ptr %s, align 1", f.memory[in.Args[operand]])
	f.line("call void @vba.str.drop(%%vba.string %%move.old%d)", in.ID)
	f.line("%s = add i32 0, 0", valueName(in.ID))
}

func (f *function) cleanupValues(ids []ir.ValueID) {
	for i := len(ids) - 1; i >= 0; i-- {
		cell := f.memory[ids[i]]
		if cell != "" && i+1 < len(ids) && cell == f.memory[ids[i+1]] {
			continue
		}
		f.clear(cell, f.valueTypes[ids[i]])
	}
}

func (f *function) clear(pointer string, t ir.Type) {
	if t.Scalar == ir.DeclareRecordResult {
		f.line("call void %s(ptr %s)", f.module.recordResultRelease(t.Record), pointer)
		return
	}

	if t.Scalar == ir.InvocationCapture {
		f.module.intrinsics["vbv_invocation_capture_clear"] = "declare void @vbv_invocation_capture_clear(ptr)"
		f.line("call void @vbv_invocation_capture_clear(ptr %s)", pointer)
		return
	}
	if t.Scalar == ir.CallFrame {
		f.callCleanups++
		n := f.callCleanups
		f.module.intrinsics["vbv_marshal_call_result_clear"] = "declare i32 @vbv_marshal_call_result_clear(ptr)"
		f.module.intrinsics["vbv_marshal_call_exception_clear"] = "declare void @vbv_marshal_call_exception_clear(ptr)"
		f.line("%%call.clear.result%d = getelementptr %%vba.call.frame,ptr %s,i32 0,i32 0", n, pointer)
		f.line("%%call.clear.exception%d = getelementptr %%vba.call.frame,ptr %s,i32 0,i32 1", n, pointer)
		f.line("call i32 @vbv_marshal_call_result_clear(ptr %%call.clear.result%d)", n)
		f.line("call void @vbv_marshal_call_exception_clear(ptr %%call.clear.exception%d)", n)
		return
	}
	if t.Scalar == ir.ArrayReader {
		f.module.intrinsics["vbv_marshal_array_reader_clear"] = "declare void @vbv_marshal_array_reader_clear(ptr)"
		f.line("call void @vbv_marshal_array_reader_clear(ptr %s)", pointer)
		return
	}
	if t.Scalar == ir.VariantSlotRef {
		f.module.intrinsics["vbv_marshal_variant_slot_release"] = "declare void @vbv_marshal_variant_slot_release(ptr)"
		f.line("call void @vbv_marshal_variant_slot_release(ptr %s)", pointer)
		return
	}
	if t.Scalar == ir.DispatchRef {
		f.module.intrinsics["vbv_object_clear_guarded"] = "declare void @vbv_object_clear_guarded(ptr)"
		f.line("call void @vbv_object_clear_guarded(ptr %s)", pointer)
		return
	}
	if t.Scalar == ir.AnsiBstr {
		f.module.strings = true
		f.line("call void @vba.str.clear(ptr %s)", pointer)
		return
	}

	if t.Scalar == ir.ExternalHandle {
		// The first field is the mutable activation owner. finish clears it
		// before releasing, so explicit release and error cleanup can coexist.
		f.line("call void @vbv_declare_finish(ptr %s)", pointer)
		return
	}
	if ir.Array(t) {
		f.line("call void @vbv_array_clear_compiled(ptr %s, ptr %s)", pointer, f.module.arrayOperations(t))
		return
	}
	if ir.IsObject(t) {
		f.line("call void @vbv_object_clear(ptr %s)", pointer)
		return
	}
	if t.Scalar == ir.Receiver {
		f.line("store ptr null, ptr %s, align 1", pointer)
		return
	}
	if t.Scalar == ir.Record {
		if dispose := f.module.recordDisposal(t.Record); dispose != "" {
			f.line("call void %s(ptr %s)", dispose, pointer)
		}
		f.line("%s", f.initializeStorage(pointer, t))
		return
	}
	callee := "@vba.str.clear"
	if t.Scalar == ir.Variant {
		callee = "@vbv_variant_clear"
	}
	if ir.Element(t) {
		callee = "@vbv_element_clear"
		if f.arrayElementMemory[pointer] {
			// Typed tokens only borrow array cells, including managed cells.
			// Dynamic invocation tokens may instead own a Variant result.
			f.module.arrayElementClear = true
			callee = "@vba.element.array.clear"
		}
	}
	if t.Scalar == ir.Enumerator {
		callee = "@vbv_each_clear"
	}
	f.line("call void %s(ptr %s)", callee, pointer)
}

// cleanupSlots releases the activation's owners. exit is the Return statement
// for a normal exit and nil while an error unwinds.
func (f *function) cleanupSlots(exit *ir.Statement) {
	for i := len(f.stringArgumentOwners) - 1; i >= 0; i-- {
		f.line("call void @vba.str.clear(ptr %s)", f.stringArgumentOwners[i])
	}
	if ir.UsesGosub(f.procedure) {
		f.line("call void @vbv_gosub_clear(ptr %%gosub.stack)")
	}
	// An object these owners release tears down its fields in the
	// activation's teardown context: stopping and reporting at a normal
	// exit, skipping while an error unwinds.
	teardown := f.cleanupTeardown()
	if teardown {
		f.module.intrinsics["vbv_teardown_enter"] = "declare void @vbv_teardown_enter(ptr,i32)"
		f.module.intrinsics["vbv_teardown_leave"] = "declare i32 @vbv_teardown_leave(ptr)"
		unwinding := 0
		if exit == nil {
			unwinding = 1
		}
		f.line("call void @vbv_teardown_enter(ptr %%teardown, i32 %d)", unwinding)
	}
	// Enumerators borrow (or own) array storage and must release their locks
	// before any activation-owned array/Variant descriptor can be destroyed.
	for i := len(f.procedure.Slots) - 1; i >= 0; i-- {
		s := f.procedure.Slots[i]
		if s.Type.Scalar == ir.Enumerator || ir.Element(s.Type) {
			f.clear(f.slots[s.ID], s.Type)
		}
	}
	var statuses []string
	for i := len(f.procedure.Slots) - 1; i >= 0; i-- {
		s := f.procedure.Slots[i]
		if f.cleanupOwner(s) {
			if status := f.exitClear(exit, s); status != "" {
				statuses = append(statuses, status)
			}
		}
	}
	if teardown && exit == nil {
		f.line("call i32 @vbv_teardown_leave(ptr %%teardown)")
	} else if teardown {
		status := fmt.Sprintf("%%exit%d.teardown", exit.ID)
		f.line("%s = call i32 @vbv_teardown_leave(ptr %%teardown)", status)
		statuses = append(statuses, status)
	}
	if len(statuses) != 0 {
		f.scopeError(exit, statuses)
	}
}

// cleanupOwner reports whether activation cleanup releases slot s through
// exitClear. Enumerators and element tokens are released before these.
func (f *function) cleanupOwner(s ir.Slot) bool {
	return !(!f.procedure.Sender.IsZero() && s.Kind == ir.Parameter) && ir.Managed(s.Type) && !s.ByRef && !callerOwnedString(s) && s.Kind != ir.GlobalAlias && s.Type.Scalar != ir.Enumerator && !ir.Element(s.Type)
}

// cleanupTeardown reports whether activation cleanup can release an object
// and therefore needs a teardown context. Strings release none.
func (f *function) cleanupTeardown() bool {
	for _, s := range f.procedure.Slots {
		if s.Type.Scalar == ir.String {
			continue
		}
		if f.cleanupOwner(s) || s.Type.Scalar == ir.Enumerator || ir.Element(s.Type) {
			return true
		}
	}
	return false
}

// exitClear releases one activation owner. At a normal exit, record arrays,
// records and Variants stop at a locked array and return its error; while an
// error unwinds they skip it. Other owners have no reportable cleanup error.
// See the scope-cleanup-errors audit.
func (f *function) exitClear(exit *ir.Statement, s ir.Slot) string {
	pointer, t := f.slots[s.ID], s.Type
	status := ""
	if exit != nil {
		status = fmt.Sprintf("%%exit%d.slot%d", exit.ID, s.ID)
	}
	switch {
	case t.Scalar == ir.ArrayRecord:
		symbol := "vbv_record_array_exit_compiled"
		f.module.intrinsics[symbol] = "declare i32 @" + symbol + "(ptr,ptr,ptr)"
		operations := f.module.arrayOperations(t)
		walk := "@vba.array.reset_data." + f.module.arrayOperationKey(t)
		if exit == nil {
			walk = f.module.arrayRelease(t)
			f.line("call i32 @%s(ptr %s, ptr %s, ptr %s)", symbol, pointer, operations, walk)
			return ""
		}
		f.line("%s = call i32 @%s(ptr %s, ptr %s, ptr %s)", status, symbol, pointer, operations, walk)
		return status
	case exit != nil && t.Scalar == ir.Record && !f.module.program.Records[t.Record-1].PlainData && f.module.program.Records[t.Record-1].ANSIOf == 0:
		f.line("%s = call i32 %s(ptr %s)", status, f.module.recordRetirement(t.Record), pointer)
		f.line("%s", f.initializeStorage(pointer, t))
		return status
	case exit != nil && t.Scalar == ir.Variant:
		f.module.intrinsics["vbv_variant_exit"] = "declare i32 @vbv_variant_exit(ptr)"
		f.line("%s = call i32 @vbv_variant_exit(ptr %s)", status, pointer)
		return status
	}
	f.clear(pointer, t)
	return ""
}

// scopeError raises the first normal-exit cleanup error in the caller, as VBA
// does after the procedure's own handler is gone. Every other owner has
// already been released; a Function's result is discarded.
func (f *function) scopeError(exit *ir.Statement, statuses []string) {
	label := fmt.Sprintf("exit%d", exit.ID)
	first := statuses[0]
	for i, status := range statuses[1:] {
		f.line("%%%s.seen%d = icmp ne i32 %s, 0", label, i, first)
		f.line("%%%s.first%d = select i1 %%%s.seen%d, i32 %s, i32 %s", label, i, label, i, first, status)
		first = fmt.Sprintf("%%%s.first%d", label, i)
	}
	f.line("%%%s.failed = icmp ne i32 %s, 0", label, first)
	f.current.branch("%"+label+".failed", label+".error", label+".done")
	f.current = f.newBlock(label + ".error")
	f.recordError(label+".record", first, f.procedure.ID, exit.ID, exit.Source.Range.Pos())
	if f.module.errors {
		f.line("call void @vbv_err_capture(i32 %s, ptr @vba.err.source%d)", first, f.procedure.ID)
	}
	if returnType := f.procedure.ReturnType; returnType.Scalar != ir.Void && ir.Managed(returnType) {
		f.clear("%result", returnType)
	}
	f.current.end = "ret i32 " + first
	f.current = f.newBlock(label + ".done")
}

func (f *function) cleanupTemporarySlots(region *ir.Statement) {
	for i := len(f.stringArgumentSlots[region.ID]) - 1; i >= 0; i-- {
		f.line("call void @vba.str.clear(ptr %s)", f.stringArgumentSlots[region.ID][i])
	}
	for _, s := range f.procedure.Slots {
		if s.Kind == ir.Temporary && ir.Managed(s.Type) && s.Source.Range.ContainedBy(region.Source.Range) {
			f.clear(f.slots[s.ID], s.Type)
		}
	}
}
