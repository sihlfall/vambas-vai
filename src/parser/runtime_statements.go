package parser

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
)

func (p *Parser) parseRuntimeStatement() *ast.Node {
	pos := p.nodePos
	if p.token == ast.KindSTOP {
		p.nextToken()
		return p.finishNode(p.factory.NewToken(ast.KindStopStatement), pos)
	}
	name := p.tokenValue
	p.nextToken()
	if identifiers.Equal(name, "Beep") {
		return p.finishNode(p.factory.NewToken(ast.KindBeepStatement), pos)
	}
	kind := ast.KindLoadStatement
	if identifiers.Equal(name, "Unload") {
		kind = ast.KindUnloadStatement
	}
	return p.finishNode(p.factory.NewFormStatement(kind, p.parseExpression()), pos)
}
