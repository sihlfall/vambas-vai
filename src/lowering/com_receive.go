package lowering

import (
	"sihlfall.ch/vambas-vai/ir"
)

const (
	receiveMismatch int64 = -2147352571 // DISP_E_TYPEMISMATCH
)

var receiveLong = ir.Type{Scalar: ir.Long}
var receiveBool = ir.Type{Scalar: ir.Boolean}
var receivePointer = ir.Type{Scalar: ir.COMPointer}
var receiveVoid = ir.Type{Scalar: ir.Void}

// A receiver's CFG is explicit, including failure edges and owner teardown.
// Foreign addresses cross blocks only in private pointer cells. Native owners
// are separate, zero-initialized frame cells with one common cleanup exit.
type receiveBuilder struct {
	l          *lowerer
	p          *ir.Procedure
	source     ir.Source
	s          *ir.Statement
	value      ir.ValueID
	parameters []receiveParameter
}
type receiveParameter struct {
	param                          ir.InvocationParameter
	binding, actual, incoming, tag ir.SlotID
	reference, native, value       ir.SlotID
	exported, published            ir.SlotID
}

func (l *lowerer) declareCOMReceivers() {
	for _, class := range l.program.Classes {
		if class.COMEvents == nil {
			continue
		}
		for i, event := range class.Events {
			identity := ir.EventID{Class: class.ID, Column: uint32(i + 1)}
			l.declareCOMReceiver(class.Name, identity, event)
		}
	}
}

