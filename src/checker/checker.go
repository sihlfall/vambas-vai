package checker

import (
	"sort"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/core"
	"sihlfall.ch/vambas-vai/internal/vbaformat"
	"sihlfall.ch/vambas-vai/preprocessor"
	"sihlfall.ch/vambas-vai/scanner"
)

// Host is implemented by compiler.Program. It avoids a dependency from the
// checker back to the program, following typescript-go's checker host boundary.
type Host interface {
	SourceFiles() []*ast.SourceFile
	Symbol() *ast.Symbol
}

type importedReferences interface {
	AllowsImportedNameLookup(*ast.SourceFile, string) bool
	ImportedResultError(*ast.Node) string
	ImportedPointerParameter(*ast.Node, int) (pointer, vtable bool)
	ImportedImplementation(*ast.SourceFile) ([16]byte, string)
}

// Checker owns semantic links for a completed, bound project snapshot. The first
// implementation checks eagerly; public queries only read completed maps and can
// be called concurrently. It never writes Node.Symbol, flow, or binding diagnostics.
type Checker struct {
	formattingDialect  vbaformat.Dialect
	imported           importedReferences
	events             map[*ast.Symbol]map[string]*ast.Node
	eventHandlers      []EventHandler
	interfaces         map[*ast.Symbol][]InterfaceImplementation
	interfaceTargets   map[*ast.Symbol]bool
	files              []*ast.SourceFile
	project            *ast.Symbol
	intrinsic          [TypeStructure + 1]*Type
	owners             map[*ast.Node]*ast.SourceFile
	types              map[*ast.Node]*Type
	symbols            map[*ast.Node]*ast.Symbol
	symbolTypes        map[*ast.Symbol]*Type
	signatures         map[*ast.Node]*Signature
	resolved           map[*ast.Node]*Signature
	conversions        map[*ast.Node]*Conversion
	constants          map[*ast.Symbol]uint8
	diagnostics        []Diagnostic
	calls              map[*ast.Node]*CallResolution
	storage            map[*ast.Node]*Storage
	valueCalls         map[*ast.Node][]*CallResolution
	valueTypes         map[*ast.Node]*Type
	argumentDefaults   map[*ast.Node]*CallResolution
	defaultResults     map[*ast.Symbol]bool // Default getters whose results are being applied.
	defaults           map[*ast.Symbol]*ast.Symbol
	defaultConflicts   map[*ast.Symbol]bool
	enumeration        map[*ast.Symbol]*ast.Symbol
	enumerationNodes   map[*ast.Symbol][]*ast.Node
	memberIDs          map[*ast.Symbol]int32
	eventMemberIDs     map[*ast.Node]int32
	boundErrors        map[*ast.Node]bool
	enumValues         map[*ast.Symbol]int64
	constantNumbers    map[*ast.Symbol]float64
	currencyConstants  map[*ast.Symbol]int64
	fixedStringValues  map[*ast.Symbol][]uint16
	wideConstants      map[*ast.Symbol]int64
	wideExpressions    map[*ast.Node]int64
	constantValueTypes map[*ast.Symbol]*Type
	numberStates       map[*ast.Symbol]uint8
	structureStates    map[*ast.Symbol]uint8
	reDims             map[*ast.Node]*ReDimResolution
	midAssignments     map[*ast.Node]*MidAssignmentResolution
	alignAssignments   map[*ast.Node]*AlignAssignmentResolution
	arrayBounds        map[*ast.Node][]ArrayStaticBound

	constantExpressions map[*ast.Node]float64
	currencyExpressions map[*ast.Node]int64
	currencyDefaults    map[*ast.Node]int64
	defaultTypes        map[*ast.SourceFile]*defaultTypeRules
}

