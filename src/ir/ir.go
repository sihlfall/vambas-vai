// Package ir defines LLVM-independent, typed VBA semantics. It does not reuse
// binder flow nodes: those describe analysis, rather than executable operations.
package ir

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/core"
	"sihlfall.ch/vambas-vai/internal/vbaformat"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/stdlib"
	"sihlfall.ch/vambas-vai/typelib"
)

type Scalar uint8

const (
	Invalid Scalar = iota
	Void
	Boolean // VBA False = 0, True = -1; not an LLVM i1 layout decision.
	Byte    // Unsigned 8-bit language value.
	Integer // Signed 16-bit language value.
	Long    // Signed 32-bit language value, including on 64-bit targets.
	Single  // IEEE binary32, rounded at typed operations/storage boundaries.
	Double  // IEEE binary64. No fast-math assumptions.
	String  // A sequence of UTF-16 code units; its native representation is private.
	Variant // Automation tagged value; distinct from the Result error channel.
	ArrayBoolean
	ArrayByte
	ArrayInteger
	ArrayLong
	ArraySingle
	ArrayDouble
	ArrayString
	ArrayVariant
	ElementBoolean // Owned descriptor lock and element address; not a language value.
	ElementByte
	ElementInteger
	ElementLong
	ElementSingle
	ElementDouble
	ElementString
	ElementVariant
	Enumerator // Private array/object enumeration state, stored only in a loop-state slot.
	Record     // Nominal UDT value; Type.Record identifies its field definition.
	ArrayRecord
	ElementRecord
	Object       // Any object pointer, including Nothing.
	Receiver     // Captured With pointer; locks/owned snapshots live in scope slots.
	GosubAddress // Private resumption token, lowered to an LLVM block address; never a VBA value.
	Date         // Automation DATE serial, distinct from a Double language value.
	Currency     // Signed 64-bit fixed-point integer scaled by 10,000.
	ArrayDate
	ArrayCurrency
	ElementDate
	ElementCurrency
	ArrayObject
	ElementObject
	LongLong // Signed 64-bit value with checked native arithmetic.
	LongPtr  // Signed pointer-width storage/call value selected by Program.PointerBits.
	ArrayLongLong
	ArrayLongPtr
	ElementLongLong
	ElementLongPtr
	ExternalHandle        // Owned DLL activation and entry; region-local, never a VBA value.
	AnsiBstr              // Mutable byte-BSTR owner.
	DispatchRef           // One owned COM interface reference; argument identity is preserved.
	ArrayReader           // Mutable SDK descriptor slot and optional owned backing storage.
	DeclareRecordResult   // Caller-owned aggregate return storage; Type.Record selects its transformation contract.
	StringView            // Borrowed UTF-16 contents {length, data}; region-local, read-only, never storage.
	FixedString           // Exactly Type.StringLength UTF-16 units; inline, unmanaged, with no runtime tag.
	StringLiteral         // Immutable static UTF-16 contents; conversion-only, never storage or a call argument.
	RetireStatus          // Done or Locked; region-local retirement outcome, never language storage.
	BorrowedVariantHeader // Nonowning ABI header; payload ownership stays with the evaluated source.
	COMPointer            // Borrowed protocol address; restricted to synthesized COM receiver frames.
	VariantSlotRef        // Stable SEND frame resource: argument header, typed view and optional owned cell.
	CallNames             // Region-local resolved member and named-argument DISPIDs.
	CallFrame             // Owned raw CALL result, exception and HRESULT; cleared on every exit.
	InvocationCapture     // Evaluated receiver: owned Variant value or captured array descriptor guard.
	ObjectDeclaredAs      // Pointer from storage of Class, possibly unselected.
	ObjectViewOf          // Selected view of Class, or Nothing.
	ObjectInstanceOf      // Non-Nothing owner of exactly Class, with native layout.
)

type Form uint8

const (
	Value           Form                 = iota
	Reference                            // An alias to scalar storage, never a converted value.
	Result                               // Result bit: Ok(T) | Error(VbaError), independent of a native ABI.
	ResultReference = Result | Reference // Result<ref<T>>; the success reference is borrowed.
)

type Type struct {
	Scalar  Scalar
	Form    Form
	Record  RecordID // Nominal UDT or a Declare record resource declaration.
	Class   ClassID  // Object type argument or object array/element constraint.
	Builtin uint8    // Built-in class element constraint for ArrayObject.
	// StringLength is the type parameter of FixedString<N> and its array and
	// element wrappers. Dynamic String has no width parameter.
	StringLength uint32
}

func SameType(a, b Type) bool { return a == b }

// WithReferenceType gives the type of the aliased storage in a Receiver slot.
// A Receiver with no nominal record captures a Variant slot.
func WithReferenceType(receiver Type) Type {
	if receiver.Record == 0 {
		return Type{Scalar: Variant, Form: Reference}
	}
	return Type{Scalar: Record, Record: receiver.Record, Form: Reference}
}

func DeclaredAs(c ClassID) Type { return Type{Scalar: ObjectDeclaredAs, Class: c} }
func ViewOf(c ClassID) Type     { return Type{Scalar: ObjectViewOf, Class: c} }
func InstanceOf(c ClassID) Type { return Type{Scalar: ObjectInstanceOf, Class: c} }

func IsObject(t Type) bool {
	return t.Scalar == Object || t.Scalar >= ObjectDeclaredAs && t.Scalar <= ObjectInstanceOf
}

func ObjectValue(t Type) bool { return IsObject(t) && t.Form == Value }

// BorrowedObjectOperand returns the source owner of a proof or raw declaration.
func BorrowedObjectOperand(in, previous Instruction) ValueID {
	if in.Op == OpTry && len(in.Args) == 1 && in.Args[0] == previous.ID {
		in = previous
		if in.Op == OpClassCheck || in.Op == OpInterfaceCheck || in.Op == OpRequireNonNothing {
			if len(in.Args) == 1 {
				return in.Args[0]
			}
		}
	}
	if in.Op == OpObjectUnchecked && len(in.Args) == 1 {
		return in.Args[0]
	}
	return 0
}

func RawObjectReference(t Type) bool {
	return t.Form == Reference && (t.Scalar == Object || t.Scalar == ObjectDeclaredAs)
}

func ObjectWidens(from, to Type) bool {
	if !ObjectValue(from) || !ObjectValue(to) || from == to {
		return false
	}
	return to.Scalar == Object || from.Class == to.Class && from.Scalar > to.Scalar
}

// IsResult reports whether t has an error alternative, independently of whether
// its success payload is a value or a reference.
func (t Type) IsResult() bool { return t.Form&Result != 0 }

// ResultOf wraps a value or reference type in the error channel.
func ResultOf(t Type) Type {
	t.Form |= Result
	return t
}

// SuccessType removes only the error channel, preserving a borrowed reference.
func SuccessType(t Type) Type {
	t.Form &^= Result
	return t
}

// StringValueType is the source-language value exposed by a fixed String read.
// The actual width conversion remains explicit in executable IR.
func StringValueType(t Type) Type {
	if t.Scalar == FixedString {
		t.Scalar, t.StringLength = String, 0
	}
	return t
}

