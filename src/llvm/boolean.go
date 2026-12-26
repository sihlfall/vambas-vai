package llvm

import (
	"fmt"
	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) booleanConvert(in ir.Instruction, a operand) operand {
	name, typ := valueName(in.ID), f.scalar(in.Type)
	value := operand{text: name, typ: in.Type}
	switch in.Type.Scalar {
	case ir.Boolean, ir.Integer:
		value.text = a.text
	case ir.Byte, ir.Currency:
		// These conversions interpret any nonzero Boolean as True. Byte uses
		// 255; Currency stores -1 scaled by 10,000.
		f.line("%%truth%d = icmp ne i16 %s, 0", in.ID, a.text)
		truth := "255"
		if in.Type.Scalar == ir.Currency {
			truth = "-10000"
		}
		f.line("%s = select i1 %%truth%d, %s %s, %s 0", name, in.ID, typ, truth, typ)
	case ir.Long, ir.LongLong, ir.LongPtr:
		f.line("%s = sext i16 %s to %s", name, a.text, typ)
	case ir.Single, ir.Double, ir.Date:
		f.line("%s = sitofp i16 %s to %s", name, a.text, typ)
	default:
		panic("unverified Boolean conversion")
	}
	return value
}

func (f *function) toBooleanConvert(in ir.Instruction, a operand) operand {
	name, typ := valueName(in.ID), f.scalar(a.typ)
	value := operand{text: name, typ: in.Type}
	op, zero := "icmp ne", "0"
	if ir.Floating(a.typ) || a.typ.Scalar == ir.Date {
		// Unordered-or-not-equal includes NaN; both signed zeros are False.
		op, zero = "fcmp une", "0.000000e+00"
	}
	f.line("%%truth%d = %s %s %s, %s", in.ID, op, typ, a.text, zero)
	f.line("%s = sext i1 %%truth%d to i16", name, in.ID)
	if ir.Floating(a.typ) {
		condition := fmt.Sprintf("%%boolean.nan%d", in.ID)
		f.line("%s = fcmp uno %s %s, %s", condition, typ, a.text, a.text)
		f.results[in.ID] = result{condition: condition, value: name, direct: true, source: in.Source}
	}
	return value
}
