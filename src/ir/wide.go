package ir

// WideConversionEffects describes checked scalar conversions. LongLong and
// 64-bit LongPtr box separately through the Automation I8 Variant tag.
func WideConversionEffects(from, to Type) (Effects, bool) {
	return WideConversionEffectsForTarget(from, to, 64)
}

// WideConversionEffectsForTarget also checks narrowing into a 32-bit LongPtr.
func WideConversionEffectsForTarget(from, to Type, pointerBits int) (Effects, bool) {
	if from.Form != Value || to.Form != Value || from == to || !Wide(from) && !Wide(to) {
		return 0, false
	}
	integer := func(t Type) bool {
		return Wide(t) || t.Scalar == Boolean || t.Scalar == Byte || t.Scalar == Integer || t.Scalar == Long
	}
	if Wide(to) {
		if integer(from) {
			if pointerBits == 32 && to.Scalar == LongPtr && from.Scalar == LongLong {
				return MayRaise, true
			}
			return 0, true
		}
		if Floating(from) || from.Scalar == Variant {
			return MayRaise, true
		}
		return 0, false
	}
	if to.Scalar == Boolean || Floating(to) {
		return 0, true
	}
	if to.Scalar == Byte || to.Scalar == Integer || to.Scalar == Long {
		if pointerBits == 32 && from.Scalar == LongPtr && to.Scalar == Long {
			return 0, true
		}
		return MayRaise, true
	}
	if to.Scalar == String {
		return MayRaise | ManagesLifetime, true
	}
	return 0, false
}
