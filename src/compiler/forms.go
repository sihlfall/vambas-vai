package compiler

import (
	"embed"
	"encoding/binary"
	"encoding/hex"
	"fmt"
	"maps"
	"os"
	"path/filepath"
	"slices"
	"sort"
	"strconv"
	"strings"
	"text/template"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/parser"
	"sihlfall.ch/vambas-vai/preprocessor"
	"sihlfall.ch/vambas-vai/scanner"
)

// The VB side of native forms is ordinary VB source in vb/: library modules
// compiled into every project with a native form, and a per-form template.
//
//go:embed vb/*.cls vb/*.bas vb/*.tmpl
var vbLibrary embed.FS

var nativeFormTemplate = template.Must(template.ParseFS(vbLibrary, "vb/NativeForm.vb.tmpl"))
var controlArrayTemplate = template.Must(template.ParseFS(vbLibrary, "vb/ControlArray.vb.tmpl"))

// Library modules of the "VB" reference library that native forms rely on.
var formLibrary = []struct {
	file string
	kind ast.ModuleKind
}{
	{"VambasFormHooks.cls", ast.ModuleKindClass},
	{"VambasFormSite.cls", ast.ModuleKindClass},
	{"VambasControlGroup.cls", ast.ModuleKindClass},
	{"ElementHosts.bas", ast.ModuleKindStandard},
	{"FormConstants.bas", ast.ModuleKindStandard},
	{"Form.cls", ast.ModuleKindClass},
	{"ControlsCollection.cls", ast.ModuleKindClass},
	{"FormsCollection.cls", ast.ModuleKindClass},
	{"FormGlobals.bas", ast.ModuleKindStandard},
}

// Expand the supported designer subset into ordinary checked class members.
// Keep the original designer tree/text and anchor generated syntax to its
// source ranges. The binder, checker and event registry then use their normal
// class/property/WithEvents/Implements paths; toolkit details remain in the C
// runtime.
func (p *Program) expandForms(options preprocessor.Options, local map[string]*localUserControl, arrays map[string]controlArrayElement) bool {
	needed := false
	for _, file := range p.files {
		if file.ModuleKind != ast.ModuleKindUserForm || len(file.ParseDiagnostics) != 0 {
			continue
		}
		for _, n := range file.Statements.Nodes {
			if n.Kind != ast.KindDesignerHeader || n.AsDesignerHeader().Root == nil {
				continue
			}
			root := n.AsDesignerHeader().Root
			typeName := root.AsDesignerBlock().TypeName
			mdi := identifiers.Equal(typeName, "VB.MDIForm") || identifiers.Equal(typeName, "MDIForm")
			if !mdi && !identifiers.Equal(typeName, "VB.Form") && !identifiers.Equal(typeName, "Form") {
				continue
			}
			file.NativeForm = true
			needed = true
			generated := p.formMembers(file, root, options.Profile.Language == preprocessor.VB6, mdi, local, arrays)
			appendDesignerMembers(file, root, generated, options, ast.NodeFlagsNone)
		}
	}
	return needed
}

// Each element type used in a form or UserControl has one group class.
func (p *Program) addControlArrays(options preprocessor.Options, arrays map[string]controlArrayElement) {
	for _, arrayType := range slices.Sorted(maps.Keys(arrays)) {
		element := arrays[arrayType]
		var source strings.Builder
		if err := controlArrayTemplate.Execute(&source, element); err != nil {
			panic(err)
		}
		group := p.addDesignerLibrarySource("VB", strings.TrimPrefix(arrayType, "VB.")+".cls", ast.ModuleKindClass, source.String(), options)
		group.DesignerControlArray = true
		if element.Control != nil {
			recordDesignerControl(group, "VambasElement", element.Control)
		}
	}
}

func appendDesignerMembers(file *ast.SourceFile, root *ast.Node, generated string, options preprocessor.Options, flags ast.NodeFlags) []*ast.Node {
	members := parser.ParseSourceFileWithOptions(generated, options).AsSourceFile()
	if len(members.ParseDiagnostics) != 0 {
		designerUnsupported(file, root, "designer declarations: "+members.ParseDiagnostics[0].Message)
		return nil
	}
	var anchor func(*ast.Node)
	anchor = func(node *ast.Node) {
		node.Loc = root.Loc
		node.Flags |= ast.NodeFlagsSynthesized | flags
		node.ForEachChild(func(child *ast.Node) bool { anchor(child); return false })
	}
	for _, member := range members.Statements.Nodes {
		anchor(member)
		file.Statements.Nodes = append(file.Statements.Nodes, member)
		if ast.IsProcedureDeclaration(member) {
			file.FunctionDeclarations.Nodes = append(file.FunctionDeclarations.Nodes, member)
		}
	}
	return members.Statements.Nodes
}

func (p *Program) addVBLibraryModule(name string, kind ast.ModuleKind, options preprocessor.Options) *ast.SourceFile {
	return p.addDesignerLibraryModule("VB", name, kind, options)
}

func (p *Program) addDesignerLibraryModule(library, name string, kind ast.ModuleKind, options preprocessor.Options) *ast.SourceFile {
	text, err := vbLibrary.ReadFile("vb/" + name)
	if err != nil {
		panic(err) // Embedded at build time.
	}
	return p.addDesignerLibrarySource(library, name, kind, string(text), options)
}

