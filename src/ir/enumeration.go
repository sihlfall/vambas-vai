package ir

var eachOpNames = [...]string{
	"each.array", "each.adopt", "each.acquire",
	"each.next", "each.object_next", "each.clear", "each.index", "each.count",
	"each.element", "each.advance", "each.object_check", "each.unknown", "each.missing", "each.source_release",
}

func EachOperation(op Op) bool { return op >= OpEachArray && op <= OpEachSourceRelease }
func EachStateOperation(op Op) bool {
	return EachOperation(op) && op != OpEachClear && op != OpEachSourceRelease && op != OpEachObjectCheck && op != OpEachUnknown && op != OpEachMissing
}

func EachEffects(program *Program, op Op) Effects {
	switch op {
	case OpEachCount, OpEachElement:
		return 0
	case OpEachAdvance:
		return WritesStorage
	case OpEachIndex, OpEachObjectCheck, OpEachUnknown, OpEachMissing:
		return MayRaise
	case OpEachSourceRelease:
		return WritesStorage | ManagesLifetime | CallsExternal
	case OpEachNext, OpEachObjectNext:
		return MayRaise | WritesStorage | ManagesLifetime | CallsExternal | WritesAmbientErr
	case OpEachAcquire:
		return MayRaise | WritesStorage | ManagesLifetime | CallsExternal | InvocationEffects(program)
	default:
		return MayRaise | WritesStorage | ManagesLifetime | CallsExternal
	}
}

func verifyEachOperation(program *Program, p *Procedure, in Instruction, args []Type, bad func(string)) Effects {
	plain := SuccessType(in.Type)
	if in.Op == OpUnknownReference {
		if len(args) != 1 || args[0] != (Type{Scalar: Variant}) || plain != (Type{Scalar: Object}) {
			bad("IUnknown extraction requires a raw Variant and Object result")
		}
		return MayRaise | ManagesLifetime | CallsExternal
	}
	if EachStateOperation(in.Op) {
		if in.Slot == 0 || int(in.Slot) > len(p.Slots) || p.Slots[in.Slot-1].Type != (Type{Scalar: Enumerator}) || p.Slots[in.Slot-1].Kind != LoopState {
			bad("enumeration requires a private loop-state Enumerator slot")
		}
	}
	unary := func(t Type, result Type) {
		if len(args) != 1 || args[0] != t || plain != result {
			bad("invalid enumeration operand or result")
		}
	}
	switch in.Op {
	case OpEachArray:
		if len(args) != 1 || args[0].Form != Reference || !Array(args[0]) || args[0].Scalar == ArrayRecord || args[0].StringLength != 0 || plain != (Type{Scalar: Void}) {
			bad("typed enumeration requires an array reference without records or fixed Strings")
		}
	case OpEachObjectCheck, OpEachUnknown, OpEachMissing:
		if len(args) != 1 || !ObjectValue(args[0]) || plain != (Type{Scalar: Void}) {
			bad("invalid enumeration Object operand")
		}
	case OpEachAdopt:
		if len(args) != 1 || !ObjectValue(args[0]) && args[0] != (Type{Scalar: Variant}) || plain != (Type{Scalar: Void}) {
			bad("enumerator adoption requires an Object or raw Variant")
		}
	case OpEachAcquire:
		if len(args) != 1 || !ObjectValue(args[0]) && args[0] != (Type{Scalar: Variant, Form: Reference}) || plain != (Type{Scalar: Void}) {
			bad("dynamic enumeration requires an Object or Variant storage")
		}
		if in.Integer != 0 && (in.Integer != 1 || len(args) != 1 || args[0].Scalar != Variant) {
			bad("only a Variant source can be restricted to objects")
		}
	case OpEachNext:
		unary(Type{Scalar: Variant, Form: Reference}, Type{Scalar: Boolean})
	case OpEachObjectNext:
		if len(args) != 1 || args[0].Form != Reference || !IsObject(args[0]) ||
			args[0].Scalar == ObjectInstanceOf || args[0].Class != in.Class || plain != (Type{Scalar: Boolean}) {
			bad("invalid enumeration Object counter")
		}
		if in.Class != 0 && (int(in.Class) > len(program.Classes) || in.Integer != 0) || in.Integer < 0 || in.Integer > 3 {
			bad("invalid enumeration counter constraint")
		}
	case OpEachClear:
		unary(Type{Scalar: Variant, Form: Reference}, Type{Scalar: Void})
	case OpEachSourceRelease:
		unary(Type{Scalar: Variant, Form: Reference}, Type{Scalar: Void})
	case OpEachIndex, OpEachCount, OpEachAdvance:
		want := Type{Scalar: LongLong}
		if in.Op == OpEachAdvance {
			want.Scalar = Void
		}
		if len(args) != 0 || plain != want {
			bad("invalid enumeration state access")
		}
	case OpEachElement:
		if len(args) != 1 || args[0] != (Type{Scalar: LongLong}) || plain.Form != Reference || !ScalarValue(Type{Scalar: plain.Scalar}) && !Wide(plain) && !RawObjectReference(plain) || plain.Scalar == FixedString {
			bad("flat enumeration element requires an index and typed scalar reference")
		}
	}
	return EachEffects(program, in.Op)
}

// Typed flat accesses are justified by the array acquisition of the same
// private state. An erased/native-object state cannot serve as a typed array.
func verifyEachStates(p *Procedure, report func(Source, string, ...any)) {
	arrays := make(map[SlotID]Type)
	for _, s := range p.Statements {
		if s == nil {
			continue
		}
		types := make(map[ValueID]Type)
		for _, in := range s.Instructions {
			types[in.ID] = in.Type
			if in.Op == OpEachArray && len(in.Args) == 1 {
				t := ElementType(types[in.Args[0]])
				t.Form = Reference
				if old, ok := arrays[in.Slot]; ok && old != t {
					report(in.Source, "inconsistent typed enumeration state")
				}
				arrays[in.Slot] = t
			}
		}
	}
	for _, s := range p.Statements {
		if s == nil {
			continue
		}
		for _, in := range s.Instructions {
			if in.Op == OpEachElement && arrays[in.Slot] != in.Type {
				report(in.Source, "typed enumeration element differs from its array acquisition")
			}
			if in.Op == OpEachCount || in.Op == OpEachIndex || in.Op == OpEachAdvance {
				if _, ok := arrays[in.Slot]; !ok {
					report(in.Source, "typed enumeration state has no array acquisition")
				}
			}
		}
	}
	for _, scope := range p.Scopes {
		if !scope.KeepOnError {
			continue
		}
		enumerator := false
		for _, id := range scope.Cleanup {
			if id != 0 && int(id) <= len(p.Slots) && p.Slots[id-1].Type.Scalar == Enumerator {
				enumerator = true
			}
		}
		if !enumerator {
			report(p.Source, "only enumeration scopes can retain resources after a failed iteration")
		}
	}
}
