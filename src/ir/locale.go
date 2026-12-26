package ir

import (
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/stdlib"
)

type LocaleRef = vbalocale.Ref
type LocaleKind = vbalocale.Kind
type LocaleDependency = vbalocale.Dependency

const (
	LocaleUnspecified       = vbalocale.Unspecified
	LocaleSystem            = vbalocale.System
	LocaleFixed             = vbalocale.Fixed
	LocaleCaller            = vbalocale.Caller
	LocaleIndependent       = vbalocale.Independent
	LocaleDependent         = vbalocale.Dependent
	LocalePossiblyDependent = vbalocale.Possible
)

// LibraryUsesLocale describes the prepared operation, including the common
// String publication ABI of otherwise content-only view overloads.
func LibraryUsesLocale(member stdlib.MemberID, args []Type) bool {
	view := false
	for _, arg := range args {
		view = view || arg.Scalar == StringView
	}
	if view {
		switch member {
		case stdlib.LCase, stdlib.LCaseString, stdlib.UCase, stdlib.UCaseString:
			return true
		case stdlib.Trim, stdlib.TrimString, stdlib.LTrim, stdlib.LTrimString,
			stdlib.RTrim, stdlib.RTrimString, stdlib.Asc, stdlib.AscW, stdlib.StrReverse:
			return false
		}
	}
	switch member {
	case stdlib.LoadResData, stdlib.Command, stdlib.CommandString, stdlib.Environ, stdlib.EnvironString, stdlib.Shell, stdlib.AppActivate, stdlib.StrConv, stdlib.MsgBox, stdlib.InputBox,
		stdlib.InputBoxString, stdlib.Format, stdlib.FormatString, stdlib.FormatDateTime,
		stdlib.InStrB, stdlib.MidBString, stdlib.Randomize,
		stdlib.AscB, stdlib.GetObject, stdlib.Rnd, stdlib.Chr, stdlib.ChrString, stdlib.ChrB, stdlib.ChrBString,
		stdlib.MonthName, stdlib.WeekdayName, stdlib.LCase,
		stdlib.LCaseString, stdlib.UCase, stdlib.UCaseString, stdlib.FileLen, stdlib.FileDateTime,
		stdlib.GetAttr, stdlib.CurDir, stdlib.CurDirString, stdlib.Dir, stdlib.ChDir, stdlib.ChDrive,
		stdlib.FileCopy, stdlib.Kill, stdlib.MkDir, stdlib.RmDir, stdlib.SetAttr, stdlib.FreeFile, stdlib.EOF,
		stdlib.Seek, stdlib.LOF, stdlib.Loc, stdlib.FileAttr, stdlib.FormatNumber, stdlib.FormatPercent,
		stdlib.FormatCurrency, stdlib.Rate, stdlib.IRR, stdlib.FV, stdlib.PV, stdlib.Pmt, stdlib.NPer,
		stdlib.IPmt, stdlib.PPmt, stdlib.DDB, stdlib.Error, stdlib.ErrorString, stdlib.Partition, stdlib.Switch,
		stdlib.CDate, stdlib.CCur, stdlib.CVDate, stdlib.CDec, stdlib.CByte, stdlib.CInt, stdlib.CLng,
		stdlib.CBool, stdlib.CStr, stdlib.CSng, stdlib.CDbl, stdlib.CVErr, stdlib.IsError, stdlib.AscW, stdlib.Asc,
		stdlib.StrComp, stdlib.InStr, stdlib.InStrRev, stdlib.Left, stdlib.LeftString, stdlib.Mid, stdlib.MidString,
		stdlib.StringRepeat, stdlib.StringRepeatString, stdlib.Split, stdlib.IIf, stdlib.Right,
		stdlib.RightString, stdlib.LTrim, stdlib.LTrimString, stdlib.RTrim, stdlib.RTrimString, stdlib.Trim,
		stdlib.TrimString, stdlib.Space, stdlib.SpaceString, stdlib.StrReverse, stdlib.Atn, stdlib.Cos,
		stdlib.Exp, stdlib.Log, stdlib.Sin, stdlib.Sqr, stdlib.Tan, stdlib.QBColor, stdlib.RGB, stdlib.Abs,
		stdlib.Sgn, stdlib.Int, stdlib.Fix, stdlib.Replace, stdlib.IsNumeric, stdlib.IsDate, stdlib.Join,
		stdlib.Filter, stdlib.Round, stdlib.DateString, stdlib.TimeString, stdlib.DateSerial, stdlib.TimeSerial,
		stdlib.Year, stdlib.Month, stdlib.Day, stdlib.Hour, stdlib.Minute, stdlib.Second, stdlib.Weekday, stdlib.DateValue, stdlib.TimeValue,
		stdlib.DatePart, stdlib.DateAdd, stdlib.DateDiff, stdlib.Hex, stdlib.HexString, stdlib.Oct,
		stdlib.OctString, stdlib.Str, stdlib.StrString, stdlib.Val:
		return true
	}
	return false
}