// In VB6, the fonts of forms and controls are those of stdole. Programs that refer
// to it can exchange them with their own StdFont objects.
func (p *Program) withOLEFont(source string) string {
	if p.oleFont == "" {
		return source
	}
	return strings.NewReplacer(
		"As VB.StdFont", "As "+p.oleFont, "= New VB.StdFont", "= VB.VambasNewOLEFont()",
		"VambasOLEFontClass", p.oleFont,
	).Replace(source)
}

func (p *Program) addDesignerLibrarySource(library, name string, kind ast.ModuleKind, text string, options preprocessor.Options) *ast.SourceFile {
	file := parser.ParseSourceFileWithOptions(p.withOLEFont(text), options).AsSourceFile()
	file.FileName = ".vambas/ui/" + name
	file.ModuleName = strings.TrimSuffix(filepath.Base(name), filepath.Ext(name))
	file.ModuleKind = kind
	file.ReferenceLibrary = library
	p.files = append(p.files, file)
	p.filesByName[fileKey(file.FileName)] = file
	return file
}

func designerUnsupported(file *ast.SourceFile, node *ast.Node, feature string) {
	file.DesignerDiagnostics = append(file.DesignerDiagnostics, ast.Diagnostic{File: file, Loc: node.Loc, Code: "unsupported-form", Message: "Native forms do not yet support " + feature})
}

func vbQuote(text string) string { return `"` + strings.ReplaceAll(text, `"`, `""`) + `"` }

// Data of vb/NativeForm.vb.tmpl. Names are validated identifiers; values are
// complete VB expressions.
type nativeFormData struct {
	DesignerControls
	Name                                                                                            string
	Form                                                                                            []designerAssignment
	Forwards                                                                                        []formForward
	VB6                                                                                             bool
	MDI                                                                                             bool
	ImplicitCount, ImplicitPoint, ImplicitDefault                                                   bool
	EventPrefix                                                                                     string
	Load, QueryUnload, Unload, Initialize, Terminate, Run, PumpEvents, Activate, Deactivate, Resize bool
	OLEDragOver, OLEDragDrop                                                                        bool
}

// The controls that one designer file declares, in designer order.
type DesignerControls struct {
	Controls         []nativeFormControl
	ControlArrays    []nativeControlArray
	HasLocalControls bool

	names, localNames map[string]bool // Folded control names.
	events            map[string]bool // Folded handler names.
	missing           map[string]bool // Likewise, for events that the runtime does not raise.
}

type nativeControlArray struct {
	Name  string
	Type  string
	Local bool // The elements are UserControls of the project.
}

// Data of vb/ControlArray.vb.tmpl.
type controlArrayElement struct {
	Type      string
	Reference string          // The class of the object that an index selects.
	Control   *ast.SourceFile // The authored UserControl, for a local element.
	Local     bool
	Menu      bool
	Container bool // Unload fails while the element contains controls.
	HasArrays bool // The element is a UserControl with arrays inside.
}

type nativeFormControl struct {
	Name       string
	PublicName string
	Parent     string
	Index      int
	Indexed    bool
	Getter     bool
	Type       string
	Local      bool
	HasArrays  bool // A UserControl with control arrays inside.
	Extent     bool // The file has the control's extent.
	WithEvents bool
	Properties []designerAssignment
	Persisted  []designerAssignment
	ArrayType  string
	Before     int // A larger index already registered, or -1 to append.
}

type designerAssignment struct{ Member, Value string }

// contents orders the assignments. Items depend on styles that can follow in the
// file, and a text or value on limits and items.
func (a designerAssignment) contents() int {
	switch a.Member {
	case "VambasLoadAppearance", "VambasLoadHasDC":
		return -1
	case "VambasLoadItems":
		return 1
	case "Text", "Value":
		return 2
	case "MaxLength":
		return 3 // It does not shorten the saved text.
	}
	return 0
}

func (a designerAssignment) ControlInitializer(target string, hosted bool) string {
	if hosted {
		target += ".VambasExtender"
	}
	if field, ok := (map[string]int{"Left": 0, "Top": 1, "Width": 2, "Height": 3})[a.Member]; ok {
		return fmt.Sprintf("%s.VambasLoadBound %d, %s", target, field, a.Value)
	}
	return fmt.Sprintf("%s.%s = %s", target, a.Member, a.Value)
}

func designerFontGroup(block *ast.Node) *ast.Node {
	for _, item := range block.AsDesignerBlock().Items.Nodes {
		if item.Kind == ast.KindDesignerPropertyGroup && identifiers.Equal(item.AsDesignerPropertyGroup().Name, "Font") {
			return item
		}
	}
	return nil
}

// The font of a form or UserControl. VB6 saves no font for a control that has
// the same one, even inside a container with another font.
func designerFont(file *ast.SourceFile, root *ast.Node) []designerAssignment {
	if group := designerFontGroup(root); group != nil {
		return designerFontAssignments(file, group)
	}
	return nil
}

