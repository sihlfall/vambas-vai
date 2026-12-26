package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/typelib"
)

// Each occurrence has its own evaluated header and publication. In particular,
// two fixed Strings or nominal Objects never share a conversion temporary.
type comCall struct {
	b             *procedureBuilder
	n             *ast.Node
	publications  []func()
	resources     []ir.ValueID
	mayIndexArray bool
	indexed       bool // v(1), but not v!k
}

func (b *procedureBuilder) rawCallResult(value ir.ValueID) bool {
	for i := len(b.statement.Instructions) - 1; i >= 0; i-- {
		in := b.statement.Instructions[i]
		if in.ID != value {
			continue
		}
		switch in.Op {
		case ir.OpCallResult, ir.OpCallLet, ir.OpCallByName, ir.OpRTCCallByName:
			return true
		case ir.OpTry:
			return b.rawCallResult(in.Args[0])
		case ir.OpCall:
			return b.program.Procedures[in.Callee-1].COMMember != nil
		}
		return false
	}
	return false
}

// objectValue follows at most levels default members, or with 0 all of them.
func (b *procedureBuilder) objectValue(n *ast.Node, value ir.ValueID, levels int) ir.ValueID {
	in := ir.Instruction{
		Op: ir.OpObjectValue, Type: ir.ResultOf(ir.Type{Scalar: ir.Variant}), Args: []ir.ValueID{value}, Integer: int64(levels),
		Effects: ir.MayRaise | ir.ManagesLifetime | ir.WritesStorage, Source: source(n),
	}
	if b.rawCallResult(value) {
		in.Op, in.Effects = ir.OpCallLet, ir.COMCallEffects|ir.MayRaise
	}
	return b.managedInstruction(n, in)
}

