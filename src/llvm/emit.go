// Package llvm emits textual LLVM IR from verified VBA semantic IR. It owns
// private code-generation details; the shared AST and checker remain unchanged.
package llvm

import (
	_ "embed"
	"fmt"
	"slices"
	"sort"
	"strconv"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/ir/identity"
	"sihlfall.ch/vambas-vai/stdlib"
)

//go:embed strings.ll
var stringRuntime string

// Options configures emission. Native scalar locals become SSA values and phi
// nodes built by this backend; addressable and managed storage stay in memory.
type Options struct {
	// TargetTriple selects x86 Linux, MinGW or wasm32 output. Empty preserves host
	// selection, using x86 for a 32-bit IR profile and the original model otherwise.
	// Managed code requires a runtime built for that same target ABI.
	TargetTriple string
	// Entry optionally adds a native main for a parameterless procedure. A
	// Function's scalar result is the exit status; a successful Sub returns zero.
	// Supported results are Boolean, Integer, and Long.
	// An unhandled VBA error returns its number. Zero emits a private module only.
	Entry ir.ProcedureID
	// WaitForForms dispatches modeless windows after a successful Startup Sub Main.
	WaitForForms bool
	// OCX emits the in-process COM server entry points for a Windows control project.
	OCX *OCXOptions
}

// Emit verifies its input and returns either a complete LLVM module or diagnostics
// and an empty string. It performs no I/O and needs no LLVM Go bindings. LLVM 20
// with opaque pointers is the initial supported toolchain.
func Emit(program *ir.Program, options Options) (string, []ir.Diagnostic) {
	return emit(program, options, nil)
}

func emit(program *ir.Program, options Options, notebook *notebookEmission) (string, []ir.Diagnostic) {
	diagnostics := ir.Verify(program)
	if len(diagnostics) != 0 {
		return "", diagnostics
	}
	if notebook != nil {
		if diagnostics = notebook.validate(program); len(diagnostics) != 0 {
			return "", diagnostics
		}
	}
	target, err := resolveTarget(options.TargetTriple, program.PointerBits)
	if err != nil {
		return "", []ir.Diagnostic{{Message: err.Error()}}
	}
	if target.pointerBits == 32 {
		if diagnostics = validateTarget32(program); len(diagnostics) != 0 {
			return "", diagnostics
		}
	}
	layouts := make(map[ir.RecordID]recordLayout)
	for _, record := range program.Records {
		if target.recordLayout(program.Records, record.ID, layouts).size > 2147483647 {
			diagnostics = append(diagnostics, ir.Diagnostic{Source: record.Source, Message: "UDT native layout exceeds the VBA Long size limit"})
		}
	}
	classLayouts := make(map[ir.ClassID]recordLayout)
	for _, class := range program.Classes {
		layout := target.recordFieldsLayout(program.Records, class.Fields, layouts)
		classLayouts[class.ID] = layout
		if layout.size > 2147483647 {
			diagnostics = append(diagnostics, ir.Diagnostic{Source: class.Source, Message: "class field native layout exceeds the VBA Long size limit"})
		}
	}
	// Fixed global arrays are static image data, as in VB6 native code; images
	// and the default code models address at most 2 GB of it.
	var static uint64
	for _, g := range program.Globals {
		if len(g.Bounds) == 0 {
			continue
		}
		size, _ := target.recordFieldLayout(program.Records, ir.RecordField{Type: g.Type, Bounds: g.Bounds}, layouts)
		static += min(size, 1<<32)
		if static > 2147483647 {
			diagnostics = append(diagnostics, ir.Diagnostic{Source: g.Source, Message: "Out of memory: fixed module arrays exceed 2 GB of static storage"})
			break
		}
	}
	if len(diagnostics) != 0 {
		return "", diagnostics
	}
	for _, option := range program.CompareOptions {
		if option.Mode == ir.CompareDatabase {
			diagnostics = append(diagnostics, ir.Diagnostic{Source: option.Source, Message: "LLVM backend does not support Option Compare " + option.Mode.String()})
		}
	}
	if len(diagnostics) != 0 {
		return "", diagnostics
	}
	for _, x := range program.Externals {
		_, ok := ir.ExternalResultType(x.ReturnType, program.Records)
		if !x.PtrSafe && target.pointerBits != 32 || !ok {
			diagnostics = append(diagnostics, ir.Diagnostic{Source: x.Source, Message: "unsupported Windows Declare signature"})
		}
		for _, p := range x.Parameters {
			if p.Type.Kind == ir.ExternalAny && !p.Optional && !p.ParamArray && (!p.Array || p.ByRef) {
				continue // Each call supplies a verified concrete ABI specialization.
			}
			if _, ok := ir.ExternalParameterNativeType(p, program.Records); !ok {
				diagnostics = append(diagnostics, ir.Diagnostic{Source: p.Source, Message: "unsupported Declare parameter marshalling"})
			}
		}
	}
	if len(diagnostics) != 0 {
		return "", diagnostics
	}
	for _, c := range program.Classes {
		for _, iface := range c.Interfaces {
			contract := program.Classes[iface.Class-1]
			if contract.COM == nil || contract.COM.VTableSlots == 0 {
				continue
			}
			if !target.windows() {
				diagnostics = append(diagnostics, ir.Diagnostic{Source: c.Source, Message: "Implementing a native COM vtable requires a Windows target"})
				continue
			}
			for _, id := range contract.Members {
				method := program.Procedures[id-1].COMMember.VTable
				if target.pointerBits != int(method.PointerBits) {
					diagnostics = append(diagnostics, ir.Diagnostic{Source: c.Source, Message: fmt.Sprintf("Implementing %s requires the reference's Windows %d-bit ABI", contract.Name, method.PointerBits)})
					break
				}
			}
		}
	}
	for _, p := range program.Procedures {
		for _, statement := range p.Statements {
			for _, in := range statement.Instructions {
				if in.Op == ir.OpGraphics {
					diagnostics = append(diagnostics, ir.Diagnostic{Source: in.Source, Message: "LLVM backend does not support graphics method " + in.Graphics.Kind.String()})
				}
				if in.Op == ir.OpVTableInvoke {
					method := program.Procedures[in.Callee-1].COMMember.VTable
					if !target.windows() || target.pointerBits != int(method.PointerBits) {
						diagnostics = append(diagnostics, ir.Diagnostic{Source: in.Source, Message: fmt.Sprintf("COM vtable call requires the reference's Windows %d-bit ABI", method.PointerBits)})
					}
				}
				if in.Op == ir.OpLibraryCall {
					if _, ok := libraryABIs[in.Library]; !ok {
						signature, _ := ir.LookupLibraryCall(in.Library)
						diagnostics = append(diagnostics, ir.Diagnostic{Source: in.Source, Message: "LLVM backend does not support " + signature.Name})
					}
				}
			}
		}
	}
	if options.Entry != 0 {
		if uint64(options.Entry) > uint64(len(program.Procedures)) {
			diagnostics = append(diagnostics, ir.Diagnostic{Message: "LLVM entry procedure does not exist"})
		} else if p := program.Procedures[options.Entry-1]; len(p.Parameters) != 0 {
			diagnostics = append(diagnostics, ir.Diagnostic{Source: p.Source, Message: "LLVM entry procedure must have no parameters"})
		} else if p.ReturnType != (ir.Type{Scalar: ir.Void}) && p.ReturnType != (ir.Type{Scalar: ir.Boolean}) && p.ReturnType != (ir.Type{Scalar: ir.Integer}) && p.ReturnType != (ir.Type{Scalar: ir.Long}) {
			diagnostics = append(diagnostics, ir.Diagnostic{Source: p.Source, Message: "native entry requires Sub or Boolean/Integer/Long result; use a scalar wrapper"})
		}
	}
	if options.OCX != nil {
		if err := options.OCX.validate(program, target, options.Entry); err != nil {
			diagnostics = append(diagnostics, ir.Diagnostic{Message: err.Error()})
		}
	}
	if len(diagnostics) != 0 {
		return "", diagnostics
	}
	m := &module{target: target, program: program, notebook: notebook, recordLayouts: layouts, classLayouts: classLayouts, snapshotRanks: make(map[int]bool), snapshotLocks: make(map[int]bool), snapshotIndexes: make(map[[2]int]bool), arrayBounds: make(map[int]bool), intrinsics: make(map[string]string), name: program.Name, objectCallbacks: len(program.Classes) > 0}
	m.prepareInterfaceSlots()
	m.classEvents = prepareClassEvents(program)
	m.nativeProcedures = make(map[ir.ProcedureID]string)
	for _, p := range program.Procedures {
		if p.NativeSymbol != "" {
			m.nativeProcedures[p.ID] = p.NativeSymbol
		}
	}
	m.callbackTargets = callbackTargets(program)
	m.errors = ir.UsesErrors(program) || len(m.callbackTargets) != 0 || m.notebookProject()
	if ir.UsesFiles(program) {
		m.variants = true
	}
	if len(program.Records) > 0 || len(program.Classes) > 0 {
		m.variants = true
	}
	for _, x := range program.Externals {
		if x.ReturnType == (ir.ExternalType{Type: ir.Type{Scalar: ir.Variant}}) {
			m.variants = true // Unused imports still emit an aggregate return buffer.
		}
		for _, p := range x.Parameters {
			if p.Type == (ir.ExternalType{Type: ir.Type{Scalar: ir.Variant}}) {
				m.variants = true // Even unused ByVal imports use the Variant aggregate type.
			}
		}
	}
	for _, g := range program.Globals {
		if g.Type.Scalar == ir.String {
			m.strings = true
		}
		if ir.IsObject(g.Type) || g.Type.Scalar == ir.Variant || ir.Array(g.Type) || g.Type.Scalar == ir.Record {
			m.variants = true
		}
	}
	for _, p := range program.Procedures {
		if ir.UsesGosub(p) {
			m.variants = true
		}
		for _, s := range p.Slots {
			if ir.IsObject(s.Type) || s.Type.Scalar == ir.Variant || ir.Array(s.Type) {
				m.variants = true
			}
		}
		for _, s := range p.Statements {
			for _, in := range s.Instructions {
				if in.Op == ir.OpLibraryCall || in.Op == ir.OpTestAssert || ir.IsObject(in.Type) || in.Type.Scalar == ir.Variant || ir.Array(in.Type) || ir.Element(in.Type) || in.Op == ir.OpAlignWidth || in.Op == ir.OpLSetString || in.Op == ir.OpRSetString {
					m.variants = true
				}
			}
		}
	}
	for _, p := range program.Procedures {
		for _, s := range p.Statements {
			if s.ErrorMode != 0 || s.End == ir.Resume {
				m.errors = true
			}
			for _, in := range s.Instructions {
				if in.Op == ir.OpErrRaise || in.Op == ir.OpErrClear || in.Op == ir.OpErrGet || in.Op == ir.OpErrSet || in.Effects&ir.ReadsAmbientErr != 0 {
					m.errors = true
				}
			}
		}
	}
	if m.errors {
		m.variants = true
	}
	if m.variants {
		m.strings = true
	}
	var body strings.Builder
	body.WriteString(m.declareSupport())
	body.WriteString(m.callbackThunks())
	for _, p := range program.Procedures {
		if p.COMMember != nil {
			continue
		}
		if m.notebookCell() && p.ID != notebook.entry {
			body.WriteString(m.notebookProcedureImport(p))
		} else {
			body.WriteString(m.procedure(p))
		}
	}
	if notebook != nil {
		body.WriteString(notebook.hostEntry())
	}
	if !m.notebookCell() {
		body.WriteString(m.invocationMetadata(program))
	}
	body.WriteString(m.enumerationMetadata())
	body.WriteString(m.interfaceDispatch(program))
	cleanup := len(program.Globals) > 0 || len(program.Externals) > 0 || m.errors || ir.UsesFiles(program) || ir.UsesRandom(program)
	if options.OCX != nil {
		body.WriteString(m.ocxExports(options.OCX, cleanup))
	}
	if options.Entry != 0 {
		// Runtime services in procedure bodies require a kept STA on Windows.
		// Locale startup itself only needs the layer 00 resolver.
		start := strings.Contains(body.String(), "@vbv_")
		if start {
			m.intrinsics["vbv_program_start"] = "declare void @vbv_program_start()"
		}
		application := target.windows() && slices.ContainsFunc(program.Classes, func(class ir.ClassDefinition) bool {
			return class.NativePrefix == "vb_application"
		})
		if application {
			m.intrinsics["vbv_application_start"] = "declare void @vbv_application_start()"
		}
		_, command := m.intrinsics["vbv_command"]
		if command {
			m.intrinsics["vbv_command_init"] = "declare void @vbv_command_init(i32, ptr)"
		}
		if options.WaitForForms {
			m.intrinsics["vbv_forms_wait"] = "declare i32 @vbv_forms_wait(ptr)"
		}
		_, chain, _ := (vbalocale.Settings{SystemLocaleFrom: strings.Join(program.SystemLocaleFrom, ","), Tables: program.Locales}).Resolve()
		m.intrinsics["vbv_locale_startup"] = "declare i32 @vbv_locale_startup(ptr)"
		localeSource := m.cstring(strings.Join(chain, ","))
		body.WriteString(target.entry(program.Procedures[options.Entry-1], cleanup, command, start, application, options.WaitForForms, localeSource))
	}
	m.localeDefinitions()
	var out strings.Builder
	fmt.Fprintf(&out, "; VBA scalar module: %s\n", comment(program.Name))
	if target.triple != "" {
		fmt.Fprintf(&out, "target datalayout = %q\ntarget triple = %q\n", target.layout, target.triple)
	}
	out.WriteString("; Private ABI only. Error = {number, procedure ID, statement ID, UTF-8 offset}.\n%vba.error = type { i32, i32, i32, i32 }\n\n")
	out.WriteString("%vba.external.handle = type { ptr, ptr }\n")
	out.WriteString("%vba.declare.site = type { i64, ptr, ptr, i32 }\n%vba.declare.call = type { ptr, ptr, i32, i32 }\n")
	out.WriteString("%vba.ansi.record.adapter = type { ptr, i64, i64, i32, ptr, ptr, ptr, ptr, ptr }\n%vba.record.ownership = type { i64, i32, ptr, ptr, ptr, ptr }\n")
	out.WriteString("%vba.ansi.bstr = type { ptr }\n")
	out.WriteString("%vba.array.reader = type { ptr, ptr, ptr }\n")
	if m.variants {
		out.WriteString("%vba.record.buffer = type { ptr, i32 }\n%vba.declare.record.result = type { %vba.record.buffer, ptr }\n")
	}
	if m.strings {
		m.intrinsics["llvm.memcpy.p0.p0.i64"] = "declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1 immarg)"
		out.WriteString(m.stringRuntime())
		if m.variants {
			out.WriteString(m.variantDeclarations())
		}
		out.WriteByte('\n')
	}
	out.WriteString(objectFixtureMetadata(program))
	out.WriteString(m.recordMetadata(program.Records))
	out.WriteString(m.classMetadata(program.Classes, len(program.Records) == 0))
	if !m.notebookCell() {
		out.WriteString(m.eventThunks())
	}
	if m.variants {
		out.WriteString(objectArrayMetadata(program.Classes))
	}
	var projectGlobals string
	if m.notebookCell() {
		projectGlobals = m.notebookGlobalImports()
	} else {
		projectGlobals = m.projectGlobals(program.Globals, m.errors, ir.UsesFiles(program) || m.notebookProject(),
			len(program.Externals) > 0, ir.UsesRandom(program) || m.notebookProject())
	}
	if m.eachArrays || m.preparedArrayShapes || len(m.snapshotRanks) > 0 || m.arrayBounds[0] || len(m.arrayOperationTypes) > 0 {
		out.WriteString("%vba.array.bound = type { i32, i32 }\n")
		fmt.Fprintf(&out, "%%vba.array.allocation = type { ptr, ptr, ptr, %s, %s, %s, %s, i32, i16, i16, i32, i32 }\n", target.sizeType(), target.sizeType(), target.sizeType(), target.sizeType())
	}
	out.WriteString(projectGlobals)
	for _, literal := range m.literals {
		out.WriteString(literal)
		out.WriteByte('\n')
	}
	names := make([]string, 0, len(m.intrinsics))
	for name := range m.intrinsics {
		names = append(names, name)
	}
	sort.Strings(names)
	for _, name := range names {
		out.WriteString(m.intrinsics[name])
		out.WriteByte('\n')
	}
	if len(names) != 0 {
		out.WriteByte('\n')
	}
	out.WriteString(m.arrayAccessHelpers())
	if m.eachArrays {
		out.WriteString(eachCountHelper)
		out.WriteByte('\n')
	}
	for _, helper := range m.arrayHelpers {
		out.WriteString(helper)
	}
	for _, adapter := range m.recordHelpers {
		out.WriteString(adapter)
	}
	out.WriteString(body.String())
	text := out.String()
	if program.CurrencyLongLongCompatible {
		text = compatibleCurrencyImports(text)
	}
	return target.features(target.runtimeGuard(text)), nil
}