func designerFontAssignments(file *ast.SourceFile, group *ast.Node) []designerAssignment {
	members := map[string]string{
		"name": "Name", "size": "Size", "weight": "Weight", "charset": "Charset",
		"italic": "Italic", "underline": "Underline", "strikethrough": "Strikethrough",
	}
	var out []designerAssignment
	for _, item := range group.AsDesignerPropertyGroup().Items.Nodes {
		if item.Kind != ast.KindDesignerProperty {
			designerUnsupported(file, item, "nested font properties")
			continue
		}
		property := item.AsDesignerProperty()
		member := members[identifiers.Fold(property.Name)]
		value := property.Value.AsDesignerValue()
		literal := ""
		switch {
		case member == "Name" && value.ValueKind == ast.DesignerString && !strings.ContainsAny(value.Strings[0], "\r\n"):
			literal = vbQuote(value.Strings[0])
		case member == "Size" && value.ValueKind == ast.DesignerNumber:
			number := strings.TrimSpace(value.Text)
			if _, err := strconv.ParseFloat(number, 64); err == nil && strings.Trim(number, "+-0123456789.") == "" {
				literal = number + "@"
			}
		case member != "" && member != "Name" && value.ValueKind == ast.DesignerNumber:
			if number, err := strconv.ParseInt(strings.TrimSpace(value.Text), 10, 16); err == nil {
				literal = strconv.FormatInt(number, 10)
			}
		}
		if literal == "" {
			designerUnsupported(file, item, "font property "+property.Name)
			continue
		}
		out = append(out, designerAssignment{"Font." + member, literal})
	}
	return out
}

// VB6 loads forms hidden regardless of the value saved in the designer.
var formDesignerBooleans = map[string]string{
	"visible": "", "showintaskbar": "VambasLoadShowInTaskbar",
	"moveable": "VambasLoadMoveable", "controlbox": "VambasLoadControlBox",
	"clipcontrols":   "ClipControls",
	"negotiatemenus": "", // Only used during in-place activation of embedded OLE documents.
}

func designerBoolean(value *ast.DesignerValue) (string, bool) {
	literal := designerLiteral(value)
	switch identifiers.Fold(literal) {
	case "-1", "true":
		return "True", true
	case "0", "false":
		return "False", true
	default:
		return "", false
	}
}

// Only project values with a defined runtime representation. Resource bags and
// unknown visual properties must never disappear silently during compilation.
// The caller handles the Index property of an element.
func designerAssignments(file *ast.SourceFile, block *ast.Node, form, element bool) []designerAssignment {
	var out []designerAssignment
	var imagePicture string
	var items, itemNumbers []string
	kind := strings.TrimPrefix(identifiers.Fold(block.AsDesignerBlock().TypeName), "vb.")
	properties := make(map[string]string)
	for _, item := range block.AsDesignerBlock().Items.Nodes {
		if item.Kind == ast.KindDesignerProperty {
			properties[identifiers.Fold(item.AsDesignerProperty().Name)] = strings.TrimSpace(item.AsDesignerProperty().Value.AsDesignerValue().Text)
		}
	}
	for _, item := range block.AsDesignerBlock().Items.Nodes {
		if item.Kind == ast.KindDesignerBlock {
			continue
		}
		if item.Kind == ast.KindDesignerPropertyGroup && (form || standardControls[kind].font) && identifiers.Equal(item.AsDesignerPropertyGroup().Name, "Font") {
			out = append(out, designerFontAssignments(file, item)...)
			continue
		}
		if item.Kind != ast.KindDesignerProperty {
			designerUnsupported(file, item, "designer property groups")
			continue
		}
		property := item.AsDesignerProperty()
		name := identifiers.Fold(property.Name)
		if element && name == "index" {
			continue
		}
		supported := standardControls[kind].properties
		if name == "picture" && (form || kind == "image" || kind == "picturebox") {
			value, err := formPicture(file, property.Value.AsDesignerValue(), true, true)
			if err != nil {
				designerUnsupported(file, item, "Picture resource: "+err.Error())
			} else if value != "" {
				imagePicture = vbQuote(value)
			}
			continue
		}
		if kind == "picturebox" {
			if strings.HasPrefix(name, "scale") && name != "scalemode" {
				continue // Part of a custom scale, below. VB6 ignores it with another ScaleMode.
			}
		}
		if (kind == "listbox" || kind == "combobox") && (name == "list" || name == "itemdata") {
			values, err := formItems(file, property.Value.AsDesignerValue())
			if err != nil {
				designerUnsupported(file, item, property.Name+" resource: "+err.Error())
			} else if name == "list" {
				items = values
			} else {
				itemNumbers = values
			}
			continue
		}
		if kind == "timer" {
			if name == "left" || name == "top" {
				continue // The position of the icon in the designer.
			}
		}
		if form {
			if member, ok := formDesignerBooleans[name]; ok {
				value, valid := designerBoolean(property.Value.AsDesignerValue())
				if !valid {
					designerUnsupported(file, item, "value of property "+property.Name)
				} else if member != "" {
					out = append(out, designerAssignment{member, value})
				}
				continue
			}
			supported = map[string]string{"caption": "Caption", "clientwidth": "ClientWidth", "clientheight": "ClientHeight", "clientleft": "Left", "clienttop": "Top", "scalemode": "ScaleMode", "autoredraw": "AutoRedraw", "borderstyle": "BorderStyle", "keypreview": "KeyPreview", "maxbutton": "MaxButton", "minbutton": "MinButton", "startupposition": "StartUpPosition"}
			supported["backcolor"], supported["enabled"] = "BackColor", "Enabled"
			supported["appearance"], supported["hasdc"] = "VambasLoadAppearance", "VambasLoadHasDC"
			for _, name := range strings.Fields("DrawMode DrawStyle DrawWidth FillColor FillStyle FontTransparent ForeColor MousePointer OLEDropMode") {
				supported[identifiers.Fold(name)] = name
			}
			// LinkTopic has no native execution effect.
			if name == "linktopic" {
				continue
			}
			if name == "icon" || name == "mouseicon" {
				value, err := formPicture(file, property.Value.AsDesignerValue(), name == "mouseicon", false)
				if err != nil {
					designerUnsupported(file, item, property.Name+" resource: "+err.Error())
				} else if value != "" {
					member := "IconData"
					if name == "mouseicon" {
						member = "MouseIconData"
					}
					out = append(out, designerAssignment{member, vbQuote(value)})
				}
				continue
			}
			if strings.HasPrefix(name, "scale") && name != "scalemode" {
				continue
			}
			if (name == "clientleft" || name == "clienttop") && properties["startupposition"] == "3" {
				continue
			}
		}
		member := supported[name]
		if member == "" {
			designerUnsupported(file, item, "property "+property.Name)
			continue
		}
		value := property.Value.AsDesignerValue()
		literal := designerLiteral(value)
		if value.ValueKind == ast.DesignerResource && designerTexts[name] {
			text, err := formText(file, value)
			if err != nil {
				designerUnsupported(file, item, property.Name+" resource: "+err.Error())
				continue
			}
			literal = vbText(text)
		}
		if literal == "" && value.ValueKind == ast.DesignerNumber {
			designerUnsupported(file, item, "nonintegral property "+property.Name)
			continue
		}
		if literal == "" {
			designerUnsupported(file, item, "value of property "+property.Name)
			continue
		}
		if strings.HasPrefix(member, "?") {
			if literal != `""` {
				designerUnsupported(file, item, "value of property "+property.Name)
			}
			continue
		}
		out = append(out, designerAssignment{member, literal})
	}
	if len(items) > 0 {
		list, err := itemList(items, itemNumbers)
		if err != nil {
			designerUnsupported(file, block, "ItemData resource: "+err.Error())
		}
		out = append(out, designerAssignment{"VambasLoadItems", vbText(list)})
	}
	sort.SliceStable(out, func(i, j int) bool { return out[i].contents() < out[j].contents() })
	if form || kind == "picturebox" {
		out = append(out, customScale(file, block, properties)...)
	}
	if imagePicture != "" {
		// Applying the picture can change the size of an unstretched Image.
		// The saved Stretch and dimensions must already be in place.
		member := "PictureData"
		if kind == "picturebox" {
			member = "VambasPictureData"
		}
		out = append(out, designerAssignment{member, imagePicture})
	}
	return out
}

