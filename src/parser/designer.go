package parser

import (
	"regexp"
	"strings"
	"unicode/utf8"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/core"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/scanner"
)

var (
	designerVersion     = regexp.MustCompile(`(?i)^VERSION\s+([0-9]+\.[0-9]+)\s*$`)
	designerGUID        = regexp.MustCompile(`^\{[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}\}$`)
	designerNumber      = regexp.MustCompile(`(?i)^[+-]?(?:[0-9]+(?:[.,][0-9]*)?|[.,][0-9]+)(?:[ED][+-]?[0-9]+)?[!#@%&^]?$|^[+-]?&H[0-9A-F]+&?$|^[+-]?&O[0-7]+&?$`)
	designerIndex       = regexp.MustCompile(`^[+-]?[0-9]+$`)
	designerShortcut    = regexp.MustCompile(`^(?:[+^%]+[A-Za-z0-9]|[+^%]*\{[A-Za-z0-9]+\})$`)
	designerQuotedValue = regexp.MustCompile(`^(\$)?("(?:[^"\r\n]|"")*")(?:\s*:\s*([0-9A-Fa-f]+)|\s*;\s*("(?:[^"\r\n]|"")*"))?$`)
)

func validDesignerName(text string) bool {
	first := true
	for _, r := range text {
		if first {
			if r != '_' && !identifiers.IsStart(r) {
				return false
			}
			first = false
		} else if !identifiers.IsContinue(r) {
			return false
		}
	}
	return !first
}

// A property path permits an integer index on each qualified segment. Unlike
// executable member access, its names never participate in name resolution.
func validDesignerPath(text string, indexed bool) bool {
	for {
		text = identifiers.TrimWhitespace(text)
		end := 0
		for end < len(text) {
			r, width := utf8.DecodeRuneInString(text[end:])
			if !identifiers.IsContinue(r) {
				break
			}
			end += width
		}
		if !validDesignerName(text[:end]) {
			return false
		}
		text = identifiers.TrimWhitespace(text[end:])
		if indexed && strings.HasPrefix(text, "(") {
			end = strings.IndexByte(text, ')')
			if end < 0 || !designerIndex.MatchString(identifiers.TrimWhitespace(text[1:end])) {
				return false
			}
			text = identifiers.TrimWhitespace(text[end+1:])
		}
		if text == "" {
			return true
		}
		if text[0] != '.' {
			return false
		}
		text = text[1:]
	}
}

func (p *Parser) isClassExportHeader() bool {
	state := *p.scanner
	state.Comments = nil
	state.SetOnError(nil)
	token := state.Scan(0)
	return token == ast.KindCLASS || token == ast.KindNumericLiteral && state.Scan(0) == ast.KindCLASS
}

func (p *Parser) peekDesignerLine() scanner.DesignerLine {
	state := *p.scanner
	state.Comments = nil
	state.SetOnError(nil)
	return state.RescanDesignerLine()
}

func (p *Parser) consumeDesignerLine() scanner.DesignerLine {
	line := p.scanner.RescanDesignerLine()
	p.nextToken()
	return line
}

func (p *Parser) skipDesignerNewlines() {
	for p.token == ast.KindNEWLINE {
		p.nextToken()
	}
}

func (p *Parser) parseDesignerHeader() *ast.Node {
	pos := p.nodePos
	line := p.consumeDesignerLine()
	version := ""
	if match := designerVersion.FindStringSubmatch(identifiers.TrimWhitespace(line.Text)); match != nil {
		version = match[1]
	} else {
		p.parseErrorAtRange(line.Range, ast.DiagnosticInvalidDeclaration, "Designer export version number expected")
	}
	listPos := p.nodePos
	var components []*ast.Node
	p.skipDesignerNewlines()
	for p.token == ast.KindOBJECT {
		components = append(components, p.parseDesignerProperty(true))
		p.skipDesignerNewlines()
	}
	list := p.newNodeList(components, listPos, p.nodePos)
	var root *ast.Node
	if p.token == ast.KindBEGIN {
		root = p.parseDesignerBlock(false)
	} else {
		p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, "Begin expected after designer export version and component references")
	}
	return p.finishNode(p.factory.NewDesignerHeader(version, list, root), pos)
}

