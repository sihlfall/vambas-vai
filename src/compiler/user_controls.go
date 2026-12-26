package compiler

import (
	"bytes"
	"encoding/binary"
	"encoding/hex"
	"fmt"
	"strconv"
	"strings"
	"text/template"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/preprocessor"
)

var userControlTemplate = template.Must(template.ParseFS(vbLibrary, "vb/UserControl.vb.tmpl", "vb/UserControlHost.vb.tmpl"))
var ambientPropertiesTemplate = template.Must(template.ParseFS(vbLibrary, "vb/AmbientProperties.vb.tmpl"))

type localUserControl struct {
	file      *ast.SourceFile
	root      *ast.Node
	events    []string
	hasArrays bool
	container bool
	arrayType string
	nested    []*localUserControl // The controls that its own designer declares.
}

type userControlMember struct {
	Member, Value string
	Object, Let   bool
}

// The code of a UserControl uses these without a qualifier.
var userControlImplicitMembers = []userControlMember{
	{"Parent", "Object", true, false},
	{"ParentControls", "VBRUN.ParentControls", true, false},
	{"ContainedControls", "VBRUN.ContainedControls", true, false},
	{"ScaleWidth", "Single", false, true},
	{"ScaleHeight", "Single", false, true},
	{"ScaleLeft", "Single", false, true},
	{"ScaleTop", "Single", false, true},
	{"ScaleMode", "Integer", false, true},
	{"CurrentX", "Single", false, true},
	{"CurrentY", "Single", false, true},
	{"DrawWidth", "Integer", false, true},
	{"DrawStyle", "Integer", false, true},
	{"DrawMode", "Integer", false, true},
	{"FillStyle", "Integer", false, true},
	{"FillColor", "Long", false, true},
	{"ForeColor", "Long", false, true},
	{"BackColor", "Long", false, true},
	{"AutoRedraw", "Boolean", false, true},
	{"KeyPreview", "Boolean", false, true},
	{"HitBehavior", "Integer", false, true},
	{"PaletteMode", "Integer", false, true},
	{"Palette", "Object", true, true},
	{"MaskPicture", "Object", true, true},
	{"MaskColor", "Long", false, true},
	{"ClipBehavior", "Integer", false, true},
	{"FontName", "String", false, true},
	{"FontSize", "Single", false, true},
	{"FontBold", "Boolean", false, true},
	{"FontItalic", "Boolean", false, true},
	{"FontUnderline", "Boolean", false, true},
	{"FontStrikethru", "Boolean", false, true},
	{"FontTransparent", "Boolean", false, true},
}

var userControlFocusEvents = []string{"GotFocus", "LostFocus"}

// declaredNames returns the folded names that the module itself declares.
func declaredNames(file *ast.SourceFile) map[string]bool {
	members := make(map[string]bool)
	for _, statement := range file.Statements.Nodes {
		declarations := []*ast.Node{statement}
		if statement.Kind == ast.KindVariableStatement {
			declarations = statement.AsVariableStatement().DeclarationList.AsVariableDeclarationList().Declarations.Nodes
		}
		for _, declaration := range declarations {
			if name := ast.DeclarationName(declaration); name != nil && name.Kind == ast.KindIdentifier {
				members[identifiers.Fold(name.AsIdentifier().Text)] = true
			}
		}
	}
	return members
}

func userControlDeclaresEnabled(file *ast.SourceFile) bool {
	for _, node := range file.FunctionDeclarations.Nodes {
		if node.Kind != ast.KindLetAccessor {
			continue
		}
		decl := node.AsFunctionDeclaration()
		if decl.Modifiers()&(ast.ModifierPrivate|ast.VisibiltiyFriend) == 0 &&
			identifiers.Equal(decl.Name().AsIdentifier().Text, "Enabled") {
			return true
		}
	}
	return false
}

func userControlDesignerRoot(file *ast.SourceFile) *ast.Node {
	if file.ModuleKind != ast.ModuleKindUserControl || file.ReferenceLibrary != "" || len(file.ParseDiagnostics) != 0 {
		return nil
	}
	for _, n := range file.Statements.Nodes {
		if n.Kind == ast.KindDesignerHeader && n.AsDesignerHeader().Root != nil {
			root := n.AsDesignerHeader().Root
			switch identifiers.Fold(root.AsDesignerBlock().TypeName) {
			case "vb.usercontrol", "usercontrol":
				return root
			}
		}
	}
	return nil
}

