package parser

import (
	"sort"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/core"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/internal/vbadate"
	"sihlfall.ch/vambas-vai/preprocessor"
	"sihlfall.ch/vambas-vai/scanner"
)

type Parser struct {
	ConditionalCompilation preprocessor.Options
	interactive            bool
	originalText           string
	preprocessing          preprocessor.Result
	prepared               bool
	scanner                *scanner.ScannerState
	factory                ast.NodeFactory
	token                  ast.Kind
	previousToken          ast.Kind
	tokenValue             string
	nodePos                int
	insideSingleLineIf     bool
	depth                  int
	diagnostics            []*ast.Diagnostic
	hasParseError          bool
	seenProcedure          bool
	seenOptionExplicit     bool
	seenOptionPrivate      bool
	seenOptionBase         bool
	seenOptionCompare      bool
	seenModuleDeclaration  bool
	defLetters             uint32
	seenClassHeader        bool
	pendingNext            bool // A comma in Next inner, outer closes another For.
	nodeSlicePool          core.Pool[*ast.Node]
	identifiers            map[string]string
}

func (p *Parser) internIdentifier(text string) string {
	if value, ok := p.identifiers[text]; ok {
		return value
	}
	if p.identifiers == nil {
		p.identifiers = make(map[string]string)
	}
	p.identifiers[text] = text
	return text
}

func (p *Parser) nextTokenWithFlags(flags scanner.ScanFlags) {
	p.previousToken = p.token
	p.token = p.scanner.Scan(flags)
	p.tokenValue = p.scanner.TokenValue
	p.nodePos = p.scanner.TokenFullStart()
}

func (p *Parser) nextToken() { p.nextTokenWithFlags(scanner.ScanFlagNone) }

func (p *Parser) parseTokenNode() *ast.Node {
	pos, kind := p.nodePos, p.token
	p.nextToken()
	return p.finishNode(p.factory.NewToken(kind), pos)
}

func (p *Parser) parseIdentifier() *ast.Node {
	return p.parseIdentifierWorker(false)
}

func (p *Parser) parseIdentifierWorker(unrestricted bool) *ast.Node {
	if p.token == ast.KindL_SQUARE_BRACKET {
		return p.parseBracketedIdentifier()
	}
	if !isIdentifierToken(p.token) && !(unrestricted && isUnrestrictedIdentifierToken(p.token)) {
		p.parseErrorAtCurrentToken(ast.DiagnosticIdentifierExpected, "Identifier expected")
		return p.createMissingIdentifier()
	}
	pos := p.nodePos
	text := p.tokenValue
	if p.token != ast.KindIdentifier {
		text = p.scanner.Input[p.scanner.TokenStart():p.scanner.TokenEnd()]
	}
	node := p.factory.NewIdentifier(p.internIdentifier(text))
	if len(text) > 0 && text[len(text)-1] == '$' {
		node.AsIdentifier().TypeHint = ast.KindDOLLAR
	}
	p.nextToken()
	if name := node.AsIdentifier(); name.TypeHint == ast.KindNONE {
		// Equal full/token starts mean that the character immediately follows
		// the identifier, rather than being separated by trivia.
		if p.nodePos == p.scanner.TokenStart() && p.isReferenceTypeHint() {
			name.Text += typeHintText(p.token)
			name.TypeHint = p.token
			p.nextToken()
		}
	}
	return p.finishNode(node, pos)
}

func (p *Parser) parseMeExpression() *ast.Expression {
	pos := p.nodePos
	p.nextToken()
	return p.finishNode(p.factory.NewMeExpression(), pos)
}

func (p *Parser) parseLExpression() *ast.Expression {
	return p.parseLeftHandSideExpressionOrHigher(false)
}