func comment(text string) string {
	return strings.NewReplacer("\n", " ", "\r", " ", "\x00", " ").Replace(text)
}

func scalar(t ir.Type) string {
	if t.Scalar == ir.COMPointer {
		return "ptr"
	}
	if ir.SuccessType(t).Form == ir.Reference {
		return "ptr"
	}
	if t.Scalar == ir.StringLiteral {
		return "%vba.string.view"
	}
	if t.Scalar == ir.DeclareRecordResult {
		return "%vba.declare.record.result"
	}
	if t.Scalar == ir.BorrowedVariantHeader {
		return "%vba.variant"
	}
	if t.Scalar == ir.ArrayReader {
		return "%vba.array.reader"
	}
	if t.Scalar == ir.InvocationCapture {
		return "%vba.invocation.capture"
	}
	if t.Scalar == ir.CallFrame {
		return "%vba.call.frame"
	}
	if t.Scalar == ir.CallNames {
		return "ptr"
	}
	if t.Scalar == ir.DispatchRef {
		return "ptr"
	}
	if t.Scalar == ir.AnsiBstr {
		return "%vba.ansi.bstr"
	}
	if t.Scalar == ir.ExternalHandle {
		return "%vba.external.handle"
	}
	if ir.IsObject(t) || t.Scalar == ir.Receiver || t.Scalar == ir.GosubAddress {
		return "ptr"
	}
	if t.Scalar == ir.Record {
		return fmt.Sprintf("%%vba.record%d", t.Record)
	}
	if t.Scalar == ir.Enumerator {
		return "%vba.enumerator"
	}
	if ir.Array(t) {
		return "ptr"
	}
	if ir.Element(t) {
		return "%vba.element"
	}
	switch t.Scalar {
	case ir.Byte:
		return "i8"
	case ir.Boolean, ir.Integer:
		return "i16"
	case ir.Long, ir.RetireStatus:
		return "i32"
	case ir.Currency, ir.LongLong, ir.LongPtr:
		return "i64"
	case ir.Single:
		return "float"
	case ir.Double, ir.Date:
		return "double"
	case ir.Void:
		return "void"
	case ir.String:
		return "%vba.string"
	case ir.FixedString:
		return fmt.Sprintf("[%d x i16]", t.StringLength)
	case ir.StringView:
		return "%vba.string.view"
	case ir.Variant:
		return "%vba.variant"
	default:
		panic("LLVM backend received an unverified type")
	}
}

func valueName(id ir.ValueID) string         { return fmt.Sprintf("%%v%d", id) }
func procedureName(id ir.ProcedureID) string { return fmt.Sprintf("@vba.p%d", id) }
func variantOwnerParameters(p *ir.Procedure) []int {
	if !p.Sender.IsZero() || p.NativeSymbol != "" {
		return nil
	}
	var indices []int
	for i, id := range p.Parameters {
		slot := p.Slots[id-1]
		if slot.ByRef && slot.Type.Scalar == ir.Variant {
			indices = append(indices, i)
		}
	}
	return indices
}
func procedureEntryName(p *ir.Procedure) string {
	if p.NativeSymbol != "" {
		return "@" + p.NativeSymbol
	}
	return procedureName(p.ID)
}
func procedureBodyName(p *ir.Procedure) string {
	if p.NativeSymbol != "" {
		return "@" + p.NativeSymbol
	}
	name := procedureName(p.ID)
	if len(variantOwnerParameters(p)) != 0 {
		name += ".owners"
	}
	return name
}

type module struct {
	notebook           *notebookEmission
	nativeProcedures   map[ir.ProcedureID]string
	callbackTargets    map[ir.ProcedureID]bool
	eachArrays         bool
	target             target
	program            *ir.Program
	classEvents        []preparedClassEvents
	ocxIIDs            map[ir.ClassID][16]byte
	recordLayouts      map[ir.RecordID]recordLayout
	classLayouts       map[ir.ClassID]recordLayout
	interfaceSlots     map[ir.ProcedureID]int
	interfaceSizes     map[ir.ClassID]int
	recordArrayViews   map[string]bool
	filePlans          map[string]bool
	recordNominalSizes map[ir.RecordID]uint64
	identity           *identity.Analysis // Computed on first use; see identityAnalysis.
	snapshotRanks      map[int]bool       // Snapshot types and reload helpers, by stored rank.
	snapshotLocks      map[int]bool
	snapshotIndexes    map[[2]int]bool // Index helpers by subscript count and stored rank.
	arrayBounds        map[int]bool    // Bound helpers by stored rank, zero for live descriptors.
	arrayElementClear  bool
	arrayLocking       bool
	cstringPrefix      string
	name               string
	errors             bool
	intrinsics         map[string]string
	strings            bool
	literals           []string
	variants           bool
	objectCallbacks    bool

	paramArrayPacks map[string]bool

	arrayOperationTypes        map[string]bool
	arrayOperationValues       map[string][]string
	arrayHelpers               []string
	objectArrayDescriptorGuard bool
	arrayAllocations           map[string]string
	arrayAllocationIIDs        map[uint8]bool
	preparedArrayShapes        bool

	recordProfiles       map[ir.RecordID]recordProfile
	recordOwners         map[ir.RecordID]bool
	recordMoves          map[ir.RecordID]bool
	recordRetirements    map[ir.RecordID]bool
	recordPreparations   map[ir.RecordID]bool
	arrayRetirements     map[string]bool
	arrayReleases        map[string]bool
	arrayPrepareCopies   map[string]bool
	recordDisposals      map[ir.RecordID]bool
	recordAdapters       map[string]bool
	recordResultReleases map[ir.RecordID]bool
	recordHelpers        []string
	libraryNames         map[string]string
}

// Blocks are generated independently of binder FlowNode metadata. Terminators
// close every block; try splits the current sequence into success/error blocks.
type block struct {
	label        string
	lines        []string
	end          string
	successors   []string
	predecessors []*block
	definitions  map[ir.SlotID]string
	phis         []*slotPhi
}

type operand struct {
	text     string
	typ      ir.Type
	slot     ir.SlotID
	nullable bool // Address of a ByRef parameter that can be null in a callback.
}

type result struct {
	condition     string // i1: true means failure.
	status        string // Nonempty for a callee error; its origin is already recorded.
	value         string // Success value, or aggregate containing the checked result.
	aggregate     bool
	narrow        bool
	callSlot      string
	source        ir.Source
	recordError   bool
	runtimeOrigin bool
	capturedErr   bool // CALL has already atomically published its error snapshot.
	preserveErr   bool
	direct        bool
	conversion    string   // Guarded instruction; emitted only on the success edge.
	success       []string // Guarded effects, emitted only on the successful Try edge.
	errorStore    string   // Optional Double destination, committed only for division by zero.
	errorValue    string
	storeWhen     string
}

