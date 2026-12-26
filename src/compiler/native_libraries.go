package compiler

import (
	"fmt"
	"path"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/fixture"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/parser"
	"sihlfall.ch/vambas-vai/preprocessor"
	nativeclasses "sihlfall.ch/vambas-vai/runtime/layer_04/classes"
)

// Load native declarations before binding, including classes reachable only
// through dynamic activation. Their members use the normal checker and IR.
func (p *Program) expandNativeLibraries(options preprocessor.Options, hasApplicationMetadata bool, stdoleClasses map[string]bool) {
	names := make(map[string]bool)
	prefixes := make(map[string]bool)
	libraryModules := make(map[string]bool)
	activation := make(map[string]bool)
	dynamicActivation := false
	needsApp, needsPictures := false, false
	needsPrinter, needsClipboard := false, false
	vb6 := options.Profile.Language == preprocessor.VB6
	appAvailable := hasApplicationMetadata || vb6
	var visit func(*ast.Node)
	visit = func(n *ast.Node) {
		var typeName *ast.Node
		switch n.Kind {
		case ast.KindIdentifier:
			switch identifiers.Fold(n.AsIdentifier().Text) {
			case "app":
				needsApp = needsApp || appAvailable
			case "loadpicture":
				needsPictures = true
			case "printer", "printers":
				needsPrinter = needsPrinter || vb6
			case "clipboard":
				needsClipboard = needsClipboard || vb6
			}
		case ast.KindTypeReference:
			typeName = n.AsTypeReference().TypeName
		case ast.KindNewExpression:
			typeName = n.AsNewExpression().Expression
		case ast.KindTypeOfExpression:
			typeName = n.AsTypeOfExpression().TypeName
		case ast.KindImplementsStatement:
			typeName = n.AsImplementsStatement().Interface
		}
		if name := nativeTypeName(typeName); name != "" {
			names[name] = true
		}
		if n.Kind == ast.KindCallExpression {
			if argument := activationClassArgument(n.AsCallExpression()); argument != nil {
				if value, ok := nativeProgIDLiteral(argument); ok {
					activation[identifiers.Fold(value)] = true
				} else {
					dynamicActivation = true
				}
			}
		}
		n.ForEachChild(func(child *ast.Node) bool { visit(child); return false })
	}
	for _, file := range p.files {
		prefixes[identifiers.Fold(file.NativePrefix)] = true
		if file.ReferenceLibrary != "" {
			libraryModules[identifiers.Fold(file.ReferenceLibrary+"."+file.ModuleName)] = true
		}
		needsApp = needsApp || file.NativeForm
		visit(file.AsNode())
	}
	if needsApp {
		app := p.addVBLibraryModule("AppGlobals.bas", ast.ModuleKindStandard, options)
		visit(app.AsNode())
	}
	if needsPictures {
		pictures := p.addVBLibraryModule("PictureGlobals.bas", ast.ModuleKindStandard, options)
		visit(pictures.AsNode())
	}
	if names["vb.picture"] || names["picture"] && !stdoleClasses["picture"] {
		picture := p.addVBLibraryModule("PictureType.bas", ast.ModuleKindStandard, options)
		picture.ImportedTypeAlias = true
		picture.QualifiedReferenceOnly = stdoleClasses["picture"]
		visit(picture.AsNode())
	}
	if needsPrinter {
		visit(p.addVBLibraryModule("PrinterGlobals.bas", ast.ModuleKindStandard, options).AsNode())
	}
	if needsClipboard {
		visit(p.addVBLibraryModule("ClipboardGlobals.bas", ast.ModuleKindStandard, options).AsNode())
	}
	var factories strings.Builder
	var candidates []*ast.SourceFile
	usesOLEFont := make(map[string]bool)
	oleFontAdded := false
	for _, name := range nativeclasses.Names() {
		source := nativeclasses.Source(name)
		converted := p.withOLEFont(source)
		usesOLEFont[name] = converted != source
		file := parser.ParseSourceFileWithOptions(converted, options).AsSourceFile()
		file.ModuleName = strings.TrimSuffix(path.Base(name), ".cls")
		file.ModuleKind = ast.ModuleKindClass
		file.ReferenceLibrary = path.Dir(name)
		file.FileName = ".vambas/native/" + name
		if file.ReferenceLibrary == "VB" {
			switch ast.SymbolNameKey(file.ModuleName) {
			case "stdfont", "stdpicture":
				file.QualifiedReferenceOnly = stdoleClasses[ast.SymbolNameKey(file.ModuleName)]
			}
		}
		if name == "VB/Application.cls" {
			p.configureApplication(file)
		}
		candidates = append(candidates, file)
	}
	// Native declarations can construct other native classes. Load their
	// dependencies before binding, continuing until no new class is selected.
	for progress := true; progress; {
		progress = false
		for _, file := range candidates {
			prefix := identifiers.Fold(file.NativePrefix)
			qualified := identifiers.Fold(file.ReferenceLibrary + "." + file.ModuleName)
			if libraryModules[qualified] || prefix != "" && prefixes[prefix] {
				continue
			}
			creatable := file.NativeProgID != "" && (dynamicActivation || activation[identifiers.Fold(file.NativeProgID)])
			if !names[identifiers.Fold(file.ModuleName)] &&
				!names[qualified] && !creatable {
				continue
			}
			prefixes[prefix] = true
			libraryModules[qualified] = true
			progress = true
			p.files = append(p.files, file)
			p.filesByName[fileKey(file.FileName)] = file
			visit(file.AsNode())
			if usesOLEFont[strings.TrimPrefix(file.FileName, ".vambas/native/")] && !oleFontAdded {
				oleFontAdded = true
				visit(p.addVBLibraryModule("OLEFonts.bas", ast.ModuleKindStandard, options).AsNode())
			}
			if file.NativeProgID != "" {
				factory := "Create" + file.ModuleName
				fmt.Fprintf(&factories, "Public Function %s() As Object\nSet %s = New %s.%s\nEnd Function\n", factory, factory, file.ReferenceLibrary, file.ModuleName)
				p.nativeObjectFixtures = append(p.nativeObjectFixtures, fixture.Binding{ProgID: file.NativeProgID, Factory: "VambasNativeFactories." + factory})
			}
		}
	}
	if factories.Len() != 0 {
		file := parser.ParseSourceFileWithOptions(factories.String(), options).AsSourceFile()
		file.FileName = ".vambas/native/VambasNativeFactories.bas"
		file.ModuleName = "VambasNativeFactories"
		file.ReferenceLibrary = "VB"
		file.ModuleKind = ast.ModuleKindStandard
		p.files = append(p.files, file)
		p.filesByName[fileKey(file.FileName)] = file
	}
}