func NewChecker(host Host) *Checker {
	c := &Checker{
		interfaces:       make(map[*ast.Symbol][]InterfaceImplementation),
		interfaceTargets: make(map[*ast.Symbol]bool),
		files:            host.SourceFiles(), project: host.Symbol(),
		owners: make(map[*ast.Node]*ast.SourceFile), types: make(map[*ast.Node]*Type),
		symbols: make(map[*ast.Node]*ast.Symbol), symbolTypes: make(map[*ast.Symbol]*Type),
		signatures: make(map[*ast.Node]*Signature), resolved: make(map[*ast.Node]*Signature),
		conversions: make(map[*ast.Node]*Conversion), constants: make(map[*ast.Symbol]uint8),
		calls: make(map[*ast.Node]*CallResolution), storage: make(map[*ast.Node]*Storage),
		valueCalls: make(map[*ast.Node][]*CallResolution), defaults: make(map[*ast.Symbol]*ast.Symbol),
		valueTypes:          make(map[*ast.Node]*Type),
		argumentDefaults:    make(map[*ast.Node]*CallResolution),
		enumValues:          make(map[*ast.Symbol]int64),
		constantNumbers:     make(map[*ast.Symbol]float64),
		currencyConstants:   make(map[*ast.Symbol]int64),
		fixedStringValues:   make(map[*ast.Symbol][]uint16),
		wideConstants:       make(map[*ast.Symbol]int64),
		wideExpressions:     make(map[*ast.Node]int64),
		constantValueTypes:  make(map[*ast.Symbol]*Type),
		numberStates:        make(map[*ast.Symbol]uint8),
		structureStates:     make(map[*ast.Symbol]uint8),
		reDims:              make(map[*ast.Node]*ReDimResolution),
		midAssignments:      make(map[*ast.Node]*MidAssignmentResolution),
		alignAssignments:    make(map[*ast.Node]*AlignAssignmentResolution),
		arrayBounds:         make(map[*ast.Node][]ArrayStaticBound),
		constantExpressions: make(map[*ast.Node]float64),
		currencyExpressions: make(map[*ast.Node]int64),
		currencyDefaults:    make(map[*ast.Node]int64),

		defaultConflicts: make(map[*ast.Symbol]bool), boundErrors: make(map[*ast.Node]bool),
		enumeration: make(map[*ast.Symbol]*ast.Symbol), enumerationNodes: make(map[*ast.Symbol][]*ast.Node),
		memberIDs: make(map[*ast.Symbol]int32),
	}
	c.imported, _ = host.(importedReferences)
	for kind := TypeUnknown; kind <= TypeStructure; kind++ {
		c.intrinsic[kind] = &Type{Kind: kind}
	}
	for _, file := range c.files {
		if file == nil || !file.IsBound() {
			panic("checker requires completed, bound source files")
		}
		c.collect(file.AsNode(), file)
		for _, d := range file.BindDiagnostics {
			c.boundErrors[d.Node] = true
		}
	}
	c.resolveFormattingDialect(host)
	for _, file := range c.files {
		c.collectDefaultMembers(file.AsNode(), file)
		for _, node := range file.Statements.Nodes {
			if node.Kind == ast.KindImplementsStatement {
				c.interfaceTargets[c.symbols[node.AsImplementsStatement().Interface]] = true
			}
		}
	}
	c.collectDefaultTypes()
	c.collectEvents()
	if c.project != nil {
		c.typeOfSymbol(c.project)
	}
	// Resolve constants before ordinary checking, including explicitly typed
	// dependency cycles that would otherwise be hidden by a cached declared type.
	for _, file := range c.files {
		c.visitConstants(file.AsNode())
	}
	for _, file := range c.files {
		c.check(file.AsNode())
	}
	// Classify structures once bounds and field types in every module are checked.
	for _, file := range c.files {
		for _, node := range file.Statements.Nodes {
			if node.Kind == ast.KindTypeDeclaration {
				c.checkStructure(node.Symbol)
			}
		}
	}
	c.checkRecordAlignAssignments()
	c.checkInterfaces()
	c.checkEventHandlers()
	c.checkEnumerationMembers()
	// Warm storage queries before publishing the immutable checker. These may
	// use completed call resolutions, but never introduce new calls themselves.
	for _, file := range c.files {
		c.collectStorage(file.AsNode())
	}
	order := make(map[*ast.SourceFile]int)
	for i, file := range c.files {
		order[file] = i
	}
	sort.SliceStable(c.diagnostics, func(i, j int) bool {
		a, b := c.diagnostics[i], c.diagnostics[j]
		if a.File != b.File {
			return order[a.File] < order[b.File]
		}
		return a.Pos() < b.Pos()
	})
	return c
}

// FormattingDialect is part of this immutable semantic snapshot, available to
// fixed-locale evaluation/hover twins independently of native target settings.
func (c *Checker) FormattingDialect() vbaformat.Dialect { return c.formattingDialect }

func (c *Checker) collect(node *ast.Node, file *ast.SourceFile) {
	c.owners[node] = file
	if node.Symbol != nil {
		c.symbols[node] = node.Symbol
	}
	node.ForEachChild(func(child *ast.Node) bool { c.collect(child, file); return false })
}

func (c *Checker) GetSymbolAtLocation(node *ast.Node) *ast.Symbol { return c.symbols[node] }
func (c *Checker) GetTypeAtLocation(node *ast.Node) *Type {
	if t := c.types[node]; t != nil {
		return t
	}
	return c.intrinsic[TypeUnknown]
}
func (c *Checker) GetTypeOfSymbol(symbol *ast.Symbol) *Type {
	if t := c.symbolTypes[symbol]; t != nil {
		return t
	}
	return c.intrinsic[TypeUnknown]
}
func (c *Checker) GetSignatureFromDeclaration(node *ast.Node) *Signature {
	return c.signatures[node]
}
func (c *Checker) GetResolvedSignature(node *ast.Node) *Signature { return c.resolved[node] }

