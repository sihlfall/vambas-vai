package ir

import "sihlfall.ch/vambas-vai/typelib"

// CALL keeps the SDK result and exception owned until failure reporting and
// source-order publication have completed. The result move itself cannot fail.
const COMCallEffects = ManagesLifetime | WritesStorage | CallsExternal

// CaptureIndex reports whether OpArrayIndex takes an index of type t. The
// default member of an object receives an index with its own type; the other
// types are boxed.
func CaptureIndex(t Type) bool {
	return t == Type{Scalar: Long} || t == Type{Scalar: Integer} || t == Type{Scalar: Byte} || t == Type{Scalar: Variant}
}

func CallOperation(op Op) bool { return op >= OpCallQuery && op <= OpCallVariantSlotRef }

// CALL captures numeric/BSTR cell addresses without retaining their array.
// CallByName applies the same policy to Variant cells; direct CALL keeps its
// VariantSlotRef and array guard. Fixed Strings and nominal Objects use their
// separate conversion temporaries.
func CallBorrowReferenceSource(t Type) bool {
	if t.Form != Reference {
		return false
	}
	t.Form = Value
	return NumericArrayElement(t) || Wide(t) || t == (Type{Scalar: String}) || t == (Type{Scalar: Variant})
}

func verifyCOMCallRegions(p *Procedure, report func(Source, string, ...any)) {
	for _, s := range p.Statements {
		if s == nil {
			continue
		}
		definitions := make(map[ValueID]Instruction)
		targets := make(map[ValueID]ValueID)
		names := make(map[ValueID]ValueID)
		type frame struct {
			target                   ValueID
			checked, taken, released bool
		}
		frames := make(map[ValueID]*frame)
		for _, in := range s.Instructions {
			bad := func(message string) { report(in.Source, "%s: %s", in.Op, message) }
			definitions[in.ID] = in
			switch in.Op {
			case OpTry:
				if len(in.Args) == 1 {
					if def := definitions[in.Args[0]]; len(def.Args) == 1 {
						if def.Op == OpCallQuery {
							targets[in.ID] = def.Args[0]
						}
						if def.Op == OpCallNames {
							names[in.ID] = def.Args[0]
						}
					}
				}
			case OpCallInvoke:

				if len(in.Args) < 2 {
					continue
				}
				if receiver, ok := targets[in.Args[0]]; !ok || receiver != in.Args[1] {
					bad("receiver differs from the queried target")
				}
				put := 0
				for i, name := range in.Names {
					if name == "\x01value" {
						put++
						if i != 0 {
							bad("put value must precede other named arguments")
						}
					}
				}
				if put > 1 {
					bad("duplicate put value")
				}
				resolved := len(in.Args) > 2 && definitions[in.Args[2]].Type == (Type{Scalar: CallNames})
				if resolved {
					if names[in.Args[2]] != in.Args[0] {
						bad("names were resolved on another target")
					}
					resolved := definitions[in.Args[2]]
					var ids Instruction
					if resolved.Op == OpTry && len(resolved.Args) == 1 {
						ids = definitions[resolved.Args[0]]
					} else {
						bad("names require successful name resolution")
					}
					if len(ids.Names) != len(in.Names)-put || in.Integer != 0 {
						bad("name resolution differs from the named header vector")
					}
				} else if len(in.Names) != put {
					bad("named arguments require resolved DISPIDs")
				}
				frames[in.ID] = &frame{target: in.Args[0]}
			case OpVTableInvoke:
				if len(in.Args) == 0 {
					continue
				}
				success := definitions[in.Args[0]]
				if success.Op != OpTry || len(success.Args) != 1 || definitions[success.Args[0]].Op != OpCallQuery ||
					definitions[success.Args[0]].Class != in.Class || in.Class == 0 {
					bad("vtable call requires a selected receiver for its declaring interface")
				}
				for _, id := range in.Args[1:] {
					arg := definitions[id]
					if arg.Type == (Type{Scalar: Variant, Form: Reference}) &&
						(arg.Op != OpTry || len(arg.Args) != 1 || definitions[arg.Args[0]].Op != OpVTableVariantOut) {
						bad("vtable Variant output requires a prepared output cell")
					}
				}
			case OpCallFailure:
				if len(in.Args) != 2 {
					continue
				}
				f := frames[in.Args[1]]
				if f == nil || f.target != in.Args[0] || f.checked || f.released {
					bad("failure check requires its fresh invocation frame")
				} else {
					f.checked = true
				}
			case OpCallResult, OpCallRelease:
				if len(in.Args) != 1 {
					continue
				}
				f := frames[in.Args[0]]
				if f == nil || !f.checked || f.released || in.Op == OpCallResult && f.taken {
					bad("result or release requires a checked, live invocation frame")
				} else if in.Op == OpCallResult {
					f.taken = true
				} else {
					f.released = true
				}
			}
		}
		for _, f := range frames {
			if !f.checked {
				report(s.Source, "CALL invocation requires a failure check")
			}
		}
	}
}

