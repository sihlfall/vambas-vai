package parser

import "sihlfall.ch/vambas-vai/ast"

func (p *Parser) parseClassHeader() *ast.Node {
	pos := p.nodePos
	p.nextToken() // VERSION
	var version *ast.Node
	if p.token == ast.KindNumericLiteral {
		version = p.parsePrimaryExpression()
	} else {
		p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, "Class export version number expected")
		version = p.createMissingIdentifier()
	}
	if p.token == ast.KindCLASS {
		p.nextToken()
	} else {
		p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, "CLASS expected after export version")
	}
	// Only cross the version line if a bare BEGIN block follows. Otherwise
	// preserve its newline for the ordinary module-element loop.
	state := *p.scanner
	state.SetOnError(nil)
	next := p.token
	for next == ast.KindNEWLINE {
		next = state.Scan(0)
	}
	if p.token != ast.KindNEWLINE || next != ast.KindBEGIN {
		return p.finishNode(p.factory.NewClassHeader(version, nil), pos)
	}
	for p.token == ast.KindNEWLINE {
		p.nextToken()
	}
	p.nextToken() // BEGIN
	p.parseEndOfStatement()
	listPos := p.nodePos
	var properties []*ast.Node
	for p.token != ast.KindEND && p.token != ast.KindEndOfFile {
		if p.token == ast.KindNEWLINE || p.token == ast.KindCOLON {
			p.nextToken()
			continue
		}
		// An incomplete header must not swallow attributes or module code.
		if p.isRecoveryBoundary() || p.isEventDeclarationStart() || p.isDeclareDeclarationStart() || isDefTypeKeyword(p.token) {
			break
		}
		switch p.token {
		case ast.KindATTRIBUTE, ast.KindOPTION, ast.KindDIM, ast.KindCONST, ast.KindSTATIC, ast.KindPRIVATE, ast.KindPUBLIC, ast.KindFRIEND, ast.KindGLOBAL, ast.KindIMPLEMENTS, ast.KindVERSION:
			goto endHeader
		}
		propertyPos := p.nodePos
		name := p.parseIdentifier()
		p.parseExpected(ast.KindEQ)
		var value *ast.Node
		if p.token == ast.KindEND || p.isRecoveryBoundary() {
			p.parseErrorAtCurrentToken(ast.DiagnosticExpressionExpected, "Class header property value expected")
			value = p.createMissingIdentifier()
		} else {
			value = p.parseExpression()
		}
		properties = append(properties, p.finishNode(p.factory.NewClassHeaderProperty(name, value), propertyPos))
		if p.token == ast.KindEND || p.token == ast.KindEndOfFile {
			break
		}
		p.parseEndOfStatement()
	}
endHeader:
	list := p.newNodeList(properties, listPos, p.nodePos)
	if p.token == ast.KindEND {
		p.nextToken()
	} else {
		p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, "END expected after class header properties")
	}
	return p.finishNode(p.factory.NewClassHeader(version, list), pos)
}
