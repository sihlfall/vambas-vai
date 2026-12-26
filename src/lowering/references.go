package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
)

func (b *procedureBuilder) vtableOutputArgument(arg *checker.ArgumentBinding, t ir.Type) (ir.ValueID, argumentCopyBack) {
	n := arg.Expression
	switch arg.Mode {
	case checker.ArgumentReference:
		if t.Scalar == ir.Variant && arg.PreserveStorageType {
			b.unsupported(n, "typed storage for a vtable VARIANT output")
			return 0, argumentCopyBack{}
		}
		return b.reference(n, arg.Storage), argumentCopyBack{}
	case checker.ArgumentCopyBack:
		if !ir.IsObject(t) {
			b.unsupported(n, "typed storage for a vtable VARIANT output")
			return 0, argumentCopyBack{}
		}
		destination := b.reference(n, arg.Storage)
		temporary := b.vtableOutputStorage(n, t)
		return temporary, argumentCopyBack{
			destination: destination, temporary: temporary, conversion: arg.CopyBack, node: n,
		}
	default:
		if t.Scalar == ir.Variant && arg.Mode == checker.ArgumentTemporary && !arg.ForcedValue && b.variantElement(arg.Storage) {
			return b.reference(n, arg.Storage), argumentCopyBack{}
		}
		// Expressions are evaluated normally. The server receives an empty
		// output cell whose contents are discarded at statement cleanup.
		if ir.IsObject(t) {
			b.objectExpression(n)
		} else {
			b.expression(n)
		}
		return b.vtableOutputStorage(n, t), argumentCopyBack{}
	}
}

func (b *procedureBuilder) vtableOutputStorage(n *ast.Node, t ir.Type) ir.ValueID {
	slot := b.addSlot(n, nil, "$vtable.output", t, ir.Temporary, false)
	t.Form = ir.Reference
	return b.emit(ir.Instruction{Op: ir.OpAddress, Type: t, Slot: slot, Source: source(n)})
}

func (b *procedureBuilder) vtableCall(n *ast.Node, callee *ir.Procedure, args []ir.ValueID) ir.ValueID {
	query := b.emit(ir.Instruction{
		Op: ir.OpCallQuery, Type: ir.ResultOf(ir.Type{Scalar: ir.DispatchRef}),
		Args: []ir.ValueID{args[0]}, Class: callee.Class, Effects: ir.COMCallEffects | ir.MayRaise, Source: source(n),
	})
	args[0] = b.emit(ir.Instruction{
		Op: ir.OpTry, Type: ir.Type{Scalar: ir.DispatchRef}, Args: []ir.ValueID{query},
		OnError: ir.Propagate, Source: source(n),
	})
	for i, id := range callee.Parameters[1:] {
		param := callee.Slots[id-1]
		if !param.ByRef && ir.IsObject(param.Type) && b.types[args[i+1]] != ir.ViewOf(param.Type.Class) {
			args[i+1] = b.classOperation(n, ir.OpClassCast, param.Type.Class, ir.MayRaise|ir.ManagesLifetime, args[i+1])
		}
		if param.ByRef && ir.IsObject(param.Type) {
			empty := b.emit(ir.Instruction{Op: ir.OpObjectNull, Type: ir.ViewOf(param.Type.Class), Source: source(n)})
			b.exchangeObject(n, args[i+1], empty)
		}
		if param.ByRef && param.Type.Scalar == ir.Variant {
			ref := ir.Type{Scalar: ir.Variant, Form: ir.Reference}
			args[i+1] = b.operation(n, ir.OpVTableVariantOut, ref, ir.COMCallEffects|ir.MayRaise|ir.WritesAmbientErr, args[i+1])
		}
	}
	instruction := ir.Instruction{
		Op: ir.OpVTableInvoke, Type: callee.ReturnType, Args: args,
		Class: callee.Class, Callee: callee.ID, Effects: ir.COMCallEffects, Source: source(n),
	}
	if !callee.COMMember.VTable.HRESULT {
		return b.emit(instruction)
	}
	var retval ir.ValueID
	if ir.IsObject(callee.ReturnType) {
		// Use an owned cell so a pointer returned together with a failing
		// HRESULT is released on the error edge.
		retval = b.vtableOutputStorage(n, callee.ReturnType)
		instruction.Args = append(instruction.Args, retval)
		instruction.Type = ir.Type{Scalar: ir.Void}
	}
	result := instruction.Type
	instruction.Type = ir.ResultOf(result)
	instruction.Effects |= ir.MayRaise | ir.WritesAmbientErr
	status := b.emit(instruction)
	value := b.emit(ir.Instruction{
		Op: ir.OpTry, Type: result, Args: []ir.ValueID{status},
		OnError: ir.Propagate, Source: source(n),
	})
	if retval != 0 {
		return b.readReference(n, retval)
	}
	return value
}

