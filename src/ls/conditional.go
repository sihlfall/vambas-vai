package ls

import (
	"fmt"
	"sort"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/core"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/lsp/lsproto"
	"sihlfall.ch/vambas-vai/scanner"
)

func suppressedRange(file *ast.SourceFile, offset int) (core.TextRange, bool) {
	if file == nil || file.ConditionalCompilation == nil {
		return core.TextRange{}, false
	}
	m := file.ConditionalCompilation
	i := sort.Search(len(m.ExcludedRanges), func(i int) bool { return m.ExcludedRanges[i].End() > offset })
	if i < len(m.ExcludedRanges) && m.ExcludedRanges[i].Contains(offset) {
		return m.ExcludedRanges[i], true
	}
	i = sort.Search(len(m.Directives), func(i int) bool { return m.Directives[i].Range.End() >= offset })
	if i < len(m.Directives) && m.Directives[i].Range.ContainsInclusive(offset) {
		return m.Directives[i].Range, true
	}
	if offset == len(file.Text) && len(m.ExcludedRanges) > 0 {
		r := m.ExcludedRanges[len(m.ExcludedRanges)-1]
		if r.End() == offset {
			return r, true
		}
	}
	return core.TextRange{}, false
}

func directiveAt(file *ast.SourceFile, offset int) *ast.ConditionalDirective {
	if file.ConditionalCompilation == nil {
		return nil
	}
	for i := range file.ConditionalCompilation.Directives {
		d := &file.ConditionalCompilation.Directives[i]
		if d.Range.ContainsInclusive(offset) {
			// The trailing comment belongs to lexical highlighting, not queries.
			s := scanner.ScannerState{Input: file.Text[d.Range.Pos():d.Range.End()]}
			for s.Scan(0) != ast.KindEndOfFile {
			}
			for _, c := range s.Comments {
				if c.Range.WithPos(c.Range.Pos() + d.Range.Pos()).WithEnd(c.Range.End() + d.Range.Pos()).ContainsInclusive(offset) {
					return nil
				}
			}
			return d
		}
	}
	return nil
}

func conditionalValueText(value ast.ConditionalValue) string {
	if value == nil {
		return "not evaluated"
	}
	if value.Kind() == ast.ConditionalString {
		return fmt.Sprintf("%q", value.String())
	}
	return value.String()
}

func conditionalHover(file *ast.SourceFile, d document, offset int) *lsproto.Hover {
	directive := directiveAt(file, offset)
	if directive == nil {
		return nil
	}
	m := file.ConditionalCompilation
	span := directive.Range
	text := ""
	for _, ref := range directive.References {
		if ref.Range.ContainsInclusive(offset) {
			text = fmt.Sprintf("Conditional constant %s = %s\n%s binding", ref.Name, conditionalValueText(ref.Value), ref.Origin)
			if ref.Origin == "undefined" {
				text = fmt.Sprintf("Conditional constant %s is undefined", ref.Name)
				if directive.Kind != ast.ConditionalConstDirective || ref.Value.Kind() != ast.ConditionalEmpty {
					text += " (" + conditionalValueText(ref.Value) + ")"
				}
			}
			span = ref.Range
			break
		}
	}
	if text == "" {
		switch directive.Kind {
		case ast.ConditionalConstDirective:
			text = fmt.Sprintf("#Const %s = %s", directive.Name, conditionalValueText(directive.Value))
			if directive.NameRange.ContainsInclusive(offset) {
				span = directive.NameRange
			}
		case ast.ConditionalEndIfDirective:
			text = "#End If\nCloses the conditional group."
		default:
			text = "Branch included."
			if !directive.Selected {
				text = "Branch excluded: enclosing branch is inactive."
				if !directive.Evaluated && directive.Kind != ast.ConditionalElseDirective {
					text = "Condition could not be evaluated."
				} else if directive.Value != nil && directive.Value.String() == "False" {
					text = "Branch excluded: condition is False."
				}
				for _, earlier := range m.Directives {
					if earlier.Range.Pos() >= directive.Range.Pos() {
						break
					}
					if earlier.Group == directive.Group && earlier.Selected {
						text = "Branch excluded: an earlier branch was selected."
						break
					}
				}
			}
			if directive.Value != nil {
				text = "Condition = " + conditionalValueText(directive.Value) + "\n" + text
			}
		}
	}
	text += "\nProfile: " + m.Profile
	text += "\nLocale: " + m.Locale
	text += fmt.Sprintf("\nDate reference year: %d", m.DateReferenceYear)
	if m.HasErrors {
		text += "\nPreprocessing contains errors; branch selection is recovery only."
	}
	return &lsproto.Hover{Contents: lsproto.MarkupContent{Kind: "plaintext", Value: text}, Range: d.Lines.Range(span)}
}

