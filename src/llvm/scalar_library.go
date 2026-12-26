package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (f *function) scalarLibraryInstruction(in ir.Instruction, args []operand) {
	switch in.Library {
	case stdlib.Hex, stdlib.HexString, stdlib.Oct, stdlib.OctString, stdlib.Str, stdlib.StrString, stdlib.Error, stdlib.ErrorString:
		f.scalarNumericTextInstruction(in, args[0])
		return
	case stdlib.Partition:
		f.module.intrinsics["vbv_partition_long"] = "declare i32 @vbv_partition_long(ptr, i32, i32, i32, i32)"
		f.line("%s = call i32 @vbv_partition_long(ptr %%call%d, i32 %s, i32 %s, i32 %s, i32 %s)", valueName(in.ID), in.ID, args[0].text, args[1].text, args[2].text, args[3].text)
		f.pending(in)
		return
	}
	if in.Library == stdlib.DatePart || in.Library == stdlib.DateAdd || in.Library == stdlib.DateDiff {
		f.scalarDateIntervalInstruction(in, args)
		return
	}
	switch in.Library {
	case stdlib.DateSerial, stdlib.TimeSerial, stdlib.Year, stdlib.Month, stdlib.Day, stdlib.Hour, stdlib.Minute, stdlib.Second, stdlib.Weekday, stdlib.DateValue, stdlib.TimeValue:
		f.scalarDateInstruction(in, args)
		return
	}
	if in.Library == stdlib.IsNumeric || in.Library == stdlib.IsDate {
		f.scalarPredicateInstruction(in, args[0])
		return
	}
	if in.Library == stdlib.Round {
		f.scalarRoundInstruction(in, args)
		return
	}
	a := args[0]
	typ, input, value := f.scalar(a.typ), a.text, a.text
	r := result{condition: "false", status: "6", direct: true, source: in.Source, recordError: true}
	name := func(label string) string { return fmt.Sprintf("%%scalar.%s%d", label, in.ID) }
	temporaries := 0
	temp := func() string { temporaries++; return name(fmt.Sprintf("tmp.%d.", temporaries)) }
	guard := func(condition string) {
		if r.condition == "false" {
			r.condition = condition
		} else {
			combined := temp()
			f.line("%s = or i1 %s, %s", combined, r.condition, condition)
			r.condition = combined
		}
	}
	float := ir.Floating(a.typ) || a.typ.Scalar == ir.Date
	floatCall := func(operation, argument string) string {
		kind := "f64"
		if a.typ.Scalar == ir.Single {
			kind = "f32"
		}
		callee := "llvm." + operation + "." + kind
		f.module.intrinsics[callee] = fmt.Sprintf("declare %s @%s(%s)", typ, callee, typ)
		out := temp()
		f.line("%s = call %s @%s(%s %s)", out, typ, callee, typ, argument)
		return out
	}
	inputAbsolute, inputNonfinite := "", "false"
	if float {
		inputAbsolute = floatCall("fabs", input)
		inputNonfinite = name("nonfinite")
		f.line("%s = fcmp uge %s %s, 0x7FF0000000000000", inputNonfinite, typ, inputAbsolute)
		guard(inputNonfinite)
	}
	dateGuard := func(argument string) {
		low, high, invalid := temp(), temp(), temp()
		f.line("%s = fcmp ole double %s, %s", low, argument, floatingLiteral(-657435))
		f.line("%s = fcmp oge double %s, %s", high, argument, floatingLiteral(2958466))
		f.line("%s = or i1 %s, %s", invalid, low, high)
		guard(invalid)
	}
	if a.typ.Scalar == ir.Date {
		dateGuard(input)
	}
	switch in.Library {
	case stdlib.Abs:
		if float {
			value = inputAbsolute
		} else if a.typ.Scalar != ir.Byte {
			callee := "llvm.abs." + typ
			f.module.intrinsics[callee] = fmt.Sprintf("declare %s @%s(%s, i1 immarg)", typ, callee, typ)
			value = name("abs")
			f.line("%s = call %s @%s(%s %s, i1 false)", value, typ, callee, typ, input)
			minimum := "-32768"
			if typ == "i32" {
				minimum = "-2147483648"
			} else if typ == "i64" {
				minimum = "-9223372036854775808"
			}
			invalid := name("minimum")
			f.line("%s = icmp eq %s %s, %s", invalid, typ, input, minimum)
			guard(invalid)
		}
	case stdlib.Sgn:
		if !float {
			op := "scmp"
			if a.typ.Scalar == ir.Byte {
				op = "ucmp"
			}
			callee := "llvm." + op + ".i16." + typ
			f.module.intrinsics[callee] = fmt.Sprintf("declare i16 @%s(%s, %s)", callee, typ, typ)
			value = name("sign")
			f.line("%s = call i16 @%s(%s %s, %s 0)", value, callee, typ, input, typ)
			break
		}
		positive, negative := name("positive"), name("negative")
		f.line("%s = fcmp ogt %s %s, 0.000000e+00", positive, typ, input)
		f.line("%s = fcmp olt %s %s, 0.000000e+00", negative, typ, input)
		f.line("%s = zext i1 %s to i16", name("plus"), positive)
		f.line("%s = zext i1 %s to i16", name("minus"), negative)
		value = name("sign")
		f.line("%s = sub i16 %s, %s", value, name("plus"), name("minus"))
	case stdlib.Int, stdlib.Fix:
		if float {
			op := "trunc"
			if in.Library == stdlib.Int {
				op = "floor"
			}
			value = floatCall(op, input)
			if a.typ.Scalar == ir.Date {
				dateGuard(value)
			}
		} else if a.typ.Scalar == ir.Currency {
			wide, whole := name("wide"), name("whole")
			// Divide in the native width; widening division can introduce a
			// compiler-rt call. Only the checked rescaling needs a wide value.
			f.line("%s = sdiv i64 %s, 10000", whole, input)
			if in.Library == stdlib.Int {
				f.line("%s = srem i64 %s, 10000", name("fraction"), input)
				f.line("%s = icmp slt i64 %s, 0", name("round.down"), name("fraction"))
				f.line("%s = zext i1 %s to i64", name("adjust"), name("round.down"))
				f.line("%s = sub i64 %s, %s", name("floor"), whole, name("adjust"))
				whole = name("floor")
			}
			f.line("%s = sext i64 %s to i128", wide, whole)
			f.line("%s = mul i128 %s, 10000", name("scaled"), wide)
			f.line("%s = icmp slt i128 %s, -9223372036854775808", name("low"), name("scaled"))
			f.line("%s = icmp sgt i128 %s, 9223372036854775807", name("high"), name("scaled"))
			f.line("%s = or i1 %s, %s", name("overflow"), name("low"), name("high"))
			guard(name("overflow"))
			value = name("currency")
			f.line("%s = trunc i128 %s to i64", value, name("scaled"))
		}
	default:
		op := map[stdlib.MemberID]string{stdlib.Atn: "atan", stdlib.Cos: "cos", stdlib.Exp: "exp", stdlib.Log: "log", stdlib.Sin: "sin", stdlib.Sqr: "sqrt", stdlib.Tan: "tan"}[in.Library]
		value = floatCall(op, input)
		if in.Library == stdlib.Log || in.Library == stdlib.Sqr {
			predicate := "olt"
			if in.Library == stdlib.Log {
				predicate = "ole"
			}
			domain := name("domain")
			f.line("%s = fcmp %s double %s, 0.000000e+00", domain, predicate, input)
			guard(domain)
			f.line("%s = select i1 %s, i32 5, i32 6", name("domain.status"), domain)
			r.status = name("status")
			f.line("%s = select i1 %s, i32 6, i32 %s", r.status, inputNonfinite, name("domain.status"))
		}
		if in.Library == stdlib.Exp {
			f.line("%s = fcmp ogt double %s, %s", name("exp.limit"), input, floatingLiteral(709.782712893))
			guard(name("exp.limit"))
		}
		absolute := floatCall("fabs", value)
		f.line("%s = fcmp uge double %s, 0x7FF0000000000000", name("result.nonfinite"), absolute)
		guard(name("result.nonfinite"))
	}
	r.value = value
	f.results[in.ID] = r
}