func (p *Program) localUserControls() map[string]*localUserControl {
	controls := make(map[string]*localUserControl)
	for i, file := range p.files {
		root := userControlDesignerRoot(file)
		if root == nil || !validDesignerIdentifier(file.ModuleName) {
			continue
		}
		control := &localUserControl{
			file: file, root: root, arrayType: "VB.VambasControlArray" + strconv.Itoa(i),
		}
		control.container = userControlDesignerNumbers(root)["controlcontainer"] == -1
		for _, n := range file.Statements.Nodes {
			if n.Kind == ast.KindEventDeclaration {
				control.events = append(control.events, identifiers.Fold(n.AsEventDeclaration().Name.AsIdentifier().Text))
			}
		}
		members := declaredNames(file)
		for _, name := range userControlFocusEvents {
			if folded := identifiers.Fold(name); !members[folded] {
				control.events = append(control.events, folded)
			}
		}
		controls[identifiers.Fold(file.ModuleName)] = control
	}
	for _, control := range controls {
		var walk func(*ast.Node)
		walk = func(block *ast.Node) {
			for _, item := range block.AsDesignerBlock().Items.Nodes {
				if item.Kind == ast.KindDesignerProperty && block != control.root && identifiers.Equal(item.AsDesignerProperty().Name, "Index") {
					control.hasArrays = true
				}
				if item.Kind != ast.KindDesignerBlock {
					continue
				}
				if nested := p.resolveUserControl(item.AsDesignerBlock().TypeName, controls); nested != nil {
					control.nested = append(control.nested, nested)
				}
				walk(item)
			}
		}
		walk(control.root)
	}
	// Arrays are reached through the controls around them.
	for changed := true; changed; {
		changed = false
		for _, control := range controls {
			for _, nested := range control.nested {
				if nested.hasArrays && !control.hasArrays {
					control.hasArrays = true
					changed = true
				}
			}
		}
	}
	return controls
}

// The controls inside a hosted UserControl are hosted as well.
func hostNestedUserControls(local map[string]*localUserControl) {
	var host func(*localUserControl)
	host = func(control *localUserControl) {
		for _, nested := range control.nested {
			if !nested.file.HostedUserControl {
				nested.file.HostedUserControl = true
				host(nested)
			}
		}
	}
	for _, control := range local {
		if control.file.HostedUserControl {
			host(control)
		}
	}
}

func (c *localUserControl) contains(other *localUserControl, seen map[*localUserControl]bool) bool {
	for _, nested := range c.nested {
		if nested == other {
			return true
		}
		if !seen[nested] {
			seen[nested] = true
			if nested.contains(other, seen) {
				return true
			}
		}
	}
	return false
}

func (p *Program) resolveUserControl(typeName string, local map[string]*localUserControl) *localUserControl {
	library, name, qualified := strings.Cut(identifiers.Fold(typeName), ".")
	if !qualified {
		switch library {
		case "commandbutton", "label", "menu", "image", "picturebox":
			return nil
		}
		return local[library]
	}
	if library == "vb" || library != identifiers.Fold(p.name) {
		return nil
	}
	return local[name]
}

func localControlDefaults(root *ast.Node) (properties []designerAssignment) {
	for _, item := range root.AsDesignerBlock().Items.Nodes {
		if item.Kind != ast.KindDesignerProperty {
			continue
		}
		property := item.AsDesignerProperty()
		member := map[string]string{"clientwidth": "Width", "clientheight": "Height", "scalemode": "ScaleMode"}[identifiers.Fold(property.Name)]
		if member != "" && property.Value.AsDesignerValue().ValueKind == ast.DesignerNumber {
			value := strings.TrimSpace(property.Value.AsDesignerValue().Text)
			if _, err := strconv.ParseInt(value, 10, 32); err == nil {
				properties = append(properties, designerAssignment{member, value})
			}
		}
	}
	return properties
}