func (t Type) String() string {
	if t.Scalar == CallNames || t.Scalar == CallFrame || t.Scalar == InvocationCapture {
		name := map[Scalar]string{CallNames: "CallNames", CallFrame: "CallFrame", InvocationCapture: "InvocationCapture"}[t.Scalar]
		if t.IsResult() {
			return "Result<" + name + ">"
		}
		return name
	}
	if t.Scalar == COMPointer {
		return "com_pointer"
	}
	if t.Scalar == VariantSlotRef {
		if t.IsResult() {
			return "Result<VariantSlotRef>"
		}
		return "VariantSlotRef"
	}
	if t.Scalar == RetireStatus {
		if t.IsResult() {
			return "Result<RetireStatus>"
		}
		return "RetireStatus"
	}
	names := [...]string{"invalid", "Void", "Boolean", "Byte", "Integer", "Long", "Single", "Double", "String", "Variant", "Boolean()", "Byte()", "Integer()", "Long()", "Single()", "Double()", "String()", "Variant()", "element<Boolean>", "element<Byte>", "element<Integer>", "element<Long>", "element<Single>", "element<Double>", "element<String>", "element<Variant>", "enumerator"}
	name := "invalid"
	if int(t.Scalar) < len(names) {
		name = names[t.Scalar]
	}
	if t.Scalar == Record || t.Scalar == ArrayRecord || t.Scalar == ElementRecord || t.Scalar == Receiver {
		name = fmt.Sprintf("UDT@%d", t.Record)
		if t.Scalar == ArrayRecord {
			name += "()"
		}
		if t.Scalar == ElementRecord {
			name = "element<" + name + ">"
		}
		if t.Scalar == Receiver {
			if t.Record == 0 {
				name = "Variant"
			}
			name = "receiver<" + name + ">"
		}
	}
	if t.Scalar == GosubAddress {
		name = "gosub_address"
	}
	if t.Scalar == ExternalHandle {
		name = "external_handle"
	}
	if t.Scalar == AnsiBstr {
		name = "ansi_bstr"
	}
	if t.Scalar == DispatchRef {
		name = "dispatch_ref"
	}
	if t.Scalar == ArrayReader {
		name = "array_reader"
	}
	if t.Scalar == DeclareRecordResult {
		name = fmt.Sprintf("declare_record_result<%d>", t.Record)
	}
	if t.Scalar == StringView {
		name = "StringView"
	}
	if t.Scalar == BorrowedVariantHeader {
		return "BorrowedVariantHeader"
	}
	if t.Scalar == StringLiteral {
		name = "StringLiteral"
	}
	if t.Scalar == FixedString {
		name = fmt.Sprintf("FixedString<%d>", t.StringLength)
	}
	if t.Scalar == ArrayString && t.StringLength != 0 {
		name = fmt.Sprintf("FixedString<%d>()", t.StringLength)
	}
	if t.Scalar == ElementString && t.StringLength != 0 {
		name = fmt.Sprintf("element<FixedString<%d>>", t.StringLength)
	}
	if t.Scalar == Object {
		name = "Object"
	} else if IsObject(t) {
		kind := [...]string{"ObjectDeclaredAs", "ObjectViewOf", "ObjectInstanceOf"}[t.Scalar-ObjectDeclaredAs]
		name = fmt.Sprintf("%s<class %d>", kind, t.Class)
	}
	if t.Scalar == LongLong {
		name = "LongLong"
	}
	if t.Scalar == LongPtr {
		name = "LongPtr"
	}
	if t.Scalar >= ArrayLongLong && t.Scalar <= ElementLongPtr {
		name = [...]string{"LongLong()", "LongPtr()", "element<LongLong>", "element<LongPtr>"}[t.Scalar-ArrayLongLong]
	}
	if t.Scalar == ArrayObject {
		name = "Object()"
		if t.Class != 0 {
			name = fmt.Sprintf("class@%d()", t.Class)
		}
		if t.Builtin != 0 {
			name = fmt.Sprintf("builtin@%d()", t.Builtin)
		}
	}
	if t.Scalar == ElementObject {
		name = "element<Object>"
	}
	if t.Scalar >= Date && t.Scalar <= ElementCurrency {
		name = [...]string{"Date", "Currency", "Date()", "Currency()", "element<Date>", "element<Currency>"}[t.Scalar-Date]
	}
	if SuccessType(t).Form == Reference {
		name = "ref<" + name + ">"
	}
	if t.IsResult() {
		return "Result<" + name + ">"
	}
	return name
}

type Effects uint16

const (
	MayRaise Effects = 1 << iota
	WritesStorage
	CallsExternal
	ReadsAmbientErr
	WritesAmbientErr
	ManagesLifetime   // Acquires/releases owned values and descriptor locks, including on errors.
	ReadsFileState    // Observes the runtime file-number table or cursor.
	WritesFileState   // Changes file associations, cursor or external file contents.
	ReadsClock        // Observes a host clock (elapsed or local wall time); never a pure/commonable read.
	ReadsRandomState  // Observes the runtime thread's shared Rnd sequence.
	WritesRandomState // Advances or reseeds the shared Rnd sequence.
	Synchronizes      // Observes/publishes shared state through an atomic flag.
)

// Source retains half-open UTF-8 byte positions, and optional syntax provenance.
// Node belongs to the immutable checked snapshot; consumers must not mutate it.
type Source struct {
	FileName string
	Range    core.TextRange
	Node     *ast.Node
}

type ProcedureID uint32
type StatementID uint32
type SlotID uint32
type ValueID uint32
type ScopeID uint32
type RecordID uint32
type GlobalID uint32
type ClassID uint32
type ExternalID uint32

type ObjectFixture struct {
	ProgID   string
	Factory  ProcedureID
	Manifest string
	Source   Source
}

type Program struct {
	FormattingDialect          vbaformat.Dialect // Static source language, independent of locale and native target.
	Locales                    []vbalocale.Table // Immutable compile-in locale definitions.
	Locale                     LocaleRef         // Default resolved source selection; operation attributes are authoritative.
	SystemLocaleFrom           []string          // Startup chain, ending in a fixed fallback; nil uses env,os,iso.
	CurrencyLongLongCompatible bool              // Opt in to the captured VBA/OleAut32 conversion bugs.
	PointerBits                int               // 0 preserves the original 64-bit model; otherwise 32 or 64.
	ObjectFixtures             []ObjectFixture
	Name                       string
	Procedures                 []*Procedure       // Stable source order; IDs are one-based slice indices.
	Records                    []RecordDefinition // Nominal field shapes, independent of native layout.
	Globals                    []Global
	Classes                    []ClassDefinition
	Externals                  []ExternalProcedure // Declare signatures, without executable bodies or ABI lowering.
	CompareOptions             []CompareOption     // Explicit module modes; absent modules use Binary.
}

// Classes describe nominal object types. Native classes also describe a
// concrete layout and the views embedded in its instances.
type ClassDefinition struct {
	NativePrefix          string   // C-owned trailing state; compiled fields and dispatch remain ordinary.
	NativeIID             [16]byte // Optional stable native dispatch-interface identity.
	ID                    ClassID
	Name                  string
	Source                Source
	Fields                []RecordField
	Members               []ProcedureID
	Initialize, Terminate ProcedureID
	Interfaces            []InterfaceImplementation
	Events                []EventDefinition // Declaration order defines one-based columns.
	EventHandlers         []EventHandler
	COM                   *COMClass // Imported, dispatch-capable reference; never a native allocation.
	COMEvents             *COMEventABI
	Sealed                bool // Every selected view is an exact native instance.
}

// Zero IID requests a compiler-generated outgoing IID for a native export.
type COMEventABI struct {
	IID     [16]byte
	Version uint32
}
type COMClass struct {
	IID, CLSID  [16]byte // Windows GUID memory byte order; zero CLSID is noncreatable.
	VTableSlots uint16   // Full native COM vtable size when the reference supplies it.
}

type InterfaceImplementation struct {
	Class       ClassID
	Methods     []InterfaceMethod
	EventSource bool // The host forwards events through this interface view.
}

type InterfaceMethod struct{ Declaration, Implementation ProcedureID }

type InvocationKind uint8

const (
	InvokeMethod InvocationKind = 1 << iota
	InvokeGet
	InvokeLet
	InvokeSet
	InvokeDiscard     // Statement invocation; a Sub result is permitted.
	InvokeParentheses // o.F(...) = x, which can assign to the result of F.
)

// Invocation metadata is shared by native adapters and deterministic libraries.
// Default procedures materialize a constant in private parameter storage.
type InvocationParameter struct {
	Name                        string
	Type                        Type
	Class                       ClassID
	Builtin                     uint8
	ByRef, Optional, ParamArray bool
	Default                     ProcedureID
}
type InvocationSignature struct {
	MethodGet            bool   // Accept both METHOD and PROPERTYGET for this value member.
	MissingArgumentError bool   // Report 450 rather than 449 for missing required arguments.
	MemberID             *int32 // Explicit VB_UserMemId; nil requests an automatic DISPID.
	Name                 string
	Kind                 InvocationKind
	Default              bool
	Enumeration          bool // DISPID_NEWENUM (-4); independent of the source member name.
	Parameters           []InvocationParameter
}

// Global owns project-lifetime storage. Procedure slots may alias it, but do
// not initialize or release it on procedure entry/exit.
type Global struct {
	Atomic    bool // Sequentially consistent scalar accesses; no ordinary aliases.
	ID        GlobalID
	Name      string
	Type      Type
	Source    Source
	Bounds    []ArrayBound
	AutoNew   uint8 // Virtual class kind; zero means ordinary Nothing initialization.
	AutoClass ClassID
}

type RecordDefinition struct {
	// ANSIOf identifies compiler-generated foreign storage for this native UDT.
	ANSIOf RecordID
	// ByteWidth identifies an inline byte buffer used for a fixed ANSI String.
	ByteWidth uint32
	// PlainData guarantees inline storage without managed fields, recursively.
	// Lowering supplies the checked classification; false is conservative for
	// hand-built IR. Verify rejects unsupported true claims.
	PlainData bool
	ID        RecordID
	Name      string
	Source    Source
	Fields    []RecordField
}
type RecordField struct {
	MemberID   *int32 // Class field's explicit VB_VarUserMemId, if present.
	WithEvents bool   // Class event-source field; requires a specific event-producing Class.
	Name       string
	Type       Type
	Source     Source
	Bounds     []ArrayBound // Nonempty for a fixed array field; empty for dynamic arrays.
	AutoClass  ClassID
	AutoNew    uint8
	Class      ClassID // Declared nominal object constraint, independent of lazy creation.
	Builtin    uint8
	Public     bool
}
type ArrayBound struct{ Lower, Upper int32 }

type SlotKind uint8

const (
	Local SlotKind = iota
	Parameter
	FunctionResult
	Temporary
	LoopState   // Persistent loop/Select captures across regions; released on replacement/exit.
	GlobalAlias // Non-owning alias of Program.Globals[Global-1].
)

