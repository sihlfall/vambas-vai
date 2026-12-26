package parser

import "sihlfall.ch/vambas-vai/ast"

func (p *Parser) isDebugPrintStart() bool {
	if p.token == ast.KindQUESTIONMARK {
		return true
	}
	if p.token != ast.KindDEBUG {
		return false
	}
	state := *p.scanner
	state.SetOnError(nil)
	return state.Scan(0) == ast.KindDOT && state.Scan(0) == ast.KindPRINT
}

func (p *Parser) parseDebugPrintStatement() *ast.Node {
	pos := p.nodePos
	if p.token == ast.KindQUESTIONMARK {
		p.nextToken()
	} else {
		p.nextToken() // Debug
		p.parseExpected(ast.KindDOT)
		p.parseExpected(ast.KindPRINT)
		if p.token == ast.KindLPAREN && p.scanner.TokenStart() == p.nodePos {
			p.parseErrorAtCurrentToken(ast.DiagnosticInvalidCall, "Debug.Print output must be separated from Print by whitespace")
		}
	}
	return p.finishNode(p.factory.NewDebugPrintStatement(p.parsePrintOutputList()), pos)
}

// Parenthesized applications stay ordinary calls. In particular, a trailing
// semicolon must not turn rpt.Print(value) into an output-list statement.
func (p *Parser) isPrintMethodOutput(target *ast.Node) bool {
	// The last consumed token must be the unescaped Print keyword. [Print]
	// and type-hinted names keep ordinary user-procedure call semantics.
	if p.previousToken != ast.KindPRINT || p.token == ast.KindLPAREN {
		return false
	}
	if target.Kind == ast.KindPropertyAccessExpression {
		member := target.AsPropertyAccessExpression()
		return member.OperatorToken.Kind == ast.KindDOT && !p.isArgumentListEnd()
	}
	return target.Kind == ast.KindIdentifier
}

func (p *Parser) parsePrintMethodStatement(pos int, target *ast.Node) *ast.Node {
	var receiver *ast.Node
	implicitReceiver := false
	if target.Kind == ast.KindPropertyAccessExpression {
		receiver = target.AsPropertyAccessExpression().Expression
		implicitReceiver = receiver == nil
	}
	if !p.isArgumentListEnd() && !p.hasCallArgumentWhitespace() {
		p.parseErrorAtCurrentToken(ast.DiagnosticInvalidCall, "Print output must be separated from Print by whitespace")
	}
	return p.finishNode(p.factory.NewPrintMethodStatement(receiver, implicitReceiver, p.parsePrintOutputList()), pos)
}

func (p *Parser) parsePrintOutputList() *ast.NodeList {
	listPos := p.nodePos
	var output []*ast.Node
	for !p.isRecoveryBoundary() {
		if p.token == ast.KindCOMMA || p.token == ast.KindSEMICOLON {
			output = append(output, p.parseTokenNode())
			continue
		}
		if p.token == ast.KindTAB || p.token == ast.KindSPC {
			controlPos := p.nodePos
			keyword := p.parseTokenNode()
			var argument *ast.Node
			if p.token == ast.KindLPAREN || keyword.Kind == ast.KindSPC {
				p.parseExpected(ast.KindLPAREN)
				argument = p.parseExpression()
				p.parseExpected(ast.KindRPAREN)
			}
			output = append(output, p.finishNode(p.factory.NewDebugPrintControl(keyword, argument), controlPos))
			continue
		}
		before := p.scanner.TokenStart()
		output = append(output, p.parseExpression())
		if p.scanner.TokenStart() == before {
			break
		}
		if p.token != ast.KindCOMMA && p.token != ast.KindSEMICOLON && !p.isRecoveryBoundary() {
			p.parseErrorAtCurrentToken(ast.DiagnosticEndOfStatementExpected, "Comma, semicolon, or end of print statement expected")
			p.recoverStatement()
			break
		}
	}
	return p.newNodeList(output, listPos, p.nodePos)
}