func (l *lowerer) declareCOMReceiver(className string, identity ir.EventID, event ir.EventDefinition) {
	p := &ir.Procedure{ID: ir.ProcedureID(len(l.program.Procedures) + 1), Name: className + ".$receive." + event.Name, Source: event.Source, ReturnType: receiveLong, COMReceiver: &ir.COMReceiver{Event: identity}}
	b := &receiveBuilder{l: l, p: p, source: event.Source}
	p.ResultSlot = b.cell("$hresult", receiveLong, false)
	p.Slots[p.ResultSlot-1].Kind = ir.FunctionResult
	b.block()
	for i, param := range event.Parameters {
		// The sink maps this declaration index to the rgvarg index for a
		// rejection; it ignores the index once the handler has run.
		b.emit(ir.Instruction{Op: ir.OpCOMSetArgument, Integer: int64(i)}, receiveVoid)
		b.prepare(i, ir.InvocationParameter{Type: param.Type, Class: param.Class, Builtin: param.Builtin, ByRef: param.ByRef})
	}
	b.store(p.ResultSlot, b.number(0))
	var args []ir.ValueID
	for _, a := range b.parameters {
		args = append(args, b.reference(b.load(a.binding), a.param.Type))
	}
	b.op(ir.OpCOMHandlerInvoke, receiveVoid, args...)
	for _, a := range b.parameters {
		b.publish(a)
	}
	b.store(p.ResultSlot, b.number(0))
	b.s.End = ir.Jump
	exit := b.block()
	p.COMReceiver.Exit = exit.ID
	for _, id := range p.COMReceiver.Owned {
		b.op(ir.OpCOMClear, receiveVoid, b.address(id))
	}
	b.s.End = ir.Return
	for _, s := range p.Statements {
		if s.End == ir.Jump && s.Target == 0 {
			s.Target = exit.ID
		}
		if s.End == ir.Branch && s.Target == 0 {
			s.Target = exit.ID
		}
	}
	l.program.Procedures = append(l.program.Procedures, p)
}
func (b *receiveBuilder) cell(name string, t ir.Type, owned bool) ir.SlotID {
	id := ir.SlotID(len(b.p.Slots) + 1)
	b.p.Slots = append(b.p.Slots, ir.Slot{ID: id, Name: name, Type: t, Kind: ir.Temporary, Source: b.source})
	if owned {
		if b.p.COMPublic != nil {
			b.p.COMPublic.Owned = append(b.p.COMPublic.Owned, id)
		} else {
			b.p.COMReceiver.Owned = append(b.p.COMReceiver.Owned, id)
		}
	}
	return id
}
func (b *receiveBuilder) block() *ir.Statement {
	s := &ir.Statement{ID: ir.StatementID(len(b.p.Statements) + 1), Source: b.source}
	b.p.Statements = append(b.p.Statements, s)
	b.s = s
	return s
}
func (b *receiveBuilder) emit(in ir.Instruction, t ir.Type) ir.ValueID {
	in.Type = t
	in.Source = b.source
	in.Effects = ir.COMReceiveEffects(in.Op)
	if t.Scalar != ir.Void {
		b.value++
		in.ID = b.value
	}
	b.s.Instructions = append(b.s.Instructions, in)
	return in.ID
}
func (b *receiveBuilder) op(op ir.Op, t ir.Type, args ...ir.ValueID) ir.ValueID {
	return b.emit(ir.Instruction{Op: op, Args: args}, t)
}
func (b *receiveBuilder) number(n int64) ir.ValueID {
	return b.emit(ir.Instruction{Op: ir.OpConstant, Integer: n}, receiveLong)
}
func (b *receiveBuilder) null() ir.ValueID {
	return b.emit(ir.Instruction{Op: ir.OpConstant}, receivePointer)
}
func (b *receiveBuilder) load(id ir.SlotID) ir.ValueID {
	return b.emit(ir.Instruction{Op: ir.OpLoad, Slot: id}, b.p.Slots[id-1].Type)
}
func (b *receiveBuilder) store(id ir.SlotID, v ir.ValueID) {
	b.emit(ir.Instruction{Op: ir.OpStore, Slot: id, Args: []ir.ValueID{v}}, receiveVoid)
}
func (b *receiveBuilder) address(id ir.SlotID) ir.ValueID {
	t := b.p.Slots[id-1].Type
	t.Form = ir.Reference
	return b.emit(ir.Instruction{Op: ir.OpAddress, Slot: id}, t)
}
func (b *receiveBuilder) pointer(ref ir.ValueID) ir.ValueID {
	return b.op(ir.OpCOMReferencePointer, receivePointer, ref)
}
func (b *receiveBuilder) reference(ptr ir.ValueID, t ir.Type) ir.ValueID {
	t.Form = ir.Reference
	return b.op(ir.OpCOMPointerReference, t, ptr)
}
func (b *receiveBuilder) pointerRef(ptr ir.ValueID) ir.ValueID {
	return b.reference(ptr, receivePointer)
}
func (b *receiveBuilder) readPointer(ptr ir.ValueID) ir.ValueID {
	return b.op(ir.OpCOMPointerRead, receivePointer, b.pointerRef(ptr))
}
func (b *receiveBuilder) compare(op ir.Op, a, c ir.ValueID) ir.ValueID {
	return b.op(op, receiveBool, a, c)
}
func (b *receiveBuilder) mask(v ir.ValueID, n int64) ir.ValueID {
	return b.op(ir.OpAnd, receiveLong, v, b.number(n))
}
func (b *receiveBuilder) hr(v ir.ValueID, mode int64) ir.ValueID {
	return b.emit(ir.Instruction{Op: ir.OpCOMStatusHRESULT, Integer: mode, Args: []ir.ValueID{v}}, receiveLong)
}
func (b *receiveBuilder) check(hr ir.ValueID) {
	b.store(b.p.ResultSlot, hr)
	condition := b.compare(ir.OpLess, hr, b.number(0))
	s := b.s
	next := b.block()
	s.End = ir.Branch
	s.Condition = condition
	s.FalseTarget = next.ID
}
func (b *receiveBuilder) require(condition ir.ValueID, code int64) {
	s := b.s
	fail := b.block()
	b.store(b.p.ResultSlot, b.number(code))
	b.s.End = ir.Jump
	next := b.block()
	s.End = ir.Branch
	s.Condition = condition
	s.Target = next.ID
	s.FalseTarget = fail.ID
}
func (b *receiveBuilder) tags(tag ir.ValueID, allowed []int64, code int64) {
	var yes ir.ValueID
	for _, n := range allowed {
		eq := b.compare(ir.OpEqual, tag, b.number(n))
		if yes == 0 {
			yes = eq
		} else {
			yes = b.op(ir.OpOr, receiveBool, yes, eq)
		}
	}
	b.require(yes, code)
}
func (b *receiveBuilder) branch(condition ir.ValueID, yes, no func()) {
	s := b.s
	y := b.block()
	yes()
	yend := b.s
	yend.End = ir.Jump
	n := b.block()
	no()
	nend := b.s
	nend.End = ir.Jump
	merge := b.block()
	s.End = ir.Branch
	s.Condition = condition
	s.Target = y.ID
	s.FalseTarget = n.ID
	yend.Target = merge.ID
	nend.Target = merge.ID
}