type function struct {
	recordResultStorage  map[ir.ValueID]string
	callValueHeaders     map[ir.ValueID]string
	callCleanups         int
	stringArgumentReuse  map[ir.ValueID]bool
	stringArgumentSlots  map[ir.StatementID][]string
	stringCallSlots      map[ir.ValueID]map[int]string
	stringArgumentOwners []string

	integerConstants   map[ir.ValueID]int64
	arraySnapshots     []*arraySnapshot
	arrayAccess        map[ir.ValueID]arrayAccessPlan // Inline accesses through a snapshot.
	entryRefresh       map[ir.StatementID][]snapshotRefresh
	afterRefresh       map[snapshotPoint][]snapshotRefresh
	snapshotFields     int
	failureTails       map[ir.StatementID]*failureTail
	originTails        map[originKey]*originTail
	unwind             *failureTail
	arrayTokens        map[ir.ValueID]bool
	indexTokens        map[ir.ValueID]ir.ValueID // Acquire -> its resulting token.
	locations          map[ir.ValueID]arrayLocation
	elementPointers    map[ir.ValueID]string
	variantOwners      map[ir.ValueID]string // Evaluated owner tokens for true Variant leaves.
	interfaceMethods   map[ir.ValueID]string // Interface call -> checked method and owner storage.
	variantParameters  map[ir.SlotID]string  // Borrowed owner metadata from direct native callers.
	arrayElementMemory map[string]bool
	ssaSlots           map[ir.SlotID]bool
	ssaPhis            []*slotPhi
	module             *module
	procedure          *ir.Procedure
	handlerState       bool // Activation-local On Error/Resume state; ambient Err is module-wide.
	blocks             []*block
	current            *block
	regionCompletion   *block
	slots              map[ir.SlotID]string
	values             map[ir.ValueID]operand
	results            map[ir.ValueID]result
	valueTypes         map[ir.ValueID]ir.Type
	memory             map[ir.ValueID]string

	arrayReferences  map[ir.ValueID]ir.ArrayReference // Uniform storage and declared shape for every array reference.
	arrayDescriptors map[ir.ValueID]bool              // Inline references requiring an ABI descriptor.
}

func (f *function) newBlock(label string) *block {
	b := &block{label: label}
	f.blocks = append(f.blocks, b)
	return b
}

func (f *function) line(format string, args ...any) {
	f.current.lines = append(f.current.lines, fmt.Sprintf(format, args...))
}

func (f *function) initializeStorage(pointer string, t ir.Type) string {
	if t.Scalar == ir.Record && ir.SuccessType(t).Form == ir.Value {
		return f.module.recordClear(pointer, t.Record)
	}
	return fmt.Sprintf("store %s %s, ptr %s, align 1", f.scalar(t), zero(t), pointer)
}

func (m *module) procedureParameterType(p *ir.Procedure, slot ir.Slot) string {
	if slot.ByRef || p.Sender.IsZero() && callerOwnedString(slot) {
		return "ptr"
	}
	return m.scalar(slot.Type)
}

