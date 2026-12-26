package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (b *procedureBuilder) typeOfExpression(node *ast.Node) ir.ValueID {
	e := node.AsTypeOfExpression()
	target := b.checker.GetTypeAtLocation(e.TypeName)
	class, builtin := b.classes[target.Symbol], virtualClass(target.Symbol)
	if target.Kind != checker.TypeObject && class == 0 && builtin == 0 && (target.Symbol == nil || target.Symbol.Library != stdlib.IUnknown) {
		b.unsupported(e.TypeName, "TypeOf target other than a native class, interface, or Object")
		return 0
	}
	if b.checker.GetTypeAtLocation(e.Operand).Kind == checker.TypeStructure {
		b.unsupported(e.Operand, "TypeOf with a user-defined record operand")
		return 0
	}
	// Preserve the operand's value type: do not apply a default member or
	// coerce scalar Variants to Object. A scalar Variant simply cannot match.
	value := b.coerce(node, b.rawExpression(e.Operand), ir.Type{Scalar: ir.Variant})
	t := ir.Type{Scalar: ir.Boolean, Form: ir.Result}
	id := b.emit(ir.Instruction{Op: ir.OpTypeOf, Class: class, Integer: int64(builtin), Type: t, Args: []ir.ValueID{value}, Effects: ir.MayRaise, Source: source(node)})
	return b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Boolean}, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(node)})
}
