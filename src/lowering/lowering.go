// Package lowering translates checked VBA syntax into typed semantic IR. Like
// typescript-go's consumers of checker results, it keeps semantics out of the AST.
// VBA's Result values and storage aliases require a separate, explicit IR layer.
package lowering

import (
	"fmt"
	"math"
	"slices"
	"strconv"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/compat"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/preprocessor"
	"sihlfall.ch/vambas-vai/stdlib"
	"sihlfall.ch/vambas-vai/typelib"
)

// Host is implemented by compiler.Program. Lowering performs no filesystem I/O.
type Host interface {
	Name() string
	SourceFiles() []*ast.SourceFile
	ParseDiagnostics() []*ast.Diagnostic
	BindDiagnostics() []ast.BindingDiagnostic
	GetTypeChecker() *checker.Checker
}

const (
	DiagnosticUnsupported ast.DiagnosticCode = "unsupported-lowering"
	DiagnosticInvalidIR   ast.DiagnosticCode = "invalid-semantic-ir"
)

type lowerer struct {
	ansiArrays        [3]ir.ProcedureID
	ansiRecords       map[ir.RecordID]*ansiRecordProcedures
	ansiBytes         map[uint32]ir.RecordID
	compatibility     compat.Settings
	uncheckedFloating bool
	noDebugPrint      bool
	nativeImports     map[*ast.Node]nativeImport
	checker           *checker.Checker
	program           *ir.Program
	procedures        map[*ast.Node]*ir.Procedure
	formGlobals       *ast.SourceFile // Absent without a native form.
	externals         map[*ast.Node]ir.ExternalID
	externalInstances map[ir.ExternalID][]ir.ExternalID
	records           map[*ast.Symbol]ir.RecordID
	globals           map[*ast.Symbol]ir.GlobalID
	atomicDecls       map[*ast.Node]bool
	classes           map[*ast.Symbol]ir.ClassID
	classFields       map[*ast.Symbol]classField
	events            map[*ast.Node]ir.EventID
	staticLocals      map[*ast.Symbol]bool
	interfaceClasses  map[ir.ClassID]bool
	interfaceFields   map[*ast.Symbol]map[ast.Kind]ir.ProcedureID
	diagnostics       []ast.Diagnostic
	referenceTypes    map[*ast.SourceFile]typelib.ReferenceType
}

// Lower returns either a complete verified program or diagnostics and nil IR.
// All input modules/procedures are checked, including unreachable declarations.
// Language-server recovery remains available, but never becomes executable code.
func Lower(host Host) (*ir.Program, []ast.Diagnostic) {
	return LowerWithOptions(host, Options{})
}

type Options struct {
	Locale           string // system (default) or a fixed name; project configuration takes precedence.
	SystemLocaleFrom string // Startup source chain; defaults to env,os,iso.
	Compatibility    compat.Settings
	COMEventExports  []COMEventExport
	// UncheckedFloating leaves out the floating-point error checks of typed
	// Single/Double operations by default.
	UncheckedFloating bool
	// UnpromotedObjects keeps declared object storage and the original checks.
	UnpromotedObjects bool
	// NoDebugPrint suppresses Debug.Print output and formatting while retaining
	// evaluation of its explicit expressions, as in native VB6 executables.
	NoDebugPrint bool
}
type COMEventExport struct {
	Class, IID string
	Version    uint32
}

// LowerWithOptions configures compatibility and constructs explicit external calls.
func LowerWithOptions(host Host, options Options) (*ir.Program, []ast.Diagnostic) {
	l := &lowerer{checker: host.GetTypeChecker(), program: &ir.Program{Name: host.Name()}, procedures: make(map[*ast.Node]*ir.Procedure)}
	l.program.FormattingDialect = l.checker.FormattingDialect()
	for _, file := range host.SourceFiles() {
		if file.ReferenceLibrary == "VB" && file.ModuleName == "FormGlobals" {
			l.formGlobals = file
		}
		if file.ConditionalCompilation != nil {
			profile, err := preprocessor.ParseProfile(file.ConditionalCompilation.Profile)
			if err == nil && profile.PointerBits == 32 {
				l.program.PointerBits = 32
			}
		}
	}
	settings := vbalocale.Settings{Locale: options.Locale, SystemLocaleFrom: options.SystemLocaleFrom}
	if configured, ok := host.(interface{ ConversionLocale() vbalocale.Settings }); ok {
		project := configured.ConversionLocale()
		settings.Tables = project.Tables
		settings.Files = project.Files
		if project.Locale != "" {
			settings.Locale = project.Locale
		}
		if project.SystemLocaleFrom != "" {
			settings.SystemLocaleFrom = project.SystemLocaleFrom
		}
	}
	loaded, err := settings.Load()
	if err != nil {
		return nil, []ast.Diagnostic{{Code: DiagnosticUnsupported, Message: err.Error()}}
	}
	locale, sources, err := loaded.Resolve()
	if err != nil {
		return nil, []ast.Diagnostic{{Code: DiagnosticUnsupported, Message: err.Error()}}
	}
	l.program.Locales = loaded.Tables
	l.program.SystemLocaleFrom = sources
	l.program.Locale = locale
	l.compatibility = options.Compatibility
	l.uncheckedFloating = options.UncheckedFloating
	l.noDebugPrint = options.NoDebugPrint
	l.program.CurrencyLongLongCompatible = options.Compatibility.CurrencyLongLong
	l.nativeImports = make(map[*ast.Node]nativeImport)
	l.referenceTypes = make(map[*ast.SourceFile]typelib.ReferenceType)
	if references, ok := host.(interface {
		ReferenceType(*ast.SourceFile) (typelib.ReferenceType, bool)
	}); ok {
		for _, file := range host.SourceFiles() {
			if entry, ok := references.ReferenceType(file); ok {
				l.referenceTypes[file] = entry
			}
		}
	}
	for _, d := range host.ParseDiagnostics() {
		l.diagnostics = append(l.diagnostics, *d)
	}
	for _, d := range host.BindDiagnostics() {
		l.diagnostics = append(l.diagnostics, ast.Diagnostic{File: d.File, Loc: d.Loc, Code: ast.DiagnosticCode(d.Code), Message: d.Message})
	}
	for _, d := range l.checker.GetDiagnostics(nil) {
		l.diagnostics = append(l.diagnostics, d.Diagnostic)
	}
	if len(l.diagnostics) != 0 {
		return nil, l.diagnostics
	}
	l.declareAtomicAnnotations(host.SourceFiles())
	l.declareClassIdentities(host.SourceFiles())
	l.declareRecords(host.SourceFiles())
	l.declareClassFields(host.SourceFiles())
	l.declareEvents(host.SourceFiles())
	l.declareCOMEvents(options.COMEventExports, host.SourceFiles())
	l.externals = make(map[*ast.Node]ir.ExternalID)
	l.globals = make(map[*ast.Symbol]ir.GlobalID)
	for _, file := range host.SourceFiles() {
		l.diagnostics = append(l.diagnostics, file.DesignerDiagnostics...)
		if id := l.classes[file.Symbol]; id != 0 && file.PredeclaredID {
			g := ir.Global{ID: ir.GlobalID(len(l.program.Globals) + 1), Name: file.ModuleName, Type: ir.DeclaredAs(id), AutoClass: id, Source: source(file.AsNode())}
			l.globals[file.Symbol] = g.ID
			l.program.Globals = append(l.program.Globals, g)
		}
	}
	for _, file := range host.SourceFiles() {
		var checkRecovery func(*ast.Node)
		checkRecovery = func(n *ast.Node) {
			if n.Flags&(ast.NodeFlagsThisNodeHasError|ast.NodeFlagsThisNodeOrAnySubNodesHasError) != 0 {
				l.unsupported(n, "recovered syntax")
				return
			}
			n.ForEachChild(func(child *ast.Node) bool { checkRecovery(child); return false })
		}
		checkRecovery(file.AsNode())
		if file.ModuleKind != ast.ModuleKindStandard && file.ModuleKind != ast.ModuleKindClass &&
			!file.ModuleKind.IsControlComponent() && !file.NativeForm {
			l.unsupported(file.AsNode(), "host modules")
			continue
		}
		for _, n := range nodes(file.Statements) {
			if n.Flags&ast.NodeFlagsDesignerDeclarationOnly != 0 {
				continue
			}
			switch n.Kind {
			case ast.KindOptionCompareStatement:
				l.program.CompareOptions = append(l.program.CompareOptions, ir.CompareOption{Mode: ir.CompareMode(n.AsOptionCompareStatement().Mode), Source: source(n)})
			case ast.KindDesignerHeader:
				if file.NativePropertyPage {
					continue // The compiler expanded and validated the property-page designer.
				}
				if file.ModuleKind.IsControlComponent() {
					l.controlDesigner(n, file.HostedUserControl)
				} else if !file.NativeForm {
					l.unsupported(n, "form designer metadata")
				}
			case ast.KindClassHeader:
				l.classHeader(n)
			case ast.KindDeclareDeclaration:
				l.declareExternal(file, n)
			case ast.KindEventDeclaration, ast.KindDefTypeStatement, ast.KindOptionExplicitStatement, ast.KindOptionBaseStatement, ast.KindOptionPrivateModuleStatement, ast.KindAttributeStatement, ast.KindEnumDeclaration, ast.KindTypeDeclaration, ast.KindImplementsStatement:
				// Metadata and checked enum values require no executable operations.
			case ast.KindVariableStatement:
				if n.AsVariableStatement().Keyword == ast.KindCONST {
					l.constantDeclarations(n)
				} else {
					if file.ModuleKind == ast.ModuleKindStandard {
						l.declareGlobals(n)
					}
				}
			case ast.KindFunctionDeclaration, ast.KindSubDeclaration, ast.KindGetAccessor, ast.KindLetAccessor, ast.KindSetAccessor:
				p := &ir.Procedure{ID: ir.ProcedureID(len(l.program.Procedures) + 1), Name: file.ModuleName + "." + n.AsFunctionDeclaration().Name().AsIdentifier().Text, Source: source(n)}
				if entry, ok := l.referenceTypes[file]; ok {
					kind := ir.InvokeMethod
					switch n.Kind {
					case ast.KindGetAccessor:
						kind = ir.InvokeGet
					case ast.KindLetAccessor:
						kind = ir.InvokeLet
					case ast.KindSetAccessor:
						kind = ir.InvokeSet
					}
					for _, m := range entry.Members {
						if m.Unsupported == "" && identifiers.Equal(m.Name, n.AsFunctionDeclaration().Name().AsIdentifier().Text) && uint16(kind) == m.Kind {
							p.COMMember = &ir.COMMember{ID: m.ID, Kind: kind, VTable: m.VTable, Parameters: m.Parameters}
							break
						}
					}
				}
				if id := l.classes[file.Symbol]; id != 0 {
					p.Class = id
					l.program.Classes[id-1].Members = append(l.program.Classes[id-1].Members, p.ID)
					l.declareLifecycle(file, n, p)
				}
				l.program.Procedures = append(l.program.Procedures, p)
				l.procedures[n] = p
			default:
				l.unsupported(n, "module declaration")
			}
		}
	}
	l.declareStaticLocals()
	// Declare every signature before lowering any body, including recursive calls.
	builders := make([]*procedureBuilder, 0, len(l.program.Procedures))
	for _, p := range l.program.Procedures {
		b := &procedureBuilder{lowerer: l, procedure: p, slots: make(map[*ast.Symbol]ir.SlotID), types: make(map[ir.ValueID]ir.Type)}
		b.declare()
		builders = append(builders, b)
	}
	l.declareObjectFixtures(host)
	l.declareInterfaces(host.SourceFiles())
	l.declareEventHandlers()
	l.declareAnsiArrays()
	l.declareCOMSenders()
	l.declareCOMReceivers()
	l.declareCOMPublicEntries()
	if len(l.diagnostics) != 0 {
		return nil, l.diagnostics
	}
	for _, b := range builders {
		b.body()
	}
	if len(l.diagnostics) != 0 {
		return nil, l.diagnostics
	}
	inferEffects(l.program)
	for _, b := range builders {
		b.finishReferenceLifetimes()
	}
	elideStringCopies(l.program)
	borrowStringSnapshots(l.program)
	exposePreparedReplacements(l.program)
	inferEffects(l.program)
	ir.ResolveLocales(l.program, locale)
	l.verify()
	if len(l.diagnostics) == 0 && !options.UnpromotedObjects {
		sealNativeClasses(l.program)
		l.selectObjectStorage()
		inferEffects(l.program)
		ir.ResolveLocales(l.program, locale)
		l.verify()
	}
	if len(l.diagnostics) != 0 {
		return nil, l.diagnostics
	}
	return l.program, nil
}

