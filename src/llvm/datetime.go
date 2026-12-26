package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (f *function) scalarDateInstruction(in ir.Instruction, args []operand) {
	if in.Library == stdlib.Weekday {
		f.scalarWeekdayInstruction(in, args)
		return
	}
	if in.Library == stdlib.DateValue || in.Library == stdlib.TimeValue {
		timeOnly := 0
		if in.Library == stdlib.TimeValue {
			timeOnly = 1
		}
		f.module.intrinsics["vbv_datetime_text_date"] = "declare i32 @vbv_datetime_text_date(ptr, ptr, i32, ptr)"
		locale := f.locale(in)
		f.line("%s = call i32 @vbv_datetime_text_date(ptr %%call%d, ptr %s, i32 %d, %s)", valueName(in.ID), in.ID, f.memory[in.Args[0]], timeOnly, locale)
		f.pending(in)
		return
	}
	n := func(s string) string { return fmt.Sprintf("%%date.%s.%d", s, in.ID) }
	if in.Library == stdlib.DateSerial {
		// The C ABI makes the caller extend int16_t arguments; an optimized
		// runtime relies on it, so negative parts need signext.
		f.module.intrinsics["vbv_dateserial_date"] = "declare i32 @vbv_dateserial_date(ptr, i16 signext, i16 signext, i16 signext)"
		f.line("%s = call i32 @vbv_dateserial_date(ptr %%call%d, i16 signext %s, i16 signext %s, i16 signext %s)", valueName(in.ID), in.ID, args[0].text, args[1].text, args[2].text)
		f.pending(in)
		return
	}
	if in.Library == stdlib.TimeSerial {
		for i, a := range args {
			f.line("%s = sext i16 %s to i32", n(fmt.Sprintf("component%d", i)), a.text)
		}
		f.line("%s = mul i32 %s, 3600", n("hours"), n("component0"))
		f.line("%s = mul i32 %s, 60", n("minutes"), n("component1"))
		f.line("%s = add i32 %s, %s", n("sum"), n("hours"), n("minutes"))
		f.line("%s = add i32 %s, %s", n("seconds"), n("sum"), n("component2"))
		f.line("%s = sitofp i32 %s to double", n("double"), n("seconds"))
		f.line("%s = fdiv double %s, %s", n("value"), n("double"), floatingLiteral(86400))
		f.results[in.ID] = result{condition: "false", value: n("value"), direct: true, source: in.Source}
		return
	}
	component := map[stdlib.MemberID]int{stdlib.Year: 1, stdlib.Month: 2, stdlib.Day: 3, stdlib.Hour: 4, stdlib.Minute: 5, stdlib.Second: 6}[in.Library]
	if component <= 3 {
		f.module.intrinsics["vbv_datepart_value"] = "declare i32 @vbv_datepart_value(ptr, double, i32)"
		f.line("%s = call i32 @vbv_datepart_value(ptr %%call%d, double %s, i32 %d)", valueName(in.ID), in.ID, args[0].text, component)
		f.pending(in)
		return
	}
	x := args[0].text
	f.line("%s = fcmp ogt double %s, %s", n("low"), x, floatingLiteral(-657435))
	f.line("%s = fcmp olt double %s, %s", n("high"), x, floatingLiteral(2958466))
	f.line("%s = and i1 %s, %s", n("valid"), n("low"), n("high"))
	f.line("%s = xor i1 %s, true", n("invalid"), n("valid"))
	// Sanitize before fptoui so invalid/NaN input cannot create LLVM poison.
	f.line("%s = select i1 %s, double %s, double 0.000000e+00", n("safe"), n("valid"), x)
	f.module.intrinsics["llvm.trunc.f64"] = "declare double @llvm.trunc.f64(double)"
	f.module.intrinsics["llvm.fabs.f64"] = "declare double @llvm.fabs.f64(double)"
	f.line("%s = call double @llvm.trunc.f64(double %s)", n("whole"), n("safe"))
	f.line("%s = fsub double %s, %s", n("fraction"), n("safe"), n("whole"))
	f.line("%s = call double @llvm.fabs.f64(double %s)", n("absolute"), n("fraction"))
	f.line("%s = fmul double %s, %s", n("scaled"), n("absolute"), floatingLiteral(86400))
	f.line("%s = fadd double %s, %s", n("tolerant"), n("scaled"), floatingLiteral(0.0001))
	f.line("%s = fcmp ogt double %s, %s", n("overflow"), n("tolerant"), floatingLiteral(86399))
	f.line("%s = select i1 %s, double %s, double %s", n("clamped"), n("overflow"), floatingLiteral(86399), n("tolerant"))
	f.line("%s = fptoui double %s to i32", n("seconds"), n("clamped"))
	value := n("seconds")
	if component == 4 {
		f.line("%s = udiv i32 %s, 3600", n("hour"), value)
		value = n("hour")
	} else {
		if component == 5 {
			f.line("%s = udiv i32 %s, 60", n("minutes"), value)
			value = n("minutes")
		}
		f.line("%s = urem i32 %s, 60", n("part"), value)
		value = n("part")
	}
	f.line("%s = trunc i32 %s to i16", n("value"), value)
	f.results[in.ID] = result{condition: n("invalid"), status: "6", value: n("value"), direct: true, source: in.Source, recordError: true}
}

func (f *function) scalarWeekdayInstruction(in ir.Instruction, args []operand) {
	n := func(s string) string { return fmt.Sprintf("%%weekday.%s.%d", s, in.ID) }
	x, first := args[0].text, args[1].text
	f.line("%s = sub i32 %s, 1", n("first.offset"), first)
	f.line("%s = icmp ule i32 %s, 6", n("first.valid"), n("first.offset"))
	f.line("%s = select i1 %s, i32 %s, i32 1", n("first.safe"), n("first.valid"), first)
	f.line("%s = fcmp ogt double %s, %s", n("low"), x, floatingLiteral(-657435))
	f.line("%s = fcmp olt double %s, %s", n("high"), x, floatingLiteral(2958466))
	f.line("%s = and i1 %s, %s", n("date.valid"), n("low"), n("high"))
	f.line("%s = and i1 %s, %s", n("valid"), n("first.valid"), n("date.valid"))
	f.line("%s = xor i1 %s, true", n("invalid"), n("valid"))
	f.line("%s = select i1 %s, double %s, double 0.000000e+00", n("safe"), n("date.valid"), x)
	// fptosi truncates toward zero, as required by Automation's date portion.
	// Both inputs to the bounded arithmetic are sanitized before conversion/use.
	f.line("%s = fptosi double %s to i32", n("day"), n("safe"))
	f.line("%s = sub i32 7, %s", n("offset"), n("first.safe"))
	f.line("%s = add i32 %s, %s", n("shifted"), n("day"), n("offset"))
	f.line("%s = srem i32 %s, 7", n("remainder"), n("shifted"))
	f.line("%s = add i32 %s, 7", n("positive"), n("remainder"))
	f.line("%s = urem i32 %s, 7", n("normalized"), n("positive"))
	f.line("%s = add i32 %s, 1", n("ordinal"), n("normalized"))
	f.line("%s = trunc i32 %s to i16", n("value"), n("ordinal"))
	f.line("%s = select i1 %s, i32 6, i32 5", n("status"), n("first.valid"))
	f.results[in.ID] = result{condition: n("invalid"), status: n("status"), value: n("value"), direct: true, source: in.Source, recordError: true}
}
