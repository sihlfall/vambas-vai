package ir

// ReferenceBarrier identifies operations across which an unprotected array
// reference cannot remain live. Lock acquisition and Try never run user code.
// Allocation alone is not a barrier: plain records and Strings can be copied
// without reentry. Storage replacement remains a barrier independently of calls.
func ReferenceBarrier(program *Program, in Instruction, args []Type) bool {
	switch in.Op {
	case OpInstallMove, OpRetireReference, OpPrepareObjectExchange:
		if len(args) == 0 {
			return true
		}
		t := args[0]
		t.Form = Value
		return referenceValueMayReplaceArray(program, t, nil) || in.Op != OpInstallMove && ReferenceValueMayReenter(program, t)
	case OpObjectExchange:
		// A pointer exchange cannot invalidate a captured storage provider.
		// Reentry and disposal happen at the separate consuming release.
		return false
	case OpAnsiEncode, OpAnsiDecode:
		return false // Scalar conversion leaves cannot replace an array provider.
	case OpTry, OpArrayLocateRef, OpArrayRefAcquire:
		return false
	case OpReleaseElement:
		return in.Effects&CallsExternal != 0
	case OpLen, OpLenB:
		if len(args) == 1 && args[0].Scalar == String {
			return false // A typed String length cannot invoke a default member.
		}
	case OpLoadManaged:
		return ReferenceValueMayReenter(program, SuccessType(in.Type))
	case OpStoreManaged:
		return len(args) == 0 || referenceValueMayReplaceArray(program, args[0], nil) || ReferenceValueMayReenter(program, args[0])
	case OpCall, OpInterfaceCall, OpRaiseEvent, OpVarPtr, OpObjPtr, OpMoveMemory, OpZeroMemory:
		return true
	}
	if in.Op == OpReadReference || in.Op == OpWriteReference {
		if len(args) == 0 {
			return true
		}
		t := args[0]
		t.Form = Value
		if in.Op == OpWriteReference && referenceValueMayReplaceArray(program, t, nil) {
			return true
		}
		return ReferenceValueMayReenter(program, t)
	}
	if MayInvokeDefault(in) || in.Effects&CallsExternal != 0 {
		return true
	}
	if in.Effects&WritesStorage != 0 && in.Op != OpStore {
		return true
	}
	if in.Effects&ManagesLifetime != 0 {
		first := Type{}
		if len(args) > 0 {
			first = args[0]
		}
		return InstructionMayInvokeTermination(program, in, first)
	}
	return false
}

// Inline fixed fields retain their addresses during assignment. Dynamic array
// slots inside a record can instead be replaced, even without object callbacks.
func referenceValueMayReplaceArray(program *Program, t Type, path map[RecordID]bool) bool {
	if Array(t) {
		return true
	}
	if t.Scalar != Record {
		return false
	}
	if t.Record == 0 || int(t.Record) > len(program.Records) || path[t.Record] {
		return true
	}
	r := program.Records[t.Record-1]
	if r.PlainData {
		return false
	}
	if path == nil {
		path = make(map[RecordID]bool)
	}
	path[t.Record] = true
	defer delete(path, t.Record)
	for _, field := range r.Fields {
		ft := field.Type
		if Array(ft) && len(field.Bounds) != 0 {
			ft = ElementType(ft)
		}
		if referenceValueMayReplaceArray(program, ft, path) {
			return true
		}
	}
	return false
}

// Lifetime bookkeeping alone does not imply a callback. In particular typed
// array guards, plain-record copies and BSTR ownership have no terminator.
func InstructionMayInvokeTermination(program *Program, in Instruction, first Type) bool {
	if !MayInvokeTermination(in, first) {
		return false
	}
	t := SuccessType(in.Type)
	if in.Op == OpReadReference || in.Op == OpWriteReference || in.Op == OpStoreManaged || in.Op == OpRetireReference || in.Op == OpPrepareObjectExchange {
		t = first
		t.Form = Value
	}
	switch in.Op {
	case OpReadReference, OpWriteReference, OpLoadManaged, OpStoreManaged, OpTry, OpRetireReference, OpPrepareObjectExchange, OpPrepareRecord:
		if !Element(t) && !InternalResource(t) {
			return ReferenceValueMayReenter(program, t)
		}
	}
	return true
}

func EntryMayInvokeTermination(program *Program, p *Procedure) bool {
	for _, slot := range p.Slots {
		if !slot.ByRef && slot.Kind != GlobalAlias && Managed(slot.Type) && ReferenceValueMayReenter(program, slot.Type) {
			return true
		}
	}
	for _, global := range program.Globals {
		if ReferenceValueMayReenter(program, global.Type) {
			return true
		}
	}
	return false
}

// ReferenceValueMayReenter describes managed copies, including failure cleanup.
// Nominal record layouts are acyclic for inline fields; recursive array fields
// are conservatively treated as reentrant.
func ReferenceValueMayReenter(program *Program, t Type) bool {
	seen := make(map[RecordID]bool)
	var visit func(Type) bool
	visit = func(t Type) bool {
		if Array(t) {
			t = ElementType(t)
		}
		switch t.Scalar {
		case Object, ObjectDeclaredAs, ObjectViewOf, ObjectInstanceOf, Variant:
			return true
		case Record:
			if t.Record == 0 || int(t.Record) > len(program.Records) || seen[t.Record] {
				return true
			}
			if program.Records[t.Record-1].PlainData {
				return false
			}
			seen[t.Record] = true
			for _, f := range program.Records[t.Record-1].Fields {
				if visit(f.Type) {
					return true
				}
			}
			delete(seen, t.Record)
		}
		return false
	}
	return visit(t)
}

// Record preparation calls SDK providers only when a field can carry managed
// objects or erased Variant payloads. BSTR/POD copies cannot reenter user code.
func RecordPreparationEffects(program *Program, t Type) Effects {
	effects := MayRaise | ManagesLifetime
	if ReferenceValueMayReenter(program, t) {
		effects |= CallsExternal
	}
	return effects
}
