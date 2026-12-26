package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) currencyConvert(in ir.Instruction, a operand) operand {
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	if a.typ.Scalar == ir.Currency {
		f.module.intrinsics["vbv_currency_to_longlong"] = "declare i64 @vbv_currency_to_longlong(i64) memory(none) nounwind willreturn"
		f.line("%s = call i64 @vbv_currency_to_longlong(i64 %s)", name, a.text)
		return value
	}
	if a.typ.Scalar == ir.LongLong && f.module.program.CurrencyLongLongCompatible {
		f.module.intrinsics["vbv_longlong_to_currency_unchecked"] = "declare i64 @vbv_longlong_to_currency_unchecked(i64) memory(none) nounwind willreturn"
		f.line("%s = call i64 @vbv_longlong_to_currency_unchecked(i64 %s)", name, a.text)
		return value
	}
	if a.typ.Scalar == ir.StringView {
		f.module.intrinsics["vbv_currency_from_text"] = "declare i32 @vbv_currency_from_text(ptr, ptr, i32, ptr)"
		f.line("%%currency.length%d = extractvalue %%vba.string.view %s, 0", in.ID, a.text)
		f.line("%%currency.data%d = extractvalue %%vba.string.view %s, 1", in.ID, a.text)
		locale := f.locale(in)
		f.line("%s = call i32 @vbv_currency_from_text(ptr %%call%d, ptr %%currency.data%d, i32 %%currency.length%d, %s)", name, in.ID, in.ID, in.ID, locale)
		f.pending(in)
		return value
	}
	input := a.text
	if f.scalar(a.typ) == "i32" {
		input = fmt.Sprintf("%%currency.integer%d", in.ID)
		f.line("%s = sext i32 %s to i64", input, a.text)
	}
	if !in.Type.IsResult() {
		f.line("%s = mul i64 %s, 10000", name, input)
		return value
	}
	intrinsic := "llvm.smul.with.overflow.i64"
	f.module.intrinsics[intrinsic] = "declare { i64, i1 } @llvm.smul.with.overflow.i64(i64, i64)"
	f.line("%s = call { i64, i1 } @%s(i64 %s, i64 10000)", name, intrinsic, input)
	condition := fmt.Sprintf("%%overflow%d", in.ID)
	f.line("%s = extractvalue { i64, i1 } %s, 1", condition, name)
	f.results[in.ID] = result{condition: condition, value: name, aggregate: true, source: in.Source}
	return value
}
