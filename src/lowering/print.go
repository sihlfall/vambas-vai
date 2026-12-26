package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

// The kinds of VambasPrint, which are those of UiPrintKind in
// runtime/layer_04/ui_drawing.h.
const (
	printZone = iota
	printTab
	printSpaces
	printText
	printLine
)

// Print on a form, a picture box or a UserControl. VB6 evaluates all items
// before it prints the first one.
func (b *procedureBuilder) printMethod(node *ast.Node) {
	n := node.AsPrintMethodStatement()
	surface, ok := b.drawingSurface(node, n.Receiver, n.WithTarget, "VambasPrint")
	if !ok {
		b.unsupported(node, "Print without a form, picture box or UserControl; use Debug.Print for the native debug sink or Print # for files")
		return
	}
	type output struct {
		node  *ast.Node
		kind  int64
		value ir.ValueID
	}
	variant := ir.Type{Scalar: ir.Variant}
	empty := func(at *ast.Node) ir.ValueID {
		return b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: variant, Source: source(at)})
	}
	var outputs []output
	line := true
	for _, item := range n.Output.Nodes {
		line = item.Kind != ast.KindCOMMA && item.Kind != ast.KindSEMICOLON
		switch item.Kind {
		case ast.KindSEMICOLON:
			continue
		case ast.KindCOMMA:
			outputs = append(outputs, output{item, printZone, empty(item)})
		case ast.KindDebugPrintControl:
			control := item.AsDebugPrintControl()
			if control.Argument == nil {
				outputs = append(outputs, output{item, printZone, empty(item)})
				continue
			}
			kind := int64(printTab)
			if control.Keyword.Kind == ast.KindSPC {
				kind = printSpaces
			}
			amount := b.coerce(control.Argument, b.expression(control.Argument), variant)
			amount = b.coerce(control.Argument, amount, ir.Type{Scalar: ir.Integer})
			outputs = append(outputs, output{item, kind, b.coerce(control.Argument, amount, variant)})
		default:
			outputs = append(outputs, output{item, printText, b.coerce(item, b.expression(item), variant)})
		}
	}
	if line {
		outputs = append(outputs, output{node, printLine, empty(node)})
	}
	for _, o := range outputs {
		surface.call(o.node, b.literal(o.node, ir.Type{Scalar: ir.Integer}, o.kind), o.value)
	}
}
