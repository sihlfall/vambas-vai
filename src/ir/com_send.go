package ir

// The sender borrows its sink and the raising activation's parameter values.
// DispatchRef retains its owning meaning elsewhere; only this parameter load
// yields a borrowed interface pointer, whose sole consumer is dispatch_invoke.
func SenderSinkSlot(p *Procedure, id SlotID) bool {
	return !p.Sender.IsZero() && len(p.Parameters) > 0 && p.Parameters[0] == id && id != 0 && int(id) <= len(p.Slots) && p.Slots[id-1].Kind == Parameter && p.Slots[id-1].Type == (Type{Scalar: DispatchRef}) && !p.Slots[id-1].ByRef
}

func BorrowedSinkLoad(p *Procedure, in Instruction) bool {
	return in.Op == OpLoad && in.Type == (Type{Scalar: DispatchRef}) && SenderSinkSlot(p, in.Slot)
}

func BorrowVariantHeaderSource(t Type) bool {
	return (t.Form == Value || t.Form == Reference) && (NumericArrayElement(Type{Scalar: t.Scalar}) || Wide(Type{Scalar: t.Scalar}) || t.Scalar == String || ObjectValue(t) || RawObjectReference(t) || t.Scalar == Variant) && t.StringLength == 0
}

const DispatchInvokeEffects = RaiseEventEffects &^ MayRaise
const SendCheckEffects = MayRaise | WritesStorage | ManagesLifetime | CallsExternal
const VariantSlotRefEffects = MayRaise | ManagesLifetime | CallsExternal

func verifyCOMSender(program *Program, p *Procedure, report func(Source, string, ...any)) {
	if p.Sender.IsZero() {
		return
	}
	bad := func(message string) { report(p.Source, message) }
	e := program.Event(p.Sender)
	if e == nil {
		bad("sender names an unknown event")
		return
	}
	c := program.Classes[p.Sender.Class-1]
	if c.COMEvents == nil || c.COM != nil || p.Class != 0 || p.Receiver != 0 || p.Invocation != nil || p.COMMember != nil || p.ReturnType != (Type{Scalar: Void}) || p.ResultSlot != 0 || len(p.Parameters) != len(e.Parameters)+1 || len(p.Slots) != len(p.Parameters) || !SenderSinkSlot(p, p.Parameters[0]) {
		bad("invalid COM sender signature")
		return
	}
	if p.Source.FileName != e.Source.FileName || p.Source.Range != e.Source.Range {
		bad("sender provenance differs from its event")
	}
	for i, param := range e.Parameters {
		id := p.Parameters[i+1]
		if id == 0 || int(id) > len(p.Slots) {
			continue
		}
		s := p.Slots[id-1]
		if s.Type != param.Type || s.ByRef != param.ByRef || s.ParamArray || s.AutoClass != 0 || s.AutoNew != 0 {
			bad("sender parameter differs from its event")
		}
	}
	// A sender is one recovery region: acquired view resources remain live
	// across invocation and every checked publication, then unwind together.
	if len(p.Statements) != 1 || p.Statements[0] == nil || p.Statements[0].End != Return {
		bad("sender requires one returning recovery region")
		return
	}
	invoked := false
	for _, in := range p.Statements[0].Instructions {
		switch in.Op {
		case OpDispatchInvoke:
			if invoked || in.Event != p.Sender {
				bad("sender requires exactly one invocation of its event")
			}
			invoked = true
		case OpVariantSlotPublish, OpObjectSlotCheck, OpArrayCheck, OpVariantSlotRelease:
			if !invoked {
				bad("sender publication and release must follow invocation")
			}
		case OpBorrowVariantHeader, OpVariantRef, OpArrayCell, OpVariantSlotRef:
			if invoked {
				bad("sender headers must precede invocation")
			}
		case OpAddress, OpLoad, OpTry:
		default:
			bad("unexpected operation in COM sender")
		}
	}
	if !invoked {
		bad("sender requires exactly one invocation of its event")
	}
}

func verifyCOMSendOperation(program *Program, p *Procedure, in Instruction, args []Type, bad func(string)) Effects {
	plain := SuccessType(in.Type)
	if p.Sender.IsZero() && in.Op == OpDispatchInvoke {
		bad("SEND invocation requires a sender procedure")
	}
	switch in.Op {
	case OpDispatchInvoke:
		event := program.Event(in.Event)
		if len(args) == 0 || args[0] != (Type{Scalar: DispatchRef}) || in.Type != (Type{Scalar: Long}) || event == nil {
			bad("dispatch invocation requires a sink, event and headers, returning Long HRESULT")
		} else {
			if len(args) != len(event.Parameters)+1 {
				bad("dispatch invocation arity differs from event")
			}
			for _, t := range args[1:] {
				if t != (Type{Scalar: BorrowedVariantHeader}) && t != (Type{Scalar: VariantSlotRef}) {
					bad("dispatch invocation requires borrowed headers or Variant slot resources")
				}
			}
		}
		return DispatchInvokeEffects
	case OpArrayCell:
		if len(args) != 1 || !Array(args[0]) || args[0].Form != Reference || in.Type != args[0] {
			bad("array cell requires and returns the same typed array reference")
		}
		return 0
	case OpVariantSlotRef:
		if len(args) != 1 || args[0] != (Type{Scalar: Variant, Form: Reference}) || plain != (Type{Scalar: VariantSlotRef}) {
			bad("Variant slot preparation requires Variant storage and returns VariantSlotRef")
		}
		return VariantSlotRefEffects
	case OpVariantSlotPublish, OpVariantSlotRelease:
		if len(args) != 1 || args[0] != (Type{Scalar: VariantSlotRef}) || plain != (Type{Scalar: Void}) {
			bad("Variant slot publication/release requires VariantSlotRef and returns Void")
		}
		if in.Op == OpVariantSlotRelease {
			return ManagesLifetime | CallsExternal
		}
		return SendCheckEffects
	case OpObjectSlotCheck:
		want := Type{Scalar: Object}
		if in.Class != 0 {
			want = ViewOf(in.Class)
		}
		if len(args) != 1 || args[0] != (Type{Scalar: Object, Form: Reference}) || plain != want || in.Class == 0 && in.Integer == 0 || int(in.Class) > len(program.Classes) || in.Integer < 0 || in.Integer > 4 || in.Class != 0 && in.Integer != 0 {
			bad("Object check requires constrained Object storage")
		}
		return SendCheckEffects
	case OpArrayCheck:
		if len(args) != 1 || !Array(args[0]) || args[0].Form != Reference || plain != (Type{Scalar: Void}) {
			bad("array check requires typed array storage and returns Void")
		}
		return SendCheckEffects
	}
	return 0
}
