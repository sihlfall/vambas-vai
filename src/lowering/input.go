package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

func (b *procedureBuilder) inputExpression(node *ast.Node) ir.ValueID {
	n := node.AsInputExpression()
	long, variant := ir.Type{Scalar: ir.Long}, ir.Type{Scalar: ir.Variant}
	// Prepare and coerce count before evaluating the file argument, just as
	// ordinary calls prepare scalar arguments from left to right.
	count := b.coerce(n.Count, b.coerce(n.Count, b.expression(n.Count), variant), long)
	number := b.coerce(n.FileNumber, b.expression(n.FileNumber), variant)
	number = b.coerce(n.FileNumber, b.coerce(n.FileNumber, number, ir.Type{Scalar: ir.Integer}), long)
	result := variant
	if n.StringResult {
		result = ir.Type{Scalar: ir.String}
	}
	var mode int64
	if n.ByteCount {
		mode = 1
	}
	return b.managedInstruction(node, ir.Instruction{
		Op: ir.OpFileReadText, Type: ir.ResultOf(result), Integer: mode,
		Args: []ir.ValueID{count, number}, Source: source(node),
		Effects: ir.MayRaise | ir.CallsExternal | ir.ReadsFileState | ir.WritesFileState | ir.ManagesLifetime,
	})
}