// customScale sets a scale with ScaleMode 0. The size of the inside is known by
// then. Loading leaves the current position at 0, 0 in the new coordinates.
func customScale(file *ast.SourceFile, block *ast.Node, properties map[string]string) []designerAssignment {
	if properties["scalemode"] != "0" {
		return nil
	}
	var out []designerAssignment
	for _, name := range []string{"ScaleWidth", "ScaleHeight", "ScaleLeft", "ScaleTop"} {
		text, saved := properties[identifiers.Fold(name)]
		if !saved {
			continue
		}
		value, err := strconv.ParseFloat(text, 32)
		if err != nil {
			designerUnsupported(file, block, "value of property "+name)
			continue
		}
		out = append(out, designerAssignment{name, strconv.FormatFloat(value, 'E', -1, 32) + "!"})
	}
	return append(out, designerAssignment{"CurrentX", "0"}, designerAssignment{"CurrentY", "0"})
}

// The properties whose text can be in the FRX file.
var designerTexts = map[string]bool{"text": true, "caption": true, "tooltiptext": true, "tag": true}

func designerLiteral(value *ast.DesignerValue) string {
	switch value.ValueKind {
	case ast.DesignerString:
		if !strings.ContainsAny(value.Strings[0], "\r\n") {
			return vbQuote(value.Strings[0])
		}
	case ast.DesignerNumber:
		// Retain VB integer spellings without reinterpreting locale floats.
		literal := strings.TrimSpace(value.Text)
		hex := strings.HasPrefix(strings.ToUpper(literal), "&H")
		if (hex || !strings.ContainsAny(literal, ".,eE!#@")) &&
			strings.Trim(literal, "+-&0123456789ABCDEFHOabcdefho") == "" {
			return literal
		}
	case ast.DesignerText:
		if identifiers.Equal(value.Text, "True") || identifiers.Equal(value.Text, "False") {
			return value.Text
		}
	}
	return ""
}

// Public members of every native form (vb/NativeForm.vb.tmpl). Run and
// PumpEvents are omitted when a control or procedure claims the name.
var nativeFormMembers = map[string]bool{"name": true, "controls": true, "activecontrol": true, "hwnd": true, "hdc": true, "scalemode": true, "scalewidth": true, "scaleheight": true, "scaley": true, "refresh": true, "autoredraw": true, "appearance": true, "hasdc": true, "borderstyle": true, "show": true, "hide": true, "visible": true, "enabled": true, "caption": true, "left": true, "top": true, "width": true, "height": true, "move": true, "clientwidth": true, "clientheight": true, "icon": true, "minbutton": true, "windowstate": true, "keypreview": true,
	"showintaskbar": true, "moveable": true, "controlbox": true, "clipcontrols": true, "negotiatemenus": true,
	"backcolor": true, "forecolor": true, "scalex": true, "scaleleft": true, "scaletop": true, "currentx": true, "currenty": true,
	"drawwidth": true, "drawstyle": true, "drawmode": true, "fillstyle": true, "fillcolor": true, "point": true, "cls": true,
	"font": true, "fontname": true, "fontsize": true, "fontbold": true, "fontitalic": true, "fontunderline": true, "fontstrikethru": true, "fonttransparent": true,
	"textwidth": true, "textheight": true, "paintpicture": true, "picture": true, "image": true, "mousepointer": true, "mouseicon": true}