// Activation slots are allocated on entry; GlobalAlias reuses project storage.
// Non-parameter activation slots have the language's zero
// initial value. A ByVal parameter is a local copy; ByRef aliases caller storage.
// Numeric slots need no cleanup. Non-ByRef String/Variant slots own their current value
// and are released on procedure exit. Globals have independent project ownership;
// Static locals use GlobalAlias slots or checked instance-field references,
// leaving their ownership with the project or containing object.
type Slot struct {
	Bounds     []ArrayBound // Declared fixed local geometry; global aliases use Global.Bounds.
	ParamArray bool         // A borrowed call-specific array of Variant parameter bindings.
	AutoNew    uint8
	AutoClass  ClassID
	Global     GlobalID // Nonzero exactly for GlobalAlias slots.
	ID         SlotID
	Name       string
	Type       Type
	Kind       SlotKind
	ByRef      bool
	Source     Source
}

type RecordConversion struct {
	Record RecordID
	Mode   string // check, encode, decode, prepare or publish; generated ordinary procedure.
}

type Procedure struct {
	NativeSymbol     string // Declaration-only member using the typed C runtime ABI.
	RecordConversion *RecordConversion
	COMPublic        *COMPublic
	COMReceiver      *COMReceiver         // Private foreign-envelope entry; explicit HRESULT CFG and owner cleanup.
	Sender           EventID              // Synthesized COM event sender; borrowed parameters, called only through its runtime thunk.
	COMMember        *COMMember           // Imported signature, invoked through its class IID.
	Invocation       *InvocationSignature // Public native member contract, nil for private members.
	Class            ClassID              // Zero for standard-module procedures.
	Receiver         SlotID               // Read-only first parameter of an instance member.
	ID               ProcedureID
	Name             string // Qualified module.procedure name, not a native linkage name.
	Source           Source
	ReturnType       Type // Language return type; effects and Result ABI are separate.
	Parameters       []SlotID
	Slots            []Slot
	ResultSlot       SlotID // Zero for Sub; otherwise the default-initialized result variable.
	Statements       []*Statement
	Effects          Effects
	Scopes           []Scope // Resource scopes, independent of binder lexical/flow metadata.
}
type COMMember struct {
	ID         int32
	Kind       InvocationKind
	VTable     *typelib.VTableMethod
	Parameters []typelib.Parameter
}

type Scope struct {
	ID          ScopeID
	Parent      ScopeID
	Cleanup     []SlotID // Managed loop resources to release on edges leaving this scope.
	KeepOnError bool     // Enumeration resources survive an inline Resume Next edge.
}

// A statement is a semantic recovery region. IDs are procedure-local and include
// separate colon-delimited statements. Retry reenters this region; Next names the
// following recovery region (zero at a procedure exit). Branch/Jump/Switch targets
// describe execution separately. Only default error propagation is supported.
type Statement struct {
	ID                  StatementID
	Source              Source
	Retry, Next         StatementID
	Instructions        []Instruction
	End                 End
	Cleanup             []ValueID // Owned managed values, in acquisition order; release in reverse on exits except Halt.
	Scope               ScopeID
	ErrorMode           int // 0 unchanged, 1 disable, 2 GoTo, 3 Resume Next, 4 reset active error.
	Handler             StatementID
	ReturnAddress       ValueID // GosubReturn consumes a successful OpGosubPop in this region.
	ResumeMode          int     // 0 retry, 1 next, 2 explicit label.
	ExplicitExit        bool    // Return from Exit Sub/Function/Property rather than fallthrough.
	Condition           ValueID // Branch condition defined in this region, of type Boolean.
	Target, FalseTarget StatementID
	Selector            ValueID      // Switch selector, an Integer/Long defined in this region.
	Cases               []SwitchCase // Unique integral values; Target is the default destination.
}

type SwitchCase struct {
	Value  int64
	Target StatementID
}

type End uint8

const (
	Continue End = iota
	Return       // Read the current ResultSlot, or return Void, wrapped in Ok.
	Jump
	Branch
	Switch // Semantic dispatch only; LLVM chooses comparisons, bit tests, or jump tables.
	Resume
	Gosub       // Push this region's Next continuation, then branch to Target without unwinding caller scopes.
	GosubReturn // Pop a continuation; unlike Return, this does not exit the procedure.
	Halt        // End execution of the native process without unwinding VBA state.
)

type Op uint16