func nodes(list *ast.NodeList) []*ast.Node {
	if list == nil {
		return nil
	}
	return list.Nodes
}

func source(n *ast.Node) ir.Source {
	return ir.Source{FileName: ast.SourceFileOf(n).FileName, Range: n.Loc, Node: n}
}

// externalVariantViewStorage names storage rejected by ir.ExternalVariantViewType.
// The checker already diagnoses UDTs and fixed-length String arrays.
func externalVariantViewStorage(t ir.Type) string {
	switch {
	case ir.Array(t) && (t.Class != 0 || t.Builtin != 0):
		return "class-typed object arrays"
	case ir.Array(t) && ir.Wide(ir.ElementType(t)):
		return "LongLong/LongPtr arrays"
	case ir.Array(t):
		return "arrays of this element type"
	}
	return "this storage type"
}

func (l *lowerer) unsupported(n *ast.Node, feature string) {
	l.diagnostics = append(l.diagnostics, ast.Diagnostic{File: ast.SourceFileOf(n), Loc: n.Loc, Code: DiagnosticUnsupported, Message: "Semantic IR does not yet support " + feature})
}

func (l *lowerer) scalar(n *ast.Node, t *checker.Type, allowVoid bool) ir.Type {
	if t != nil {
		switch t.Kind {
		case checker.TypeVoid:
			if allowVoid {
				return ir.Type{Scalar: ir.Void}
			}
		case checker.TypeBoolean:
			return ir.Type{Scalar: ir.Boolean}
		case checker.TypeByte:
			return ir.Type{Scalar: ir.Byte}
		case checker.TypeInteger:
			return ir.Type{Scalar: ir.Integer}
		case checker.TypeLong:
			return ir.Type{Scalar: ir.Long}
		case checker.TypeLongLong:
			return ir.Type{Scalar: ir.LongLong}
		case checker.TypeLongPtr:
			return ir.Type{Scalar: ir.LongPtr}
		case checker.TypeSingle:
			return ir.Type{Scalar: ir.Single}
		case checker.TypeDouble:
			return ir.Type{Scalar: ir.Double}
		case checker.TypeDate:
			return ir.Type{Scalar: ir.Date}
		case checker.TypeCurrency:
			return ir.Type{Scalar: ir.Currency}
		case checker.TypeString:
			if t.StringLength != 0 {
				return ir.Type{Scalar: ir.FixedString, StringLength: t.StringLength}
			}
			return ir.Type{Scalar: ir.String}
		case checker.TypeVariant:
			return ir.Type{Scalar: ir.Variant}
		case checker.TypeObject:
			return ir.Type{Scalar: ir.Object}
		case checker.TypeClass:
			if class := l.classes[t.Symbol]; class != 0 {
				return ir.DeclaredAs(class)
			}
			if virtualClass(t.Symbol) != 0 || t.Symbol != nil && t.Symbol.Library == stdlib.IUnknown {
				return ir.Type{Scalar: ir.Object}
			}
		case checker.TypeStructure:
			if id := l.records[t.Symbol]; id != 0 {
				return ir.Type{Scalar: ir.Record, Record: id}
			}
		case checker.TypeArray:
			element := l.scalar(n, t.ElementType, false)
			if ir.ScalarValue(element) || ir.Wide(element) || element.Scalar == ir.Record || ir.IsObject(element) {
				array := ir.ArrayOf(element)
				if ir.IsObject(element) {
					array.Class, array.Builtin = l.classes[t.ElementType.Symbol], virtualClass(t.ElementType.Symbol)
					if autoNewDeclaration(n) {
						if array.Class == 0 && array.Builtin == 0 {
							l.unsupported(n, "As New array of a noncreatable class")
						}
						l.checkAutoClass(n, array.Class)
					}
				}
				return array
			}
		}
	}
	l.unsupported(n, fmt.Sprintf("type %s", t))
	return ir.Type{}
}

func (l *lowerer) verify() {
	for _, d := range ir.Verify(l.program) {
		l.diagnostics = append(l.diagnostics, ast.Diagnostic{File: ast.SourceFileOf(d.Source.Node), Loc: d.Source.Range, Code: DiagnosticInvalidIR, Message: d.Message})
	}
}

type procedureBuilder struct {
	*lowerer
	procedure           *ir.Procedure
	slots               map[*ast.Symbol]ir.SlotID
	statement           *ir.Statement
	nextValue           ir.ValueID
	types               map[ir.ValueID]ir.Type
	quietFloats         map[ir.ValueID]bool // Floating SSA values known not to contain a signaling NaN.
	fixedArrays         []*ast.Node
	referenceProviders  map[ir.ValueID]*referenceProvider
	referenceFixed      map[ir.ValueID]bool
	referencePlans      map[*ir.Statement][]*referenceProvider
	guardedReferences   int // Explicit ABI/scope captures need tokens during construction.
	referenceTokens     map[ir.ValueID][]ir.ValueID
	declarePaths        map[ir.ValueID]declareDestination
	declareReleased     map[ir.ValueID]bool
	declareSnapshots    map[ir.ValueID]declareVariantSnapshot
	declareEpoch        uint64
	referenceObjects    map[ir.ValueID][]ir.ValueID   // Instance owners of borrowed field storage.
	eventReferences     map[ir.ValueID]ir.Instruction // Explicit owner and field for WithEvents stores.
	autoReferences      map[ir.ValueID]autoReference
	interfaceReferences map[ir.ValueID]interfaceReference
	edges               []controlEdge
	nextSet             map[*ir.Statement]bool
	labels              map[*ast.Node]*ir.Statement
	exits               map[*ast.Node]*ir.Statement
	scope               ir.ScopeID
	objectCaptures      map[*ast.Node]ir.SlotID
	captures            map[*ast.Node]ir.SlotID
	earlyValues         map[*ast.Node]ir.ValueID // Calls evaluated ahead of the arguments around them.
	earlyReferences     map[*ast.Node]ir.ValueID
	divisionDestination ir.ValueID // Double Let destination for the specified error-side store.
}

func (b *procedureBuilder) addSlot(n *ast.Node, symbol *ast.Symbol, name string, t ir.Type, kind ir.SlotKind, byRef bool) ir.SlotID {
	id := ir.SlotID(len(b.procedure.Slots) + 1)
	slot := ir.Slot{ID: id, Name: name, Type: t, Kind: kind, ByRef: byRef, Source: source(n), AutoNew: b.autoNew(n), AutoClass: b.autoClass(n)}
	if kind == ir.Local && ir.Array(t) && symbol != nil {
		slot.Bounds = b.arrayBounds(symbol.ValueDeclaration)
	}
	b.procedure.Slots = append(b.procedure.Slots, slot)
	if symbol != nil {
		b.slots[symbol] = id
	}
	return id
}

func (b *procedureBuilder) declare() {
	n := b.procedure.Source.Node
	decl := n.AsFunctionDeclaration()
	if fixedString(decl.Type) {
		b.unsupported(n, "fixed-length Strings")
	}
	sig := b.checker.GetSignatureFromDeclaration(n)
	if sig == nil {
		b.unsupported(n, "unresolved signatures")
		return
	}
	b.procedure.ReturnType = b.scalar(n, sig.ReturnType, true)
	if b.procedure.Class != 0 {
		t := ir.InstanceOf(b.procedure.Class)
		if b.procedure.COMMember != nil {
			t = ir.ViewOf(b.procedure.Class)
		}
		id := b.addSlot(n, nil, "$me", t, ir.Parameter, false)
		b.procedure.Receiver = id
		b.procedure.Parameters = append(b.procedure.Parameters, id)
	}
	for _, param := range sig.Parameters {
		if fixedString(param.Declaration.AsParameterDeclaration().Type) {
			b.unsupported(param.Declaration, "fixed-length Strings")
		}
		paramArray := param.Modifiers&ast.ParameterParamArray != 0
		b.validateDefault(param)
		t := b.scalar(param.Declaration, param.Type, false)
		if ir.Array(t) && !param.IsByRef() && !paramArray {
			b.unsupported(param.Declaration, "ByVal declared array parameters")
		}
		id := b.addSlot(param.Declaration, param.Symbol, param.Name, t, ir.Parameter, param.IsByRef() || paramArray)
		b.procedure.Slots[id-1].ParamArray = paramArray
		b.procedure.Parameters = append(b.procedure.Parameters, id)
	}
	if decl.ResultSymbol != nil {
		b.procedure.ResultSlot = b.addSlot(n, decl.ResultSymbol, decl.ResultSymbol.Name, b.procedure.ReturnType, ir.FunctionResult, false)
	}
	b.declareInvocation(sig)
	var declarations []*ast.Node
	var collect func(*ast.Node)
	collect = func(node *ast.Node) {
		if node.Kind == ast.KindVariableStatement {
			declarations = append(declarations, node)
			return
		}
		node.ForEachChild(func(child *ast.Node) bool { collect(child); return false })
	}
	collect(decl.Body)
	for _, statement := range declarations {
		v := statement.AsVariableStatement()
		if v.Keyword == ast.KindCONST {
			b.constantDeclarations(statement)
			continue
		}
		if v.Keyword != ast.KindDIM && v.Keyword != ast.KindSTATIC {
			b.unsupported(statement, "local declaration")
			continue
		}
		for _, variable := range nodes(v.DeclarationList.AsVariableDeclarationList().Declarations) {
			if b.staticLocals[variable.Symbol] {
				continue // Owned by the module/instance, not this activation.
			}
			d := variable.AsVariableDeclaration()
			if d.Initializer != nil {
				b.unsupported(variable, "local initializers")
				continue
			}
			t := b.scalar(variable, b.checker.GetTypeOfSymbol(variable.Symbol), false)
			b.addSlot(variable, variable.Symbol, d.Name.AsIdentifier().Text, t, ir.Local, false)
			if d.Dimensions != nil && len(d.Dimensions.Nodes) > 0 {
				b.fixedArrays = append(b.fixedArrays, variable)
			}
		}
	}
	// Implicit locals have identifier declarations. Preserve source order, like
	// explicit declarations, without depending on symbol-table map iteration.
	var implicit func(*ast.Node)
	implicit = func(node *ast.Node) {
		s := node.Symbol
		if s != nil && s.Parent == n.Symbol && s.ValueDeclaration != nil && (s.ValueDeclaration.Kind == ast.KindIdentifier || s.ValueDeclaration.Kind == ast.KindReDimDeclaration) && b.slots[s] == 0 && !b.staticLocals[s] {
			b.addSlot(s.ValueDeclaration, s, s.Name, b.scalar(node, b.checker.GetTypeOfSymbol(s), false), ir.Local, false)
		}
		node.ForEachChild(func(child *ast.Node) bool { implicit(child); return false })
	}
	implicit(decl.Body)
}

func (b *procedureBuilder) body() {
	n := b.procedure.Source.Node
	if b.procedure.COMMember != nil {
		return
	}
	b.nextSet = make(map[*ir.Statement]bool)
	b.labels = make(map[*ast.Node]*ir.Statement)
	b.exits = make(map[*ast.Node]*ir.Statement)
	var labels func(*ast.Node)
	labels = func(node *ast.Node) {
		if node.Kind == ast.KindLabeledStatement {
			b.labels[node] = b.block(node)
		}
		node.ForEachChild(func(child *ast.Node) bool { labels(child); return false })
	}
	labels(n.AsFunctionDeclaration().Body)
	if len(b.fixedArrays) > 0 {
		b.newStatement(n)
		for _, variable := range b.fixedArrays {
			d := variable.AsVariableDeclaration()
			t := b.scalar(variable, b.checker.GetTypeOfSymbol(variable.Symbol), false)
			t.Form = ir.Reference
			ref := b.emit(ir.Instruction{Op: ir.OpAddress, Type: t, Slot: b.slots[variable.Symbol], Source: source(variable)})
			bounds := b.procedure.Slots[b.slots[variable.Symbol]-1].Bounds
			if len(bounds) != len(d.Dimensions.Nodes) {
				b.unsupported(variable, "unresolved fixed array bounds")
				continue
			}
			args := []ir.ValueID{ref, b.literal(variable, ir.Type{Scalar: ir.Long}, arrayTag(ir.ElementType(t))), b.literal(variable, ir.Type{Scalar: ir.Long}, 2)}
			for _, bound := range bounds {
				args = append(args, b.literal(variable, ir.Type{Scalar: ir.Long}, int64(bound.Lower)), b.literal(variable, ir.Type{Scalar: ir.Long}, int64(bound.Upper)))
			}
			in := ir.Instruction{Op: ir.OpArrayResize, Integer: int64(t.StringLength), Type: ir.Type{Scalar: ir.Void, Form: ir.Result}, Effects: ir.MayRaise | ir.WritesStorage | ir.ManagesLifetime, Args: args, Source: source(variable)}
			if t.Scalar == ir.ArrayObject {
				in.Class, in.Integer = t.Class, int64(t.Builtin)
			}
			resize := b.emit(in)
			b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{resize}, OnError: ir.Propagate, Source: source(variable)})
		}
	}
	b.sequence(n.AsFunctionDeclaration().Body)
	b.newStatement(n) // Normal completion reads the current function result slot.
	b.statement.End = ir.Return
	b.resolveEdges()
}

