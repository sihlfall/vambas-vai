package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (b *procedureBuilder) eachOperation(n *ast.Node, op ir.Op, t ir.Type, slot ir.SlotID, args ...ir.ValueID) ir.ValueID {
	effects := ir.EachEffects(b.program, op)
	in := ir.Instruction{Op: op, Type: t, Slot: slot, Args: args, Effects: effects, Source: source(n)}
	if effects&ir.MayRaise != 0 {
		in.Type.Form = ir.Result
	}
	value := b.emit(in)
	if effects&ir.MayRaise != 0 {
		value = b.emit(ir.Instruction{Op: ir.OpTry, Type: t, Args: []ir.ValueID{value}, OnError: ir.Propagate, Source: source(n)})
	}
	return value
}

func (b *procedureBuilder) forEachStatement(node *ast.Node) {
	n := node.AsForEachStatement()
	header := b.statement
	counterStorage := b.checker.GetStorageAtLocation(n.Initializer)
	counterType := b.scalar(n.Initializer, counterStorage.Type, false)
	located := counterStorage.Kind == checker.StorageArrayElement
	if counterStorage.Kind != checker.StorageVariable && !located {
		b.unsupported(node, "For Each counter requires variable storage")
		return
	}
	if counterType.Scalar != ir.Variant && !ir.IsObject(counterType) {
		b.unsupported(node, "For Each counter must be Variant or Object")
		return
	}
	declared := b.checker.GetTypeAtLocation(n.Expression)
	classType := declared
	if declared.HostedControl != nil {
		classType = declared.HostedControl
	}
	array := declared.Kind == checker.TypeArray
	storage := b.checker.GetStorageAtLocation(n.Expression)
	iterator := b.addSlot(node, nil, "$each.iterator", ir.Type{Scalar: ir.Enumerator}, ir.LoopState, false)
	var owners []ir.SlotID
	var ref ir.ValueID
	if array || declared.Kind == checker.TypeVariant {
		if storage.Addressable || b.variantElement(storage) {
			ref = b.reference(n.Expression, storage)
		} else {
			value := b.expression(n.Expression)
			t := b.types[value]
			owner := b.addSlot(node, nil, "$each.source", t, ir.LoopState, false)
			b.store(node, owner, value)
			owners = append(owners, owner)
			t.Form = ir.Reference
			ref = b.emit(ir.Instruction{Op: ir.OpAddress, Type: t, Slot: owner, Source: source(node)})
		}
		owners = append(owners, b.retainReferenceObjects(node, ref)...)
		b.protectReference(n.Expression, ref)
		for _, token := range b.referenceTokens[ref] {
			slot := b.addSlot(node, nil, "$each.lock", b.types[token], ir.LoopState, false)
			b.emit(ir.Instruction{Op: ir.OpKeepElement, Slot: slot, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{token}, Effects: ir.ManagesLifetime | ir.WritesStorage, Source: source(node)})
			owners = append(owners, slot)
		}
	} else {
		ref = b.expression(n.Expression)
	}
	if array {
		b.eachOperation(node, ir.OpEachArray, ir.Type{Scalar: ir.Void}, iterator, ref)
	} else if declared.Symbol != nil && declared.Symbol.Library == stdlib.IUnknown {
		b.eachOperation(node, ir.OpEachUnknown, ir.Type{Scalar: ir.Void}, 0, ref)
	} else if class := b.classes[classType.Symbol]; class != 0 && b.program.Classes[class-1].COM == nil {
		member := b.checker.GetEnumerationMember(declared)
		if member == nil {
			b.eachOperation(node, ir.OpEachMissing, ir.Type{Scalar: ir.Void}, 0, ref)
		} else {
			b.eachOperation(node, ir.OpEachObjectCheck, ir.Type{Scalar: ir.Void}, 0, ref)
			ref = b.projectDesignerControl(node, ref, n.Expression, class)
			declaration := member.ValueDeclaration
			if declaration.Kind != ast.KindFunctionDeclaration {
				declaration = ast.PropertyAccessor(member, ast.KindGetAccessor)
			}
			callee := b.procedures[declaration]
			result := ir.ValueID(0)
			if b.interfaceClasses[class] {
				result = b.interfaceCall(node, callee.ID, ref)
			} else {
				ref = b.classOperation(node, ir.OpClassCheck, class, ir.MayRaise, ref)
				id := b.emit(ir.Instruction{Op: ir.OpCall, Type: ir.ResultOf(callee.ReturnType), Callee: callee.ID, Args: []ir.ValueID{ref}, Effects: ir.MayRaise, Source: source(node)})
				result = b.emit(ir.Instruction{Op: ir.OpTry, Type: callee.ReturnType, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(node)})
			}
			b.eachOperation(node, ir.OpEachAdopt, ir.Type{Scalar: ir.Void}, iterator, result)
		}
	} else {
		b.eachOperation(node, ir.OpEachAcquire, ir.Type{Scalar: ir.Void}, iterator, ref)
		if declared.Kind == checker.TypeVariant && ir.IsObject(counterType) {
			// Payload belongs to the raising operation, immediately before Try.
			b.statement.Instructions[len(b.statement.Instructions)-2].Integer = 1
		}
	}
	if !array && declared.Kind == checker.TypeVariant && !storage.Addressable && !b.variantElement(storage) {
		b.eachOperation(node, ir.OpEachSourceRelease, ir.Type{Scalar: ir.Void}, 0, ref)
	}
	parent := b.scope
	scope := ir.ScopeID(len(b.procedure.Scopes) + 1)
	b.procedure.Scopes = append(b.procedure.Scopes, ir.Scope{ID: scope, Parent: parent, Cleanup: append(owners, iterator), KeepOnError: true})
	done := b.block(node)
	b.scope = scope
	first, body, next := b.block(node), b.block(n.Statement), b.block(node)
	b.exits[node] = done
	b.jump(first)
	// A failed acquisition or first fetch resumes into the body once. A failed
	// later fetch resumes after the loop and retains its state until exit.
	b.link(header, body, 0)
	step := func(region, recovery *ir.Statement) {
		b.activate(region)
		if array && located {
			// Like OpEachNext, evaluate the indices of the counter once per step.
			index := b.eachOperation(node, ir.OpEachIndex, ir.Type{Scalar: ir.LongLong}, iterator)
			count := b.eachOperation(node, ir.OpEachCount, ir.Type{Scalar: ir.LongLong}, iterator)
			fetch, last := b.block(node), b.block(node)
			b.branch(b.compare(node, ir.OpLess, index, count), fetch, last)
			b.link(region, recovery, 0)
			b.activate(last)
			b.eachOperation(node, ir.OpEachClear, ir.Type{Scalar: ir.Void}, 0, b.reference(n.Initializer, counterStorage))
			b.jump(done)
			b.link(last, recovery, 0)
			b.activate(fetch)
			counter := b.reference(n.Initializer, counterStorage)
			b.eachOperation(node, ir.OpEachClear, ir.Type{Scalar: ir.Void}, 0, counter)
			index = b.eachOperation(node, ir.OpEachIndex, ir.Type{Scalar: ir.LongLong}, iterator)
			element := ir.ElementType(b.types[ref])
			element.Form = ir.Reference
			value := b.readReference(node, b.eachOperation(node, ir.OpEachElement, element, iterator, index))
			b.writeReference(node, counter, b.coerce(node, value, counterType))
			b.eachOperation(node, ir.OpEachAdvance, ir.Type{Scalar: ir.Void}, iterator)
			b.jump(body)
			b.link(fetch, recovery, 0)
			return
		}
		counter := b.reference(n.Initializer, counterStorage)
		if array {
			index := b.eachOperation(node, ir.OpEachIndex, ir.Type{Scalar: ir.LongLong}, iterator)
			b.eachOperation(node, ir.OpEachClear, ir.Type{Scalar: ir.Void}, 0, counter)
			count := b.eachOperation(node, ir.OpEachCount, ir.Type{Scalar: ir.LongLong}, iterator)
			fetch := b.block(node)
			b.branch(b.compare(node, ir.OpLess, index, count), fetch, done)
			b.link(region, recovery, 0)
			b.activate(fetch)
			index = b.eachOperation(node, ir.OpEachIndex, ir.Type{Scalar: ir.LongLong}, iterator)
			element := ir.ElementType(b.types[ref])
			element.Form = ir.Reference
			cell := b.eachOperation(node, ir.OpEachElement, element, iterator, index)
			value := b.readReference(node, cell)
			counter = b.reference(n.Initializer, counterStorage)
			b.writeReference(node, counter, b.coerce(node, value, counterType))
			b.eachOperation(node, ir.OpEachAdvance, ir.Type{Scalar: ir.Void}, iterator)
			b.jump(body)
			b.link(fetch, recovery, 0)
		} else {
			op := ir.OpEachNext
			if ir.IsObject(counterType) {
				op = ir.OpEachObjectNext
			}
			more := b.eachOperation(node, op, ir.Type{Scalar: ir.Boolean}, iterator, counter)
			if op == ir.OpEachObjectNext {
				// Payload belongs to the raising operation, immediately before Try.
				in := &b.statement.Instructions[len(b.statement.Instructions)-2]
				in.Class = b.classes[counterStorage.Type.Symbol]
				in.Integer = int64(virtualClass(counterStorage.Type.Symbol))
			}
			b.branch(more, body, done)
			b.link(region, recovery, 0)
		}
	}
	step(first, body)
	b.activate(body)
	b.sequence(n.Statement)
	b.fallthroughTo(next)
	step(next, done)
	b.scope = parent
	b.activate(done)
}