// GetEnumMemberValue returns a checked Long value, not a synthetic initializer.
func (c *Checker) GetEnumMemberValue(symbol *ast.Symbol) (int64, bool) {
	v, ok := c.enumValues[symbol]
	return v, ok
}
func (c *Checker) GetAssignmentConversion(node *ast.Node) *Conversion {
	return c.conversions[node]
}

func (c *Checker) GetCallResolution(node *ast.Node) *CallResolution { return c.calls[node] }
func (c *Checker) GetStorageAtLocation(node *ast.Node) *Storage     { return c.storage[node] }

// GetArgumentDefault reports whether the parentheses around the argument node
// replace an object with its default value. Without a resolution, the program
// selects the default member at run time.
func (c *Checker) GetArgumentDefault(node *ast.Node) (*CallResolution, bool) {
	r, ok := c.argumentDefaults[node]
	return r, ok
}

func (c *Checker) GetValueResolutions(node *ast.Node) []*CallResolution {
	return append([]*CallResolution(nil), c.valueCalls[node]...)
}

// GetDiagnostics(nil) returns all semantic diagnostics. Parse/bind diagnostics
// retain their original owners and are deliberately not duplicated here.
func (c *Checker) GetDiagnostics(file *ast.SourceFile) []Diagnostic {
	var result []Diagnostic
	for _, d := range c.diagnostics {
		if file == nil || d.File == file {
			result = append(result, d)
		}
	}
	return result
}

func (c *Checker) report(code DiagnosticCode, node *ast.Node, message string) {
	file := c.owners[node]
	loc := node.Loc
	if file != nil && loc.IsValid() && loc.End() <= len(file.Text) && loc.Len() != 0 {
		state := scanner.ScannerState{Input: file.Text[loc.Pos():loc.End()]}
		state.Scan(scanner.ScanFlagNone)
		loc = core.NewTextRange(loc.Pos()+state.TokenStart(), loc.End())
	}
	c.diagnostics = append(c.diagnostics, Diagnostic{
		Diagnostic: ast.Diagnostic{File: file, Loc: loc, Code: ast.DiagnosticCode(code), Message: message}, Node: node,
	})
}