func (p *Parser) parsePrimaryExpression() *ast.Expression {
	pos := p.nodePos
	if p.isInputExpressionStart() {
		return p.parseInputExpression()
	}
	switch p.token {
	case ast.KindLPAREN:
		p.nextToken()
		inner := p.parseExpression()
		p.parseExpected(ast.KindRPAREN)
		return p.finishNode(p.factory.NewParenthesizedExpression(inner), pos)
	case ast.KindHASH:
		p.token = p.scanner.ReScanDateLiteral()
		p.tokenValue = p.scanner.TokenValue
		node := p.factory.NewDateLiteral(p.tokenValue)
		node.AsDateLiteral().TokenFlags = p.scanner.TokenFlags()
		if p.scanner.TokenFlags()&ast.TokenFlagsUnterminated == 0 {
			if _, err := vbadate.ParseLiteral(p.tokenValue); err != nil {
				p.parseErrorAtCurrentToken(ast.DiagnosticInvalidDate, err.Error())
			}
		}
		p.nextToken()
		return p.finishNode(node, pos)
	case ast.KindIdentifier, ast.KindL_SQUARE_BRACKET:
		return p.parseIdentifier()
	case ast.KindNumericLiteral:
		node := p.factory.NewNumericLiteral(p.tokenValue)
		node.AsNumericLiteral().TokenFlags = p.scanner.TokenFlags()
		end := p.scanner.TokenEnd()
		p.nextToken()
		if suffix := typeHintText(p.token); suffix != "" && p.token != ast.KindDOLLAR && p.scanner.TokenStart() == end {
			node.AsNumericLiteral().Text += suffix
			p.nextToken()
		}
		return p.finishNode(node, pos)
	case ast.KindStringLiteral:
		node := p.factory.NewStringLiteral(p.tokenValue)
		node.AsStringLiteral().TokenFlags = p.scanner.TokenFlags()
		p.nextToken()
		return p.finishNode(node, pos)
	case ast.KindTRUE, ast.KindFALSE, ast.KindNOTHING, ast.KindEMPTY, ast.KindNULL:
		return p.parseTokenNode()
	case ast.KindME:
		return p.parseMeExpression()
	case ast.KindNEW:
		return p.parseNewExpression()
	case ast.KindDOT, ast.KindEXCLAMATIONPOINT:
		// Start an omitted-receiver access with one member. Subsequent suffixes
		// belong to the usual member/call loop, which knows statement context.
		operator := p.parseTokenNode()
		name := p.parseIdentifierWorker(true)
		return p.finishNode(p.factory.NewPropertyAccessExpression(nil, operator, name), pos)
	default:
		if isIdentifierToken(p.token) {
			return p.parseIdentifier()
		}
		p.parseErrorAtCurrentToken(ast.DiagnosticExpressionExpected, "Expression expected")
		return p.createMissingIdentifier()
	}
}

// Precedence climbing follows typescript-go, with VBA's operator levels. In
// particular Not binds below comparisons, and exponentiation binds above signs.
func binaryPrecedence(kind ast.Kind) int {
	switch kind {
	case ast.KindIMP:
		return 1
	case ast.KindEQV:
		return 2
	case ast.KindXOR:
		return 3
	case ast.KindOR:
		return 4
	case ast.KindAND:
		return 5
	case ast.KindEQ, ast.KindNEQ, ast.KindLT, ast.KindLEQ, ast.KindGT, ast.KindGEQ, ast.KindIS, ast.KindLIKE:
		return 7
	case ast.KindAMPERSAND:
		return 8
	case ast.KindPLUS, ast.KindMINUS:
		return 9
	case ast.KindMOD:
		return 10
	case ast.KindINTDIV:
		return 11
	case ast.KindMULT, ast.KindDIV:
		return 12
	case ast.KindPOW:
		return 14
	default:
		return -1
	}
}

func (p *Parser) parseUnaryExpressionOrHigher() *ast.Expression {
	pos, operator := p.nodePos, p.token
	switch operator {
	case ast.KindTYPEOF:
		return p.parseTypeOfExpression()
	case ast.KindPLUS, ast.KindMINUS, ast.KindNOT:
		p.nextToken()
		precedence := 13
		if operator == ast.KindNOT {
			precedence = 6
		}
		operand := p.parseBinaryExpressionOrHigher(precedence)
		return p.finishNode(p.factory.NewPrefixUnaryExpression(operator, operand), pos)
	default:
		return p.parseLeftHandSideExpressionOrHigher(false)
	}
}

func (p *Parser) parseBinaryExpressionOrHigher(minimum int) *ast.Expression {
	if !p.enterRecursion() {
		return p.createMissingIdentifier()
	}
	defer p.leaveRecursion()
	left := p.parseUnaryExpressionOrHigher()
	for {
		precedence := binaryPrecedence(p.token)
		if precedence < minimum {
			break
		}
		pos := left.Pos()
		operator := p.parseTokenNode()
		// VBA binary operators, including exponentiation, associate left to right.
		right := p.parseBinaryExpressionOrHigher(precedence + 1)
		left = p.finishNode(p.factory.NewBinaryExpression(left, operator, right), pos)
	}
	return left
}

func (p *Parser) parseExpression() *ast.Expression { return p.parseBinaryExpressionOrHigher(0) }