// Returns why a designer control name cannot become a form member, or "".
// The name is inserted into generated source, so it must scan as exactly one
// plain identifier: keywords, type hints and other syntax are rejected.
func invalidControlName(name string) string {
	if name == "" || len(name) > 40 {
		return "control names of more than 40 characters"
	}
	if !validControlIdentifier(name) {
		return "invalid or reserved control name " + name
	}
	folded := identifiers.Fold(name)
	if strings.HasPrefix(folded, "vambas") || nativeFormMembers[folded] {
		return "control name " + name + " (reserved form member)"
	}
	return ""
}

func validDesignerIdentifier(name string) bool {
	return designerIdentifierKind(name) == ast.KindIdentifier
}

// A control can also have the name of a keyword that VB6 does not reserve, such
// as the Text of Option Compare Text.
func validControlIdentifier(name string) bool {
	switch designerIdentifierKind(name) {
	case ast.KindIdentifier, ast.KindACCESS, ast.KindALIAS, ast.KindAPPEND, ast.KindBEGIN, ast.KindBEGINPROPERTY,
		ast.KindBINARY, ast.KindCLASS, ast.KindDATABASE, ast.KindERROR, ast.KindLIB, ast.KindMID, ast.KindOBJECT,
		ast.KindOUTPUT, ast.KindPROPERTY, ast.KindPTRSAFE, ast.KindRANDOM, ast.KindRANDOMIZE, ast.KindREAD,
		ast.KindRESET, ast.KindSEEK, ast.KindSTEP, ast.KindTEXT, ast.KindVERSION:
		return true
	}
	return false
}

// Returns the token that makes up the whole name, or KindUnknown.
func designerIdentifierKind(name string) ast.Kind {
	for i, ch := range name {
		if !(i == 0 && identifiers.IsStart(ch) || i > 0 && identifiers.IsContinue(ch)) {
			return ast.KindUnknown
		}
	}
	s := scanner.ScannerState{Input: name}
	kind := s.Scan(scanner.ScanFlagNone)
	if s.TokenEnd() != len(name) {
		return ast.KindUnknown
	}
	return kind
}

// designerControls reads the controls below a designer root. The module that
// declares a control owns its name and events; parent is the expression for its
// immediate container. The caller decides when the controls are created.
func (p *Program) designerControls(
	file *ast.SourceFile, root *ast.Node, parent, parentKind string, handlers map[string]*ast.Node,
	local map[string]*localUserControl, arrays map[string]controlArrayElement,
) DesignerControls {
	children := DesignerControls{
		names: make(map[string]bool), localNames: make(map[string]bool),
		events: make(map[string]bool), missing: make(map[string]bool),
	}
	inherited := designerFont(file, root)
	groups := make(map[string][]int)
	var walk func(*ast.Node, string, string)
	walk = func(block *ast.Node, parent, parentKind string) {
		for _, item := range block.AsDesignerBlock().Items.Nodes {
			if item.Kind != ast.KindDesignerBlock {
				continue
			}
			control := item.AsDesignerBlock()
			kind := strings.TrimPrefix(identifiers.Fold(control.TypeName), "vb.")
			standard := standardControls[kind]
			localType := p.resolveUserControl(control.TypeName, local)
			folded := identifiers.Fold(control.Name)
			children.names[folded] = true
			if parentKind == "menu" && kind != "menu" {
				designerUnsupported(file, item, "non-menu children of menus")
				continue
			}
			if (standardControls[parentKind].container || parentKind == "usercontrol") && kind == "menu" {
				designerUnsupported(file, item, "menus inside a control container")
				continue
			}
			if localType == nil && standard.Type == "" {
				designerUnsupported(file, item, "control "+control.TypeName)
				continue
			}
			if reason := invalidControlName(control.Name); reason != "" {
				designerUnsupported(file, item, reason)
				continue
			}
			generated := nativeFormControl{Name: control.Name, PublicName: control.Name, Parent: parent, Before: -1, Type: "VB." + standard.Type, WithEvents: standard.events != ""}
			if localType != nil {
				generated.Type = localType.file.ModuleName
				generated.Local = true
				generated.HasArrays = localType.hasArrays
				generated.WithEvents = len(localType.events) > 0
				for _, event := range localType.events {
					children.events[folded+"_"+event] = true
				}
			}
			for _, prop := range control.Items.Nodes {
				if prop.Kind == ast.KindDesignerProperty && identifiers.Equal(prop.AsDesignerProperty().Name, "Index") {
					value, err := strconv.Atoi(strings.TrimSpace(prop.AsDesignerProperty().Value.AsDesignerValue().Text))
					if err != nil || value < 0 || value > 32767 {
						designerUnsupported(file, prop, "control array index")
						continue
					}
					generated.Indexed = true
					if generated.Local {
						generated.ArrayType = localType.arrayType
					} else {
						generated.ArrayType = generated.Type + "Array"
					}
					generated.Index = value
					generated.Name = "VambasArray" + strconv.Itoa(len(children.Controls))
				}
			}
			group := groups[folded]
			if len(group) > 0 && (!generated.Indexed || !children.Controls[group[0]].Indexed || children.Controls[group[0]].Type != generated.Type) {
				designerUnsupported(file, item, "control arrays require distinct indices and matching control types")
				continue
			}
			duplicate := false
			for _, i := range group {
				if children.Controls[i].Index == generated.Index {
					duplicate = true
				}
			}
			if duplicate {
				designerUnsupported(file, item, "duplicate control array index")
				continue
			}
			if len(group) > 0 {
				generated.PublicName = children.Controls[group[0]].PublicName
			}
			generated.Getter = len(group) == 0
			if generated.Indexed {
				element := controlArrayElement{Type: generated.Type, Reference: generated.Type, Local: generated.Local, Menu: kind == "menu", Container: standard.container || localType != nil && localType.container, HasArrays: generated.HasArrays}
				if generated.Local {
					element.Reference = "VB.VBControlExtender"
					element.Control = localType.file
				}
				arrays[generated.ArrayType] = element
				for _, slot := range group {
					index := children.Controls[slot].Index
					if index > generated.Index && (generated.Before < 0 || index < generated.Before) {
						generated.Before = index
					}
				}
				if generated.Getter {
					children.ControlArrays = append(children.ControlArrays, nativeControlArray{Name: generated.PublicName, Type: generated.ArrayType, Local: generated.Local})
				}
			}
			if generated.Local {
				localType.file.HostedUserControl = true
				children.HasLocalControls = true
				children.localNames[folded] = true
				generated.Properties, generated.Persisted = localControlAssignments(file, item, localType)
				_, generated.Extent = userControlDesignerNumbers(item)["_extentx"]
				if !generated.Indexed {
					recordDesignerControl(file, generated.PublicName, localType.file)
				}
			} else {
				generated.Properties = designerAssignments(file, item, false, true)
				if standard.font && designerFontGroup(item) == nil {
					generated.Properties = append(slices.Clone(inherited), generated.Properties...)
				}
			}
			for _, event := range strings.Fields(identifiers.Fold(standard.events)) {
				children.events[folded+"_"+event] = true
			}
			missing := standard.missing
			if generated.Local {
				missing = dragEvents + "Validate"
			}
			for _, event := range strings.Fields(identifiers.Fold(missing)) {
				children.missing[folded+"_"+event] = true
			}
			if file.DesignerEventNames == nil {
				file.DesignerEventNames = make(map[string]string)
			}
			field := ast.SymbolNameKey("VambasControl" + generated.Name)
			file.DesignerEventNames[field] = generated.PublicName
			// The events of an array element carry an index, which can also be
			// that of an element added by Load.
			if generated.Indexed {
				if file.DesignerEventIndices == nil {
					file.DesignerEventIndices = make(map[string]int16)
				}
				file.DesignerEventIndices[field] = int16(generated.Index)
			}
			groups[folded] = append(group, len(children.Controls))
			children.Controls = append(children.Controls, generated)
			if localType != nil && localType.container {
				walk(item, "VambasControl"+generated.Name+".VambasSurface", "usercontrol")
			} else if !generated.Local && (kind == "menu" || standard.container) {
				walk(item, "VambasControl"+generated.Name, kind)
			} else {
				for _, child := range control.Items.Nodes {
					if child.Kind == ast.KindDesignerBlock {
						designerUnsupported(file, child, "nested controls")
					}
				}
			}
		}
	}
	walk(root, parent, parentKind)
	return children
}

