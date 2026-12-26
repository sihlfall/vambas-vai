package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) typedTextConvert(in ir.Instruction, a operand) {
	names := map[ir.Scalar]string{
		ir.Boolean: "boolean", ir.Byte: "byte", ir.Integer: "integer", ir.Long: "long",
		ir.LongLong: "longlong", ir.Single: "single", ir.Double: "double",
		ir.Currency: "currency", ir.Date: "date",
	}
	fromString := a.typ.Scalar == ir.String
	scalar := a.typ.Scalar
	if fromString {
		scalar = in.Type.Scalar
	}
	if scalar == ir.LongPtr {
		scalar = ir.LongLong
		if f.module.target.pointerBits == 32 {
			scalar = ir.Long
		}
	}
	callee := "vbv_" + names[scalar] + "_to_string"
	argument := f.scalar(a.typ) + " " + a.text
	parameter := f.scalar(a.typ)
	// The C ABI extends narrow arguments on x86 and on SysV x64. The
	// runtime may use the complete register when formatting the value.
	if !f.module.target.windows() || f.module.target.pointerBits == 32 {
		switch a.typ.Scalar {
		case ir.Byte:
			parameter += " zeroext"
		case ir.Boolean, ir.Integer:
			parameter += " signext"
		}
		argument = parameter + " " + a.text
	}
	if fromString {
		callee = "vbv_string_to_" + names[scalar]
		argument = "ptr " + f.memory[in.Args[0]]
		parameter = "ptr"
	}
	locale := f.locale(in)
	f.module.intrinsics[callee] = fmt.Sprintf("declare i32 @%s(ptr, %s, ptr)", callee, parameter)
	f.line("%s = call i32 @%s(ptr %%call%d, %s, %s)", valueName(in.ID), callee, in.ID, argument, locale)
	f.pending(in)
}