func (p *Parser) parseGotoStatement() *ast.Statement {
	pos := p.nodePos
	p.nextToken()
	return p.parseGotoTarget(pos)
}

func (p *Parser) parseGotoTarget(pos int) *ast.Statement {
	if p.token == ast.KindMINUS || p.token == ast.KindNumericLiteral {
		numberPos, minus := p.nodePos, p.token == ast.KindMINUS
		if minus {
			p.nextToken()
		}
		var number *ast.Node
		if p.token == ast.KindNumericLiteral {
			number = p.factory.NewLineNumber(p.tokenValue, minus)
			p.nextToken()
			p.finishNode(number, numberPos)
		} else {
			p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, "Line number expected")
			number = p.finishNodeWithEnd(p.factory.NewLineNumber("", minus), p.nodePos, p.nodePos)
		}
		return p.finishNode(p.factory.NewGotoStatement(number, nil), pos)
	}
	label := p.parseIdentifier()
	return p.finishNode(p.factory.NewGotoStatement(nil, label), pos)
}

func (p *Parser) parseIfStatementRemainingMultiline(condition *ast.Expression, pos int) *ast.Statement {
	if !p.enterRecursion() {
		return p.finishNode(p.factory.NewIfStatement(condition, p.emptyBlock(), nil), pos)
	}
	defer p.leaveRecursion()
	thenStatement := p.parseBlock(pcIfStatements)
	var elseStatement *ast.Node
	if p.token == ast.KindELSEIF {
		elsePos := p.nodePos
		p.nextToken()
		innerCondition := p.parseExpression()
		p.parseExpected(ast.KindTHEN)
		// MS-VBAL 5.4.2.8 also permits the ElseIf body to start on this line.
		elseStatement = p.parseIfStatementRemainingMultiline(innerCondition, elsePos)
	} else {
		if p.token == ast.KindELSE {
			p.nextToken()
			p.parseEndOfStatement()
			elseStatement = p.parseBlock(pcIfStatements)
		}
		if p.token == ast.KindEND && p.lookAheadToken() == ast.KindIF {
			p.nextToken()
			p.nextToken()
		} else {
			p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, "End If expected")
		}
	}
	return p.finishNode(p.factory.NewIfStatement(condition, thenStatement, elseStatement), pos)
}

func (p *Parser) parseIfStatementRemainingSingleline(condition *ast.Expression, pos int) *ast.Statement {
	saved := p.insideSingleLineIf
	p.insideSingleLineIf = true
	defer func() { p.insideSingleLineIf = saved }()
	thenStatement := p.parseBlock(pcSingleLineStatements)
	var elseStatement *ast.Node
	if p.token == ast.KindELSE {
		p.nextToken()
		elseStatement = p.parseBlock(pcSingleLineStatements)
	} else if len(thenStatement.AsBlock().Statements.Nodes) == 0 {
		// MS-VBAL 5.4.2.9 permits an empty Then only with an Else clause.
		p.parseErrorAtCurrentToken(ast.DiagnosticStatementExpected, "Statement expected")
	}
	return p.finishNode(p.factory.NewIfStatement(condition, thenStatement, elseStatement), pos)
}

func (p *Parser) parseIfStatement() *ast.Statement {
	if !p.enterRecursion() {
		return nil
	}
	defer p.leaveRecursion()
	pos := p.nodePos
	p.nextToken()
	condition := p.parseExpression()
	p.parseExpected(ast.KindTHEN)
	if p.token == ast.KindNEWLINE {
		if p.insideSingleLineIf {
			p.parseErrorAtCurrentToken(ast.DiagnosticUnsupportedSyntax, "A multiline If cannot appear inside a single-line If")
			return p.finishNode(p.factory.NewIfStatement(condition, p.emptyBlock(), nil), pos)
		}
		p.nextToken()
		return p.parseIfStatementRemainingMultiline(condition, pos)
	}
	// A leading colon belongs to the single-line branch (MS-VBAL 5.4.2.9).
	return p.parseIfStatementRemainingSingleline(condition, pos)
}

func (p *Parser) parseLetStatement() *ast.Statement {
	pos := p.nodePos
	if p.token == ast.KindLET {
		p.nextToken()
	}
	left := p.parseLExpression()
	p.parseExpected(ast.KindEQ)
	right := p.parseExpression()
	return p.finishNode(p.factory.NewLetStatement(left, right), pos)
}

