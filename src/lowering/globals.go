package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

func (l *lowerer) declareGlobals(statement *ast.Node) {
	s := statement.AsVariableStatement()
	for _, n := range nodes(s.DeclarationList.AsVariableDeclarationList().Declarations) {
		if n.Symbol.Flags&ast.SymbolFlagsReferenceAlias != 0 {
			continue
		}
		d := n.AsVariableDeclaration()
		if d.Initializer != nil {
			l.unsupported(n, "explicitly initialized globals")
			continue
		}
		g := ir.Global{ID: ir.GlobalID(len(l.program.Globals) + 1), Name: ast.SourceFileOf(n).ModuleName + "." + d.Name.AsIdentifier().Text, Type: l.scalar(n, l.checker.GetTypeOfSymbol(n.Symbol), false), Source: source(n), AutoNew: l.autoNew(n), AutoClass: l.autoClass(n)}
		g.Atomic = l.atomicDecls[statement]
		if g.Atomic && ir.AtomicAlignment(g.Type) == 0 {
			l.unsupported(n, "@vambas-atomic requires Boolean, Byte, Integer or Long module variables")
		}
		g.Bounds = l.arrayBounds(n)
		l.globals[n.Symbol] = g.ID
		l.program.Globals = append(l.program.Globals, g)
	}
}
