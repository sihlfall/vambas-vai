package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

const variantDeclarations = `
declare i32 @vbv_rtc_call_by_name(ptr,ptr,ptr,i64,i32,ptr,i32,ptr)
declare i32 @vbv_file_number(ptr,ptr,ptr)
declare i32 @vbv_file_check(i32,i32)
declare i32 @vbv_file_open_options(ptr,i32,i32,i32,i32,i32)
declare i32 @vbv_file_lock(i32,i32,i32,i32)
declare i32 @vbv_file_name(ptr,ptr)
declare i32 @vbv_file_close(i32)
declare i32 @vbv_file_close_all()
declare i32 @vbv_file_print(i32,ptr,i32,ptr)
declare i32 @vbv_file_print_control(i32,i32,i32)
declare i32 @vbv_debug_print(ptr,i32,ptr)
declare i32 @vbv_debug_print_control(i32,i32)
declare i32 @vbv_file_write(i32,ptr,i32,ptr)
declare i32 @vbv_file_input(ptr,i32,i32)
declare i32 @vbv_file_read_text(ptr,i32,i32,i32,ptr)
declare i32 @vbv_file_line_input(ptr,i32,ptr)
declare i32 @vbv_file_position(i32)
declare i32 @vbv_file_seek(i32,i32)
%vba.file.plan.entry = type { i64, i64, i64, i32, i32, i32, i32, ptr, ptr }
%vba.file.plan = type { i64, i32, i32, ptr }
declare i32 @vbv_file_get_read_plan(i32,i32,ptr,ptr)
declare i32 @vbv_file_get_array_read_plan(i32,i32,ptr,ptr,ptr,ptr)
declare i32 @vbv_file_put_plan(i32,i32,ptr,ptr)
declare i32 @vbv_file_put_array_plan(i32,i32,ptr,ptr)
declare i32 @vbv_file_get_array(i32,i32,ptr,i32)
declare i32 @vbv_file_put_array(i32,i32,ptr,i32)
declare i32 @vbv_file_get_scalar(i32,i32,ptr,i32,ptr)
declare i32 @vbv_file_put_scalar(i32,i32,ptr,i32,ptr)
declare void @vbv_file_reset()
; Automation VARIANT layout for 64-bit targets. Link runtime/sources.txt C sources (OleAut32 on Windows).
%vba.gosub.stack = type { ptr, i64, i64 }
declare i32 @vbv_gosub_push_ptr(ptr, ptr)
declare i32 @vbv_gosub_pop_ptr(ptr, ptr)
declare void @vbv_gosub_clear(ptr)
%vba.test.arg = type { ptr, i32, ptr }
%vba.invocation.capture = type {i32,i32,ptr,%vba.variant}
%vba.call.frame = type {%vba.variant,[64 x i8],i32,i32}
%vba.invoke.arg = type {ptr, %vba.variant}
%vba.invoke.parameter = type {ptr,i32,i32,ptr,i32,ptr}
%vba.invoke.member = type {ptr,i32,i32,i32,ptr,ptr}
%vba.dispatch.signature = type {i32,i32,ptr,ptr,ptr,i32}
declare void @vbv_invoke_argument(ptr,ptr,ptr,i32)
declare i32 @vbv_invocation_capture(ptr,ptr)
declare i32 @vbv_object_value_at(ptr,ptr,i32,ptr,ptr)
declare i32 @vbv_variant_to_at(ptr,ptr,i32,ptr, ptr)
declare ptr @vbv_invocation_error_push(ptr)
declare void @vbv_invocation_error_pop(ptr)
declare i32 @vbv_capture_index(ptr,ptr,i32,ptr,ptr)
declare i32 @vbv_object_check(ptr, i32)
declare i32 @vbv_object_new(ptr, i32)
declare i32 @class_new(ptr, ptr)
declare i32 @vbv_class_construct(ptr, ptr, ptr)
declare i32 @vbv_class_load(ptr, ptr, ptr, ptr)
declare i32 @vbv_class_owner(ptr, ptr, ptr)
declare i32 @vbv_class_cast(ptr, ptr, ptr)
declare i32 @vbv_typeof(ptr, ptr, ptr, i32)
declare i32 @vbv_interface_resolve_slot(ptr, ptr, ptr, i32, ptr)
declare i16 @vbv_object_equal(ptr, ptr)
declare void @vbv_object_retain(ptr)
declare void @vbv_object_clear(ptr)
declare i32 @vbv_object_store(ptr, ptr)
declare i32 @vbv_create_empty_object_array(ptr, ptr)
declare i32 @vbv_events_store_field(ptr, i64, ptr)
declare i32 @vbv_object_load(ptr, ptr, i32)
declare i32 @create_object(ptr, ptr)
declare i32 @vbv_test_assert(ptr, i32, i32, ptr, i32, i32, i32, ptr)
%vba.variant = type { i16, i16, i16, i16, i64, i64 }
%vba.element = type { ptr, ptr, %vba.variant }
%vba.enumerator = type { ptr, i64, i32, i16, i16 }
declare void @vbv_each_clear(ptr)
declare void @vbv_err_capture(i32, ptr) cold nounwind
declare void @vbv_err_raise_failure(i32, ptr) cold nounwind
declare void @vbv_err_clear()
declare void @vbv_err_reset()
declare i32 @vbv_err_raise(ptr, ptr, ptr, ptr, ptr, ptr, ptr)
declare i32 @vbv_err_get(ptr, i32)
declare i32 @vbv_err_set(i32, ptr, ptr)
declare i32 @vbv_variant_load(ptr, ptr)
declare i32 @vbv_variant_load_field(ptr, ptr)
declare i32 @vbv_variant_store(ptr, ptr, ptr)
declare void @vbv_variant_clear(ptr)
declare i32 @vbv_variant_copy_from_string(ptr, ptr)
declare i32 @vbv_variant_box_object(ptr, ptr)
declare i32 @vbv_variant_object(ptr, ptr)
declare i32 @vbv_variant_to(ptr, ptr, i32, ptr)
declare i32 @vbv_variant_add(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_subtract(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_multiply(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_divide(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_concat(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_integer_divide(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_modulo(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_power(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_like(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_like_text(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_bitwise_and(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_bitwise_or(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_bitwise_xor(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_bitwise_eqv(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_bitwise_imp(ptr, ptr, ptr, ptr)
declare i32 @vbv_variant_negate(ptr, ptr, ptr)
declare i32 @vbv_variant_bitwise_not(ptr, ptr, ptr)
declare i32 @vbv_variant_query(ptr, i32)
declare i32 @vbv_variant_query_at(ptr, ptr, i32, ptr, ptr)
declare i32 @vbv_variant_len(ptr, ptr, i32, ptr)
declare i32 @vbv_string_pointer(ptr,ptr,ptr,ptr, ptr)
declare i32 @vbv_string_align_width(ptr, ptr, i32)
declare i32 @vbv_string_align(ptr, ptr, i32, i32)
declare i32 @vbv_array_copy_compiled(ptr, ptr, ptr)
declare i32 @vbv_array_store_compiled(ptr, ptr, ptr)
declare void @vbv_array_clear_compiled(ptr, ptr)
declare i32 @vbv_array_box_compiled(ptr, ptr, ptr)
declare i32 @vbv_array_erase_compiled(ptr, ptr)
declare i32 @vbv_object_array_unbox(ptr, ptr, ptr)
declare i32 @vbv_array_unbox(ptr, ptr, i32)
declare i32 @vbv_array_redim_variant(ptr, i32, ptr, i32, i32, ptr)
declare i32 @vbv_array_erase_variant(ptr)
declare i32 @vbv_array_bound_variant(ptr, ptr, i32, i32)
declare ptr @vbv_variant_element_address(ptr)
declare void @vbv_element_clear(ptr)
declare i32 @vbv_condition(ptr, ptr, ptr)
declare i32 @vbv_variant_compare(ptr, ptr, ptr, i32, i32, ptr)
declare i32 @vbv_for_value(ptr, ptr, ptr, ptr, ptr, ptr)
declare i32 @vbv_for_test(ptr, ptr, ptr, ptr)
`

