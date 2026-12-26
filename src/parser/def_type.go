package parser

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/preprocessor"
)

func isDefTypeKeyword(kind ast.Kind) bool { return kind >= ast.KindDEFBOOL && kind <= ast.KindDEFVAR }

func (p *Parser) parseDefTypeStatement(module bool) *ast.Node {
	pos := p.nodePos
	keyword := p.parseTokenNode()
	if !module || p.seenProcedure || p.seenModuleDeclaration {
		p.parseErrorAtNode(keyword, ast.DiagnosticInvalidDeclaration, "DefType directives must precede declarations at module level")
	}
	profile := p.preprocessing.Profile
	if keyword.Kind == ast.KindDEFLNGLNG && (profile.Language != preprocessor.VBA7 || profile.PointerBits != 64) || keyword.Kind == ast.KindDEFLNGPTR && profile.Language != preprocessor.VBA7 {
		p.parseErrorAtNode(keyword, ast.DiagnosticInvalidDeclaration, "DefLngLng requires 64-bit VBA7; DefLngPtr requires VBA7")
	}
	listPos := p.nodePos
	var ranges []*ast.Node
	for {
		rangePos := p.nodePos
		letter := func() *ast.Node {
			if p.token != ast.KindIdentifier {
				p.parseErrorAtCurrentToken(ast.DiagnosticIdentifierExpected, "A single ASCII letter is required in a DefType range")
				return p.createMissingIdentifier()
			}
			n := p.parseIdentifier()
			if _, valid := ast.DefLetter(n); !valid {
				p.parseErrorAtNode(n, ast.DiagnosticInvalidDeclaration, "A single ASCII letter is required in a DefType range")
			}
			return n
		}
		first := letter()
		var last *ast.Node
		if p.token == ast.KindMINUS {
			p.nextToken()
			last = letter()
		}
		rangeNode := p.finishNode(p.factory.NewLetterRange(first, last), rangePos)
		low, high, _, valid := rangeNode.AsLetterRange().Bounds()
		if module && valid {
			mask := (uint32(1)<<uint(high-low+1) - 1) << uint(low)
			if p.defLetters&mask != 0 {
				p.parseErrorAtNode(rangeNode, ast.DiagnosticInvalidDeclaration, "DefType letter ranges must not overlap")
			}
			p.defLetters |= mask
		}
		ranges = append(ranges, rangeNode)
		if p.token != ast.KindCOMMA {
			break
		}
		p.nextToken()
	}
	return p.finishNode(p.factory.NewDefTypeStatement(keyword, p.newNodeList(ranges, listPos, p.nodePos)), pos)
}