func (p *Parser) parseDesignerBlock(group bool) *ast.Node {
	pos := p.nodePos
	line := p.consumeDesignerLine()
	text := identifiers.TrimWhitespace(line.Text)
	keyword, terminator := "Begin", "End"
	if group {
		keyword, terminator = "BeginProperty", "EndProperty"
	}
	// The keyword token has already selected this production. Keep malformed
	// headers as nodes and recover their bodies rather than discarding the code.
	rest := identifiers.TrimWhitespace(text[len(keyword):])
	name, typeName := "", ""
	if group {
		name = rest
		if index := strings.IndexByte(rest, '{'); index >= 0 {
			name, typeName = identifiers.TrimWhitespace(rest[:index]), identifiers.TrimWhitespace(rest[index:])
		}
		if !validDesignerPath(name, true) || typeName != "" && !designerGUID.MatchString(typeName) {
			p.parseErrorAtRange(line.Range, ast.DiagnosticInvalidDeclaration, "Designer property name, optional index and optional GUID expected")
		}
	} else {
		index := strings.LastIndexFunc(rest, identifiers.IsWhitespace)
		if index >= 0 {
			_, width := utf8.DecodeRuneInString(rest[index:])
			typeName, name = identifiers.TrimWhitespace(rest[:index]), rest[index+width:]
		}
		if !validDesignerName(name) || !designerGUID.MatchString(typeName) && !validDesignerPath(typeName, false) {
			p.parseErrorAtRange(line.Range, ast.DiagnosticInvalidDeclaration, "Designer type and control name expected after Begin")
		}
	}
	listPos := p.nodePos
	var items []*ast.Node
	if p.depth >= 256 {
		p.parseErrorAtRange(line.Range, ast.DiagnosticNestingTooDeep, "Syntax nesting is too deep")
		p.skipDesignerBlock()
	} else {
		p.depth++
		defer p.leaveRecursion()
		for {
			p.skipDesignerNewlines()
			if p.token == ast.KindEndOfFile {
				break
			}
			text := identifiers.TrimWhitespace(p.peekDesignerLine().Text)
			if identifiers.Equal(text, terminator) {
				break
			}
			// Retain the other block's terminator so its owner can consume it.
			if identifiers.Equal(text, "End") || identifiers.Equal(text, "EndProperty") {
				break
			}
			if p.designerCodeBoundary() {
				break
			}
			switch p.token {
			case ast.KindBEGIN:
				if group {
					p.parseErrorAtCurrentToken(ast.DiagnosticInvalidDeclaration, "Control blocks cannot occur inside BeginProperty")
				}
				items = append(items, p.parseDesignerBlock(false))
			case ast.KindBEGINPROPERTY:
				items = append(items, p.parseDesignerBlock(true))
			default:
				items = append(items, p.parseDesignerProperty(false))
			}
		}
	}
	list := p.newNodeList(items, listPos, p.nodePos)
	if p.token != ast.KindEndOfFile && identifiers.Equal(identifiers.TrimWhitespace(p.peekDesignerLine().Text), terminator) {
		p.consumeDesignerLine()
	} else {
		p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, terminator+" expected after designer properties")
	}
	if group {
		return p.finishNode(p.factory.NewDesignerPropertyGroup(name, typeName, list), pos)
	}
	return p.finishNode(p.factory.NewDesignerBlock(typeName, name, list), pos)
}