const (
	OpInvalid Op = iota
	OpConstant
	OpLoad
	OpStore
	OpAddress
	OpConvert // Explicit conversion; String value/reference -> StringView borrows contents for an immediate pure chain.
	OpAdd
	OpSubtract
	OpMultiply
	OpNegate
	OpNot
	OpAnd
	OpOr
	OpXor
	OpEqual // Comparisons take matching operands and an optional reserved Long locale/mode (default zero).
	OpNotEqual
	OpLess
	OpLessEqual
	OpGreater
	OpGreaterEqual
	OpCall
	OpTry
	OpStringLiteral
	OpNullString
	OpConcat
	OpLen
	OpLenB
	OpStringFirstByte
	OpChrW
	OpMid
	OpMidCheck
	OpMidAssign
	OpLoadManaged
	OpStoreManaged
	OpBox
	OpUnbox
	OpVariantConstant
	OpVariantRef // Typed storage -> plain Automation Variant reference or BorrowedVariantHeader.
	OpVarType    // Like IsEmpty, IsNull and IsArray, a Result form looks at an object's default value.
	OpIsEmpty
	OpIsNull
	OpIsMissing
	OpArrayResize
	OpArrayIndex // InvocationCapture and Long, Integer, Byte or Variant indices -> Result<ElementVariant>.
	OpElementRef
	OpReadReference // Typed storage -> an owning value. Integer 1 keeps a Variant that refers to an array elsewhere.
	OpWriteReference
	OpArrayBound
	OpArrayErase
	OpIsArray
	OpReleaseElement // Element token or InvocationCapture -> Void; its later cleanup does nothing.
	OpCondition
	OpCheckInitialized
	OpForValue // Value, start, limit, step -> the value in the common type of the last three, for a Variant counter.
	OpForTest
	OpCheckDispatch // Integer index must be in 0..255, otherwise error 5.
	OpDivide        // Checked floating division. Optional ref<Double> receives IEEE value on division-by-zero failure.
	OpFieldRef      // Typed alias into a UDT reference or an owned UDT value snapshot.
	OpIntegerDivide
	OpModulo
	OpKeepElement
	OpWithCapture
	OpWithReference
	OpWithCheck
	OpErrRaise
	OpErrClear
	OpErrGet
	OpErrSet
	OpObjectNew
	OpObjectNull
	OpObjectEqual
	OpTestAssert
	OpObjectCheck
	OpGosubPush
	OpGosubPop
	OpParamArrayPack    // ref<Variant()> destination followed by Variant values or references.
	OpClassNew          // Construct an exact native instance or an imported selected view.
	OpClassCheck        // Borrow an exact native owner; Nothing raises 91.
	OpClassCast         // Select an owned class/interface reference, or canonical IUnknown when Class is zero.
	OpClassCastMove     // Select the same view as OpClassCast, transferring an owned operand on success.
	OpClassFieldRef     // Borrow storage from a live ObjectInstanceOf<Class>.
	OpObjectAutoLoad    // Read an object reference, lazily constructing Class or Integer built-in kind.
	OpInvocationCapture // Variant/ref<Variant> -> Result<InvocationCapture>; pin before later arguments.
	OpObjectValue       // Variant value/reference -> independent snapshot, following Integer default members, or with 0 all of them. With a receiver capture, one if that is an array.
	OpLibraryCall       // Catalog member with a verified prepared-argument contract.
	OpInterfaceCall     // Invoke Callee's contract on a selected view; Nothing raises 91.
	OpInterfaceCheck    // Borrow Class's selected view for the immediately following Try and InterfaceCall.
	OpObjectUnchecked   // Borrow an Object as ObjectDeclaredAs<Class> without selecting.
	OpObjectCopy        // Acquire an independent reference to a selected view.
	OpObjectMove        // Transfer ownership of an already selected view.
	OpRequireNonNothing // Borrow an exact sealed-class owner; Nothing raises 91.
	OpScalarLibrary     // Proven scalar operands; checked unboxed instructions/library algorithms.
	OpRadixView         // Integral -> StringView; Integer=8/16. Each instruction owns a distinct activation-local digit buffer.
	OpFileNumber        // Checked file-number expression, including its special error 52 mapping.
	OpFileOpen
	OpFileClose
	OpFileCloseAll
	OpFilePrint
	OpFileLineInput
	OpFileCheck
	OpFilePosition
	OpFileSeek
	OpFileGet
	OpFilePut
	OpFileWrite
	OpFileInput
	OpRaiseEvent        // Synchronous dispatch on the containing procedure's implicit Me receiver.
	OpFilePrintControl  // File number, Integer-prepared amount, control (0 zone, 1 Tab, 2 Spc).
	OpFileLock          // File number, first/last Long record or byte, flags (range=1, unlock=2).
	OpFileName          // Source and destination paths; never overwrite an existing destination.
	OpDebugPrint        // Variant display value, newline flag; host debug sink, not a numbered file.
	OpDebugPrintControl // Integer-prepared amount, kind (0 zone, 1 Tab, 2 Spc).
	OpFileReadText      // Input/InputB: Long count, Integer-prepared file number; Integer=1 selects byte count.
	OpStop              // Debugger break; execution can resume without clearing VBA state.
	OpBeep              // Host notification; no operands.
	OpTypeOf            // Variant snapshot; Class or Integer built-in kind (both zero selects Object).
	OpGraphics          // Host graphics syntax, retained through semantic IR only.
	OpAlignWidth        // Capture width from String/Variant storage; no Let coercion or callbacks.
	OpLSetString        // String, Long width -> left-aligned String snapshot.
	OpRSetString        // String, Long width -> right-aligned String snapshot.
	OpAddressOf         // Callee's foreign callback entry as LongPtr; binds its owning thread.
	OpEqv
	OpImp
	OpBootClockRead          // Result<LongLong>: unsigned nanoseconds since boot, including suspend.
	OpTickCount32            // LongLong nanoseconds -> low 32 bits of unsigned milliseconds, as Long.
	OpEnd                    // Abrupt process termination; only valid as the last instruction before Halt.
	OpPower                  // Double pair -> Double, or Variant pair -> Variant(Double or Null).
	OpLike                   // String pair -> Boolean, or Variant pair -> Variant(Boolean or Null).
	OpCallByName             // Object, String name, Long call type, then Variant values/views -> Variant.
	OpStrPtr                 // String/Variant storage plus String conversion temporary -> LongPtr to UTF-16 data.
	OpRTCCallByName          // Explicit compatibility import: Object, BSTR pointer, flags, ref<Variant()>, LCID.
	OpVarPtr                 // Native storage reference -> LongPtr, without loading or boxing.
	OpMoveMemory             // Explicit raw compatibility copy: destination/source LongPtr, LongPtr byte count; overlap allowed.
	OpObjPtr                 // Object value -> LongPtr, observing the stored interface pointer.
	OpEventStore             // Checked owner Object, value Object -> Result<Void>; Class/Field identify WithEvents storage.
	OpLSetBytes              // POD record reference, POD record value/reference -> Void; bounded overlapping byte copy.
	OpZeroMemory             // destination LongPtr, LongPtr byte count -> Void.
	OpAnsiStringLength       // NUL-terminated byte address LongPtr -> Long; NULL -> 0.
	OpPerformanceCounter     // LongPtr to eight raw bytes -> Long BOOL; no Currency conversion.
	OpPerformanceFrequency   // LongPtr to eight raw bytes -> Long BOOL.
	OpLocalSystemTime        // LongPtr to eight consecutive 16-bit SYSTEMTIME fields -> Result<Void>.
	OpSleep                  // Long DWORD milliseconds -> Result<Void>.
	OpPrepareObjectArrayView // ref<Object array> -> Result<Void>; materialize the IID-only descriptor for a Variant alias.
	OpExternalAcquire        // External -> Result<ExternalHandle>; begin an activation, without marshalling.
	OpExternalInvoke         // ExternalHandle and prepared operands -> native result; captures LastDllError.
	OpExternalRelease        // ExternalHandle -> Void; clear its owning cell and release the DLL pin.
	OpExternalResolve        // ExternalHandle -> Result<Void>; resolve/pin after argument preparation.
	OpExternalCodePage       // ExternalHandle -> Long; the activation's captured ANSI code page.
	OpAnsiEncode             // StringView, Long code page -> Result<AnsiBstr>; optional fresh ref<String> output -> Result<Void>.
	OpAnsiDecode             // AnsiBstr, Long code page -> Result<String>; independent counted conversion.
	OpAnsiRelease            // AnsiBstr -> Void; clear and free its final owned pointer.
	OpDispatchRelease        // DispatchRef -> Void; guarded release of its owning cell.
	OpArrayAllocateLike      // ref<T()> -> Result<T()>; fresh storage with the source geometry. Integer selects SDK VARTYPE metadata (-1 for ordinary native storage).
	OpArrayLength            // ref<T()> -> LongLong; flat element count (NULL is zero).
	OpArrayFlatRef           // ref<T()>, LongLong index -> ref<T>; compiler-bounded flat access, no added lock.
	OpArrayIsFixed           // ref<T()> -> Boolean; fixed/borrowed storage binding.
	OpArrayReader            // ref<T()> owned snapshot, ref<T()> binding -> Result<ArrayReader>; transfer storage and materialize a fixed reader if needed.
	OpArrayReaderSlot        // ArrayReader -> ref<T()>; mutable foreign descriptor slot.
	OpArrayReaderSource      // ArrayReader -> ref<T()>; retained fixed backing or final dynamic slot.
	OpArrayReaderRelease     // ArrayReader -> Void; guarded descriptor/backing cleanup.
	OpStaticLen              // Record reference/value -> Long; nominal unpadded size of its declared type.
	OpStaticLenB             // Record reference/value -> Long; target-dependent native size of its declared type.
	OpPointerSize            // No operands -> Integer/Long; target pointer width in bytes.

	OpAnsiFixedEncode // ref<byte buffer>, ref<FixedString>, codepage -> Result<Void>.
	OpAnsiFixedDecode // ref<FixedString>, ref<byte buffer>, codepage -> Result<Void>.
	OpForeignExport   // ref<Variant/Object/array> -> fresh SDK field owner.
	OpForeignImport   // ref<Variant/Object/array> -> fresh native field owner.

	OpDeclareRecordResultPrepare // ExternalHandle -> Result<DeclareRecordResult<T>>; before argument preparation.
	OpDeclareRecordResultImport  // invoked result owner -> Result<Record>; after complete publication.
	OpDeclareRecordResultRelease // result owner -> Void; after argument cleanup, before DLL release.

	// Checked, nonowning access to a typed array element. A dynamic provider
	// must be promoted with ArrayRefAcquire before its reference or projections
	// span storage replacement or user-code execution. Integer=1 identifies
	// declared fixed storage, which never acquires a guard.
	OpArrayLocateRef        // ref<typed array>, Long subscripts -> Result<ref<T>>; errors 9/10, no lock or cleanup.
	OpArrayRefAcquire       // ref<T> from locate_ref -> Result<element<T>>; protect its captured allocation.
	OpObjectExchange        // ref<Object/prepared Variant>, owned Object (or Nothing) -> owned Object; publish without releasing.
	OpObjectRelease         // owned Object -> Result<Void>; consume before releasing, at this instruction; raises a teardown's field cleanup error.
	OpRetireReference       // Managed reference -> Result<RetireStatus>; retire the live owner in place.
	OpRequireUnlocked       // RetireStatus or borrowed array reference -> Result<Void>; require unlocked, without retiring the array.
	OpInstallMove           // ref<T>, owned T -> Void; publish after checked retirement without dropping again.
	OpSkipIfSameReference   // ref<Record>, ref<Record> -> Void; equal addresses complete this recovery region normally.
	OpPrepareRecord         // Native records -> Result<Record>; copy before/after retirement.
	OpPrepareObjectExchange // ref<owning Variant> -> Result<RetireStatus>; keep Object, otherwise retire and establish Object Nothing.
	// Dynamic language assignment through a Variant binding. The prepared RHS
	// may be consumed on success, or remain owned when copied. Failure
	// never consumes it. The RHS has no subsequent use except region cleanup;
	// the backend disarms that cleanup only when the helper reports consumption.
	OpLetByRefVariant         // ref<Variant>, scalar/String/Variant -> Result<Void>.
	OpSetByRefVariant         // ref<Variant>, Object/validated Object Variant -> Result<Void>; static carrier selects P-code ordering.
	OpDeclareRecordArrayCheck // ref<Record()> -> Result<Void>; declaration-only foreign layout eligibility.
	OpBorrowVariantHeader     // Scalar/String/Object/Variant value or storage -> BorrowedVariantHeader; borrowed payload, no conversion.
	OpPrepareCallValue        // ref<Variant> -> Result<Variant>; optional owner plus an activation-local borrowed header. Integer 1 follows one default member of an object.
	OpCallValueHeader         // Successful OpPrepareCallValue owner -> BorrowedVariantHeader; no copy or ownership transfer.
	OpDispatchInvoke          // DispatchRef sink, Event and headers (or VariantSlotRef resources) -> Long HRESULT; raises nothing.
	OpArrayCell               // ref<T()> -> ref<T()>; dynamic slot or a frame cell naming the fixed descriptor.
	OpVariantSlotRef          // ref<Variant> -> Result<VariantSlotRef>; stable storage until release.
	OpVariantSlotPublish      // VariantSlotRef -> Result<Void>; check a dynamic array view.
	OpVariantSlotRelease      // VariantSlotRef -> Void; guarded cleanup on every path.
	OpObjectSlotCheck         // ref<Object> -> owned copy of the rebound slot; clear incompatible output.
	OpArrayCheck              // ref<T()> -> Result<Void>; constant-time element check, clear incompatible output.
	OpCOMArgument
	OpCOMHeaderTag
	OpCOMHeaderPointer
	OpCOMHeaderPayload
	OpCOMPointerReference
	OpCOMReferencePointer
	OpCOMPointerRead
	OpCOMVariantIndirect
	OpCOMScalarSource
	OpCOMArrayInputCheck
	OpCOMVariantImport
	OpCOMInterfaceQuery
	OpCOMInterfacePublish
	OpCOMDispatchImport
	OpCOMDispatchExport
	OpCOMObjectConstraint
	OpCOMObjectRetain
	OpCOMScalarConvert
	OpCOMStatusHRESULT
	OpCOMHandlerInvoke
	OpCOMClear
	OpCOMSetArgument
	OpCOMObjectSelect     // Select a raw owned frame cell into selected storage, consuming it on success.
	OpCOMHeaderLong       // Borrowed header -> Long payload, used after a VT_ERROR test.
	OpCOMArgumentPointer  // PUBLIC declaration index -> nullable incoming header pointer.
	OpCOMResultPointer    // PUBLIC caller's nullable result storage.
	OpCOMParamArrayPack   // Owned Variant() cell, declaration index -> HRESULT; records rejected extra index.
	OpCOMMemberStatus     // Native member status -> Void; snapshot before publication/cleanup.
	OpCOMResultMove       // Fresh Variant cell, native result cell -> Void; move with the declared tag.
	OpCOMResultPublish    // Owned Variant cell -> Void; consume into the PUBLIC caller's result.
	OpCOMMissingValue     // Fresh Variant cell -> Void; initialize VT_ERROR/PARAMNOTFOUND.
	OpPrepareVariantSet   // Variant -> Result<Variant>; independent DISPATCH/UNKNOWN Set source, preserving its tag.
	OpCallQuery           // InvocationCapture/Object -> Result<DispatchRef>; acquire the call target or NULL for an array application. Integer 1 marks an index.
	OpCallNames           // DispatchRef -> Result<CallNames>; one source-case GetIDsOfNames.
	OpCallInvoke          // DispatchRef, captured receiver, optional CallNames, ordered headers -> CallFrame.
	OpCallFailure         // DispatchRef, CallFrame -> Result<Void>; publish HRESULT/immediate EXCEPINFO into Err.
	OpCallResult          // CallFrame -> Variant; consume the raw result without dereferencing.
	OpCallRelease         // CallFrame -> Void; clear raw result and exception.
	OpCallLet             // Owned raw Variant -> Result<Variant>; follows Integer default members, or with 0 all of them, retaining reference headers.
	OpCallConvert         // Raw Variant -> Result<scalar/Object>; measured CALL result coercion.
	OpCallArgument        // Variant -> Result<Variant>; exact scalar VARTYPE from a type library.
	OpCallBorrowReference // ref<numeric/String/Variant> -> BorrowedVariantHeader; capture a raw foreign reference without retaining its array provider.
	OpCallVariantSlotRef  // ref<Variant> -> Result<VariantSlotRef>; CALL exposes a forwarded typed view directly.
	OpVTableInvoke        // Selected COM interface and typed operands -> native result or checked HRESULT result.
	OpVTableVariantOut    // ref<Variant> -> Result<ref<Variant>>; resolve and clear a native output cell.
	OpEachArray           // ref<T()> -> Result<Void>; lock a typed array in Slot.
	OpEachAdopt           // Object/Variant -> Result<Void>; adopt a member's enumerator.
	OpEachAcquire         // Object/ref<Variant> -> Result<Void>; dynamic receiver acquisition. Integer 1 admits only objects.
	OpEachNext            // ref<Variant> -> Result<Boolean>; clear then fetch.
	OpEachObjectNext      // ref<Object> -> Result<Boolean>; Class/Integer constrain the counter.
	OpEachClear           // ref<Variant> -> Result<Void>; clear a true Variant counter.
	OpEachIndex           // Slot -> Result<LongLong>; 92 for an inactive loop.
	OpEachCount           // Slot -> LongLong; locked array's element count.
	OpEachElement         // Slot, index -> ref<T>; statically typed, locked flat element.
	OpEachAdvance         // Slot -> Void; increment the array index.
	OpEachObjectCheck     // Object -> Result<Void>; 424 for Nothing.
	OpEachUnknown         // Object -> Result<Void>; an IUnknown receiver is not enumerable (13).
	OpEachMissing         // Object -> Result<Void>; 424 for Nothing, otherwise 438.
	OpEachSourceRelease   // ref<Variant> -> Void; keep an array temporary, release an object source.
	OpUnknownReference    // Raw Variant -> Result<Object>; preserve an IUnknown reference without QI.
	OpBorrowRecord        // Owned record value -> borrowed reference to its region-local storage.
	OpErrorResult         // Constant language error -> Result<Void>; no allocation or ambient Err mutation.
	OpDecimalConstant     // Immutable Variant Decimal, exact coefficient/scale.
	OpFloatAssign         // ref<Single/Double/Date>, floating/Variant -> Result<Void>; implicit stores.

)

