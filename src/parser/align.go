package parser

import "sihlfall.ch/vambas-vai/ast"

func (p *Parser) isAlignAssignmentStart() bool {
	if p.token != ast.KindLSET && p.token != ast.KindRSET {
		return false
	}
	// Keep ordinary result assignments, member/index accesses, explicit Call,
	// and escaped names on their existing parsing paths.
	state := *p.scanner
	state.SetOnError(nil)
	next := state.Scan(0)
	if next == ast.KindEQ || typeHintText(next) != "" {
		return false
	}
	// A spaced leading dot/bang is the target's omitted With receiver. An
	// adjacent suffix belongs to an ordinary LSet/RSet identifier instead.
	attached := state.TokenFullStart() == state.TokenStart()
	return !attached || next != ast.KindDOT && next != ast.KindEXCLAMATIONPOINT && next != ast.KindLPAREN
}

func (p *Parser) parseAlignAssignment() *ast.Node {
	pos, kind := p.nodePos, ast.KindLSetStatement
	if p.token == ast.KindRSET {
		kind = ast.KindRSetStatement
	}
	p.nextToken()
	target := p.parseLExpression()
	p.parseExpected(ast.KindEQ)
	expression := p.parseExpression()
	return p.finishNode(p.factory.NewAlignAssignmentStatement(kind, target, expression), pos)
}
