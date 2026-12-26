package llvm

import (
	"fmt"
	"strconv"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) wideConvert(in ir.Instruction, args []operand) operand {
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	from, to := f.scalar(args[0].typ), f.scalar(in.Type)
	if f.module.target.pointerBits == 32 && args[0].typ.Scalar == ir.Variant && in.Type.Scalar == ir.LongPtr {
		f.line("%s = call i32 @vbv_variant_to_at(ptr %%call%d, ptr %s, i32 3, ptr %%error, %s)", name, in.ID, f.memory[in.Args[0]], f.locale(in))
		f.pending(in)
		return value
	}
	if args[0].typ.Scalar == ir.Variant || in.Type.Scalar == ir.String {
		helper, argument := "vbv_wide_from_variant", "ptr "+f.memory[in.Args[0]]
		declaration := "declare i32 @vbv_wide_from_variant(ptr, ptr, ptr)"
		if in.Type.Scalar == ir.String {
			helper = "vbv_wide_to_string"
			input := args[0].text
			if from == "i32" {
				input = fmt.Sprintf("%%wide.string%d", in.ID)
				f.line("%s = sext i32 %s to i64", input, args[0].text)
			}
			argument = "i64 " + input + ", " + f.locale(in)
			declaration = "declare i32 @vbv_wide_to_string(ptr, i64, ptr)"
		}
		if in.Type.Scalar != ir.String {
			argument += ", " + f.locale(in)
		}
		f.module.intrinsics[helper] = declaration
		f.line("%s = call i32 @%s(ptr %%call%d, %s)", name, helper, in.ID, argument)
		f.pending(in)
		return value
	}
	if ir.Floating(in.Type) || ir.Floating(args[0].typ) {
		return f.floatConvert(in, args)
	}
	fromBits, _ := strconv.Atoi(from[1:])
	toBits, _ := strconv.Atoi(to[1:])
	if in.Type.Scalar == ir.Boolean {
		f.line("%%wide.truth%d = icmp ne %s %s, 0", in.ID, from, args[0].text)
		f.line("%s = sext i1 %%wide.truth%d to i16", name, in.ID)
	} else if from == to {
		value.text = args[0].text
		if in.Type.IsResult() {
			f.results[in.ID] = result{condition: "false", value: args[0].text, direct: true, source: in.Source}
		}
	} else if toBits > fromBits {
		op := "sext"
		if args[0].typ.Scalar == ir.Byte {
			op = "zext"
		}
		f.line("%s = %s %s %s to %s", name, op, from, args[0].text, to)
	} else {
		extend := "sext"
		if in.Type.Scalar == ir.Byte {
			extend = "zext"
		}
		f.line("%%narrow%d = trunc %s %s to %s", in.ID, from, args[0].text, to)
		f.line("%%roundtrip%d = %s %s %%narrow%d to %s", in.ID, extend, to, in.ID, from)
		condition := fmt.Sprintf("%%overflow%d", in.ID)
		f.line("%s = icmp ne %s %s, %%roundtrip%d", condition, from, args[0].text, in.ID)
		f.results[in.ID] = result{condition: condition, status: "6", value: fmt.Sprintf("%%narrow%d", in.ID), direct: true, source: in.Source, recordError: true}
	}
	return value
}

func (f *function) wideDivision(in ir.Instruction, args []operand) {
	id := in.ID
	typ, minimum := f.scalar(in.Type), "-9223372036854775808"
	if typ == "i32" {
		minimum = "-2147483648"
	}
	f.line("%%div.zero%d = icmp eq %s %s, 0", id, typ, args[1].text)
	f.line("%%div.minimum%d = icmp eq %s %s, %s", id, typ, args[0].text, minimum)
	f.line("%%div.minusone%d = icmp eq %s %s, -1", id, typ, args[1].text)
	f.line("%%div.overflow%d = and i1 %%div.minimum%d, %%div.minusone%d", id, id, id)
	f.line("%%div.unsafe%d = or i1 %%div.zero%d, %%div.overflow%d", id, id, id)
	f.line("%%div.safe%d = select i1 %%div.unsafe%d, %s 1, %s %s", id, id, typ, typ, args[1].text)
	op, condition := "sdiv", fmt.Sprintf("%%div.unsafe%d", id)
	if in.Op == ir.OpModulo {
		op = "srem"
		condition = fmt.Sprintf("%%div.zero%d", id)
	}
	f.line("%%div.value%d = %s %s %s, %%div.safe%d", id, op, typ, args[0].text, id)
	status := fmt.Sprintf("%%div.status%d", id)
	f.line("%s = select i1 %%div.zero%d, i32 11, i32 6", status, id)
	f.results[id] = result{condition: condition, status: status, value: fmt.Sprintf("%%div.value%d", id), direct: true, source: in.Source, recordError: true}
}