func (p *Parser) parseMainStatement() *ast.Statement {
	if p.isAlignAssignmentStart() {
		return p.parseAlignAssignment()
	}
	if isDefTypeKeyword(p.token) {
		return p.parseDefTypeStatement(false)
	}
	isRuntimeName := p.token == ast.KindIdentifier && (identifiers.Equal(p.tokenValue, "Beep") || identifiers.Equal(p.tokenValue, "Load") || identifiers.Equal(p.tokenValue, "Unload"))
	if p.isDeclareDeclarationStart() {
		node := p.parseDeclareDeclaration()
		p.parseErrorAtNode(node, ast.DiagnosticInvalidDeclaration, "Declare declarations are only valid at module level")
		return node
	}
	if p.isEventDeclarationStart() {
		node := p.parseEventDeclaration()
		p.parseErrorAtNode(node, ast.DiagnosticInvalidDeclaration, "Event declarations are only valid at module level")
		return node
	}
	if p.token == ast.KindRAISEEVENT {
		return p.parseRaiseEventStatement()
	}
	// Statement keywords remain contextual names, including function and
	// Property Get result assignments such as Load = True.
	if isRuntimeName || p.token == ast.KindERROR || p.token == ast.KindSEEK || p.token == ast.KindGET || p.token == ast.KindPUT || p.token == ast.KindWRITE || p.token == ast.KindINPUT || p.token == ast.KindLOCK || p.token == ast.KindUNLOCK || p.token == ast.KindNAME {
		state := *p.scanner
		state.SetOnError(nil)
		next := state.Scan(0)
		if typeHintText(next) != "" {
			next = state.Scan(0)
		}
		if next == ast.KindEQ {
			return p.parseAssignmentOrCallStatement()
		}
	}
	if p.token == ast.KindSTOP || isRuntimeName {
		return p.parseRuntimeStatement()
	}
	if p.isMidAssignment() {
		return p.parseMidAssignment()
	}
	if p.isDebugPrintStart() {
		return p.parseDebugPrintStatement()
	}
	if p.isInputExpressionStart() {
		return p.parseAssignmentOrCallStatement()
	}
	if p.token == ast.KindPRINT && p.lookAheadToken() != ast.KindHASH {
		return p.parseAssignmentOrCallStatement()
	}
	if p.token == ast.KindIdentifier && identifiers.Equal(p.scanner.TokenValue, "Line") && p.lookAheadToken() == ast.KindINPUT {
		return p.parseFileStatement()
	}
	switch p.token {
	case ast.KindERASE:
		pos := p.nodePos
		p.nextToken()
		listPos := p.nodePos
		var expressions []*ast.Node
		for {
			expressions = append(expressions, p.parseExpression())
			if p.token != ast.KindCOMMA {
				break
			}
			p.nextToken()
		}
		return p.finishNode(p.factory.NewEraseStatement(p.newNodeList(expressions, listPos, p.nodePos)), pos)
	case ast.KindOPEN, ast.KindCLOSE, ast.KindPRINT, ast.KindSEEK, ast.KindGET, ast.KindPUT, ast.KindWRITE, ast.KindINPUT, ast.KindLOCK, ast.KindUNLOCK, ast.KindNAME:
		return p.parseFileStatement()
	case ast.KindLINE_INPUT:
		return p.parseFileStatement()
	case ast.KindFOR:
		return p.parseForStatement()
	case ast.KindDO:
		return p.parseDoStatement()
	case ast.KindWHILE:
		return p.parseWhileStatement()
	case ast.KindSELECT:
		return p.parseSelectStatement()
	case ast.KindWITH:
		return p.parseWithStatement()
	case ast.KindSET:
		return p.parseSetStatement()
	case ast.KindREDIM:
		return p.parseReDimStatement()
	case ast.KindEXIT:
		return p.parseExitStatement()
	case ast.KindEND:
		if !p.isEndBlock() {
			pos := p.nodePos
			p.nextToken()
			return p.finishNode(p.factory.NewToken(ast.KindEndStatement), pos)
		}
		p.parseErrorAtCurrentToken(ast.DiagnosticStatementExpected, "Unexpected block terminator")
		p.nextToken()
		p.recoverStatement()
		return nil
	case ast.KindNumericLiteral, ast.KindMINUS:
		if p.insideSingleLineIf {
			return p.parseGotoTarget(p.nodePos)
		}
		p.parseErrorAtCurrentToken(ast.DiagnosticStatementExpected, "Unexpected numeric statement")
		p.nextToken()
		p.recoverStatement()
		return nil
	case ast.KindIF:
		return p.parseIfStatement()
	case ast.KindLET:
		return p.parseLetStatement()
	case ast.KindCALL:
		return p.parseCallStatement()
	case ast.KindIdentifier, ast.KindME, ast.KindL_SQUARE_BRACKET, ast.KindDOT, ast.KindEXCLAMATIONPOINT:
		if p.isSpacedGosub() {
			pos := p.nodePos
			p.nextToken()
			node := p.parseGotoStatement()
			node.Kind = ast.KindGosubStatement
			node.Loc = core.NewTextRange(pos, node.End())
			return node
		}
		return p.parseAssignmentOrCallStatement()
	case ast.KindGOTO, ast.KindGOSUB:
		gosub := p.token == ast.KindGOSUB
		node := p.parseGotoStatement()
		if gosub {
			node.Kind = ast.KindGosubStatement
		}
		return node
	case ast.KindRETURN:
		pos := p.nodePos
		p.nextToken()
		return p.finishNode(p.factory.NewGosubReturnStatement(), pos)
	case ast.KindRESUME:
		return p.parseResumeStatement()
	case ast.KindERROR:
		pos := p.nodePos
		p.nextToken()
		return p.finishNode(p.factory.NewErrorStatement(p.parseExpression()), pos)
	case ast.KindON:
		return p.parseOnGotoStatement()
	case ast.KindDIM, ast.KindSTATIC, ast.KindCONST, ast.KindPRIVATE, ast.KindPUBLIC, ast.KindFRIEND, ast.KindGLOBAL:
		return p.parseVariableStatement(false)
	case ast.KindOPTION:
		return p.parseModuleOption(false)
	case ast.KindATTRIBUTE:
		return p.parseAttributeStatement()
	default:
		if isIdentifierToken(p.token) {
			return p.parseAssignmentOrCallStatement()
		}
		p.parseErrorAtCurrentToken(ast.DiagnosticStatementExpected, "Statement expected; this syntax may not be supported yet")
		if !p.isRecoveryBoundary() {
			p.nextToken()
			p.recoverStatement()
		}
		return nil
	}
}

