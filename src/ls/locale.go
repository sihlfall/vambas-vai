package ls

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/compiler"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/lsp/lsproto"
)

func localeDiagnostics(p *compiler.Program, file *ast.SourceFile, doc document) []lsproto.Diagnostic {
	var result []lsproto.Diagnostic
	c := p.GetTypeChecker()
	settings := p.ConversionLocale()
	ref, _, _ := settings.Resolve()
	table, _ := vbalocale.Find(ref.Name, settings.Tables)
	var visit func(*ast.Node)
	visit = func(n *ast.Node) {
		dependency := c.LocaleDependence(n, settings.Tables)
		code, message, severity := "locale-dependent", "Operation depends on the conversion locale ("+ref.String()+").", 3
		if dependency == vbalocale.Possible {
			code, message, severity = "locale-possibly-dependent", "Operation may depend on the conversion locale because the value is not statically known ("+ref.String()+").", 4
		}
		if checker.LocaleMutationDeclare(n) {
			dependency, code, severity = vbalocale.Dependent, "locale-setting-declare", 4
			message = "The conversion locale is a startup snapshot. Select a fixed project locale with -locale or Locale= instead of changing Windows locale settings."
		}
		if dependency != vbalocale.Independent {
			if ref.Kind == vbalocale.Fixed {
				if _, error, ok := c.LocaleConstant(n, table); ok && error != 0 {
					code, message = "locale-conversion-failure", fmt.Sprintf("Conversion always raises VBA error %d under %s.", error, ref.Name)
				}
			}
			result = append(result, lsproto.Diagnostic{Range: doc.Lines.Range(syntaxRange(n, doc.Text)), Severity: severity, Code: code, Source: "vba", Message: message})
		}
		n.ForEachChild(func(child *ast.Node) bool { visit(child); return false })
	}
	visit(file.AsNode())
	if m := file.ConditionalCompilation; m != nil {
		for _, directive := range m.Directives {
			if directive.LocaleDependent {
				result = append(result, lsproto.Diagnostic{Range: doc.Lines.Range(directive.ExpressionRange), Severity: 3, Code: "cc-locale-dependent", Source: "vba", Message: "Conditional expression depends on -cc-locale (" + m.Locale + ")."})
			}
		}
	}
	return result
}

func localeHover(p *compiler.Program, file *ast.SourceFile, doc document, offset int) *lsproto.Hover {
	for _, comment := range file.Comments {
		if comment.Range.Contains(offset) {
			return nil
		}
	}
	c := p.GetTypeChecker()
	settings := p.ConversionLocale()
	ref, _, _ := settings.Resolve()
	table, _ := vbalocale.Find(ref.Name, settings.Tables)
	var found *ast.Node
	var visit func(*ast.Node)
	visit = func(n *ast.Node) {
		if !n.Loc.Contains(offset) {
			return
		}
		if syntaxRange(n, doc.Text).Contains(offset) && c.LocaleDependence(n, settings.Tables) != vbalocale.Independent && (found == nil || n.Loc.Len() < found.Loc.Len()) {
			found = n
		}
		n.ForEachChild(func(child *ast.Node) bool { visit(child); return false })
	}
	visit(file.AsNode())
	if found == nil {
		return nil
	}
	text := "Conversion locale: " + ref.String()
	if c.LocaleDependence(found, settings.Tables) == vbalocale.Possible {
		text += "\nThe value may require a locale-dependent conversion."
	}
	if ref.Kind == vbalocale.Fixed {
		value, error, ok := c.LocaleConstant(found, table)
		if ok {
			if error != 0 {
				text += fmt.Sprintf("\nAlways raises VBA error %d.", error)
			} else {
				text += "\nConstant result: " + value
			}
		}
	}
	// Retain the useful signature/name hover when pointing at the callee.
	if name := nameAt(file, offset); name != nil {
		if symbol := c.GetSymbolAtLocation(name); symbol != nil {
			text = symbolText(c, symbol, selectedDeclaration(c, name, symbol)) + "\n" + text
		}
	}
	return &lsproto.Hover{Contents: lsproto.MarkupContent{Kind: "plaintext", Value: text}, Range: doc.Lines.Range(syntaxRange(found, doc.Text))}
}
