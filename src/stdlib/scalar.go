package stdlib

// ScalarResult describes a proven scalar specialization of a library call.
// Ambient signatures remain unchanged; Variant/Decimal need runtime subtype
// handling. This contract is shared by checker refinement and IR verification.
func ScalarResult(id MemberID, input TypeKind) (TypeKind, bool) {
	switch id {
	case Hex, HexString, Oct, OctString, Str, StrString:
		if input == TypeLongLong || input == TypeLongPtr {
			return TypeString, true
		}
		fallthrough
	case Error, ErrorString:
		switch input {
		case TypeBoolean, TypeByte, TypeInteger, TypeLong, TypeSingle, TypeDouble, TypeCurrency, TypeDate:
			return TypeString, true
		}
		return TypeInvalid, false
	case Partition:
		return TypeString, input == TypeLong
	case DatePart:
		return TypeInteger, input == TypeDate
	case DateAdd:
		return TypeDate, input == TypeDate
	case DateDiff:
		return TypeLong, input == TypeDate
	case DateSerial, TimeSerial:
		return TypeDate, input == TypeInteger
	case DateValue, TimeValue:
		return TypeDate, input == TypeString
	case Year, Month, Day, Hour, Minute, Second, Weekday:
		return TypeInteger, input == TypeDate
	case IsNumeric, IsDate:
		switch input {
		case TypeBoolean, TypeByte, TypeInteger, TypeLong, TypeSingle, TypeDouble, TypeCurrency, TypeDate:
			return TypeBoolean, true
		}
		return TypeInvalid, false
	case Atn, Cos, Exp, Log, Sin, Sqr, Tan:
		return TypeDouble, input == TypeDouble
	case Abs, Sgn, Int, Fix, Round:
		switch input {
		case TypeLongLong, TypeLongPtr:
			if id == Sgn {
				return TypeInteger, true
			}
			return input, true
		case TypeBoolean, TypeByte, TypeInteger, TypeLong, TypeSingle, TypeDouble, TypeCurrency, TypeDate:
		default:
			return TypeInvalid, false
		}
		if id == Sgn || input == TypeBoolean {
			return TypeInteger, true
		}
		if (id == Abs || id == Round) && input == TypeDate {
			return TypeDouble, true
		}
		return input, true
	}
	return TypeInvalid, false
}

// ScalarArity describes the prepared scalar operation; other operands are
// verified alongside ScalarResult rather than changing ambient declarations.
func ScalarArity(id MemberID) int {
	switch id {
	case Round, Weekday:
		return 2
	case DateSerial, TimeSerial, DateAdd:
		return 3
	case DatePart, Partition:
		return 4
	case DateDiff:
		return 5
	default:
		return 1
	}
}

// ScalarParameter describes operands after the first, in the unboxed IR order.
// Date interval operations put their proven Date first, independently of the
// public declaration's formal order. Invalid indices have no parameter type.
func ScalarParameter(id MemberID, index int) TypeKind {
	if index < 1 || index >= ScalarArity(id) {
		return TypeInvalid
	}
	switch id {
	case Partition:
		return TypeLong
	case Round, Weekday:
		return TypeLong
	case DateSerial, TimeSerial:
		return TypeInteger
	case DatePart:
		if index == 1 {
			return TypeString
		}
		return TypeLong
	case DateAdd:
		if index == 1 {
			return TypeDouble
		}
		return TypeString
	case DateDiff:
		if index == 1 {
			return TypeDate
		}
		if index == 2 {
			return TypeString
		}
		return TypeLong
	}
	return TypeInvalid
}