func (m *module) procedure(p *ir.Procedure) string {
	if p.NativeSymbol != "" {
		parameters := []string{"ptr"}
		if p.ReturnType.Scalar != ir.Void {
			parameters = append(parameters, "ptr")
		}
		for _, id := range p.Parameters {
			slot := p.Slots[id-1]
			t := m.scalar(slot.Type)
			if slot.ByRef || slot.Type.Scalar == ir.String || slot.Type.Scalar == ir.Variant {
				t = "ptr"
			}
			parameters = append(parameters, t)
		}
		parameters = append(parameters, "ptr")
		m.intrinsics[p.NativeSymbol] = fmt.Sprintf("declare i32 @%s(%s)", p.NativeSymbol, strings.Join(parameters, ", "))
		return ""
	}
	if p.COMReceiver != nil || p.COMPublic != nil {
		return m.comEntry(p)
	}
	f := &function{module: m, procedure: p, handlerState: needsHandlerState(p), slots: make(map[ir.SlotID]string), results: make(map[ir.ValueID]result), valueTypes: make(map[ir.ValueID]ir.Type), memory: make(map[ir.ValueID]string)}
	f.current = f.newBlock("entry")
	f.planArrayShapes()
	f.planArrayAccess()
	f.ssaSlots = scalarSSASlots(p)
	if ir.UsesGosub(p) {
		f.line("%%gosub.stack = alloca %%vba.gosub.stack")
		f.line("store %%vba.gosub.stack zeroinitializer, ptr %%gosub.stack")
		f.line("%%gosub.target = alloca ptr")
		f.line("%%gosub.return.scope = alloca i32")
	}
	if f.cleanupTeardown() {
		// A VbaTeardown: outer pointer, error and mode.
		f.line("%%teardown = alloca [2 x i64], align 8")
	}
	for _, s := range p.Slots {
		if s.Type.Scalar == ir.String {
			m.strings = true
		}
	}
	parameters := []string{"ptr %error"}
	if p.ReturnType.Scalar != ir.Void {
		parameters = append(parameters, "ptr %result")
	}
	for i, id := range p.Parameters {
		slot := p.Slots[id-1]
		name := fmt.Sprintf("%%arg%d", i)
		t := m.procedureParameterType(p, slot)
		if slot.ByRef || p.Sender.IsZero() && callerOwnedString(slot) {
			f.slots[id] = name
		}
		parameters = append(parameters, t+" "+name)
	}
	if !p.Sender.IsZero() {
		parameters = append(parameters, "ptr %conversion_locale")
	}
	ordinaryParameters := append([]string(nil), parameters...)
	ownerParameters := variantOwnerParameters(p)
	if len(ownerParameters) != 0 {
		f.variantParameters = make(map[ir.SlotID]string)
		f.variantOwners = make(map[ir.ValueID]string)
		for _, i := range ownerParameters {
			name := fmt.Sprintf("%%owner%d", i)
			parameters = append(parameters, "ptr "+name)
			f.variantParameters[p.Parameters[i]] = name
		}
	}
	for _, s := range p.Slots {
		if s.Kind == ir.GlobalAlias {
			f.slots[s.ID] = fmt.Sprintf("@vba.g%d", s.Global)
			continue
		}
		if s.ByRef || p.Sender.IsZero() && callerOwnedString(s) {
			continue
		}
		if f.ssaSlots[s.ID] {
			f.writeScalar(s.ID, zero(s.Type))
			continue
		}
		name := fmt.Sprintf("%%slot%d", s.ID)
		f.slots[s.ID] = name
		f.line("%s = alloca %s", name, f.scalar(s.Type))
		f.line("%s", f.initializeStorage(name, s.Type))
	}
	f.planStringArguments()
	f.recordResultStorage = make(map[ir.ValueID]string)
	var recordResultBytes uint64
	// Call result storage is activation-local, allocated once rather than once
	// per execution of a block. Loads are emitted only on the success edge.
	for _, s := range p.Statements {
		var lastOwner ir.ValueID
		for i, in := range s.Instructions {
			if in.Op == ir.OpObjectUnchecked {
				f.valueTypes[in.ID] = in.Type
				f.memory[in.ID] = f.memory[in.Args[0]]
				continue
			}
			if in.Op == ir.OpTry && i > 0 {
				previous := s.Instructions[i-1]
				if previous.Op == ir.OpClassCastMove && previous.Args[0] == lastOwner {
					// Adjacent owners in the cleanup list can share a cell
					// without changing release order on either edge.
					f.memory[in.ID] = f.memory[lastOwner]
				}
			}
			if in.Ownership == ir.Owned {
				lastOwner = in.ID
			}
			if in.Op == ir.OpPrepareCallValue {
				if f.callValueHeaders == nil {
					f.callValueHeaders = make(map[ir.ValueID]string)
				}
				header := fmt.Sprintf("%%call.value.header%d", in.ID)
				f.callValueHeaders[in.ID] = header
				f.line("%s = alloca %%vba.variant, align 16", header)
			}
			if in.Op == ir.OpTry && len(in.Args) == 1 && f.callValueHeaders[in.Args[0]] != "" {
				f.callValueHeaders[in.ID] = f.callValueHeaders[in.Args[0]]
			}
			if in.Op == ir.OpRadixView {
				f.line("%%radix.buffer%d = alloca [22 x i16], align 2", in.ID)
			}
			if in.Op == ir.OpExternalAcquire {
				f.line("%%declare.call%d = alloca %%vba.declare.call", in.ID)
			}
			if in.Op == ir.OpFieldRef || in.Op == ir.OpClassFieldRef {
				var field ir.RecordField
				if in.Op == ir.OpClassFieldRef {
					field = m.program.Classes[in.Class-1].Fields[in.Field]
				} else {
					record := f.valueTypes[in.Args[0]].Record
					field = m.program.Records[record-1].Fields[in.Field]
				}
				if len(field.Bounds) > 0 && f.arrayDescriptors[in.ID] {
					f.line("%%field.array%d = alloca ptr", in.ID)
					f.line("%%field.view%d = alloca [%d x i8], align 8", in.ID, 48+len(field.Bounds)*8)
				}
			}
			if in.Op == ir.OpCall || in.Op == ir.OpInterfaceCall || in.Op == ir.OpExternalInvoke || in.Op == ir.OpVariantRef {
				for i, id := range in.Args {
					if array := f.arrayReferences[id]; len(array.Bounds) != 0 && !array.Inline {
						f.line("%%array.argument%d.%d = alloca ptr", in.ID, i)
					}
				}
			}
			if in.Op == ir.OpExternalInvoke {
				for i, param := range m.program.Externals[in.External-1].Parameters {
					t, _ := ir.ExternalNativeType(param.Type)
					if t.Scalar == ir.Variant && !param.ByRef {
						f.line("%%declare.byval%d.%d = alloca %%vba.variant,align 16", in.ID, i)
					}
				}
			}
			if in.Op == ir.OpDeclareRecordResultPrepare && m.recordProfile(in.Type.Record).natural {
				layout := m.recordLayouts[in.Type.Record]
				padding := (layout.alignment - recordResultBytes%layout.alignment) % layout.alignment
				if padding+layout.size <= recordResultStackBudget-recordResultBytes {
					name := fmt.Sprintf("%%record.result.storage%d", in.ID)
					f.line("%s = alloca %%vba.record%d, align %d", name, in.Type.Record, layout.alignment)
					f.recordResultStorage[in.ID] = name
					recordResultBytes += padding + layout.size
				}
			}

			if in.Op == ir.OpArrayCell {
				f.line("%%send.cell%d = alloca ptr", in.ID)
			}
			if in.Op == ir.OpCallConvert {
				f.line("%%call.scalar%d = alloca %%vba.variant,align 16", in.ID)
			}
			if in.Op == ir.OpCallQuery {
				f.line("%%call.source%d = alloca ptr", in.ID)
				f.line("store ptr null,ptr %%call.source%d", in.ID)
			}
			if in.Op == ir.OpVTableInvoke {
				f.line("%%vtable.scope%d = alloca [12 x i64], align 8", in.ID)
			}
			if in.Op == ir.OpCallNames {
				f.line("%%call.ids%d = alloca [%d x i32]", in.ID, len(in.Names)+1)
			}
			if in.Op == ir.OpCallInvoke {
				start := 2
				if len(in.Args) > 2 && f.valueTypes[in.Args[2]].Scalar == ir.CallNames {
					start++
				}
				f.line("%%call.args%d = alloca [%d x %%vba.variant],align 16", in.ID, len(in.Args)-start)
				f.line("%%call.named%d = alloca [%d x i32]", in.ID, len(in.Names))
			}
			if in.Op == ir.OpDispatchInvoke {
				f.line("%%send.args%d = alloca [%d x %%vba.variant], align 16", in.ID, len(in.Args)-1)
			}
			if in.Op == ir.OpRaiseEvent {
				f.line("%%event.args%d = alloca [%d x ptr]", in.ID, len(in.Args))
				for i, param := range m.program.Event(in.Event).Parameters {
					if !param.ByRef {
						f.line("%%event.value%d.%d = alloca %s", in.ID, i, f.scalar(param.Type))
					}
				}
			}
			if in.Op == ir.OpLibraryCall {
				if signature, ok := ir.LookupLibraryCall(in.Library); ok && signature.Variadic {
					f.line("%%library.args%d = alloca [%d x ptr]", in.ID, len(in.Args)-signature.Arity)
				}
			}

			if in.Op == ir.OpCallByName {
				f.line("%%invoke.args%d = alloca [%d x %%vba.invoke.arg]", in.ID, len(in.Args)-3)
			}
			f.valueTypes[in.ID] = in.Type
			if in.Type.Scalar == ir.String {
				m.strings = true
			}
			if in.Type.Scalar == ir.StringView || in.Type.Scalar == ir.StringLiteral {
				m.strings = true
				f.memory[in.ID] = fmt.Sprintf("%%view%d", in.ID)
				f.line("%s = alloca %%vba.string.view", f.memory[in.ID])
			}
			if in.Op == ir.OpEachAdopt || in.Op == ir.OpEachAcquire {
				f.line("%%each.receiver%d = alloca %%vba.variant,align 16", in.ID)
			}
			if in.Type.Scalar == ir.FixedString && ir.SuccessType(in.Type).Form != ir.Reference {
				f.memory[in.ID] = fmt.Sprintf("%%fixed%d", in.ID)
				f.line("%s = alloca %s", f.memory[in.ID], f.scalar(in.Type))
			}
			if in.Type.Scalar == ir.VariantSlotRef {
				if in.Op == ir.OpTry {
					f.memory[in.ID] = f.memory[in.Args[0]]
				} else {
					f.memory[in.ID] = fmt.Sprintf("%%send.ref%d", in.ID)
					f.line("%s = alloca %s, align 8", f.memory[in.ID], f.scalar(in.Type))
					f.line("%s", f.initializeStorage(f.memory[in.ID], in.Type))
				}
			}
			if f.memory[in.ID] == "" && !ir.BorrowedSinkLoad(p, in) && ir.Managed(in.Type) {
				name := fmt.Sprintf("%%spill%d", in.ID)
				if in.Ownership == ir.Owned {
					name = fmt.Sprintf("%%owned%d", in.ID)
				}
				f.memory[in.ID] = name
				if f.arrayTokens[in.ID] {
					f.arrayElementMemory[name] = true
				}
				if in.Op == ir.OpExternalInvoke && in.Type.Scalar == ir.Variant {
					f.line("%s = alloca %s,align 16", name, f.scalar(in.Type))
				} else {
					f.line("%s = alloca %s", name, f.scalar(in.Type))
				}
				f.line("%s", f.initializeStorage(name, in.Type))
			}
			if in.Type.Scalar == ir.CallFrame {
				for field := 0; field < 4; field++ {
					f.line("%%call.frame%d.%d = getelementptr %%vba.call.frame,ptr %s,i32 0,i32 %d", in.ID, field, f.memory[in.ID], field)
				}
			}
			if in.Op == ir.OpTestAssert {
				f.line("%%test.args%d = alloca [%d x %%vba.test.arg]", in.ID, len(in.Args)-1)
			}
			if in.Type.Scalar == ir.BorrowedVariantHeader {
				f.memory[in.ID] = fmt.Sprintf("%%header%d", in.ID)
				f.line("%s = alloca %%vba.variant, align 16", f.memory[in.ID])
			}
			if in.Op == ir.OpVariantRef && in.Type.Form == ir.Reference {
				f.line("%%reference%d = alloca %%vba.variant", in.ID)
			}
			if ir.ConditionalConsumeOperand(in.Op) >= 0 {
				f.line("%%rhs.consumed%d = alloca i32", in.ID)
			}
			if in.Op == ir.OpArrayResize || in.Op == ir.OpArrayIndex {
				if in.Op == ir.OpArrayResize && ir.Array(f.valueTypes[in.Args[0]]) {
					if _, constant := f.constantResizeBounds(in); !constant {
						f.line("%%array.shape%d = alloca %%vba.array.allocation", in.ID)
						for order := 0; order < 2; order++ {
							f.line("%%array.bounds%d.%d = alloca [%d x %%vba.array.bound]", in.ID, order, (len(in.Args)-3)/2)
						}
					}
					continue
				}
				if in.Op == ir.OpArrayIndex {
					f.line("%%array.args%d = alloca [%d x %%vba.variant]", in.ID, len(in.Args)-1)
					continue
				}
				f.line("%%array.args%d = alloca [%d x i32]", in.ID, len(in.Args)-3)
			}
		}
	}
	if p.RecordConversion != nil {
		m.intrinsics["vbv_marshal_scope_enter"] = "declare void @vbv_marshal_scope_enter(ptr)"
		m.intrinsics["vbv_marshal_scope_leave"] = "declare void @vbv_marshal_scope_leave(ptr)"
		f.line("%%marshal.scope = alloca [12 x i64], align 8")
		f.line("call void @vbv_marshal_scope_enter(ptr %%marshal.scope)")
	}
	f.planReferenceOwners()
	if f.handlerState {
		f.line("%%handler = alloca i32")
		f.line("store i32 0, ptr %%handler")
		f.line("%%handler.active = alloca i1")
		f.line("store i1 false, ptr %%handler.active")
		f.line("%%resume.retry = alloca i32")
		f.line("%%resume.next = alloca i32")
	}
	if m.errors {
		sourceValue := m.stringLiteral(utf16.Encode([]rune(m.name)))
		m.literals = append(m.literals, fmt.Sprintf("@vba.err.source%d = private constant %%vba.string %s", p.ID, sourceValue))
	}
	for i, id := range p.Parameters {
		s := p.Slots[id-1]
		if s.ByRef || p.Sender.IsZero() && callerOwnedString(s) {
			continue
		}
		if !p.Sender.IsZero() {
			f.storeSlot(id, fmt.Sprintf("%%arg%d", i))
			continue
		}
		if ir.Array(s.Type) {
			status := fmt.Sprintf("%%acquire%d", id)
			f.line("%s = call i32 @vbv_array_copy_compiled(ptr %s, ptr %%arg%d, ptr %s)", status, f.slots[id], i, m.arrayOperations(s.Type))
			f.activationCheck(fmt.Sprintf("parameter%d", id), status, s.Source)
		} else if s.Type.Scalar == ir.Variant {
			f.line("%%incoming%d = alloca %%vba.variant", id)
			f.line("store %%vba.variant %%arg%d, ptr %%incoming%d, align 1", i, id)
			status := fmt.Sprintf("%%acquire%d", id)
			f.line("%s = call i32 @vbv_variant_load(ptr %s, ptr %%incoming%d)", status, f.slots[id], id)
			f.activationCheck(fmt.Sprintf("parameter%d", id), status, s.Source)
		} else {
			f.storeSlot(id, fmt.Sprintf("%%arg%d", i))
			if ir.IsObject(s.Type) {
				f.line("call void @vbv_object_retain(ptr %%arg%d)", i)
			}
		}
	}
	f.refreshAllSnapshots()
	f.current.jump("s1")
	for _, s := range p.Statements {
		f.current = f.newBlock(fmt.Sprintf("s%d", s.ID))
		f.values = make(map[ir.ValueID]operand)
		f.line("; S%d retry=S%d next=S%d %s:%d..%d", s.ID, s.Retry, s.Next, comment(s.Source.FileName), s.Source.Range.Pos(), s.Source.Range.End())
		if m.errors && s.ErrorMode != 0 {
			f.errorPolicy(s)
		}
		for _, r := range f.entryRefresh[s.ID] {
			f.refreshSnapshot(r)
		}
		f.regionCompletion = nil
		for i := range s.Instructions {
			f.instruction(s, i)
			for _, r := range f.afterRefresh[snapshotPoint{s.ID, i}] {
				f.refreshSnapshot(r)
			}
		}
		if f.regionCompletion != nil {
			f.current.jump(f.regionCompletion.label)
			f.current = f.regionCompletion
		}
		if s.End != ir.Halt {
			f.cleanupValues(s.Cleanup)
			f.cleanupTemporarySlots(s)
		}
		switch s.End {
		case ir.Halt:
			f.current.end = "unreachable"
		case ir.Continue, ir.Jump:
			target := s.Next
			if s.End == ir.Jump {
				target = s.Target
			}
			current := f.current
			destination := f.edge(s, target, "jump")
			current.jump(destination)
		case ir.Branch:
			f.line("%%branch%d = icmp ne i16 %s, 0", s.ID, f.values[s.Condition].text)
			current := f.current
			yes := f.edge(s, s.Target, "true")
			no := f.edge(s, s.FalseTarget, "false")
			current.branch(fmt.Sprintf("%%branch%d", s.ID), yes, no)
		case ir.Switch:
			current := f.current
			value := f.values[s.Selector]
			fallback := f.edge(s, s.Target, "default")
			var cases []switchCase
			for i, item := range s.Cases {
				cases = append(cases, switchCase{strconv.FormatInt(item.Value, 10), f.edge(s, item.Target, fmt.Sprintf("case%d", i))})
			}
			current.switchOn(f.scalar(value.typ), value.text, fallback, cases)
		case ir.Gosub:
			f.current.jump(fmt.Sprintf("s%d", s.Target))
		case ir.GosubReturn:
			f.line("store ptr %s, ptr %%gosub.target", f.values[s.ReturnAddress].text)
			f.line("store i32 %d, ptr %%gosub.return.scope", s.Scope)
			f.current.jump("gosub_return")
		case ir.Resume:
			f.resumeStatement(s)
		case ir.Return:
			if f.handlerState {
				f.errorReturn(s)
			}
			if p.ReturnType.Scalar != ir.Void {
				// A dynamic String result transfers its BSTR, as VBA does; only
				// fixed-length result storage needs a converted copy.
				if p.ReturnType.Scalar == ir.String && p.Slots[p.ResultSlot-1].Type.StringLength != 0 {
					status := fmt.Sprintf("%%return.status%d", s.ID)
					f.loadString(status, "%result", f.slots[p.ResultSlot])
					f.activationCheck(fmt.Sprintf("return%d", s.ID), status, s.Source, s)
				} else if p.ReturnType.Scalar == ir.Record {
					f.moveRecord("%result", f.slots[p.ResultSlot], p.ReturnType.Record)
				} else {
					value := f.loadSlot(p.ResultSlot, fmt.Sprintf("%%return%d", s.ID))
					f.line("store %s %s, ptr %%result, align 1", f.scalar(p.ReturnType), value)
					if ir.Managed(p.ReturnType) {
						f.line("store %s %s, ptr %s, align 1", f.scalar(p.ReturnType), zero(p.ReturnType), f.slots[p.ResultSlot])
					}
				}
			}
			f.cleanupSlots(s)
			f.current.end = "ret i32 0"
		}
	}
	if ir.UsesGosub(p) {
		f.gosubDispatcher()
	}
	// Checked scalar operations produce SSA values directly. Only actual calls
	// using the output-pointer ABI need activation-local result slots.
	var allocations []string
	for _, s := range p.Statements {
		for _, in := range s.Instructions {
			if slot := f.results[in.ID].callSlot; slot != "" {
				allocations = append(allocations, fmt.Sprintf("%s = alloca %s", slot, f.scalar(in.Type)), f.initializeStorage(slot, in.Type))
			}
		}
	}
	f.blocks[0].lines = append(allocations, f.blocks[0].lines...)
	f.finishFailureTails()
	aliases := f.finishSSA()
	var out strings.Builder
	out.WriteString(m.stringValueAdapter(p))
	if len(ownerParameters) != 0 {
		// SDK/event/interface entry points retain the existing private ABI. Only
		// resolved native calls can supply an evaluated caller-owned token.
		arguments := []string{"ptr %error"}
		if p.ReturnType.Scalar != ir.Void {
			arguments = append(arguments, "ptr %result")
		}
		for i, id := range p.Parameters {
			t := f.scalar(p.Slots[id-1].Type)
			if p.Slots[id-1].ByRef || callerOwnedString(p.Slots[id-1]) {
				t = "ptr"
			}
			arguments = append(arguments, fmt.Sprintf("%s %%arg%d", t, i))
		}
		for range ownerParameters {
			arguments = append(arguments, "ptr null")
		}
		fmt.Fprintf(&out, "define %si32 %s(%s) {\nentry:\n  %%status = call i32 %s(%s)\n  ret i32 %%status\n}\n\n", m.projectLinkage(), procedureName(p.ID), strings.Join(ordinaryParameters, ", "), procedureBodyName(p), strings.Join(arguments, ", "))
	}
	fmt.Fprintf(&out, "; %s\ndefine %si32 %s(%s) {\n", comment(p.Name), m.projectLinkage(), procedureBodyName(p), strings.Join(parameters, ", "))
	for _, b := range f.blocks {
		fmt.Fprintf(&out, "%s:\n", b.label)
		f.formatPhis(&out, b, aliases)
		for _, line := range b.lines {
			fmt.Fprintf(&out, "  %s\n", resolveSSAText(line, aliases))
		}
		if p.RecordConversion != nil && strings.HasPrefix(b.end, "ret ") {
			out.WriteString("  call void @vbv_marshal_scope_leave(ptr %marshal.scope)\n")
		}
		fmt.Fprintf(&out, "  %s\n", resolveSSAText(b.end, aliases))
	}
	out.WriteString("}\n\n")
	return out.String()
}

