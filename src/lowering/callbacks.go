package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

func (b *procedureBuilder) addressOf(n *ast.Node) ir.ValueID {
	operand := ast.SkipParentheses(n.AsPrefixUnaryExpression().Operand)
	symbol := b.checker.GetSymbolAtLocation(operand)
	if symbol == nil {
		b.unsupported(n, "unresolved AddressOf procedure")
		return 0
	}
	p := b.procedures[symbol.ValueDeclaration]
	if !ir.CallbackSignature(p, b.program.Records) {
		b.unsupported(n, "AddressOf callbacks require native scalar, object or supported ByRef parameters and scalar or Sub results")
		return 0
	}
	for _, parameter := range b.checker.GetSignatureFromDeclaration(symbol.ValueDeclaration).Parameters {
		if parameter.Modifiers&(ast.ParameterOptional|ast.ParameterParamArray) != 0 {
			b.unsupported(n, "optional/ParamArray AddressOf callback parameters")
			return 0
		}
	}
	id := b.emit(ir.Instruction{Op: ir.OpAddressOf, Callee: p.ID, Type: ir.Type{Scalar: ir.LongPtr, Form: ir.Result}, Effects: ir.AddressOfEffects, Source: source(n)})
	return b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.LongPtr}, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
}