func (b *procedureBuilder) lowerStatement(statement *ast.Node) {
	if statement == nil || statement.Kind == ast.KindAttributeStatement {
		return
	}
	if statement.Kind == ast.KindBlock {
		b.sequence(statement)
		return
	}
	if statement.Kind == ast.KindLabeledStatement {
		b.activate(b.labels[statement])
		b.lowerStatement(statement.AsLabeledStatement().Statement)
		return
	}
	b.newStatement(statement)
	switch statement.Kind {
	case ast.KindLSetStatement, ast.KindRSetStatement:
		b.alignAssignment(statement)
	case ast.KindGraphicsStatement:
		b.graphics(statement)
	case ast.KindStopStatement:
		b.emit(ir.Instruction{Op: ir.OpStop, Type: ir.Type{Scalar: ir.Void}, Effects: ir.CallsExternal | ir.WritesStorage, Source: source(statement)})
	case ast.KindEndStatement:
		b.emit(ir.Instruction{Op: ir.OpEnd, Type: ir.Type{Scalar: ir.Void}, Effects: ir.CallsExternal | ir.WritesStorage | ir.ReadsFileState | ir.WritesFileState, Source: source(statement)})
		b.statement.End = ir.Halt
	case ast.KindBeepStatement:
		b.operation(statement, ir.OpBeep, ir.Type{Scalar: ir.Void}, ir.MayRaise|ir.CallsExternal|ir.WritesStorage)
	case ast.KindLoadStatement, ast.KindUnloadStatement:
		b.formStatement(statement)
	case ast.KindRaiseEventStatement:
		b.call(statement)
	case ast.KindDebugPrintStatement:
		b.debugPrint(statement)
	case ast.KindPrintMethodStatement:
		b.printMethod(statement)
	case ast.KindOpenStatement, ast.KindCloseStatement, ast.KindPrintStatement, ast.KindLineInputStatement, ast.KindSeekStatement, ast.KindGetStatement, ast.KindPutStatement, ast.KindWriteStatement, ast.KindInputStatement, ast.KindLockStatement, ast.KindUnlockStatement, ast.KindNameStatement:
		b.fileStatement(statement)
	case ast.KindIfStatement:
		b.ifStatement(statement)
	case ast.KindSelectStatement:
		b.selectStatement(statement)
	case ast.KindOnGotoStatement, ast.KindOnGosubStatement:
		b.onGotoStatement(statement)
	case ast.KindWhileStatement:
		b.whileStatement(statement)
	case ast.KindDoStatement:
		b.doStatement(statement)
	case ast.KindForStatement:
		b.forStatement(statement)
	case ast.KindForEachStatement:
		b.forEachStatement(statement)
	case ast.KindOnErrorStatement:
		n := statement.AsOnErrorStatement()
		b.statement.ErrorMode = n.Mode
		if n.Target != nil {
			b.link(b.statement, b.labels[n.Target.AsGotoStatement().Target.ValueDeclaration], -1)
		}
	case ast.KindResumeStatement:
		n := statement.AsResumeStatement()
		b.statement.End = ir.Resume
		b.statement.ResumeMode = n.Mode
		if n.Target != nil {
			b.link(b.statement, b.labels[n.Target.AsGotoStatement().Target.ValueDeclaration], 1)
		}
	case ast.KindErrorStatement:
		value := b.coerce(statement, b.expression(statement.AsErrorStatement().Expression), ir.Type{Scalar: ir.Variant})
		// Error uses fresh default properties; Err.Raise can inherit explicit
		// properties. Evaluate the number before clearing the previous Err.
		b.operation(statement, ir.OpErrClear, ir.Type{Scalar: ir.Void}, ir.WritesStorage|ir.ManagesLifetime|ir.WritesAmbientErr)
		args := []ir.ValueID{value}
		for len(args) < 5 {
			args = append(args, b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: ir.Type{Scalar: ir.Variant}, Integer: 2, Source: source(statement)}))
		}
		b.operation(statement, ir.OpErrRaise, ir.Type{Scalar: ir.Void}, ir.MayRaise|ir.WritesStorage|ir.ManagesLifetime|ir.WritesAmbientErr, args...)
	case ast.KindWithStatement:
		if t := b.checker.GetTypeAtLocation(statement.AsWithStatement().Expression); t.Kind == checker.TypeObject || t.Kind == checker.TypeClass || t.Kind == checker.TypeVariant {
			b.objectWith(statement)
		} else {
			b.recordWith(statement)
		}
	case ast.KindGosubStatement:
		b.gosubStatement(statement)
	case ast.KindGosubReturnStatement:
		b.statement.ReturnAddress = b.operation(statement, ir.OpGosubPop, ir.Type{Scalar: ir.GosubAddress}, ir.MayRaise|ir.WritesStorage|ir.ManagesLifetime)
		b.statement.End = ir.GosubReturn
		next := b.block(statement)
		b.link(b.statement, next, 0)
		b.activate(next)
	case ast.KindGotoStatement:
		target := statement.AsGotoStatement().Target
		if target == nil || b.labels[target.ValueDeclaration] == nil {
			b.unsupported(statement, "unresolved GoTo target")
		} else {
			b.jump(b.labels[target.ValueDeclaration])
		}
	case ast.KindVariableStatement: // Storage belongs to the activation, module or instance.
	case ast.KindLetStatement, ast.KindSetStatement:
		a := statement.AsLetStatement()
		if symbol := b.checker.GetSymbolAtLocation(a.LExpression); symbol != nil {
			if field, ok := errorField(symbol.Library); ok {
				value := b.coerce(statement, b.expression(a.RExpression), ir.Type{Scalar: ir.Variant})
				b.operation(statement, ir.OpErrSet, ir.Type{Scalar: ir.Void}, ir.MayRaise|ir.ManagesLifetime|ir.WritesStorage|ir.WritesAmbientErr, b.literal(statement, ir.Type{Scalar: ir.Long}, field), value)
				break
			}
		}
		if r := b.checker.GetCallResolution(a.LExpression); r != nil && (r.Kind == checker.CallPropertyLet || r.Kind == checker.CallPropertySet) {
			b.call(a.LExpression)
			break
		}
		if r := b.checker.GetCallResolution(a.LExpression); r != nil && r.Kind == checker.CallDynamic {
			b.dynamicInvoke(a.LExpression, r, 0)
			break
		}
		if statement.Kind == ast.KindLetStatement && b.recordAssignment(statement, a.LExpression, a.RExpression) {
			break
		}
		storage := b.checker.GetStorageAtLocation(a.LExpression)
		if b.byRefVariantAssignment(statement, a.LExpression, a.RExpression, storage) {
			break
		}
		if statement.Kind == ast.KindSetStatement && b.variantSetAssignment(statement, a.LExpression, a.RExpression, storage) {
			break
		}
		if storage.Kind == checker.StorageArrayElement || storage.Kind == checker.StorageDynamic || b.isRecordField(storage) || b.isClassField(storage) {
			var value, ref ir.ValueID
			b.evaluateIndices(storage.Resolution, a.RExpression)
			if statement.Kind == ast.KindSetStatement {
				value = b.objectExpression(a.RExpression)
				value = b.conversion(statement, value, b.checker.GetAssignmentConversion(statement))
			} else {
				variant := storage.Type.Kind == checker.TypeVariant
				var source ir.ValueID
				if s := b.variantVariable(ast.SkipParentheses(a.RExpression)); variant && s != nil && b.runsCode(a.LExpression) {
					source = b.reference(ast.SkipParentheses(a.RExpression), s) // Read after the indices.
				} else {
					value = b.assignmentValue(a.RExpression, 0)
				}
				if storage.Kind == checker.StorageArrayElement && storage.Type.Kind == checker.TypeVariant {
					// The default value of an object follows after the indices.
					ref = b.reference(a.LExpression, storage)
				}
				if source != 0 {
					if ref == 0 {
						ref = b.reference(a.LExpression, storage)
					}
					value = b.readReference(a.RExpression, source)
				}
				floating := storage.Type.Kind == checker.TypeSingle || storage.Type.Kind == checker.TypeDouble || storage.Type.Kind == checker.TypeDate
				if !floating || !(ir.Floating(b.types[value]) || b.types[value].Scalar == ir.Variant) || b.interfaceFields[storage.Symbol] != nil {
					value = b.conversion(statement, value, b.checker.GetAssignmentConversion(statement))
				}
			}
			if ref == 0 {
				ref = b.reference(a.LExpression, storage)
			}
			if statement.Kind == ast.KindLetStatement {
				if b.floatAssignment(statement, ref, value) {
					break
				}
			}
			b.writeReference(statement, ref, value)
			break
		}
		slot := b.storage(a.LExpression, storage)
		if slot == 0 {
			break // storage already reported why the target cannot be lowered.
		}
		ref := ir.ValueID(0)
		if storage.Type.Kind == checker.TypeDouble || storage.Type.Kind == checker.TypeSingle || storage.Type.Kind == checker.TypeDate {
			ref = b.emit(ir.Instruction{Op: ir.OpAddress, Type: ir.Type{Scalar: b.procedure.Slots[slot-1].Type.Scalar, Form: ir.Reference}, Slot: slot, Source: source(a.LExpression)})
		}
		value := ir.ValueID(0)
		if statement.Kind == ast.KindSetStatement {
			value = b.objectExpression(a.RExpression)
		} else {
			value = b.assignmentValue(a.RExpression, ref)
		}
		if statement.Kind == ast.KindLetStatement && b.floatAssignment(statement, ref, value) {
			break
		}
		value = b.conversion(statement, value, b.checker.GetAssignmentConversion(statement))
		b.store(statement, slot, value)
	case ast.KindCallStatement:
		b.call(statement.AsCallStatement().Expression)
	case ast.KindMidAssignmentStatement:
		b.midAssignment(statement)
	case ast.KindReDimStatement:
		b.reDim(statement)
	case ast.KindEraseStatement:
		for _, target := range statement.AsEraseStatement().Expressions.Nodes {
			ref := b.reference(target, b.checker.GetStorageAtLocation(target))
			b.operation(statement, ir.OpArrayErase, ir.Type{Scalar: ir.Void}, ir.MayRaise|ir.WritesStorage|ir.ManagesLifetime, ref)
		}
	case ast.KindExitStatement:
		if statement.AsExitStatement().Target == b.procedure.Source.Node {
			b.statement.End = ir.Return
			b.statement.ExplicitExit = true
		} else if exit := b.exits[statement.AsExitStatement().Target]; exit != nil {
			b.jump(exit)
		} else {
			b.unsupported(statement, "unresolved Exit target")
		}
	default:
		b.unsupported(statement, "statement kind "+fmt.Sprint(statement.Kind))
	}
}

func (b *procedureBuilder) newStatement(n *ast.Node) {
	b.activate(b.block(n))
}

