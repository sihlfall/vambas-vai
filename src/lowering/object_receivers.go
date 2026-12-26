package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
)

func (b *procedureBuilder) objectExpression(n *ast.Node) ir.ValueID {
	return b.rawExpression(n)
}

func (b *procedureBuilder) withReference(n *ast.Node, slot ir.SlotID) ir.ValueID {
	check := b.emit(ir.Instruction{Op: ir.OpWithCheck, Slot: slot, Type: ir.Type{Scalar: ir.Void, Form: ir.Result}, Effects: ir.MayRaise, Source: source(n)})
	b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{check}, OnError: ir.Propagate, Source: source(n)})
	t := ir.WithReferenceType(b.procedure.Slots[slot-1].Type)
	return b.emit(ir.Instruction{Op: ir.OpWithReference, Slot: slot, Type: t, Source: source(n)})
}

func (b *procedureBuilder) capturedObjectReceiver(n, with *ast.Node) ir.ValueID {
	if with == nil {
		return 0
	}
	expression := with.AsWithStatement().Expression
	if slot := b.objectCaptures[expression]; slot != 0 {
		return b.load(n, slot)
	}
	if slot := b.captures[expression]; slot != 0 && b.procedure.Slots[slot-1].Type.Record == 0 {
		return b.withReference(n, slot)
	}
	return 0
}

// recordObject returns the storage of n if it is a field of a Type. In u.O = x,
// the checker resolves u.O to the default property of the object in the field.
func (b *procedureBuilder) recordObject(n *ast.Node) *checker.Storage {
	if n == nil || n.Kind != ast.KindPropertyAccessExpression {
		return nil
	}
	symbol, access := b.checker.GetSymbolAtLocation(n), n.AsPropertyAccessExpression()
	if symbol == nil {
		return nil
	}
	receiver := access.Expression
	if receiver == nil && access.WithTarget != nil {
		receiver = access.WithTarget.AsWithStatement().Expression
	}
	storage := &checker.Storage{
		Kind: checker.StorageVariable, Node: n, Symbol: symbol, Type: b.checker.GetTypeOfSymbol(symbol),
		Receiver: receiver, WithTarget: access.WithTarget, Addressable: true, Writable: true,
	}
	if !b.isRecordField(storage) {
		return nil
	}
	return storage
}

func (b *procedureBuilder) objectReceiver(n, receiver, with *ast.Node) ir.ValueID {
	if captured := b.capturedObjectReceiver(n, with); captured != 0 {
		if b.types[captured].Form == ir.Reference {
			captured = b.readReference(n, captured)
		}
		return b.coerce(n, captured, ir.Type{Scalar: ir.Object})
	}
	if storage := b.recordObject(receiver); storage != nil && receiver == n {
		return b.coerce(n, b.readReference(n, b.reference(n, storage)), ir.Type{Scalar: ir.Object})
	}
	if receiver == n && receiver != nil {
		if symbol := b.checker.GetSymbolAtLocation(receiver); symbol != nil && symbol.Flags&ast.SymbolFlagsFunctionScopedVariable != 0 {
			storage := &checker.Storage{Kind: checker.StorageVariable, Node: receiver, Symbol: symbol, Type: b.checker.GetTypeOfSymbol(symbol), Addressable: true, Writable: true}
			if receiver.Kind == ast.KindPropertyAccessExpression {
				storage.Receiver = receiver.AsPropertyAccessExpression().Expression
				storage.WithTarget = receiver.AsPropertyAccessExpression().WithTarget
			}
			return b.coerce(n, b.readReference(n, b.reference(n, storage)), ir.Type{Scalar: ir.Object})
		}
	}
	if receiver == nil || receiver == n {
		b.unsupported(n, "unresolved object receiver")
		return 0
	}
	return b.coerce(n, b.objectExpression(receiver), ir.Type{Scalar: ir.Object})
}
func (b *procedureBuilder) objectWith(node *ast.Node) {
	n := node.AsWithStatement()
	if storage := b.checker.GetStorageAtLocation(n.Expression); storage != nil && storage.Type.Kind == checker.TypeVariant && storage.Addressable {
		b.referenceWith(node, b.reference(n.Expression, storage), nil)
		return
	}
	slot := ir.SlotID(0)
	if variant := (ir.Type{Scalar: ir.Variant}); b.checker.GetTypeAtLocation(n.Expression).Kind == checker.TypeVariant {
		// If the expression fails, members apply to Nothing.
		slot = b.addSlot(node, nil, "$with.value", variant, ir.LoopState, false)
		nothing := b.emit(ir.Instruction{Op: ir.OpObjectNull, Type: ir.Type{Scalar: ir.Object}, Source: source(node)})
		b.store(node, slot, b.coerce(node, nothing, variant))
	}
	value := b.objectExpression(n.Expression)
	if slot != 0 {
		value = b.coerce(node, value, ir.Type{Scalar: ir.Variant})
	} else {
		value = b.coerce(node, value, ir.Type{Scalar: ir.Object})
		t := b.types[value]
		if t.Scalar == ir.ObjectInstanceOf {
			t = ir.ViewOf(t.Class)
		}
		slot = b.addSlot(node, nil, "$with.object", t, ir.LoopState, false)
	}
	b.store(node, slot, value)
	parent := b.scope
	scope := ir.ScopeID(len(b.procedure.Scopes) + 1)
	b.procedure.Scopes = append(b.procedure.Scopes, ir.Scope{ID: scope, Parent: parent, Cleanup: []ir.SlotID{slot}})
	done := b.block(node)
	if b.objectCaptures == nil {
		b.objectCaptures = map[*ast.Node]ir.SlotID{}
	}
	b.objectCaptures[n.Expression] = slot
	b.scope = scope
	body := b.block(n.Statement)
	b.jump(body)
	b.link(b.statement, body, 0) // As in referenceWith.
	b.activate(body)
	b.sequence(n.Statement)
	b.fallthroughTo(done)
	delete(b.objectCaptures, n.Expression)
	b.scope = parent
	b.activate(done)
}
