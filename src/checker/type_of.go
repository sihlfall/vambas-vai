package checker

import "sihlfall.ch/vambas-vai/ast"

func (c *Checker) typeOfTest(node *ast.Node) *Type {
	e := node.AsTypeOfExpression()
	operand := c.typeOfNode(e.Operand)
	target := c.typeFromName(e.TypeName)
	if operand.Kind == TypeError || target.Kind == TypeError {
		return c.intrinsic[TypeError]
	}
	if operand.Kind != TypeClass && operand.Kind != TypeObject && operand.Kind != TypeVariant && operand.Kind != TypeStructure && operand.Kind != TypeUnknown {
		return c.invalidOperand(node)
	}
	if target.Kind == TypeUnknown || target.Kind == TypeModule || target.Kind == TypeProcedure || target.Kind == TypeVoid || target.Kind == TypeArray {
		return c.invalidOperand(node)
	}
	storage := c.storageOf(e.Operand)
	valid := e.Operand.Kind == ast.KindMeExpression || storage.Kind == StorageVariable || storage.Kind == StorageArrayElement || storage.Kind == StorageProperty || storage.Kind == StorageDynamic
	if symbol := c.symbols[e.Operand]; symbol != nil && symbol.Flags&ast.SymbolFlagsClass != 0 {
		if file := ast.SourceFileOf(symbol.ValueDeclaration); file != nil && file.PredeclaredID {
			valid = true // A named default instance is a variable in value context.
		}
	}
	if call := c.calls[e.Operand]; call != nil && call.Kind == CallProcedure {
		valid = call.Valid
	}
	if !valid && operand.Kind != TypeUnknown {
		c.report(DiagnosticInvalidOperand, e.Operand, "TypeOf requires a variable, function, or readable property")
		return c.intrinsic[TypeError]
	}
	return c.intrinsic[TypeBoolean]
}
