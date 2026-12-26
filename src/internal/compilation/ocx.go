package compilation

import (
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/llvm"
	"sihlfall.ch/vambas-vai/lowering"
)

func ocxClassKind(file *ast.SourceFile) (llvm.OCXClassKind, bool) {
	if file == nil || file.ReferenceLibrary != "" || file.Fixture {
		return 0, false
	}
	switch file.ModuleKind {
	case ast.ModuleKindUserControl:
		return llvm.OCXControl, (file.Exposed == nil || *file.Exposed) && (file.Creatable == nil || *file.Creatable)
	case ast.ModuleKindPropertyPage:
		return llvm.OCXPropertyPage, true
	case ast.ModuleKindClass:
		return llvm.OCXAutomation, file.Exposed != nil && *file.Exposed && file.Creatable != nil && *file.Creatable
	}
	return 0, false
}

func ocxEventExports(files []*ast.SourceFile, explicit []lowering.COMEventExport) []lowering.COMEventExport {
	exports := append([]lowering.COMEventExport(nil), explicit...)
	seen := make(map[string]bool)
	for _, selected := range explicit {
		seen[identifiers.Fold(selected.Class)] = true
	}
	for _, file := range files {
		kind, publish := ocxClassKind(file)
		if !publish || kind == llvm.OCXPropertyPage || seen[identifiers.Fold(file.ModuleName)] {
			continue
		}
		for _, node := range file.Statements.Nodes {
			if node.Kind == ast.KindEventDeclaration {
				exports = append(exports, lowering.COMEventExport{Class: file.ModuleName})
				break
			}
		}
	}
	return exports
}

func ocxOptions(program *ir.Program, major, minor uint16) *llvm.OCXOptions {
	options := &llvm.OCXOptions{Major: major, Minor: minor}
	for _, class := range program.Classes {
		file := ast.SourceFileOf(class.Source.Node)
		kind, publish := ocxClassKind(file)
		if !publish {
			continue
		}
		entry := llvm.OCXClass{Class: class.ID, Caption: class.Name, Kind: kind}
		if file.NativePropertyPage {
			for _, id := range class.Members {
				_, name, _ := strings.Cut(program.Procedures[id-1].Name, ".")
				switch identifiers.Fold(name) {
				case "vambaspreparepropertypage":
					entry.PagePrepare = id
				case "propertypage_selectionchanged":
					entry.PageSelectionChanged = id
				case "propertypage_applychanges":
					entry.PageApplyChanges = id
				case "propertypage_editproperty":
					entry.PageEditProperty = id
				}
			}
		}
		for _, node := range file.Statements.Nodes {
			if node.Kind != ast.KindDesignerHeader {
				continue
			}
			for _, item := range node.AsDesignerHeader().Root.AsDesignerBlock().Items.Nodes {
				if item.Kind != ast.KindDesignerProperty {
					continue
				}
				p := item.AsDesignerProperty()
				value := p.Value.AsDesignerValue()
				switch identifiers.Fold(p.Name) {
				case "clientwidth", "clientheight":
					twips, _ := strconv.ParseInt(strings.TrimSpace(value.Text), 10, 32)
					if identifiers.Equal(p.Name, "ClientWidth") {
						entry.Width = int32(twips)
					} else {
						entry.Height = int32(twips)
					}
				case "caption":
					entry.Caption = value.Strings[0]
				}
			}
		}
		options.Classes = append(options.Classes, entry)
	}
	return options
}
