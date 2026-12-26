package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

// A value operand is resolved and snapshotted before the next operand is
// evaluated. Read addressable Variants directly, without an intermediate copy.
func (b *procedureBuilder) valueOperand(n *ast.Node) ir.ValueID {
	for n.Kind == ast.KindParenthesizedExpression {
		n = n.AsParenthesizedExpression().Inner
	}
	var value ir.ValueID
	if _, early := b.earlyValues[n]; early {
		value = b.expression(n)
	} else if s := b.checker.GetStorageAtLocation(n); s != nil && s.Addressable && s.Type.Kind == checker.TypeVariant {
		value = b.reference(n, s)
	} else {
		value = b.expression(n)
	}
	return b.operandValue(n, value)
}

// lateOperand returns a reference to the left operand of e if it is a Variant
// variable that the right operand can change. The operator reads it last.
func (b *procedureBuilder) lateOperand(e *ast.BinaryExpression) ir.ValueID {
	n := e.Left
	for n.Kind == ast.KindParenthesizedExpression {
		n = n.AsParenthesizedExpression().Inner
	}
	s := b.variantVariable(n)
	if s == nil || !b.runsCode(e.Right) {
		return 0
	}
	return b.reference(n, s)
}

// operandValue returns the value of the operand n, which can be a reference.
func (b *procedureBuilder) operandValue(n *ast.Node, value ir.ValueID) ir.ValueID {
	if _, accessor := b.interfaceReferences[value]; accessor {
		value = b.readReference(n, value)
	}
	if ir.IsObject(b.types[value]) {
		value = b.coerce(n, value, ir.Type{Scalar: ir.Variant})
	}
	if b.types[value].Scalar != ir.Variant {
		return value
	}
	resolved := b.objectValue(n, value, 0)
	for i := len(b.referenceTokens[value]) - 1; i >= 0; i-- {
		b.operation(n, ir.OpReleaseElement, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, b.referenceTokens[value][i])
	}
	return resolved
}

func (b *procedureBuilder) managedStorage(n *ast.Node, op ir.Op, t ir.Type, slot ir.SlotID, args ...ir.ValueID) ir.ValueID {
	effects := ir.MayRaise | ir.ManagesLifetime
	if op == ir.OpStoreManaged || op == ir.OpLoadManaged && slot > 0 && (b.procedure.Slots[slot-1].AutoNew != 0 || b.procedure.Slots[slot-1].AutoClass != 0) {
		effects |= ir.WritesStorage
	}
	resultType := t
	resultType.Form = ir.Result
	return b.managedInstruction(n, ir.Instruction{Op: op, Type: resultType, Slot: slot, Args: args, Effects: effects, Source: source(n)})
}

