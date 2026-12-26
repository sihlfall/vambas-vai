package parser

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
)

// Recognize only unescaped statement method names. Explicit Call, assignments,
// calls without coordinate syntax, and bang/dictionary access keep their normal
// meaning. A coordinate pair has a comma at its own parenthesis depth.
func (p *Parser) graphicsStatementKind(target *ast.Node) (ast.GraphicsKind, bool) {
	name := target
	if target.Kind == ast.KindPropertyAccessExpression {
		member := target.AsPropertyAccessExpression()
		if member.OperatorToken.Kind != ast.KindDOT {
			return 0, false
		}
		name = member.Name
	}
	if name.Kind != ast.KindIdentifier {
		return 0, false
	}
	var method ast.GraphicsKind
	switch p.previousToken {
	case ast.KindPSET:
		method = ast.GraphicsPSet
	case ast.KindCIRCLE:
		method = ast.GraphicsCircle
	case ast.KindSCALE:
		method = ast.GraphicsScale
	case ast.KindIdentifier:
		if !identifiers.Equal(name.AsIdentifier().Text, "Line") {
			return 0, false
		}
	default:
		return 0, false
	}
	if p.token == ast.KindSTEP || method == ast.GraphicsLine && p.token == ast.KindMINUS || method == ast.GraphicsScale && p.isArgumentListEnd() {
		return method, true
	}
	if p.token != ast.KindLPAREN {
		return 0, false
	}
	state := *p.scanner
	state.SetOnError(nil)
	depth, brackets, pair := 1, 0, false
	for depth > 0 {
		token := state.Scan(0)
		if token == ast.KindNEWLINE || token == ast.KindEndOfFile || token == ast.KindCOLON {
			return method, pair // Let the graphics parser diagnose a damaged pair.
		}
		if token == ast.KindL_SQUARE_BRACKET {
			brackets++
		} else if token == ast.KindR_SQUARE_BRACKET && brackets != 0 {
			brackets--
		} else if brackets == 0 {
			switch token {
			case ast.KindLPAREN:
				depth++
			case ast.KindRPAREN:
				depth--
			case ast.KindCOMMA:
				pair = pair || depth == 1
			}
		}
	}
	next := state.Scan(0)
	if !pair || next == ast.KindEQ {
		return 0, false
	}
	if method == ast.GraphicsLine || method == ast.GraphicsScale {
		return method, next == ast.KindMINUS
	}
	return method, true
}

func (p *Parser) parseGraphicsPoint() *ast.Node {
	pos := p.nodePos
	relative := p.token == ast.KindSTEP
	if relative {
		p.nextToken()
	}
	p.parseExpected(ast.KindLPAREN)
	x := p.parseExpression()
	p.parseExpected(ast.KindCOMMA)
	y := p.parseExpression()
	p.parseExpected(ast.KindRPAREN)
	return p.finishNode(p.factory.NewGraphicsPoint(relative, x, y), pos)
}

func (p *Parser) parseGraphicsStatement(pos int, target *ast.Node, method ast.GraphicsKind) *ast.Node {
	var receiver, start, end, radius *ast.Node
	implicit := false
	if target.Kind == ast.KindPropertyAccessExpression {
		receiver = target.AsPropertyAccessExpression().Expression
		implicit = receiver == nil
	}
	switch method {
	case ast.GraphicsLine:
		if p.token != ast.KindMINUS {
			start = p.parseGraphicsPoint()
		}
		p.parseExpected(ast.KindMINUS)
		end = p.parseGraphicsPoint()
	case ast.GraphicsPSet, ast.GraphicsCircle:
		start = p.parseGraphicsPoint()
		if method == ast.GraphicsCircle {
			p.parseExpected(ast.KindCOMMA)
			radius = p.parseExpression()
		}
	case ast.GraphicsScale:
		if !p.isArgumentListEnd() {
			start = p.parseGraphicsPoint()
			p.parseExpected(ast.KindMINUS)
			end = p.parseGraphicsPoint()
			if start.AsGraphicsPoint().Relative || end.AsGraphicsPoint().Relative {
				p.parseErrorAtNode(start, ast.DiagnosticInvalidCall, "Scale coordinates cannot use Step")
			}
		}
	}
	listPos := p.nodePos
	var arguments []*ast.Node
	box := ast.GraphicsNoBox
	limit := 1
	if method == ast.GraphicsCircle {
		limit = 4
	} else if method == ast.GraphicsScale {
		limit = 0
	}
	for p.token == ast.KindCOMMA {
		p.nextToken()
		if method == ast.GraphicsLine && len(arguments) == 1 {
			if p.token == ast.KindIdentifier && (identifiers.Equal(p.tokenValue, "B") || identifiers.Equal(p.tokenValue, "BF")) {
				box = ast.GraphicsBoxOutline
				if identifiers.Equal(p.tokenValue, "BF") {
					box = ast.GraphicsBoxFilled
				}
				p.nextToken()
			} else {
				p.parseErrorAtCurrentToken(ast.DiagnosticInvalidCall, "Line rectangle mode must be B or BF")
				p.recoverStatement()
			}
			break
		}
		if len(arguments) >= limit {
			p.parseErrorAtCurrentToken(ast.DiagnosticInvalidCall, "Too many graphics arguments")
			p.recoverStatement()
			break
		}
		if p.isArgumentListEnd() {
			p.parseErrorAtCurrentToken(ast.DiagnosticExpressionExpected, "A graphics argument cannot end with a comma")
			break
		}
		var argument *ast.Node
		if p.isNamedArgument() {
			argument = p.parseArgument()
			p.parseErrorAtNode(argument, ast.DiagnosticInvalidCall, "Graphics arguments must be positional")
		} else if p.token == ast.KindCOMMA {
			argument = p.finishNodeWithEnd(p.factory.NewOmittedExpression(), p.nodePos, p.nodePos)
		} else {
			argument = p.parseExpression()
		}
		arguments = append(arguments, argument)
	}
	return p.finishNode(p.factory.NewGraphicsStatement(method, receiver, implicit, start, end, radius, p.newNodeList(arguments, listPos, p.nodePos), box), pos)
}