func (b *procedureBuilder) emit(in ir.Instruction) ir.ValueID {
	if ir.AtomicSlot(b.program, b.procedure, in.Slot) {
		switch in.Op {
		case ir.OpLoad, ir.OpStore:
			in.Effects |= ir.Synchronizes
		case ir.OpAddress:
			b.unsupported(in.Source.Node, "taking the address of @vambas-atomic storage (including ByRef arguments)")
		}
	}
	if in.Op == ir.OpTry && b.procedure.RecordConversion != nil {
		in.OnError = ir.PropagateOutOfMemory
	}
	var previous ir.Instruction
	if last := len(b.statement.Instructions) - 1; last >= 0 {
		previous = b.statement.Instructions[last]
	}
	if ir.Managed(in.Type) && ir.BorrowedObjectOperand(in, previous) == 0 && !ir.BorrowedSinkLoad(b.procedure, in) {
		in.Ownership = ir.Owned
		if in.Op == ir.OpStringLiteral || in.Op == ir.OpNullString || in.Op == ir.OpVariantConstant || in.Op == ir.OpDecimalConstant || in.Op == ir.OpObjectNull {
			in.Ownership = ir.Immortal
		}
		if in.Op == ir.OpLoad || in.Op == ir.OpTry {
			in.Effects |= ir.ManagesLifetime
		}
	}
	if in.Op == ir.OpStore && len(in.Args) == 1 && b.types[in.Args[0]].Scalar == ir.String {
		in.Effects |= ir.ManagesLifetime
	}
	if in.Op != ir.OpStore {
		b.nextValue++
		in.ID = b.nextValue
		b.types[in.ID] = in.Type
	}
	if ir.Floating(in.Type) {
		// Unchecked operations do not reject signaling NaN operands.
		finite := in.Op == ir.OpConstant && !math.IsInf(in.Float, 0) && !math.IsNaN(in.Float) ||
			in.Unchecked == 0 && (in.Op == ir.OpConvert || in.Op == ir.OpAdd || in.Op == ir.OpSubtract ||
				in.Op == ir.OpMultiply || in.Op == ir.OpDivide || in.Op == ir.OpNegate) ||
			in.Op == ir.OpScalarLibrary && in.Library == stdlib.Abs
		if in.Op == ir.OpTry {
			finite = b.quietFloats[in.Args[0]]
		}
		if finite {
			if b.quietFloats == nil {
				b.quietFloats = make(map[ir.ValueID]bool)
			}
			b.quietFloats[in.ID] = true
		}
	}
	if in.Ownership == ir.Owned {
		b.statement.Cleanup = append(b.statement.Cleanup, in.ID)
	}
	b.statement.Instructions = append(b.statement.Instructions, in)
	b.trackDeclareValue(in)
	b.trackReferenceProvider(in)
	return in.ID
}

func (b *procedureBuilder) operation(n *ast.Node, op ir.Op, t ir.Type, effects ir.Effects, args ...ir.ValueID) ir.ValueID {
	if effects&ir.MayRaise != 0 {
		t = ir.ResultOf(t)
	}
	id := b.emit(ir.Instruction{Op: op, Type: t, Args: args, Effects: effects, Source: source(n)})
	if t.IsResult() {
		t = ir.SuccessType(t)
		id = b.emit(ir.Instruction{Op: ir.OpTry, Type: t, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
	}
	return id
}

// unchecked selects the checks left out at n. A per-line setting can refine
// the program default here.
func (b *procedureBuilder) unchecked(n *ast.Node) ir.CheckSet {
	if b.uncheckedFloating {
		return ir.FloatingChecks
	}
	return 0
}

// floatingOperation emits an operation that leaves out the floating-point
// checks selected at n when it is typed floating arithmetic, comparison,
// conversion or assignment. Other operations keep their effects.
func (b *procedureBuilder) floatingOperation(
	n *ast.Node,
	op ir.Op,
	t ir.Type,
	effects ir.Effects,
	args ...ir.ValueID,
) ir.ValueID {
	types := make([]ir.Type, len(args))
	for i, arg := range args {
		types[i] = b.types[arg]
	}
	unchecked := b.unchecked(n) & ir.FloatingChecks
	if unchecked == 0 || !ir.FloatingCheckOperation(op, types, t) {
		return b.operation(n, op, t, effects, args...)
	}
	return b.emit(ir.Instruction{
		Op:        op,
		Type:      t,
		Args:      args,
		Effects:   effects &^ ir.MayRaise,
		Unchecked: unchecked,
		Source:    source(n),
	})
}

func (b *procedureBuilder) storage(n *ast.Node, s *checker.Storage) ir.SlotID {
	if s != nil && s.Resolution != nil && s.Resolution.Kind == checker.CallArrayReference {
		return b.storage(n, b.checker.GetStorageAtLocation(s.Resolution.Target))
	}
	if s == nil || s.Kind != checker.StorageVariable || !s.Writable || !s.Addressable || s.Receiver != nil && b.checker.GetTypeAtLocation(s.Receiver).Kind != checker.TypeModule || s.WithTarget != nil || len(s.Indices) != 0 || s.Symbol == nil {
		b.unsupported(n, "nonlocal or unresolved storage")
		return 0
	}
	if id := b.slots[s.Symbol]; id != 0 {
		return id
	}
	if global := b.globals[s.Symbol]; global != 0 {
		g := b.program.Globals[global-1]
		id := b.addSlot(n, s.Symbol, g.Name, g.Type, ir.GlobalAlias, false)
		b.procedure.Slots[id-1].Global = global
		b.procedure.Slots[id-1].AutoNew = g.AutoNew
		b.procedure.Slots[id-1].AutoClass = g.AutoClass
		return id
	}
	b.unsupported(n, "undeclared storage")
	return 0
}

func (b *procedureBuilder) expression(n *ast.Node) ir.ValueID {
	value := b.valueExpression(n)
	if b.types[value].Scalar == ir.FixedString {
		value = b.coerce(n, value, ir.Type{Scalar: ir.String})
	}
	return value
}

func (b *procedureBuilder) valueExpression(n *ast.Node) ir.ValueID {
	if value, ok := b.earlyValue(n); ok {
		return value
	}
	value := b.rawExpression(n)
	for _, r := range b.checker.GetValueResolutions(n) {
		value = b.resolvedCall(n, r, value)
	}
	return value
}
func (b *procedureBuilder) rawExpression(n *ast.Node) ir.ValueID {
	if value, ok := b.earlyValue(n); ok {
		return value
	}
	value := b.writtenExpression(n)
	if r, ok := b.checker.GetArgumentDefault(n); r != nil {
		value = b.coerce(n, b.resolvedCall(n, r, value), ir.Type{Scalar: ir.Variant})
	} else if ok {
		value = b.objectValue(n, b.coerce(n, value, ir.Type{Scalar: ir.Variant}), 1)
	}
	return value
}

// writtenExpression is the value without the default member that parentheses
// around an argument select.
func (b *procedureBuilder) writtenExpression(n *ast.Node) ir.ValueID {
	if b.checker.GetCallResolution(n) != nil {
		return b.call(n)
	}
	t := b.scalar(n, b.checker.GetTypeAtLocation(n), false)
	switch n.Kind {
	case ast.KindCallExpression:
		if symbol := b.checker.GetSymbolAtLocation(n); symbol != nil && symbol.Library == stdlib.Err {
			return b.errorGet(n, 0, t)
		}
		if s := b.checker.GetStorageAtLocation(n); b.isClassField(s) {
			return b.readReference(n, b.reference(n, s))
		}
	case ast.KindMeExpression:
		return b.me(n)
	case ast.KindNOTHING:
		return b.emit(ir.Instruction{Op: ir.OpObjectNull, Type: t, Source: source(n)})
	case ast.KindNewExpression:
		if class := b.classes[b.checker.GetTypeAtLocation(n).Symbol]; class != 0 {
			return b.classOperation(n, ir.OpClassNew, class, ir.MayRaise|ir.ManagesLifetime)
		}
		kind := virtualClass(b.checker.GetTypeAtLocation(n).Symbol)
		if kind == 0 {
			b.unsupported(n, "external object construction")
			return 0
		}
		id := b.operation(n, ir.OpObjectNew, t, ir.MayRaise|ir.ManagesLifetime, b.literal(n, ir.Type{Scalar: ir.Long}, int64(kind)))
		return id
	case ast.KindEMPTY, ast.KindNULL:
		value := int64(0)
		if n.Kind == ast.KindNULL {
			value = 1
		}
		return b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: t, Integer: value, Source: source(n)})
	case ast.KindStringLiteral:
		return b.stringLiteral(n, utf16.Encode([]rune(n.AsStringLiteral().Text)), false)
	case ast.KindDateLiteral:
		value, ok := b.checker.GetDateLiteralValue(n)
		if !ok {
			b.unsupported(n, "invalid date literal")
			return 0
		}
		return b.numericLiteral(n, t, value)
	case ast.KindTRUE, ast.KindFALSE:
		value := int64(0)
		if n.Kind == ast.KindTRUE {
			value = -1
		}
		return b.literal(n, t, value)
	case ast.KindNumericLiteral:
		if ir.Wide(t) {
			return b.wideLiteral(n, n.AsNumericLiteral().Text, t, false)
		}
		if t.Scalar == ir.Currency {
			return b.currencyLiteral(n, n.AsNumericLiteral().Text)
		}
		if ir.Floating(t) {
			text := strings.ReplaceAll(strings.ToLower(strings.TrimRight(n.AsNumericLiteral().Text, "!#")), "d", "e")
			bits := 64
			if t.Scalar == ir.Single {
				bits = 32
			}
			value, err := strconv.ParseFloat(text, bits)
			if err != nil || math.IsInf(value, 0) || math.IsNaN(value) {
				b.unsupported(n, "floating literal")
				return 0
			}
			return b.emit(ir.Instruction{Op: ir.OpConstant, Type: t, Float: value, Source: source(n)})
		}
		value, ok := b.checker.GetNumericLiteralValue(n)
		if !ok {
			b.unsupported(n, "integral literal")
			return 0
		}
		return b.literal(n, t, int64(value))
	case ast.KindIdentifier, ast.KindPropertyAccessExpression:
		if symbol := b.checker.GetSymbolAtLocation(n); symbol != nil && symbol.Flags&ast.SymbolFlagsClass != 0 && b.globals[symbol] != 0 {
			g := b.program.Globals[b.globals[symbol]-1]
			slot := b.slots[symbol]
			if slot == 0 {
				slot = b.addSlot(n, symbol, g.Name, g.Type, ir.GlobalAlias, false)
				b.procedure.Slots[slot-1].Global = g.ID
				b.procedure.Slots[slot-1].AutoClass = g.AutoClass
			}
			return b.load(n, slot)
		}
		if symbol := b.checker.GetSymbolAtLocation(n); symbol != nil {
			if field, ok := errorField(symbol.Library); ok {
				return b.errorGet(n, field, t)
			}
		}
		if units, null, ok := b.constantString(n, 0); ok {
			return b.stringLiteral(n, units, null)
		}
		if symbol := b.checker.GetSymbolAtLocation(n); symbol != nil && symbol.Library == stdlib.BinaryCompare {
			return b.literal(n, t, 0)
		}
		if b.constantEmpty(n, 0) {
			return b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: t, Source: source(n)})
		}
		if value, ok := b.checker.GetWideConstantValue(b.checker.GetSymbolAtLocation(n)); ok {
			return b.literal(n, t, value)
		}
		if value, ok := b.checker.GetCurrencyConstantValue(b.checker.GetSymbolAtLocation(n)); ok {
			return b.coerce(n, b.literal(n, ir.Type{Scalar: ir.Currency}, value), t)
		}
		if value, ok := b.checker.GetNumericConstantValue(b.checker.GetSymbolAtLocation(n)); ok {
			if from := b.checker.GetNumericConstantType(b.checker.GetSymbolAtLocation(n)); t.Scalar == ir.Variant && from != nil && from.Kind == checker.TypeDate {
				return b.coerce(n, b.numericLiteral(n, ir.Type{Scalar: ir.Date}, value), t)
			}
			return b.numericLiteral(n, t, value)
		}
		if value, ok := b.checker.GetEnumMemberValue(b.checker.GetSymbolAtLocation(n)); ok {
			return b.literal(n, t, value)
		}
		if s := b.checker.GetStorageAtLocation(n); b.isRecordField(s) || b.isClassField(s) {
			return b.readReference(n, b.reference(n, s))
		}
		id := b.storage(n, b.checker.GetStorageAtLocation(n))
		if ir.Managed(t) {
			return b.managedStorage(n, ir.OpLoadManaged, t, id)
		}
		return b.emit(ir.Instruction{Op: ir.OpLoad, Type: t, Slot: id, Source: source(n)})
	case ast.KindParenthesizedExpression:
		return b.rawExpression(n.AsParenthesizedExpression().Inner)
	case ast.KindInputExpression:
		return b.inputExpression(n)
	case ast.KindTypeOfExpression:
		return b.typeOfExpression(n)
	case ast.KindPrefixUnaryExpression:
		u := n.AsPrefixUnaryExpression()
		if u.Operator == ast.KindADDRESSOF {
			return b.addressOf(n)
		}
		if ir.Wide(t) {
			if u.Operator == ast.KindMINUS && u.Operand.Kind == ast.KindNumericLiteral {
				return b.wideLiteral(n, u.Operand.AsNumericLiteral().Text, t, true)
			}
		}
		if t.Scalar == ir.Currency && u.Operator == ast.KindMINUS && u.Operand.Kind == ast.KindNumericLiteral && b.checker.GetTypeAtLocation(u.Operand).Kind == checker.TypeCurrency {
			return b.currencyLiteral(n, "-"+u.Operand.AsNumericLiteral().Text)
		}
		var value ir.ValueID
		if t.Scalar == ir.Variant && (u.Operator == ast.KindMINUS || u.Operator == ast.KindNOT) {
			value = b.valueOperand(u.Operand)
		} else {
			value = b.expression(u.Operand)
		}
		value = b.coerce(n, value, t)
		switch u.Operator {
		case ast.KindPLUS:
			return value
		case ast.KindMINUS:
			if t.Scalar == ir.Date {
				v := b.coerce(n, value, ir.Type{Scalar: ir.Double})
				return b.coerce(n, b.floatingOperation(n, ir.OpNegate, ir.Type{Scalar: ir.Double}, ir.MayRaise, v), t)
			}
			if t.Scalar == ir.Currency {
				return b.operation(n, ir.OpNegate, t, ir.MayRaise, value)
			}
			if t.Scalar == ir.Variant {
				return b.operation(n, ir.OpNegate, t, ir.MayRaise|ir.ManagesLifetime, value)
			}
			if t.Scalar == ir.Integer || t.Scalar == ir.Long || ir.Wide(t) || ir.Floating(t) {
				return b.floatingOperation(n, ir.OpNegate, t, ir.MayRaise, value)
			}
		case ast.KindNOT:
			if t.Scalar == ir.Variant {
				return b.operation(n, ir.OpNot, t, ir.MayRaise|ir.ManagesLifetime, value)
			}
			return b.operation(n, ir.OpNot, t, 0, value)
		}
	case ast.KindBinaryExpression:
		return b.binary(n, t)
	}
	b.unsupported(n, "expression kind "+fmt.Sprint(n.Kind))
	return 0
}