// CopyPreserving selects preparation before retirement, followed by compatible
// disposal of the destination. The default native record path retires first.
const CopyPreserving int64 = 1

func (o Op) String() string {
	if o == OpDecimalConstant {
		return "decimal_constant"
	}
	if o == OpFloatAssign {
		return "float_assign"
	}
	switch o {
	case OpErrorResult:
		return "error_result"
	case OpBorrowRecord:
		return "borrow_record"
	case OpAnsiFixedEncode:
		return "ansi_fixed_encode"
	case OpAnsiFixedDecode:
		return "ansi_fixed_decode"
	case OpForeignExport:
		return "foreign_export"
	case OpForeignImport:
		return "foreign_import"
	}
	if EachOperation(o) {
		return eachOpNames[o-OpEachArray]
	}
	if o == OpUnknownReference {
		return "unknown_reference"
	}
	if o >= OpCallQuery && o <= OpCallVariantSlotRef {
		return [...]string{"call_query", "call_names", "call_invoke", "call_failure", "call_result", "call_release", "call_let", "call_convert", "call_argument", "call_borrow_reference", "call_variant_slot_ref"}[o-OpCallQuery]
	}
	if COMPublicOperation(o) {
		return comPublicOpNames[o-OpCOMHeaderLong]
	}
	if COMReceiverOperation(o) {
		return comReceiverOpNames[o-OpCOMArgument]
	}
	switch o {
	case OpVTableInvoke:
		return "vtable_invoke"
	case OpVTableVariantOut:
		return "vtable_variant_out"
	case OpDispatchInvoke:
		return "dispatch_invoke"
	case OpArrayCell:
		return "array_cell"
	case OpVariantSlotRef:
		return "variant_slot_ref"
	case OpVariantSlotPublish:
		return "variant_slot_publish"
	case OpVariantSlotRelease:
		return "variant_slot_release"
	case OpObjectSlotCheck:
		return "object_slot_check"
	case OpArrayCheck:
		return "array_check"
	case OpBorrowVariantHeader:
		return "borrow_variant_header"
	case OpPrepareCallValue:
		return "prepare_call_value"
	case OpCallValueHeader:
		return "call_value_header"
	case OpDeclareRecordArrayCheck:
		return "declare_record_array_check"
	case OpLetByRefVariant:
		return "let_byref_variant"
	case OpSetByRefVariant:
		return "set_byref_variant"
	case OpPrepareObjectExchange:
		return "prepare_object_exchange"
	case OpPrepareVariantSet:
		return "prepare_variant_set"
	case OpSkipIfSameReference:
		return "skip_if_same_reference"
	case OpPrepareRecord:
		return "prepare_record"
	case OpRetireReference:
		return "retire_reference"
	case OpRequireUnlocked:
		return "require_unlocked"
	case OpInstallMove:
		return "install_move"
	}
	if o == OpObjectExchange {
		return "object_exchange"
	}
	if o == OpObjectRelease {
		return "object_release"
	}
	if o == OpArrayRefAcquire {
		return "array_ref_acquire"
	}
	if o == OpArrayLocateRef {
		return "array_locate_ref"
	}
	if o >= OpDeclareRecordResultPrepare && o <= OpDeclareRecordResultRelease {
		return [...]string{"declare_record_result_prepare", "declare_record_result_import", "declare_record_result_release"}[o-OpDeclareRecordResultPrepare]
	}
	if o == OpStaticLen {
		return "static_len"
	}
	if o == OpStaticLenB {
		return "static_lenb"
	}
	if o == OpPointerSize {
		return "pointer_size"
	}

	if o >= OpArrayAllocateLike && o <= OpArrayReaderRelease {
		return [...]string{"array_allocate_like", "array_length", "array_flat_ref", "array_is_fixed", "array_reader", "array_reader_slot", "array_reader_source", "array_reader_release"}[o-OpArrayAllocateLike]
	}

	if o == OpDispatchRelease {
		return "dispatch_release"
	}
	if o >= OpExternalAcquire && o <= OpAnsiRelease {
		return [...]string{"external_acquire", "external_invoke", "external_release", "external_resolve", "external_codepage", "ansi_encode", "ansi_decode", "ansi_release"}[o-OpExternalAcquire]
	}
	if o == OpPrepareObjectArrayView {
		return "prepare_object_array_view"
	}
	switch o {
	case OpZeroMemory:
		return "zero_memory"
	case OpAnsiStringLength:
		return "ansi_string_length"
	case OpPerformanceCounter:
		return "performance_counter"
	case OpPerformanceFrequency:
		return "performance_frequency"
	case OpLocalSystemTime:
		return "local_system_time"
	case OpSleep:
		return "sleep"
	}
	if o == OpLSetBytes {
		return "lset_bytes"
	}
	if o == OpEventStore {
		return "event_store"
	}
	if o == OpObjPtr {
		return "objptr"
	}
	if o == OpVarPtr {
		return "varptr"
	}
	if o == OpMoveMemory {
		return "move_memory"
	}
	if o == OpRTCCallByName {
		return "rtc_call_by_name"
	}
	if o == OpStrPtr {
		return "strptr"
	}
	if o == OpCallByName {
		return "call_by_name"
	}
	if o == OpPower {
		return "power"
	}
	if o == OpLike {
		return "like"
	}
	if o == OpEnd {
		return "end"
	}
	if o == OpBootClockRead {
		return "boot_clock_read"
	}
	if o == OpTickCount32 {
		return "tick_count32"
	}
	if o == OpEqv {
		return "eqv"
	}
	if o == OpImp {
		return "imp"
	}
	if o == OpAddressOf {
		return "address_of"
	}
	if o >= OpAlignWidth && o <= OpRSetString {
		return [...]string{"align_width", "lset_string", "rset_string"}[o-OpAlignWidth]
	}
	if o == OpGraphics {
		return "graphics"
	}
	if o == OpTypeOf {
		return "type_of"
	}
	if o == OpStop {
		return "stop"
	}
	if o == OpBeep {
		return "beep"
	}
	if o == OpFileReadText {
		return "file_read_text"
	}
	if o == OpDebugPrint {
		return "debug_print"
	}
	if o == OpDebugPrintControl {
		return "debug_print_control"
	}
	if o == OpFileName {
		return "file_name"
	}
	if o == OpFileLock {
		return "file_lock"
	}
	if o == OpFilePrintControl {
		return "file_print_control"
	}
	if o == OpRaiseEvent {
		return "raise_event"
	}
	if o == OpFileWrite {
		return "file_write"
	}
	if o == OpFileInput {
		return "file_input"
	}
	if o >= OpFilePosition && o <= OpFilePut {
		return [...]string{"file_position", "file_seek", "file_get", "file_put"}[o-OpFilePosition]
	}
	if o >= OpFileNumber && o <= OpFileLineInput {
		return [...]string{"file_number", "file_open", "file_close", "file_close_all", "file_print", "file_line_input"}[o-OpFileNumber]
	}
	if o == OpFileCheck {
		return "file_check"
	}
	if o == OpScalarLibrary {
		return "scalar_library"
	}
	if o == OpRadixView {
		return "radix_view"
	}
	if o == OpInterfaceCheck {
		return "interface_check"
	}
	if o == OpInterfaceCall {
		return "interface_call"
	}
	if o == OpLibraryCall {
		return "library_call"
	}
	if o == OpObjectAutoLoad {
		return "object_auto_load"
	}
	if o >= OpObjectUnchecked && o <= OpRequireNonNothing {
		return [...]string{"object_unchecked", "object_copy", "object_move", "require_non_nothing"}[o-OpObjectUnchecked]
	}
	if o == OpInvocationCapture {
		return "invocation_capture"
	}
	if o == OpObjectValue {
		return "object_value"
	}
	if o >= OpClassNew && o <= OpClassFieldRef {
		return [...]string{"class_new", "class_check", "class_cast", "class_cast_move", "class_field_ref"}[o-OpClassNew]
	}

	if o == OpGosubPush {
		return "gosub_push"
	}
	if o == OpGosubPop {
		return "gosub_pop"
	}
	if o == OpParamArrayPack {
		return "paramarray_pack"
	}
	if o >= OpObjectNew && o <= OpObjectCheck {
		return [...]string{"object_new", "nothing", "object_is", "test_assert", "object_check"}[o-OpObjectNew]
	}
	if o >= OpWithCheck && o <= OpErrSet {
		return [...]string{"with_check", "err_raise", "err_clear", "err_get", "err_set"}[o-OpWithCheck]
	}
	if o >= OpKeepElement && o <= OpWithReference {
		return [...]string{"keep_element", "with_capture", "with_reference"}[o-OpKeepElement]
	}
	if o >= OpIntegerDivide && o <= OpModulo {
		return [...]string{"integer_divide", "modulo"}[o-OpIntegerDivide]
	}
	if o == OpDivide {
		return "checked_divide"
	}
	if o == OpFieldRef {
		return "field_ref"
	}
	names := [...]string{"invalid", "constant", "load", "store", "address", "convert", "checked_add", "checked_subtract", "checked_multiply", "checked_negate", "not", "and", "or", "xor", "equal", "not_equal", "less", "less_equal", "greater", "greater_equal", "call", "try", "string", "null_string", "concat", "len", "lenb", "string_first_byte", "chrw", "mid", "mid_check", "mid_assign", "managed_load", "managed_store", "box", "unbox", "variant_constant", "variant_ref", "vartype", "is_empty", "is_null", "is_missing", "array_resize", "array_index", "element_ref", "read_reference", "write_reference", "array_bound", "array_erase", "is_array", "release_element", "condition", "check_initialized", "for_value", "for_test", "check_dispatch"}
	if int(o) < len(names) {
		return names[o]
	}
	return fmt.Sprintf("op(%d)", o)
}