func (c *Checker) check(node *ast.Node) {
	if node == nil || node.Kind == ast.KindClassHeader || node.Kind == ast.KindDesignerHeader || node.Kind == ast.KindDefTypeStatement || node.Kind == ast.KindAttributeStatement || node.Kind == ast.KindImplementsStatement {
		return
	}
	if node.Kind == ast.KindEventDeclaration || node.Kind == ast.KindDeclareDeclaration {
		sig := c.signatureOfDeclaration(node)
		c.types[node] = &Type{Kind: TypeProcedure, Signatures: []*Signature{sig}}
		for _, parameter := range sig.Parameters {
			c.checkDefTypeOptional(parameter.Declaration)
			if node.Kind == ast.KindDeclareDeclaration {
				if parameter.Type.Kind == TypeStructure && !parameter.IsByRef() {
					c.report(DiagnosticArgumentType, parameter.Declaration, "A user-defined type parameter must be passed ByRef")
				}
				c.checkParameterDefault(parameter.Declaration, parameter.Default, parameter.Type)
				c.check(parameter.Default)
			}
		}
		return // Signature names do not enter the value namespace.
	}
	if node.Kind == ast.KindRaiseEventStatement {
		if args := node.AsRaiseEventStatement().Arguments; args != nil {
			for _, arg := range args.Nodes {
				c.check(arg)
			}
		}
		c.checkRaiseEvent(node)
		return
	}
	if node.Kind == ast.KindTypeOfExpression {
		c.typeOfNode(node)
		c.check(node.AsTypeOfExpression().Operand)
		return // The right operand is type-space syntax, not an executable value.
	}
	c.typeOfNode(node)
	if node.Kind == ast.KindLetAccessor {
		c.checkPropertyLetType(node)
	}
	if node.Kind == ast.KindInputExpression {
		c.checkInputExpression(node)
	}
	c.checkControlStatement(node)
	if node.Kind == ast.KindLoadStatement || node.Kind == ast.KindUnloadStatement {
		target := node.AsFormStatement().Target
		switch c.typeOfNode(target).Kind {
		case TypeClass, TypeObject, TypeVariant, TypeError:
		default:
			c.report(DiagnosticTypeMismatch, target, "Load/Unload requires a form or a control array element")
		}
	}
	if node.Kind >= ast.KindOpenStatement && node.Kind <= ast.KindNameStatement {
		c.checkFileStatement(node)
	}
	if node.Kind == ast.KindMidAssignmentStatement {
		c.checkMidAssignment(node)
		n := node.AsMidAssignmentStatement()
		for _, child := range []*ast.Node{n.Target, n.Start, n.Length, n.Expression} {
			c.check(child)
		}
		return // Mode is statement syntax rather than a value reference.
	}
	if node.Kind == ast.KindLSetStatement || node.Kind == ast.KindRSetStatement {
		c.checkAlignAssignment(node)
	}
	if node.Kind == ast.KindReDimStatement {
		c.checkReDim(node)
	}
	if node.Kind == ast.KindEraseStatement {
		for _, target := range node.AsEraseStatement().Expressions.Nodes {
			t, s := c.typeOfNode(target), c.storageOf(target)
			if c.paramArrayStorage(s) {
				c.report(DiagnosticInvalidStorage, target, "Erase cannot clear a ParamArray")
				continue
			}
			if t.Kind != TypeArray && t.Kind != TypeVariant && t.Kind != TypeError || !s.Writable && s.Kind != StorageDynamic {
				c.report(DiagnosticInvalidStorage, target, "Erase requires writable array or Variant storage")
			}
		}
	}
	if node.Kind == ast.KindParameter && c.typeOfNode(node).Kind == TypeStructure && !node.AsParameterDeclaration().IsByRef() {
		c.report(DiagnosticArgumentType, node, "A user-defined type parameter must be passed ByRef")
	}
	if node.Kind == ast.KindParameter && c.typeOfNode(node).Kind == TypeArray && !node.AsParameterDeclaration().IsByRef() && node.AsParameterDeclaration().Modifiers&ast.ParameterParamArray == 0 {
		c.report(DiagnosticByRefType, node, "A declared array parameter must be passed ByRef")
	}
	if node.Kind == ast.KindLetStatement || node.Kind == ast.KindSetStatement {
		c.checkAssignment(node)
	}
	if node.Kind == ast.KindCallStatement {
		expression := node.AsCallStatement().Expression
		c.typeOfNode(expression)
		if r := c.calls[expression]; r != nil && r.Valid {
			invalid := r.Kind == CallArrayReference || r.Kind == CallArrayIndex && scalar(r.ResultType.Kind)
			if r.Kind == CallPropertyGet {
				invalid = true
				if source := c.owners[node].ConditionalCompilation; source != nil {
					profile, _ := preprocessor.ParseProfile(source.Profile)
					invalid = profile.Language != preprocessor.VB6
				}
			}
			if invalid {
				r.Valid = false
				c.report(DiagnosticNotCallable, expression, "A statement call requires a procedure, not a property or array element")
			}
		}
	}
	if node.Kind == ast.KindDebugPrintStatement {
		c.checkDebugPrint(node)
	}
	if node.Kind == ast.KindPrintMethodStatement {
		c.checkPrintMethod(node)
	}
	if node.Kind == ast.KindGraphicsStatement {
		c.checkGraphics(node)
	}
	if node.Kind == ast.KindVariableDeclaration {
		c.checkArrayBounds(node)
		decl := node.AsVariableDeclaration()
		if decl.Initializer != nil && ast.IsConstantSymbol(node.Symbol) {
			c.checkConversion(node, decl.Initializer, c.typeOfSymbol(node.Symbol), false)
		}
	}
	if node.Kind == ast.KindFieldDeclaration {
		c.checkArrayBounds(node)
	}
	if node.Kind == ast.KindParameter {
		decl := node.AsParameterDeclaration()
		c.checkDefTypeOptional(node)
		c.checkParameterDefault(node, decl.Initializer, c.typeOfSymbol(node.Symbol))
	}
	node.ForEachChild(func(child *ast.Node) bool { c.check(child); return false })
}

func (c *Checker) checkParameterDefault(parameter, initializer *ast.Node, t *Type) {
	if initializer == nil {
		return
	}
	c.checkConversion(parameter, initializer, t, false)
	if t.Kind == TypeCurrency {
		if value, ok := c.currencyCoercion(initializer); ok {
			c.currencyDefaults[initializer] = value
		} else {
			c.report(DiagnosticConstantValue, initializer, "Currency optional default requires a constant within the Currency range")
		}
		return
	}
	c.numericExpression(initializer) // Prepare the immutable constant queries used by lowering.
	if t.Kind == TypeLongLong || t.Kind == TypeLongPtr {
		if _, ok := c.wideExpression(initializer, 0); !ok {
			c.report(DiagnosticConstantValue, initializer, "Wide optional default requires a constant within the signed 64-bit range")
		}
	}
}