func localControlAssignments(
	file *ast.SourceFile, node *ast.Node, control *localUserControl,
) (properties, persisted []designerAssignment) {
	host := map[string]string{
		"left": "Left", "top": "Top", "width": "Width", "height": "Height",
		"visible": "Visible", "enabled": "Enabled", "tabindex": "VambasTabIndex",
		"tabstop": "VambasTabStop", "tag": "Tag", "align": "Align",
		"tooltiptext": "ToolTipText", "whatsthishelpid": "WhatsThisHelpID",
		"dragmode": "DragMode",
	}
	var align string
	if userControlDesignerNumbers(control.root)["defaultcancel"] == -1 {
		host["default"], host["cancel"] = "Default", "Cancel"
	}
	for _, item := range node.AsDesignerBlock().Items.Nodes {
		if item.Kind == ast.KindDesignerBlock {
			continue // The form walker diagnoses children of hosted controls.
		}
		if item.Kind != ast.KindDesignerProperty {
			designerUnsupported(file, item, "property groups on project-local controls")
			continue
		}
		property := item.AsDesignerProperty()
		name := identifiers.Fold(property.Name)
		switch name {
		case "index", "_extentx", "_extenty", "_version":
			// The designer walker owns array validation. VB6 also saves ActiveX
			// extent and version alongside ordinary instance properties.
			continue
		}
		value := property.Value.AsDesignerValue()
		if name == "bindings" && value.ValueKind == ast.DesignerResource {
			if err := emptyControlBindings(file, value); err != nil {
				designerUnsupported(file, item, "persisted property "+property.Name+" on "+control.file.ModuleName+": "+err.Error())
			}
			continue
		}
		if host[name] == "" && value.ValueKind == ast.DesignerResource {
			expression, err := formPropertyResource(file, value)
			if err != nil {
				designerUnsupported(file, item, "persisted property "+property.Name+" on "+control.file.ModuleName+": "+err.Error())
			} else {
				persisted = append(persisted, designerAssignment{vbQuote(property.Name), expression})
			}
			continue
		}
		literal := designerLiteral(value)
		if value.ValueKind == ast.DesignerResource && (name == "tooltiptext" || name == "tag") {
			text, err := formText(file, value)
			if err != nil {
				designerUnsupported(file, item, property.Name+" resource: "+err.Error())
				continue
			}
			literal = vbText(text)
		}
		if literal == "" && host[name] == "" && value.ValueKind == ast.DesignerNumber {
			number := strings.TrimSpace(value.Text)
			digits := number
			if len(number) > 0 && strings.ContainsRune("!#@", rune(number[len(number)-1])) {
				digits = number[:len(number)-1]
			}
			if _, err := strconv.ParseFloat(digits, 64); err == nil {
				literal = number
			}
		}
		if literal == "" {
			designerUnsupported(file, item, "persisted property "+property.Name+" on "+control.file.ModuleName)
			continue
		}
		if name == "align" {
			align = literal
		} else if member := host[name]; member != "" {
			properties = append(properties, designerAssignment{member, literal})
			if name == "enabled" && userControlDeclaresEnabled(control.file) {
				// An authored Enabled property can also read its saved value from the bag.
				persisted = append(persisted, designerAssignment{vbQuote(property.Name), literal})
			}
		} else {
			persisted = append(persisted, designerAssignment{vbQuote(property.Name), literal})
		}
	}
	if align != "" {
		properties = append(properties, designerAssignment{"Align", align})
	}
	return properties, persisted
}

func emptyControlBindings(file *ast.SourceFile, value *ast.DesignerValue) error {
	data, err := formResourceData(file, value)
	if err != nil {
		return err
	}
	// The unbound record has a fixed header and an empty data source and field.
	empty := [...]byte{0xc6, 0xfa, 0, 0, 0, 0, 0, 0, 1, 0, 0}
	if !bytes.HasPrefix(data, empty[:]) {
		return fmt.Errorf("unsupported data binding record")
	}
	return nil
}

