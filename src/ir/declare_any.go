package ir

// ExternalArgument records the concrete source type for an As Any parameter and
// any call-site ByVal override. Typed parameters leave Type zero.
// The vector is used during lowering and retained on concrete ExternalProcedure instances.
type ExternalArgument struct {
	Type  ExternalType
	ByVal bool
}

func HasExternalAny(x ExternalProcedure) bool {
	for _, p := range x.Parameters {
		if p.Type.Kind == ExternalAny {
			return true
		}
	}
	return false
}

// ExternalCallSignature resolves wildcard ABI types and call-site passing modes
// without modifying the declaration.
func ExternalCallSignature(x ExternalProcedure, bindings []ExternalArgument, records []RecordDefinition) (ExternalProcedure, bool) {
	if len(bindings) == 0 {
		return x, !HasExternalAny(x)
	}
	if len(bindings) != len(x.Parameters) {
		return x, false
	}
	x.Parameters = append([]ExternalParameter(nil), x.Parameters...)
	specialized := false
	for i, binding := range bindings {
		p := &x.Parameters[i]
		if binding.ByVal && (!p.ByRef || p.Array) {
			return x, false
		}
		if p.Type.Kind != ExternalAny {
			if binding.Type != (ExternalType{}) {
				return x, false
			}
			if !binding.ByVal {
				continue
			}
		} else {
			switch binding.Type.Kind {
			case ExternalValue:
			case ExternalInterface:
				if !p.ByRef || binding.ByVal {
					return x, false
				}
			case ExternalLongPtr, ExternalLongLong:
				if binding.Type.Type != (Type{}) || binding.Type.Class != 0 {
					return x, false
				}
			default:
				return x, false
			}
			p.Type = binding.Type
		}
		specialized = true
		p.ByRef = p.ByRef && !binding.ByVal
		if p.Type.Kind == ExternalValue && p.Type.Type.Scalar == FixedString {
			fixed := p.Type.Type
			if p.Array || p.Type.Class != 0 || !validStringInfo(fixed) ||
				fixed != (Type{Scalar: FixedString, StringLength: fixed.StringLength}) {
				return x, false
			}
			// Retain the fixed actual type in AnyBindings. The existing ANSI
			// String adapter supplies the concrete buffer or BSTR slot ABI.
			p.Type = ExternalType{Type: Type{Scalar: String}}
		}
		if t, ok := ExternalParameterNativeType(*p, records); !ok || t.Scalar == Void {
			return x, false
		}
	}
	return x, specialized
}