func (f *function) instruction(s *ir.Statement, index int) {
	in := s.Instructions[index]
	args := make([]operand, len(in.Args))
	for i, id := range in.Args {
		args[i] = f.values[id]
	}
	if f.module.callbackTargets[f.procedure.ID] {
		f.guardCallbackReferences(s, index, args)
	}
	name, t := valueName(in.ID), f.scalar(in.Type)
	value := operand{text: name, typ: in.Type}
	// A record result is already in its memory cell; it has no SSA value.
	published := false
	inlineAscW := in.Op == ir.OpLibraryCall && in.Library == stdlib.AscW && len(args) == 1 && args[0].typ.Scalar == ir.StringView
	fixtureFactory := len(f.module.program.ObjectFixtures) > 0 && in.Op == ir.OpLibraryCall && (in.Library == stdlib.CreateObject || in.Library == stdlib.GetObject)
	// BSTR retirement cannot reenter or raise a runtime error. It needs no
	// invocation origin frame, including in modules without Variant support.
	retirementOrigin := in.Op == ir.OpPrepareObjectExchange || in.Op == ir.OpRetireReference && args[0].typ.Scalar != ir.String
	runtimeOrigin := in.Op == ir.OpCallLet || in.Op == ir.OpCallConvert || in.Op == ir.OpCallQuery || in.Op == ir.OpCallNames || in.Op == ir.OpCallFailure || in.Op == ir.OpCallInvoke || in.Op == ir.OpVTableInvoke || in.Op == ir.OpVTableVariantOut || in.Op == ir.OpPrepareRecord || retirementOrigin || in.Op == ir.OpObjectRelease || fixtureFactory || in.Op == ir.OpEventStore || in.Op == ir.OpRaiseEvent || in.Op == ir.OpClassNew || in.Op == ir.OpObjectAutoLoad || in.Op == ir.OpCallByName || in.Op == ir.OpObjectValue || ir.CallValueDefault(in) || in.Op == ir.OpUnbox || in.Op == ir.OpLoadManaged && f.procedure.Slots[in.Slot-1].AutoClass != 0
	runtimeOrigin = runtimeOrigin || in.Op == ir.OpStoreManaged && (ir.IsObject(f.procedure.Slots[in.Slot-1].Type) || f.procedure.Slots[in.Slot-1].Type.Scalar == ir.Variant) || in.Op == ir.OpWriteReference && len(args) > 0 && (ir.IsObject(args[0].typ) || args[0].typ.Scalar == ir.Variant)
	runtimeOrigin = runtimeOrigin || f.module.objectCallbacks && ir.MayInvokeDefault(in) && !inlineAscW
	runtimeOrigin = runtimeOrigin || in.Op == ir.OpConvert && ir.Wide(in.Type) && len(args) == 1 && args[0].typ.Scalar == ir.Variant
	runtimeOrigin = runtimeOrigin || in.Op == ir.OpLibraryCall && in.Library == stdlib.Filter
	runtimeOrigin = runtimeOrigin || in.Op == ir.OpCall && f.module.nativeProcedures[in.Callee] != ""
	runtimeOrigin = runtimeOrigin || ir.ConditionalConsumeOperand(in.Op) >= 0
	if runtimeOrigin {
		f.recordError(fmt.Sprintf("origin%d", in.ID), "0", f.procedure.ID, s.ID, in.Source.Range.Pos())
		f.line("%%previous.origin%d = call ptr @vbv_invocation_error_push(ptr %%error)", in.ID)
	}
	switch in.Op {
	case ir.OpAnsiFixedEncode, ir.OpAnsiFixedDecode, ir.OpForeignExport, ir.OpForeignImport:
		value = f.foreignFieldInstruction(in, args)
	case ir.OpLetByRefVariant, ir.OpSetByRefVariant:
		f.byRefVariantAssignment(in, args)
	case ir.OpSkipIfSameReference:
		if f.regionCompletion == nil {
			f.regionCompletion = f.newBlock(fmt.Sprintf("s%d.complete", s.ID))
		}
		f.line("%%same%d = icmp eq ptr %s, %s", in.ID, args[0].text, args[1].text)
		next := f.newBlock(fmt.Sprintf("distinct%d", in.ID))
		f.current.branch(fmt.Sprintf("%%same%d", in.ID), f.regionCompletion.label, next.label)
		f.current = next
		value.text = "0"
	case ir.OpPrepareRecord:
		if in.Integer == ir.CopyPreserving {
			source := args[1].text
			if args[1].typ.Form == ir.Value {
				source = f.memory[in.Args[1]]
			}
			f.loadRecord(name, fmt.Sprintf("%%call%d", in.ID), source, in.Type.Record)
		} else {
			f.line("%s = call i32 %s(ptr %%call%d, ptr %s)", name, f.module.recordPrepare(in.Type.Record), in.ID, args[1].text)
		}
		f.pending(in)
	case ir.OpPrepareVariantSet:
		f.module.intrinsics["vbv_variant_prepare_set"] = "declare i32 @vbv_variant_prepare_set(ptr,ptr)"
		f.line("%s = call i32 @vbv_variant_prepare_set(ptr %%call%d, ptr %s)", name, in.ID, f.memory[in.Args[0]])
		f.pending(in)
	case ir.OpPrepareObjectExchange:
		f.module.intrinsics["vbv_variant_prepare_object_exchange"] = "declare i32 @vbv_variant_prepare_object_exchange(ptr,ptr)"
		f.line("%s = call i32 @vbv_variant_prepare_object_exchange(ptr %%call%d, ptr %s)", name, in.ID, args[0].text)
		f.pending(in)
	case ir.OpRetireReference:
		if ir.Array(args[0].typ) {
			f.module.intrinsics["vbv_array_retire_compiled"] = "declare i32 @vbv_array_retire_compiled(ptr,ptr,ptr)"
			f.line("%s = call i32 @vbv_array_retire_compiled(ptr %%call%d, ptr %s, ptr %s)", name, in.ID, args[0].text, f.module.arrayOperations(args[0].typ))
			f.pending(in)
			break
		}
		if args[0].typ.Scalar == ir.String {
			f.line("%%retire.old%d = load %%vba.string, ptr %s, align 1", in.ID, args[0].text)
			f.line("call void @vba.str.drop(%%vba.string %%retire.old%d)", in.ID)
			f.line("store %%vba.string zeroinitializer, ptr %s, align 1", args[0].text)
			f.line("store i32 0, ptr %%call%d", in.ID)
			f.line("%s = add i32 0, 0", name)
			f.pending(in)
			break
		}
		if args[0].typ.Scalar == ir.Record {
			f.line("store i32 0, ptr %%call%d", in.ID)
			if in.Integer == ir.CopyPreserving {
				f.line("call void %s(ptr %s)", f.module.recordDisposal(args[0].typ.Record), args[0].text)
				f.line("%s = add i32 0, 0", name)
			} else {
				f.line("%s = call i32 %s(ptr %s)", name, f.module.recordRetirement(args[0].typ.Record), args[0].text)
			}
			f.pending(in)
			break
		}
		f.module.intrinsics["vbv_variant_retire"] = "declare i32 @vbv_variant_retire(ptr, ptr)"
		f.line("%s = call i32 @vbv_variant_retire(ptr %%call%d, ptr %s)", name, in.ID, args[0].text)
		f.pending(in)
	case ir.OpRequireUnlocked:
		if ir.Array(args[0].typ) {
			f.module.intrinsics["vbv_marshal_require_unlocked"] = "declare i32 @vbv_marshal_require_unlocked(ptr)"
			f.line("%s = call i32 @vbv_marshal_require_unlocked(ptr %s)", name, args[0].text)
			f.pending(in)
			break
		}
		f.line("%%locked%d = icmp eq i32 %s, 1", in.ID, args[0].text)
		f.line("%s = select i1 %%locked%d, i32 10, i32 0", name, in.ID)
		f.pending(in)
	case ir.OpInstallMove:
		// The destination has been retired. No copy, conversion or second drop.
		if args[1].typ.Scalar == ir.Record {
			f.moveRecord(args[0].text, f.memory[in.Args[1]], args[1].typ.Record)
		} else {
			f.line("store %s %s, ptr %s, align 1", f.scalar(args[1].typ), args[1].text, args[0].text)
			f.line("store %s %s, ptr %s, align 1", f.scalar(args[1].typ), zero(args[1].typ), f.memory[in.Args[1]])
		}
		value.text = "0"
	case ir.OpObjectExchange:
		if args[0].typ.Scalar == ir.Variant {
			// Checked preparation established an Object header. Exchange has
			// no fallible dispatch or retirement, and release cannot overwrite
			// the header after a callback has rewritten this Variant.
			f.line("%%exchange.payload%d = getelementptr %%vba.variant, ptr %s, i32 0, i32 4", in.ID, args[0].text)
			f.line("%s = load ptr, ptr %%exchange.payload%d, align 1", name, in.ID)
			f.line("%%exchange.incoming%d = ptrtoint ptr %s to i64", in.ID, args[1].text)
			f.line("%%exchange.variant%d = insertvalue %%vba.variant %s, i64 %%exchange.incoming%d, 4", in.ID, f.module.variantLiteral(9, 0), in.ID)
			f.line("store %%vba.variant %%exchange.variant%d, ptr %s, align 1", in.ID, args[0].text)
		} else {
			f.line("%s = load ptr, ptr %s, align 1", name, args[0].text)
			f.line("store ptr %s, ptr %s, align 1", args[1].text, args[0].text)
		}
		// The incoming owner is consumed even when the pointer is unchanged.
		f.line("store ptr null, ptr %s, align 1", f.memory[in.Args[1]])
	case ir.OpObjectRelease:
		// object_release disarms this cleanup cell before calling Release or
		// Class_Terminate. Region/error cleanup subsequently finds Nothing.
		f.module.intrinsics["vbv_object_release"] = "declare i32 @vbv_object_release(ptr)"
		f.line("%s = call i32 @vbv_object_release(ptr %s)", name, f.memory[in.Args[0]])
		f.pending(in)
	case ir.OpEnd:
		f.module.intrinsics["vbv_end"] = "declare void @vbv_end() noreturn"
		f.line("call void @vbv_end()")
	case ir.OpStop:
		f.module.intrinsics["vbv_stop"] = "declare void @vbv_stop()"
		f.line("call void @vbv_stop()")
	case ir.OpBeep:
		f.module.intrinsics["vbv_beep"] = "declare i32 @vbv_beep()"
		f.line("%s = call i32 @vbv_beep()", valueName(in.ID))
		f.pending(in)
	case ir.OpDebugPrint:
		f.line("%s = call i32 @vbv_debug_print(ptr %s,i32 %s, %s)", name, f.memory[in.Args[0]], args[1].text, f.locale(in))
		f.pending(in)
	case ir.OpDebugPrintControl:
		f.line("%s = call i32 @vbv_debug_print_control(i32 %s,i32 %s)", name, args[0].text, args[1].text)
		f.pending(in)
	case ir.OpFileNumber, ir.OpFileOpen, ir.OpFileClose, ir.OpFileCloseAll, ir.OpFilePrint, ir.OpFilePrintControl, ir.OpFileLock, ir.OpFileName, ir.OpFileLineInput, ir.OpFileCheck, ir.OpFilePosition, ir.OpFileSeek, ir.OpFileGet, ir.OpFilePut, ir.OpFileWrite, ir.OpFileInput, ir.OpFileReadText:
		f.fileOperation(in, args)
	case ir.OpInvocationCapture:
		pointer := f.memory[in.Args[0]]
		if args[0].typ.Form == ir.Reference {
			pointer = args[0].text
		}
		f.line("%s = call i32 @vbv_invocation_capture(ptr %%call%d,ptr %s)", name, in.ID, pointer)
		f.pending(in)
	case ir.OpObjectValue:
		pointer := f.memory[in.Args[0]]
		if args[0].typ.Form == ir.Reference {
			pointer = args[0].text
		}
		if len(in.Args) == 2 {
			f.module.intrinsics["vbv_element_value_at"] = "declare i32 @vbv_element_value_at(ptr,ptr,ptr,ptr,ptr)"
			f.line("%s = call i32 @vbv_element_value_at(ptr %%call%d,ptr %s,ptr %s,ptr %%error, %s)", name, in.ID, pointer, f.memory[in.Args[1]], f.locale(in))
		} else {
			f.line("%s = call i32 @vbv_object_value_at(ptr %%call%d,ptr %s,i32 %d,ptr %%error, %s)", name, in.ID, pointer, in.Integer, f.locale(in))
		}
		f.pending(in)
	case ir.OpRTCCallByName:
		f.line("%s = call i32 @vbv_rtc_call_by_name(ptr %%error,ptr %%call%d,ptr %s,%s %s,i32 %s,ptr %s,i32 %s, %s)", name, in.ID, args[0].text, f.scalar(args[1].typ), args[1].text, args[2].text, args[3].text, args[4].text, f.locale(in))
		f.pending(in)
	case ir.OpCallByName:
		value = f.callByNameInstruction(in, args)
	case ir.OpEventStore, ir.OpTypeOf, ir.OpClassNew, ir.OpClassCheck, ir.OpClassCast, ir.OpClassCastMove, ir.OpClassFieldRef, ir.OpObjectAutoLoad:
		value = f.classInstruction(in, args)
	case ir.OpInterfaceCheck:
		f.interfaceCheck(in, s.Instructions[index+2], args[0].text)
	case ir.OpObjectUnchecked:
		value.text = args[0].text
		published = true
	case ir.OpObjectCopy, ir.OpObjectMove:
		value.text = args[0].text
		if in.Op == ir.OpObjectCopy {
			f.line("%s", f.module.retainSelectedObject(args[0]))
		} else {
			f.line("%s", f.initializeStorage(f.memory[in.Args[0]], args[0].typ))
		}
	case ir.OpRequireNonNothing:
		f.line("%%class.null%d = icmp eq ptr %s, null", in.ID, args[0].text)
		f.line("%s = select i1 %%class.null%d, i32 91, i32 0", name, in.ID)
		f.pending(in)
		r := f.results[in.ID]
		r.direct, r.value, r.callSlot = true, args[0].text, ""
		f.results[in.ID] = r
	case ir.OpGosubPush, ir.OpGosubPop:
		f.gosubInstruction(s, in)
	case ir.OpObjectNew, ir.OpObjectNull, ir.OpObjectEqual, ir.OpTestAssert, ir.OpObjectCheck:
		value = f.testInstruction(s, in, args)
	case ir.OpErrRaise, ir.OpErrClear, ir.OpErrGet, ir.OpErrSet, ir.OpWithCheck:
		f.errorInstruction(in, args)
	case ir.OpKeepElement:
		f.clear(f.slots[in.Slot], args[0].typ)
		f.line("store %%vba.element %s, ptr %s, align 1", args[0].text, f.slots[in.Slot])
		f.line("store %%vba.element zeroinitializer, ptr %s, align 1", f.memory[in.Args[0]])
		value.text = "0"
	case ir.OpWithCapture:
		f.line("store ptr %s, ptr %s, align 1", args[0].text, f.slots[in.Slot])
		value.text = "0"
	case ir.OpWithReference:
		f.line("%s = load ptr, ptr %s, align 1", name, f.slots[in.Slot])
	case ir.OpConstant:
		value.text = strconv.FormatInt(in.Integer, 10)
		if ir.Floating(in.Type) || in.Type.Scalar == ir.Date {
			value.text = floatingLiteral(in.Float)
		}
	case ir.OpDecimalConstant:
		lo := uint64(in.Decimal[0]) | uint64(in.Decimal[1])<<32
		hi := in.Decimal[2]
		value.text = fmt.Sprintf("{ i16 14, i16 %d, i16 %d, i16 %d, i64 %d", in.Decimal[3], hi&65535, hi>>16, lo)
		if f.module.target.pointerBits != 32 {
			value.text += ", i64 0"
		}
		value.text += " }"
	case ir.OpVariantConstant:
		value.text = f.module.variantLiteral(in.Integer, 0)
		if in.Integer == 2 {
			value.text = f.module.variantLiteral(10, 2147614724) // DISP_E_PARAMNOTFOUND
		}
	case ir.OpLoadManaged, ir.OpStoreManaged, ir.OpBox, ir.OpUnbox, ir.OpVariantRef, ir.OpCallBorrowReference, ir.OpStrPtr, ir.OpVarType, ir.OpIsEmpty, ir.OpIsNull, ir.OpIsMissing, ir.OpIsArray:
		value = f.variantInstruction(in, args)
	case ir.OpPrepareObjectArrayView, ir.OpParamArrayPack, ir.OpArrayResize, ir.OpArrayIndex, ir.OpArrayLocateRef, ir.OpArrayRefAcquire, ir.OpElementRef, ir.OpReadReference, ir.OpWriteReference, ir.OpArrayBound, ir.OpArrayErase, ir.OpReleaseElement:
		value = f.arrayInstruction(in, args)
	case ir.OpEachArray, ir.OpEachAdopt, ir.OpEachAcquire,
		ir.OpEachNext, ir.OpEachObjectNext, ir.OpEachClear, ir.OpEachIndex, ir.OpEachCount,
		ir.OpEachElement, ir.OpEachAdvance, ir.OpEachObjectCheck, ir.OpEachUnknown, ir.OpEachMissing, ir.OpEachSourceRelease, ir.OpUnknownReference:
		value = f.enumerationInstruction(in, args)
	case ir.OpCondition, ir.OpCheckInitialized, ir.OpForValue, ir.OpForTest, ir.OpCheckDispatch:
		value = f.controlInstruction(in, args)
	case ir.OpStringLiteral:
		value.text = f.module.literalContents(in.Units)
	case ir.OpNullString:
		value.text = "zeroinitializer"
	case ir.OpAddress:
		value.text = f.slots[in.Slot]
		value.nullable = f.nullableCallbackSlot(in.Slot)
		if f.ssaSlots[in.Slot] {
			value.slot = in.Slot
		}
		if owner := f.variantParameters[in.Slot]; owner != "" {
			f.variantOwners[in.ID] = owner
		}
	case ir.OpVarPtr, ir.OpObjPtr:
		f.line("%s = ptrtoint ptr %s to %s", name, args[0].text, t)
	case ir.OpMoveMemory:
		// Address and length types follow the target, independently of LongLong.
		pointer := f.scalar(ir.Type{Scalar: ir.LongPtr})
		intrinsic := "llvm.memmove.p0.p0." + pointer
		f.module.intrinsics[intrinsic] = fmt.Sprintf("declare void @%s(ptr, ptr, %s, i1 immarg)", intrinsic, pointer)
		f.line("%%destination%d = inttoptr %s %s to ptr", in.ID, pointer, args[0].text)
		f.line("%%source%d = inttoptr %s %s to ptr", in.ID, pointer, args[1].text)
		f.line("call void @%s(ptr align 1 %%destination%d, ptr align 1 %%source%d, %s %s, i1 false)", intrinsic, in.ID, in.ID, pointer, args[2].text)
	case ir.OpZeroMemory:
		pointer := f.scalar(ir.Type{Scalar: ir.LongPtr})
		intrinsic := "llvm.memset.p0." + pointer
		f.module.intrinsics[intrinsic] = fmt.Sprintf("declare void @%s(ptr, i8, %s, i1 immarg)", intrinsic, pointer)
		f.line("%%destination%d = inttoptr %s %s to ptr", in.ID, pointer, args[0].text)
		f.line("call void @%s(ptr align 1 %%destination%d, i8 0, %s %s, i1 false)", intrinsic, in.ID, pointer, args[1].text)
	case ir.OpAnsiStringLength, ir.OpPerformanceCounter, ir.OpPerformanceFrequency, ir.OpLocalSystemTime, ir.OpSleep:
		symbol, ty := "vbv_memory_lstrlen_a", f.scalar(ir.Type{Scalar: ir.LongPtr})
		switch in.Op {
		case ir.OpPerformanceCounter:
			symbol = "vbv_performance_counter"
		case ir.OpPerformanceFrequency:
			symbol = "vbv_performance_frequency"
		case ir.OpLocalSystemTime:
			symbol = "vbv_local_system_time"
		case ir.OpSleep:
			symbol, ty = "vbv_sleep", "i32"
		}
		f.module.intrinsics[symbol] = fmt.Sprintf("declare i32 @%s(%s)", symbol, ty)
		f.line("%s = call i32 @%s(%s %s)", name, symbol, ty, args[0].text)
		if in.Effects&ir.MayRaise != 0 {
			f.pending(in)
		}
	case ir.OpErrorResult:
		f.line("%s = add i32 0, %d", name, in.Integer)
		f.pending(in)
	case ir.OpBorrowRecord:
		value.text = f.memory[in.Args[0]]
	case ir.OpFieldRef:
		value.text = f.recordFieldReference(in, args[0])
	case ir.OpCallQuery, ir.OpCallNames, ir.OpCallInvoke, ir.OpCallFailure, ir.OpCallResult, ir.OpCallRelease, ir.OpCallLet, ir.OpCallConvert, ir.OpCallArgument:
		value = f.comCallInstruction(in, args)
	case ir.OpVTableInvoke:
		value = f.vtableInvoke(in, args)
	case ir.OpVTableVariantOut:
		f.module.intrinsics["vbv_marshal_vtable_variant_out"] = "declare i32 @vbv_marshal_vtable_variant_out(ptr,ptr)"
		f.line("%s = call i32 @vbv_marshal_vtable_variant_out(ptr %%call%d, ptr %s)", name, in.ID, args[0].text)
		f.pending(in)
	case ir.OpCallVariantSlotRef, ir.OpDispatchInvoke, ir.OpArrayCell, ir.OpVariantSlotRef, ir.OpVariantSlotPublish, ir.OpVariantSlotRelease, ir.OpObjectSlotCheck, ir.OpArrayCheck:
		value = f.comSendInstruction(in, args)
	case ir.OpLoad:
		value.text = f.loadSlot(in.Slot, name)
	case ir.OpStore:
		f.storeSlot(in.Slot, args[0].text)
	case ir.OpConcat:
		if in.Type.Scalar == ir.Variant {
			f.variantBinary(in)
			break
		}
		f.line("%s = call i32 @vba.str.concat(ptr %%call%d, %%vba.string %s, %%vba.string %s)", name, in.ID, args[0].text, args[1].text)
		condition := fmt.Sprintf("%%failed%d", in.ID)
		f.line("%s = icmp ne i32 %s, 0", condition, name)
		f.results[in.ID] = result{condition: condition, status: name, callSlot: fmt.Sprintf("%%call%d", in.ID), source: in.Source, recordError: true}
	case ir.OpLSetBytes:
		f.module.intrinsics["llvm.memmove.p0.p0.i64"] = "declare void @llvm.memmove.p0.p0.i64(ptr, ptr, i64, i1 immarg)"
		destination := f.module.recordLayouts[args[0].typ.Record].size
		source := f.module.recordLayouts[args[1].typ.Record].size
		if source < destination {
			destination = source
		}
		pointer := args[1].text
		if args[1].typ.Form != ir.Reference {
			pointer = f.memory[in.Args[1]]
		}
		f.line("call void @llvm.memmove.p0.p0.i64(ptr %s, ptr %s, i64 %d, i1 false)", args[0].text, pointer, destination)
	case ir.OpAlignWidth:
		variant := 0
		if args[0].typ.Scalar == ir.Variant {
			variant = 1
		}
		f.line("%s = call i32 @vbv_string_align_width(ptr %%call%d, ptr %s, i32 %d)", name, in.ID, args[0].text, variant)
		f.pending(in)
	case ir.OpLSetString, ir.OpRSetString:
		right := 0
		if in.Op == ir.OpRSetString {
			right = 1
		}
		f.line("%s = call i32 @vbv_string_align(ptr %%call%d, ptr %s, i32 %s, i32 %d)", name, in.ID, f.memory[in.Args[0]], args[1].text, right)
		f.pending(in)
	case ir.OpMid:
		f.module.intrinsics["vbv_string_mid"] = "declare i32 @vbv_string_mid(ptr,ptr,i32,i32)"
		f.line("%s = call i32 @vbv_string_mid(ptr %%call%d, ptr %s, i32 %s, i32 %s)", name, in.ID, f.memory[in.Args[0]], args[1].text, args[2].text)
		f.pending(in)
	case ir.OpMidCheck, ir.OpMidAssign:
		f.midMutation(in, args)
	case ir.OpStaticLen, ir.OpStaticLenB:
		id := args[0].typ.Record
		length := f.module.recordLayouts[id].size
		if in.Op == ir.OpStaticLen {
			length = f.module.recordNominalSize(id)
		}
		value.text = fmt.Sprint(length)
	case ir.OpPointerSize:
		value.text = fmt.Sprint(f.module.target.pointerBytes())
	case ir.OpLen, ir.OpLenB:
		if in.Type.Scalar == ir.Variant {
			bytes := 0
			if in.Op == ir.OpLenB {
				bytes = 1
			}
			f.line("%s = call i32 @vbv_variant_len(ptr %%call%d, ptr %s, i32 %d, %s)", name, in.ID, f.memory[in.Args[0]], bytes, f.locale(in))
			f.pending(in)
			break
		}
		if in.Op == ir.OpLen {
			source := f.stringValue(in.ID, args[0])
			f.line("%s = call i32 @vba.str.len(%%vba.string %s)", name, source.text)
		} else {
			source := f.stringValue(in.ID, args[0])
			f.line("%s = call { i32, i1 } @vba.str.lenb(%%vba.string %s)", name, source.text)
			condition := fmt.Sprintf("%%overflow%d", in.ID)
			f.line("%s = extractvalue { i32, i1 } %s, 1", condition, name)
			f.results[in.ID] = result{condition: condition, value: name, aggregate: true, source: in.Source}
		}
	case ir.OpStringFirstByte:
		f.stringFirstByte(in, args[0])
	case ir.OpBootClockRead:
		// This declaration deliberately has no purity/speculation attributes.
		// Only reading the host clock needs a runtime service.
		f.module.intrinsics["vbv_boot_clock_read"] = "declare i32 @vbv_boot_clock_read(ptr)"
		f.line("%s = call i32 @vbv_boot_clock_read(ptr %%call%d)", name, in.ID)
		f.pending(in)
	case ir.OpTickCount32:
		f.line("%%milliseconds%d = udiv i64 %s, 1000000", in.ID, args[0].text)
		f.line("%s = trunc i64 %%milliseconds%d to i32", name, in.ID)
	case ir.OpChrW:
		f.line("%s = call i32 @vba.str.chrw(ptr %%call%d, i32 %s)", name, in.ID, args[0].text)
		f.pending(in)
	case ir.OpFloatAssign:
		f.floatAssignment(in, args)
	case ir.OpConvert:
		if _, ok := ir.TypedTextConversionEffects(args[0].typ, ir.SuccessType(in.Type)); ok {
			f.typedTextConvert(in, args[0])
			break
		}
		if args[0].typ == (ir.Type{Scalar: ir.Boolean}) {
			value = f.booleanConvert(in, args[0])
			break
		}
		if in.Type.Scalar == ir.Boolean {
			value = f.toBooleanConvert(in, args[0])
			break
		}
		if _, ok := ir.IntegerConversionEffectsForTarget(args[0].typ, ir.SuccessType(in.Type), f.module.target.pointerBits); ok {
			value = f.integerConvert(in, args[0])
			break
		}
		if _, ok := ir.SingleConversionEffects(args[0].typ, ir.SuccessType(in.Type)); ok {
			value = f.singleConvert(in, args[0])
			break
		}
		if _, ok := ir.DoubleConversionEffects(args[0].typ, ir.SuccessType(in.Type)); ok {
			value = f.doubleConvert(in, args[0])
			break
		}
		if _, ok := ir.CurrencyConversionEffectsForProfile(args[0].typ, ir.SuccessType(in.Type), f.module.target.pointerBits, f.module.program.CurrencyLongLongCompatible); ok {
			value = f.currencyConvert(in, args[0])
			break
		}
		if args[0].typ.Scalar == ir.StringLiteral {
			if in.Type.Scalar == ir.StringView {
				value.text = args[0].text // Literals already have the StringView representation.
			} else {
				f.literalConvert(in, args[0])
			}
			break
		}
		if in.Type.Scalar == ir.FixedString || args[0].typ.Scalar == ir.FixedString {
			f.fixedStringConvert(in, args[0])
			break
		}
		if args[0].typ.Scalar == ir.StringView {
			if in.Type.Scalar == ir.String {
				// Allocation, header and copy stay visible to LLVM.
				f.line("%s = call i32 @vba.str.from.view(ptr %%call%d, %%vba.string.view %s)", name, in.ID, args[0].text)
			} else {
				f.module.intrinsics["vbv_variant_copy_from_string_view"] = "declare i32 @vbv_variant_copy_from_string_view(ptr, ptr)"
				f.line("%s = call i32 @vbv_variant_copy_from_string_view(ptr %%call%d, ptr %s)", name, in.ID, f.memory[in.Args[0]])
			}
			f.pending(in)
			break
		}
		if in.Type.Scalar == ir.StringView {
			f.stringView(in, args[0])
			break
		}
		if ir.Wide(in.Type) || ir.Wide(args[0].typ) {
			value = f.wideConvert(in, args)
			break
		}
		if ir.Floating(in.Type) || ir.Floating(args[0].typ) {
			value = f.floatConvert(in, args)
			break
		}
		if args[0].typ.Scalar == ir.Byte {
			f.line("%s = zext i8 %s to %s", name, args[0].text, t)
		} else if in.Type.IsResult() {
			f.line("%%narrow%d = trunc i32 %s to i16", in.ID, args[0].text)
			f.line("%%wide%d = sext i16 %%narrow%d to i32", in.ID, in.ID)
			condition := fmt.Sprintf("%%overflow%d", in.ID)
			f.line("%s = icmp ne i32 %s, %%wide%d", condition, args[0].text, in.ID)
			f.results[in.ID] = result{condition: condition, value: args[0].text, narrow: true, source: in.Source}
		} else if in.Type.Scalar == ir.Integer {
			value.text = args[0].text // Boolean and Integer have the same signed representation.
		} else {
			f.line("%s = sext i16 %s to i32", name, args[0].text)
		}
	case ir.OpAdd, ir.OpSubtract, ir.OpMultiply, ir.OpNegate, ir.OpDivide:
		if in.Type.Scalar == ir.Currency && in.Op == ir.OpMultiply {
			f.module.intrinsics["vbv_currency_multiply"] = "declare swiftcc { i32, i64 } @vbv_currency_multiply(i64, i64) memory(none) nounwind willreturn"
			f.line("%s = call swiftcc { i32, i64 } @vbv_currency_multiply(i64 %s, i64 %s)", name, args[0].text, args[1].text)
			f.line("%%currency.present%d = extractvalue { i32, i64 } %s, 0", in.ID, name)
			condition := fmt.Sprintf("%%overflow%d", in.ID)
			f.line("%s = icmp eq i32 %%currency.present%d, 0", condition, in.ID)
			payload := fmt.Sprintf("%%currency.value%d", in.ID)
			f.line("%s = extractvalue { i32, i64 } %s, 1", payload, name)
			f.results[in.ID] = result{condition: condition, value: payload, direct: true, source: in.Source}
			break
		}
		if ir.Floating(in.Type) {
			f.floatArithmetic(in, args)
			break
		}
		if in.Type.Scalar == ir.Variant {
			if in.Op == ir.OpNegate {
				locale := f.locale(in)
				f.line("%s = call i32 @vbv_variant_negate(ptr %%call%d, ptr %s, %s)", name, in.ID, f.memory[in.Args[0]], locale)
				f.pending(in)
			} else {
				f.variantBinary(in)
			}
			break
		}
		var op string
		switch in.Op {
		case ir.OpAdd:
			op = "sadd"
		case ir.OpSubtract, ir.OpNegate:
			op = "ssub"
		case ir.OpMultiply:
			op = "smul"
		default:
			panic("unverified integer arithmetic operation")
		}
		left, right := "0", args[0].text
		if in.Op != ir.OpNegate {
			left, right = args[0].text, args[1].text
		}
		if in.Type.Scalar == ir.Byte {
			op = "u" + op[1:]
		}
		intrinsic := "llvm." + op + ".with.overflow." + t
		aggregate := "{ " + t + ", i1 }"
		f.module.intrinsics[intrinsic] = fmt.Sprintf("declare %s @%s(%s, %s)", aggregate, intrinsic, t, t)
		f.line("%s = call %s @%s(%s %s, %s %s)", name, aggregate, intrinsic, t, left, t, right)
		condition := fmt.Sprintf("%%overflow%d", in.ID)
		f.line("%s = extractvalue %s %s, 1", condition, aggregate, name)
		f.results[in.ID] = result{condition: condition, value: name, aggregate: true, source: in.Source}
	case ir.OpPower, ir.OpLike:
		if in.Type.Scalar == ir.Variant {
			f.variantBinary(in)
		} else if in.Op == ir.OpPower {
			f.module.intrinsics["vbv_power"] = "declare i32 @vbv_power(ptr, double, double)"
			f.line("%s = call i32 @vbv_power(ptr %%call%d, double %s, double %s)", name, in.ID, args[0].text, args[1].text)
			f.pending(in)
		} else if in.TextCompare {
			f.module.intrinsics["vbv_string_like_text"] = "declare i32 @vbv_string_like_text(ptr, ptr, ptr, ptr)"
			locale := f.locale(in)
			f.line("%s = call i32 @vbv_string_like_text(ptr %%call%d, ptr %s, ptr %s, %s)", name, in.ID, f.memory[in.Args[0]], f.memory[in.Args[1]], locale)
			f.pending(in)
		} else {
			f.module.intrinsics["vbv_string_like"] = "declare i32 @vbv_string_like(ptr, ptr, ptr)"
			f.line("%s = call i32 @vbv_string_like(ptr %%call%d, ptr %s, ptr %s)", name, in.ID, f.memory[in.Args[0]], f.memory[in.Args[1]])
			f.pending(in)
		}
	case ir.OpIntegerDivide, ir.OpModulo:
		if in.Type.Scalar == ir.Variant {
			f.variantBinary(in)
		} else {
			f.integerDivision(in, args)
		}

	case ir.OpBorrowVariantHeader, ir.OpPrepareCallValue, ir.OpCallValueHeader, ir.OpDeclareRecordArrayCheck,
		ir.OpExternalAcquire, ir.OpExternalInvoke, ir.OpExternalRelease, ir.OpExternalResolve, ir.OpExternalCodePage,
		ir.OpAnsiEncode, ir.OpAnsiDecode, ir.OpAnsiRelease, ir.OpDispatchRelease,
		ir.OpArrayAllocateLike, ir.OpArrayLength, ir.OpArrayFlatRef, ir.OpArrayIsFixed,
		ir.OpArrayReader, ir.OpArrayReaderSlot, ir.OpArrayReaderSource, ir.OpArrayReaderRelease,
		ir.OpDeclareRecordResultPrepare, ir.OpDeclareRecordResultImport, ir.OpDeclareRecordResultRelease:
		value = f.explicitExternalInstruction(in, args)
	case ir.OpAddressOf:
		f.addressOf(in)
	case ir.OpLibraryCall:
		if inlineAscW {
			f.stringViewAscW(in, args[0])
		} else {
			f.libraryInstruction(in)
		}
	case ir.OpScalarLibrary:
		f.scalarLibraryInstruction(in, args)
	case ir.OpRadixView:
		f.radixView(in, args[0])
	case ir.OpNot:
		if in.Type.Scalar == ir.Variant {
			locale := f.locale(in)
			f.line("%s = call i32 @vbv_variant_bitwise_not(ptr %%call%d, ptr %s, %s)", name, in.ID, f.memory[in.Args[0]], locale)
			f.pending(in)
		} else {
			f.line("%s = xor %s %s, -1", name, t, args[0].text)
		}
	case ir.OpAnd, ir.OpOr, ir.OpXor, ir.OpEqv, ir.OpImp:
		if in.Type.Scalar == ir.Variant {
			f.variantBinary(in)
			break
		}
		if in.Op == ir.OpEqv {
			f.line("%%xor%d = xor %s %s, %s", in.ID, t, args[0].text, args[1].text)
			f.line("%s = xor %s %%xor%d, -1", name, t, in.ID)
			break
		}
		if in.Op == ir.OpImp {
			f.line("%%not%d = xor %s %s, -1", in.ID, t, args[0].text)
			f.line("%s = or %s %%not%d, %s", name, t, in.ID, args[1].text)
			break
		}
		op := map[ir.Op]string{ir.OpAnd: "and", ir.OpOr: "or", ir.OpXor: "xor"}[in.Op]
		f.line("%s = %s %s %s, %s", name, op, t, args[0].text, args[1].text)
	case ir.OpEqual, ir.OpNotEqual, ir.OpLess, ir.OpLessEqual, ir.OpGreater, ir.OpGreaterEqual:
		if _, ok := ir.TypedComparisonEffects(args[0].typ, args[1].typ); ok {
			f.typedCompare(in, args)
			break
		}
		if args[0].typ.Scalar == ir.StringView {
			f.stringViewCompare(in, args)
			break
		}
		if ir.Floating(args[0].typ) {
			f.floatCompare(in, args)
			break
		}
		if in.Type.Scalar == ir.Variant {
			// The declaration mode and conversion locale are separate ABI arguments.
			op := map[ir.Op]int{ir.OpEqual: 1, ir.OpNotEqual: 2, ir.OpLess: 3, ir.OpLessEqual: 4, ir.OpGreater: 5, ir.OpGreaterEqual: 6}[in.Op]
			locale := f.locale(in)
			mode := args[2].text
			if in.TextCompare {
				mode = fmt.Sprintf("%%compare.mode%d", in.ID)
				f.line("%s = or i32 %s, 4", mode, args[2].text) // VBA_COMPARE_TEXT
			}
			f.line("%s = call i32 @vbv_variant_compare(ptr %%call%d, ptr %s, ptr %s, i32 %d, i32 %s, %s)", name, in.ID, f.memory[in.Args[0]], f.memory[in.Args[1]], op, mode, locale)
			f.pending(in)
			break
		}
		predicate := map[ir.Op]string{ir.OpEqual: "eq", ir.OpNotEqual: "ne", ir.OpLess: "slt", ir.OpLessEqual: "sle", ir.OpGreater: "sgt", ir.OpGreaterEqual: "sge"}[in.Op]
		if args[0].typ.Scalar == ir.Byte && predicate[0] == 's' {
			predicate = "u" + predicate[1:]
		}
		f.line("%%compare%d = icmp %s %s %s, %s", in.ID, predicate, f.scalar(args[0].typ), args[0].text, args[1].text)
		f.line("%s = sext i1 %%compare%d to i16", name, in.ID)
	case ir.OpRaiseEvent:
		f.raiseEvent(in, args)
	case ir.OpCall, ir.OpInterfaceCall:
		interfaceEntry := ""
		if in.Op == ir.OpInterfaceCall {
			interfaceEntry = f.prepareInterfaceCall(s, in, args[0])
		}
		arguments := []string{"ptr %error"}
		var callSlot string
		if in.Type.Scalar != ir.Void {
			callSlot = fmt.Sprintf("%%call%d", in.ID)
			arguments = append(arguments, "ptr "+callSlot)
		}
		for i, arg := range args {
			t, address := f.scalar(arg.typ), arg.text
			if i == 0 && f.module.program.Procedures[in.Callee-1].Class != 0 {
				if slot := f.interfaceMethods[in.ID]; slot != "" {
					ownerSlot := fmt.Sprintf("%%interface.owner.slot%d", in.ID)
					address = fmt.Sprintf("%%interface.owner%d", in.ID)
					f.line("%s = getelementptr %%vba.interface.target, ptr %s, i32 0, i32 1", ownerSlot, slot)
					f.line("%s = load ptr, ptr %s, align 1", address, ownerSlot)
				}
			}
			if arg.typ.Form == ir.Reference {
				t = "ptr"
			} else if arg.typ.Scalar == ir.String {
				t, address = "ptr", f.prepareStringArgument(s, in, i, arg)
			} else if arg.typ.Scalar == ir.Variant && f.module.nativeProcedures[in.Callee] != "" {
				address = fmt.Sprintf("%%native.argument%d.%d", in.ID, i)
				f.line("%s = alloca %%vba.variant", address)
				f.line("store %%vba.variant %s, ptr %s, align 1", arg.text, address)
				t = "ptr"
			}
			if ir.Array(arg.typ) && arg.typ.Form == ir.Reference {
				address = f.prepareArrayArgument(in, i, arg)
			}
			arguments = append(arguments, t+" "+address)
		}
		callee := procedureName(in.Callee)
		if f.module.nativeProcedures[in.Callee] != "" {
			arguments = append(arguments, f.locale(in))
		}
		if slot := f.interfaceMethods[in.ID]; slot != "" {
			// The receiver check already resolved the method.
			callee = fmt.Sprintf("%%interface.method%d", in.ID)
			f.line("%s = load ptr, ptr %s, align 1", callee, slot)
		} else if interfaceEntry != "" {
			callee = interfaceEntry
		} else {
			p := f.module.program.Procedures[in.Callee-1]
			callee = procedureBodyName(p)
			for _, i := range variantOwnerParameters(p) {
				owner := f.variantOwners[in.Args[i]]
				if owner == "" {
					owner = "null"
				}
				arguments = append(arguments, "ptr "+owner)
			}
		}
		f.line("%s = call i32 %s(%s)", name, callee, strings.Join(arguments, ", "))
		for i := len(in.Args) - 1; i >= 0; i-- {
			if address := f.stringCallSlots[in.ID][i]; address != "" {
				f.line("call void @vba.str.clear(ptr %s)", address)
			}
		}
		condition := fmt.Sprintf("%%failed%d", in.ID)
		f.line("%s = icmp ne i32 %s, 0", condition, name)
		// A generated conversion restores its ambient Err scope on exit;
		// its caller publishes a returned failure at the original call site.
		isolated := f.module.program.Procedures[in.Callee-1].RecordConversion != nil
		f.results[in.ID] = result{condition: condition, status: name, callSlot: callSlot, source: in.Source, recordError: isolated, runtimeOrigin: f.module.nativeProcedures[in.Callee] != ""}
	case ir.OpTry:
		if location, ok := f.locations[in.Args[0]]; ok {
			f.locations[in.ID] = location
		}
		r := f.results[in.Args[0]]
		success := fmt.Sprintf("ok%d", in.ID)
		status := r.status
		if status == "" {
			status = "6"
		}
		record := r.status == "" || r.recordError
		runtime := origin{record: record, runtime: true}
		if f.module.errors && !r.capturedErr {
			runtime.capture = "vbv_err_capture"
		}
		switch {
		case r.errorStore != "" || in.OnError == ir.PropagateOutOfMemory:
			f.failSite(in, s, r, status, record, success)
		case r.runtimeOrigin && (record || runtime.capture != ""):
			f.failOrigin(s, r.condition, status, r.source.Range.Pos(), runtime, success)
		case record:
			f.failOrigin(s, r.condition, status, r.source.Range.Pos(), origin{capture: f.errUpdate(r), record: true}, success)
		default:
			// A callee's error arrives with its provenance and Err committed.
			f.failureTail(s).branch(f, r.condition, status, success)
		}
		f.current = f.newBlock(success)
		f.current.lines = append(f.current.lines, r.success...)
		switch {
		case r.conversion != "":
			f.line("%s = %s", name, r.conversion)
		case r.direct:
			value.text = r.value
		case r.aggregate:
			f.line("%s = extractvalue { %s, i1 } %s, 0", name, t, r.value)
		case r.narrow:
			f.line("%s = trunc i32 %s to i16", name, r.value)
		case r.callSlot != "" && in.Type.Scalar == ir.Record:
			f.moveRecord(f.memory[in.ID], r.callSlot, in.Type.Record)
			published = true
		case r.callSlot != "":
			f.line("%s = load %s, ptr %s, align 1", name, t, r.callSlot)
			if ir.Managed(in.Type) {
				f.line("store %s %s, ptr %s, align 1", t, zero(in.Type), r.callSlot)
			}
		default:
			value.text = "" // Result<Void> has no scalar to extract.
		}
	default:
		panic("LLVM backend received an unverified operation")
	}
	if runtimeOrigin {
		f.line("call void @vbv_invocation_error_pop(ptr %%previous.origin%d)", in.ID)
		pending := f.results[in.ID]
		pending.runtimeOrigin = true
		f.results[in.ID] = pending
	}
	if in.ID != 0 && !in.Type.IsResult() {
		f.values[in.ID] = value
		if !published && in.Type.Scalar != ir.VariantSlotRef && in.Type.Scalar != ir.CallFrame && !ir.BorrowedSinkLoad(f.procedure, in) && (in.Type.Scalar == ir.BorrowedVariantHeader || in.Type.Scalar == ir.StringView || in.Type.Scalar == ir.StringLiteral || in.Type.Scalar == ir.FixedString && in.Type.Form == ir.Value || ir.Managed(in.Type)) {
			f.line("store %s %s, ptr %s, align 1", t, value.text, f.memory[in.ID])
		}
	}
}

