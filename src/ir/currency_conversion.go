package ir

// CurrencyConversionEffectsForTarget covers Currency/LongLong and the remaining
// inputs to Currency.
// Primitive Boolean, narrow integer and floating inputs use their existing
// conversion contracts. Text is borrowed only for the duration of parsing.
func CurrencyConversionEffectsForTarget(from, to Type, pointerBits int) (Effects, bool) {
	return CurrencyConversionEffectsForProfile(from, to, pointerBits, false)
}

// CurrencyConversionEffectsForProfile distinguishes VBA's unchecked LongLong
// conversion from the default checked product. LongPtr retains its own contract.
func CurrencyConversionEffectsForProfile(from, to Type, pointerBits int, compatible bool) (Effects, bool) {
	if from == (Type{Scalar: Currency}) && to == (Type{Scalar: LongLong}) {
		return 0, true
	}
	if from != (Type{Scalar: from.Scalar}) || to != (Type{Scalar: Currency}) {
		return 0, false
	}
	switch from.Scalar {
	case LongPtr:
		if pointerBits == 32 {
			return 0, true
		}
		return MayRaise, true
	case LongLong:
		if compatible {
			return 0, true
		}
		return MayRaise, true
	case StringView:
		return MayRaise, true
	}
	return 0, false
}