func recordDesignerControl(file *ast.SourceFile, name string, control *ast.SourceFile) {
	if file.DesignerControlTypes == nil {
		file.DesignerControlTypes = make(map[string]*ast.SourceFile)
	}
	file.DesignerControlTypes[ast.SymbolNameKey(name)] = control
}

// A handler for an event that the runtime does not raise must not disappear.
// A name with an unknown event is that of an ordinary procedure, as in VB6.
func (c *DesignerControls) validateHandlers(file *ast.SourceFile) {
	for _, n := range file.FunctionDeclarations.Nodes {
		name := n.AsFunctionDeclaration().Name().AsIdentifier().Text
		folded := identifiers.Fold(name)
		if c.missing[folded] && !c.events[folded] {
			designerUnsupported(file, n, "control event "+name)
		}
	}
}

// formForward is a form event that the native form raises like a control.
type formForward struct {
	Name, Parameters, Arguments string
}

const (
	formMouse     = "Button As Integer, Shift As Integer, X As Single, Y As Single"
	formMouseArgs = " Button, Shift, X, Y"
)

var formForwards = []formForward{
	{Name: "Click"},
	{Name: "DblClick"},
	{Name: "Paint"},
	{Name: "GotFocus"},
	{Name: "LostFocus"},
	{"MouseDown", formMouse, formMouseArgs},
	{"MouseMove", formMouse, formMouseArgs},
	{"MouseUp", formMouse, formMouseArgs},
	{"KeyDown", "KeyCode As Integer, Shift As Integer", " KeyCode, Shift"},
	{"KeyPress", "KeyAscii As Integer", " KeyAscii"},
	{"KeyUp", "KeyCode As Integer, Shift As Integer", " KeyCode, Shift"},
}

// formEvents are the form handlers that the runtime calls, by folded event name.
var formEvents = func() map[string]bool {
	events := make(map[string]bool)
	for _, name := range strings.Fields("activate deactivate load unload queryunload initialize terminate resize oledragover oledragdrop") {
		events[name] = true
	}
	for _, forward := range formForwards {
		events[identifiers.Fold(forward.Name)] = true
	}
	return events
}()

