package parser

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/core"
)

func (p *Parser) parseOptionCompare(pos int, module bool) *ast.Node {
	p.nextToken() // Compare
	mode := ast.CompareBinary
	switch p.token {
	case ast.KindBINARY:
		p.nextToken()
	case ast.KindTEXT:
		mode = ast.CompareText
		p.nextToken()
	case ast.KindDATABASE:
		mode = ast.CompareDatabase
		p.nextToken()
	default:
		p.parseErrorAtCurrentToken(ast.DiagnosticInvalidDeclaration, "Option Compare requires Binary, Text, or Database")
		p.recoverStatement()
	}
	if !module || p.seenProcedure {
		p.parseErrorAtRange(core.NewTextRange(pos, p.nodePos), ast.DiagnosticInvalidDeclaration, "Option Compare must appear before procedures at module level")
	}
	if module && p.seenOptionCompare {
		p.parseErrorAtRange(core.NewTextRange(pos, p.nodePos), ast.DiagnosticInvalidDeclaration, "Duplicate Option Compare statement")
	}
	if module {
		p.seenOptionCompare = true
	}
	return p.finishNode(p.factory.NewOptionCompareStatement(mode), pos)
}