func nativeTypeName(n *ast.Node) string {
	if n == nil {
		return ""
	}
	switch n.Kind {
	case ast.KindIdentifier:
		return identifiers.Fold(n.AsIdentifier().Text)
	case ast.KindQualifiedName:
		name := n.AsQualifiedName()
		return nativeTypeName(name.Left) + "." + nativeTypeName(name.Right)
	}
	return ""
}

func nativeProgIDLiteral(n *ast.Node) (string, bool) {
	if n == nil {
		return "", false
	}
	if n.Kind == ast.KindStringLiteral {
		return n.AsStringLiteral().Text, true
	}
	if n.Kind == ast.KindParenthesizedExpression {
		return nativeProgIDLiteral(n.AsParenthesizedExpression().Inner)
	}
	if n.Kind == ast.KindBinaryExpression {
		binary := n.AsBinaryExpression()
		if binary.OperatorToken != nil && binary.OperatorToken.Kind == ast.KindAMPERSAND {
			left, a := nativeProgIDLiteral(binary.Left)
			right, b := nativeProgIDLiteral(binary.Right)
			return left + right, a && b
		}
	}
	return "", false
}

// Select Class by its declared position or name before binding. A nonliteral
// expression remains conservative; the checked call still owns activation.
func activationClassArgument(call *ast.CallExpression) *ast.Node {
	name := call.Expression
	if name == nil {
		return nil
	}
	if name.Kind == ast.KindPropertyAccessExpression {
		access := name.AsPropertyAccessExpression()
		qualifier := access.Expression
		if qualifier != nil && qualifier.Kind == ast.KindPropertyAccessExpression {
			module := qualifier.AsPropertyAccessExpression()
			if !identifiers.Equal(module.Name.AsIdentifier().Text, "Interaction") {
				return nil
			}
			qualifier = module.Expression
		}
		if qualifier == nil || qualifier.Kind != ast.KindIdentifier ||
			(!identifiers.Equal(qualifier.AsIdentifier().Text, "VBA") && !identifiers.Equal(qualifier.AsIdentifier().Text, "Interaction")) {
			return nil
		}
		name = access.Name
	}
	if name.Kind != ast.KindIdentifier || call.Arguments == nil {
		return nil
	}
	index := 0
	switch identifiers.Fold(name.AsIdentifier().Text) {
	case "getobject":
		index = 1
	case "createobject":
	default:
		return nil
	}
	for i, arg := range call.Arguments.Nodes {
		if arg.Kind == ast.KindNamedArgument {
			named := arg.AsNamedArgument()
			if identifiers.Equal(named.Name.AsIdentifier().Text, "Class") {
				return named.Expression
			}
		} else if i == index && arg.Kind != ast.KindOmittedExpression {
			return arg
		}
	}
	return nil
}
