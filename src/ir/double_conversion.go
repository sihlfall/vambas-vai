package ir

// DoubleConversionEffects covers the remaining primitive pairs with a Double
// endpoint. Even same-type floating coercion checks signaling NaNs.
// Quiet NaNs and infinities survive floating conversions.
func DoubleConversionEffects(from, to Type) (Effects, bool) {
	if from != (Type{Scalar: from.Scalar}) || to != (Type{Scalar: to.Scalar}) {
		return 0, false
	}
	if from.Scalar != Double && to.Scalar != Double {
		return 0, false
	}
	remaining := func(s Scalar) bool {
		return s == Double || s == LongLong || s == LongPtr || s == Currency || s == Date
	}
	if !remaining(from.Scalar) || !remaining(to.Scalar) {
		return 0, false
	}
	if to.Scalar == Double && (from.Scalar == LongLong || from.Scalar == LongPtr || from.Scalar == Currency) {
		return 0, true
	}
	return MayRaise, true
}
