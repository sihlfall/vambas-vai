package ir

// COMReceiver marks an executable foreign-envelope entry, rather than a native
// language-callable procedure. Its ordinary slots and CFG spell out preparation,
// invocation, publication and cleanup. The outer sink supplies the invocation
// context/callback and the borrowed incoming headers in declaration order:
// com_argument and com_argument_index take a declaration index, and the sink
// maps it back to the rgvarg position of a rejection. Owned frame cells all
// converge on Exit, whose explicit clears run on success and every local error.
type COMReceiver struct {
	Event EventID
	Owned []SlotID
	Exit  StatementID
}

var comReceiverOpNames = [...]string{
	"com_argument", "variant_header_tag", "variant_header_pointer", "variant_header_payload",
	"pointer_reference", "reference_pointer", "pointer_read", "variant_indirect",
	"variant_scalar_source", "array_input_check", "variant_import", "interface_query",
	"interface_publish", "dispatch_import_into", "dispatch_export_into", "object_constraint_status",
	"object_retain_into", "scalar_convert_into", "hresult_from_status", "event_handler_invoke",
	"owner_clear", "com_argument_index", "com_object_select",
}

func COMReceiverOperation(op Op) bool { return op >= OpCOMArgument && op <= OpCOMObjectSelect }

func COMReceiveEffects(op Op) Effects {
	switch op {
	case OpCOMParamArrayPack, OpCOMMemberStatus, OpCOMVariantImport, OpCOMInterfaceQuery, OpCOMInterfacePublish, OpCOMDispatchImport,
		OpCOMDispatchExport, OpCOMObjectConstraint, OpCOMObjectSelect, OpCOMObjectRetain, OpCOMScalarConvert, OpCOMClear:
		return CallsExternal | ManagesLifetime | WritesStorage
	case OpCOMHandlerInvoke:
		return RaiseEventEffects &^ MayRaise
	case OpCOMResultMove, OpCOMResultPublish, OpCOMMissingValue, OpCOMVariantIndirect, OpCOMScalarSource, OpCOMSetArgument, OpStore:
		return WritesStorage
	}
	return 0
}

func receiveObjectReference(t Type) bool {
	return t.Form == Reference && (t.Scalar == Object || t.Scalar == ObjectDeclaredAs || t.Scalar == ObjectViewOf)
}

func receiveCellType(t Type) bool {
	return t == (Type{Scalar: COMPointer}) || t == (Type{Scalar: BorrowedVariantHeader}) ||
		t == (Type{Scalar: Variant}) || (t.Scalar == Object || t.Scalar == ObjectDeclaredAs || t.Scalar == ObjectViewOf) && t.Form == Value ||
		t == (Type{Scalar: String}) || NumericArrayElement(t) || (Array(t) && NumericArrayElement(ElementType(t))) ||
		t == (Type{Scalar: ArrayString}) || t == (Type{Scalar: ArrayVariant}) ||
		t.Scalar == LongLong || t.Scalar == LongPtr || Array(t)
}

