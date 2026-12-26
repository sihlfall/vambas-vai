package ir

// SingleConversionEffects describes primitive numeric conversions with a
// Single endpoint. Floating reads reject signaling NaNs;
// integer, Currency and Date targets also reject other nonfinite inputs.
func SingleConversionEffects(from, to Type) (Effects, bool) {
	if from != (Type{Scalar: from.Scalar}) || to != (Type{Scalar: to.Scalar}) {
		return 0, false
	}
	if from.Scalar != Single && to.Scalar != Single {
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
	if from == to {
		return MayRaise, true
	}
	if to.Scalar == Single {
		switch from.Scalar {
		case Byte, Integer, Long, LongLong, LongPtr, Currency:
			return 0, true
		}
	}
	return MayRaise, true
}
