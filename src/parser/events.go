package parser

import (
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/preprocessor"
)

func (p *Parser) isEventDeclarationStart() bool {
	switch p.token {
	case ast.KindEVENT:
		return true
	case ast.KindPUBLIC, ast.KindPRIVATE, ast.KindFRIEND, ast.KindGLOBAL, ast.KindSTATIC:
		return p.lookAheadToken() == ast.KindEVENT
	}
	return false
}

func (p *Parser) parseEventDeclaration() *ast.Node {
	pos := p.nodePos
	modifiers := p.parseVisibility()
	if p.token == ast.KindSTATIC {
		modifiers |= ast.ModifierStatic
		p.nextToken()
	}
	p.parseExpected(ast.KindEVENT)
	name := p.parseDeclaredName()
	var parameters *ast.NodeList
	if p.token == ast.KindLPAREN {
		parameters = p.parseParameterList()
		for _, node := range parameters.Nodes {
			param := node.AsParameterDeclaration()
			if param.Modifiers&(ast.ParameterOptional|ast.ParameterParamArray) != 0 || param.Initializer != nil {
				p.parseErrorAtNode(node, ast.DiagnosticInvalidParameter, "Event parameters cannot be Optional, ParamArray, or have defaults")
			}
		}
	}
	if strings.Contains(name.AsIdentifier().Text, "_") || name.AsIdentifier().TypeHint != ast.KindNONE {
		p.parseErrorAtNode(name, ast.DiagnosticInvalidDeclaration, "Event names cannot contain underscores or type characters")
	}
	node := p.finishNode(p.factory.NewEventDeclaration(modifiers, name, parameters), pos)
	if modifiers != ast.ModifierNone && modifiers != ast.ModifierPublic {
		p.parseErrorAtNode(node, ast.DiagnosticInvalidDeclaration, "Event declarations permit only Public visibility")
	}
	if p.seenProcedure {
		p.parseErrorAtNode(node, ast.DiagnosticInvalidDeclaration, "Event declarations must precede procedures")
	}
	return node
}

func (p *Parser) parseRaiseEventStatement() *ast.Node {
	pos := p.nodePos
	p.nextToken()
	name := p.parseDeclarationName()
	var arguments *ast.NodeList
	if p.token == ast.KindLPAREN {
		p.nextToken()
		// VB6 also accepts empty parentheses for an argumentless raise.
		// MS-VBAL 5.4.2.20 requires an expression inside the parentheses.
		allowEmpty := p.preprocessing.Profile.Language == preprocessor.VB6
		arguments = p.parseDelimitedList(ast.KindRPAREN, allowEmpty, p.parseExpression)
		p.parseExpected(ast.KindRPAREN)
	}
	return p.finishNode(p.factory.NewRaiseEventStatement(name, arguments), pos)
}