func (t target) entry(p *ir.Procedure, globals, command, start, application, waitForForms bool, localeSource string) string {
	var out strings.Builder
	// Match Clang's WASI entry names so libc can dispatch either main signature.
	if command {
		name := "main"
		if t.wasi() {
			name = "__main_argc_argv"
		}
		fmt.Fprintf(&out, "define i32 @%s(i32 %%argc, ptr %%argv) {\nentry:\n", name)
	} else {
		if t.wasi() {
			out.WriteString("@__main_void = hidden alias i32 (), ptr @main\n")
		}
		out.WriteString("define i32 @main() {\nentry:\n")
	}
	fmt.Fprintf(&out, "  %%locale.status = call i32 @vbv_locale_startup(ptr %s)\n  %%locale.ok = icmp eq i32 %%locale.status, 0\n  br i1 %%locale.ok, label %%locale.ready, label %%locale.failed\nlocale.failed:\n  ret i32 %%locale.status\nlocale.ready:\n", localeSource)
	if start {
		out.WriteString("  call void @vbv_program_start()\n")
	}
	if application {
		out.WriteString("  call void @vbv_application_start()\n")
	}
	if command {
		out.WriteString("  call void @vbv_command_init(i32 %argc, ptr %argv)\n")
	}
	out.WriteString("  %error = alloca %vba.error\n")
	arguments := "ptr %error"
	if p.ReturnType.Scalar != ir.Void {
		fmt.Fprintf(&out, "  %%result = alloca %s\n", scalar(p.ReturnType))
		arguments += ", ptr %result"
	}
	fmt.Fprintf(&out, "  %%status = call i32 %s(%s)\n", procedureName(p.ID), arguments)
	status := "%status"
	if waitForForms {
		out.WriteString("  %run.forms = icmp eq i32 %status, 0\n  br i1 %run.forms, label %forms.wait, label %finish\nforms.wait:\n  %forms.status = call i32 @vbv_forms_wait(ptr %error)\n  br label %finish\nfinish:\n  %final.status = phi i32 [ %status, %locale.ready ], [ %forms.status, %forms.wait ]\n")
		status = "%final.status"
	}
	if globals {
		out.WriteString("  call void @vba.project.clear()\n")
	}
	fmt.Fprintf(&out, "  %%failed = icmp ne i32 %s, 0\n  br i1 %%failed, label %%failure, label %%success\nfailure:\n  ret i32 %s\nsuccess:\n", status, status)
	if p.ReturnType.Scalar == ir.Void {
		out.WriteString("  ret i32 0\n")
	} else {
		t := scalar(p.ReturnType)
		fmt.Fprintf(&out, "  %%value = load %s, ptr %%result, align 1\n", t)
		if t == "i16" {
			out.WriteString("  %exit = sext i16 %value to i32\n  ret i32 %exit\n")
		} else {
			out.WriteString("  ret i32 %value\n")
		}
	}
	out.WriteString("}\n")
	return out.String()
}