func (b *procedureBuilder) managedInstruction(n *ast.Node, in ir.Instruction) ir.ValueID {
	t := in.Type
	t.Form = ir.Value
	id := b.emit(in)
	return b.emit(ir.Instruction{Op: ir.OpTry, Type: t, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
}

// storeMove consumes an owned temporary, such as a call result or a snapshot
// already copied from a variable. Never move a record that might already have
// exposed an address into its storage.
func (b *procedureBuilder) storeMove(destination ir.Type, value ir.ValueID, operand int) uint64 {
	t := b.types[value]
	if !ir.StorableOwner(t) || destination != t {
		return 0
	}
	for i := len(b.statement.Instructions) - 1; i >= 0; i-- {
		in := b.statement.Instructions[i]
		if in.ID == value {
			if in.Ownership == ir.Owned {
				return 1 << uint(operand)
			}
			return 0
		}
		if t.Scalar != ir.String {
			for _, arg := range in.Args {
				if arg == value {
					return 0
				}
			}
		}
	}
	return 0
}

func (b *procedureBuilder) variantLibraryCall(n *ast.Node, r *checker.CallResolution) ir.ValueID {
	a := r.Arguments[0].Expression
	kind := r.Signature.Declaration.Symbol.Library
	if kind == stdlib.VarType || kind == stdlib.IsEmpty || kind == stdlib.IsNull || kind == stdlib.IsMissing || kind == stdlib.IsArray {
		op, t := ir.OpVarType, ir.Type{Scalar: ir.Integer}
		if kind == stdlib.IsEmpty {
			op, t = ir.OpIsEmpty, ir.Type{Scalar: ir.Boolean}
		}
		if kind == stdlib.IsNull {
			op, t = ir.OpIsNull, ir.Type{Scalar: ir.Boolean}
		}
		if kind == stdlib.IsMissing {
			op, t = ir.OpIsMissing, ir.Type{Scalar: ir.Boolean}
		}
		if kind == stdlib.IsArray {
			op, t = ir.OpIsArray, ir.Type{Scalar: ir.Boolean}
		}
		if b.checker.GetTypeAtLocation(a).Kind != checker.TypeVariant {
			inputType := b.scalar(a, b.checker.GetTypeAtLocation(a), false)
			if ir.IsObject(inputType) && op != ir.OpIsMissing {
				// The query is about the value of the default member.
				value := b.coerce(n, b.objectExpression(a), ir.Type{Scalar: ir.Variant})
				return b.operation(n, op, t, ir.MayRaise|ir.ManagesLifetime, value)
			}
			if ir.IsObject(inputType) {
				b.objectExpression(a)
			} else if b.checker.GetCallResolution(a) != nil || a.Kind != ast.KindIdentifier {
				b.expression(a)
			}
			value := int64(0)
			if ir.Array(inputType) && op == ir.OpIsArray {
				value = -1
			}
			if op == ir.OpVarType {
				value = map[ir.Scalar]int64{ir.Boolean: 11, ir.Byte: 17, ir.Integer: 2, ir.Long: 3, ir.Single: 4, ir.Double: 5, ir.String: 8, ir.FixedString: 8, ir.Date: 7, ir.Currency: 6}[inputType.Scalar]
				if ir.Wide(inputType) {
					value = b.wideVarType(inputType)
				}
				if ir.Array(inputType) {
					element := ir.ElementType(inputType)
					value = 8192 + arrayTag(element)
					if ir.Wide(element) {
						value = 8192 + b.wideVarType(element)
					}
				}
			}
			return b.literal(n, t, value)
		}
		var input ir.ValueID
		if s := b.checker.GetStorageAtLocation(a); s != nil && s.Kind == checker.StorageVariable && s.Addressable {
			input = b.reference(a, s)
		} else {
			input = b.expression(a)
		}
		effects := ir.MayRaise | ir.ManagesLifetime
		if op == ir.OpIsMissing {
			effects = 0
		}
		return b.operation(n, op, t, effects, input)
	}
	value := b.expression(a)
	value = b.coerce(n, value, ir.Type{Scalar: ir.Variant})
	// Explicit scalar conversions have their own catalog helper contract: unlike
	// implicit Let coercion, they can extract the code from an Error Variant.
	return value // CVar preserves the input value and subtype.
}

// wideVarType is vbLongLong, except that LongPtr is vbLong on 32-bit targets.
func (b *procedureBuilder) wideVarType(t ir.Type) int64 {
	if t.Scalar == ir.LongPtr && b.program.PointerBits == 32 {
		return 3
	}
	return 20
}

// storeCopy stores an independent copy, for a caller that still uses value.
func (b *procedureBuilder) storeCopy(n *ast.Node, slot ir.SlotID, value ir.ValueID) {
	b.storeValue(n, slot, value, false)
}

// store can move an owned temporary into matching destination storage.
func (b *procedureBuilder) store(n *ast.Node, slot ir.SlotID, value ir.ValueID) {
	b.storeValue(n, slot, value, true)
}

func (b *procedureBuilder) storeValue(n *ast.Node, slot ir.SlotID, value ir.ValueID, move bool) {
	value = b.coerce(n, value, b.procedure.Slots[slot-1].Type)
	// ByRef Variant formals can be typed views; their existing adapter must
	// perform conversion before replacing the referent. Set has distinct ordering.
	if move && n.Kind == ast.KindLetStatement && !b.procedure.Slots[slot-1].ByRef && b.types[value] == (ir.Type{Scalar: ir.Variant}) {
		ref := b.emit(ir.Instruction{Op: ir.OpAddress, Type: ir.Type{Scalar: ir.Variant, Form: ir.Reference}, Slot: slot, Source: source(n)})
		b.retireAndInstall(n, ref, value)
		return
	}
	if t := b.types[value]; move && t.Scalar == ir.Record && !b.program.Records[t.Record-1].PlainData && b.storeMove(t, value, 0) != 0 {
		ref := b.emit(ir.Instruction{Op: ir.OpAddress, Type: ir.Type{Scalar: ir.Record, Record: t.Record, Form: ir.Reference}, Slot: slot, Source: source(n)})
		b.retireAndInstall(n, ref, value)
		return
	}
	if t := b.procedure.Slots[slot-1].Type; move && ir.IsObject(t) && b.canMoveObject(value) {
		t.Form = ir.Reference
		ref := b.emit(ir.Instruction{Op: ir.OpAddress, Type: t, Slot: slot, Source: source(n)})
		b.exchangeObject(n, ref, value)
		return
	}
	if t := b.procedure.Slots[slot-1].Type; t.Scalar == ir.FixedString {
		value = b.coerce(n, value, t)
		b.emit(ir.Instruction{Op: ir.OpStore, Type: ir.Type{Scalar: ir.Void}, Slot: slot, Args: []ir.ValueID{value}, Effects: ir.WritesStorage, Source: source(n)})
		return
	}
	if ir.Managed(b.types[value]) {
		in := ir.Instruction{Op: ir.OpStoreManaged, Type: ir.Type{Scalar: ir.Void, Form: ir.Result}, Slot: slot, Args: []ir.ValueID{value}, Effects: ir.MayRaise | ir.ManagesLifetime | ir.WritesStorage, Source: source(n)}
		if move {
			in.Moves = b.storeMove(b.procedure.Slots[slot-1].Type, value, 0)
		}
		b.managedInstruction(n, in)
		return
	}
	b.emit(ir.Instruction{Op: ir.OpStore, Type: ir.Type{Scalar: ir.Void}, Slot: slot, Args: []ir.ValueID{value}, Effects: ir.WritesStorage, Source: source(n)})
}

func (b *procedureBuilder) retireReference(n *ast.Node, ref ir.ValueID) {
	status := b.operation(n, ir.OpRetireReference, ir.Type{Scalar: ir.RetireStatus}, ir.MayRaise|ir.WritesStorage|ir.ManagesLifetime|ir.WritesAmbientErr, ref)
	b.operation(n, ir.OpRequireUnlocked, ir.Type{Scalar: ir.Void}, ir.MayRaise, status)
}

func (b *procedureBuilder) installMove(n *ast.Node, ref, value ir.ValueID) {
	b.emit(ir.Instruction{Op: ir.OpInstallMove, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{ref, value}, Effects: ir.WritesStorage | ir.ManagesLifetime, Source: source(n)})
}

func (b *procedureBuilder) retireAndInstall(n *ast.Node, ref, value ir.ValueID) {
	b.retireReference(n, ref)
	b.installMove(n, ref, value)
}

// Owning Variant projections are real storage, unlike a typed ByRef envelope or
// a late-bound element proxy. Keep the latter on their conversion adapters.
func (b *procedureBuilder) owningVariantReference(ref ir.ValueID) bool {
	for i := len(b.statement.Instructions) - 1; i >= 0; i-- {
		in := b.statement.Instructions[i]
		if in.ID != ref {
			continue
		}
		switch in.Op {
		case ir.OpFieldRef, ir.OpClassFieldRef:
			return true
		case ir.OpAddress:
			return !b.procedure.Slots[in.Slot-1].ByRef
		case ir.OpTry:
			if i > 0 && b.statement.Instructions[i-1].Op == ir.OpArrayLocateRef {
				return b.owningVariantArrayReference(b.statement.Instructions[i-1].Args[0])
			}
		}
		return false
	}
	return false
}

func (b *procedureBuilder) owningVariantArrayReference(ref ir.ValueID) bool {
	for i := len(b.statement.Instructions) - 1; i >= 0; i-- {
		in := b.statement.Instructions[i]
		if in.ID != ref {
			continue
		}
		switch in.Op {
		case ir.OpAddress:
			slot := b.procedure.Slots[in.Slot-1]
			return !slot.ByRef && !slot.ParamArray
		case ir.OpFieldRef, ir.OpClassFieldRef:
			return true
		}
		return false
	}
	return false
}

// exchangeObject consumes the prepared RHS and makes the displaced owner an
// ordinary cleanup-protected value. Only release may invoke termination. It
// raises the field cleanup error of an object it tears down, after the store.
func (b *procedureBuilder) canMoveObject(value ir.ValueID) bool {
	for i := len(b.statement.Instructions) - 1; i >= 0; i-- {
		in := b.statement.Instructions[i]
		if in.ID == value {
			return in.Ownership == ir.Owned || in.Op == ir.OpObjectNull
		}
	}
	return false
}

func (b *procedureBuilder) exchangeObject(n *ast.Node, ref, incoming ir.ValueID) {
	old := b.emit(ir.Instruction{Op: ir.OpObjectExchange, Type: ir.Type{Scalar: ir.Object}, Args: []ir.ValueID{ref, incoming}, Effects: ir.WritesStorage | ir.ManagesLifetime, Source: source(n)})
	b.operation(n, ir.OpObjectRelease, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime|ir.WritesAmbientErr|ir.MayRaise, old)
}