func receiveTag(t ir.Type) int64 {
	if ir.Array(t) {
		return 0x2000 | receiveTag(ir.ElementType(t))
	}
	switch t.Scalar {
	case ir.Boolean:
		return 11
	case ir.Byte:
		return 17
	case ir.Integer:
		return 2
	case ir.Long:
		return 3
	case ir.LongLong, ir.LongPtr:
		return 20
	case ir.Single:
		return 4
	case ir.Double:
		return 5
	case ir.Currency:
		return 6
	case ir.Date:
		return 7
	case ir.String:
		return 8
	case ir.Object, ir.ObjectDeclaredAs, ir.ObjectViewOf:
		return 9
	case ir.Variant:
		return 12
	}
	return 0 // Declaration admission reports unsupported event types before emission.
}

// Each formal binds the source's own storage when the source passes a
// reference of the formal's type, as VBA does; the handler's writes reach the
// source immediately. A value for a ByRef formal becomes a temporary that is
// never published. Only nominal Object references are checked and published
// after the handler. No Variant contents are checked at all
// (llvm/audits/com-receive-validation/2026-12-10).
func (b *receiveBuilder) prepare(i int, param ir.InvocationParameter) {
	b.prepareIncoming(i, param, 0)
}
func (b *receiveBuilder) prepareIncoming(i int, param ir.InvocationParameter, incoming ir.SlotID) {
	a := receiveParameter{param: param, binding: b.cell("$binding", receivePointer, false), actual: b.cell("$actual", receivePointer, false)}
	var in ir.ValueID
	if incoming == 0 {
		in = b.emit(ir.Instruction{Op: ir.OpCOMArgument, Integer: int64(i)}, ir.Type{Scalar: ir.Variant, Form: ir.Reference})
	} else {
		in = b.reference(b.load(incoming), ir.Type{Scalar: ir.Variant})
	}
	a.incoming = b.cell("$incoming", receivePointer, false)
	a.tag = b.cell("$incoming.tag", receiveLong, false)
	b.store(a.incoming, b.pointer(in))
	b.store(a.tag, b.op(ir.OpCOMHeaderTag, receiveLong, in))
	b.owners(&a)
	if !param.ByRef {
		b.prepareValue(&a)
	} else {
		a.reference = b.cell("$reference", receiveBool, false)
		b.store(a.reference, b.emit(ir.Instruction{Op: ir.OpConstant}, receiveBool))
		reference := b.compare(ir.OpNotEqual, b.mask(b.load(a.tag), 0x4000), b.number(0))
		b.branch(reference, func() {
			b.store(a.reference, b.emit(ir.Instruction{Op: ir.OpConstant, Integer: -1}, receiveBool))
			b.prepareReference(&a)
		}, func() {
			b.prepareValue(&a)
		})
	}
	b.parameters = append(b.parameters, a)
}
func receiveNominal(param ir.InvocationParameter) bool {
	return ir.IsObject(param.Type) && !ir.Array(param.Type) && (param.Class != 0 || param.Builtin != 0)
}