// objectVariantTag is Automation's VT_DISPATCH: object references are COM
// interface pointers.
const objectVariantTag = 9

// boxNumber copies a typed scalar into a Variant. Boxing preserves Date bits
// without a range conversion; typed Booleans normalize to 0/-1. A Variant
// snapshot uses its own copy path and preserves noncanonical Boolean payloads.
func (m *module) boxNumber(status, out string, t ir.Type, value, suffix string) (lines []string, fallible bool) {
	tag, scalar := m.variantTag(t), m.scalar(t)
	payload := "%box.payload" + suffix
	lines = []string{
		fmt.Sprintf("store %%vba.variant zeroinitializer, ptr %s, align 1", out),
		fmt.Sprintf("%s = getelementptr inbounds i8, ptr %s, i64 8", payload, out),
	}
	if t.Scalar == ir.Boolean {
		truth, normalized := "%box.truth"+suffix, "%box.boolean"+suffix
		lines = append(lines, fmt.Sprintf("%s = icmp ne i16 %s, 0", truth, value), fmt.Sprintf("%s = sext i1 %s to i16", normalized, truth))
		value = normalized
	}
	return append(lines,
		fmt.Sprintf("store %s %s, ptr %s, align 1", scalar, value, payload),
		fmt.Sprintf("store i16 %d, ptr %s, align 1", tag, out),
	), false
}

