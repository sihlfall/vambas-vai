package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

func (b *procedureBuilder) debugPrint(node *ast.Node) {
	if b.noDebugPrint {
		for _, item := range node.AsDebugPrintStatement().Output.Nodes {
			switch item.Kind {
			case ast.KindSEMICOLON, ast.KindCOMMA:
				continue
			case ast.KindDebugPrintControl:
				if argument := item.AsDebugPrintControl().Argument; argument != nil {
					b.expression(argument)
				}
			default:
				b.expression(item)
			}
		}
		return
	}

	void, long := ir.Type{Scalar: ir.Void}, ir.Type{Scalar: ir.Long}
	effects := ir.MayRaise | ir.CallsExternal | ir.WritesStorage | ir.ManagesLifetime
	output := node.AsDebugPrintStatement().Output.Nodes
	for _, item := range output {
		switch item.Kind {
		case ast.KindSEMICOLON:
			continue
		case ast.KindCOMMA, ast.KindDebugPrintControl:
			amount, kind := b.literal(item, long, 0), int64(0)
			if item.Kind == ast.KindDebugPrintControl {
				control := item.AsDebugPrintControl()
				if control.Argument != nil {
					v := b.coerce(control.Argument, b.expression(control.Argument), ir.Type{Scalar: ir.Variant})
					amount = b.coerce(control.Argument, b.coerce(control.Argument, v, ir.Type{Scalar: ir.Integer}), long)
					kind = 1
					if control.Keyword.Kind == ast.KindSPC {
						kind = 2
					}
				}
			}
			b.operation(item, ir.OpDebugPrintControl, void, effects, amount, b.literal(item, long, kind))
		default:
			value := b.coerce(item, b.expression(item), ir.Type{Scalar: ir.Variant})
			b.operation(item, ir.OpDebugPrint, void, effects, value, b.literal(item, long, 0))
		}
	}
	if len(output) == 0 || output[len(output)-1].Kind != ast.KindCOMMA && output[len(output)-1].Kind != ast.KindSEMICOLON {
		empty := b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: ir.Type{Scalar: ir.Variant}, Source: source(node)})
		b.operation(node, ir.OpDebugPrint, void, effects, empty, b.literal(node, long, 1))
	}
}
