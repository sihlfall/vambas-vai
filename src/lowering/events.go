package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

func (l *lowerer) declareEvents(files []*ast.SourceFile) {
	l.events = make(map[*ast.Node]ir.EventID)
	for _, file := range files {
		for _, n := range nodes(file.Statements) {
			if n.Kind != ast.KindEventDeclaration {
				continue
			}
			classID := l.classes[file.Symbol]
			if classID == 0 {
				l.unsupported(n, "event without a declaring class")
				continue
			}
			class := &l.program.Classes[classID-1]
			e := ir.EventDefinition{Name: n.AsEventDeclaration().Name.AsIdentifier().Text, Source: source(n)}
			if id, ok := l.checker.GetEventMemberID(n); ok {
				e.MemberID = &id
			}
			if reference, ok := l.referenceTypes[file]; ok {
				for _, member := range reference.Events {
					if member.Name == e.Name {
						id := member.ID
						e.MemberID = &id
						break
					}
				}
			}
			for _, p := range l.checker.GetSignatureFromDeclaration(n).Parameters {
				if fixedString(p.Declaration.AsParameterDeclaration().Type) {
					l.unsupported(p.Declaration, "fixed-length String event parameters")
				}
				e.Parameters = append(e.Parameters, ir.EventParameter{Name: p.Name, Type: l.scalar(p.Declaration, p.Type, false), ByRef: p.IsByRef(), Class: l.classes[p.Type.Symbol], Builtin: virtualClass(p.Type.Symbol), Source: source(p.Declaration)})
			}
			class.Events = append(class.Events, e)
			l.events[n] = ir.EventID{Class: class.ID, Column: uint32(len(class.Events))}
		}
	}
}

func (l *lowerer) declareEventHandlers() {
	for _, h := range l.checker.GetEventHandlers() {
		if h.Field.Flags&ast.NodeFlagsDesignerDeclarationOnly != 0 {
			continue
		}
		f := l.classFields[h.Field.Symbol]
		class := &l.program.Classes[f.class-1]
		class.EventHandlers = append(class.EventHandlers, ir.EventHandler{
			Field: f.index, Event: l.events[h.Event], Procedure: l.procedures[h.Handler].ID, ControlIndex: h.ControlIndex,
		})
	}
}