func (c *comCall) reference(n *ast.Node, ref ir.ValueID, class ir.ClassID, builtin int64) ir.ValueID {
	b := c.b
	t := b.types[ref]
	if !c.mayIndexArray && t.Scalar != ir.Variant && ir.CallBorrowReferenceSource(t) {
		return b.operation(n, ir.OpCallBorrowReference, ir.Type{Scalar: ir.BorrowedVariantHeader}, 0, ref)
	}
	if t.Scalar == ir.Variant {
		view := b.operation(n, ir.OpCallVariantSlotRef, ir.Type{Scalar: ir.VariantSlotRef}, ir.VariantSlotRefEffects, ref)
		c.resources = append(c.resources, view)
		c.publications = append(c.publications, func() {
			b.operation(n, ir.OpVariantSlotPublish, ir.Type{Scalar: ir.Void}, ir.SendCheckEffects, view)
		})
		return view
	}
	cell := ref
	if ir.Array(t) {
		if t.Scalar == ir.ArrayObject {
			b.operation(n, ir.OpPrepareObjectArrayView, ir.Type{Scalar: ir.Void}, ir.MayRaise|ir.WritesStorage|ir.ManagesLifetime, ref)
		}
		cell = b.operation(n, ir.OpArrayCell, t, 0, ref)
		c.publications = append(c.publications, func() {
			b.operation(n, ir.OpArrayCheck, ir.Type{Scalar: ir.Void}, ir.SendCheckEffects, ref)
		})
	} else if ir.IsObject(t) && (class != 0 || builtin != 0) {
		valueType := t
		valueType.Form = ir.Value
		value := b.operation(n, ir.OpReadReference, valueType, ir.MayRaise|ir.ManagesLifetime, ref)
		cell = b.typedArgumentTemporary(n, value, "$call.object", ir.Type{Scalar: ir.Object})
		temporary := cell
		c.publications = append(c.publications, func() {
			t := ir.Type{Scalar: ir.Object}
			if class != 0 {
				t = ir.ViewOf(class)
			}
			id := b.emit(ir.Instruction{Op: ir.OpObjectSlotCheck, Type: ir.ResultOf(t), Class: class, Integer: builtin, Args: []ir.ValueID{temporary}, Effects: ir.SendCheckEffects, Source: source(n)})
			value := b.emit(ir.Instruction{Op: ir.OpTry, Type: t, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
			b.writeReference(n, ref, value)
		})
	}
	return b.operation(n, ir.OpVariantRef, ir.Type{Scalar: ir.BorrowedVariantHeader}, 0, cell)
}

func (c *comCall) fixed(n *ast.Node, storage *checker.Storage) (ir.ValueID, []ir.ValueID) {
	b := c.b
	destination, temporary := b.fixedStringArgument(n, storage)
	c.publications = append(c.publications, func() {
		b.copyBackString(n, destination, temporary)
	})
	return c.reference(n, temporary, 0, 0), b.referenceTokens[destination]
}

func (c *comCall) value(n *ast.Node, value ir.ValueID) ir.ValueID {
	b := c.b
	t := b.types[value]
	if t == (ir.Type{Scalar: ir.BorrowedVariantHeader}) {
		return value
	}
	if !ir.BorrowVariantHeaderSource(t) {
		value = b.coerce(n, value, ir.Type{Scalar: ir.Variant})
	}
	return b.operation(n, ir.OpBorrowVariantHeader, ir.Type{Scalar: ir.BorrowedVariantHeader}, 0, value)
}

func (c *comCall) importedValue(n *ast.Node, value ir.ValueID, t typelib.ValueType) ir.ValueID {
	b := c.b
	if t.Pointer {
		// VB6 sends void* parameters as integer addresses in VT_I4. Keep the
		// checked conversion on wider targets so an address cannot be truncated.
		value = b.coerce(n, value, ir.Type{Scalar: ir.Long})
	} else if t.AutomationTag != 0 {
		variant := ir.Type{Scalar: ir.Variant}
		value = b.coerce(n, value, variant)
		prepared := b.emit(ir.Instruction{Op: ir.OpCallArgument, Type: ir.ResultOf(variant),
			Integer: int64(t.AutomationTag), Args: []ir.ValueID{value}, Effects: ir.COMCallEffects | ir.MayRaise, Source: source(n)})
		value = b.emit(ir.Instruction{Op: ir.OpTry, Type: variant, Args: []ir.ValueID{prepared}, OnError: ir.Propagate, Source: source(n)})
	}
	return c.value(n, value)
}

func (c *comCall) invoke(receiver ir.ValueID, member string, class ir.ClassID, dispid int32, kind ir.InvocationKind, headers []ir.ValueID, names []string) ir.ValueID {
	b, n := c.b, c.n
	application := int64(0)
	if c.indexed {
		application = 1
	}
	query := b.emit(ir.Instruction{Op: ir.OpCallQuery, Integer: application, Type: ir.ResultOf(ir.Type{Scalar: ir.DispatchRef}), Args: []ir.ValueID{receiver}, Class: class, Member: member, Effects: ir.COMCallEffects | ir.MayRaise, Source: source(n)})
	dispatch := b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.DispatchRef}, Args: []ir.ValueID{query}, OnError: ir.Propagate, Source: source(n)})
	args := []ir.ValueID{dispatch, receiver}
	var named []string
	var ordered []ir.ValueID
	// The put value is first, followed by named actuals in source order.
	for i, name := range names {
		if name == "\x01value" {
			ordered = append(ordered, headers[i])
			named = append(named, name)
		}
	}
	var resolved []string
	for i, name := range names {
		if name != "" && name != "\x01value" {
			ordered = append(ordered, headers[i])
			named = append(named, name)
			resolved = append(resolved, name)
		}
	}
	if member != "" {
		id := b.emit(ir.Instruction{Op: ir.OpCallNames, Type: ir.ResultOf(ir.Type{Scalar: ir.CallNames}), Args: []ir.ValueID{dispatch}, Member: member, Names: resolved, Effects: ir.COMCallEffects | ir.MayRaise, Source: source(n)})
		ids := b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.CallNames}, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
		args = append(args, ids)
	}
	for i := len(headers) - 1; i >= 0; i-- {
		if names[i] == "" {
			ordered = append(ordered, headers[i])
		}
	}
	args = append(args, ordered...)
	frame := b.emit(ir.Instruction{Op: ir.OpCallInvoke, Type: ir.Type{Scalar: ir.CallFrame}, Args: args, Integer: int64(dispid), Invocation: kind, Names: named, Effects: ir.COMCallEffects, Source: source(n)})
	b.operation(n, ir.OpCallFailure, ir.Type{Scalar: ir.Void}, ir.COMCallEffects|ir.MayRaise|ir.WritesAmbientErr, dispatch, frame)
	for _, publish := range c.publications {
		publish()
	}
	result := b.operation(n, ir.OpCallResult, ir.Type{Scalar: ir.Variant}, ir.ManagesLifetime|ir.CallsExternal, frame)
	b.operation(n, ir.OpCallRelease, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime|ir.CallsExternal, frame)
	for i := len(c.resources) - 1; i >= 0; i-- {
		b.operation(n, ir.OpVariantSlotRelease, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime|ir.CallsExternal, c.resources[i])
	}
	b.operation(n, ir.OpDispatchRelease, ir.Type{Scalar: ir.Void}, ir.ExternalCallEffects&^ir.MayRaise, dispatch)
	return result
}
