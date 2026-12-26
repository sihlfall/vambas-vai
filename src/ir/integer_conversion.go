package ir

// IntegerConversionEffectsForTarget describes primitive numeric conversions
// with a Byte, Integer or Long endpoint. Boolean has its own conversion rules;
// text and dynamically typed inputs retain their runtime contracts.
func IntegerConversionEffectsForTarget(from, to Type, pointerBits int) (Effects, bool) {
	if from != (Type{Scalar: from.Scalar}) || to != (Type{Scalar: to.Scalar}) {
		return 0, false
	}
	fixed := func(s Scalar) bool { return s == Byte || s == Integer || s == Long }
	if !fixed(from.Scalar) && !fixed(to.Scalar) {
		return 0, false
	}
	primitive := func(s Scalar) bool {
		switch s {
		case Byte, Integer, Long, LongLong, LongPtr, Single, Double, Currency, Date:
			return true
		}
		return false
	}
	if !primitive(from.Scalar) || !primitive(to.Scalar) {
		return 0, false
	}
	bits := func(s Scalar) int {
		switch s {
		case Byte:
			return 8
		case Integer:
			return 16
		case Long:
			return 32
		case LongPtr:
			if pointerBits == 32 {
				return 32
			}
			return 64
		case LongLong:
			return 64
		}
		return 0
	}
	if fixed(to.Scalar) {
		fromBits := bits(from.Scalar)
		if fromBits == 0 || fromBits > bits(to.Scalar) {
			return MayRaise, true
		}
	}
	if from.Scalar == Long && to.Scalar == Date {
		return MayRaise, true
	}
	return 0, true
}
