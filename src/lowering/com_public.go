package lowering

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

func (l *lowerer) declareCOMPublicEntries() {
	for ci := range l.program.Classes {
		c := l.program.Classes[ci]
		if c.COM != nil && (!l.interfaceClasses[c.ID] || c.COM.VTableSlots != 0) {
			continue
		}
		for _, id := range c.Members {
			p := l.program.Procedures[id-1]
			if p.Invocation != nil {
				l.comPublicEntry(c.ID, p, 0, p.Invocation.Kind, p.Invocation.Parameters)
			}
		}
		for fi, f := range c.Fields {
			if !f.Public {
				continue
			}
			for _, kind := range []ir.InvocationKind{ir.InvokeGet, ir.InvokeLet, ir.InvokeSet} {
				if kind == ir.InvokeLet && ir.IsObject(f.Type) || kind == ir.InvokeSet && !ir.IsObject(f.Type) && f.Type.Scalar != ir.Variant {
					continue
				}
				k := ast.KindGetAccessor
				if kind == ir.InvokeLet {
					k = ast.KindLetAccessor
				} else if kind == ir.InvokeSet {
					k = ast.KindSetAccessor
				}
				id := l.interfaceFields[f.Source.Node.Symbol][k]
				if id == 0 {
					id = l.interfaceFieldAccessor(f.Source.Node, k)
				}
				target := l.program.Procedures[id-1]
				var parameters []ir.InvocationParameter
				if kind != ir.InvokeGet {
					parameters = []ir.InvocationParameter{{Name: "value", Type: ir.StringValueType(f.Type), Class: f.Class, Builtin: f.Builtin}}
				}
				l.comPublicEntry(c.ID, target, uint32(fi+1), kind, parameters)
			}
		}
	}
}

func (l *lowerer) comPublicEntry(class ir.ClassID, member *ir.Procedure, field uint32, kind ir.InvocationKind, parameters []ir.InvocationParameter) {
	r := &ir.COMPublic{Class: class, Member: member.ID, Field: field, Kind: kind, Parameters: parameters}
	p := &ir.Procedure{ID: ir.ProcedureID(len(l.program.Procedures) + 1), Name: fmt.Sprintf("%s.$public.%s.%d", l.program.Classes[class-1].Name, member.Name, kind), Source: member.Source, ReturnType: receiveLong, COMPublic: r}
	l.buildCOMPublicEntry(p, member)
	l.program.Procedures = append(l.program.Procedures, p)
}

