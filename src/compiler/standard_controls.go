package compiler

import (
	"strings"

	"sihlfall.ch/vambas-vai/identifiers"
)

// standardControl describes a control of the VB library that a form or
// UserControl can contain.
type standardControl struct {
	Type string // Class in the VB library.
	// Properties a designer file can set, by folded name. Others are reported, and
	// so is a text for a member with "?", which would open a database or object.
	properties map[string]string
	events     string // Events that the runtime raises.
	missing    string // Events of VB6 that it does not.
	font       bool   // The file can have a Font group.
	container  bool   // Controls can be placed inside.
}

const (
	mouseEvents = "MouseDown MouseMove MouseUp "
	focusEvents = "KeyDown KeyPress KeyUp GotFocus LostFocus "

	dragEvents = "DragDrop DragOver "
	oleEvents  = "OLEDragDrop OLEDragOver OLECompleteDrag OLEGiveFeedback OLESetData OLEStartDrag "
	linkEvents = dragEvents + "LinkClose LinkError LinkNotify LinkOpen "

	designerBounds = "Left Top Width Height Visible Tag "
	designerWindow = designerBounds + "Enabled TabIndex ToolTipText MousePointer HelpContextID " + designerPassive
	// Except for OLEDragMode and OLEDropMode, accepted with the values that need no drag and drop
	// or right-to-left layout.
	designerPassive = "DragMode OLEDropMode RightToLeft WhatsThisHelpID "

	// The text, check, option, combo, list and file boxes. "!" marks a property that
	// only the designer file can set.
	designerInput  = designerWindow + "TabStop CausesValidation Appearance BackColor ForeColor "
	designerItems  = "!Sorted !IntegralHeight "
	designerScroll = designerBounds + "Enabled TabIndex MousePointer HelpContextID DragMode RightToLeft WhatsThisHelpID " +
		"TabStop CausesValidation Min Max SmallChange LargeChange Value"
	// Drawn on the container, without a window.
	designerGraphic = "Visible Tag BorderStyle BorderColor BorderWidth DrawMode "
	scrollEvents    = "Change Scroll Validate " + focusEvents
)

func designerProperties(names string) map[string]string {
	properties := make(map[string]string)
	for _, name := range strings.Fields(names) {
		member := name
		if name == "ClipControls" {
			member = "VambasClipControls" // Read-only at run time.
		}
		if loaded, ok := strings.CutPrefix(name, "!"); ok {
			name, member = loaded, "VambasLoad"+loaded // Likewise.
		}
		if empty, ok := strings.CutPrefix(name, "?"); ok {
			name = empty
		}
		properties[identifiers.Fold(name)] = member
	}
	return properties
}