func (b *procedureBuilder) literal(n *ast.Node, t ir.Type, value int64) ir.ValueID {
	return b.emit(ir.Instruction{Op: ir.OpConstant, Type: t, Integer: value, Source: source(n)})
}

func (b *procedureBuilder) conversion(n *ast.Node, value ir.ValueID, c *checker.Conversion) ir.ValueID {
	// Let evaluates an object held by a Variant. Argument transport and Set
	// deliberately retain the reference, so this belongs to assignment lowering.
	if n.Kind == ast.KindLetStatement && c != nil && c.From.Kind == checker.TypeVariant && c.To.Kind == checker.TypeVariant && c.Defaults != 0 {
		value = b.objectValue(n, value, c.Defaults)
	}
	if c != nil && c.Kind == checker.ConversionDeferred && c.From.Kind == checker.TypeObject && c.To.Kind != checker.TypeObject && c.To.Kind != checker.TypeClass {
		value = b.coerce(n, value, ir.Type{Scalar: ir.Variant})
		value = b.objectValue(n, value, c.Defaults)
		return b.coerce(n, value, b.scalar(n, c.To, false))
	}
	if c == nil || c.Kind != checker.ConversionIdentity && c.Kind != checker.ConversionLet && c.Kind != checker.ConversionSet {
		b.unsupported(n, "unresolved or non-scalar conversion")
		return 0
	}
	from, to := b.scalar(n, c.From, false), b.scalar(n, c.To, false)
	from = ir.StringValueType(from)
	// VBA expression coercion produces String contents. Width conversion belongs
	// to the concrete destination write, including a compiled field setter.
	to = ir.StringValueType(to)
	if (!ir.SameType(b.types[value], from) && !ir.ObjectWidens(b.types[value], from) || ir.Array(from) && b.types[value] != from) && !(c.Kind == checker.ConversionSet && from.Scalar == ir.Variant && ir.IsObject(b.types[value]) && ir.IsObject(to)) {
		b.unsupported(n, "conversion with unresolved source semantics")
		return 0
	}
	if c.Kind == checker.ConversionSet {
		value = b.coerce(n, value, ir.Type{Scalar: ir.Object})
	}
	if class := b.classes[c.To.Symbol]; ir.IsObject(b.types[value]) &&
		(class != 0 && !b.copiesDeclaredObject(n, from, to) || c.To.Symbol != nil && c.To.Symbol.Library == stdlib.IUnknown) {
		op := ir.OpClassCast
		if n.Kind == ast.KindSetStatement && len(b.statement.Instructions) != 0 {
			rhs := b.statement.Instructions[len(b.statement.Instructions)-1]
			if rhs.ID == value && rhs.Ownership == ir.Owned {
				op = ir.OpClassCastMove
			}
		}
		value = b.classOperation(n, op, class, ir.MayRaise|ir.ManagesLifetime, value)
	}
	if c.To.Kind == checker.TypeClass && virtualClass(c.To.Symbol) != 0 && ir.IsObject(b.types[value]) {
		b.operation(n, ir.OpObjectCheck, ir.Type{Scalar: ir.Void}, ir.MayRaise, value, b.literal(n, ir.Type{Scalar: ir.Long}, int64(virtualClass(c.To.Symbol))))
	}
	return b.coerce(n, value, to)
}

func (b *procedureBuilder) copiesDeclaredObject(n *ast.Node, from, to ir.Type) bool {
	if n.Kind != ast.KindSetStatement || from != to {
		return false
	}
	// A WithEvents assignment selects the event source before evaluating the
	// destination receiver and changing its subscription.
	dst := b.checker.GetStorageAtLocation(n.AsLetStatement().LExpression)
	if b.isClassField(dst) {
		f := b.classFields[dst.Symbol]
		return !b.program.Classes[f.class-1].Fields[f.index].WithEvents
	}
	return true
}

func (b *procedureBuilder) coerce(n *ast.Node, value ir.ValueID, to ir.Type) ir.ValueID {
	if folded, ok := b.foldLocaleConversion(n, value, to); ok {
		return folded
	}
	from := b.types[value]
	if ir.ObjectWidens(from, to) {
		return value
	}
	if from == (ir.Type{Scalar: ir.Object}) && to.Form == ir.Value && (ir.ScalarValue(to) || ir.Wide(to)) && to.Scalar != ir.Variant {
		variant := b.coerce(n, value, ir.Type{Scalar: ir.Variant})
		return b.coerce(n, b.objectValue(n, variant, 0), to)
	}
	if from == (ir.Type{Scalar: ir.Variant}) && to.Scalar != ir.Variant && ir.BorrowVariantHeaderSource(to) && b.rawCallResult(value) {
		if ir.IsObject(to) && b.procedure.Invocation != nil && b.procedure.Invocation.Enumeration {
			return b.operation(n, ir.OpUnknownReference, to, ir.MayRaise|ir.ManagesLifetime|ir.CallsExternal, value)
		}
		return b.operation(n, ir.OpCallConvert, to, ir.COMCallEffects|ir.MayRaise, value)
	}
	if ir.SameType(from, to) && (!ir.Array(from) || from == to) {
		// The same-type conversion only rejects a signaling NaN.
		if ir.Floating(from) && !b.quietFloats[value] && b.unchecked(n)&ir.FloatingChecks == 0 {
			return b.operation(n, ir.OpConvert, to, ir.MayRaise, value)
		}
		return value
	}
	if effects, ok := ir.TypedTextConversionEffects(from, to); ok {
		return b.operation(n, ir.OpConvert, to, effects, value)
	}
	if effects, ok := ir.BooleanConversionEffects(from, to); ok {
		return b.operation(n, ir.OpConvert, to, effects, value)
	}
	if effects, ok := ir.IntegerConversionEffectsForTarget(from, to, b.program.PointerBits); ok {
		return b.operation(n, ir.OpConvert, to, effects, value)
	}
	if effects, ok := ir.SingleConversionEffects(from, to); ok {
		return b.floatingOperation(n, ir.OpConvert, to, effects, value)
	}
	if effects, ok := ir.DoubleConversionEffects(from, to); ok {
		return b.floatingOperation(n, ir.OpConvert, to, effects, value)
	}
	if effects, ok := ir.CurrencyConversionEffectsForProfile(from, to, b.program.PointerBits, b.program.CurrencyLongLongCompatible); ok {
		return b.operation(n, ir.OpConvert, to, effects, value)
	}
	if from.Scalar == ir.Date && (to.Scalar == ir.Currency || ir.Wide(to)) ||
		to.Scalar == ir.Date && (from.Scalar == ir.Currency || ir.Wide(from)) {
		return b.coerce(n, b.coerce(n, value, ir.Type{Scalar: ir.Double}), to)
	}
	if from.Scalar == ir.Currency && to.Scalar == ir.LongPtr {
		return b.coerce(n, b.coerce(n, value, ir.Type{Scalar: ir.LongLong}), to)
	}
	if to.Scalar == ir.Currency && (from.Scalar == ir.StringLiteral || from.Scalar == ir.String || from.Scalar == ir.FixedString) {
		view := b.coerce(n, value, ir.Type{Scalar: ir.StringView})
		return b.coerce(n, view, to)
	}
	if from.Scalar == ir.StringLiteral {
		if to.Scalar == ir.StringView || to.Scalar == ir.FixedString {
			return b.operation(n, ir.OpConvert, to, 0, value)
		}
		if to.Scalar == ir.String || to.Scalar == ir.Variant {
			return b.operation(n, ir.OpConvert, to, ir.MayRaise|ir.ManagesLifetime, value)
		}
		return b.coerce(n, b.coerce(n, value, ir.Type{Scalar: ir.String}), to)
	}
	if from.Scalar == ir.FixedString {
		if to.Scalar == ir.StringView {
			return b.operation(n, ir.OpConvert, to, 0, value)
		}
		if to.Scalar == ir.String {
			return b.operation(n, ir.OpConvert, to, ir.MayRaise|ir.ManagesLifetime, value)
		}
		return b.coerce(n, b.coerce(n, value, ir.Type{Scalar: ir.String}), to)
	}
	if to.Scalar == ir.FixedString {
		if literal := b.literalConversionInput(value); literal != value {
			return b.coerce(n, literal, to)
		}
		view := b.coerce(n, value, ir.Type{Scalar: ir.StringView})
		return b.operation(n, ir.OpConvert, to, 0, view)
	}
	if from.Scalar == ir.String && to == (ir.Type{Scalar: ir.StringView}) {
		if view, ok := b.reborrowString(value); ok {
			return view
		}
		return b.operation(n, ir.OpConvert, to, 0, value)
	}
	if from.Scalar == ir.StringView && (to.Scalar == ir.String || to.Scalar == ir.Variant) {
		return b.operation(n, ir.OpConvert, to, ir.MayRaise|ir.ManagesLifetime, value)
	}
	if from.Scalar == ir.String && to == (ir.Type{Scalar: ir.Variant}) {
		if literal := b.literalConversionInput(value); literal != value {
			return b.coerce(n, literal, to)
		}
		if view, ok := b.reborrowString(value); ok {
			return b.coerce(n, view, to)
		}
	}
	if ir.Floating(from) && to.Scalar == ir.Variant && !b.quietFloats[value] {
		value = b.coerce(n, value, from)
	}
	if ir.Wide(from) && to.Scalar == ir.Variant {
		return b.operation(n, ir.OpBox, to, ir.MayRaise|ir.ManagesLifetime, value)
	}
	if ir.Wide(from) || ir.Wide(to) {
		if ir.Wide(to) && (from.Scalar == ir.String || from.Scalar == ir.Currency || from.Scalar == ir.Date || ir.IsObject(from)) {
			return b.coerce(n, b.coerce(n, value, ir.Type{Scalar: ir.Variant}), to)
		}
		effects, ok := ir.WideConversionEffectsForTarget(from, to, b.program.PointerBits)
		if !ok {
			b.unsupported(n, "wide conversion from "+from.String()+" to "+to.String())
			return 0
		}
		return b.operation(n, ir.OpConvert, to, effects, value)
	}
	if to.Scalar == ir.Variant && ir.VariantPayload(from) {
		return b.operation(n, ir.OpBox, to, ir.MayRaise|ir.ManagesLifetime, value)
	}
	if from.Scalar == ir.Variant && ir.VariantPayload(to) {
		return b.operation(n, ir.OpUnbox, to, ir.MayRaise|ir.ManagesLifetime, value)
	}
	if from.Scalar == ir.Date || from.Scalar == ir.Currency || to.Scalar == ir.Date || to.Scalar == ir.Currency {
		return b.coerce(n, b.coerce(n, value, ir.Type{Scalar: ir.Variant}), to)
	}
	// Byte text coercions and String/Byte() coercions retain the Variant contract.
	byteString := from.Scalar == ir.Byte && to.Scalar == ir.String || from.Scalar == ir.String && to.Scalar == ir.Byte
	stringBytes := from.Scalar == ir.String && to.Scalar == ir.ArrayByte || from.Scalar == ir.ArrayByte && to.Scalar == ir.String
	if byteString || stringBytes {
		return b.coerce(n, b.coerce(n, value, ir.Type{Scalar: ir.Variant}), to)
	}
	if (from.Scalar == ir.Boolean || from.Scalar == ir.Integer || from.Scalar == ir.Long || ir.Floating(from)) && to.Scalar == ir.String || from.Scalar == ir.String && (ir.Floating(to) || to.Scalar == ir.Boolean || to.Scalar == ir.Integer || to.Scalar == ir.Long) {
		return b.coerce(n, b.coerce(n, value, ir.Type{Scalar: ir.Variant}), to)
	}
	if ir.Floating(from) || ir.Floating(to) {
		if from.Scalar < ir.Boolean || from.Scalar > ir.Double || to.Scalar < ir.Integer || to.Scalar > ir.Double {
			b.unsupported(n, "floating conversion")
			return 0
		}
		effects := ir.Effects(0)
		if ir.Floating(from) && (to.Scalar == ir.Integer || to.Scalar == ir.Long || to.Scalar == ir.Single) {
			effects = ir.MayRaise
		}
		return b.operation(n, ir.OpConvert, to, effects, value)
	}
	if (from.Scalar != ir.Boolean && from.Scalar != ir.Integer && from.Scalar != ir.Long) || (to.Scalar != ir.Integer && to.Scalar != ir.Long) {
		b.unsupported(n, "conversion from "+from.String()+" to "+to.String())
		return 0
	}
	var effects ir.Effects
	if to.Scalar == ir.Integer && from.Scalar != ir.Boolean {
		effects = ir.MayRaise
	}
	return b.operation(n, ir.OpConvert, to, effects, value)
}

