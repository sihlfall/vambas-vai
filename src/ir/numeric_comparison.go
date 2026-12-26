package ir

// TypedComparisonEffects identifies heterogeneous comparison primitives. Other
// numeric pairs are explicitly converted to a common scalar before comparing.
func TypedComparisonEffects(a, b Type) (Effects, bool) {
	if a != (Type{Scalar: a.Scalar}) || b != (Type{Scalar: b.Scalar}) {
		return 0, false
	}
	x, y := a.Scalar, b.Scalar
	if x == String || y == String {
		other := y
		if y == String {
			other = x
		}
		switch other {
		case Double, Currency, Date, Boolean:
			return MayRaise, true
		}
		return 0, false
	}
	if x == Boolean && y == Byte || y == Boolean && x == Byte {
		return 0, true
	}
	if x == Currency || y == Currency {
		other := y
		if y == Currency {
			other = x
		}
		switch other {
		case LongLong:
			return 0, true
		case Single, Double, Date:
			return MayRaise, true
		}
	}
	return 0, false
}