func (p *Program) formMembers(file *ast.SourceFile, root *ast.Node, vb6, mdi bool, local map[string]*localUserControl, arrays map[string]controlArrayElement) string {
	handlers := map[string]*ast.Node{}
	for _, n := range file.FunctionDeclarations.Nodes {
		handlers[identifiers.Fold(n.AsFunctionDeclaration().Name().AsIdentifier().Text)] = n
	}
	eventPrefix := "Form_"
	if mdi {
		eventPrefix = "MDIForm_"
	}
	prefix := identifiers.Fold(eventPrefix)
	data := nativeFormData{Name: vbQuote(root.AsDesignerBlock().Name), Form: designerAssignments(file, root, true, false), VB6: vb6, MDI: mdi, EventPrefix: eventPrefix}
	children := p.designerControls(file, root, "native", "form", handlers, local, arrays)
	data.DesignerControls = children
	declared := declaredNames(file)
	data.ImplicitCount = !mdi && !children.names["count"] && !declared["count"]
	data.ImplicitPoint = !declared["point"] // A form often has its own type of this name.
	data.ImplicitDefault = !hasDefaultMember(file)
	for _, n := range file.FunctionDeclarations.Nodes {
		name := identifiers.Fold(n.AsFunctionDeclaration().Name().AsIdentifier().Text)
		if strings.HasPrefix(name, "vambas") || name == "class_terminate" {
			designerUnsupported(file, n, "reserved form member "+n.AsFunctionDeclaration().Name().AsIdentifier().Text)
		}
		if event, ok := strings.CutPrefix(name, prefix); ok && !formEvents[event] {
			designerUnsupported(file, n, "form event "+n.AsFunctionDeclaration().Name().AsIdentifier().Text)
		}
	}
	children.validateHandlers(file)
	for _, forward := range formForwards {
		handler := handlers[identifiers.Fold(eventPrefix+forward.Name)]
		if handler == nil {
			continue
		}
		if strings.HasPrefix(forward.Name, "Mouse") {
			validateFormMouse(file, handler)
		} else {
			validateFormHandler(file, handler, strings.Count(forward.Parameters, "Integer"))
		}
		data.Forwards = append(data.Forwards, forward)
	}
	if handler := handlers[prefix+"oledragover"]; handler != nil {
		validateFormOLEDrop(file, handler, true)
		data.OLEDragOver = true
	}
	if handler := handlers[prefix+"oledragdrop"]; handler != nil {
		validateFormOLEDrop(file, handler, false)
		data.OLEDragDrop = true
	}
	for _, entry := range []struct {
		name   string
		count  int
		target *bool
	}{
		{"activate", 0, &data.Activate}, {"deactivate", 0, &data.Deactivate},
		{"load", 0, &data.Load}, {"unload", 1, &data.Unload},
		{"queryunload", 2, &data.QueryUnload},
		{"initialize", 0, &data.Initialize}, {"terminate", 0, &data.Terminate},
		{"resize", 0, &data.Resize},
	} {
		if n := handlers[prefix+entry.name]; n != nil {
			validateFormHandler(file, n, entry.count)
			*entry.target = true
		}
	}
	// These are runtime extensions, so ordinary VB6 procedures take precedence.
	data.Run = handlers["run"] == nil && !children.names["run"]
	data.PumpEvents = handlers["pumpevents"] == nil && !children.names["pumpevents"]
	var out strings.Builder
	if err := nativeFormTemplate.Execute(&out, data); err != nil {
		panic(err) // The template and its data are fixed by the compiler.
	}
	return p.withOLEFont(out.String())
}

// hasDefaultMember reports whether a member of file has the attribute
// VB_UserMemId = 0 or, for a variable, VB_VarUserMemId = 0.
func hasDefaultMember(file *ast.SourceFile) bool {
	found := false
	var visit func(n *ast.Node) bool
	visit = func(n *ast.Node) bool {
		if n.Kind != ast.KindAttributeStatement {
			n.ForEachChild(visit)
			return found
		}
		a := n.AsAttributeStatement()
		if a.Name.Kind != ast.KindPropertyAccessExpression || a.Values == nil || len(a.Values.Nodes) != 1 {
			return false
		}
		name, value := a.Name.AsPropertyAccessExpression().Name.AsIdentifier().Text, a.Values.Nodes[0]
		found = (identifiers.Equal(name, "VB_UserMemId") || identifiers.Equal(name, "VB_VarUserMemId")) &&
			value.Kind == ast.KindNumericLiteral && value.AsNumericLiteral().Text == "0"
		return found
	}
	file.AsNode().ForEachChild(visit)
	return found
}

func validateFormHandler(file *ast.SourceFile, n *ast.Node, count int) {
	d := n.AsFunctionDeclaration()
	valid := n.Kind == ast.KindSubDeclaration && d.Modifiers()&ast.ModifierPrivate != 0 && len(d.Parameters.Nodes) == count
	for _, parameter := range d.Parameters.Nodes {
		p := parameter.AsParameterDeclaration()
		valid = valid && p.Modifiers&ast.ParameterByVal == 0 && p.Modifiers&(ast.ParameterOptional|ast.ParameterParamArray) == 0 && p.Type != nil && p.Type.AsTypeReference().TypeName.Kind == ast.KindINTEGER
	}
	if !valid {
		designerUnsupported(file, n, "handler signature "+d.Name().AsIdentifier().Text+" (expected Private Sub with "+strconv.Itoa(count)+" ByRef Integer parameters)")
	}
}