func variantTag(t ir.Type) int {
	if ir.IsObject(t) {
		return objectVariantTag
	}
	if ir.Array(t) {
		return 8192 | variantTag(ir.ElementType(t))
	}
	switch t.Scalar {
	case ir.Record:
		return 36
	case ir.Boolean:
		return 11
	case ir.Byte:
		return 17
	case ir.Integer:
		return 2
	case ir.Long:
		return 3
	case ir.LongLong, ir.LongPtr:
		return 20
	case ir.Single:
		return 4
	case ir.Double:
		return 5
	case ir.Date:
		return 7
	case ir.Currency:
		return 6
	case ir.String, ir.FixedString:
		return 8
	case ir.Variant:
		return 12
	}
	panic("unverified Variant tag")
}

func (f *function) pending(in ir.Instruction) {
	name := valueName(in.ID)
	condition := fmt.Sprintf("%%failed%d", in.ID)
	f.line("%s = icmp ne i32 %s, 0", condition, name)
	callSlot := ""
	if in.Type.Scalar != ir.Void {
		callSlot = fmt.Sprintf("%%call%d", in.ID)
	}
	f.results[in.ID] = result{condition: condition, status: name, callSlot: callSlot, source: in.Source, recordError: true}
}

// variantBinary calls the named runtime entry for resolved Variant operands.
// Typed operands reach it already boxed by OpBox.
func (f *function) variantBinary(in ir.Instruction) {
	callee := map[ir.Op]string{
		ir.OpAdd:           "vbv_variant_add",
		ir.OpSubtract:      "vbv_variant_subtract",
		ir.OpMultiply:      "vbv_variant_multiply",
		ir.OpDivide:        "vbv_variant_divide",
		ir.OpConcat:        "vbv_variant_concat",
		ir.OpIntegerDivide: "vbv_variant_integer_divide",
		ir.OpModulo:        "vbv_variant_modulo",
		ir.OpPower:         "vbv_variant_power",
		ir.OpLike:          "vbv_variant_like",
		ir.OpAnd:           "vbv_variant_bitwise_and",
		ir.OpOr:            "vbv_variant_bitwise_or",
		ir.OpXor:           "vbv_variant_bitwise_xor",
		ir.OpEqv:           "vbv_variant_bitwise_eqv",
		ir.OpImp:           "vbv_variant_bitwise_imp",
	}[in.Op]
	if callee == "" {
		panic("unverified Variant binary operation")
	}
	if in.Op == ir.OpLike && in.TextCompare {
		callee = "vbv_variant_like_text"
	}
	locale := f.locale(in)
	f.line("%s = call i32 @%s(ptr %%call%d, ptr %s, ptr %s, %s)", valueName(in.ID), callee, in.ID, f.memory[in.Args[0]], f.memory[in.Args[1]], locale)
	f.pending(in)
}

