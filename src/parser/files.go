package parser

import "sihlfall.ch/vambas-vai/ast"

func (p *Parser) fileNumber() *ast.Node {
	if p.token == ast.KindHASH {
		p.nextToken()
	}
	return p.parseExpression()
}
func (p *Parser) fileStatementEnd() bool {
	return p.token == ast.KindEndOfFile || p.token == ast.KindNEWLINE || p.token == ast.KindCOLON || p.token == ast.KindELSE
}
func (p *Parser) fileAccess() uint8 {
	var access uint8
	if p.token == ast.KindREAD {
		access = 1
		p.nextToken()
	}
	if p.token == ast.KindWRITE {
		access |= 2
		p.nextToken()
	}
	if access == 0 {
		p.parseErrorAtCurrentToken(ast.DiagnosticUnsupportedSyntax, "Expected Read, Write or Read Write")
	}
	return access
}
func (p *Parser) parseFileStatement() *ast.Node {
	pos, token := p.nodePos, p.token
	p.nextToken()
	n := &ast.FileStatement{Newline: true}
	kind := ast.KindOpenStatement
	switch token {
	case ast.KindNAME:
		kind = ast.KindNameStatement
		n.Path = p.parseExpression()
		p.parseExpected(ast.KindAS)
		n.Destination = p.parseExpression()
	case ast.KindOPEN:
		n.Path = p.parseExpression()
		n.Mode = ast.KindRANDOM
		if p.token == ast.KindFOR {
			p.nextToken()
			n.Mode = p.token
			if n.Mode != ast.KindINPUT && n.Mode != ast.KindOUTPUT && n.Mode != ast.KindAPPEND && n.Mode != ast.KindBINARY && n.Mode != ast.KindRANDOM {
				p.parseErrorAtCurrentToken(ast.DiagnosticUnsupportedSyntax, "Open supports For Input, Output, Append, Binary or Random")
			}
			p.nextToken()
		}
		if p.token == ast.KindACCESS {
			p.nextToken()
			n.Access = p.fileAccess()
		}
		if p.token == ast.KindSHARED {
			p.nextToken()
		} else if p.token == ast.KindLOCK {
			p.nextToken()
			n.Deny = p.fileAccess()
		}
		p.parseExpected(ast.KindAS)
		n.Number = p.fileNumber()
		if p.token == ast.KindLEN {
			p.nextToken()
			p.parseExpected(ast.KindEQ)
			n.RecordLength = p.parseExpression()
		}
	case ast.KindLOCK, ast.KindUNLOCK:
		kind = ast.KindLockStatement
		if token == ast.KindUNLOCK {
			kind = ast.KindUnlockStatement
		}
		n.Number = p.fileNumber()
		if p.token == ast.KindCOMMA {
			n.HasRange = true
			p.nextToken()
			if p.token != ast.KindTO {
				n.Position = p.parseExpression()
			}
			if p.token == ast.KindTO {
				p.nextToken()
				n.RangeEnd = p.parseExpression()
			}
		}
	case ast.KindSEEK:
		kind = ast.KindSeekStatement
		n.Number = p.fileNumber()
		p.parseExpected(ast.KindCOMMA)
		n.Position = p.parseExpression()
	case ast.KindGET, ast.KindPUT:
		kind = ast.KindGetStatement
		if token == ast.KindPUT {
			kind = ast.KindPutStatement
		}
		n.Number = p.fileNumber()
		p.parseExpected(ast.KindCOMMA)
		if p.token != ast.KindCOMMA {
			n.Position = p.parseExpression()
		}
		p.parseExpected(ast.KindCOMMA)
		n.Target = p.parseLExpression()
	case ast.KindCLOSE:
		kind = ast.KindCloseStatement
		listPos := p.nodePos
		var values []*ast.Node
		if !p.fileStatementEnd() {
			for {
				values = append(values, p.fileNumber())
				if p.token != ast.KindCOMMA {
					break
				}
				p.nextToken()
			}
		}
		n.Values = p.newNodeList(values, listPos, p.nodePos)
	case ast.KindPRINT:
		kind = ast.KindPrintStatement
		p.parseExpected(ast.KindHASH)
		n.Number = p.parseExpression()
		p.parseExpected(ast.KindCOMMA)
		listPos := p.nodePos
		var values []*ast.Node
		for !p.fileStatementEnd() {
			before := p.scanner.TokenStart()
			n.Newline = true
			switch p.token {
			case ast.KindCOMMA, ast.KindSEMICOLON:
				if p.token == ast.KindCOMMA {
					n.PrintItems = append(n.PrintItems, ast.FilePrintItem{Kind: ast.KindCOMMA})
				}
				p.nextToken()
				n.Newline = false
			case ast.KindTAB, ast.KindSPC:
				item := ast.FilePrintItem{Kind: p.token}
				p.nextToken()
				if p.token == ast.KindLPAREN || item.Kind == ast.KindSPC {
					p.parseExpected(ast.KindLPAREN)
					item.Value = p.parseExpression()
					p.parseExpected(ast.KindRPAREN)
					values = append(values, item.Value)
				}
				n.PrintItems = append(n.PrintItems, item)
			default:
				value := p.parseExpression()
				values = append(values, value)
				n.PrintItems = append(n.PrintItems, ast.FilePrintItem{Value: value})
			}
			if p.scanner.TokenStart() == before {
				break
			}
		}
		n.Values = p.newNodeList(values, listPos, p.nodePos)
	case ast.KindWRITE, ast.KindINPUT:
		kind = ast.KindWriteStatement
		if token == ast.KindINPUT {
			kind = ast.KindInputStatement
		}
		p.parseExpected(ast.KindHASH)
		n.Number = p.parseExpression()
		p.parseExpected(ast.KindCOMMA)
		listPos := p.nodePos
		var values []*ast.Node
		if token == ast.KindINPUT || !p.fileStatementEnd() {
			for {
				if token == ast.KindINPUT {
					values = append(values, p.parseLExpression())
				} else {
					values = append(values, p.parseExpression())
				}
				if p.token != ast.KindCOMMA && (token != ast.KindWRITE || p.token != ast.KindSEMICOLON) {
					break
				}
				p.nextToken()
				if token == ast.KindWRITE && p.fileStatementEnd() {
					n.Newline = false
					break
				}
			}
		}
		n.Values = p.newNodeList(values, listPos, p.nodePos)
	default:
		kind = ast.KindLineInputStatement
		if token != ast.KindLINE_INPUT {
			p.parseExpected(ast.KindINPUT)
		}
		p.parseExpected(ast.KindHASH)
		n.Number = p.parseExpression()
		p.parseExpected(ast.KindCOMMA)
		n.Target = p.parseLExpression()
	}
	if !p.fileStatementEnd() {
		p.parseErrorAtCurrentToken(ast.DiagnosticUnsupportedSyntax, "Unsupported file-statement clause or Print output separator")
		p.recoverStatement()
	}
	return p.finishNode(p.factory.NewFileStatement(kind, n), pos)
}
