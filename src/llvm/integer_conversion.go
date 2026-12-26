package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) integerConvert(in ir.Instruction, a operand) operand {
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	if a.typ == ir.SuccessType(in.Type) {
		value.text = a.text
		return value
	}
	if a.typ.Scalar == ir.Currency {
		f.currencyToInteger(in, a)
		return value
	}
	if in.Type.Scalar == ir.Currency {
		extend := "sext"
		if a.typ.Scalar == ir.Byte {
			extend = "zext"
		}
		f.line("%%scaled.integer%d = %s %s %s to i64", in.ID, extend, f.scalar(a.typ), a.text)
		f.line("%s = mul i64 %%scaled.integer%d, 10000", name, in.ID)
		return value
	}
	if in.Type.Scalar == ir.Date {
		if a.typ.Scalar == ir.Long {
			// Integral Date serials must lie in -657434..2958465. The
			// unsigned offset check also rejects signed wraparound values.
			f.line("%%date.offset%d = add i32 %s, 657434", in.ID, a.text)
			condition := fmt.Sprintf("%%date.overflow%d", in.ID)
			f.line("%s = icmp ugt i32 %%date.offset%d, 3615899", condition, in.ID)
			f.results[in.ID] = result{condition: condition, conversion: fmt.Sprintf("sitofp i32 %s to double", a.text), source: in.Source}
			return value
		}
		cast := "sitofp"
		if a.typ.Scalar == ir.Byte {
			cast = "uitofp"
		}
		f.line("%s = %s %s %s to double", name, cast, f.scalar(a.typ), a.text)
		return value
	}
	if a.typ.Scalar == ir.Date {
		// Date-to-numeric coercion uses its standard Double representation.
		a.typ.Scalar = ir.Double
	}
	if ir.Floating(a.typ) || ir.Floating(in.Type) {
		return f.floatConvert(in, []operand{a})
	}
	if in.Type.Scalar == ir.Byte {
		// One unsigned comparison rejects both negative values and >255.
		condition := fmt.Sprintf("%%overflow%d", in.ID)
		f.line("%s = icmp ugt %s %s, 255", condition, f.scalar(a.typ), a.text)
		f.results[in.ID] = result{condition: condition, conversion: fmt.Sprintf("trunc %s %s to i8", f.scalar(a.typ), a.text), source: in.Source}
		return value
	}
	// The existing integer-width converter also handles i8/i16/i32 endpoints.
	return f.wideConvert(in, []operand{a})
}

func (f *function) currencyToInteger(in ir.Instruction, a operand) {
	id := in.ID
	// The remainder is in -9999..9999, so negation is safe even when the
	// original Currency payload is INT64_MIN. Round exactly, ties to even.
	f.line("%%quotient%d = sdiv i64 %s, 10000", id, a.text)
	f.line("%%remainder%d = srem i64 %s, 10000", id, a.text)
	f.line("%%negative%d = icmp slt i64 %%remainder%d, 0", id, id)
	f.line("%%negated.remainder%d = sub i64 0, %%remainder%d", id, id)
	f.line("%%magnitude%d = select i1 %%negative%d, i64 %%negated.remainder%d, i64 %%remainder%d", id, id, id, id)
	f.line("%%above.half%d = icmp ugt i64 %%magnitude%d, 5000", id, id)
	f.line("%%half%d = icmp eq i64 %%magnitude%d, 5000", id, id)
	f.line("%%odd.bit%d = and i64 %%quotient%d, 1", id, id)
	f.line("%%odd%d = icmp ne i64 %%odd.bit%d, 0", id, id)
	f.line("%%odd.half%d = and i1 %%half%d, %%odd%d", id, id, id)
	f.line("%%round%d = or i1 %%above.half%d, %%odd.half%d", id, id, id)
	f.line("%%direction%d = select i1 %%negative%d, i64 -1, i64 1", id, id)
	f.line("%%step%d = select i1 %%round%d, i64 %%direction%d, i64 0", id, id, id)
	f.line("%%rounded%d = add i64 %%quotient%d, %%step%d", id, id, id)
	checked, limit := fmt.Sprintf("%%rounded%d", id), uint64(255)
	if in.Type.Scalar == ir.Integer || in.Type.Scalar == ir.Long {
		offset := uint64(32768)
		limit = 65535
		if in.Type.Scalar == ir.Long {
			offset, limit = 2147483648, 4294967295
		}
		checked = fmt.Sprintf("%%offset%d", id)
		f.line("%s = add i64 %%rounded%d, %d", checked, id, offset)
	}
	condition := fmt.Sprintf("%%overflow%d", id)
	f.line("%s = icmp ugt i64 %s, %d", condition, checked, limit)
	f.results[id] = result{condition: condition, conversion: fmt.Sprintf("trunc i64 %%rounded%d to %s", id, f.scalar(in.Type)), source: in.Source}
}