func validateFormMouse(file *ast.SourceFile, n *ast.Node) {
	d := n.AsFunctionDeclaration()
	valid := n.Kind == ast.KindSubDeclaration && d.Modifiers()&ast.ModifierPrivate != 0 && len(d.Parameters.Nodes) == 4
	for i, parameter := range d.Parameters.Nodes {
		p := parameter.AsParameterDeclaration()
		kind := ast.KindINTEGER
		if i >= 2 {
			kind = ast.KindSINGLE
		}
		valid = valid && p.Modifiers&(ast.ParameterByVal|ast.ParameterOptional|ast.ParameterParamArray) == 0 && p.Type != nil && p.Type.AsTypeReference().TypeName.Kind == kind
	}
	if !valid {
		designerUnsupported(file, n, "handler signature "+d.Name().AsIdentifier().Text)
	}
}

func validateFormOLEDrop(file *ast.SourceFile, n *ast.Node, over bool) {
	d := n.AsFunctionDeclaration()
	kinds := []ast.Kind{ast.KindIdentifier, ast.KindLONG, ast.KindINTEGER, ast.KindINTEGER, ast.KindSINGLE, ast.KindSINGLE}
	if over {
		kinds = append(kinds, ast.KindINTEGER)
	}
	valid := n.Kind == ast.KindSubDeclaration && d.Modifiers()&ast.ModifierPrivate != 0 && len(d.Parameters.Nodes) == len(kinds)
	if valid {
		for i, parameter := range d.Parameters.Nodes {
			p := parameter.AsParameterDeclaration()
			if p.Modifiers&(ast.ParameterByVal|ast.ParameterOptional|ast.ParameterParamArray) != 0 || p.Type == nil {
				valid = false
				break
			}
			name := p.Type.AsTypeReference().TypeName
			if i == 0 {
				kind := nativeTypeName(name)
				valid = kind == "dataobject" || kind == "vb.dataobject"
			} else {
				valid = name.Kind == kinds[i]
			}
			if !valid {
				break
			}
		}
	}
	if !valid {
		designerUnsupported(file, n, "handler signature "+d.Name().AsIdentifier().Text)
	}
}

func formResourceData(file *ast.SourceFile, value *ast.DesignerValue) ([]byte, error) {
	if value.ValueKind != ast.DesignerResource || len(value.Strings) != 1 {
		return nil, fmt.Errorf("expected FRX resource")
	}
	offset, err := strconv.ParseUint(value.ResourceOffset, 16, 32)
	if err != nil {
		return nil, err
	}
	path := filepath.Join(filepath.Dir(file.FileName), value.Strings[0])
	data, err := os.ReadFile(path)
	if os.IsNotExist(err) {
		// VB6 projects can persist a spelling different from the filename.
		entries, _ := os.ReadDir(filepath.Dir(path))
		match := ""
		for _, entry := range entries {
			if !entry.IsDir() && strings.EqualFold(entry.Name(), filepath.Base(path)) {
				if match != "" {
					return nil, fmt.Errorf("ambiguous resource filename %q", value.Strings[0])
				}
				match = entry.Name()
			}
		}
		if match != "" {
			data, err = os.ReadFile(filepath.Join(filepath.Dir(path), match))
		}
	}
	if err != nil {
		return nil, err
	}
	if offset > uint64(len(data)) {
		return nil, fmt.Errorf("truncated record")
	}
	return data[offset:], nil
}

func formResourceRecord(file *ast.SourceFile, value *ast.DesignerValue) ([]byte, error) {
	if value.Indirect {
		return nil, fmt.Errorf("expected direct FRX resource")
	}
	data, err := formResourceData(file, value)
	if err != nil {
		return nil, err
	}
	if len(data) < 4 {
		return nil, fmt.Errorf("truncated record")
	}
	size := uint64(binary.LittleEndian.Uint32(data))
	if size > uint64(len(data))-4 {
		return nil, fmt.Errorf("truncated record payload")
	}
	return data[4 : 4+size], nil
}

// The standard eight-byte StdPicture header precedes the picture stream. The
// result is empty if none follows: a form whose icon was removed is saved so.
func formPicture(file *ast.SourceFile, value *ast.DesignerValue, allowCursor, allowOtherFormats bool) (string, error) {
	data, err := formResourceRecord(file, value)
	if err != nil {
		return "", err
	}
	if len(data) < 8 || binary.LittleEndian.Uint32(data) != 0x746c {
		return "", fmt.Errorf("invalid picture record")
	}
	if uint64(binary.LittleEndian.Uint32(data[4:])) != uint64(len(data))-8 {
		return "", fmt.Errorf("invalid picture length")
	}
	picture := data[8:]
	if len(picture) == 0 {
		return "", nil
	}
	if allowOtherFormats {
		// The runtime reads these. See runtime/layer_04/ui_picture.c.
		for _, start := range []string{"BM", "GIF8", "\xff\xd8"} {
			if strings.HasPrefix(string(picture), start) {
				return hex.EncodeToString(picture), nil
			}
		}
		// A VB6 designer picture stores the placeable WMF or EMF file in
		// the StdPicture record.
		const placeableWMFHeader = 22
		const emfHeader = 88
		const emfSignatureOffset = 40
		if (len(picture) >= placeableWMFHeader && binary.LittleEndian.Uint32(picture) == 0x9ac6cdd7) ||
			(len(picture) >= emfHeader && binary.LittleEndian.Uint32(picture) == 1 &&
				binary.LittleEndian.Uint32(picture[emfSignatureOffset:]) == 0x464d4520) {
			return hex.EncodeToString(picture), nil
		}
	}
	if len(picture) < 6 || (binary.LittleEndian.Uint32(picture) != 0x10000 &&
		(!allowCursor || binary.LittleEndian.Uint32(picture) != 0x20000)) {
		return "", fmt.Errorf("unsupported picture format")
	}
	return hex.EncodeToString(picture), nil
}
