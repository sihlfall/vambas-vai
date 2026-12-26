package checker

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/internal/vbaformat"
	"sihlfall.ch/vambas-vai/stdlib"
)

// NumericStorageBytes gives the fixed-width scalar sizes used by Len and LenB.
// LongPtr follows the target pointer width.
func NumericStorageBytes(kind TypeKind) int64 {
	switch kind {
	case TypeByte:
		return 1
	case TypeBoolean, TypeInteger:
		return 2
	case TypeLong, TypeSingle:
		return 4
	case TypeLongLong, TypeDouble, TypeCurrency, TypeDate:
		return 8
	default:
		return 0
	}
}

// prepareLibraryCall applies the existing library result refinement and returns
// the first positional formal. Run after publishing the in-progress resolution,
// before ordinary argument binding; user declarations have no catalog identity.
func (c *Checker) prepareLibraryCall(r *CallResolution, args []*ast.Node) int {
	symbol := r.Signature.Declaration.Symbol
	if symbol == nil {
		return 0
	}
	switch symbol.Library {
	case stdlib.Len, stdlib.LenB:
		// String and record lengths refine the Variant result to Long, including
		// incomplete named calls. Numeric storage is checked after binding.
		if len(args) == 1 {
			expression := args[0]
			if expression.Kind == ast.KindNamedArgument {
				expression = expression.AsNamedArgument().Expression
			}
			if kind := c.typeOfNode(expression).Kind; kind == TypeString || kind == TypeStructure {
				r.ResultType = c.intrinsic[TypeLong]
			}
		}
	case stdlib.InStr, stdlib.InStrB:
		// InStr(string1, string2) omits Start without an empty argument. The
		// three/four-argument form supplies Start first. Named calls use names.
		if len(args) == 2 && args[0].Kind != ast.KindNamedArgument && args[1].Kind != ast.KindNamedArgument {
			return 1
		}
	}
	return 0
}