// Owned frame cells, shared by the reference and the value preparation.
func (b *receiveBuilder) owners(a *receiveParameter) {
	t := a.param.Type
	switch {
	case ir.Array(t):
		a.native = b.cell("$array.value", ir.Type{Scalar: ir.Variant}, true)
	case t.Scalar == ir.Variant:
		a.native = b.cell("$value", t, true)
	case ir.IsObject(t):
		a.native = b.cell("$object", t, true)
		if a.param.ByRef && receiveNominal(a.param) {
			a.exported = b.cell("$exported", receivePointer, true)
			a.published = b.cell("$selected.output", receivePointer, true)
		}
	default:
		a.native = b.cell("$value", t, t.Scalar == ir.String)
		a.value = b.cell("$object.value", ir.Type{Scalar: ir.Variant}, true)
	}
}
func (b *receiveBuilder) input(a *receiveParameter) ir.ValueID {
	return b.reference(b.load(a.incoming), ir.Type{Scalar: ir.Variant})
}

// A reference must carry the formal's exact tag. A Variant formal accepts any
// reference: VARIANT binds its target, a typed reference binds the incoming
// header itself, through which handler assignments coerce as in VBA.
func (b *receiveBuilder) prepareReference(a *receiveParameter) {
	t := a.param.Type
	variant := t.Scalar == ir.Variant && !ir.Array(t)
	if !variant {
		allowed := []int64{0x4000 | b.receiveTypeTag(t)}
		if receiveNominal(a.param) {
			allowed = append(allowed, 0x4000|13)
		}
		b.tags(b.load(a.tag), allowed, receiveMismatch)
	}
	b.store(a.actual, b.op(ir.OpCOMHeaderPointer, receivePointer, b.input(a)))
	b.require(b.compare(ir.OpNotEqual, b.load(a.actual), b.null()), receiveMismatch)
	switch {
	case variant:
		b.branch(b.compare(ir.OpEqual, b.load(a.tag), b.number(0x4000|12)), func() {
			b.store(a.binding, b.load(a.actual))
		}, func() {
			// A record has no supported typed reference form.
			b.require(b.compare(ir.OpNotEqual, b.load(a.tag), b.number(0x4024)), receiveMismatch)
			b.store(a.binding, b.load(a.incoming))
		})
	case ir.Array(t):
		b.check(b.op(ir.OpCOMArrayInputCheck, receiveLong, b.load(a.actual), b.number(b.receiveTypeTag(ir.ElementType(t)))))
		b.store(a.binding, b.load(a.actual))
	case receiveNominal(a.param):
		source := b.cell("$source.interface", receivePointer, false)
		b.store(source, b.readPointer(b.load(a.actual)))
		b.acquire(a, source)
		if t.Scalar != ir.ObjectViewOf {
			b.store(a.binding, b.pointer(b.address(a.native)))
		}
	default:
		b.store(a.binding, b.load(a.actual))
	}
}

// A value converts into an independent temporary, as for a ByVal formal.
func (b *receiveBuilder) prepareValue(a *receiveParameter) {
	t := a.param.Type
	// A record has no supported typed reference form.
	b.require(b.compare(ir.OpNotEqual, b.load(a.tag), b.number(0x4024)), receiveMismatch)
	if ir.Array(t) {
		// Only a plain array of the declared element type converts.
		b.require(b.compare(ir.OpEqual, b.load(a.tag), b.number(b.receiveTypeTag(t))), receiveMismatch)
		payload := b.op(ir.OpCOMHeaderPayload, receivePointer, b.input(a))
		b.check(b.op(ir.OpCOMArrayInputCheck, receiveLong, payload, b.number(b.receiveTypeTag(ir.ElementType(t)))))
		b.check(b.op(ir.OpCOMVariantImport, receiveLong, b.address(a.native), b.input(a)))
		b.store(a.binding, b.op(ir.OpCOMHeaderPayload, receivePointer, b.address(a.native)))
		return
	}
	header := b.cell("$header", ir.Type{Scalar: ir.BorrowedVariantHeader}, false)
	b.check(b.op(ir.OpCOMVariantIndirect, receiveLong, b.address(header), b.input(a)))
	headerTag := func() ir.ValueID { return b.op(ir.OpCOMHeaderTag, receiveLong, b.address(header)) }
	switch {
	case t.Scalar == ir.Variant:
		b.check(b.op(ir.OpCOMVariantImport, receiveLong, b.address(a.native), b.address(header)))
	case ir.IsObject(t):
		b.tags(headerTag(), []int64{9, 13}, receiveMismatch)
		source := b.cell("$source.interface", receivePointer, false)
		b.store(source, b.op(ir.OpCOMHeaderPointer, receivePointer, b.address(header)))
		b.acquire(a, source)
	default:
		b.check(b.op(ir.OpCOMScalarSource, receiveLong, b.address(header)))
		// An object converts through its default member, as in VBA.
		b.branch(b.compare(ir.OpEqual, headerTag(), b.number(9)), func() {
			b.check(b.op(ir.OpCOMVariantImport, receiveLong, b.address(a.value), b.address(header)))
			b.check(b.hr(b.op(ir.OpCOMScalarConvert, receiveLong, b.address(a.native), b.address(a.value)), 0))
		}, func() {
			b.check(b.hr(b.op(ir.OpCOMScalarConvert, receiveLong, b.address(a.native), b.address(header)), 0))
		})
	}
	if t.Scalar != ir.ObjectViewOf {
		b.store(a.binding, b.pointer(b.address(a.native)))
	}
}