func (p *Parser) ParseBlockStatement() *ast.Statement {
	pos := p.nodePos
	var number, label *ast.Node
	if p.token == ast.KindLineNumber {
		number = p.factory.NewLineNumber(p.tokenValue, false)
		numberPos := p.nodePos
		p.nextToken()
		p.finishNode(number, numberPos)
	}
	if p.token == ast.KindIdentifierLabel {
		labelPos := p.nodePos
		label = p.factory.NewIdentifier(p.tokenValue)
		p.nextToken()
		p.finishNode(label, labelPos)
		p.parseExpected(ast.KindCOLON)
	} else if number != nil && p.token == ast.KindCOLON {
		p.nextToken()
	}
	var statement *ast.Node
	if (number == nil && label == nil) || !p.isRecoveryBoundary() {
		statement = p.parseMainStatement()
	}
	if number != nil || label != nil {
		return p.finishNode(p.factory.NewLabeledStatement(number, label, statement), pos)
	}
	return statement
}

func (p *Parser) parseVisibility() ast.Modifiers {
	var modifier ast.Modifiers
	switch p.token {
	case ast.KindPRIVATE:
		modifier = ast.ModifierPrivate
	case ast.KindFRIEND:
		modifier = ast.VisibiltiyFriend
	case ast.KindPUBLIC:
		modifier = ast.ModifierPublic
	case ast.KindGLOBAL:
		modifier = ast.ModifierGlobal
	default:
		return ast.ModifierNone
	}
	p.nextToken()
	return modifier
}

func (p *Parser) parseEndOfStatement() {
	if p.token == ast.KindNEWLINE || p.token == ast.KindCOLON {
		p.nextToken()
		return
	}
	if p.token == ast.KindEndOfFile {
		return
	}
	p.parseErrorAtCurrentToken(ast.DiagnosticEndOfStatementExpected, "End of statement expected")
	p.recoverStatement()
	if p.token == ast.KindNEWLINE || p.token == ast.KindCOLON {
		p.nextToken()
	}
}