func verifyCOMReceiver(program *Program, p *Procedure, index int, report func(Source, string, ...any)) {
	bad := func(message string) { report(p.Source, message) }
	r := p.COMReceiver
	var parameters []EventParameter
	var expectedInvocations int
	if pub := p.COMPublic; pub != nil {
		r = &COMReceiver{Owned: pub.Owned, Exit: pub.Exit}
		if p.COMReceiver != nil || pub.Class == 0 || int(pub.Class) > len(program.Classes) || pub.Member == 0 || int(pub.Member) > len(program.Procedures) {
			bad("invalid COM public identity")
			return
		}
		member := program.Procedures[pub.Member-1]
		if member.Class != pub.Class || pub.Kind != InvokeMethod && pub.Kind != InvokeGet && pub.Kind != InvokeLet && pub.Kind != InvokeSet || p.Source != member.Source {
			bad("invalid COM public member")
		}
		for _, a := range pub.Parameters {
			parameters = append(parameters, EventParameter{Type: a.Type, Class: a.Class, Builtin: a.Builtin, ByRef: a.ByRef})
		}
	} else {
		e := program.Event(r.Event)
		if e == nil {
			bad("invalid COM receiver event")
			return
		}
		parameters = e.Parameters
		expectedInvocations = 1
		if program.Classes[r.Event.Class-1].COMEvents == nil {
			bad("COM receiver requires a COM event")
		}
		if p.Source.FileName != e.Source.FileName || p.Source.Range != e.Source.Range {
			bad("receiver provenance differs from its event")
		}
	}
	if p.ID != ProcedureID(index+1) || p.Name == "" || !p.Sender.IsZero() || p.Class != 0 || p.Receiver != 0 || p.Invocation != nil || p.COMMember != nil || len(p.Parameters) != 0 || p.ReturnType != (Type{Scalar: Long}) {
		bad("invalid COM entry identity/signature")
		return
	}
	owned := make(map[SlotID]bool)
	for _, id := range r.Owned {
		if id == 0 || int(id) > len(p.Slots) || owned[id] {
			bad("invalid/duplicate receiver owner")
			continue
		}
		t := p.Slots[id-1].Type
		if t != (Type{Scalar: Variant}) && !ObjectValue(t) && t != (Type{Scalar: String}) && t != (Type{Scalar: COMPointer}) && !(p.COMPublic != nil && Array(t)) {
			bad("invalid receiver owner type")
		}
		owned[id] = true
	}
	for i, slot := range p.Slots {
		if slot.ID != SlotID(i+1) || !receiveCellType(slot.Type) || slot.Type.Scalar == ObjectViewOf && p.COMPublic == nil || slot.Type.Form != Value || slot.ByRef || slot.Kind != Temporary && slot.Kind != Local && slot.Kind != FunctionResult || slot.AutoClass != 0 || slot.AutoNew != 0 || slot.ParamArray || slot.Global != 0 || len(slot.Bounds) != 0 {
			bad("invalid receiver frame cell")
		}
		if (slot.Type.Scalar == Variant || IsObject(slot.Type) || slot.Type.Scalar == String || p.COMPublic != nil && Array(slot.Type)) && !owned[slot.ID] {
			bad("managed receiver cell requires cleanup ownership")
		}
	}
	if p.ResultSlot == 0 || int(p.ResultSlot) > len(p.Slots) || p.Slots[p.ResultSlot-1].Type != (Type{Scalar: Long}) || r.Exit == 0 || int(r.Exit) > len(p.Statements) {
		bad("receiver requires HRESULT storage and a cleanup exit")
		return
	}
	allValues := make(map[ValueID]bool)
	invocations := 0
	snapshots := 0
	clears := []SlotID{}
	for i, s := range p.Statements {
		if s == nil || s.ID != StatementID(i+1) {
			bad("invalid receiver block")
			continue
		}
		if s.ErrorMode != 0 || s.Scope != 0 || len(s.Cleanup) != 0 || s.Handler != 0 {
			bad("receiver uses explicit HRESULT control and frame cleanup")
		}
		values := make(map[ValueID]Type)
		origins := make(map[ValueID]SlotID)
		var pendingMember ValueID
		for _, in := range s.Instructions {
			if pendingMember != 0 && in.Op != OpStore && in.Op != OpCOMMemberStatus {
				bad("public member status must be recorded before publication or cleanup")
			}
			args := make([]Type, len(in.Args))
			for j, id := range in.Args {
				var ok bool
				args[j], ok = values[id]
				if !ok {
					bad("receiver operand does not dominate use")
				}
			}
			verifyLocale(program, p, in, args, bad)
			if in.ID != 0 {
				if allValues[in.ID] {
					bad("duplicate receiver value")
				}
				allValues[in.ID] = true
			}
			if in.Type.IsResult() || in.OnError != NoErrorContinuation || in.Callee != 0 && !(p.COMPublic != nil && (in.Op == OpCall || in.Op == OpInterfaceCall)) || in.External != 0 {
				bad("receiver uses plain statuses and explicit CFG")
			}
			if COMReceiveEffects(in.Op)&^in.Effects != 0 {
				bad("missing receiver effects")
			}
			if in.Effects&^p.Effects != 0 {
				bad("receiver effect summary is incomplete")
			}
			ref := func(j int, scalar Scalar) bool {
				return j < len(args) && args[j] == (Type{Scalar: scalar, Form: Reference})
			}
			objectRef := func(j int) bool { return j < len(args) && RawObjectReference(args[j]) }
			ptr := func(j int) bool { return j < len(args) && args[j] == (Type{Scalar: COMPointer}) }
			header := func(j int) bool { return ref(j, Variant) || ref(j, BorrowedVariantHeader) }
			array := func(j int) bool { return j < len(args) && Array(args[j]) && args[j].Form == Reference }
			out := func(j int) bool { return j < len(in.Args) && owned[origins[in.Args[j]]] }
			want := Type{Scalar: Void}
			ok := true
			switch in.Op {
			case OpConstant:
				want = in.Type
				ok = len(args) == 0 && (want == (Type{Scalar: Long}) || want == (Type{Scalar: Boolean}) || want == (Type{Scalar: COMPointer}) && in.Integer == 0)
			case OpLoad, OpStore, OpAddress:
				if in.Slot == 0 || int(in.Slot) > len(p.Slots) {
					ok = false
					break
				}
				t := p.Slots[in.Slot-1].Type
				if in.Op == OpAddress {
					want = t
					want.Form = Reference
					origins[in.ID] = in.Slot
					ok = len(args) == 0
				} else if in.Op == OpLoad {
					want = t
					ok = len(args) == 0 && (t.Scalar == Long || t.Scalar == Boolean || t.Scalar == COMPointer)
				} else {
					ok = len(args) == 1 && args[0] == t && (t.Scalar == Long || t.Scalar == Boolean || t.Scalar == COMPointer) && !owned[in.Slot]
				}
			case OpEqual, OpNotEqual, OpLess:
				want = Type{Scalar: Boolean}
				ok = len(args) == 2 && args[0] == args[1] && (args[0] == (Type{Scalar: Long}) || args[0] == (Type{Scalar: COMPointer}) || p.COMPublic != nil && args[0] == (Type{Scalar: Boolean}))
			case OpAnd, OpOr:
				want = in.Type
				ok = len(args) == 2 && args[0] == want && args[1] == want && (want == (Type{Scalar: Long}) || want == (Type{Scalar: Boolean}))
			case OpCOMArgument:
				want = Type{Scalar: Variant, Form: Reference}
				ok = len(args) == 0 && in.Integer >= 0 && int(in.Integer) < len(parameters)
			case OpCOMHeaderTag:
				want = Type{Scalar: Long}
				ok = len(args) == 1 && header(0)
			case OpCOMHeaderPointer, OpCOMHeaderPayload:
				want = Type{Scalar: COMPointer}
				ok = len(args) == 1 && header(0)
			case OpCOMPointerReference:
				want = in.Type
				ok = len(args) == 1 && ptr(0) && want.Form == Reference
				t := want
				t.Form = Value
				ok = ok && receiveCellType(t) && t.Scalar != ObjectViewOf
			case OpCOMReferencePointer:
				want = Type{Scalar: COMPointer}
				ok = len(args) == 1 && args[0].Form == Reference && args[0].Scalar != ObjectViewOf
			case OpCOMPointerRead:
				want = Type{Scalar: COMPointer}
				ok = len(args) == 1 && (ref(0, COMPointer) || objectRef(0) || ref(0, String) || array(0))
			case OpCOMVariantIndirect:
				want = Type{Scalar: Long}
				ok = len(args) == 2 && ref(0, BorrowedVariantHeader) && ref(1, Variant)
			case OpCOMScalarSource:
				want = Type{Scalar: Long}
				ok = len(args) == 1 && ref(0, BorrowedVariantHeader)
			case OpCOMArrayInputCheck:
				want = Type{Scalar: Long}
				ok = len(args) == 2 && ptr(0) && args[1] == want
			case OpCOMVariantImport:
				want = Type{Scalar: Long}
				ok = len(args) == 2 && ref(0, Variant) && out(0) && header(1)
			case OpCOMInterfaceQuery:
				want = Type{Scalar: Long}
				ok = len(args) == 2 && ref(0, COMPointer) && out(0) && ptr(1) && int(in.Class) <= len(program.Classes)
			case OpCOMInterfacePublish:
				ok = len(args) == 2 && ref(0, COMPointer) && ref(1, COMPointer) && out(1)
			case OpCOMDispatchImport:
				want = Type{Scalar: Long}
				ok = len(args) == 2 && objectRef(0) && out(0) && ptr(1)
			case OpCOMDispatchExport:
				want = Type{Scalar: Long}
				ok = len(args) == 2 && ref(0, COMPointer) && out(0) && receiveObjectReference(args[1])
			case OpCOMObjectConstraint:
				want = Type{Scalar: Long}
				ok = len(args) == 1 && objectRef(0) && out(0) && int(in.Class) <= len(program.Classes) && in.Integer >= 0 && in.Integer <= 4 && (in.Class != 0 || in.Integer != 0) && !(in.Class != 0 && in.Integer != 0)
			case OpCOMObjectSelect:
				want = Type{Scalar: Long}
				target, source := ViewOf(in.Class), DeclaredAs(in.Class)
				target.Form, source.Form = Reference, Reference
				ok = p.COMPublic != nil && len(args) == 2 && args[0] == target && args[1] == source &&
					out(0) && out(1) && in.Class != 0 && int(in.Class) <= len(program.Classes)
			case OpCOMObjectRetain:
				ok = len(args) == 2 && ref(0, COMPointer) && out(0) && receiveObjectReference(args[1])
			case OpCOMScalarConvert:
				want = Type{Scalar: Long}
				ok = len(args) == 2 && args[0].Form == Reference && header(1)
				if ok {
					t := args[0]
					t.Form = Value
					ok = NumericArrayElement(t) || t.Scalar == String || Wide(t)
					if t.Scalar == String {
						ok = ok && out(0)
					}
				}
			case OpCOMStatusHRESULT:
				want = Type{Scalar: Long}
				ok = len(args) == 1 && args[0] == want && (in.Integer >= 0 && in.Integer <= 2)
			case OpCOMHandlerInvoke:
				invocations++
				ok = len(args) == len(parameters)
				for j, t := range args {
					if j < len(parameters) {
						expected := parameters[j].Type
						expected.Form = Reference
						if t != expected {
							ok = false
						}
					}
				}
			case OpCOMClear:
				ok = len(args) == 1 && out(0)
				if len(in.Args) > 0 {
					if s.ID == r.Exit {
						clears = append(clears, origins[in.Args[0]])
					}
				}
			case OpCall, OpInterfaceCall:
				want = Type{Scalar: Long}
				ok = p.COMPublic != nil && in.Callee != 0 && int(in.Callee) <= len(program.Procedures)
				if ok {
					callee := program.Procedures[in.Callee-1]
					member := in.Callee == p.COMPublic.Member
					if in.Op == OpInterfaceCall && !member {
						ok = false
					}
					start := 0
					if member {
						pendingMember = in.ID
						start = 1
						invocations++
					}
					ok = ok && len(args) == len(callee.Parameters)-start && callee.COMReceiver == nil && callee.COMPublic == nil
					for j, a := range args {
						if j+start >= len(callee.Parameters) {
							ok = false
							break
						}
						t := callee.Slots[callee.Parameters[j+start]-1].Type
						t.Form = Reference
						ok = ok && a == t
					}
					if callee.ReturnType.Scalar == Void {
						ok = ok && in.Slot == 0
					} else {
						ok = ok && in.Slot != 0 && int(in.Slot) <= len(p.Slots)
						if ok {
							ok = p.Slots[in.Slot-1].Type == callee.ReturnType
						}
					}
				}
			case OpCOMHeaderLong:
				want = Type{Scalar: Long}
				ok = p.COMPublic != nil && len(args) == 1 && header(0)
			case OpCOMArgumentPointer:
				want = Type{Scalar: COMPointer}
				ok = p.COMPublic != nil && len(args) == 0 && in.Integer >= 0 && int(in.Integer) < len(parameters)
			case OpCOMResultPointer:
				want = Type{Scalar: COMPointer}
				ok = p.COMPublic != nil && len(args) == 0
			case OpCOMParamArrayPack:
				want = Type{Scalar: Long}
				ok = p.COMPublic != nil && len(args) == 2 && ref(0, ArrayVariant) && out(0) && args[1] == (Type{Scalar: Long}) && in.Integer >= 0 && int(in.Integer) < len(parameters)
				if ok {
					ok = p.COMPublic.Parameters[in.Integer].ParamArray
				}
			case OpCOMMemberStatus:
				ok = p.COMPublic != nil && len(args) == 1 && args[0] == (Type{Scalar: Long}) && in.Args[0] == pendingMember && pendingMember != 0
				pendingMember = 0
				snapshots++
			case OpCOMResultMove:
				ok = p.COMPublic != nil && len(args) == 2 && ref(0, Variant) && out(0) && args[1].Form == Reference
			case OpCOMResultPublish, OpCOMMissingValue:
				ok = p.COMPublic != nil && len(args) == 1 && ref(0, Variant) && out(0)
			case OpCOMSetArgument:
				ok = len(args) == 0 && in.Integer >= 0 && int(in.Integer) < len(parameters)
			default:
				ok = false
			}
			if !ok || in.Type != want || in.Type.Scalar != Void && in.ID == 0 || in.Type.Scalar == Void && in.ID != 0 {
				bad("invalid receiver operation: " + in.Op.String())
			}
			if in.ID != 0 {
				values[in.ID] = in.Type
			}
		}
		if pendingMember != 0 {
			bad("public member status missing after call")
		}
		switch s.End {
		case Return:
			if s.ID != r.Exit {
				bad("receiver returns without owner cleanup")
			}
		case Jump:
			if s.Target == 0 || int(s.Target) > len(p.Statements) {
				bad("invalid receiver edge")
			}
		case Branch:
			if values[s.Condition] != (Type{Scalar: Boolean}) || s.Target == 0 || int(s.Target) > len(p.Statements) || s.FalseTarget == 0 || int(s.FalseTarget) > len(p.Statements) {
				bad("invalid receiver branch")
			}
		default:
			bad("invalid receiver block terminator")
		}
	}
	if pub := p.COMPublic; pub != nil && COMPublicSignatureSupported(program.Procedures[pub.Member-1], pub.Parameters) {
		expectedInvocations = 1
	}
	if p.COMPublic != nil && snapshots != expectedInvocations {
		bad("public entry requires one member status snapshot per invocation")
	}
	if invocations != expectedInvocations {
		bad("receiver requires exactly one handler invocation")
	}
	if len(clears) != len(r.Owned) {
		bad("receiver cleanup does not cover its owners")
	} else {
		for i, id := range clears {
			if id != r.Owned[i] {
				bad("receiver cleanup must follow its explicit owner order")
			}
		}
	}
	// All explicit edges must terminate at the single cleanup exit. No retry or
	// loop can repeat an acquisition/publication or bypass owner destruction.
	color := make(map[StatementID]int)
	var walk func(StatementID)
	walk = func(id StatementID) {
		if id == 0 || int(id) > len(p.Statements) {
			return
		}
		if color[id] == 1 {
			bad("cycle in receiver CFG")
			return
		}
		if color[id] == 2 {
			return
		}
		color[id] = 1
		s := p.Statements[id-1]
		if s != nil && s.End != Return {
			walk(s.Target)
			if s.End == Branch {
				walk(s.FalseTarget)
			}
		}
		color[id] = 2
	}
	walk(1)
	for _, s := range p.Statements {
		if s != nil && color[s.ID] == 0 {
			bad("unreachable receiver block")
		}
	}
}