func (l *lowerer) buildCOMPublicEntry(p, member *ir.Procedure) {
	r := p.COMPublic
	parameters := r.Parameters
	p.Slots, p.Statements, r.Owned = nil, nil, nil
	b := &receiveBuilder{l: l, p: p, source: member.Source}
	p.ResultSlot = b.cell("$hresult", receiveLong, false)
	p.Slots[p.ResultSlot-1].Kind = ir.FunctionResult
	b.block()
	if !ir.COMPublicSignatureSupported(member, parameters) {
		b.store(p.ResultSlot, b.number(receiveMismatch))
		b.finishPublic()
		return
	}
	for i, param := range parameters {
		b.emit(ir.Instruction{Op: ir.OpCOMSetArgument, Integer: int64(i)}, receiveVoid)
		if param.ParamArray {
			arr := b.cell("$paramarray", param.Type, true)
			b.check(b.emit(ir.Instruction{Op: ir.OpCOMParamArrayPack, Integer: int64(i), Args: []ir.ValueID{b.address(arr), b.number(int64(len(parameters)))}}, receiveLong))
			binding := b.cell("$binding", receivePointer, false)
			b.store(binding, b.pointer(b.address(arr)))
			b.parameters = append(b.parameters, receiveParameter{param: ir.InvocationParameter{Type: param.Type, ByRef: true}, binding: binding})
			continue
		}
		incoming := b.cell("$argument", receivePointer, false)
		b.store(incoming, b.emit(ir.Instruction{Op: ir.OpCOMArgumentPointer, Integer: int64(i)}, receivePointer))
		missing := b.cell("$missing", receiveBool, false)
		b.store(missing, b.compare(ir.OpEqual, b.load(incoming), b.null()))
		b.branch(b.compare(ir.OpNotEqual, b.load(incoming), b.null()), func() {
			header := b.reference(b.load(incoming), ir.Type{Scalar: ir.Variant})
			b.branch(b.compare(ir.OpEqual, b.op(ir.OpCOMHeaderTag, receiveLong, header), b.number(10)), func() {
				b.store(missing, b.compare(ir.OpEqual, b.op(ir.OpCOMHeaderLong, receiveLong, b.reference(b.load(incoming), ir.Type{Scalar: ir.Variant})), b.number(-2147352572)))
			}, func() {})
		}, func() {})
		ep := param
		if !param.Optional {
			// An explicitly Missing required formal names the argument; an absent
			// formal has no original rgvarg index for the outer loop to publish.
			missingError := int64(-2147352561)
			if member.Invocation != nil && member.Invocation.MissingArgumentError {
				missingError = -2147352562
			}
			b.require(b.compare(ir.OpEqual, b.load(missing), b.emit(ir.Instruction{Op: ir.OpConstant}, receiveBool)), missingError)
			b.prepareIncoming(i, ep, incoming)
			continue
		}
		binding := b.cell("$optional.binding", receivePointer, false)
		b.branch(b.load(missing), func() {
			t := param.Type
			cell := b.cell("$default", t, ir.Managed(t))
			if param.Default != 0 {
				b.check(b.hr(b.emit(ir.Instruction{Op: ir.OpCall, Callee: param.Default, Slot: cell}, receiveLong), 0))
			} else {
				b.op(ir.OpCOMMissingValue, receiveVoid, b.address(cell))
			}
			b.store(binding, b.pointer(b.address(cell)))
		}, func() {
			b.prepareIncoming(i, ep, incoming)
			a := b.parameters[len(b.parameters)-1]
			b.store(binding, b.load(a.binding))
		})
		b.parameters[len(b.parameters)-1].binding = binding
	}
	var args []ir.ValueID
	for _, a := range b.parameters {
		if a.param.Type.Scalar == ir.ObjectViewOf {
			args = append(args, b.address(a.native))
		} else {
			args = append(args, b.reference(b.load(a.binding), a.param.Type))
		}
	}
	result := ir.SlotID(0)
	if member.ReturnType.Scalar != ir.Void {
		result = b.cell("$result", member.ReturnType, ir.Managed(member.ReturnType))
	}
	call := ir.OpCall
	for _, c := range l.program.Classes {
		for _, iface := range c.Interfaces {
			for _, method := range iface.Methods {
				if method.Declaration == member.ID {
					call = ir.OpInterfaceCall
				}
			}
		}
	}
	status := b.emit(ir.Instruction{Op: call, Callee: member.ID, Slot: result, Args: args}, receiveLong)
	statusSlot := b.cell("$member.status", receiveLong, false)
	b.store(statusSlot, status)
	b.op(ir.OpCOMMemberStatus, receiveVoid, status)
	for _, a := range b.parameters {
		b.publish(a)
	}
	if result != 0 {
		b.branch(b.compare(ir.OpEqual, b.load(statusSlot), b.number(0)), func() {
			destination := b.emit(ir.Instruction{Op: ir.OpCOMResultPointer}, receivePointer)
			b.branch(b.compare(ir.OpNotEqual, destination, b.null()), func() {
				owned := b.cell("$result.variant", ir.Type{Scalar: ir.Variant}, true)
				b.emit(ir.Instruction{Op: ir.OpCOMResultMove, Integer: b.receiveTypeTag(member.ReturnType), Args: []ir.ValueID{b.address(owned), b.address(result)}}, receiveVoid)
				b.op(ir.OpCOMResultPublish, receiveVoid, b.address(owned))
			}, func() {})
		}, func() {})
	}
	b.store(p.ResultSlot, b.number(0))
	b.finishPublic()
}

func (b *receiveBuilder) finishPublic() {
	p := b.p
	r := p.COMPublic
	b.s.End = ir.Jump
	exit := b.block()
	r.Exit = exit.ID
	for _, id := range r.Owned {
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
}
