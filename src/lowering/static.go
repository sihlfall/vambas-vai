package lowering

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

// Static locals retain procedure scope but have module or object extent. Declare
// their backing storage before any bodies, reusing globals/instance fields and
// their existing initialization, aliasing and managed cleanup contracts.
func (l *lowerer) declareStaticLocals() {
	l.staticLocals = make(map[*ast.Symbol]bool)
	for _, procedure := range l.program.Procedures {
		n := procedure.Source.Node
		decl := n.AsFunctionDeclaration()
		allStatic := decl.Modifiers()&ast.ModifierStatic != 0
		add := func(node *ast.Node, symbol *ast.Symbol) {
			if symbol == nil || l.staticLocals[symbol] {
				return
			}
			l.staticLocals[symbol] = true
			if node.Kind == ast.KindVariableDeclaration && node.AsVariableDeclaration().Initializer != nil {
				l.unsupported(node, "local initializers")
				return
			}
			t := l.scalar(node, l.checker.GetTypeOfSymbol(symbol), false)
			name := fmt.Sprintf("$static.%d.%s", procedure.ID, symbol.Name)
			bounds := l.arrayBounds(node)
			if procedure.Class != 0 {
				class := &l.program.Classes[procedure.Class-1]
				declared := l.checker.GetTypeOfSymbol(symbol)
				l.classFields[symbol] = classField{class: class.ID, index: uint32(len(class.Fields))}
				class.Fields = append(class.Fields, ir.RecordField{
					Name: name, Type: t, Source: source(node), Bounds: bounds,
					AutoClass: l.autoClass(node), AutoNew: l.autoNew(node),
					Class: l.classes[declared.Symbol], Builtin: virtualClass(declared.Symbol),
				})
			} else {
				global := ir.Global{
					ID: ir.GlobalID(len(l.program.Globals) + 1), Name: procedure.Name + "." + name,
					Type: t, Source: source(node), Bounds: bounds,
					AutoClass: l.autoClass(node), AutoNew: l.autoNew(node),
				}
				l.globals[symbol] = global.ID
				l.program.Globals = append(l.program.Globals, global)
			}
		}
		var explicit func(*ast.Node)
		explicit = func(node *ast.Node) {
			if node.Kind == ast.KindVariableStatement {
				v := node.AsVariableStatement()
				if v.Keyword != ast.KindCONST && (allStatic || v.Keyword == ast.KindSTATIC || v.Modifiers&ast.ModifierStatic != 0) {
					for _, variable := range nodes(v.DeclarationList.AsVariableDeclarationList().Declarations) {
						add(variable, variable.Symbol)
					}
				}
				return
			}
			node.ForEachChild(func(child *ast.Node) bool { explicit(child); return false })
		}
		explicit(decl.Body)
		if allStatic {
			// Only implicitly declared locals persist. Formal parameters, Me,
			// function result variables and compiler temporaries retain their
			// ordinary activation lifetime, including during recursive calls.
			var implicit func(*ast.Node)
			implicit = func(node *ast.Node) {
				s := node.Symbol
				if s != nil && s.Parent == n.Symbol && s.ValueDeclaration != nil &&
					(s.ValueDeclaration.Kind == ast.KindIdentifier || s.ValueDeclaration.Kind == ast.KindReDimDeclaration) {
					add(s.ValueDeclaration, s)
				}
				node.ForEachChild(func(child *ast.Node) bool { implicit(child); return false })
			}
			implicit(decl.Body)
		}
	}
}