// Import the supplied reference and select its declared native view.
func (b *receiveBuilder) acquire(a *receiveParameter, source ir.SlotID) {
	raw := a.native
	if a.param.Type.Scalar == ir.ObjectViewOf {
		raw = b.cell("$object.raw", ir.DeclaredAs(a.param.Class), true)
	}
	b.branch(b.compare(ir.OpNotEqual, b.load(source), b.null()), func() {
		b.check(b.op(ir.OpCOMDispatchImport, receiveLong, b.address(raw), b.load(source)))
	}, func() {})
	if raw == a.native {
		b.objectCheck(*a)
		return
	}
	status := b.emit(ir.Instruction{
		Op: ir.OpCOMObjectSelect, Class: a.param.Class,
		Args: []ir.ValueID{b.address(a.native), b.address(raw)},
	}, receiveLong)
	b.check(b.hr(status, 1))
}
func (b *receiveBuilder) objectCheck(a receiveParameter) {
	if a.param.Type.Scalar == ir.ObjectViewOf || a.param.Class == 0 && a.param.Builtin == 0 {
		return
	}
	status := b.emit(ir.Instruction{Op: ir.OpCOMObjectConstraint, Class: a.param.Class, Integer: int64(a.param.Builtin), Args: []ir.ValueID{b.address(a.native)}}, receiveLong)
	b.check(b.hr(status, 1))
}

// A nominal Object reference is always copied back, as VBA does.
func (b *receiveBuilder) publish(a receiveParameter) {
	if !a.param.ByRef || !receiveNominal(a.param) {
		return
	}
	b.branch(b.load(a.reference), func() {
		b.objectCheck(a)
		if a.param.Class != 0 && b.l.program.Classes[a.param.Class-1].COM == nil {
			b.op(ir.OpCOMObjectRetain, receiveVoid, b.address(a.published), b.address(a.native))
		} else {
			b.check(b.op(ir.OpCOMDispatchExport, receiveLong, b.address(a.exported), b.address(a.native)))
			b.check(b.op(ir.OpCOMInterfaceQuery, receiveLong, b.address(a.published), b.load(a.exported)))
			b.op(ir.OpCOMClear, receiveVoid, b.address(a.exported))
		}
		b.op(ir.OpCOMInterfacePublish, receiveVoid, b.pointerRef(b.load(a.actual)), b.address(a.published))
	}, func() {})
}

func (b *receiveBuilder) receiveTypeTag(t ir.Type) int64 {
	if ir.Array(t) {
		return 0x2000 | b.receiveTypeTag(ir.ElementType(t))
	}
	if t.Scalar == ir.LongPtr && b.l.program.PointerBits == 32 {
		return 3
	}
	return receiveTag(t)
}
