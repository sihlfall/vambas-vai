package notebook

import (
	"fmt"
	"slices"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/compiler"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/parser"
	"sihlfall.ch/vambas-vai/preprocessor"
	"sihlfall.ch/vambas-vai/scanner"
)

const defaultModule = "Notebook"

type moduleDefinition struct {
	name   string
	kind   ast.ModuleKind
	part   string
	text   string
	shared bool
}

type modulePart struct {
	name         string
	text         string
	declarations []string
	automatic    bool
}

type moduleSource struct {
	file   compiler.SourceFileInput
	parts  []modulePart
	shared bool
}

type cellSpan struct {
	file       string
	start, end int
	statement  bool
}

func moduleDirective(text string) (moduleDefinition, bool) {
	header, body, _ := strings.Cut(text, "\n")
	fields := strings.Fields(header)
	if len(fields) == 0 {
		return moduleDefinition{}, false
	}
	definition := moduleDefinition{text: body}
	switch strings.ToLower(fields[0]) {
	case "%%module":
		definition.kind = ast.ModuleKindStandard
	case "%%class":
		definition.kind = ast.ModuleKindClass
	default:
		return moduleDefinition{}, false
	}
	switch {
	case len(fields) == 1 && definition.kind == ast.ModuleKindStandard:
		definition.name = defaultModule
		definition.shared = true
	case len(fields) == 2:
		definition.name = fields[1]
	case len(fields) == 4 && strings.EqualFold(fields[2], "--part"):
		definition.name = fields[1]
		definition.part = fields[3]
	}
	return definition, true
}

func validModuleName(name string) bool {
	if name == "" {
		return false
	}
	if identifiers.Equal(name, cellModule) || identifiers.Equal(name, projectName) {
		return false
	}
	scan := scanner.ScannerState{Input: name}
	return scan.Scan(scanner.ScanFlagNone) == ast.KindIdentifier && scan.TokenEnd() == len(name) &&
		!strings.ContainsAny(name, "[]/\\:")
}

func (s *Session) withDefinition(definition moduleDefinition) ([]moduleSource, cellSpan, bool, error) {
	modules := slices.Clone(s.active.modules)
	index := slices.IndexFunc(modules, func(module moduleSource) bool {
		return identifiers.Equal(module.file.ModuleName, definition.name)
	})
	var module moduleSource
	if index >= 0 {
		previous := modules[index]
		definition.name = previous.file.ModuleName
		if previous.file.ModuleKind == definition.kind {
			module.file.Interactive = previous.file.Interactive
			module.parts = slices.Clone(previous.parts)
			module.shared = previous.shared
		} else if previous.file.Interactive || definition.part != "" || definition.shared {
			return nil, cellSpan{}, false, fmt.Errorf("all parts of %s must use the same module directive", definition.name)
		}
	}
	extension := ".bas"
	if definition.kind == ast.ModuleKindClass {
		extension = ".cls"
	}
	module.file.FileName = definition.name + extension
	module.file.ModuleName = definition.name
	module.file.ModuleKind = definition.kind
	sharedChanged := definition.shared && !module.shared
	module.shared = module.shared || definition.shared

	part := modulePart{
		name: definition.part, text: definition.text,
		automatic: definition.kind == ast.ModuleKindStandard && definition.part == "",
	}
	if part.automatic {
		part.declarations = declarationKeys(part.text)
	}
	partIndex := slices.IndexFunc(module.parts, func(previous modulePart) bool {
		if previous.automatic != part.automatic {
			return false
		}
		if !part.automatic {
			return identifiers.Equal(previous.name, part.name)
		}
		if len(part.declarations) == 0 {
			return previous.text == part.text
		}
		return slices.Equal(previous.declarations, part.declarations)
	})
	changed := sharedChanged || partIndex == -1 || module.parts[partIndex].text != part.text
	if partIndex == -1 {
		partIndex = len(module.parts)
		module.parts = append(module.parts, part)
	} else {
		module.parts[partIndex].text = part.text
	}
	module.file.Interactive = module.file.Interactive || module.shared || definition.part != "" ||
		len(module.parts) > 1
	span := cellSpan{file: module.file.FileName}
	var source strings.Builder
	for i, part := range module.parts {
		if i > 0 {
			source.WriteByte('\n')
		}
		if i == partIndex {
			span.start = source.Len()
			span.end = span.start + len(part.text)
		}
		source.WriteString(part.text)
	}
	module.file.Text = source.String()
	if index == -1 {
		modules = append(modules, module)
	} else {
		modules[index] = module
	}
	return modules, span, changed, nil
}

// A standard module cell without a part identifies its source by declaration
// names, including variables declared below procedures.
func declarationKeys(text string) []string {
	file := parser.ParseInteractiveSourceFile(text, preprocessor.Options{}).AsSourceFile()
	var keys []string
	for _, statement := range file.Statements.Nodes {
		if statement.Kind == ast.KindVariableStatement {
			variables := statement.AsVariableStatement().DeclarationList.AsVariableDeclarationList()
			for _, variable := range variables.Declarations.Nodes {
				name := variable.AsVariableDeclaration().Name
				if name != nil && name.Kind == ast.KindIdentifier {
					keys = append(keys, ast.SymbolNameKey(name.AsIdentifier().Text))
				}
			}
			continue
		}
		name := ast.DeclarationName(statement)
		if name == nil || name.Kind != ast.KindIdentifier {
			continue
		}
		key := ast.SymbolNameKey(name.AsIdentifier().Text)
		if ast.IsPropertyAccessor(statement) {
			key = fmt.Sprintf("%d:%s", statement.Kind, key)
		}
		keys = append(keys, key)
	}
	slices.Sort(keys)
	return slices.Compact(keys)
}

func sourceInputs(modules []moduleSource) []compiler.SourceFileInput {
	sources := make([]compiler.SourceFileInput, len(modules), len(modules)+1)
	for i, module := range modules {
		sources[i] = module.file
	}
	return sources
}