func (b *procedureBuilder) binary(n *ast.Node, t ir.Type) ir.ValueID {
	e := n.AsBinaryExpression()
	if e.OperatorToken.Kind == ast.KindIS {
		left, right := b.coerce(n, b.objectExpression(e.Left), ir.Type{Scalar: ir.Object}), b.coerce(n, b.objectExpression(e.Right), ir.Type{Scalar: ir.Object})
		if ir.IsObject(b.types[left]) && ir.IsObject(b.types[right]) {
			return b.operation(n, ir.OpObjectEqual, ir.Type{Scalar: ir.Boolean}, 0, left, right)
		}
		b.unsupported(n, "object identity operands")
		return 0
	}
	var left, right ir.ValueID
	if b.rightOperandFirst(e) {
		right = b.valueOperand(e.Right)
		left = b.valueOperand(e.Left)
	} else if ref := b.lateOperand(e); ref != 0 {
		right = b.valueOperand(e.Right)
		left = b.operandValue(e.Left, ref)
	} else {
		left = b.valueOperand(e.Left)
		right = b.valueOperand(e.Right)
	}
	comparison := map[ast.Kind]ir.Op{ast.KindEQ: ir.OpEqual, ast.KindNEQ: ir.OpNotEqual, ast.KindLT: ir.OpLess, ast.KindLEQ: ir.OpLessEqual, ast.KindGT: ir.OpGreater, ast.KindGEQ: ir.OpGreaterEqual}[e.OperatorToken.Kind]
	if comparison != ir.OpInvalid {
		return b.compare(n, comparison, left, right)
	}
	if e.OperatorToken.Kind == ast.KindPOW || e.OperatorToken.Kind == ast.KindLIKE {
		op := ir.OpPower
		if e.OperatorToken.Kind == ast.KindLIKE {
			op = ir.OpLike
		}
		if b.types[left].Scalar != ir.Variant && b.types[right].Scalar != ir.Variant {
			operand := ir.Type{Scalar: ir.Double}
			if op == ir.OpLike {
				operand.Scalar = ir.String
			}
			left, right = b.coerce(n, left, operand), b.coerce(n, right, operand)
			if op == ir.OpLike {
				return b.stringOperation(n, op, t, ir.MayRaise, left, right)
			}
			return b.operation(n, op, t, ir.MayRaise, left, right)
		}
		variant := ir.Type{Scalar: ir.Variant}
		left, right = b.coerce(n, left, variant), b.coerce(n, right, variant)
		if op == ir.OpLike {
			return b.coerce(n, b.stringOperation(n, op, variant, ir.MayRaise|ir.ManagesLifetime, left, right), t)
		}
		return b.coerce(n, b.operation(n, op, variant, ir.MayRaise|ir.ManagesLifetime, left, right), t)
	}
	if ir.Wide(t) && (e.OperatorToken.Kind == ast.KindINTDIV || e.OperatorToken.Kind == ast.KindMOD) {
		op := ir.OpIntegerDivide
		if e.OperatorToken.Kind == ast.KindMOD {
			op = ir.OpModulo
		}
		return b.integerDivision(n, op, t, left, right)
	}
	if ir.Wide(t) && (b.types[left].Scalar == ir.Currency || b.types[right].Scalar == ir.Currency) {
		op := map[ast.Kind]ir.Op{
			ast.KindAND: ir.OpAnd, ast.KindOR: ir.OpOr, ast.KindXOR: ir.OpXor,
			ast.KindEQV: ir.OpEqv, ast.KindIMP: ir.OpImp,
		}[e.OperatorToken.Kind]
		if op != ir.OpInvalid {
			// Typed logical operands use VBA's correct conversion, including
			// when Variant operators opt in to the OleAut32 conversion bug.
			left, right = b.coerce(n, left, t), b.coerce(n, right, t)
			return b.operation(n, op, t, 0, left, right)
		}
	}
	if t.Scalar == ir.Currency && (e.OperatorToken.Kind == ast.KindPLUS || e.OperatorToken.Kind == ast.KindMINUS || e.OperatorToken.Kind == ast.KindMULT) {
		// MS-VBAL 5.6.9.3 converts each operand before arithmetic. In
		// particular, floating/text inputs round to Currency independently.
		left, right = b.coerce(n, left, t), b.coerce(n, right, t)
		op := ir.OpAdd
		if e.OperatorToken.Kind == ast.KindMINUS {
			op = ir.OpSubtract
		} else if e.OperatorToken.Kind == ast.KindMULT {
			op = ir.OpMultiply
		}
		return b.operation(n, op, t, ir.MayRaise, left, right)
	}
	if (e.OperatorToken.Kind == ast.KindMULT || e.OperatorToken.Kind == ast.KindDIV) && t.Scalar == ir.Double && (b.types[left].Scalar == ir.Currency || b.types[right].Scalar == ir.Currency) {
		// MS-VBAL 5.6.9.3.4-.5: mixed multiplication and all Currency
		// division convert each operand to Double before arithmetic.
		left, right = b.coerce(n, left, t), b.coerce(n, right, t)
		op := ir.OpMultiply
		if e.OperatorToken.Kind == ast.KindDIV {
			op = ir.OpDivide
		}
		return b.floatingOperation(n, op, t, ir.MayRaise, left, right)
	}
	if t.Scalar == ir.Date && (e.OperatorToken.Kind == ast.KindPLUS || e.OperatorToken.Kind == ast.KindMINUS) {
		double := ir.Type{Scalar: ir.Double}
		left, right = b.coerce(n, left, double), b.coerce(n, right, double)
		op := ir.OpAdd
		if e.OperatorToken.Kind == ast.KindMINUS {
			op = ir.OpSubtract
		}
		return b.coerce(n, b.floatingOperation(n, op, double, ir.MayRaise, left, right), t)
	}
	if t.Scalar == ir.Variant {
		op := map[ast.Kind]ir.Op{ast.KindPLUS: ir.OpAdd, ast.KindMINUS: ir.OpSubtract, ast.KindMULT: ir.OpMultiply, ast.KindDIV: ir.OpDivide, ast.KindAMPERSAND: ir.OpConcat, ast.KindINTDIV: ir.OpIntegerDivide, ast.KindMOD: ir.OpModulo,
			ast.KindAND: ir.OpAnd, ast.KindOR: ir.OpOr, ast.KindXOR: ir.OpXor, ast.KindEQV: ir.OpEqv, ast.KindIMP: ir.OpImp}[e.OperatorToken.Kind]
		if op == ir.OpInvalid {
			b.unsupported(n, "Variant operator")
			return 0
		}
		variant := ir.Type{Scalar: ir.Variant}
		left, right = b.coerce(n, left, variant), b.coerce(n, right, variant)
		return b.coerce(n, b.operation(n, op, variant, ir.MayRaise|ir.ManagesLifetime, left, right), t)
	}
	if t.Scalar == ir.String && e.OperatorToken.Kind == ast.KindAMPERSAND {
		left, right = b.coerce(n, left, t), b.coerce(n, right, t)
	}
	if t.Scalar == ir.String && (e.OperatorToken.Kind == ast.KindAMPERSAND || e.OperatorToken.Kind == ast.KindPLUS) && b.types[left].Scalar == ir.String && b.types[right].Scalar == ir.String {
		return b.operation(n, ir.OpConcat, t, ir.MayRaise|ir.ManagesLifetime, left, right)
	}
	op := map[ast.Kind]ir.Op{
		ast.KindPLUS: ir.OpAdd, ast.KindMINUS: ir.OpSubtract, ast.KindMULT: ir.OpMultiply,
		ast.KindDIV: ir.OpDivide, ast.KindINTDIV: ir.OpIntegerDivide, ast.KindMOD: ir.OpModulo,
		ast.KindAND: ir.OpAnd, ast.KindOR: ir.OpOr, ast.KindXOR: ir.OpXor,
		ast.KindEQV: ir.OpEqv, ast.KindIMP: ir.OpImp,
	}[e.OperatorToken.Kind]
	if op == ir.OpInvalid {
		b.unsupported(n, "binary operator "+fmt.Sprint(e.OperatorToken.Kind))
		return 0
	}
	if op == ir.OpIntegerDivide || op == ir.OpModulo {
		return b.integerDivision(n, op, t, left, right)
	}
	logical := op == ir.OpAnd || op == ir.OpOr || op == ir.OpXor || op == ir.OpEqv || op == ir.OpImp
	if (b.types[left].Scalar == ir.String || b.types[right].Scalar == ir.String) && !ir.Floating(t) && !logical {
		b.unsupported(n, "implicit numeric/String conversions")
		return 0
	}
	left, right = b.coerce(n, left, t), b.coerce(n, right, t)
	var effects ir.Effects
	if op == ir.OpAdd || op == ir.OpSubtract || op == ir.OpMultiply || op == ir.OpDivide {
		effects = ir.MayRaise
	}
	// The failure destination only matters when division by zero can raise.
	if op == ir.OpDivide && b.unchecked(n)&ir.FloatingChecks == 0 &&
		b.divisionDestination != 0 &&
		b.checker.GetTypeAtLocation(e.Left).Kind == checker.TypeDouble &&
		b.checker.GetTypeAtLocation(e.Right).Kind == checker.TypeDouble {
		return b.operation(n, op, t, effects|ir.WritesStorage, left, right, b.divisionDestination)
	}
	return b.floatingOperation(n, op, t, effects, left, right)
}

func (b *procedureBuilder) integerDivision(n *ast.Node, op ir.Op, t ir.Type, left, right ir.ValueID) ir.ValueID {
	// Round each operand to the selected integral type before dividing.
	// Preserve the existing narrow Integer rule when no wide operand is present.
	effective := t
	if !ir.Wide(t) && (b.types[left].Scalar == ir.Integer || b.types[left].Scalar == ir.Boolean) && (ir.Floating(b.types[right]) || b.types[right].Scalar == ir.String) {
		effective = ir.Type{Scalar: ir.Integer}
	}
	convert := func(v ir.ValueID) ir.ValueID {
		return b.coerce(n, v, effective)
	}
	left, right = convert(left), convert(right)
	return b.coerce(n, b.operation(n, op, effective, ir.MayRaise, left, right), t)
}

func (b *procedureBuilder) assignmentValue(n *ast.Node, ref ir.ValueID) ir.ValueID {
	previous := b.divisionDestination
	b.divisionDestination = 0
	if b.types[ref] == (ir.Type{Scalar: ir.Double, Form: ir.Reference}) {
		b.divisionDestination = ref
	}
	value := b.expression(n)
	b.divisionDestination = previous
	return value
}

func (b *procedureBuilder) call(n *ast.Node) ir.ValueID {
	r := b.checker.GetCallResolution(n)
	return b.resolvedCall(n, r, 0)
}

