package ir

// VariantPayload reports the owned value types supported by boxing/unboxing.
// Project records and their arrays cannot cross a Variant boundary in VBA.
func VariantPayload(t Type) bool {
	return t.Form == Value && t.Scalar != ArrayRecord && ((ScalarValue(t) && t.Scalar != Variant) || Wide(t) || Array(t) || IsObject(t))
}
