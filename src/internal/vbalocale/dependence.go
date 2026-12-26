package vbalocale

import "sihlfall.ch/vambas-vai/stdlib"

// ValueKind is the semantic information needed by the checker and IR. It is
// independent of their type representations and of conversion ABI plumbing.
type ValueKind uint8

const (
	OtherValue ValueKind = iota
	TextValue
	IntegerValue
	BooleanValue
	NumberValue
	DateValue
	DynamicValue
)

func Merge(a, b Dependency) Dependency {
	if a == Dependent || b == Dependent {
		return Dependent
	}
	if a == Possible || b == Possible {
		return Possible
	}
	return Independent
}

func DisplayDependence(from ValueKind) Dependency {
	return Classify(from == NumberValue || from == DateValue, from == DynamicValue)
}

func ConversionDependence(from, to ValueKind) Dependency {
	if to == OtherValue || to == DynamicValue {
		return Independent
	} // copy/boxing
	if from == DynamicValue {
		return Possible
	}
	if to == TextValue {
		return DisplayDependence(from)
	}
	return Classify(from == TextValue, false)
}

type Operator uint8

const (
	NumericOperator Operator = iota
	ConcatOperator
	CompareOperator
	AddOperator
)

func BinaryDependence(op Operator, a, b ValueKind) Dependency {
	if op == ConcatOperator {
		return Merge(DisplayDependence(a), DisplayDependence(b))
	}
	if a == DynamicValue || b == DynamicValue {
		return Possible
	}
	if op == CompareOperator && a == b {
		return Independent
	}
	if op == AddOperator && a == TextValue && b == TextValue {
		return Independent
	}
	return Classify(a == TextValue || b == TextValue, false)
}

// TextComparisonDependence covers String operands under Option Compare Text.
func TextComparisonDependence(text bool, a, b ValueKind) Dependency {
	if !text {
		return Independent
	}
	return Classify(a == TextValue && b == TextValue, a == DynamicValue || b == DynamicValue)
}

// LibraryDependence uses catalog identity, never a source spelling (which can
// be shadowed). Arguments are in formal order, including named arguments.
func LibraryDependence(id stdlib.MemberID, args []ValueKind) Dependency {
	arg := func(i int) ValueKind {
		if i < len(args) {
			return args[i]
		}
		return OtherValue
	}
	switch id {
	case stdlib.Val:
		return Independent
	case stdlib.Str, stdlib.StrString:
		return Classify(arg(0) == DateValue || arg(0) == TextValue, arg(0) == DynamicValue)
	case stdlib.CStr:
		return DisplayDependence(arg(0))
	case stdlib.MsgBox:
		return Merge(DisplayDependence(arg(0)), DisplayDependence(arg(2)))
	case stdlib.InputBox, stdlib.InputBoxString:
		return Merge(DisplayDependence(arg(0)), Merge(DisplayDependence(arg(1)), DisplayDependence(arg(2))))
	case stdlib.Environ, stdlib.EnvironString:
		return Classify(false, arg(0) == DynamicValue)
	case stdlib.CDate, stdlib.CVDate, stdlib.CCur, stdlib.CDec, stdlib.CByte,
		stdlib.CInt, stdlib.CLng, stdlib.CLngLng, stdlib.CLngPtr, stdlib.CBool,
		stdlib.CSng, stdlib.CDbl, stdlib.CVErr, stdlib.IsNumeric, stdlib.IsDate,
		stdlib.Hex, stdlib.HexString, stdlib.Oct, stdlib.OctString:
		return Classify(arg(0) == TextValue, arg(0) == DynamicValue)
	case stdlib.DateString, stdlib.TimeString, stdlib.DateValue, stdlib.TimeValue:
		return Dependent
	case stdlib.Format, stdlib.FormatString, stdlib.FormatDateTime,
		stdlib.FormatNumber, stdlib.FormatCurrency, stdlib.FormatPercent,
		stdlib.MonthName, stdlib.WeekdayName:
		return Dependent
	case stdlib.DatePart:
		// A typed Date can still use the selected locale's week rules.
		return Merge(Possible, ConversionDependence(arg(1), DateValue))
	case stdlib.DateAdd:
		return ConversionDependence(arg(2), DateValue)
	case stdlib.DateDiff:
		return Merge(ConversionDependence(arg(1), DateValue), ConversionDependence(arg(2), DateValue))
	case stdlib.Atn, stdlib.Cos, stdlib.Exp, stdlib.Log, stdlib.Sin, stdlib.Sqr,
		stdlib.Tan, stdlib.Abs, stdlib.Sgn, stdlib.Int, stdlib.Fix, stdlib.Round,
		stdlib.Year, stdlib.Month, stdlib.Day, stdlib.Hour, stdlib.Minute,
		stdlib.Second, stdlib.Weekday, stdlib.Rnd, stdlib.Randomize, stdlib.Error,
		stdlib.ErrorString, stdlib.Partition, stdlib.FV, stdlib.PV, stdlib.Pmt,
		stdlib.NPer, stdlib.IPmt, stdlib.PPmt, stdlib.Rate, stdlib.DDB,
		stdlib.Chr, stdlib.ChrString, stdlib.ChrB, stdlib.ChrBString:
		dependency := Independent
		for _, value := range args {
			dependency = Merge(dependency, ConversionDependence(value, NumberValue))
		}
		return dependency
	}
	return Independent
}

// ConfiguredValue keeps the measured independence of built-in Boolean display,
// while accounting for compile-in files that explicitly change its spelling.
// Both checker and IR use this adjustment for conversions and Debug.Print.
// File Print classifies the original kind because its Boolean names are universal.
func ConfiguredValue(kind ValueKind, tables []Table) ValueKind {
	if kind == BooleanValue {
		for _, table := range tables {
			if table.True != "True" || table.False != "False" {
				return NumberValue
			}
		}
	}
	return kind
}