func formPropertyResource(file *ast.SourceFile, value *ast.DesignerValue) (string, error) {
	data, err := formResourceRecord(file, value)
	if err != nil {
		return "", err
	}
	if stdPicture := [...]byte{0x04, 0x52, 0xe3, 0x0b, 0x91, 0x8f, 0xce, 0x11, 0x9d, 0xe3, 0, 0xaa, 0, 0x4b, 0xb8, 0x51}; bytes.HasPrefix(data, stdPicture[:]) {
		if len(data) < 24 || binary.LittleEndian.Uint32(data[16:]) != 0x746c ||
			uint64(binary.LittleEndian.Uint32(data[20:])) != uint64(len(data)-24) {
			return "", fmt.Errorf("invalid FRX StdPicture data")
		}
		return "VambasPropertyBag.VambasPicture(" + vbQuote(hex.EncodeToString(data)) + ")", nil
	}
	// VB6 stores PropertyBag.Contents as a persisted one-dimensional Byte array.
	const headerSize = 28
	var propertyBag = [16]byte{0x00, 0x74, 0xe8, 0xb1, 0xf9, 0x01, 0xd0, 0x11, 0xb3, 0xde, 0x00, 0xa0, 0xc9, 0x0f, 0x27, 0x31}
	if len(data) < headerSize || !bytes.Equal(data[:16], propertyBag[:]) {
		return "", fmt.Errorf("unsupported FRX property value")
	}
	if binary.LittleEndian.Uint16(data[16:]) != 17 || binary.LittleEndian.Uint16(data[18:]) != 1 ||
		binary.LittleEndian.Uint32(data[24:]) != 0 || uint64(binary.LittleEndian.Uint32(data[20:])) != uint64(len(data)-headerSize) {
		return "", fmt.Errorf("invalid FRX PropertyBag byte array")
	}
	return "VambasPropertyBag.VambasBytes(" + vbQuote(hex.EncodeToString(data[headerSize:])) + ")", nil
}

func userControlDesignerNumbers(root *ast.Node) map[string]int {
	numbers := map[string]int{"cangetfocus": -1, "hasdc": -1}
	for _, item := range root.AsDesignerBlock().Items.Nodes {
		if item.Kind != ast.KindDesignerProperty {
			continue
		}
		property := item.AsDesignerProperty()
		value := property.Value.AsDesignerValue()
		if number, err := strconv.Atoi(strings.TrimSpace(value.Text)); value.ValueKind == ast.DesignerNumber && err == nil {
			numbers[identifiers.Fold(property.Name)] = number
		}
	}
	return numbers
}

func userControlSurfaceAssignments(file *ast.SourceFile, root *ast.Node) []designerAssignment {
	var appearance, properties []designerAssignment
	for _, item := range root.AsDesignerBlock().Items.Nodes {
		if item.Kind == ast.KindDesignerPropertyGroup && identifiers.Equal(item.AsDesignerPropertyGroup().Name, "Font") {
			for _, assignment := range designerFontAssignments(file, item) {
				properties = append(properties, designerAssignment{"VambasHost." + assignment.Member, assignment.Value})
			}
			continue
		}
		if item.Kind != ast.KindDesignerProperty {
			continue
		}
		property := item.AsDesignerProperty()
		name := identifiers.Fold(property.Name)
		if name == "picture" || name == "palette" || name == "maskpicture" {
			picture, err := formPicture(file, property.Value.AsDesignerValue(), true, true)
			if err != nil {
				designerUnsupported(file, item, property.Name+" resource: "+err.Error())
			} else if picture != "" {
				member := "VambasHost.VambasPictureData"
				switch name {
				case "palette":
					member = "VambasHost.VambasPaletteData"
				case "maskpicture":
					member = "VambasHost.VambasMaskPictureData"
				}
				properties = append(properties, designerAssignment{member, vbQuote(picture)})
			}
			continue
		}
		member := map[string]string{
			"appearance": "VambasHost.Appearance", "oledropmode": "VambasHost.OLEDropMode",
			"accesskeys": "VambasHost.AccessKeys",
			"backcolor":  "VambasHost.BackColor", "forecolor": "VambasHost.ForeColor",
			"borderstyle": "surface.BorderStyle", "mousepointer": "VambasHost.MousePointer",
			"autoredraw": "VambasHost.AutoRedraw", "drawmode": "VambasHost.DrawMode",
			"drawstyle": "VambasHost.DrawStyle", "drawwidth": "VambasHost.DrawWidth",
			"fillcolor": "VambasHost.FillColor", "fillstyle": "VambasHost.FillStyle",
			"fonttransparent": "VambasHost.FontTransparent",
			"keypreview":      "VambasHost.KeyPreview", "hitbehavior": "VambasHost.HitBehavior",
			"palettemode": "VambasHost.PaletteMode", "backstyle": "VambasHost.BackStyle",
			"maskcolor": "VambasHost.MaskColor", "clipbehavior": "VambasHost.ClipBehavior",
		}[name]
		if member == "" {
			continue
		}
		value := property.Value.AsDesignerValue()
		literal := designerLiteral(value)
		kind := ast.DesignerNumber
		if name == "keypreview" {
			if boolean, ok := designerBoolean(value); ok {
				properties = append(properties, designerAssignment{member, boolean})
			} else {
				designerUnsupported(file, item, "UserControl property "+property.Name)
			}
			continue
		}
		if name == "accesskeys" {
			kind = ast.DesignerString
		}
		if value.ValueKind != kind || literal == "" {
			designerUnsupported(file, item, "UserControl property "+property.Name)
			continue
		}
		assignment := designerAssignment{member, literal}
		if name == "appearance" {
			// Changing Appearance sets the default ForeColor. Apply saved colors after it.
			appearance = append(appearance, assignment)
		} else {
			properties = append(properties, assignment)
		}
	}
	return append(appearance, properties...)
}

