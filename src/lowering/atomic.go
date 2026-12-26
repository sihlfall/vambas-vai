package lowering

import (
	"strings"

	"sihlfall.ch/vambas-vai/ast"
)

func (l *lowerer) declareAtomicAnnotations(files []*ast.SourceFile) {
	l.atomicDecls = make(map[*ast.Node]bool)
	for _, file := range files {
		for _, a := range file.Annotations {
			if !strings.EqualFold(a.Name, "vambas-atomic") {
				continue
			}
			message := ""
			switch {
			case a.Error != "" || len(a.Arguments) != 0:
				message = "@vambas-atomic takes no arguments"
			case a.Target == nil || a.Target.Kind != ast.KindVariableStatement || file.ModuleKind != ast.ModuleKindStandard:
				message = "@vambas-atomic must precede a module-level variable declaration in a standard module"
			case a.Target.AsVariableStatement().Keyword == ast.KindCONST:
				message = "@vambas-atomic cannot annotate a constant"
			}
			if message != "" {
				l.diagnostics = append(l.diagnostics, ast.Diagnostic{File: file, Loc: a.Range, Code: DiagnosticUnsupported, Message: message})
				continue
			}
			l.atomicDecls[a.Target] = true
		}
	}
}