func verifyVTableCall(program *Program, in Instruction, args []Type, bad func(string)) Effects {
	if in.Callee == 0 || int(in.Callee) > len(program.Procedures) {
		bad("unknown vtable method")
		return 0
	}
	callee := program.Procedures[in.Callee-1]
	if callee == nil || callee.COMMember == nil || callee.COMMember.VTable == nil || in.Class == 0 || callee.Class != in.Class {
		bad("callee is not a vtable method of the selected interface")
		return 0
	}
	t, effects := callee.ReturnType, COMCallEffects
	retval := ObjectValue(t)
	count := len(callee.Parameters)
	if retval {
		t = Type{Scalar: Void}
		count++
	}
	if callee.COMMember.VTable.HRESULT {
		t = ResultOf(t)
		effects |= MayRaise | WritesAmbientErr
	}
	if in.Type != t || !vtableScalar(callee.ReturnType, true) && !(retval && callee.COMMember.VTable.HRESULT) {
		bad("incorrect vtable result type")
	}
	if len(args) == 0 || args[0] != (Type{Scalar: DispatchRef}) || len(args) != count {
		bad("incorrect vtable operands")
		return effects
	}
	if retval && !vtableObjectOutput(args[len(args)-1], callee.ReturnType) {
		bad("incorrect vtable retval cell")
	}
	for i, id := range callee.Parameters[1:] {
		if id == 0 || int(id) > len(callee.Slots) {
			bad("invalid vtable parameter slot")
			continue
		}
		p := callee.Slots[id-1]
		if !vtableParameter(program, p) {
			bad("unsupported vtable parameter representation")
		}
		if IsObject(p.Type) {
			if p.ByRef && !vtableObjectOutput(args[i+1], p.Type) || !p.ByRef && args[i+1] != ViewOf(p.Type.Class) {
				bad("vtable object argument requires the declared COM interface")
			}
			continue
		}
		t := p.Type
		if p.ByRef {
			t.Form = Reference
		}
		if !SameType(args[i+1], t) {
			bad("incorrect vtable argument type")
		}
	}
	return effects
}

func vtableParameter(program *Program, p Slot) bool {
	t := p.Type
	if IsObject(t) {
		return t.Class != 0 && int(t.Class) <= len(program.Classes) && program.Classes[t.Class-1].COM != nil
	}
	return vtableScalar(t, false) || t.Scalar == Record && p.ByRef && t.Record != 0 &&
		int(t.Record) <= len(program.Records) && program.Records[t.Record-1].PlainData ||
		t.Scalar == Variant && p.ByRef || t.Scalar == LongPtr && !p.ByRef
}

func vtableObjectOutput(actual, declared Type) bool {
	return IsObject(actual) && actual.Form == Reference && actual.Class == declared.Class &&
		(actual.Scalar == ObjectDeclaredAs || actual.Scalar == ObjectViewOf)
}

func vtableScalar(t Type, allowVoid bool) bool {
	if t.Form != Value {
		return false
	}
	switch t.Scalar {
	case Byte, Integer, Long, LongLong, Single, Double, Boolean:
		return true
	case Void:
		return allowVoid
	}
	return false
}