// VB6 exposes DataChanged when a hosted control declares a default binding.
func userControlDefaultBinding(file *ast.SourceFile) bool {
	const defaultBind = 0x20 // FUNCFLAG_FDEFAULTBIND
	for _, n := range file.FunctionDeclarations.Nodes {
		if n.Kind != ast.KindGetAccessor && n.Kind != ast.KindLetAccessor && n.Kind != ast.KindSetAccessor {
			continue
		}
		declaration := n.AsFunctionDeclaration()
		if declaration.Body == nil || declaration.Modifiers()&(ast.ModifierPrivate|ast.VisibiltiyFriend) != 0 {
			continue
		}
		for _, statement := range declaration.Body.AsBlock().Statements.Nodes {
			if statement.Kind != ast.KindAttributeStatement {
				continue
			}
			attribute := statement.AsAttributeStatement()
			if attribute.Name.Kind != ast.KindPropertyAccessExpression || len(attribute.Values.Nodes) != 1 {
				continue
			}
			name := attribute.Name.AsPropertyAccessExpression()
			value := attribute.Values.Nodes[0]
			if value.Kind != ast.KindStringLiteral || !identifiers.Equal(name.Name.AsIdentifier().Text, "VB_MemberFlags") ||
				name.Expression == nil || name.Expression.Kind != ast.KindIdentifier || !identifiers.Equal(name.Expression.AsIdentifier().Text, declaration.Name().AsIdentifier().Text) {
				continue
			}
			flags, err := strconv.ParseUint(value.AsStringLiteral().Text, 16, 16)
			if err == nil && flags&defaultBind != 0 {
				return true
			}
		}
	}
	return false
}

func userControlExclusiveValue(file *ast.SourceFile) bool {
	var getter, exclusiveSetter bool
	for _, node := range file.FunctionDeclarations.Nodes {
		if node.Kind != ast.KindGetAccessor && node.Kind != ast.KindLetAccessor {
			continue
		}
		decl := node.AsFunctionDeclaration()
		if !identifiers.Equal(decl.Name().AsIdentifier().Text, "Value") ||
			decl.Modifiers()&(ast.ModifierPrivate|ast.VisibiltiyFriend) != 0 {
			continue
		}
		if node.Kind == ast.KindGetAccessor {
			getter = len(decl.Parameters.Nodes) == 0
			continue
		}
		if len(decl.Parameters.Nodes) != 1 {
			continue
		}
		typ := decl.Parameters.Nodes[0].AsParameterDeclaration().Type
		if typ == nil || typ.Kind != ast.KindTypeReference || typ.AsTypeReference().IsArray {
			continue
		}
		name := typ.AsTypeReference().TypeName
		if name.Kind == ast.KindQualifiedName {
			name = name.AsQualifiedName().Right
		}
		if name.Kind == ast.KindIdentifier && identifiers.Equal(name.AsIdentifier().Text, "OLE_OPTEXCLUSIVE") {
			exclusiveSetter = true
		}
	}
	return getter && exclusiveSetter
}