type ErrorContinuation uint8

const (
	NoErrorContinuation  ErrorContinuation = iota
	Propagate                              // Deliver to activation policy, or propagate; preserve completed stores/calls.
	PropagateOutOfMemory                   // Propagate, mapping String allocation error 14 to error 7.
)

// Instructions evaluate in slice order. IDs name typed values within one region;
// no value may escape a region except through storage. A fallible instruction
// produces Result<T> and must be followed immediately by OpTry. Try's success
// continuation binds ID to T and executes the rest of this region. Its error
// continuation propagates the original error, skipping all pending instructions.
// Thus no extraction can run on the error alternative. Result<Void> calls also
// require Try. Stores have no result (ID zero), and occur only after successful Try.
// Region terminators provide the CFG; values cross region edges only in slots.
type Instruction struct {
	Locale        LocaleRef // Static selection, independent of SSA operands and compatibility.
	ExternalOrder []int     // OpExternalInvoke: parameter indices in source order; empty means declaration order.

	External    ExternalID         // ExternalAcquire/Resolve/Invoke; distinct from native procedures.
	Graphics    *GraphicsOperation // OpGraphics only; typed source-order operands in Args.
	Event       EventID            // OpRaiseEvent/OpDispatchInvoke; arguments use the event signature's order.
	Library     stdlib.MemberID    // OpLibraryCall or OpScalarLibrary catalog identity.
	Class       ClassID            // Nominal descriptor for class operations.
	Member      string             // Runtime member name, empty means the default member.
	Invocation  InvocationKind
	ID          ValueID
	Op          Op
	Type        Type
	Args        []ValueID // Calls use parameter order, after source-order evaluation; Declare appends ByVal String destinations.
	Slot        SlotID
	Callee      ProcedureID
	Integer     int64     // Typed literal, or the VARTYPE for OpCallArgument.
	TextCompare bool      // Comparisons and OpLike: Option Compare Text applies to String operands.
	Float       float64   // OpConstant with Single/Double type; Single is already rounded to binary32.
	Decimal     [4]uint32 // OpDecimalConstant: low/mid/high coefficient, scale | sign << 8.
	Effects     Effects
	Unchecked   CheckSet          // Checks left out; the verifier derives Effects without them.
	OnError     ErrorContinuation // Only OpTry may carry an error continuation.
	Source      Source
	Names       []string // OpTestAssert: explicit argument names, empty for positional.
	Units       []uint16 // OpStringLiteral, preserving embedded NUL and surrogate units.
	Ownership   Ownership
	Field       uint32 // OpFieldRef: zero-based field index in the receiver's nominal definition.
	// Moves has bit i set when Args[i] transfers ownership into this
	// instruction instead of being copied. A moved operand has no later use.
	// A successful store leaves no owners in the operand; a failed store leaves
	// it to region cleanup. Only OpStoreManaged and OpWriteReference can move.
	// OpWriteReference to a dynamic String requires its value operand to move.
	Moves uint64
}

// MovesArg reports whether Args[i] transfers ownership into the instruction.
func (in Instruction) MovesArg(i int) bool {
	return i >= 0 && i < 64 && in.Moves&(1<<uint(i)) != 0
}

// StoreMoveOperand is the operand position a store can take ownership of, or
// -1 for other operations.
func StoreMoveOperand(op Op) int {
	switch op {
	case OpStoreManaged:
		return 0
	case OpWriteReference:
		return 1
	}
	return -1
}

// ObjectConsumeOperand identifies the intrinsically consumed Object owner.
// These instructions do not use Moves. A failed cast leaves its owner to
// region cleanup.
// Exchange alone also accepts the ownerless OpObjectNull constant.
func ObjectConsumeOperand(op Op) int {
	switch op {
	case OpObjectExchange:
		return 1
	case OpObjectRelease, OpClassCastMove, OpObjectMove:
		return 0
	}
	return -1
}

// ConsumeOwnerOperand identifies an intrinsically consumed owner, without a
// Moves bit. InstallMove admits independently owned replacement values.
func ConsumeOwnerOperand(op Op) int {
	if op == OpInstallMove {
		return 1
	}
	if op == OpVariantSlotRelease || op == OpCallLet {
		return 0
	}
	return ObjectConsumeOperand(op)
}

// ConditionalConsumeOperand reserves an owner for a dynamic assignment. The
// original cleanup remains responsible whenever the helper leaves it owned.
func ConditionalConsumeOperand(op Op) int {
	if op == OpLetByRefVariant || op == OpSetByRefVariant {
		return 1
	}
	return -1
}