var standardControls = map[string]standardControl{
	"checkbox": {
		Type: "CheckBox", events: oleEvents + "Click Validate " + mouseEvents + focusEvents, missing: dragEvents, font: true,
		properties: designerProperties(designerInput + "Caption Alignment !Style Value"),
	},
	"combobox": {
		Type: "ComboBox", events: oleEvents + "Change Click DblClick DropDown Scroll Validate " + focusEvents, missing: dragEvents, font: true,
		properties: designerProperties(designerInput + designerItems + "OLEDragMode !Style Locked Text"),
	},
	"commandbutton": {
		Type: "CommandButton", events: oleEvents + "Click " + mouseEvents + focusEvents, missing: dragEvents, font: true,
		properties: designerProperties(designerWindow + "Caption TabStop CausesValidation Default Cancel Style BackColor Appearance"),
	},
	"data": {
		Type: "Data", events: oleEvents + "Error Reposition Resize Validate " + mouseEvents, missing: dragEvents, font: true,
		properties: designerProperties(designerBounds + "Enabled ToolTipText MousePointer " + designerPassive +
			"Align Appearance BackColor ForeColor Caption BOFAction EOFAction RecordsetType DefaultType DefaultCursorType " +
			"Options Exclusive ReadOnly Connect ?DatabaseName ?RecordSource"),
	},
	"dirlistbox": {
		Type: "DirListBox", events: oleEvents + "Change Click Scroll Validate " + mouseEvents + focusEvents, missing: dragEvents, font: true,
		properties: designerProperties(designerInput + "OLEDragMode"),
	},
	"drivelistbox": {
		Type: "DriveListBox", events: oleEvents + "Change Scroll Validate " + focusEvents, missing: dragEvents, font: true,
		properties: designerProperties(designerInput),
	},
	"filelistbox": {
		Type: "FileListBox", events: oleEvents + "Click DblClick PathChange PatternChange Scroll Validate " + mouseEvents + focusEvents,
		missing: dragEvents, font: true,
		properties: designerProperties(designerInput + "OLEDragMode Archive Hidden Normal Pattern ReadOnly System !MultiSelect"),
	},
	"frame": {
		Type: "Frame", events: oleEvents + "Click DblClick " + mouseEvents, missing: dragEvents, font: true, container: true,
		properties: designerProperties(designerWindow + "Caption BorderStyle Appearance BackColor ForeColor ClipControls"),
	},
	"hscrollbar": {Type: "HScrollBar", events: scrollEvents, missing: dragEvents, properties: designerProperties(designerScroll)},
	"image": {
		Type: "Image", events: oleEvents + "Click DblClick " + mouseEvents, missing: dragEvents,
		properties: designerProperties(designerBounds + "Enabled ToolTipText OLEDragMode OLEDropMode Stretch Appearance BorderStyle"),
	},
	"label": {
		Type: "Label", events: oleEvents + "Change Click DblClick " + mouseEvents, missing: linkEvents, font: true,
		properties: designerProperties(designerBounds + "Enabled TabIndex ToolTipText MousePointer Caption " + designerPassive +
			"Alignment AutoSize BackStyle BorderStyle UseMnemonic WordWrap BackColor ForeColor"),
	},
	"line": {Type: "Line", properties: designerProperties(designerGraphic + "X1 X2 Y1 Y2")},
	"listbox": {
		Type: "ListBox", events: oleEvents + "Click DblClick ItemCheck Scroll Validate " + mouseEvents + focusEvents, missing: dragEvents, font: true,
		properties: designerProperties(designerInput + designerItems + "OLEDragMode !Style !MultiSelect Columns"),
	},
	"menu": {
		Type: "Menu", events: "Click",
		properties: designerProperties("Caption Visible Enabled Checked"),
	},
	"ole": {
		Type: "OLE", events: "Click DblClick ObjectMove Resize Updated Validate " + mouseEvents + focusEvents, missing: dragEvents,
		properties: designerProperties(designerBounds + "Enabled TabIndex TabStop MousePointer HelpContextID WhatsThisHelpID DragMode " +
			"CausesValidation Appearance BackColor BackStyle BorderStyle SizeMode AutoActivate AutoVerbMenu DisplayType " +
			"OLETypeAllowed UpdateOptions MiscFlags Verb HostName ?Class ?SourceDoc SourceItem"),
	},
	"optionbutton": {
		Type: "OptionButton", events: oleEvents + "Click DblClick Validate " + mouseEvents + focusEvents, missing: dragEvents, font: true,
		properties: designerProperties(designerInput + "Caption Alignment !Style Value"),
	},
	"picturebox": {
		Type: "PictureBox", events: oleEvents + "Change Click DblClick Paint Resize Validate " + mouseEvents + focusEvents, missing: linkEvents, font: true, container: true,
		properties: designerProperties(designerBounds + "Enabled TabIndex ToolTipText HelpContextID TabStop CausesValidation " +
			"OLEDragMode OLEDropMode AutoRedraw AutoSize BorderStyle ScaleMode Appearance ForeColor BackColor DrawMode DrawStyle DrawWidth FillColor FillStyle FontTransparent"),
	},
	"shape": {
		Type:       "Shape",
		properties: designerProperties(designerGraphic + "Left Top Width Height BackColor BackStyle FillColor FillStyle Shape"),
	},
	"textbox": {
		Type: "TextBox", events: oleEvents + "Change Click DblClick Validate " + mouseEvents + focusEvents, missing: linkEvents, font: true,
		properties: designerProperties(designerInput + "OLEDragMode Alignment BorderStyle Locked MaxLength PasswordChar Text !MultiLine !ScrollBars !HideSelection"),
	},
	"timer": {
		Type: "Timer", events: "Timer",
		properties: designerProperties("Enabled Interval Tag"),
	},
	"vscrollbar": {Type: "VScrollBar", events: scrollEvents, missing: dragEvents, properties: designerProperties(designerScroll)},
}