func (p *Parser) designerCodeBoundary() bool {
	if p.isFunctionStart() || p.isEventDeclarationStart() || p.isDeclareDeclarationStart() || isDefTypeKeyword(p.token) {
		return true
	}
	switch p.token {
	case ast.KindATTRIBUTE, ast.KindOPTION, ast.KindDIM, ast.KindCONST, ast.KindSTATIC, ast.KindPRIVATE, ast.KindPUBLIC, ast.KindFRIEND, ast.KindGLOBAL, ast.KindIMPLEMENTS, ast.KindVERSION, ast.KindTYPE, ast.KindENUM:
		return true
	}
	return p.token == ast.KindEND // End Sub/Function/Property are code boundaries.
}

// At the nesting limit, discard deeper records iteratively while retaining the
// closing record for the caller and stopping before any ordinary module code.
func (p *Parser) skipDesignerBlock() {
	depth := 0
	for {
		p.skipDesignerNewlines()
		if p.token == ast.KindEndOfFile {
			return
		}
		text := identifiers.TrimWhitespace(p.peekDesignerLine().Text)
		if identifiers.Equal(text, "End") || identifiers.Equal(text, "EndProperty") {
			if depth == 0 {
				return
			}
			depth--
		} else if p.designerCodeBoundary() {
			return
		} else if p.token == ast.KindBEGIN || p.token == ast.KindBEGINPROPERTY {
			depth++
		}
		p.consumeDesignerLine()
	}
}

func (p *Parser) parseDesignerProperty(component bool) *ast.Node {
	pos := p.nodePos
	line := p.consumeDesignerLine()
	index := strings.IndexByte(line.Text, '=')
	name := ""
	if index >= 0 {
		name = identifiers.TrimWhitespace(line.Text[:index])
	}
	if !validDesignerPath(name, true) {
		p.parseErrorAtRange(line.Range, ast.DiagnosticInvalidDeclaration, "Designer property name and = expected")
	}
	if component && !identifiers.Equal(name, "Object") {
		p.parseErrorAtRange(line.Range, ast.DiagnosticInvalidDeclaration, "Object component reference expected before designer block")
	}
	start := index + 1
	trimmed := identifiers.TrimWhitespace(line.Text[start:])
	start += strings.Index(line.Text[start:], trimmed)
	end := start + len(trimmed)
	kind := ast.DesignerText
	var values []string
	offset, indirect, valid := "", false, true
	if match := designerQuotedValue.FindStringSubmatch(trimmed); match != nil {
		decode := func(text string) string { return strings.ReplaceAll(text[1:len(text)-1], `""`, `"`) }
		values = []string{decode(match[2])}
		switch {
		case match[3] != "":
			kind, offset, indirect = ast.DesignerResource, match[3], match[1] != ""
		case match[4] != "":
			kind = ast.DesignerComponent
			values = append(values, decode(match[4]))
			valid = match[1] == ""
		default:
			kind, valid = ast.DesignerString, match[1] == ""
		}
	} else if designerNumber.MatchString(trimmed) {
		kind = ast.DesignerNumber
	} else if designerGUID.MatchString(trimmed) {
		kind = ast.DesignerGUID
	} else if designerShortcut.MatchString(trimmed) {
		kind = ast.DesignerShortcut
	} else {
		// Designer-specific named/text values are deliberately opaque. Quoted,
		// numeric, GUID, resource and shortcut forms must match their grammar.
		r, _ := utf8.DecodeRuneInString(trimmed)
		valid = identifiers.IsStart(r) || r == '_'
		valid = valid && !strings.ContainsAny(trimmed, "\"{}")
	}
	if component {
		valid = valid && (kind == ast.DesignerString || kind == ast.DesignerComponent)
	}
	valueRange := core.NewTextRange(line.Range.Pos()+start, line.Range.Pos()+end)
	if !valid {
		p.parseErrorAtRange(valueRange, ast.DiagnosticExpressionExpected, "Designer property value expected")
	}
	value := p.finishNodeWithEnd(p.factory.NewDesignerValue(p.scanner.Input[valueRange.Pos():valueRange.End()], kind, values, offset, indirect), valueRange.Pos(), valueRange.End())
	return p.finishNode(p.factory.NewDesignerProperty(name, value), pos)
}
