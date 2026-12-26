package compiler

import (
	"fmt"
	"sort"
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/preprocessor"
)

type propertyPageControl struct {
	name, kind string
	parent     string
	local      *localUserControl
	extent     bool
	tab        int
	properties []designerAssignment
	persisted  []designerAssignment
}

func (p *Program) expandPropertyPages(options preprocessor.Options, local map[string]*localUserControl) bool {
	hasPages := false
	for _, file := range p.files {
		if file.ModuleKind != ast.ModuleKindPropertyPage || len(file.ParseDiagnostics) != 0 {
			continue
		}
		for _, n := range file.Statements.Nodes {
			if n.Kind != ast.KindDesignerHeader || n.AsDesignerHeader().Root == nil {
				continue
			}
			header := n.AsDesignerHeader()
			kind := identifiers.Fold(header.Root.AsDesignerBlock().TypeName)
			if kind != "vb.propertypage" && kind != "propertypage" {
				continue
			}
			for _, component := range header.Components.Nodes {
				designerUnsupported(file, component, "property page component reference")
			}
			file.NativePropertyPage = true
			hasPages = true
			generated := p.propertyPageMembers(file, header.Root, local)
			appendDesignerMembers(file, header.Root, generated, options, ast.NodeFlagsNone)
			break
		}
	}
	if hasPages {
		// Controls.Add can name any project UserControl at runtime, including
		// controls that have no designer instance on a form or page.
		for _, control := range local {
			control.file.HostedUserControl = true
		}
		p.addVBLibraryPropertyPageFactory(options)
	}
	return hasPages
}

func (p *Program) addVBLibraryPropertyPageFactory(options preprocessor.Options) {
	var generated strings.Builder
	generated.WriteString(`Option Explicit
Implements VB.VambasPageControlFactory
Private Function VambasPageControlFactory_Create(ByVal ProgID As String, ByVal surface As VB.PictureBox, ByVal name As String) As Object
    Select Case VBA.LCase$(ProgID)
`)
	for _, file := range p.files {
		if !file.HostedUserControl {
			continue
		}
		name := "control" + file.ModuleName
		fmt.Fprintf(&generated, "    Case %s\n        Dim %s As %s\n", vbQuote(strings.ToLower(p.name+"."+file.ModuleName)), name, file.ModuleName)
		fmt.Fprintf(&generated, "        VB.VambasPrepareSite surface, name\n        Set %s = New %s\n", name, file.ModuleName)
		fmt.Fprintf(&generated, "        %s.VambasInitProperties\n        Set VambasPageControlFactory_Create = %s\n", name, name)
	}
	generated.WriteString("    Case Else\n        VBA.Err.Raise 711\n    End Select\nEnd Function\n")
	p.addDesignerLibrarySource("VB", "VambasPageFactories.cls", ast.ModuleKindClass, generated.String(), options)
}