func (p *Program) expandUserControls(
	options preprocessor.Options, controlProject bool,
	local map[string]*localUserControl, arrays map[string]controlArrayElement, formLibrary bool,
) {
	needed := false
	for _, file := range p.files {
		root := userControlDesignerRoot(file)
		if root == nil {
			continue
		}
		needed = true
		if file.DesignerEventNames == nil {
			file.DesignerEventNames = make(map[string]string)
		}
		file.DesignerEventNames[ast.SymbolNameKey("VambasSiteControl")] = "UserControl"
		members := make(map[string]bool)
		record := func(n *ast.Node, ident *ast.Node) {
			if ident == nil {
				return
			}
			name := identifiers.Fold(ident.AsIdentifier().Text)
			members[name] = true
			if strings.HasPrefix(name, "vambas") {
				designerUnsupported(file, n, "reserved user control member "+ident.AsIdentifier().Text)
			}
		}
		for _, n := range file.Statements.Nodes {
			if n.Kind == ast.KindVariableStatement {
				for _, d := range n.AsVariableStatement().DeclarationList.AsVariableDeclarationList().Declarations.Nodes {
					record(d, ast.DeclarationName(d))
				}
			} else {
				record(n, ast.DeclarationName(n))
			}
		}
		var children DesignerControls
		childGetters := make(map[string]bool)
		if control := local[identifiers.Fold(file.ModuleName)]; control != nil && control.contains(control, make(map[*localUserControl]bool)) {
			designerUnsupported(file, root, "UserControl "+file.ModuleName+" inside itself")
		} else {
			handlers := make(map[string]*ast.Node)
			for _, n := range file.FunctionDeclarations.Nodes {
				handlers[identifiers.Fold(n.AsFunctionDeclaration().Name().AsIdentifier().Text)] = n
			}
			children = p.designerControls(file, root, "surface", "usercontrol", handlers, local, arrays)
			children.validateHandlers(file)
			for _, child := range children.Controls {
				if !child.Getter {
					continue
				}
				name := identifiers.Fold(child.PublicName)
				childGetters[name] = true
				if members[name] {
					designerUnsupported(file, root, "duplicate UserControl member "+child.PublicName)
				}
			}
		}
		numbers := userControlDesignerNumbers(root)
		invisible := numbers["invisibleatruntime"] == -1
		data := struct {
			DesignerControls
			Hosted                          bool
			Initialize, Terminate, Hide     bool
			ImplicitControls                bool
			HasArrays                       bool
			Defaults                        []designerAssignment
			Container                       bool
			Read, Init, Resize, Show, Paint bool
			Write                           bool
			Alignable                       bool
			CanFocus, HasDC                 bool
			ImplicitDC, ImplicitWindow      bool
			Surface                         []designerAssignment
			DefaultBinding, DefaultCancel   bool
			ExclusiveValue                  bool
			Mnemonic                        bool
			ForwardFocus                    bool
			Unclipped, HitTest, Windowless  bool
			FocusEvents                     []string
			Invisible                       bool
		}{
			DesignerControls: children, Initialize: members["usercontrol_initialize"], Terminate: members["usercontrol_terminate"], Hide: members["usercontrol_hide"], ImplicitControls: !members["controls"],
			Defaults: localControlDefaults(root),
			Hosted:   file.HostedUserControl, Container: numbers["controlcontainer"] == -1,
			Read: members["usercontrol_readproperties"], Write: members["usercontrol_writeproperties"], Init: members["usercontrol_initproperties"], Resize: members["usercontrol_resize"],
			Show: members["usercontrol_show"], Paint: members["usercontrol_paint"],
			Alignable: numbers["alignable"] == -1,
			CanFocus:  numbers["cangetfocus"] != 0, HasDC: numbers["hasdc"] != 0,
			ImplicitDC: !members["hdc"], ImplicitWindow: !members["hwnd"],
			DefaultBinding: userControlDefaultBinding(file), DefaultCancel: numbers["defaultcancel"] == -1,
			ExclusiveValue: file.HostedUserControl && userControlExclusiveValue(file),
			Mnemonic:       file.HostedUserControl && members["iolecontrolvb_getcontrolinfo"] && members["iolecontrolvb_onmnemonic"],
			ForwardFocus:   numbers["forwardfocus"] == -1,
			HitTest:        members["usercontrol_hittest"] || numbers["windowless"] == -1,
			Windowless:     numbers["windowless"] == -1,
			Invisible:      invisible,
		}
		if control := local[identifiers.Fold(file.ModuleName)]; control != nil {
			data.HasArrays = control.hasArrays
		}
		if data.Hosted {
			clip, specified := numbers["clipcontrols"]
			data.Unclipped = specified && clip == 0
			data.Surface = userControlSurfaceAssignments(file, root)
			for _, name := range userControlFocusEvents {
				if !members[identifiers.Fold(name)] {
					data.FocusEvents = append(data.FocusEvents, name)
				}
			}
		}
		if data.Alignable || data.DefaultCancel {
			file.DesignerExtenderMembers = map[string]bool{
				"align": data.Alignable, "default": data.DefaultCancel, "cancel": data.DefaultCancel,
			}
		}
		var out strings.Builder
		host := struct {
			Available                   bool
			PropertyChanged             bool
			Cls, Point                  bool
			ScaleX, ScaleY              bool
			TextWidth, TextHeight, Font bool
			PaintPicture, Picture       bool
			Implicit                    []userControlMember
		}{
			Available:       file.HostedUserControl || controlProject,
			PropertyChanged: !members["propertychanged"],
			Cls:             !members["cls"], Point: !members["point"],
			ScaleX: !members["scalex"], ScaleY: !members["scaley"],
			TextWidth: !members["textwidth"], TextHeight: !members["textheight"], Font: !members["font"],
			PaintPicture: !members["paintpicture"], Picture: !members["picture"],
		}
		for _, member := range userControlImplicitMembers {
			if name := identifiers.Fold(member.Member); !members[name] && !childGetters[name] {
				host.Implicit = append(host.Implicit, member)
			}
		}
		if err := userControlTemplate.ExecuteTemplate(&out, "UserControlHost.vb.tmpl", host); err != nil {
			panic(err)
		}
		hostFlags := ast.NodeFlagsNone
		if !host.Available {
			hostFlags = ast.NodeFlagsDesignerDeclarationOnly
		}
		for _, member := range appendDesignerMembers(file, root, out.String(), options, hostFlags) {
			if member.Kind == ast.KindGetAccessor && identifiers.Equal(ast.DeclarationName(member).AsIdentifier().Text, "UserControl") {
				member.Flags |= ast.NodeFlagsUserControlSiteGetter
			}
		}
		out.Reset()
		if err := userControlTemplate.ExecuteTemplate(&out, "UserControl.vb.tmpl", data); err != nil {
			panic(err)
		}
		flags := ast.NodeFlagsNone
		if !file.HostedUserControl {
			flags = ast.NodeFlagsDesignerDeclarationOnly
		}
		for _, member := range appendDesignerMembers(file, root, out.String(), options, flags) {
			if member.Kind == ast.KindGetAccessor && childGetters[identifiers.Fold(ast.DeclarationName(member).AsIdentifier().Text)] {
				member.Flags |= ast.NodeFlagsDesignerChildGetter
			}
		}
	}
	if needed {
		p.addVBLibraryModule("UserControl.cls", ast.ModuleKindClass, options)
		p.addVBLibraryModule("ControlSites.bas", ast.ModuleKindStandard, options)
		if !formLibrary {
			p.addVBLibraryModule("ControlsCollection.cls", ast.ModuleKindClass, options)
			p.addVBLibraryModule("VambasControlGroup.cls", ast.ModuleKindClass, options)
			p.addVBLibraryModule("ElementHosts.bas", ast.ModuleKindStandard, options)
		}
		p.addVBLibraryModule("VambasOptionValue.cls", ast.ModuleKindClass, options)
		var ambient strings.Builder
		if err := ambientPropertiesTemplate.Execute(&ambient, p.oleFont); err != nil {
			panic(err)
		}
		p.addDesignerLibrarySource("VB", "AmbientProperties.cls", ast.ModuleKindClass, ambient.String(), options)
		p.addDesignerLibraryModule("VBRUN", "ParentControlsConstants.bas", ast.ModuleKindStandard, options)
	}
}
