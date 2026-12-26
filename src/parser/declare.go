package parser

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/preprocessor"
)

func (p *Parser) isDeclareDeclarationStart() bool {
	switch p.token {
	case ast.KindDECLARE:
		return true
	case ast.KindPUBLIC, ast.KindPRIVATE, ast.KindFRIEND, ast.KindGLOBAL, ast.KindSTATIC:
		return p.lookAheadToken() == ast.KindDECLARE
	}
	return false
}

func (p *Parser) parseDeclareString(part string) *ast.Node {
	if p.token != ast.KindStringLiteral {
		p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, part+" requires a string literal")
		return p.finishNodeWithEnd(p.factory.NewStringLiteral(""), p.nodePos, p.nodePos)
	}
	node := p.parsePrimaryExpression()
	if node.AsStringLiteral().Text == "" {
		p.parseErrorAtNode(node, ast.DiagnosticInvalidDeclaration, part+" cannot be empty")
	}
	return node
}

func (p *Parser) parseDeclareDeclaration() *ast.Node {
	pos := p.nodePos
	modifiers := p.parseVisibility()
	if p.token == ast.KindSTATIC {
		modifiers |= ast.ModifierStatic
		p.nextToken()
	}
	p.parseExpected(ast.KindDECLARE)
	var ptrSafe *ast.Node
	if p.token == ast.KindPTRSAFE {
		ptrSafe = p.parseTokenNode()
		if p.preprocessing.Profile.Language != preprocessor.VBA7 {
			p.parseErrorAtNode(ptrSafe, ast.DiagnosticInvalidDeclaration, "Declare PtrSafe requires VBA7")
		}
	}
	var keyword *ast.Node
	if p.token == ast.KindSUB || p.token == ast.KindFUNCTION {
		keyword = p.parseTokenNode()
	} else {
		p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, "Declare requires Function or Sub")
		keyword = p.finishNodeWithEnd(p.factory.NewToken(ast.KindFUNCTION), p.nodePos, p.nodePos)
	}
	name := p.parseDeclaredName()
	if keyword.Kind == ast.KindSUB && name.AsIdentifier().TypeHint != ast.KindNONE {
		p.parseErrorAtNode(name, ast.DiagnosticInvalidDeclaration, "Declare Sub names cannot have type characters")
	}
	p.parseExpected(ast.KindLIB)
	library := p.parseDeclareString("Lib")
	var alias *ast.Node
	if p.token == ast.KindALIAS {
		p.nextToken()
		alias = p.parseDeclareString("Alias")
	}
	var parameters *ast.NodeList
	if p.token == ast.KindLPAREN {
		p.nextToken()
		parameters = p.parseDelimitedList(ast.KindRPAREN, true, func() *ast.Node {
			param := p.parseParameterWorker(true)
			if typ := param.AsParameterDeclaration().Type; typ != nil && typ.AsTypeReference().Length != nil {
				p.parseErrorAtNode(param, ast.DiagnosticInvalidParameter, "Declare parameters cannot use fixed-length strings")
			}
			return param
		})
		p.parseExpected(ast.KindRPAREN)
		p.validateParameters(parameters)
	}
	resultType := p.parseTypeAnnotation(false)
	if resultType != nil && (keyword.Kind == ast.KindSUB || resultType.AsTypeReference().IsArray || resultType.AsTypeReference().Length != nil) {
		p.parseErrorAtNode(resultType, ast.DiagnosticInvalidDeclaration, "Declare Sub has no return type; Declare Function cannot return arrays or fixed-length strings")
	}
	node := p.finishNode(p.factory.NewDeclareDeclaration(modifiers, ptrSafe, keyword, name, library, alias, parameters, resultType), pos)
	if modifiers != ast.ModifierNone && modifiers != ast.ModifierPublic && modifiers != ast.ModifierPrivate {
		p.parseErrorAtNode(node, ast.DiagnosticInvalidDeclaration, "Declare permits only Public or Private visibility")
	}
	if p.seenProcedure {
		p.parseErrorAtNode(node, ast.DiagnosticInvalidDeclaration, "Declare declarations must precede procedures")
	}
	return node
}