// classCall reports whether r calls a compiled or imported member of a class.
func (b *procedureBuilder) classCall(r *checker.CallResolution) bool {
	if r == nil || r.Signature == nil {
		return false
	}
	callee := b.procedures[r.Signature.Declaration]
	return callee != nil && (callee.Class != 0 || callee.COMMember != nil)
}

func (b *procedureBuilder) callReceiver(n *ast.Node, r *checker.CallResolution, receiver ir.ValueID) ir.ValueID {
	if receiver != 0 {
		return receiver
	}
	if r.Prefix != nil {
		return b.resolvedCall(n, r.Prefix, 0)
	}
	if r.Receiver != nil || r.WithTarget != nil {
		return b.objectReceiver(n, r.Receiver, r.WithTarget)
	}
	return b.me(n)
}

func (b *procedureBuilder) resolvedCall(n *ast.Node, r *checker.CallResolution, receiver ir.ValueID) ir.ValueID {
	if r != nil && r.Kind == checker.CallDynamic {
		return b.dynamicInvoke(n, r, receiver)
	}
	call := r
	r = libraryArguments(r)
	setter := r != nil && (r.Kind == checker.CallPropertySet || r.Kind == checker.CallPropertyLet) && len(r.Arguments) > 0 &&
		r.Arguments[len(r.Arguments)-1].Expression != nil && r.Arguments[len(r.Arguments)-1].SourceIndex < 0
	setValue := ir.ValueID(0)
	if setter && setterArguments(r) < 2 {
		b.evaluateIndices(r.Prefix, r.Arguments[len(r.Arguments)-1].Expression)
		setValue = b.evaluateSetter(r)
	}
	if r != nil && (r.Kind == checker.CallArrayIndex || r.Kind == checker.CallArrayReference) {
		// reference prepares a typed-array producer's Prefix in the same path
		// used by assignments and ByRef arguments. Do not invoke it twice here.
		storage := b.checker.GetStorageAtLocation(n)
		if call != b.checker.GetCallResolution(n) && r.Kind == checker.CallArrayIndex {
			// a(1) = x assigns to the default property of the element.
			storage = &checker.Storage{
				Kind: checker.StorageArrayElement, Node: n, Type: r.ResultType, Resolution: r, Addressable: true,
			}
		}
		return b.readReference(n, b.reference(n, storage))
	}
	receiverLast := receiver == 0 && b.classCall(r) && b.receiverLast(r)
	if r != nil && r.Prefix != nil && receiver == 0 && !receiverLast {
		receiver = b.resolvedCall(n, r.Prefix, 0)
	}
	if id, ok := b.testLibraryCall(n, r); ok {
		return id
	}
	if r != nil && r.Kind == checker.CallDynamic && b.checker.GetTypeAtLocation(r.Target).Kind == checker.TypeVariant {
		return b.readReference(n, b.reference(n, b.checker.GetStorageAtLocation(n)))
	}
	if r == nil || !r.Valid || (r.Kind != checker.CallProcedure && r.Kind != checker.CallPropertyGet && r.Kind != checker.CallPropertyLet && r.Kind != checker.CallPropertySet) || r.Signature == nil {
		b.unsupported(n, "unresolved, dynamic, or accessor calls")
		return 0
	}
	if decl := r.Signature.Declaration; decl.Flags&ast.NodeFlagsDesignerDeclarationOnly != 0 {
		name := decl.AsFunctionDeclaration().Name().AsIdentifier().Text
		b.unsupported(n, name+" access on a UserControl without a runtime site")
		return 0
	}
	if symbol := r.Signature.Declaration.Symbol; symbol != nil {
		if symbol.Library != stdlib.None {
			b.evaluateLibraryCalls(r)
			return b.catalogCall(n, r)
		}
		switch symbol.Intrinsic {
		case ast.IntrinsicNone:
			// Ordinary user procedures are resolved below.
		default:
			b.unsupported(n, "runtime intrinsic")
			return 0
		}
	}
	if imported, ok := b.nativeImports[r.Signature.Declaration]; ok {
		if !slices.ContainsFunc(r.Arguments, func(arg *checker.ArgumentBinding) bool {
			return arg.ExternalByVal && arg.Parameter.IsByRef() && !arg.Parameter.IsAny()
		}) {
			return b.nativeImportCall(n, r, imported.intrinsic)
		}
		// A typed override changes the signature matched by the compatibility
		// intrinsic. Send that call through the ordinary Declare path.
		if b.externals[r.Signature.Declaration] == 0 {
			b.addExternal(r.Signature.Declaration, imported.external)
		}
	}
	callee := b.procedures[r.Signature.Declaration]
	external := b.externals[r.Signature.Declaration]
	var externalArguments []ir.ExternalArgument
	var externalParameters []ir.ExternalParameter
	if external != 0 {
		b.guardedReferences++
		defer func() { b.guardedReferences-- }()
		x := b.program.Externals[external-1]
		externalParameters = x.Parameters
		var valid bool
		r, externalArguments, valid = b.specializeExternal(r, x)
		if !valid {
			return 0
		}
		result, _ := ir.ExternalNativeType(x.ReturnType)
		callee = &ir.Procedure{ReturnType: result, Parameters: make([]ir.SlotID, len(x.Parameters))}
	}
	event := b.events[r.Signature.Declaration]
	if !event.IsZero() {
		// Event dispatch shares the ordinary checked argument preparation below;
		// it has no explicit receiver operand or callable procedure identity.
		callee = &ir.Procedure{Parameters: make([]ir.SlotID, len(r.Signature.Parameters)), ReturnType: ir.Type{Scalar: ir.Void}}
	}
	if callee == nil {
		b.unsupported(n, "external calls")
		return 0
	}
	vtable := callee.COMMember != nil && callee.COMMember.VTable != nil
	if vtable {
		b.guardedReferences++
		defer func() { b.guardedReferences-- }()
	} else if callee.COMMember != nil {
		return b.referenceCall(n, r, receiver, setValue, callee)
	}
	args := make([]ir.ValueID, len(callee.Parameters))
	stringTargets := make([]ir.ValueID, len(args))
	var externalVariantViews []int
	offset := 0
	if callee.Class != 0 {
		offset = 1
		if !receiverLast {
			args[0] = b.callReceiver(n, r, receiver)
		}
	}
	var packed, argumentLocks []ir.ValueID
	var packedReference ir.ValueID
	var copyBacks []argumentCopyBack
	order := argumentOrder(r)
	if event.IsZero() {
		order = b.callArguments(r, callee.Class != 0)
	}
	if r.ParamArray != nil {
		packed = make([]ir.ValueID, 0, len(r.Arguments))
		for _, arg := range r.Arguments {
			if arg.ParamArrayIndex >= 0 {
				packed = append(packed, 0)
			}
		}
	}
	for _, argumentIndex := range order {
		arg := r.Arguments[argumentIndex]
		setterValue := (r.Kind == checker.CallPropertyLet || r.Kind == checker.CallPropertySet) && arg.ParameterIndex == len(r.Signature.Parameters)-1
		if arg.ParameterIndex < 0 || arg.ParameterIndex+offset >= len(args) || arg.SourceIndex < 0 && !setterValue && arg.Mode != checker.ArgumentMissing && arg.Mode != checker.ArgumentDefault && arg.StringValue == nil {
			b.unsupported(n, "default, missing, or adapted arguments")
			return 0
		}
		if arg.StringValue != nil {
			value := b.stringLiteral(n, utf16.Encode([]rune(*arg.StringValue)), false)
			value = b.coerce(n, value, b.scalar(n, arg.Parameter.Type, false))
			if arg.Parameter.IsByRef() {
				value = b.argumentTemporary(n, value, "$member.key")
			}
			args[arg.ParameterIndex+offset] = value
			continue
		}
		if setter && setterValue {
			if setValue == 0 {
				guarded := b.guardedReferences
				b.guardedReferences = 0
				setValue = b.evaluateSetter(r)
				b.guardedReferences = guarded
			}
			args[arg.ParameterIndex+offset] = setValue
			continue
		}
		externalInterface := external != 0 && externalParameters[arg.ParameterIndex].Type.Kind == ir.ExternalInterface
		if vtable {
			if callee.COMMember.Parameters[arg.ParameterIndex].Type.Pointer && (arg.Mode == checker.ArgumentReference || arg.Mode == checker.ArgumentTemporary) {
				if arg.ExternalByVal && arg.Storage.Type.Kind == checker.TypeString {
					pointer, locks := b.stringPointerArgument(arg.Expression, arg)
					args[arg.ParameterIndex+offset] = pointer
					argumentLocks = append(argumentLocks, locks...)
				} else {
					ref := b.rawArgumentReference(arg)
					args[arg.ParameterIndex+offset] = b.operation(arg.Expression, ir.OpVarPtr, ir.Type{Scalar: ir.LongPtr}, 0, ref)
				}
				continue
			}
			param := callee.Slots[callee.Parameters[arg.ParameterIndex+offset]-1]
			if param.ByRef && (ir.IsObject(param.Type) || param.Type.Scalar == ir.Variant) {
				ref, copyBack := b.vtableOutputArgument(arg, param.Type)
				args[arg.ParameterIndex+offset] = ref
				if copyBack.destination != 0 {
					copyBacks = append(copyBacks, copyBack)
					argumentLocks = append(argumentLocks, b.referenceTokens[copyBack.destination]...)
				}
				continue
			}
		}
		if arg.ParamArrayIndex >= 0 {
			if arg.ParamArrayIndex >= len(packed) || packed[arg.ParamArrayIndex] != 0 {
				b.unsupported(n, "unordered ParamArray arguments")
				return 0
			}
			var value ir.ValueID
			if arg.Mode == checker.ArgumentCopyBack && arg.Storage.Type.Kind == checker.TypeClass {
				object, view := b.objectVariantArgument(arg)
				copyBacks = append(copyBacks, argumentCopyBack{conversion: arg.CopyBack, node: arg.Expression, object: &object})
				value = view
			} else if arg.Mode == checker.ArgumentCopyBack {
				destination, temporary := b.fixedStringArgument(arg.Expression, arg.Storage)
				copyBacks = append(copyBacks, argumentCopyBack{destination, temporary, arg.CopyBack, arg.Expression, true, nil})
				argumentLocks = append(argumentLocks, b.referenceTokens[destination]...)
				value = b.variantReference(arg.Expression, temporary)
			} else {
				value = b.paramArrayArgument(n, arg)
			}
			packed[arg.ParamArrayIndex] = value
			argumentLocks = append(argumentLocks, b.referenceTokens[value]...)
			continue
		}
		var value ir.ValueID
		if external != 0 && arg.Mode != checker.ArgumentDefault && !arg.Parameter.IsByRef() && arg.Parameter.Type.Kind == checker.TypeString {
			// ByVal is the foreign byte-pointer mode. Keep its source-order value
			// snapshot separately from the actual native copyback destination.
			var target ir.ValueID
			destination, storage := arg.Expression, arg.Storage
			if arg.StringCopyBack != nil {
				destination, storage = ast.SkipParentheses(arg.Expression), arg.StringCopyBack
			}
			if (!arg.ForcedValue || arg.StringCopyBack != nil) && storage != nil && storage.Addressable && storage.Type.Kind == checker.TypeString {
				target = b.reference(destination, storage)
				if _, accessor := b.interfaceReferences[target]; accessor {
					b.unsupported(arg.Expression, "Declare String copyback through an interface accessor")
					return 0
				}
				// An addressable fixed String selected by As Any takes its
				// contents during ANSI preparation, like a ByRef String.
				if arg.Parameter.Type.StringLength == 0 {
					value = b.stringSnapshot(arg.Expression, target)
				}
			} else {
				value = b.conversion(arg.Expression, b.expression(arg.Expression), arg.Conversion)
				// The value itself is ANSI-encoded later, so the target gets a copy.
				target = b.copiedArgumentTemporary(arg.Expression, value, "$declare.string")
			}
			args[arg.ParameterIndex] = value
			stringTargets[arg.ParameterIndex] = target
			continue
		}
		switch arg.Mode {
		case checker.ArgumentCopyBack:
			fixedString := arg.Storage.Type.Kind == checker.TypeString
			if arg.PreserveStorageType && !fixedString {
				object, view := b.objectVariantArgument(arg)
				copyBacks = append(copyBacks, argumentCopyBack{conversion: arg.CopyBack, node: arg.Expression, object: &object})
				value = view
				break
			}
			var destination, temporary ir.ValueID
			if fixedString {
				destination, temporary = b.fixedStringArgument(arg.Expression, arg.Storage)
				argumentLocks = append(argumentLocks, b.referenceTokens[destination]...)
				value = temporary
				if arg.PreserveStorageType {
					value = b.variantReference(arg.Expression, temporary)
				}
			} else {
				destination = b.reference(arg.Expression, arg.Storage)
				input := b.conversion(arg.Expression, b.readReference(arg.Expression, destination), arg.Conversion)
				temporary = b.typedArgumentTemporary(arg.Expression, input, "$object.argument", b.scalar(arg.Expression, arg.Parameter.Type, false))
				value = temporary
			}
			copyBacks = append(copyBacks, argumentCopyBack{destination, temporary, arg.CopyBack, arg.Expression, fixedString, nil})
		case checker.ArgumentDefault:
			if external != 0 {
				value = b.declareDefaultArgument(n, arg.Parameter, externalParameters[arg.ParameterIndex])
			} else {
				value = b.defaultArgument(n, arg.Parameter)
			}
			if arg.Parameter.IsByRef() {
				value = b.typedArgumentTemporary(n, value, "$default", b.scalar(n, arg.Parameter.Type, false))
			} else if external != 0 && arg.Parameter.Type.Kind == checker.TypeString {
				stringTargets[arg.ParameterIndex] = b.copiedArgumentTemporary(n, value, "$declare.string")
			}
		case checker.ArgumentMissing:
			t := ir.Type{Scalar: ir.Variant}
			value = b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: t, Integer: 2, Source: source(n)})
			if arg.Parameter.IsByRef() {
				slot := b.addSlot(n, nil, "$missing", t, ir.Temporary, false)
				b.store(n, slot, value)
				t.Form = ir.Reference
				value = b.emit(ir.Instruction{Op: ir.OpAddress, Type: t, Slot: slot, Source: source(n)})
			}
		case checker.ArgumentReference:
			if external != 0 && arg.Parameter.Type.Kind == checker.TypeVariant && arg.PreserveStorageType {
				externalVariantViews = append(externalVariantViews, arg.ParameterIndex)
			}
			value = b.reference(arg.Expression, arg.Storage)
			objectStorage := arg.Parameter.Type.Kind == checker.TypeObject || arg.Parameter.Type.Kind == checker.TypeClass
			if external != 0 && (arg.Parameter.Type.Kind == checker.TypeString || arg.Parameter.Type.Kind == checker.TypeStructure || arg.Parameter.Type.Kind == checker.TypeArray || arg.Parameter.Type.Kind == checker.TypeVariant || objectStorage) {
				if _, accessor := b.interfaceReferences[value]; accessor {
					message := "Declare String copyback through an interface accessor"
					if arg.Parameter.Type.Kind == checker.TypeStructure {
						message = "Declare UDT storage through an interface accessor"
					} else if arg.Parameter.Type.Kind == checker.TypeArray {
						message = "Declare array storage through an interface accessor"
					} else if arg.Parameter.Type.Kind == checker.TypeVariant {
						message = "Declare Variant storage through an interface accessor"
					} else if objectStorage {
						message = "Declare Object storage through an interface accessor"
					}
					b.unsupported(arg.Expression, message)
					return 0
				}
			}
			if auto := b.autoReferences[value]; auto.class != 0 || auto.builtin != 0 {
				b.readReference(arg.Expression, value)
			}
			if external != 0 && arg.PreserveStorageType && !ir.ExternalVariantViewType(b.types[value]) {
				b.unsupported(arg.Expression, "Declare Variant views of "+externalVariantViewStorage(b.types[value])+"; parenthesize the argument to pass a temporary Variant")
				return 0
			}
			if arg.PreserveStorageType && external == 0 {
				value = b.variantReference(arg.Expression, value)
			}
		case checker.ArgumentValue, checker.ArgumentTemporary:
			if !event.IsZero() && !arg.Parameter.IsByRef() && arg.Parameter.Type.Kind == checker.TypeVariant {
				value = b.comVariantValue(r, argumentIndex)
				if value != 0 {
					break
				}
			}
			// Indexed Variant storage aliases its element. A late-bound property
			// instead evaluates once into the ordinary ByRef argument temporary.
			if arg.Mode == checker.ArgumentTemporary && !arg.ForcedValue && arg.Parameter.Type.Kind == checker.TypeVariant && b.variantElement(arg.Storage) {
				value = b.reference(arg.Expression, arg.Storage)
				break
			}
			if arg.Conversion != nil && arg.Conversion.Kind == checker.ConversionSet && (arg.Conversion.To.Kind == checker.TypeObject || arg.Conversion.To.Kind == checker.TypeClass) {
				value = b.objectExpression(arg.Expression)
			} else {
				value = b.expression(arg.Expression)
			}
			// An exact interface argument already has the pointer the DLL expects.
			sameInterface := externalInterface && arg.Conversion != nil &&
				arg.Conversion.Kind == checker.ConversionSet && arg.Conversion.From.Symbol == arg.Conversion.To.Symbol &&
				ir.ObjectValue(b.types[value])
			if !sameInterface {
				value = b.conversion(arg.Expression, value, arg.Conversion)
			}
			if arg.Mode == checker.ArgumentTemporary {
				value = b.typedArgumentTemporary(arg.Expression, value, "$argument", b.scalar(arg.Expression, arg.Parameter.Type, false))
			}
		default:
			b.unsupported(n, "argument binding mode "+fmt.Sprint(arg.Mode))
			return 0
		}
		args[arg.ParameterIndex+offset] = value
		if r.ParamArray != nil {
			argumentLocks = append(argumentLocks, b.referenceTokens[value]...)
		}
	}
	if r.ParamArray != nil {
		index := -1
		for i, parameter := range r.Signature.Parameters {
			if parameter == r.ParamArray {
				index = i + offset
				break
			}
		}
		if index < 0 || !callee.Slots[callee.Parameters[index]-1].ParamArray {
			b.unsupported(n, "unresolved ParamArray formal")
			return 0
		}
		packedReference = b.packParamArray(n, packed)
		args[index] = packedReference
	}
	if offset != 0 && receiverLast {
		args[0] = b.callReceiver(n, r, 0)
	}
	var result ir.ValueID
	var released map[ir.ValueID]bool
	if vtable {
		for _, value := range args[1:] {
			argumentLocks = append(argumentLocks, b.referenceTokens[value]...)
		}
		result = b.vtableCall(n, callee, args)
	} else if external != 0 {
		call := declareCall{external: external, bindings: externalArguments, values: args, stringTargets: stringTargets, views: externalVariantViews}
		for _, arg := range r.Arguments {
			call.order = append(call.order, arg.ParameterIndex)
		}
		for _, value := range args {
			argumentLocks = append(argumentLocks, b.referenceTokens[value]...)
		}
		for _, target := range stringTargets {
			argumentLocks = append(argumentLocks, b.referenceTokens[target]...)
		}
		result = b.emitDeclareCall(n, &call)
		released = call.released
	} else {
		op := ir.OpCall
		check := ir.OpClassCheck
		if callee.Invocation != nil && b.interfaceClasses[callee.Class] {
			op = ir.OpInterfaceCall
			check = ir.OpInterfaceCheck
		}
		if callee.Class != 0 {
			base := r.Receiver
			if r.WithTarget != nil {
				base = r.WithTarget.AsWithStatement().Expression
			}
			args[0] = b.projectDesignerControl(n, args[0], base, callee.Class)
			args[0] = b.classOperation(n, check, callee.Class, ir.MayRaise, args[0])
		}
		t := callee.ReturnType
		t.Form = ir.Result
		in := ir.Instruction{Op: op, Type: t, Callee: callee.ID, Args: args, Effects: ir.MayRaise, Source: source(n)}
		if !event.IsZero() {
			in.Op, in.Event, in.Effects = ir.OpRaiseEvent, event, ir.RaiseEventEffects
		}
		id := b.emit(in)
		t.Form = ir.Value
		result = b.emit(ir.Instruction{Op: ir.OpTry, Type: t, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
	}
	b.copyBackArguments(copyBacks)
	if r.ParamArray != nil {
		// A nested call's bindings end here, before later outer arguments execute.
		// Drop borrowed wrappers before releasing their array-element locks. Error
		// continuations already release these resources at the statement boundary.
		b.operation(n, ir.OpArrayErase, ir.Type{Scalar: ir.Void}, ir.MayRaise|ir.WritesStorage|ir.ManagesLifetime, packedReference)
	}
	if len(argumentLocks) > 0 {
		if released == nil {
			released = make(map[ir.ValueID]bool)
		}
		for i := len(argumentLocks) - 1; i >= 0; i-- {
			token := argumentLocks[i]
			if !released[token] {
				b.operation(n, ir.OpReleaseElement, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, token)
				released[token] = true
			}
		}
	}
	return result
}

// Calls conservatively MayRaise until a later effect-specialization pass proves
// otherwise. Propagate storage and ambient effects to a fixed point, including
// mutual recursion, without changing language return types.
func inferEffects(program *ir.Program) {
	connectionEffects := ir.EventConnectionEffects(program)
	for changed := true; changed; {
		changed = false
		for _, p := range program.Procedures {
			if p.COMMember != nil {
				continue
			}
			effects := ir.EntryEffects(p)
			if effects&ir.ManagesLifetime != 0 && ir.EntryMayInvokeTermination(program, p) {
				effects |= ir.TerminationEffects(program)
			}
			for _, s := range p.Statements {
				types := make(map[ir.ValueID]ir.Type)
				lockOnly := make(map[ir.ValueID]bool)
				if ir.UsesErrors(program) {
					effects |= ir.ErrorPolicyEffects(s)
				}
				for i := range s.Instructions {
					in := &s.Instructions[i]
					var firstArg ir.Type
					if len(in.Args) > 0 {
						firstArg = types[in.Args[0]]
					}
					types[in.ID] = in.Type
					lockOnly[in.ID] = in.Op == ir.OpArrayRefAcquire || in.Op == ir.OpTry && len(in.Args) == 1 && lockOnly[in.Args[0]]
					lockRelease := in.Op == ir.OpReleaseElement && len(in.Args) == 1 && lockOnly[in.Args[0]]
					if in.Op == ir.OpStoreManaged && (ir.IsObject(p.Slots[in.Slot-1].Type) || p.Slots[in.Slot-1].Type.Scalar == ir.Variant) || in.Op == ir.OpWriteReference && len(in.Args) > 0 && (ir.IsObject(types[in.Args[0]]) || types[in.Args[0]].Scalar == ir.Variant) {
						in.Effects |= connectionEffects
					}
					if in.Op == ir.OpCall {
						in.Effects = ir.CallEffects(program.Procedures[in.Callee-1])
					}
					if in.Op == ir.OpInterfaceCall {
						in.Effects = ir.InterfaceCallEffects(program, in.Callee)
					}
					if ir.EachOperation(in.Op) {
						in.Effects |= ir.EachEffects(program, in.Op)
					}
					if in.Op == ir.OpCallInvoke {
						in.Effects |= ir.InvocationEffects(program) &^ ir.MayRaise
					}
					if in.Op == ir.OpObjectValue || ir.CallValueDefault(*in) || in.Op == ir.OpCallLet || in.Op == ir.OpCallConvert {
						in.Effects |= ir.InvocationEffects(program)
					}
					if in.Op == ir.OpClassNew || in.Op == ir.OpObjectAutoLoad {
						in.Effects |= ir.InitializationEffects(program, in.Class)
					}
					if in.Op == ir.OpLoadManaged {
						in.Effects |= ir.InitializationEffects(program, p.Slots[in.Slot-1].AutoClass)
					}
					in.Effects |= ir.DefaultInvocationEffects(program, *in)
					if in.Effects&ir.ManagesLifetime != 0 && !lockOnly[in.ID] && !lockRelease && ir.InstructionMayInvokeTermination(program, *in, firstArg) {
						in.Effects |= ir.TerminationEffects(program)
					}
					effects |= in.Effects
				}
			}
			if ir.UsesErrors(program) && effects&ir.MayRaise != 0 {
				effects |= ir.WritesAmbientErr
			}
			if effects != p.Effects {
				p.Effects = effects
				changed = true
			}
		}
	}
}

func (b *procedureBuilder) floatAssignment(n *ast.Node, ref, value ir.ValueID) bool {
	if ref == 0 || b.interfaceReferences[ref].accessors != nil || !(ir.Floating(b.types[ref]) || b.types[ref].Scalar == ir.Date) || !(ir.Floating(b.types[value]) || b.types[value].Scalar == ir.Variant) {
		return false
	}
	effects := ir.MayRaise | ir.WritesStorage
	if b.types[value].Scalar == ir.Variant {
		effects |= ir.ManagesLifetime
	}
	b.floatingOperation(n, ir.OpFloatAssign, ir.Type{Scalar: ir.Void}, effects, ref, value)
	return true
}
