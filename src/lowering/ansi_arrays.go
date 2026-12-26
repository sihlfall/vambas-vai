package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

// These are generated procedures, not semantic instructions or runtime plans.
// Their loops use the same typed storage, moves and cleanup as ordinary code.
func (l *lowerer) declareAnsiArrays() {
	var n *ast.Node
	for _, x := range l.program.Externals {
		for _, p := range x.Parameters {
			t, _ := ir.ExternalNativeType(p.Type)
			if p.Array && t.Scalar == ir.String {
				n = x.Source.Node
			}
		}
	}
	for _, r := range l.program.Records {
		for _, f := range r.Fields {
			if f.Type == (ir.Type{Scalar: ir.ArrayString}) && len(f.Bounds) == 0 {
				n = f.Source.Node
			}
		}
	}
	if n == nil {
		return
	}
	l.ensureAnsiArrays(n)
}

func (l *lowerer) ensureAnsiArrays(n *ast.Node) {
	if l.ansiArrays[0] != 0 {
		return
	}
	for i, name := range []string{"$ansi.array.encode", "$ansi.array.decode", "$ansi.array.publish"} {
		p := &ir.Procedure{ID: ir.ProcedureID(len(l.program.Procedures) + 1), Name: name, Source: source(n), ReturnType: ir.Type{Scalar: ir.ArrayString}}
		if i == 2 {
			p.ReturnType = ir.Type{Scalar: ir.Void}
		}
		l.ansiArrays[i] = p.ID
		l.program.Procedures = append(l.program.Procedures, p)
	}
	for i, id := range l.ansiArrays {
		l.ansiArrayBody(n, l.program.Procedures[id-1], i)
	}
}

func (l *lowerer) ansiArrayBody(n *ast.Node, p *ir.Procedure, mode int) {
	b := &procedureBuilder{lowerer: l, procedure: p, slots: make(map[*ast.Symbol]ir.SlotID), types: make(map[ir.ValueID]ir.Type), nextSet: make(map[*ir.Statement]bool)}
	array := ir.Type{Scalar: ir.ArrayString}
	refArray := array
	refArray.Form = ir.Reference
	void, long := ir.Type{Scalar: ir.Void}, ir.Type{Scalar: ir.Long}
	wide := ir.Type{Scalar: ir.LongLong}
	var destination ir.SlotID
	if mode == 2 {
		destination = b.addSlot(n, nil, "$destination", array, ir.Parameter, true)
		p.Parameters = append(p.Parameters, destination)
	} else {
		p.ResultSlot = b.addSlot(n, nil, "$result", array, ir.FunctionResult, false)
		destination = p.ResultSlot
	}
	input := b.addSlot(n, nil, "$source", array, ir.Parameter, true)
	cp := b.addSlot(n, nil, "$codepage", long, ir.Parameter, false)
	p.Parameters = append(p.Parameters, input, cp)
	index := b.addSlot(n, nil, "$index", wide, ir.Temporary, false)
	address := func(slot ir.SlotID) ir.ValueID {
		return b.emit(ir.Instruction{Op: ir.OpAddress, Type: refArray, Slot: slot, Source: source(n)})
	}
	call := func(callee ir.ProcedureID, args ...ir.ValueID) ir.ValueID {
		t := l.program.Procedures[callee-1].ReturnType
		id := b.emit(ir.Instruction{Op: ir.OpCall, Callee: callee, Type: ir.ResultOf(t), Args: args, Effects: ir.MayRaise, Source: source(n)})
		return b.emit(ir.Instruction{Op: ir.OpTry, Type: t, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
	}
	b.newStatement(n)
	if mode == 1 {
		b.operation(n, ir.OpRequireUnlocked, void, ir.MayRaise, address(input))
	}
	if mode != 2 {
		tag := int64(0)
		if mode == 1 {
			tag = 8
		}
		id := b.emit(ir.Instruction{Op: ir.OpArrayAllocateLike, Type: ir.ResultOf(array), Integer: tag, Args: []ir.ValueID{address(input)}, Effects: ir.MayRaise | ir.ManagesLifetime, Source: source(n)})
		owned := b.emit(ir.Instruction{Op: ir.OpTry, Type: array, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
		b.store(n, destination, owned)
	} else {
		b.operation(n, ir.OpRequireUnlocked, void, ir.MayRaise, address(destination))
		fixed, dynamic, loop := b.block(n), b.block(n), b.block(n)
		test := b.operation(n, ir.OpArrayIsFixed, ir.Type{Scalar: ir.Boolean}, 0, address(destination))
		b.branch(test, fixed, dynamic)
		b.activate(dynamic)
		decoded := call(l.ansiArrays[1], address(input), b.load(n, cp))
		target := address(destination)
		b.retireReference(n, target)
		b.installMove(n, target, decoded)
		b.statement.End = ir.Return
		b.activate(fixed)
		b.operation(n, ir.OpRequireUnlocked, void, ir.MayRaise, address(input))
		b.operation(n, ir.OpArrayErase, void, ir.MayRaise|ir.ManagesLifetime|ir.WritesStorage, address(destination))
		b.jump(loop)
		b.activate(loop)
	}
	b.store(n, index, b.literal(n, wide, 0))
	test, body, done := b.block(n), b.block(n), b.block(n)
	b.jump(test)
	b.activate(test)
	count := b.operation(n, ir.OpArrayLength, wide, 0, address(input))
	more := b.compare(n, ir.OpLess, b.load(n, index), count)
	if mode == 2 {
		destCount := b.operation(n, ir.OpArrayLength, wide, 0, address(destination))
		fits := b.compare(n, ir.OpLess, b.load(n, index), destCount)
		more = b.operation(n, ir.OpAnd, ir.Type{Scalar: ir.Boolean}, 0, more, fits)
	}
	b.branch(more, body, done)
	b.activate(body)
	refString := ir.Type{Scalar: ir.String, Form: ir.Reference}
	from := b.operation(n, ir.OpArrayFlatRef, refString, 0, address(input), b.load(n, index))
	to := b.operation(n, ir.OpArrayFlatRef, refString, 0, address(destination), b.load(n, index))
	page := b.load(n, cp)
	if mode == 0 {
		view := b.coerce(n, from, ir.Type{Scalar: ir.StringView})
		b.operation(n, ir.OpAnsiEncode, void, ir.MayRaise|ir.ManagesLifetime|ir.WritesStorage, view, page, to)
	} else {
		decoded := b.operation(n, ir.OpAnsiDecode, ir.Type{Scalar: ir.String}, ir.MayRaise|ir.ManagesLifetime, from, page)
		b.writeReference(n, to, decoded)
	}
	next := b.operation(n, ir.OpAdd, wide, ir.MayRaise, b.load(n, index), b.literal(n, wide, 1))
	// Wide arithmetic uses checked results even though the allocated extent bounds it.
	b.store(n, index, next)
	b.jump(test)
	b.activate(done)
	b.statement.End = ir.Return
	b.resolveEdges()
}
