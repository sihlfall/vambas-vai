package ir

// BooleanConversion identifies scalar OpConvert operations from or
// to Boolean. Numeric zero is False; every other numeric value is True
// (MS-VBAL 5.5.1.2.2). Typed floating NaNs raise overflow.
func BooleanConversion(from, to Type) bool {
	if from != (Type{Scalar: from.Scalar}) || to != (Type{Scalar: to.Scalar}) {
		return false
	}
	if from.Scalar == Boolean {
		switch to.Scalar {
		case Boolean, Byte, Integer, Long, LongLong, LongPtr, Single, Double, Currency, Date:
			return true
		}
	}
	if to.Scalar == Boolean {
		switch from.Scalar {
		case Byte, Integer, Long, LongLong, LongPtr, Currency, Single, Double, Date:
			return true
		}
	}
	return false
}

func BooleanConversionEffects(from, to Type) (Effects, bool) {
	if !BooleanConversion(from, to) {
		return 0, false
	}
	if to.Scalar == Boolean && Floating(from) {
		return MayRaise, true
	}
	return 0, true
}
