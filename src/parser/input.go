package parser

import (
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
)

func (p *Parser) isInputExpressionStart() bool {
	if p.token == ast.KindIdentifier && (identifiers.Equal(p.tokenValue, "Input$") ||
		identifiers.Equal(p.tokenValue, "InputB") || identifiers.Equal(p.tokenValue, "InputB$")) {
		return p.lookAheadToken() == ast.KindLPAREN
	}
	if p.token != ast.KindINPUT {
		return false
	}
	state := *p.scanner
	state.SetOnError(nil)
	end := state.TokenEnd()
	next := state.Scan(0)
	if next == ast.KindDOLLAR && state.TokenStart() == end {
		next = state.Scan(0)
	}
	return next == ast.KindLPAREN
}

func (p *Parser) parseInputExpression() *ast.Node {
	pos := p.nodePos
	byteCount := p.token == ast.KindIdentifier && (identifiers.Equal(p.tokenValue, "InputB") || identifiers.Equal(p.tokenValue, "InputB$"))
	stringResult := p.token == ast.KindIdentifier && (identifiers.Equal(p.tokenValue, "Input$") || identifiers.Equal(p.tokenValue, "InputB$"))
	p.nextToken() // Input
	if p.token == ast.KindDOLLAR {
		stringResult = true
		p.nextToken()
	}
	p.parseExpected(ast.KindLPAREN)
	count := p.parseExpression()
	p.parseExpected(ast.KindCOMMA)
	marker := false
	if p.token == ast.KindHASH {
		// Preserve #date# as an ordinary value. Parentheses terminate this
		// lookahead so a later date in Input(1,#n) & CStr(#date#) stays separate.
		rest := p.scanner.Input[p.scanner.TokenEnd():]
		next := strings.IndexAny(rest, "#()\r\n")
		if next < 0 || rest[next] != '#' {
			marker = true
			p.nextToken()
		}
	}
	number := p.parseExpression()
	p.parseExpected(ast.KindRPAREN)
	node := p.factory.NewInputExpression(count, number, marker, stringResult)
	node.AsInputExpression().ByteCount = byteCount
	return p.finishNode(node, pos)
}