func (p *Program) propertyPageMembers(file *ast.SourceFile, root *ast.Node, local map[string]*localUserControl) string {
	numbers := userControlDesignerNumbers(root)
	scaleUnits := 1
	if numbers["scalemode"] == 3 {
		scaleUnits = 15
	}
	var autoRedraw string
	for _, item := range root.AsDesignerBlock().Items.Nodes {
		switch item.Kind {
		case ast.KindDesignerBlock:
			continue
		case ast.KindDesignerProperty:
			property := item.AsDesignerProperty()
			name := identifiers.Fold(property.Name)
			value := property.Value.AsDesignerValue()
			n, numeric := numbers[name]
			switch name {
			case "caption":
				if value.ValueKind == ast.DesignerString {
					continue
				}
			case "clientheight", "clientwidth", "clientleft", "clienttop":
				if numeric && n >= 0 {
					continue
				}
			case "scaleheight", "scalewidth":
				client, exists := numbers["client"+strings.TrimPrefix(name, "scale")]
				if numeric && exists && client >= 0 && client%scaleUnits == 0 && n == client/scaleUnits {
					continue
				}
			case "scalemode":
				if numeric && (n == 1 || n == 3) {
					continue
				}
			case "lockcontrols":
				if numeric && (n == -1 || n == 0) {
					continue
				}
			case "autoredraw":
				if numeric && (n == -1 || n == 0) {
					autoRedraw = strconv.Itoa(n)
					continue
				}
			case "palettemode":
				if numeric && n == 0 {
					continue
				}
			}
			designerUnsupported(file, item, "property page setting "+property.Name)
		default:
			designerUnsupported(file, item, "property page property group")
		}
	}
	controls := p.propertyPageControls(file, root, "", map[string]bool{"propertypage": true}, local)
	handlers := make(map[string]bool)
	for _, node := range file.FunctionDeclarations.Nodes {
		declaration := node.AsFunctionDeclaration()
		name := identifiers.Fold(declaration.Name().AsIdentifier().Text)
		if strings.HasPrefix(name, "vambas") {
			designerUnsupported(file, node, "reserved property page member "+name)
		}
		switch name {
		case "propertypage_initialize", "propertypage_selectionchanged", "propertypage_applychanges", "propertypage_terminate":
			if node.Kind != ast.KindSubDeclaration || len(declaration.Parameters.Nodes) != 0 {
				designerUnsupported(file, node, "property page handlers must be parameterless Subs")
			} else {
				handlers[name] = true
			}
		}
	}

	var generated strings.Builder
	generated.WriteString(`Implements VB.VambasPropertyPageHost
Private PropertyPage As New VB.PropertyPage
Private VambasPageSurface As New VB.NativeForm
`)
	hasLocalControls := false
	for _, control := range controls {
		generated.WriteString("Private ")
		if control.withEvents() {
			generated.WriteString("WithEvents ")
		}
		fmt.Fprintf(&generated, "%s As %s\n", control.fieldName(), control.typeName())
	}
	for _, control := range controls {
		if control.local == nil {
			continue
		}
		hasLocalControls = true
		field := control.fieldName()
		fmt.Fprintf(&generated, "Private Property Get %s() As VB.VBControlExtender\n    Set %s = %s.VambasExtender\nEnd Property\n",
			control.name, control.name, field)
		recordDesignerControl(file, control.name, control.local.file)
		if file.DesignerEventNames == nil {
			file.DesignerEventNames = make(map[string]string)
		}
		file.DesignerEventNames[ast.SymbolNameKey(field)] = control.name
	}
	generated.WriteString(`Private Property Get VambasPropertyPageHost_Surface() As VB.NativeForm
    Set VambasPropertyPageHost_Surface = VambasPageSurface
End Property
`)
	generated.WriteString("Private Sub VambasPreparePropertyPage(ByVal VambasPageContext As LongPtr)\n")
	generated.WriteString("    PropertyPage.VambasAttach VambasPageContext\n")
	if autoRedraw != "" {
		fmt.Fprintf(&generated, "    PropertyPage.AutoRedraw = %s\n", autoRedraw)
	}
	generated.WriteString("    VambasPageSurface.VambasAttachPropertyPage VambasPageContext, Me\n")
	generated.WriteString("    PropertyPage.Controls.VambasAttach VambasPageSurface, New VB.VambasPageFactories\n")
	if scaleUnits == 15 {
		// Bounds from the designer file stay in twips, but the ends of a line do not.
		generated.WriteString("    PropertyPage.ScaleMode = 3\n")
	}
	if hasLocalControls {
		generated.WriteString("    Dim VambasChildSite As VB.PictureBox\n    Dim VambasPropertyBag As VB.PropertyBag\n")
	}
	for _, control := range controls {
		field := control.fieldName()
		if control.local == nil {
			fmt.Fprintf(&generated, "    Set %s = New %s\n", field, control.typeName())
		}
		parent := control.parent
		if parent == "" {
			parent = "VambasPageSurface"
		}
		if control.local != nil {
			generated.WriteString("    Set VambasChildSite = New VB.PictureBox\n")
			fmt.Fprintf(&generated, "    %s.AttachChild VambasChildSite\n", parent)
			fmt.Fprintf(&generated, "    VB.VambasPrepareSite VambasChildSite, %s\n", vbQuote(control.name))
			fmt.Fprintf(&generated, "    Set %s = New %s\n", field, control.typeName())
		}
		line := control.typeName() == "VB.Line"
		if line {
			// It has no window, and its ends are in the units of its container.
			fmt.Fprintf(&generated, "    %s.AttachChild %s\n", parent, field)
		}
		for _, property := range control.properties {
			fmt.Fprintf(&generated, "    %s\n", property.ControlInitializer(field, control.local != nil))
		}
		if control.local == nil && !line {
			// The page has its window already, so that this creates the control's.
			fmt.Fprintf(&generated, "    %s.AttachChild %s\n", parent, field)
		}
		fmt.Fprintf(&generated, "    PropertyPage.Controls.VambasRegister %s, %s\n", vbQuote(control.name), control.name)
		if control.local != nil {
			if control.extent {
				fmt.Fprintf(&generated, "    %s.VambasResize\n", field)
			}
			generated.WriteString("    Set VambasPropertyBag = New VB.PropertyBag\n")
			for _, property := range control.persisted {
				fmt.Fprintf(&generated, "    VambasPropertyBag.VambasAdd %s, %s\n", property.Member, property.Value)
			}
			fmt.Fprintf(&generated, "    %s.VambasReadProperties VambasPropertyBag\n", field)
		}
	}
	if handlers["propertypage_initialize"] {
		generated.WriteString("    PropertyPage_Initialize\n")
	}
	generated.WriteString("End Sub\n")
	return generated.String()
}

