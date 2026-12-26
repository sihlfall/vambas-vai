package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/typelib"
)

func (l *lowerer) declareCOMEvents(exports []COMEventExport, files []*ast.SourceFile) {
	for _, selected := range exports {
		found := false
		for i := range l.program.Classes {
			c := &l.program.Classes[i]
			if c.COM != nil || !identifiers.Equal(c.Name, selected.Class) {
				continue
			}
			found = true
			iid, err := typelib.GUIDBytes(selected.IID)
			if err != nil || c.COMEvents != nil {
				l.unsupported(c.Source.Node, "invalid or duplicate COM event export")
				continue
			}
			version := selected.Version
			if version == 0 {
				version = 4
			}
			c.COMEvents = &ir.COMEventABI{IID: iid, Version: version}
		}
		if !found && len(files) > 0 {
			l.unsupported(files[0].AsNode(), "COM event export names an unknown class: "+selected.Class)
		}
	}
}

// Synthesize the sender called by the connection loop for each exported event.
// No parameter metadata is interpreted by the synthesized procedure.
func (l *lowerer) declareCOMSenders() {
	for _, class := range l.program.Classes {
		if class.COMEvents == nil || class.COM != nil {
			continue
		}
		for i, event := range class.Events {
			identity := ir.EventID{Class: class.ID, Column: uint32(i + 1)}
			l.declareCOMSender(class.Name, identity, event)
		}
	}
}

func (l *lowerer) declareCOMSender(className string, identity ir.EventID, event ir.EventDefinition) {
	p := &ir.Procedure{ID: ir.ProcedureID(len(l.program.Procedures) + 1), Name: className + ".$send." + event.Name, Sender: identity, Source: event.Source, ReturnType: ir.Type{Scalar: ir.Void}}
	b := &procedureBuilder{lowerer: l, procedure: p, slots: make(map[*ast.Symbol]ir.SlotID), types: make(map[ir.ValueID]ir.Type)}
	n := event.Source.Node
	sink := b.addSlot(n, nil, "$sink", ir.Type{Scalar: ir.DispatchRef}, ir.Parameter, false)
	p.Parameters = append(p.Parameters, sink)
	for _, param := range event.Parameters {
		id := b.addSlot(param.Source.Node, nil, param.Name, param.Type, ir.Parameter, param.ByRef)
		p.Parameters = append(p.Parameters, id)
	}
	for i := range p.Slots {
		p.Slots[i].AutoClass, p.Slots[i].AutoNew = 0, 0
	}
	b.newStatement(n)
	sinkValue := b.emit(ir.Instruction{Op: ir.OpLoad, Type: ir.Type{Scalar: ir.DispatchRef}, Slot: sink, Source: event.Source})
	args := []ir.ValueID{sinkValue}
	var publications []ir.Instruction
	var resources []ir.ValueID
	for i, param := range event.Parameters {
		t := param.Type
		t.Form = ir.Reference
		ref := b.emit(ir.Instruction{Op: ir.OpAddress, Slot: p.Parameters[i+1], Type: t, Source: event.Source})
		var header ir.ValueID
		switch {
		case !param.ByRef:
			header = b.operation(n, ir.OpBorrowVariantHeader, ir.Type{Scalar: ir.BorrowedVariantHeader}, 0, ref)
		case param.Type.Scalar == ir.Variant:
			header = b.operation(n, ir.OpVariantSlotRef, ir.Type{Scalar: ir.VariantSlotRef}, ir.VariantSlotRefEffects, ref)
			resources = append(resources, header)
			publications = append(publications, ir.Instruction{Op: ir.OpVariantSlotPublish, Args: []ir.ValueID{header}})
		default:
			cell := ref
			if ir.Array(param.Type) {
				cell = b.operation(n, ir.OpArrayCell, t, 0, ref)
			}
			header = b.operation(n, ir.OpVariantRef, ir.Type{Scalar: ir.BorrowedVariantHeader}, 0, cell)
			// A sink-written ByRef Object formal is not class checked, generic
			// or constrained, as in VBA (com-send-validation, ByRef Object
			// slots). Early-bound calls on it still check their receiver.
			if ir.Array(param.Type) {
				publications = append(publications, ir.Instruction{Op: ir.OpArrayCheck, Args: []ir.ValueID{ref}})
			}
		}
		args = append(args, header)
	}
	b.emit(ir.Instruction{Op: ir.OpDispatchInvoke, Event: identity, Type: ir.Type{Scalar: ir.Long}, Args: args, Effects: ir.DispatchInvokeEffects, Source: event.Source})
	for _, in := range publications {
		in.Type, in.Effects, in.Source = ir.ResultOf(ir.Type{Scalar: ir.Void}), ir.SendCheckEffects, event.Source
		id := b.emit(in)
		b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: event.Source})
	}
	for i := len(resources) - 1; i >= 0; i-- {
		b.operation(n, ir.OpVariantSlotRelease, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime|ir.CallsExternal, resources[i])
	}
	b.statement.End = ir.Return
	l.program.Procedures = append(l.program.Procedures, p)
}