func ByRefVariantSource(t Type, set bool) bool {
	if t.Form != Value {
		return false
	}
	if set {
		return ObjectValue(t) || t == (Type{Scalar: Variant})
	}
	return t == (Type{Scalar: String}) || t == (Type{Scalar: Variant}) || NumericArrayElement(t) || Wide(t)
}

// StorableOwner identifies the value types a same-type store can consume.
func StorableOwner(t Type) bool {
	return t.Form == Value && (t == (Type{Scalar: String}) || t.Scalar == Record || Array(t))
}

// RetirableOwner identifies storage replaced by retirement and installation.
// Typed Object replacement instead exchanges and releases its displaced owner.
func RetirableOwner(t Type) bool {
	return StorableOwner(t) || t == (Type{Scalar: Variant})
}

// OwningArraySlot distinguishes typed descriptor slots from generic formals
// and ParamArray bindings, whose elements can expose adapted caller storage.
func OwningArraySlot(slot Slot) bool {
	if !Array(slot.Type) || slot.ParamArray {
		return false
	}
	if !slot.ByRef {
		return true
	}
	switch slot.Type.Scalar {
	case ArrayVariant:
		return false
	case ArrayObject:
		return slot.Type.Class != 0 || slot.Type.Builtin != 0
	}
	return true
}

type Ownership uint8

const (
	NoOwnership Ownership = iota // Unmanaged values, references, and unextracted Results.
	Immortal                     // String literals/null strings or Empty/Null/Missing; no cleanup required.
	Owned                        // An owned managed value/resource; listed in its region's Cleanup.
)

// Entry/exit ownership is part of the semantic contract. Every non-ByRef managed
// slot owns its value, except a ByVal String parameter whose mutable copy is
// owned by its caller. Synthesized SEND parameters borrow the raising activation.
// Other ByVal parameters acquire a copy; result slots transfer
// ownership on successful return. Error exits release owned slots and temporaries,
// preserving caller-owned ByRef storage and the original error. String stores
// acquire their new value before releasing the old one, including self-assignment.
// A store that moves its owned String operand installs that BSTR itself, so a
// temporary keeps its identity; other stores install an independent copy.
func EntryEffects(p *Procedure) Effects {
	if p.NativeSymbol != "" {
		return RaiseEventEffects
	}
	// Sender parameters borrow the raising activation.
	if !p.Sender.IsZero() {
		return 0
	}
	var effects Effects
	if UsesGosub(p) {
		effects |= ManagesLifetime
	}
	for _, s := range p.Slots {
		if s.Kind == Parameter && !s.ByRef && s.Type.Scalar == String {
			continue
		}
		if Managed(s.Type) && !s.ByRef && s.Kind != GlobalAlias {
			effects |= ManagesLifetime
			if s.Type.StringLength != 0 && s.Type.Scalar == String && s.Kind != Temporary && s.Kind != LoopState {
				effects |= MayRaise
			}
			if s.Kind == Parameter && (s.Type.Scalar == Variant || Array(s.Type)) {
				effects |= MayRaise
			}
		}
	}
	return effects
}

// CallEffects includes caller-owned parameter storage as well as the callee's
// body. A ByVal String copy may be reused from an owned argument snapshot or
// acquired separately; its final contents are always released by the caller.
func CallEffects(p *Procedure) Effects {
	effects := MayRaise | p.Effects
	for _, id := range p.Parameters {
		if id == 0 || int(id) > len(p.Slots) {
			continue
		} // Invalid signatures are diagnosed by Verify.
		slot := p.Slots[id-1]
		if !slot.ByRef && slot.Type.Scalar == String {
			effects |= ManagesLifetime
		}
	}
	return effects
}

func Managed(t Type) bool {
	return t.Form == Value && t.Scalar != CallNames && (IsObject(t) || t.Scalar == String || t.Scalar == Variant || Array(t) || Element(t) || t.Scalar == Enumerator || t.Scalar == Record || InternalResource(t))
}

// IntegralStorage reports whether every encoding of a value of type t is a
// valid language value, so reading or writing its storage through a reference
// cannot fail. Single, Double and Date storage can hold nonfinite encodings
// and keeps its checks.
func IntegralStorage(t Type) bool {
	if t.Form != Value {
		return false
	}
	switch t.Scalar {
	case Boolean, Byte, Integer, Long, LongLong, LongPtr, Currency:
		return true
	}
	return false
}

// InternalResource values own mutable cleanup cells, never language storage.
func InternalResource(t Type) bool {
	return t.Scalar == InvocationCapture || t.Scalar == CallNames || t.Scalar == CallFrame || t.Scalar == VariantSlotRef || t.Scalar == ExternalHandle || t.Scalar == AnsiBstr || t.Scalar == DispatchRef || t.Scalar == ArrayReader || t.Scalar == DeclareRecordResult
}

// NumericArrayElement is the existing Declare numeric-array profile. Wide
// integer arrays remain outside it; scalar wide parameters are independent.
func NumericArrayElement(t Type) bool {
	switch t.Scalar {
	case Boolean, Byte, Integer, Long, Single, Double, Currency, Date:
		return t == (Type{Scalar: t.Scalar})
	}
	return false
}

// MayInvokeTermination reports whether an instruction's lifetime management can
// invoke object termination. firstArg is its first operand's type, or Type{} if
// there is no operand. This is separate from ManagesLifetime: typed element
// guards own only descriptor locks. Dynamic ElementVariant tokens can also own
// a default-member result, so their release remains conservative.
func MayInvokeTermination(in Instruction, firstArg Type) bool {
	var token Type
	switch in.Op {
	case OpObjectCopy, OpObjectMove, OpVariantSlotRef, OpAnsiEncode, OpAnsiDecode, OpAnsiRelease, OpObjectExchange, OpInstallMove, OpRequireUnlocked, OpSkipIfSameReference:
		return false
	case OpObjectRelease, OpRetireReference, OpPrepareObjectExchange:
		return true
	case OpArrayIndex:
		return true // Captured receivers can invoke a default member.
	case OpArrayRefAcquire:
		return false
	case OpTry:
		token = in.Type
	case OpReleaseElement:
		token = firstArg
	default:
		return true
	}
	return !Element(token) || token.Scalar == ElementVariant
}

// RegionMayInvokeTermination covers normal cleanup of a verified statement's
// owned values and argument temporaries. Scope exits and activation/error
// cleanup may release additional owners and must be considered separately.
func RegionMayInvokeTermination(p *Procedure, s *Statement) bool {
	consumed := make(map[ValueID]bool)
	for _, in := range s.Instructions {
		if at := ConsumeOwnerOperand(in.Op); at >= 0 && at < len(in.Args) {
			consumed[in.Args[at]] = true
		}
	}
	for _, in := range s.Instructions {
		if in.Ownership == Owned && !consumed[in.ID] && (!Element(in.Type) || MayInvokeTermination(Instruction{Op: OpReleaseElement}, in.Type)) {
			return true
		}
	}
	for _, slot := range p.Slots {
		if slot.Kind == Temporary && Managed(slot.Type) && slot.Source.Range.ContainedBy(s.Source.Range) {
			return true
		}
	}
	return false
}

// Callback effects are conservative across erased native object references.
func TerminationEffects(program *Program) Effects {
	effects := EventConnectionEffects(program) &^ (MayRaise | WritesAmbientErr)
	for _, class := range program.Classes {
		if class.NativePrefix != "" {
			effects |= RaiseEventEffects &^ (MayRaise | WritesAmbientErr)
		}
		if id := class.Terminate; id != 0 && int(id) <= len(program.Procedures) && program.Procedures[id-1] != nil {
			effects |= program.Procedures[id-1].Effects &^ (MayRaise | WritesAmbientErr)
		}
	}
	return effects
}
func InitializationEffects(program *Program, id ClassID) Effects {
	if id == 0 || int(id) > len(program.Classes) {
		return 0
	}
	if program.Classes[id-1].COM != nil || program.Classes[id-1].NativePrefix != "" {
		return MayRaise | WritesStorage | CallsExternal | ReadsAmbientErr | WritesAmbientErr | ManagesLifetime | ReadsFileState | WritesFileState | ReadsClock | ReadsRandomState | WritesRandomState | Synchronizes
	}
	p := program.Classes[id-1].Initialize
	if p != 0 && int(p) <= len(program.Procedures) && program.Procedures[p-1] != nil {
		return program.Procedures[p-1].Effects
	}
	return 0
}

// CallValueDefault reports whether the preparation of a call value replaces an
// object with its default value.
func CallValueDefault(in Instruction) bool { return in.Op == OpPrepareCallValue && in.Integer != 0 }

func InvocationEffects(program *Program) Effects {
	effects := EventConnectionEffects(program)
	for _, p := range program.Procedures {
		if p != nil && p.Invocation != nil {
			effects |= p.Effects
			for _, a := range p.Invocation.Parameters {
				if a.Default != 0 && int(a.Default) <= len(program.Procedures) && program.Procedures[a.Default-1] != nil {
					effects |= program.Procedures[a.Default-1].Effects
				}
			}
		}
	}
	for _, class := range program.Classes {
		for _, field := range class.Fields {
			if field.Public {
				effects |= InitializationEffects(program, field.AutoClass)
			}
		}
	}
	return effects
}

