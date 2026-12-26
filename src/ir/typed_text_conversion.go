package ir

// TypedTextConversionEffects gives scalar/String coercions a typed ABI. Wide
// values already have their own String formatter. Object, Variant and array
// conversions retain their dynamic contracts.
func TypedTextConversionEffects(from, to Type) (Effects, bool) {
	if from != (Type{Scalar: from.Scalar}) || to != (Type{Scalar: to.Scalar}) {
		return 0, false
	}
	primitive := func(s Scalar) bool {
		switch s {
		case Boolean, Byte, Integer, Long, LongLong, LongPtr, Single, Double, Currency, Date:
			return true
		}
		return false
	}
	if from.Scalar == String && primitive(to.Scalar) {
		return MayRaise, true
	}
	if to.Scalar == String && primitive(from.Scalar) && !Wide(from) {
		return MayRaise | ManagesLifetime, true
	}
	return 0, false
}
