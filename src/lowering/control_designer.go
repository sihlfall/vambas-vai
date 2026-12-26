package lowering

import (
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
)

func (l *lowerer) controlDesigner(node *ast.Node, hosted bool) {
	header := node.AsDesignerHeader()
	for _, component := range nodes(header.Components) {
		l.unsupported(component, "VB6 designer component reference")
	}
	items := nodes(header.Root.AsDesignerBlock().Items)
	numbers := make(map[string]int64)
	for _, item := range items {
		if item.Kind == ast.KindDesignerProperty {
			property := item.AsDesignerProperty()
			value := property.Value.AsDesignerValue()
			if n, err := strconv.ParseInt(strings.TrimSpace(value.Text), 10, 32); value.ValueKind == ast.DesignerNumber && err == nil {
				numbers[identifiers.Fold(property.Name)] = n
			}
		}
	}
	for _, item := range items {
		if hosted && item.Kind == ast.KindDesignerBlock {
			continue // The compiler creates these, or rejects their type.
		}
		if hosted && item.Kind == ast.KindDesignerPropertyGroup &&
			identifiers.Equal(item.AsDesignerPropertyGroup().Name, "Font") {
			continue // The compiler assigns it, or rejects its members.
		}
		if item.Kind != ast.KindDesignerProperty {
			l.unsupported(item, "VB6 control designer child or property group")
			continue
		}
		property := item.AsDesignerProperty()
		value := property.Value.AsDesignerValue()
		name := identifiers.Fold(property.Name)
		number, numeric := numbers[name]
		switch name {
		case "clientheight", "clientwidth", "clientleft", "clienttop":
			if numeric && number >= 0 {
				continue
			}
		case "caption":
			if value.ValueKind == ast.DesignerString {
				continue
			}
		case "alignable", "cangetfocus", "hasdc", "controlcontainer", "invisibleatruntime", "defaultcancel", "forwardfocus":
			if hosted && numeric && (number == 0 || number == -1) {
				continue
			}
		case "keypreview":
			if hosted && (numeric && (number == 0 || number == -1) ||
				value.ValueKind == ast.DesignerText && (identifiers.Equal(value.Text, "True") || identifiers.Equal(value.Text, "False"))) {
				continue
			}
		case "windowless":
			if hosted && numeric && (number == 0 || number == -1) {
				// The native host uses the windowed activation path for these controls.
				continue
			}
		case "hitbehavior":
			if hosted && numeric && (number >= 0 && number <= 2) {
				continue
			}
		case "palettemode":
			if hosted && numeric && (number >= 0 && number <= 4) {
				continue
			}
		case "backstyle":
			if hosted && numeric && number >= 0 && number <= 2 {
				continue
			}
		case "clipbehavior":
			if hosted && numeric && (number == 0 || number == 1) {
				continue
			}
		case "clipcontrols":
			if hosted && numeric && (number == 0 || number == -1) {
				continue
			}
		case "autoredraw":
			if hosted && numeric && (number == 0 || number == -1) {
				continue
			}
		case "fonttransparent":
			if hosted && numeric && (number == 0 || number == -1) {
				continue
			}
		case "drawstyle":
			if hosted && numeric && number >= 0 && number <= 6 {
				continue
			}
		case "drawmode":
			if hosted && numeric && number >= 1 && number <= 16 {
				continue
			}
		case "drawwidth":
			if hosted && numeric && number >= 1 && number <= 32767 {
				continue
			}
		case "fillstyle":
			if hosted && numeric && number >= 0 && number <= 7 {
				continue
			}
		case "backcolor", "forecolor", "fillcolor", "maskcolor":
			if hosted && value.ValueKind == ast.DesignerNumber {
				continue // The compiler validates and applies the OLE color when attaching the surface.
			}
		case "accesskeys":
			if hosted && value.ValueKind == ast.DesignerString {
				continue
			}
		case "appearance", "borderstyle", "databindingbehavior", "oledropmode":
			if hosted && numeric && (number == 0 || number == 1) {
				continue
			}
		case "mousepointer":
			if hosted && numeric && (number >= 0 && number <= 15 || number == 99) {
				continue
			}
		case "scalemode":
			if hosted && numeric && number >= 1 && number <= 7 {
				continue
			}
		case "scalewidth", "scaleheight":
			if mode := numbers["scalemode"]; hosted && value.ValueKind == ast.DesignerNumber && mode != 0 && mode != 1 && mode != 3 {
				continue // Often a fraction. VB6 computes it from the size.
			}
			dimension := "client" + strings.TrimPrefix(name, "scale")
			client, ok := numbers[dimension]
			if numbers["scalemode"] == 3 {
				client /= 15
			}
			if hosted && numeric && ok && number == client {
				continue
			}
		case "toolboxbitmap", "propertypages", "palette", "maskpicture":
			if hosted && value.ValueKind == ast.DesignerResource {
				continue
			}
		}
		l.unsupported(item, "VB6 control designer property "+property.Name)
	}
}
