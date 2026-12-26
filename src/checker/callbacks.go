package checker

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/preprocessor"
)

func (c *Checker) pointerBits(node *ast.Node) int {
	if file := c.owners[node]; file != nil && file.ConditionalCompilation != nil {
		profile, err := preprocessor.ParseProfile(file.ConditionalCompilation.Profile)
		if err == nil && profile.PointerBits == 32 {
			return 32
		}
	}
	return 64
}

func (c *Checker) addressOfType(node *ast.Node, operandType *Type) *Type {
	operand := ast.SkipParentheses(node.AsPrefixUnaryExpression().Operand)
	symbol := c.symbols[operand]
	var declaration *ast.Node
	if symbol != nil {
		declaration = symbol.ValueDeclaration
	}
	if operandType.Kind == TypeError {
		return c.intrinsic[TypeError]
	}
	if declaration == nil || declaration.Kind != ast.KindFunctionDeclaration && declaration.Kind != ast.KindSubDeclaration ||
		operand.Kind != ast.KindIdentifier && operand.Kind != ast.KindPropertyAccessExpression ||
		ast.SourceFileOf(declaration) == nil || ast.SourceFileOf(declaration).ModuleKind != ast.ModuleKindStandard {
		c.report(DiagnosticInvalidArgument, node, "AddressOf requires a Sub or Function in a standard module")
		return c.intrinsic[TypeError]
	}
	if ast.CallableModifiers(declaration)&ast.ModifierPrivate != 0 && ast.SourceFileOf(declaration) != c.owners[node] {
		c.report(DiagnosticMember, node, "The AddressOf procedure is private")
		return c.intrinsic[TypeError]
	}
	return c.intrinsic[TypeLongPtr]
}
