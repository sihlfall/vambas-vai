package lowering

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/fixture"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/ir"
)

func (l *lowerer) declareObjectFixtures(host Host) {
	var bindings []fixture.Binding
	if provider, ok := host.(interface{ ObjectFixtures() []fixture.Binding }); ok {
		bindings = append(bindings, provider.ObjectFixtures()...)
	}
	native := map[string]bool{}
	if provider, ok := host.(interface{ NativeObjectFixtures() []fixture.Binding }); ok {
		for _, binding := range provider.NativeObjectFixtures() {
			if fixture.FoldProgID(binding.ProgID) == "scripting.dictionary" && !l.compatibility.ScriptingDictionary {
				continue
			}
			native[binding.Factory] = true
			bindings = append(bindings, binding)
		}
	}

	seen := map[string]bool{}
	for _, binding := range bindings {
		report := func(message string) {
			l.diagnostics = append(l.diagnostics, ast.Diagnostic{Code: "object-fixture", Message: fmt.Sprintf("fixture %s: %s (%s)", binding.ProgID, message, binding.Manifest)})
		}
		if err := fixture.ValidateProgID(binding.ProgID); err != nil {
			report(err.Error())
			continue
		}
		key := fixture.FoldProgID(binding.ProgID)
		if seen[key] {
			report("duplicate ProgID mapping")
			continue
		}
		seen[key] = true
		if key == "scripting.dictionary" && l.compatibility.ScriptingDictionary && !native[binding.Factory] {
			report("conflicts with -compat=scripting-dictionary")
			continue
		}
		var target *ir.Procedure
		for _, p := range l.program.Procedures {
			if identifiers.Equal(binding.Factory, p.Name) {
				target = p
				break
			}
		}
		if target == nil {
			report("factory not found: " + binding.Factory)
			continue
		}
		n := target.Source.Node
		if n == nil || n.Kind != ast.KindFunctionDeclaration || target.Class != 0 || ast.SourceFileOf(n).ModuleKind != ast.ModuleKindStandard || n.AsFunctionDeclaration().Modifiers()&(ast.ModifierPrivate|ast.VisibiltiyFriend) != 0 || target.ReturnType != (ir.Type{Scalar: ir.Object}) || len(target.Parameters) != 0 {
			report("factory must be a public parameterless standard-module Function returning Object or a class: " + binding.Factory)
			continue
		}
		l.program.ObjectFixtures = append(l.program.ObjectFixtures, ir.ObjectFixture{ProgID: binding.ProgID, Factory: target.ID, Manifest: binding.Manifest, Source: target.Source})
	}
}