// UsesConversionLocale includes uniform ABI operands even when known numeric
// inputs make an operation semantically independent of locale data.
func UsesConversionLocale(program *Program, in Instruction, args []Type) bool {
	arg := func(i int) Scalar {
		if i >= len(args) {
			return Invalid
		}
		return args[i].Scalar
	}
	switch in.Op {
	case OpLibraryCall:
		return LibraryUsesLocale(in.Library, args)
	case OpCall, OpInterfaceCall:
		return in.Callee > 0 && int(in.Callee) <= len(program.Procedures) && program.Procedures[in.Callee-1].NativeSymbol != ""
	case OpConvert:
		return len(args) > 0 && (arg(0) == Variant || arg(0) == String && in.Type.Scalar != StringView || arg(0) == StringView && in.Type.Scalar == Currency || in.Type.Scalar == String && arg(0) != StringLiteral && arg(0) != StringView && arg(0) != String)
	case OpUnbox:
		return !IsObject(in.Type) && !Array(in.Type)
	case OpStoreManaged:
		return arg(0) == Variant
	case OpWriteReference:
		return arg(1) == Variant
	case OpFloatAssign:
		return arg(1) == Variant
	case OpLetByRefVariant, OpSetByRefVariant:
		return true
	case OpCondition:
		return arg(0) == Variant || arg(0) == String
	case OpStrPtr:
		return arg(0) != String && arg(0) != FixedString
	case OpLen, OpLenB:
		return arg(0) == Variant
	case OpScalarLibrary:
		return in.Library == stdlib.DateValue || in.Library == stdlib.TimeValue || in.Library == stdlib.DatePart || in.Library == stdlib.Hex || in.Library == stdlib.HexString || in.Library == stdlib.Oct || in.Library == stdlib.OctString || in.Library == stdlib.Str || in.Library == stdlib.StrString || in.Library == stdlib.Error || in.Library == stdlib.ErrorString
	case OpAdd, OpSubtract, OpMultiply, OpDivide, OpIntegerDivide, OpModulo, OpPower, OpNegate, OpNot, OpAnd,
		OpOr, OpXor, OpEqv, OpImp, OpConcat, OpLike:
		return in.Type.Scalar == Variant || in.TextCompare
	case OpEqual, OpNotEqual, OpLess, OpLessEqual, OpGreater, OpGreaterEqual:
		return in.Type.Scalar == Variant || in.TextCompare || (arg(0) == String || arg(1) == String) && arg(0) != arg(1)
	case OpVarType, OpIsEmpty, OpIsNull, OpIsArray:
		return in.Type.IsResult()
	case OpPrepareCallValue:
		return CallValueDefault(in)
	case OpObjectValue, OpForValue, OpRTCCallByName, OpCallByName, OpRaiseEvent, OpEachAcquire, OpEachNext, OpEachObjectNext,
		OpDispatchInvoke, OpVariantSlotPublish, OpCallLet, OpCallConvert, OpCallArgument, OpCallInvoke, OpCOMScalarConvert,
		OpDebugPrint, OpTestAssert,
		OpErrSet, OpErrRaise, OpFileNumber, OpFilePrint, OpFileWrite, OpFileReadText, OpFileLineInput:
		return true
	case OpFileGet, OpFilePut:
		return !Array(argsType(args, 2)) && arg(2) != Record && arg(2) != FixedString
	case OpArrayIndex:
		return true
	}
	return false
}
func argsType(args []Type, i int) Type {
	if i < len(args) {
		return args[i]
	}
	return Type{}
}

