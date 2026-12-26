package llvm

import (
	"fmt"
	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) fixedStringConvert(in ir.Instruction, source operand) {
	if in.Type.Scalar == ir.FixedString {
		f.module.intrinsics["vbv_fixed_string_from_view"] = "declare void @vbv_fixed_string_from_view(ptr,i32,ptr)"
		f.line("call void @vbv_fixed_string_from_view(ptr %s, i32 %d, ptr %s)", f.memory[in.ID], in.Type.StringLength, f.memory[in.Args[0]])
		f.line("%s = load %s, ptr %s, align 1", valueName(in.ID), f.scalar(in.Type), f.memory[in.ID])
		return
	}
	view := fmt.Sprintf("%%fixed.view.value%d", in.ID)
	if in.Type.Scalar == ir.StringView {
		view = valueName(in.ID)
	}
	f.line("%s = insertvalue %%vba.string.view { i32 %d, ptr null }, ptr %s, 1", view, source.typ.StringLength, f.memory[in.Args[0]])
	if in.Type.Scalar == ir.StringView {
		return
	}
	f.line("%s = call i32 @vba.str.from.view(ptr %%call%d, %%vba.string.view %s)", valueName(in.ID), in.ID, view)
	f.pending(in)
}