func (f *function) variantInstruction(in ir.Instruction, args []operand) operand {
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	switch in.Op {
	case ir.OpLoadManaged:
		if ir.IsObject(in.Type) {
			if class := f.procedure.Slots[in.Slot-1].AutoClass; class != 0 {
				f.line("%s = call i32 @vbv_class_load(ptr %%call%d, ptr %s, ptr @vba.class.type%d, ptr %%error)", name, in.ID, f.slots[in.Slot], class)
			} else {
				f.line("%s = call i32 @vbv_object_load(ptr %%call%d, ptr %s, i32 %d)", name, in.ID, f.slots[in.Slot], f.procedure.Slots[in.Slot-1].AutoNew)
			}
		} else if in.Type.Scalar == ir.Record {
			f.loadRecord(name, fmt.Sprintf("%%call%d", in.ID), f.slots[in.Slot], in.Type.Record)
		} else if ir.Array(in.Type) {
			f.line("%%array.loaded%d = load ptr, ptr %s, align 1", in.ID, f.slots[in.Slot])
			f.line("%s = call i32 @vbv_array_copy_compiled(ptr %%call%d, ptr %%array.loaded%d, ptr %s)", name, in.ID, in.ID, f.module.arrayOperations(in.Type))
		} else if in.Type.Scalar == ir.String {
			f.loadString(name, fmt.Sprintf("%%call%d", in.ID), f.slots[in.Slot])
		} else if in.Type.Scalar == ir.Variant {
			f.line("%s = call i32 @vbv_variant_load(ptr %%call%d, ptr %s)", name, in.ID, f.slots[in.Slot])
		}
		f.pending(in)
	case ir.OpStoreManaged:
		if ir.IsObject(args[0].typ) {
			f.line("%s = call i32 @vbv_object_store(ptr %s, ptr %s)", name, f.slots[in.Slot], args[0].text)
		} else if args[0].typ.Scalar == ir.Record {
			f.storePlainRecord(in, f.slots[in.Slot], 0)
		} else if ir.Array(args[0].typ) {
			f.storeArray(in, f.slots[in.Slot], 0, args[0])
		} else if args[0].typ.Scalar == ir.Variant {
			f.line("%s = call i32 @vbv_variant_store(ptr %s, ptr %s, %s)", name, f.slots[in.Slot], f.memory[in.Args[0]], f.locale(in))
		} else if in.MovesArg(0) {
			f.moveString(in, f.slots[in.Slot], 0)
		} else {
			f.line("%s = call i32 @vba.str.assign(ptr %s, %%vba.string %s)", name, f.slots[in.Slot], args[0].text)
		}
		f.pending(in)
	case ir.OpBox:
		if ir.IsObject(args[0].typ) {
			f.line("%s = call i32 @vbv_variant_box_object(ptr %%call%d, ptr %s)", name, in.ID, args[0].text)
		} else if ir.Array(args[0].typ) {
			f.line("%s = call i32 @vbv_array_box_compiled(ptr %%call%d, ptr %s, ptr %s)", name, in.ID, args[0].text, f.module.arrayOperations(args[0].typ))
		} else if args[0].typ.Scalar == ir.String {
			f.line("%s = call i32 @vbv_variant_copy_from_string(ptr %%call%d, ptr %s)", name, in.ID, f.memory[in.Args[0]])
		} else {
			slot := fmt.Sprintf("%%call%d", in.ID)
			lines, fallible := f.module.boxNumber(name, slot, args[0].typ, args[0].text, fmt.Sprint(in.ID))
			for _, line := range lines {
				f.line("%s", line)
			}
			if !fallible {
				f.results[in.ID] = result{condition: "false", callSlot: slot, source: in.Source}
				break
			}
		}
		f.pending(in)
	case ir.OpUnbox:
		source := f.memory[in.Args[0]]
		if args[0].typ.Form == ir.Reference {
			source = args[0].text
		}
		if ir.IsObject(in.Type) {
			f.line("%s = call i32 @vbv_variant_object(ptr %%call%d, ptr %s)", name, in.ID, source)
		} else if in.Type.Scalar == ir.ArrayObject {
			f.line("%s = call i32 @vbv_object_array_unbox(ptr %%call%d, ptr %s, ptr %s)", name, in.ID, source, objectArrayPointer(in.Type))
		} else if ir.Array(in.Type) {
			f.line("%s = call i32 @vbv_array_unbox(ptr %%call%d, ptr %s, i32 %d)", name, in.ID, source, f.module.variantTag(ir.ElementType(in.Type)))
		} else {
			f.line("%s = call i32 @vbv_variant_to_at(ptr %%call%d, ptr %s, i32 %d,ptr %%error, %s)", name, in.ID, source, f.module.variantTag(in.Type), f.locale(in))
		}
		f.pending(in)
	case ir.OpStrPtr:
		if args[0].typ.Scalar == ir.FixedString {
			f.results[in.ID] = result{condition: "false", status: "0", direct: true, value: fmt.Sprintf("%%fixed.pointer%d", in.ID), source: in.Source}
			f.line("%%fixed.pointer%d = ptrtoint ptr %s to %s", in.ID, args[0].text, f.scalar(in.Type))
			break
		}
		if args[0].typ.Scalar == ir.String {
			f.line("%%string.data%d = load ptr, ptr %s, align 1", in.ID, args[0].text)
			f.line("%%string.pointer%d = ptrtoint ptr %%string.data%d to %s", in.ID, in.ID, f.scalar(in.Type))
			f.results[in.ID] = result{condition: "false", status: "0", direct: true, value: fmt.Sprintf("%%string.pointer%d", in.ID), source: in.Source}
			break
		}
		f.line("%s = call i32 @vbv_string_pointer(ptr %%call%d, ptr %s, ptr %s, ptr %%error, %s)", name, in.ID, args[0].text, args[1].text, f.locale(in))
		f.pending(in)
	case ir.OpVariantRef, ir.OpCallBorrowReference:
		tag := 0x4000 | f.module.variantTag(args[0].typ)
		address := args[0].text
		if in.Type.Scalar == ir.BorrowedVariantHeader && ir.Array(args[0].typ) {
			address = f.prepareArrayArgument(in, 0, args[0])
		}
		f.line("%%alias.address%d = ptrtoint ptr %s to i64", in.ID, address)
		f.line("%%alias%d = insertvalue %%vba.variant %s, i64 %%alias.address%d, 4", in.ID, f.module.variantLiteral(int64(tag), 0), in.ID)
		alias := fmt.Sprintf("%%alias%d", in.ID)
		if in.Type.Scalar == ir.BorrowedVariantHeader {
			value.text = alias
		} else {
			f.line("store %%vba.variant %s, ptr %%reference%d, align 1", alias, in.ID)
			value.text = fmt.Sprintf("%%reference%d", in.ID)
		}
	case ir.OpVarType, ir.OpIsEmpty, ir.OpIsNull, ir.OpIsMissing, ir.OpIsArray:
		op := map[ir.Op]int{ir.OpVarType: 1, ir.OpIsEmpty: 2, ir.OpIsNull: 3, ir.OpIsMissing: 4, ir.OpIsArray: 5}[in.Op]
		input := f.memory[in.Args[0]]
		if args[0].typ.Form == ir.Reference {
			input = args[0].text
		}
		if in.Type.IsResult() {
			f.line("%s = call i32 @vbv_variant_query_at(ptr %%call%d, ptr %s, i32 %d, ptr %%error, %s)", name, in.ID, input, op, f.locale(in))
			f.pending(in)
			break
		}
		f.line("%%query%d = call i32 @vbv_variant_query(ptr %s, i32 %d)", in.ID, input, op)
		f.line("%s = trunc i32 %%query%d to i16", name, in.ID)
	}
	return value
}

// Ownership acquisition/return can fail outside a source statement. Statement
// zero identifies the activation boundary; the caller handles its call region.
func (f *function) activationCheck(label, status string, source ir.Source, regions ...*ir.Statement) {
	f.line("%%%s.failed = icmp ne i32 %s, 0", label, status)
	if f.module.errors && len(regions) > 0 {
		f.failOrigin(regions[0], "%"+label+".failed", status, source.Range.Pos(), origin{capture: "vbv_err_capture", record: true}, label+".success")
		f.current = f.newBlock(label + ".success")
		return
	}
	f.current.branch("%"+label+".failed", label+".failure", label+".success")
	f.current = f.newBlock(label + ".failure")
	var statement ir.StatementID
	if len(regions) > 0 {
		statement = regions[0].ID
	}
	f.recordError(label+".error", status, f.procedure.ID, statement, source.Range.Pos())
	if f.module.errors {
		f.line("call void @vbv_err_capture(i32 %s, ptr @vba.err.source%d)", status, f.procedure.ID)
	}
	f.propagate(status)
	f.current = f.newBlock(label + ".success")
}
