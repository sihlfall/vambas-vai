package llvm

import (
	"fmt"
	"math"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) scalarRoundInstruction(in ir.Instruction, args []operand) {
	n := func(s string) string { return fmt.Sprintf("%%round.%s%d", s, in.ID) }
	x, digits := args[0], args[1].text
	f.line("%s = icmp ule i32 %s, 28", n("digits.valid"), digits)
	f.line("%s = xor i1 %s, true", n("digits.invalid"), n("digits.valid"))
	condition, value := n("digits.invalid"), x.text
	guards := 0
	guard := func(c string) {
		guards++
		next := n("failed." + fmt.Sprint(guards))
		f.line("%s = or i1 %s, %s", next, condition, c)
		condition = next
	}
	if x.typ.Scalar == ir.Currency {
		f.module.intrinsics["vba.round.currency.powers"] = "@vba.round.currency.powers = private constant [5 x i64] [i64 10000, i64 1000, i64 100, i64 10, i64 1]"
		f.line("%s = icmp ugt i32 %s, 4", n("digits.large"), digits)
		f.line("%s = select i1 %s, i32 4, i32 %s", n("index"), n("digits.large"), digits)
		f.line("%s = getelementptr [5 x i64], ptr @vba.round.currency.powers, i32 0, i32 %s", n("factor.ptr"), n("index"))
		f.line("%s = load i64, ptr %s", n("factor"), n("factor.ptr"))
		f.module.intrinsics["llvm.abs.i64"] = "declare i64 @llvm.abs.i64(i64, i1 immarg)"
		f.line("%s = call i64 @llvm.abs.i64(i64 %s, i1 false)", n("magnitude"), x.text)
		f.line("%s = icmp slt i64 %s, 0", n("negative"), x.text)
		f.line("%s = udiv i64 %s, %s", n("quotient"), n("magnitude"), n("factor"))
		f.line("%s = urem i64 %s, %s", n("remainder"), n("magnitude"), n("factor"))
		f.line("%s = shl i64 %s, 1", n("twice"), n("remainder"))
		f.line("%s = icmp ugt i64 %s, %s", n("above"), n("twice"), n("factor"))
		f.line("%s = icmp eq i64 %s, %s", n("tie"), n("twice"), n("factor"))
		f.line("%s = and i64 %s, 1", n("odd.bit"), n("quotient"))
		f.line("%s = icmp ne i64 %s, 0", n("odd"), n("odd.bit"))
		f.line("%s = and i1 %s, %s", n("tie.odd"), n("tie"), n("odd"))
		f.line("%s = or i1 %s, %s", n("up"), n("above"), n("tie.odd"))
		f.line("%s = zext i1 %s to i64", n("increment"), n("up"))
		f.line("%s = add i64 %s, %s", n("rounded"), n("quotient"), n("increment"))
		f.line("%s = zext i64 %s to i128", n("wide"), n("rounded"))
		f.line("%s = zext i64 %s to i128", n("wide.factor"), n("factor"))
		f.line("%s = mul i128 %s, %s", n("scaled"), n("wide"), n("wide.factor"))
		f.line("%s = select i1 %s, i128 9223372036854775808, i128 9223372036854775807", n("limit"), n("negative"))
		f.line("%s = icmp ugt i128 %s, %s", n("overflow"), n("scaled"), n("limit"))
		guard(n("overflow"))
		f.line("%s = trunc i128 %s to i64", n("raw"), n("scaled"))
		f.line("%s = sub i64 0, %s", n("negated"), n("raw"))
		value = n("value")
		f.line("%s = select i1 %s, i64 %s, i64 %s", value, n("negative"), n("negated"), n("raw"))
	} else if ir.Floating(x.typ) || x.typ.Scalar == ir.Date {
		input := x.text
		if x.typ.Scalar == ir.Single {
			input = n("double")
			f.line("%s = fpext float %s to double", input, x.text)
		}
		var powers []string
		for i := 0; i <= 28; i++ {
			powers = append(powers, "double "+floatingLiteral(math.Pow10(i)))
		}
		f.module.intrinsics["vba.round.powers"] = "@vba.round.powers = private constant [29 x double] [" + strings.Join(powers, ", ") + "]"
		f.line("%s = select i1 %s, i32 %s, i32 0", n("index"), n("digits.valid"), digits)
		f.line("%s = getelementptr [29 x double], ptr @vba.round.powers, i32 0, i32 %s", n("factor.ptr"), n("index"))
		f.line("%s = load double, ptr %s", n("factor"), n("factor.ptr"))
		f.module.intrinsics["llvm.fabs.f64"] = "declare double @llvm.fabs.f64(double)"
		f.module.intrinsics["llvm.roundeven.f64"] = "declare double @llvm.roundeven.f64(double)"
		f.line("%s = call double @llvm.fabs.f64(double %s)", n("abs"), input)
		f.line("%s = fcmp uge double %s, 0x7FF0000000000000", n("nonfinite"), n("abs"))
		guard(n("nonfinite"))
		if x.typ.Scalar == ir.Date {
			f.line("%s = fcmp ole double %s, %s", n("date.low"), input, floatingLiteral(-657435))
			f.line("%s = fcmp oge double %s, %s", n("date.high"), input, floatingLiteral(2958466))
			guard(n("date.low"))
			guard(n("date.high"))
		}
		f.line("%s = fmul double %s, %s", n("scaled"), input, n("factor"))
		f.line("%s = call double @llvm.fabs.f64(double %s)", n("scaled.abs"), n("scaled"))
		f.line("%s = fcmp uge double %s, %s", n("unchanged"), n("scaled.abs"), floatingLiteral(0x1p52))
		f.line("%s = call double @llvm.roundeven.f64(double %s)", n("rounded"), n("scaled"))
		f.line("%s = fdiv double %s, %s", n("divided"), n("rounded"), n("factor"))
		value = n("value")
		f.line("%s = select i1 %s, double %s, double %s", value, n("unchanged"), input, n("divided"))
		if x.typ.Scalar == ir.Single {
			f.line("%s = fptrunc double %s to float", n("single"), value)
			value = n("single")
		}
	}
	f.line("%s = select i1 %s, i32 6, i32 5", n("status"), n("digits.valid"))
	f.results[in.ID] = result{condition: condition, value: value, status: n("status"), direct: true, recordError: true, source: in.Source}
}