func (p *Parser) parseBlock(context parsingContext) *ast.Node {
	pos := p.nodePos
	var nodes []*ast.Node
	listHadError := false
	for {
		if p.token == ast.KindCOLON || (context != pcSingleLineStatements && p.token == ast.KindNEWLINE) {
			p.nextToken()
			continue
		}
		if p.isListTerminator(context) {
			break
		}
		before := p.scanner.TokenStart()
		diagnosticsBefore, hadError := len(p.diagnostics), p.hasParseError
		var statement *ast.Node
		if context == pcSingleLineStatements {
			statement = p.parseMainStatement()
		} else {
			statement = p.ParseBlockStatement()
		}
		if statement != nil {
			nodes = append(nodes, statement)
		}
		if p.scanner.TokenStart() == before && !p.isListTerminator(context) {
			// An error production may insert a missing node without consuming a
			// token. List recovery must still advance, as in typescript-go.
			p.nextToken()
			p.recoverStatement()
		}
		if p.token == ast.KindCOLON || p.token == ast.KindNEWLINE || p.token == ast.KindEndOfFile {
			listHadError = p.finishStatementRecovery(statement, diagnosticsBefore, hadError) || listHadError
			continue
		}
		// A nested single-line If may already have consumed the separator
		// before an enclosing Loop, Next, Wend, or End With. Keep that
		// terminator for its owner without requiring another separator.
		if p.isListTerminator(context) && (context == pcSingleLineStatements || p.previousToken == ast.KindCOLON || p.previousToken == ast.KindNEWLINE) {
			listHadError = p.finishStatementRecovery(statement, diagnosticsBefore, hadError) || listHadError
			break
		}
		if p.pendingNext && p.token == ast.KindCOMMA && p.isListTerminator(context) {
			listHadError = p.finishStatementRecovery(statement, diagnosticsBefore, hadError) || listHadError
			break
		}
		labelOnly := statement != nil && statement.Kind == ast.KindLabeledStatement && statement.AsLabeledStatement().Statement == nil
		if !labelOnly {
			p.parseErrorAtCurrentToken(ast.DiagnosticEndOfStatementExpected, "End of statement expected")
			p.recoverStatement()
		}
		listHadError = p.finishStatementRecovery(statement, diagnosticsBefore, hadError) || listHadError
	}
	list := p.newNodeList(nodes, pos, p.nodePos)
	block := p.factory.NewBlock(list)
	if listHadError {
		block.Flags |= ast.NodeFlagsThisNodeHasError
	}
	return p.finishNode(block, pos)
}

func (p *Parser) parseParameterList() *ast.NodeList {
	return p.parseParameterListWithValidation(true)
}

func (p *Parser) parseParameterListWithValidation(validate bool) *ast.NodeList {
	p.parseExpected(ast.KindLPAREN)
	list := p.parseDelimitedList(ast.KindRPAREN, true, p.parseParameter)
	p.parseExpected(ast.KindRPAREN)
	if validate {
		p.validateParameters(list)
	}
	return list
}

func (p *Parser) ParseFunction() *ast.Statement {
	p.pendingNext = false
	defer func() { p.pendingNext = false }()
	pos := p.nodePos
	modifiers := p.parseVisibility()
	if p.token == ast.KindSTATIC {
		modifiers |= ast.ModifierStatic
		p.nextToken()
	}
	keyword := ast.KindFUNCTION
	kind := ast.KindFunctionDeclaration
	if p.token == ast.KindSUB {
		keyword = ast.KindSUB
		kind = ast.KindSubDeclaration
	} else if p.token == ast.KindPROPERTY {
		keyword = ast.KindPROPERTY
	}
	p.parseExpected(keyword)
	if keyword == ast.KindPROPERTY {
		switch p.token {
		case ast.KindGET:
			kind = ast.KindGetAccessor
		case ast.KindLET:
			kind = ast.KindLetAccessor
		case ast.KindSET:
			kind = ast.KindSetAccessor
		default:
			p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, "Get, Let, or Set expected after Property")
			kind = ast.KindGetAccessor
		}
		if isAccessorKeyword(p.token) {
			p.nextToken()
		}
	}
	name := p.parseDeclaredName()
	setter := kind == ast.KindLetAccessor || kind == ast.KindSetAccessor
	parameters := p.newNodeList(nil, p.nodePos, p.nodePos)
	if p.token == ast.KindLPAREN {
		if setter {
			parameters = p.parseParameterListWithValidation(false)
		} else {
			parameters = p.parseParameterList()
		}
	}
	if setter {
		p.validatePropertySetter(parameters, name)
	}
	returnType := p.parseTypeAnnotation(false)
	if (keyword == ast.KindSUB || setter) && returnType != nil {
		p.parseErrorAtNode(returnType, ast.DiagnosticInvalidDeclaration, "Only Function and Property Get may declare a return type")
	}
	p.parseEndOfStatement()
	body := p.parseBlock(pcFunctionStatements)
	if p.token == ast.KindEND {
		p.nextToken()
		if !p.parseExpected(keyword) {
			p.recoverStatement()
		}
	} else {
		message := "End Function expected"
		if keyword == ast.KindSUB {
			message = "End Sub expected"
		} else if keyword == ast.KindPROPERTY {
			message = "End Property expected"
		}
		p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, message)
	}
	if p.token != ast.KindNEWLINE && p.token != ast.KindCOLON && p.token != ast.KindEndOfFile {
		p.parseErrorAtCurrentToken(ast.DiagnosticEndOfStatementExpected, "End of statement expected")
		p.recoverStatement()
	}
	node := p.factory.NewFunctionDeclaration(modifiers, name, parameters, body)
	node.Kind = kind
	node.AsFunctionDeclaration().Type = returnType
	return p.finishNode(node, pos)
}

