package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) doubleConvert(in ir.Instruction, a operand) operand {
	value := operand{text: valueName(in.ID), typ: in.Type}
	if a.typ.Scalar == ir.Currency {
		f.currencyToDouble(in, a)
	} else if in.Type.Scalar == ir.Currency {
		f.doubleToCurrency(in, a)
	} else if in.Type.Scalar == ir.Date {
		n := func(s string) string { return fmt.Sprintf("%%date.double.%s%d", s, in.ID) }
		f.line("%s = fcmp ogt double %s, -6.574350e+05", n("lower"), a.text)
		f.line("%s = fcmp olt double %s, 2.958466e+06", n("upper"), a.text)
		f.line("%s = and i1 %s, %s", n("valid"), n("lower"), n("upper"))
		f.line("%s = xor i1 %s, true", n("overflow"), n("valid"))
		f.results[in.ID] = result{condition: n("overflow"), value: a.text, direct: true, source: in.Source}
	} else if in.Type.Scalar == ir.Double && a.typ.Scalar == ir.Date {
		f.results[in.ID] = result{condition: f.nonfinite(in.ID, a.typ, a.text), value: a.text, direct: true, source: in.Source}
	} else if in.Type.Scalar == ir.Double && a.typ.Scalar == ir.Double {
		if !in.Type.IsResult() {
			value.text = a.text
			return value
		}
		signaling, _ := f.signalingNaN(in.ID, a.typ, a.text)
		f.results[in.ID] = result{condition: signaling, value: a.text, direct: true, source: in.Source}
	} else {
		return f.floatConvert(in, []operand{a})
	}
	return value
}

func (f *function) currencyToDouble(in ir.Instruction, a operand) {
	f.module.intrinsics["vbv_currency_to_double"] = "declare double @vbv_currency_to_double(i64) memory(none) nounwind willreturn"
	f.line("%s = call double @vbv_currency_to_double(i64 %s)", valueName(in.ID), a.text)
}

func (f *function) doubleToCurrency(in ir.Instruction, a operand) {
	n := func(s string) string { return fmt.Sprintf("%%double.currency.%s%d", s, in.ID) }
	// These are the innermost representable Doubles at the exact Currency
	// endpoints. The next outward values (ending in .625) are out of range.
	f.line("%s = fcmp oge double %s, %s", n("lower"), a.text, floatingLiteral(-922337203685477.5))
	f.line("%s = fcmp ole double %s, %s", n("upper"), a.text, floatingLiteral(922337203685477.5))
	f.line("%s = and i1 %s, %s", n("valid"), n("lower"), n("upper"))
	f.line("%s = xor i1 %s, true", n("overflow"), n("valid"))
	f.module.intrinsics["vbv_double_to_currency_unchecked"] = "declare i64 @vbv_double_to_currency_unchecked(double) memory(none) nounwind willreturn"
	f.results[in.ID] = result{
		condition:  n("overflow"),
		conversion: fmt.Sprintf("call i64 @vbv_double_to_currency_unchecked(double %s)", a.text),
		source:     in.Source,
	}
}