// finishLibraryCall refines from mapped arguments without rewriting the selected
// signature. Keep the existing behavior even when another argument is invalid,
// so editor queries retain the useful result type of an incomplete call.
func (c *Checker) finishLibraryCall(r *CallResolution) {
	symbol := r.Signature.Declaration.Symbol
	if symbol == nil {
		return
	}
	// Scalar library conversions must evaluate an interface's statically
	// selected default member before erasing its reference into a Variant.
	// Otherwise the runtime would select the concrete class's default member.
	switch symbol.Library {
	case stdlib.CByte, stdlib.CInt, stdlib.CLng, stdlib.CLngLng, stdlib.CLngPtr, stdlib.CBool, stdlib.CStr,
		stdlib.CSng, stdlib.CDbl, stdlib.CDate, stdlib.CVDate, stdlib.CCur,
		stdlib.CDec, stdlib.CVErr, stdlib.Asc, stdlib.AscW, stdlib.StrComp, stdlib.InStr,
		stdlib.Abs, stdlib.Sgn, stdlib.Int, stdlib.Fix,
		stdlib.Rnd, stdlib.Randomize, stdlib.AscB, stdlib.InStrB, stdlib.MidBString,
		stdlib.Format, stdlib.FormatString, stdlib.FormatDateTime,
		stdlib.GetObject,
		stdlib.IsNumeric, stdlib.IsDate, stdlib.Round,
		stdlib.Year, stdlib.Month, stdlib.Day, stdlib.Hour, stdlib.Minute, stdlib.Second, stdlib.Weekday,
		stdlib.DatePart, stdlib.DateAdd, stdlib.DateDiff,
		stdlib.Hex, stdlib.HexString, stdlib.Oct, stdlib.OctString, stdlib.Str, stdlib.StrString,
		stdlib.Error, stdlib.ErrorString, stdlib.Partition, stdlib.Switch, stdlib.DDB, stdlib.Chr, stdlib.ChrString,
		stdlib.ChrB, stdlib.ChrBString, stdlib.MonthName, stdlib.WeekdayName,
		stdlib.FV, stdlib.PV, stdlib.Pmt, stdlib.NPer, stdlib.IPmt, stdlib.PPmt,
		stdlib.Rate, stdlib.IRR,
		stdlib.FormatNumber, stdlib.FormatPercent, stdlib.FormatCurrency,
		stdlib.FreeFile,
		stdlib.LCase, stdlib.LCaseString, stdlib.UCase, stdlib.UCaseString,
		stdlib.Left, stdlib.LeftString, stdlib.StringRepeat, stdlib.StringRepeatString, stdlib.Split:
		for _, a := range r.Arguments {
			if symbol.Library == stdlib.Switch && a.ParamArrayIndex%2 != 0 {
				continue // Values preserve object identity; only conditions coerce.
			}
			if a.Expression == nil {
				continue
			}
			t := c.typeOfNode(a.Expression)
			if t.Kind == TypeClass && c.interfaceTargets[t.Symbol] && c.GetDefaultMember(t) != nil {
				if c.simpleType(a.Expression).Kind == TypeError {
					r.Valid = false
				}
			}
		}
	}
	switch symbol.Library {
	case stdlib.Len, stdlib.LenB:
		if r.Target.Kind != ast.KindIdentifier || !r.Valid || len(r.Arguments) != 1 || r.Arguments[0].Expression == nil {
			break
		}
		argument := ast.SkipParentheses(r.Arguments[0].Expression)
		kind := c.typeOfNode(argument).Kind
		if NumericStorageBytes(kind) == 0 && kind != TypeLongPtr {
			break
		}
		if !c.storageOf(argument).Addressable {
			c.callError(r, DiagnosticInvalidStorage, argument, "Len and LenB require a variable for a typed numeric argument")
			break
		}
		r.ResultType = c.intrinsic[TypeLong]
		if c.FormattingDialect() == vbaformat.Vb6 {
			r.ResultType = c.intrinsic[TypeInteger]
		}
	case stdlib.Partition:
		known := len(r.Arguments) == 4
		for _, a := range r.Arguments {
			if a.Expression == nil {
				known = false
				continue
			}
			switch c.typeOfNode(a.Expression).Kind {
			case TypeBoolean, TypeByte, TypeInteger, TypeLong:
			default:
				known = false
			}
		}
		if known {
			r.ResultType = c.intrinsic[TypeString]
		}
	case stdlib.DatePart, stdlib.DateAdd, stdlib.DateDiff:
		known := 0
		for _, a := range r.Arguments {
			date := symbol.Library == stdlib.DatePart && a.ParameterIndex == 1 || symbol.Library == stdlib.DateAdd && a.ParameterIndex == 2 || symbol.Library == stdlib.DateDiff && (a.ParameterIndex == 1 || a.ParameterIndex == 2)
			if date && a.Expression != nil && c.typeOfNode(a.Expression).Kind == TypeDate {
				known++
			}
		}
		if known == 1 && symbol.Library != stdlib.DateDiff || known == 2 && symbol.Library == stdlib.DateDiff {
			kind := TypeInteger
			if symbol.Library == stdlib.DateAdd {
				kind = TypeDate
			}
			if symbol.Library == stdlib.DateDiff {
				kind = TypeLong
			}
			r.ResultType = c.intrinsic[kind]
		}
	case stdlib.DateSerial, stdlib.TimeSerial, stdlib.DateValue, stdlib.TimeValue:
		r.ResultType = c.intrinsic[TypeDate]
	case stdlib.Abs, stdlib.Sgn, stdlib.Int, stdlib.Fix, stdlib.Round,
		stdlib.Year, stdlib.Month, stdlib.Day, stdlib.Hour, stdlib.Minute, stdlib.Second, stdlib.Weekday,
		stdlib.Hex, stdlib.HexString, stdlib.Oct, stdlib.OctString, stdlib.Str, stdlib.StrString,
		stdlib.Error, stdlib.ErrorString:
		for _, a := range r.Arguments {
			if a.Expression == nil || a.ParameterIndex != 0 {
				continue
			}
			types := map[TypeKind]stdlib.TypeKind{TypeBoolean: stdlib.TypeBoolean, TypeByte: stdlib.TypeByte,
				TypeInteger: stdlib.TypeInteger, TypeLong: stdlib.TypeLong, TypeLongLong: stdlib.TypeLongLong,
				TypeLongPtr: stdlib.TypeLongPtr, TypeSingle: stdlib.TypeSingle,
				TypeDouble: stdlib.TypeDouble, TypeCurrency: stdlib.TypeCurrency, TypeDate: stdlib.TypeDate, TypeString: stdlib.TypeString}
			if result, ok := stdlib.ScalarResult(symbol.Library, types[c.typeOfNode(a.Expression).Kind]); ok {
				for kind, scalar := range types {
					if scalar == result {
						r.ResultType = c.intrinsic[kind]
						break
					}
				}
			}
		}
	case stdlib.Mid, stdlib.MidString:
		// Mid has a Variant(String)/Null result; Mid$ is the String form. The
		// String-only compiler uses an unboxed String for known String input.
		for _, argument := range r.Arguments {
			if argument.ParameterIndex == 0 && argument.Expression != nil && c.typeOfNode(argument.Expression).Kind == TypeString {
				r.ResultType = c.intrinsic[TypeString]
			}
		}
	}
}
