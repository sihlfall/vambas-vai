package checker

import "sihlfall.ch/vambas-vai/ast"

// EventHandler binds a class's WithEvents field to a checked Sub.
type EventHandler struct {
	Field, Event, Handler *ast.Node
	ControlIndex          *int16
}

func (c *Checker) GetEventHandlers() []EventHandler {
	return append([]EventHandler(nil), c.eventHandlers...)
}

func (c *Checker) collectEvents() {
	c.events = make(map[*ast.Symbol]map[string]*ast.Node)
	for _, file := range c.files {
		c.events[file.Symbol] = make(map[string]*ast.Node)
		for _, n := range file.Statements.Nodes {
			if n.Kind != ast.KindEventDeclaration {
				continue
			}
			d := n.AsEventDeclaration()
			key := ast.SymbolNameKey(d.Name.AsIdentifier().Text)
			if file.ModuleKind != ast.ModuleKindClass && !file.ModuleKind.IsControlComponent() && !file.NativeForm {
				c.report(DiagnosticMember, n, "Events require a class module")
			}
			if c.events[file.Symbol][key] != nil {
				c.report(DiagnosticMember, n, "Duplicate event declaration")
			}
			c.events[file.Symbol][key] = n
			sig := c.signatureOfDeclaration(n)
			names := make(map[string]bool)
			for _, p := range sig.Parameters {
				key := ast.SymbolNameKey(p.Name)
				if names[key] {
					c.report(DiagnosticMember, p.Declaration, "Duplicate event parameter")
				}
				names[key] = true
				if (p.Type.Kind == TypeArray || p.Type.Kind == TypeStructure) && !p.IsByRef() {
					c.report(DiagnosticArgumentType, p.Declaration, "Event arrays and user-defined types require ByRef")
				}
			}
		}
	}
}

func (c *Checker) checkRaiseEvent(n *ast.Node) {
	d := n.AsRaiseEventStatement()
	event := c.events[c.owners[n].Symbol][ast.SymbolNameKey(d.Name.AsIdentifier().Text)]
	if event == nil {
		c.report(DiagnosticMember, d.Name, "RaiseEvent requires an event declared by this class")
		return
	}
	var args []*ast.Node
	if d.Arguments != nil {
		args = d.Arguments.Nodes
	}
	c.invocation(n, d.Name, nil, c.signatureOfDeclaration(event), args, nil, nil)
}

func (c *Checker) checkEventHandlers() {
	for _, file := range c.files {
		var visit func(*ast.Node)
		visit = func(n *ast.Node) {
			if n.Kind == ast.KindVariableDeclaration && n.AsVariableDeclaration().WithEvents != nil {
				t := c.typeOfSymbol(n.Symbol)
				moduleField := n.Parent != nil && n.Parent.Parent != nil && n.Parent.Parent.Parent == file.AsNode()
				annotation := n.AsVariableDeclaration().Type
				class := file.ModuleKind == ast.ModuleKindClass || file.ModuleKind.IsControlComponent() || file.NativeForm
				if !class || !moduleField || t.Kind != TypeClass || t.Symbol == file.Symbol || len(c.events[t.Symbol]) == 0 || annotation != nil && annotation.AsTypeReference().NewKeyword != nil {
					c.report(DiagnosticMember, n, "WithEvents requires a module field of another event-producing class without As New")
					return
				}
				// Declaration order is deterministic, independently of map iteration.
				producer := t.Symbol.ValueDeclaration.AsSourceFile()
				fieldName := n.AsVariableDeclaration().Name.AsIdentifier().Text
				fieldKey := ast.SymbolNameKey(fieldName)
				index, indexed := file.DesignerEventIndices[fieldKey]
				if name := file.DesignerEventNames[fieldKey]; name != "" {
					fieldName = name
				}
				for _, event := range producer.Statements.Nodes {
					if event.Kind != ast.KindEventDeclaration {
						continue
					}
					name := fieldName + "_" + event.AsEventDeclaration().Name.AsIdentifier().Text
					symbol := file.Locals.Lookup(name)
					if symbol == nil {
						continue
					}
					handler := symbol.ValueDeclaration
					valid := handler != nil && handler.Kind == ast.KindSubDeclaration
					if valid {
						a, b := c.signatureOfDeclaration(event), c.signatureOfDeclaration(handler)
						parameters := b.Parameters
						if indexed {
							valid = len(parameters) > 0 && parameters[0].Type.Kind == TypeInteger &&
								parameters[0].IsByRef() && parameters[0].Modifiers&(ast.ParameterOptional|ast.ParameterParamArray) == 0
							if valid {
								parameters = parameters[1:]
							}
						}
						valid = valid && len(a.Parameters) == len(parameters)
						if valid {
							for i, p := range a.Parameters {
								q := parameters[i]
								if !sameType(p.Type, q.Type) || p.IsByRef() != q.IsByRef() || q.Modifiers&(ast.ParameterOptional|ast.ParameterParamArray) != 0 {
									valid = false
								}
							}
						}
					}
					if !valid {
						c.report(DiagnosticMember, n, "Event handler "+name+" must be a Sub matching the event signature")
						continue
					}
					binding := EventHandler{Field: n, Event: event, Handler: handler}
					if indexed {
						binding.ControlIndex = &index
					}
					c.eventHandlers = append(c.eventHandlers, binding)
				}
			}
			n.ForEachChild(func(child *ast.Node) bool { visit(child); return false })
		}
		visit(file.AsNode())
	}
}