// LocaleDependence shares its semantic rules with the checker. Uniform ABI
// operands alone do not make a copy, integer display or file protocol dependent.
func LocaleDependence(program *Program, in Instruction, args []Type) LocaleDependency {
	if !UsesConversionLocale(program, in, args) {
		return LocaleIndependent
	}
	values := make([]vbalocale.ValueKind, len(args))
	for i, arg := range args {
		values[i] = vbalocale.ConfiguredValue(localeValueKind(arg.Scalar), program.Locales)
	}
	arg := func(i int) vbalocale.ValueKind {
		if i < len(values) {
			return values[i]
		}
		return vbalocale.OtherValue
	}
	switch in.Op {
	case OpLibraryCall, OpScalarLibrary:
		if in.Op == OpScalarLibrary && in.Library == stdlib.DatePart && len(values) == 4 {
			values[0], values[1] = values[1], values[0] // Scalar ABI puts the typed Date first.
		}
		return vbalocale.LibraryDependence(in.Library, values)
	case OpConvert, OpUnbox:
		return vbalocale.ConversionDependence(arg(0), vbalocale.ConfiguredValue(localeValueKind(in.Type.Scalar), program.Locales))
	case OpDebugPrint:
		return vbalocale.DisplayDependence(arg(0))
	case OpFilePrint:
		// File Print keeps Boolean names universal, including custom locales.
		return vbalocale.DisplayDependence(localeValueKind(argsType(args, 0).Scalar))
	case OpFileWrite, OpFileGet, OpFilePut:
		return LocaleIndependent
	case OpConcat:
		return vbalocale.BinaryDependence(vbalocale.ConcatOperator, arg(0), arg(1))
	case OpEqual, OpNotEqual, OpLess, OpLessEqual, OpGreater, OpGreaterEqual:
		return vbalocale.Merge(vbalocale.BinaryDependence(vbalocale.CompareOperator, arg(0), arg(1)),
			vbalocale.TextComparisonDependence(in.TextCompare, arg(0), arg(1)))
	case OpLike:
		return vbalocale.Merge(vbalocale.BinaryDependence(vbalocale.ConcatOperator, arg(0), arg(1)),
			vbalocale.TextComparisonDependence(in.TextCompare, vbalocale.TextValue, vbalocale.TextValue))
	case OpAdd:
		return vbalocale.BinaryDependence(vbalocale.AddOperator, arg(0), arg(1))
	case OpSubtract, OpMultiply, OpDivide, OpIntegerDivide, OpModulo, OpPower, OpNegate, OpNot, OpAnd, OpOr, OpXor, OpEqv, OpImp, OpCondition:
		return vbalocale.BinaryDependence(vbalocale.NumericOperator, arg(0), arg(1))
	}
	for _, value := range values {
		if value == vbalocale.DynamicValue {
			return LocalePossiblyDependent
		}
	}
	return LocaleIndependent
}

func localeValueKind(kind Scalar) vbalocale.ValueKind {
	switch kind {
	case String, StringView, StringLiteral, FixedString:
		return vbalocale.TextValue
	case Boolean:
		return vbalocale.BooleanValue
	case Byte, Integer, Long, LongLong, LongPtr:
		return vbalocale.IntegerValue
	case Single, Double, Currency:
		return vbalocale.NumberValue
	case Date:
		return vbalocale.DateValue
	case Variant, Object, ObjectDeclaredAs, ObjectViewOf, ObjectInstanceOf, InvocationCapture, VariantSlotRef, ArrayVariant, COMPointer, BorrowedVariantHeader:
		return vbalocale.DynamicValue
	}
	return vbalocale.OtherValue
}

// ResolveLocales runs after lowering's synthesized procedures and rewrites.
// It records attributes on operations, never as SSA operands. Private COM
// frames inherit their caller's explicit runtime argument.
func ResolveLocales(program *Program, selection LocaleRef) {
	program.Locale = selection
	for _, p := range program.Procedures {
		ref := selection
		if !p.Sender.IsZero() || p.COMPublic != nil || p.COMReceiver != nil {
			ref = LocaleRef{Kind: LocaleCaller}
		}
		for _, s := range p.Statements {
			types := map[ValueID]Type{}
			for i := range s.Instructions {
				in := &s.Instructions[i]
				args := make([]Type, len(in.Args))
				for j, id := range in.Args {
					args[j] = types[id]
				}
				if UsesConversionLocale(program, *in, args) {
					in.Locale = ref
				}
				if in.ID != 0 {
					types[in.ID] = in.Type
					if in.Op == OpTry {
						types[in.ID] = SuccessType(in.Type)
					}
				}
			}
		}
	}
}

func verifyLocale(program *Program, p *Procedure, in Instruction, args []Type, bad func(string)) {
	if in.Locale.Kind != LocaleUnspecified {
		if !ValidLocale(program, in.Locale) {
			bad("invalid conversion LocaleRef")
		}
		if in.Locale.Kind == LocaleCaller && p.Sender.IsZero() && p.COMPublic == nil && p.COMReceiver == nil {
			bad("caller locale is restricted to private COM adapters")
		}
	} else if in.Locale.Name != "" {
		bad("locale name requires Fixed")
	}
	if UsesConversionLocale(program, in, args) && (!p.Sender.IsZero() || p.COMPublic != nil || p.COMReceiver != nil) && in.Locale.Kind != LocaleCaller {
		bad("private adapter must preserve caller LocaleRef")
	}
	if UsesConversionLocale(program, in, args) && in.Locale.Kind == LocaleUnspecified {
		bad("locale-bearing operation requires LocaleRef")
	}
}

func ValidLocale(program *Program, ref LocaleRef) bool {
	if !ref.Valid() {
		return false
	}
	if ref.Kind != LocaleFixed {
		return true
	}
	table, ok := vbalocale.Find(ref.Name, program.Locales)
	return ok && table.Name == ref.Name
}