// ParseSourceFile parses the supported VBA syntax. Malformed and unsupported input
// produces diagnostics and a recoverable syntax tree, rather than a panic.
func ParseSourceFile(input string) *ast.Node {
	return ParseSourceFileWithOptions(input, preprocessor.Options{})
}

func ParseSourceFileWithOptions(input string, options preprocessor.Options) *ast.Node {
	return parseSourceFile(input, options, false)
}

// ParseInteractiveSourceFile allows module variables, constants and Type
// declarations after procedures in an interactive source buffer.
func ParseInteractiveSourceFile(input string, options preprocessor.Options) *ast.Node {
	return parseSourceFile(input, options, true)
}

func parseSourceFile(input string, options preprocessor.Options, interactive bool) *ast.Node {
	p := &Parser{scanner: &scanner.ScannerState{Input: input}, ConditionalCompilation: options, interactive: interactive}
	p.Start()
	return p.ParseSourceFile()
}

func (p *Parser) ParseSourceFile() *ast.Node {
	var nodes []*ast.Node
	for p.token != ast.KindEndOfFile {
		if p.token == ast.KindNEWLINE || p.token == ast.KindCOLON {
			p.nextToken()
			continue
		}
		pos := p.nodePos
		if p.token == ast.KindLineNumber {
			// Legacy modules may number comments, empty lines, and procedure
			// headers. These prefixes are not procedure-local jump targets.
			p.nextToken()
			if p.token == ast.KindCOLON {
				p.nextToken()
			}
			if p.token == ast.KindNEWLINE || p.token == ast.KindEndOfFile {
				continue
			}
		}
		if p.isFunctionStart() {
			p.seenProcedure = true
			procedure := p.ParseFunction()
			procedure.Loc = procedure.Loc.WithPos(pos)
			nodes = append(nodes, procedure)
			continue
		}
		var declaration *ast.Node
		if p.token == ast.KindVERSION {
			if p.isClassExportHeader() {
				declaration = p.parseClassHeader()
			} else {
				declaration = p.parseDesignerHeader()
			}
			if p.seenClassHeader || len(nodes) != 0 {
				p.parseErrorAtNode(declaration, ast.DiagnosticInvalidDeclaration, "Export header must be the first module element")
			}
			p.seenClassHeader = true
		} else if isDefTypeKeyword(p.token) {
			declaration = p.parseDefTypeStatement(true)
		} else if kind := p.typeDeclarationKind(); kind == ast.KindTYPE || kind == ast.KindENUM {
			if p.seenProcedure && (!p.interactive || kind == ast.KindENUM) {
				p.parseErrorAtCurrentToken(ast.DiagnosticInvalidDeclaration, "Type and Enum declarations must precede procedures")
			}
			declaration = p.parseTypeDeclaration()
		} else if p.isEventDeclarationStart() {
			declaration = p.parseEventDeclaration()
		} else if p.isDeclareDeclarationStart() {
			declaration = p.parseDeclareDeclaration()
		} else {
			switch p.token {
			case ast.KindIMPLEMENTS:
				pos := p.nodePos
				p.nextToken()
				name := p.parseDeclarationName()
				for p.token == ast.KindDOT {
					p.nextToken()
					name = p.finishNode(p.factory.NewQualifiedName(name, p.parseDeclarationName()), pos)
				}
				declaration = p.finishNode(p.factory.NewImplementsStatement(name), pos)
			case ast.KindOPTION:
				declaration = p.parseModuleOption(true)
			case ast.KindATTRIBUTE:
				declaration = p.parseAttributeStatement()
			case ast.KindDIM, ast.KindSTATIC, ast.KindCONST, ast.KindPRIVATE, ast.KindPUBLIC, ast.KindFRIEND, ast.KindGLOBAL:
				if p.seenProcedure && !p.interactive {
					p.parseErrorAtCurrentToken(ast.DiagnosticInvalidDeclaration, "Module declarations must precede procedures")
				}
				declaration = p.parseVariableStatement(true)
			}
		}
		if declaration != nil {
			switch declaration.Kind {
			case ast.KindClassHeader, ast.KindDesignerHeader, ast.KindDefTypeStatement, ast.KindAttributeStatement, ast.KindOptionExplicitStatement, ast.KindOptionBaseStatement, ast.KindOptionCompareStatement, ast.KindOptionPrivateModuleStatement, ast.KindImplementsStatement:
			default:
				p.seenModuleDeclaration = true
			}
			nodes = append(nodes, declaration)
			if (declaration.Kind == ast.KindClassHeader || declaration.Kind == ast.KindDesignerHeader) && declaration.Flags&ast.NodeFlagsThisNodeOrAnySubNodesHasError != 0 {
				// Missing END recovery may already be at the next module element.
				continue
			}
			if p.token != ast.KindNEWLINE && p.token != ast.KindCOLON && p.token != ast.KindEndOfFile {
				p.parseErrorAtCurrentToken(ast.DiagnosticEndOfStatementExpected, "End of statement expected")
				p.recoverStatement()
				declaration.Flags |= ast.NodeFlagsThisNodeHasError | ast.NodeFlagsThisNodeOrAnySubNodesHasError
				p.hasParseError = false
			}
			continue
		}
		p.parseErrorAtCurrentToken(ast.DiagnosticDeclarationExpected, "Module declaration or procedure expected; this syntax may not be supported yet")
		// At module scope there is no enclosing block whose terminator to retain.
		for p.token != ast.KindNEWLINE && p.token != ast.KindCOLON && p.token != ast.KindEndOfFile {
			p.nextToken()
		}
		// The source file owns diagnostics for discarded module text; they must
		// not mark the next valid declaration as an erroneous node.
		p.hasParseError = false
	}
	list := p.newNodeList(nodes, 0, p.nodePos)
	eof := p.parseTokenNode()
	node := p.factory.NewSourceFile(list)
	file := node.AsSourceFile()
	file.Text, file.EndOfFileToken = p.originalText, eof
	file.ConditionalCompilation = &ast.ConditionalCompilation{
		Locale: p.preprocessing.Locale, DateReferenceYear: p.preprocessing.DateReferenceYear,
		Environment: p.preprocessing.Environment,
		HasErrors:   !p.preprocessing.Valid(),
		Profile:     p.preprocessing.Profile.String(), Directives: p.preprocessing.Directives,
		ExcludedRanges: p.preprocessing.ExcludedRanges, Bindings: p.preprocessing.Bindings,
	}
	file.Comments = append([]ast.Comment(nil), p.scanner.Comments...)
	attachAnnotations(file, p.scanner.Input)
	p.setModuleAttributes(file)
	for _, diagnostic := range p.preprocessing.Diagnostics {
		p.diagnostics = append(p.diagnostics, &ast.Diagnostic{Loc: diagnostic.Range, Code: ast.DiagnosticCode(diagnostic.Code), Message: diagnostic.Message})
	}
	sort.SliceStable(p.diagnostics, func(i, j int) bool { return p.diagnostics[i].Pos() < p.diagnostics[j].Pos() })
	file.ParseDiagnostics = p.diagnostics
	p.finishNodeWithEnd(node, 0, len(file.Text))
	if len(file.ParseDiagnostics) != 0 {
		node.Flags |= ast.NodeFlagsThisNodeHasError | ast.NodeFlagsThisNodeOrAnySubNodesHasError
	}
	for _, diagnostic := range file.ParseDiagnostics {
		diagnostic.File = file
	}
	return node
}

func (p *Parser) Start() {
	if !p.prepared {
		p.originalText = p.scanner.Input
		p.preprocessing = preprocessor.Preprocess(p.originalText, p.ConditionalCompilation)
		p.scanner = &scanner.ScannerState{
			Input:                   p.preprocessing.MaskedText,
			VB6CommentContinuations: p.preprocessing.Profile.Language == preprocessor.VB6,
		}
		p.prepared = true
	}
	p.scanner.SetOnError(p.scanError)
	p.nextToken()
}