func conditionalDefinition(file *ast.SourceFile, d document, offset int) []lsproto.Location {
	result := []lsproto.Location{}
	directive := directiveAt(file, offset)
	if directive == nil {
		return result
	}
	for _, ref := range directive.References {
		if ref.Range.ContainsInclusive(offset) && ref.Declaration.IsValid() {
			return []lsproto.Location{{URI: d.URI, Range: d.Lines.Range(ref.Declaration)}}
		}
	}
	return result
}

func conditionalCompletion(file *ast.SourceFile, d document, offset int) *lsproto.CompletionList {
	result := &lsproto.CompletionList{Items: []lsproto.CompletionItem{}}
	directive := directiveAt(file, offset)
	if directive == nil || !directive.ExpressionRange.ContainsInclusive(offset) {
		return result
	}
	// Tokens distinguish constant-name completion from strings and calls.
	s := scanner.ScannerState{Input: file.Text[directive.ExpressionRange.Pos():directive.ExpressionRange.End()]}
	replacement := core.NewTextRange(offset, offset)
	for k := s.Scan(0); k != ast.KindEndOfFile; k = s.Scan(0) {
		r := s.TokenRange().WithPos(s.TokenStart() + directive.ExpressionRange.Pos()).WithEnd(s.TokenEnd() + directive.ExpressionRange.Pos())
		if r.ContainsInclusive(offset) {
			if k == ast.KindStringLiteral {
				return result
			}
			text := file.Text[r.Pos():r.End()]
			if key, ok := conditionalNameKey(text); ok && key != "" {
				replacement = r
			}
			break
		}
	}
	bindings := make(map[string]ast.ConditionalBinding)
	for key, binding := range file.ConditionalCompilation.Environment {
		bindings[key] = binding
	}
	declared := make(map[string]bool)
	for _, record := range file.ConditionalCompilation.Directives {
		if record.Range.Pos() >= directive.Range.Pos() {
			break
		}
		if record.Kind == ast.ConditionalConstDirective {
			key, valid := conditionalNameKey(record.Name)
			if !valid || declared[key] || bindings[key].Origin == "built-in" {
				continue
			}
			declared[key] = true
			delete(bindings, key)
			if record.Evaluated {
				bindings[key] = ast.ConditionalBinding{Name: record.Name, Value: record.Value, Origin: "module"}
			}
		}
	}
	if directive.Kind == ast.ConditionalConstDirective {
		key, _ := conditionalNameKey(directive.Name)
		delete(bindings, key)
	}
	for _, binding := range bindings {
		result.Items = append(result.Items, lsproto.CompletionItem{Label: binding.Name, Kind: 21, Detail: "Conditional constant = " + conditionalValueText(binding.Value), SortText: identifiers.Fold(binding.Name), TextEdit: lsproto.TextEdit{Range: d.Lines.Range(replacement), NewText: binding.Name}})
	}
	sort.Slice(result.Items, func(i, j int) bool { return result.Items[i].SortText < result.Items[j].SortText })
	return result
}

func conditionalNameKey(name string) (string, bool) {
	name = strings.TrimRight(name, "%&^!#@$")
	for i, r := range name {
		if i == 0 && !identifiers.IsStart(r) || i > 0 && !identifiers.IsContinue(r) {
			return "", false
		}
	}
	return identifiers.Fold(name), name != ""
}
