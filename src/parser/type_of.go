package parser

import "sihlfall.ch/vambas-vai/ast"

func (p *Parser) parseTypeOfExpression() *ast.Node {
	pos := p.nodePos
	p.nextToken() // TypeOf
	// Is separates the operand from a type name. Lower-precedence Boolean
	// operators belong to the enclosing expression, including a leading Not.
	operand := p.parseBinaryExpressionOrHigher(binaryPrecedence(ast.KindIS) + 1)
	if p.token == ast.KindIS {
		p.nextToken()
	} else {
		p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, "Is expected in TypeOf expression")
	}
	name := p.parseTypeName()
	if name.Kind == ast.KindANY {
		p.parseErrorAtNode(name, ast.DiagnosticInvalidDeclaration, "As Any is only valid for external procedure declarations")
	}
	return p.finishNode(p.factory.NewTypeOfExpression(operand, name), pos)
}