func (f *function) scalarPredicateInstruction(in ir.Instruction, a operand) {
	value := "0"
	if in.Library == stdlib.IsNumeric && a.typ.Scalar != ir.Date {
		value = "-1"
	}
	condition := ""
	if in.Library == stdlib.IsNumeric && ir.Floating(a.typ) {
		kind := "f64"
		if a.typ.Scalar == ir.Single {
			kind = "f32"
		}
		callee := "llvm.fabs." + kind
		typ := f.scalar(a.typ)
		f.module.intrinsics[callee] = fmt.Sprintf("declare %s @%s(%s)", typ, callee, typ)
		f.line("%%predicate.abs%d = call %s @%s(%s %s)", in.ID, typ, callee, typ, a.text)
		condition = fmt.Sprintf("%%predicate.finite%d", in.ID)
		f.line("%s = fcmp olt %s %%predicate.abs%d, 0x7FF0000000000000", condition, typ, in.ID)
	} else if in.Library == stdlib.IsDate && a.typ.Scalar == ir.Date {
		f.line("%%predicate.low%d = fcmp ogt double %s, %s", in.ID, a.text, floatingLiteral(-657435))
		f.line("%%predicate.high%d = fcmp olt double %s, %s", in.ID, a.text, floatingLiteral(2958466))
		condition = fmt.Sprintf("%%predicate.date%d", in.ID)
		f.line("%s = and i1 %%predicate.low%d, %%predicate.high%d", condition, in.ID, in.ID)
	}
	if condition != "" {
		value = fmt.Sprintf("%%predicate.value%d", in.ID)
		f.line("%s = sext i1 %s to i16", value, condition)
	}
	f.results[in.ID] = result{condition: "false", value: value, direct: true, source: in.Source}
}