// Preserve the source actual's form at an imported call site. A native wrapper
// cannot distinguish a real ByRef actual from an expression temporary, nor an
// omitted optional from its declared default.
func (b *procedureBuilder) referenceCall(n *ast.Node, r *checker.CallResolution, receiver, setValue ir.ValueID, callee *ir.Procedure) ir.ValueID {
	receiverLast := receiver == 0 && b.receiverLast(r)
	if !receiverLast {
		receiver = b.callReceiver(n, r, receiver)
	}
	call := &comCall{b: b, n: n}
	headers := make(map[int]ir.ValueID)
	maximum := -1
	var tokens []ir.ValueID
	for _, argumentIndex := range argumentOrder(r) {
		arg := r.Arguments[argumentIndex]
		if arg.Mode == checker.ArgumentMissing || arg.Mode == checker.ArgumentDefault {
			continue
		}
		index := arg.ParameterIndex
		if index > maximum {
			maximum = index
		}
		setter := (callee.COMMember.Kind == ir.InvokeLet || callee.COMMember.Kind == ir.InvokeSet) && index == len(r.Signature.Parameters)-1
		if setter && setValue == 0 && arg.Expression != nil && arg.SourceIndex < 0 {
			setValue = b.evaluateSetter(r)
		}
		if setter && setValue != 0 {
			if b.types[setValue].Form == ir.Reference {
				setValue = b.readReference(n, setValue)
			}
			headers[index] = call.importedValue(n, setValue, callee.COMMember.Parameters[index].Type)
			continue
		}
		switch arg.Mode {
		case checker.ArgumentReference:
			ref := b.reference(arg.Expression, arg.Storage)
			if auto := b.autoReferences[ref]; auto.class != 0 || auto.builtin != 0 {
				b.readReference(arg.Expression, ref)
			}
			declared := b.checker.GetTypeAtLocation(arg.Expression)
			headers[index] = call.reference(arg.Expression, ref, b.classes[declared.Symbol], int64(virtualClass(declared.Symbol)))
			tokens = append(tokens, b.referenceTokens[ref]...)
		case checker.ArgumentCopyBack:
			if arg.Storage.Type.Kind == checker.TypeString {
				var owners []ir.ValueID
				headers[index], owners = call.fixed(arg.Expression, arg.Storage)
				tokens = append(tokens, owners...)
			} else {
				ref := b.reference(arg.Expression, arg.Storage)
				declared := b.checker.GetTypeAtLocation(arg.Expression)
				headers[index] = call.reference(arg.Expression, ref, b.classes[declared.Symbol], int64(virtualClass(declared.Symbol)))
				tokens = append(tokens, b.referenceTokens[ref]...)
			}
		case checker.ArgumentValue, checker.ArgumentTemporary:
			var value ir.ValueID
			if arg.Conversion != nil && arg.Conversion.Kind == checker.ConversionSet {
				value = b.objectExpression(arg.Expression)
			} else {
				value = b.expression(arg.Expression)
			}
			value = b.conversion(arg.Expression, value, arg.Conversion)
			headers[index] = call.importedValue(arg.Expression, value, callee.COMMember.Parameters[index].Type)
		default:
			b.unsupported(n, "imported COM argument form")
			return 0
		}
	}
	var args []ir.ValueID
	names := make([]string, maximum+1)
	for i := 0; i <= maximum; i++ {
		header := headers[i]
		if header == 0 {
			missing := b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: ir.Type{Scalar: ir.Variant}, Integer: 2, Source: source(n)})
			header = call.value(n, missing)
		}
		args = append(args, header)
	}
	kind := callee.COMMember.Kind
	if kind == ir.InvokeLet || kind == ir.InvokeSet {
		names[maximum] = "\x01value"
	}
	if kind == ir.InvokeMethod {
		if callee.ReturnType.Scalar == ir.Void || n.Parent != nil && n.Parent.Kind == ast.KindCallStatement && b.checker.GetCallResolution(n) == r {
			kind |= ir.InvokeDiscard
		} else {
			kind |= ir.InvokeGet
		}
	} else if kind == ir.InvokeGet && callee.ReturnType.Scalar == ir.ObjectDeclaredAs {
		kind |= ir.InvokeMethod
	}
	if receiverLast {
		receiver = b.callReceiver(n, r, 0)
	}
	value := call.invoke(receiver, "", callee.Class, callee.COMMember.ID, kind, args, names)
	for i := len(tokens) - 1; i >= 0; i-- {
		b.operation(n, ir.OpReleaseElement, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, tokens[i])
	}
	if callee.ReturnType.Scalar == ir.Void || kind&ir.InvokeDiscard != 0 {
		return value
	}
	if t := callee.ReturnType; t.Scalar == ir.ObjectDeclaredAs {
		// VB6 selects the declared view at the call, before assigning or using
		// the result. A result without that view raises 13 there.
		value = b.coerce(n, value, ir.Type{Scalar: ir.Object})
		op := ir.OpClassCast
		if b.canMoveObject(value) {
			op = ir.OpClassCastMove
		}
		return b.classOperation(n, op, t.Class, ir.MayRaise|ir.ManagesLifetime, value)
	}
	return b.coerce(n, value, callee.ReturnType)
}