func verifyCOMCallOperation(program *Program, in Instruction, args []Type, bad func(string)) Effects {
	plain := SuccessType(in.Type)
	switch in.Op {
	case OpCallVariantSlotRef:
		if len(args) != 1 || args[0] != (Type{Scalar: Variant, Form: Reference}) || plain != (Type{Scalar: VariantSlotRef}) {
			bad("CALL Variant preparation requires Variant storage")
		}
		return VariantSlotRefEffects
	case OpCallBorrowReference:
		if len(args) != 1 || !CallBorrowReferenceSource(args[0]) || in.Type != (Type{Scalar: BorrowedVariantHeader}) {
			bad("CALL raw reference requires numeric, String or Variant storage and returns a borrowed header")
		}
		return 0
	case OpCallLet, OpCallConvert:
		if len(args) != 1 || args[0] != (Type{Scalar: Variant}) || in.Op == OpCallLet && plain != (Type{Scalar: Variant}) || in.Op == OpCallConvert && (!BorrowVariantHeaderSource(plain) || IsObject(plain) && plain.Scalar != Object) {
			bad("CALL result coercion requires a raw Variant and a scalar destination")
		}
		if in.Op == OpCallLet && (in.Integer < 0 || in.Integer > 2) {
			bad("invalid number of default members")
		}
		return COMCallEffects | MayRaise | InvocationEffects(program)
	case OpCallArgument:
		variant := Type{Scalar: Variant}
		if len(args) != 1 || args[0] != variant || in.Type != ResultOf(variant) ||
			in.Integer < 0 || in.Integer > 0xffff || !typelib.ForeignAutomationTag(uint16(in.Integer)) {
			bad("CALL argument conversion requires a Variant and a foreign scalar VARTYPE")
		}
		return COMCallEffects | MayRaise
	case OpCallQuery:
		if len(args) != 1 || !ObjectValue(args[0]) && args[0] != (Type{Scalar: InvocationCapture}) || plain != (Type{Scalar: DispatchRef}) {
			bad("CALL query requires an Object or InvocationCapture and returns DispatchRef")
		}
		if in.Integer != 0 && (in.Integer != 1 || in.Member != "" || args[0] != (Type{Scalar: InvocationCapture})) {
			bad("CALL query applies an index only to an InvocationCapture without a member")
		}
		if in.Class != 0 && (int(in.Class) > len(program.Classes) || program.Classes[in.Class-1].COM == nil) {
			bad("CALL query requires a referenced dispinterface")
		}
		return COMCallEffects | MayRaise
	case OpCallNames:
		if len(args) != 1 || args[0] != (Type{Scalar: DispatchRef}) || plain != (Type{Scalar: CallNames}) || in.Member == "" {
			bad("CALL names requires a dispatch owner and a nonempty member name")
		}
		for _, name := range in.Names {
			if name == "" || name == "\x01value" {
				bad("CALL name vector contains a positional or property-put marker")
			}
		}
		return COMCallEffects | MayRaise
	case OpCallInvoke:
		if len(args) < 2 || args[0] != (Type{Scalar: DispatchRef}) || !ObjectValue(args[1]) && args[1] != (Type{Scalar: InvocationCapture}) || plain != (Type{Scalar: CallFrame}) || in.Type.IsResult() {
			bad("CALL invoke requires dispatch, captured receiver and ABI headers")
		}
		start := 2
		if len(args) > start && args[start] == (Type{Scalar: CallNames}) {
			start++
		}
		for _, t := range args[start:] {
			if t != (Type{Scalar: BorrowedVariantHeader}) && t != (Type{Scalar: VariantSlotRef}) {
				bad("CALL invoke requires borrowed headers or Variant slot resources")
			}
		}
		if len(in.Names) > len(args)-start || in.Integer < -2147483648 || in.Integer > 2147483647 {
			bad("invalid CALL DISPID or named argument count")
		}
		kind := in.Invocation &^ (InvokeDiscard | InvokeParentheses)
		if kind != InvokeMethod && kind != InvokeGet && kind != InvokeMethod|InvokeGet && kind != InvokeLet && kind != InvokeSet {
			bad("invalid CALL invocation flags")
		}
		if (kind == InvokeLet || kind == InvokeSet) && (len(in.Names) == 0 || in.Names[0] != "\x01value") {
			bad("CALL put requires the property-put DISPID first")
		}
		return COMCallEffects | (InvocationEffects(program) &^ MayRaise)
	case OpCallFailure:
		if len(args) != 2 || args[0] != (Type{Scalar: DispatchRef}) || args[1] != (Type{Scalar: CallFrame}) || plain != (Type{Scalar: Void}) {
			bad("CALL failure requires dispatch and its raw call frame")
		}
		return COMCallEffects | MayRaise | WritesAmbientErr
	case OpCallResult, OpCallRelease:
		want := Type{Scalar: Variant}
		if in.Op == OpCallRelease {
			want.Scalar = Void
		}
		if len(args) != 1 || args[0] != (Type{Scalar: CallFrame}) || in.Type != want {
			bad("CALL result/release requires a raw call frame")
		}
		return ManagesLifetime | CallsExternal
	}
	return 0
}
