package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) singleConvert(in ir.Instruction, a operand) operand {
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	if a.typ == ir.SuccessType(in.Type) {
		if !in.Type.IsResult() {
			value.text = a.text
			return value
		}
		condition, _ := f.signalingNaN(in.ID, a.typ, a.text)
		f.results[in.ID] = result{condition: condition, value: a.text, direct: true, source: in.Source}
		return value
	}
	if a.typ.Scalar == ir.Currency {
		f.currencyToSingle(in, a)
		return value
	}
	if in.Type.Scalar == ir.Currency {
		// A binary32 significand times 10000 (625 * 16) needs at most 34
		// significant bits. Binary64 represents this product exactly, including
		// subnormals, so the shared rounded i64 cast rounds only once.
		f.line("%%currency.source%d = fpext float %s to double", in.ID, a.text)
		scaled := fmt.Sprintf("%%currency.scaled%d", in.ID)
		f.line("%s = fmul double %%currency.source%d, 1.000000e+04", scaled, in.ID)
		return f.floatConvert(in, []operand{{typ: ir.Type{Scalar: ir.Double}, text: scaled}})
	}
	if in.Type.Scalar == ir.Date {
		wide := fmt.Sprintf("%%date.single%d", in.ID)
		f.line("%s = fpext float %s to double", wide, a.text)
		f.line("%%date.lower%d = fcmp ogt double %s, -6.574350e+05", in.ID, wide)
		f.line("%%date.upper%d = fcmp olt double %s, 2.958466e+06", in.ID, wide)
		f.line("%%date.valid%d = and i1 %%date.lower%d, %%date.upper%d", in.ID, in.ID, in.ID)
		condition := fmt.Sprintf("%%date.overflow%d", in.ID)
		f.line("%s = xor i1 %%date.valid%d, true", condition, in.ID)
		f.results[in.ID] = result{condition: condition, value: wide, direct: true, source: in.Source}
		return value
	}
	if a.typ.Scalar == ir.Date {
		a.typ.Scalar = ir.Double
		value := f.floatConvert(in, []operand{a})
		invalid := f.nonfinite(in.ID, a.typ, a.text)
		condition := fmt.Sprintf("%%date.single.invalid%d", in.ID)
		r := f.results[in.ID]
		f.line("%s = or i1 %s, %s", condition, r.condition, invalid)
		r.condition = condition
		f.results[in.ID] = r
		return value
	}
	return f.floatConvert(in, []operand{a})
}

func (f *function) currencyToSingle(in ir.Instruction, a operand) {
	f.module.intrinsics["vbv_currency_to_single"] = "declare float @vbv_currency_to_single(i64) memory(none) nounwind willreturn"
	f.line("%s = call float @vbv_currency_to_single(i64 %s)", valueName(in.ID), a.text)
}
