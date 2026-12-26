package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) byRefVariantAssignment(in ir.Instruction, args []operand) {
	rhs := args[1]
	suffix := map[ir.Scalar]string{
		ir.Boolean: "boolean", ir.Byte: "byte", ir.Integer: "integer", ir.Long: "long",
		ir.LongLong: "longlong", ir.LongPtr: "longlong", ir.Single: "single", ir.Double: "double",
		ir.Currency: "currency", ir.Date: "date", ir.String: "string", ir.Variant: "variant",
		ir.Object: "object", ir.ObjectDeclaredAs: "object", ir.ObjectViewOf: "object", ir.ObjectInstanceOf: "object",
	}[rhs.typ.Scalar]
	if rhs.typ.Scalar == ir.LongPtr && f.module.target.pointerBits == 32 {
		suffix = "long"
	}
	mode := "let"
	if in.Op == ir.OpSetByRefVariant {
		mode = "set"
	}
	helper := "vbv_" + mode + "_byref_variant_from_" + suffix
	t, value := f.scalar(rhs.typ), rhs.text
	if rhs.typ.Scalar == ir.Variant {
		t, value = "ptr", f.memory[in.Args[1]]
	} else if rhs.typ.Scalar == ir.String {
		f.line("%%rhs.bstr%d = extractvalue %%vba.string %s, 0", in.ID, value)
		t, value = "ptr", fmt.Sprintf("%%rhs.bstr%d", in.ID)
	}
	f.module.intrinsics[helper] = fmt.Sprintf("declare i32 @%s(ptr,%s,ptr,ptr)", helper, t)
	f.line("store i32 0, ptr %%rhs.consumed%d", in.ID)
	f.line("%s = call i32 @%s(ptr %s, %s %s, ptr %%rhs.consumed%d, %s)", valueName(in.ID), helper, args[0].text, t, value, in.ID, f.locale(in))
	if ir.Managed(rhs.typ) {
		// This adjustment is part of the IR operation's conditional-consumption
		// contract and precedes Try on both success and failure paths. No retain
		// or release occurs here; failure leaves the original owner for cleanup.
		f.line("%%rhs.taken%d = load i32, ptr %%rhs.consumed%d", in.ID, in.ID)
		f.line("%%rhs.moved%d = icmp ne i32 %%rhs.taken%d, 0", in.ID, in.ID)
		f.line("%%rhs.remaining%d = select i1 %%rhs.moved%d, %s %s, %s %s", in.ID, in.ID, f.scalar(rhs.typ), zero(rhs.typ), f.scalar(rhs.typ), rhs.text)
		f.line("store %s %%rhs.remaining%d, ptr %s, align 1", f.scalar(rhs.typ), in.ID, f.memory[in.Args[1]])
	}
	f.pending(in)
}
