package ir

// CallbackSignature selects the native Windows callback signature. Writable
// references borrow the caller's storage, including COM pointer slots.
func CallbackSignature(p *Procedure, records []RecordDefinition) bool {
	if p == nil || p.Class != 0 || p.Receiver != 0 || p.ReturnType != (Type{Scalar: Void}) && !callbackScalar(p.ReturnType) {
		return false
	}
	for _, id := range p.Parameters {
		if id == 0 || int(id) > len(p.Slots) {
			return false
		}
		s := p.Slots[id-1]
		if s.Kind != Parameter || s.ParamArray || !callbackParameter(s.Type, s.ByRef, records) {
			return false
		}
	}
	return true
}

func callbackParameter(t Type, byRef bool, records []RecordDefinition) bool {
	if callbackScalar(t) || t == (Type{Scalar: Object}) || t.Class != 0 && t == DeclaredAs(t.Class) {
		return true
	}
	if !byRef {
		return false
	}
	if t == (Type{Scalar: Variant}) {
		return true
	}
	return t.Scalar == Record && externalRecordSupported(t, records) && !DeclareAnsiRecordFields(records, t.Record)
}

func callbackScalar(t Type) bool {
	if t.Form != Value || t.Record != 0 || t.Class != 0 || t.Builtin != 0 || t.StringLength != 0 {
		return false
	}
	switch t.Scalar {
	case Boolean, Byte, Integer, Long, LongLong, LongPtr, Single, Double, Currency, Date:
		return true
	}
	return false
}

// Registering an entry binds its thread without calling the VBA procedure.
const AddressOfEffects = MayRaise | WritesStorage