func (control propertyPageControl) fieldName() string {
	if control.local != nil {
		return "VambasControl" + control.name
	}
	return control.name
}

func (control propertyPageControl) typeName() string {
	if control.local != nil {
		return control.local.file.ModuleName
	}
	return "VB." + control.kind
}

func (control propertyPageControl) withEvents() bool {
	if control.local != nil {
		return len(control.local.events) > 0
	}
	return control.kind != "Label" && control.kind != "Frame"
}

func (p *Program) propertyPageControls(file *ast.SourceFile, root *ast.Node, parent string, names map[string]bool, local map[string]*localUserControl) []propertyPageControl {
	type child struct {
		control propertyPageControl
		node    *ast.Node
	}
	var children []child
	for _, item := range root.AsDesignerBlock().Items.Nodes {
		if item.Kind != ast.KindDesignerBlock {
			continue
		}
		block := item.AsDesignerBlock()
		name := identifiers.Fold(block.Name)
		if names[name] || !validControlIdentifier(block.Name) || strings.HasPrefix(name, "vambas") {
			designerUnsupported(file, item, "duplicate or reserved property page control name "+block.Name)
			continue
		}
		names[name] = true
		if control, ok := p.readPropertyPageControl(file, item, local); ok {
			control.parent = parent
			children = append(children, child{control, item})
		}
	}
	sort.SliceStable(children, func(i, j int) bool { return children[i].control.tab < children[j].control.tab })
	var controls []propertyPageControl
	for _, child := range children {
		control := child.control
		controls = append(controls, control)
		var childParent string
		if control.kind == "Frame" || control.kind == "PictureBox" {
			childParent = control.name
		} else if control.local != nil && control.local.container {
			childParent = control.fieldName() + ".VambasSurface"
		}
		if childParent != "" {
			controls = append(controls, p.propertyPageControls(file, child.node, childParent, names, local)...)
		}
	}
	return controls
}

func (p *Program) readPropertyPageControl(file *ast.SourceFile, item *ast.Node, local map[string]*localUserControl) (propertyPageControl, bool) {
	block := item.AsDesignerBlock()
	kind := strings.TrimPrefix(identifiers.Fold(block.TypeName), "vb.")
	standard := standardControls[kind]
	if standard.Type == "" || kind == "menu" || kind == "timer" {
		localType := p.resolveUserControl(block.TypeName, local)
		if localType == nil {
			designerUnsupported(file, item, "property page control "+block.TypeName)
			return propertyPageControl{}, false
		}
		localType.file.HostedUserControl = true
		properties, persisted := localControlAssignments(file, item, localType)
		for _, entry := range block.Items.Nodes {
			if entry.Kind == ast.KindDesignerBlock && !localType.container {
				designerUnsupported(file, entry, "nested property page control content")
			}
			if entry.Kind == ast.KindDesignerProperty && identifiers.Equal(entry.AsDesignerProperty().Name, "Index") {
				designerUnsupported(file, entry, "property page control array index")
			}
		}
		_, extent := userControlDesignerNumbers(item)["_extentx"]
		return propertyPageControl{
			name: block.Name, local: localType, extent: extent, tab: userControlDesignerNumbers(item)["tabindex"],
			properties: properties, persisted: persisted,
		}, true
	}
	control := propertyPageControl{
		name: block.Name, kind: standard.Type, tab: userControlDesignerNumbers(item)["tabindex"],
		properties: designerAssignments(file, item, false, false),
	}
	if !standard.container {
		for _, entry := range block.Items.Nodes {
			if entry.Kind == ast.KindDesignerBlock {
				designerUnsupported(file, entry, "nested property page control content")
			}
		}
	}
	return control, true
}