func DefaultInvocationEffects(program *Program, in Instruction) Effects {
	if MayInvokeDefault(in) {
		return InvocationEffects(program)
	}
	return 0
}
func MayInvokeDefault(in Instruction) bool {
	if in.Effects&MayRaise == 0 {
		return false
	}
	switch in.Op {
	case OpFloatAssign:
		return in.Effects&ManagesLifetime != 0
	case OpSetByRefVariant:
		return true // A typed scalar view can require default-member conversion.
	case OpConvert:
		return Wide(in.Type) // Variant-to-wide conversion can select a default member.
	case OpLibraryCall:
		if in.Type.Scalar == StringView {
			return false
		}
		if in.Library == stdlib.TypeName || in.Library == stdlib.Choose || in.Library == stdlib.Array {
			return false
		}
		signature, ok := LookupLibraryCall(in.Library)
		if !ok {
			return false
		}
		if signature.Call == stdlib.SnapshotCall {
			return true
		}
		if signature.Call == stdlib.VariadicCall {
			return true
		}
		for i := 0; i < signature.Arity; i++ {
			if signature.ParameterType(i).Scalar == Variant {
				return true
			}
		}
		return false
	case OpPrepareCallValue:
		return CallValueDefault(in)
	case OpRTCCallByName, OpStrPtr, OpEachAcquire, OpCallByName, OpObjectValue, OpUnbox, OpCondition, OpForValue, OpForTest, OpLen, OpLenB, OpVarType, OpIsEmpty, OpIsNull, OpIsArray, OpFileNumber, OpFilePrint, OpFileWrite, OpDebugPrint:
		return true
	case OpAdd, OpSubtract, OpMultiply, OpDivide, OpIntegerDivide, OpModulo, OpConcat, OpNegate, OpNot, OpAnd, OpOr, OpXor, OpEqv, OpImp, OpPower, OpLike, OpEqual, OpNotEqual, OpLess, OpLessEqual, OpGreater, OpGreaterEqual:
		if in.Type.Scalar == Variant {
			return true
		}
	}
	return false
}

func Array(t Type) bool {
	return t.Scalar >= ArrayBoolean && t.Scalar <= ArrayVariant || t.Scalar == ArrayRecord || t.Scalar == ArrayDate || t.Scalar == ArrayCurrency || t.Scalar == ArrayObject || t.Scalar == ArrayLongLong || t.Scalar == ArrayLongPtr
}
func ScalarValue(t Type) bool {
	return t.Scalar >= Boolean && t.Scalar <= Variant || t.Scalar == Date || t.Scalar == Currency || t.Scalar == FixedString
}

// Binary Get/Put references retain their declared representation; Variant
// descriptors are a separate serialization profile.
func binaryFileType(t Type) bool {
	if t.Form != Reference || t.Record != 0 || t.Class != 0 || t.Builtin != 0 {
		return false
	}
	switch t.Scalar {
	case Boolean, Byte, Integer, Long, Single, Double, Currency, Date, String, FixedString, Variant:
		return true
	}
	if Array(t) {
		e := ElementType(t)
		e.Form = Reference
		return binaryFileType(e)
	}
	return false
}

func binaryFileRecord(t Type, records []RecordDefinition, depth int) bool {
	if t.Scalar != Record || t.Record == 0 || int(t.Record) > len(records) || t.Class != 0 || t.Builtin != 0 || depth > 256 {
		return false
	}
	for _, field := range records[t.Record-1].Fields {
		member := field.Type
		if Array(member) {
			member = ElementType(member)
		}
		if member.Scalar == Record {
			if !binaryFileRecord(member, records, depth+1) {
				return false
			}
		} else {
			member.Form = Reference
			if !binaryFileType(member) {
				return false
			}
		}
	}
	return true
}
func Floating(t Type) bool { return t.Scalar == Single || t.Scalar == Double }
func Element(t Type) bool {
	return t.Scalar >= ElementBoolean && t.Scalar <= ElementVariant || t.Scalar == ElementRecord || t.Scalar == ElementDate || t.Scalar == ElementCurrency || t.Scalar == ElementObject || t.Scalar == ElementLongLong || t.Scalar == ElementLongPtr
}
func ArrayOf(t Type) Type {
	if t.Scalar == String || t.Scalar == FixedString {
		return Type{Scalar: ArrayString, StringLength: t.StringLength}
	}
	if Wide(t) {
		return Type{Scalar: ArrayLongLong + t.Scalar - LongLong}
	}
	if IsObject(t) {
		return Type{Scalar: ArrayObject, Class: t.Class}
	}
	if t.Scalar == Date {
		return Type{Scalar: ArrayDate}
	}
	if t.Scalar == Currency {
		return Type{Scalar: ArrayCurrency}
	}
	if t.Scalar == Record {
		return Type{Scalar: ArrayRecord, Record: t.Record}
	}
	return Type{Scalar: ArrayBoolean + t.Scalar - Boolean}
}
func ElementOf(t Type) Type {
	if t.Scalar == String || t.Scalar == FixedString {
		return Type{Scalar: ElementString, StringLength: t.StringLength}
	}
	if Wide(t) {
		return Type{Scalar: ElementLongLong + t.Scalar - LongLong}
	}
	if IsObject(t) {
		return Type{Scalar: ElementObject, Class: t.Class}
	}
	if t.Scalar == Date {
		return Type{Scalar: ElementDate}
	}
	if t.Scalar == Currency {
		return Type{Scalar: ElementCurrency}
	}
	if t.Scalar == Record {
		return Type{Scalar: ElementRecord, Record: t.Record}
	}
	return Type{Scalar: ElementBoolean + t.Scalar - Boolean}
}
func ElementType(t Type) Type {
	if t.Scalar == ArrayString || t.Scalar == ElementString {
		if t.StringLength != 0 {
			return Type{Scalar: FixedString, StringLength: t.StringLength}
		}
		return Type{Scalar: String}
	}
	if t.Scalar == ArrayLongLong || t.Scalar == ElementLongLong {
		return Type{Scalar: LongLong}
	}
	if t.Scalar == ArrayLongPtr || t.Scalar == ElementLongPtr {
		return Type{Scalar: LongPtr}
	}
	if t.Scalar == ArrayObject || t.Scalar == ElementObject {
		if t.Class != 0 {
			return DeclaredAs(t.Class)
		}
		return Type{Scalar: Object}
	}
	if t.Scalar == ArrayDate || t.Scalar == ElementDate {
		return Type{Scalar: Date}
	}
	if t.Scalar == ArrayCurrency || t.Scalar == ElementCurrency {
		return Type{Scalar: Currency}
	}
	if t.Scalar == ArrayRecord || t.Scalar == ElementRecord {
		return Type{Scalar: Record, Record: t.Record}
	}
	if Array(t) {
		return Type{Scalar: Boolean + t.Scalar - ArrayBoolean}
	}
	if Element(t) {
		return Type{Scalar: Boolean + t.Scalar - ElementBoolean}
	}
	return Type{}
}

// UsesErrors enables the project-wide Err channel while handler policy remains
// activation-local. A failed Try updates Err only at its original source.
func UsesErrors(program *Program) bool {
	if program == nil {
		return false
	}
	for _, p := range program.Procedures {
		if p == nil {
			continue
		}
		if p.Effects&ReadsAmbientErr != 0 {
			return true
		}
		for _, s := range p.Statements {
			if s == nil {
				continue
			}
			if s.ErrorMode != 0 || s.End == Resume {
				return true
			}
			for _, in := range s.Instructions {
				if in.Effects&ReadsAmbientErr != 0 {
					return true
				}
				if in.Op == OpErrRaise || in.Op == OpErrClear || in.Op == OpErrGet || in.Op == OpErrSet {
					return true
				}
			}
		}
	}
	return false
}
func UsesFiles(program *Program) bool {
	if program != nil {
		for _, p := range program.Procedures {
			if p != nil && p.Effects&(ReadsFileState|WritesFileState) != 0 {
				return true
			}
		}
	}
	return false
}

// UsesRandom enables project cleanup for both direct calls and callback effects.
func UsesRandom(program *Program) bool {
	if program != nil {
		for _, p := range program.Procedures {
			if p != nil && p.Effects&(ReadsRandomState|WritesRandomState) != 0 {
				return true
			}
		}
	}
	return false
}

func ErrorPolicyEffects(s *Statement) Effects {
	var e Effects
	if s.ErrorMode != 0 {
		e |= WritesAmbientErr | WritesStorage | ManagesLifetime
	}
	if s.End == Return && s.ExplicitExit {
		e |= WritesAmbientErr | ManagesLifetime
	}
	if s.End == Resume {
		e |= WritesAmbientErr | MayRaise | ManagesLifetime
	}
	return e
}

// UsesGosub enables activation-owned resumption storage, independently of Err.
func UsesGosub(p *Procedure) bool {
	if p == nil {
		return false
	}
	for _, s := range p.Statements {
		if s == nil {
			continue
		}
		for _, in := range s.Instructions {
			if in.Op == OpGosubPush || in.Op == OpGosubPop {
				return true
			}
		}
	}
	return false
}
