package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (f *function) scalarNumericTextInstruction(in ir.Instruction, a operand) {
	op := 3
	if in.Library == stdlib.Hex || in.Library == stdlib.HexString {
		op = 1
	}
	if in.Library == stdlib.Oct || in.Library == stdlib.OctString {
		op = 2
	}
	integral, floating := "0", "0.000000e+00"
	if ir.Floating(a.typ) || a.typ.Scalar == ir.Date {
		floating = a.text
		if a.typ.Scalar == ir.Single {
			floating = fmt.Sprintf("%%text.float.%d", in.ID)
			f.line("%s = fpext float %s to double", floating, a.text)
		}
	} else if a.typ.Scalar == ir.Currency || f.scalar(a.typ) == "i64" {
		integral = a.text
	} else {
		integral = fmt.Sprintf("%%text.integer.%d", in.ID)
		extend := "sext"
		if a.typ.Scalar == ir.Byte {
			extend = "zext"
		}
		f.line("%s = %s %s %s to i64", integral, extend, f.scalar(a.typ), a.text)
	}
	if in.Library == stdlib.Error || in.Library == stdlib.ErrorString {
		f.module.intrinsics["vbv_error_value"] = "declare i32 @vbv_error_value(ptr, i64, double, i32, ptr)"
		f.line("%s = call i32 @vbv_error_value(ptr %%call%d, i64 %s, double %s, i32 %d, %s)", valueName(in.ID), in.ID, integral, floating, f.module.variantTag(a.typ), f.locale(in))
	} else {
		f.module.intrinsics["vbv_numeric_text_value"] = "declare i32 @vbv_numeric_text_value(ptr, i64, double, i32, i32, ptr)"
		f.line("%s = call i32 @vbv_numeric_text_value(ptr %%call%d, i64 %s, double %s, i32 %d, i32 %d, %s)", valueName(in.ID), in.ID, integral, floating, f.module.variantTag(a.typ), op, f.locale(in))
	}
	f.pending(in)
}
