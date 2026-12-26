package ir

import (
	"fmt"
	"math"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
)

type ExternalTypeKind uint8

const (
	ExternalValue     ExternalTypeKind = iota // An ordinary VBA scalar, object, or nominal UDT.
	ExternalAny                               // Declare-only unchecked argument type, not a VBA value.
	ExternalLongPtr                           // Pointer-sized signed integral.
	ExternalLongLong                          // Signed 64-bit integral; availability is target-dependent.
	ExternalInterface                         // Imported COM or project interface view.
)

// ExternalType preserves signature distinctions, including types outside the
// executable profile. Array is a parameter property, not a different element
// type. PtrSafe does not rewrite Long to LongPtr or select a calling convention.
type ExternalType struct {
	Kind  ExternalTypeKind
	Type  Type    // ExternalValue or ExternalInterface, in Value form without array/element wrappers.
	Class ClassID // Optional nominal constraint for an ordinary Object type.
}

func sameExternalType(a, b ExternalType) bool {
	return a.Kind == b.Kind && a.Class == b.Class && SameType(a.Type, b.Type)
}

// ExternalNativeType selects the executable Windows logical storage type.
// String and Variant parameters require their explicit adapters, never an
// unchecked private descriptor/payload. Records require ExternalParameterNativeType's
// recursive layout profile. Array parameters wrap a supported element type in
// ExternalParameterNativeType. Any requires a call-site specialization;
// COM interface arguments use the same pointer representation as COM method calls.
func ExternalNativeType(t ExternalType) (Type, bool) {
	if t.Kind == ExternalLongPtr {
		return Type{Scalar: LongPtr}, true
	}
	if t.Kind == ExternalLongLong {
		return Type{Scalar: LongLong}, true
	}
	if t.Kind == ExternalInterface && t.Class == 0 {
		return t.Type, t.Type == (Type{Scalar: Object}) || t.Type.Class != 0 && t.Type == DeclaredAs(t.Type.Class)
	}
	if t.Kind != ExternalValue || t.Class != 0 {
		return Type{}, false
	}
	switch t.Type.Scalar {
	case Object:
		return t.Type, t.Type == (Type{Scalar: Object})
	case Void, Boolean, Byte, Integer, Long, Single, Double, Currency, Date, String, Variant:
		return t.Type, t.Type.Form == Value
	case Record:
		return t.Type, t.Type.Form == Value && t.Type.Record != 0
	}
	return Type{}, false
}

// String results transfer an owned ANSI byte BSTR through the Declare adapter.
// Record results use the explicit Windows C aggregate return adapter.
// Variant results use the checked scalar/BSTR/IDispatch SDK aggregate return adapter.
// Object and COM interface results transfer one owned reference.
func ExternalResultType(t ExternalType, records []RecordDefinition) (Type, bool) {
	result, ok := ExternalNativeType(t)
	return result, ok && (result.Scalar != Record || externalRecordSupported(result, records))
}

// ExternalParameterNativeType selects executable Declare parameters. ByRef
// records contain supported scalars, managed fields, nested records and fixed
// inline arrays of those records (at most 64 distinct shapes). Runtime preparation validates the selected foreign
// representation independently; managed/packed records use owned proxies.
// Array parameters select direct Long/checked Variant-tree slots or owned scalar/BSTR SAFEARRAY proxies,
// or generic Object arrays converted through the explicit IDispatch bridge,
// or compatible typed record-data views. Explicit SDK record proxies require
// a host-supplied IRecordInfo contract at runtime.
// Variant parameters select scalar/BSTR/IDispatch VARIANT snapshots or ByRef proxies.
// Optional scalars, Strings and ByRef records use ordinary ABI operands.
func ExternalParameterNativeType(p ExternalParameter, records []RecordDefinition) (Type, bool) {
	t, ok := ExternalNativeType(p.Type)
	if !ok || t.Scalar == Void || p.ParamArray ||
		p.Optional && (p.Array || t.Scalar == Variant || IsObject(t)) ||
		p.Array && p.Type.Kind == ExternalInterface {
		return t, false
	}
	if p.Array {
		switch t.Scalar {
		case Boolean, Byte, Integer, Long, Single, Double, Currency, Date, String, Variant, Object:
			return ArrayOf(t), p.ByRef
		case Record:
			return ArrayOf(t), p.ByRef && externalRecordSupported(t, records)
		}
		return t, false
	}
	if t.Scalar != Record {
		return t, true
	}
	return t, p.ByRef && externalRecordSupported(t, records)
}

func externalRecordSupported(t Type, records []RecordDefinition) bool {
	states := make(map[RecordID]uint8)
	var supported func(Type) bool
	supported = func(t Type) bool {
		if t.Form != Value || t.Class != 0 && t.Scalar != ObjectDeclaredAs || t.Builtin != 0 {
			return false
		}
		if Array(t) {
			switch ElementType(t).Scalar {
			case Boolean, Byte, Integer, Long, Single, Double, Currency, Date, String, FixedString, Variant:
				return true
			}
			return false
		}
		if t.Scalar != Record {
			switch t.Scalar {
			case Boolean, Byte, Integer, Long, LongLong, LongPtr, Single, Double, Currency, Date, String, FixedString, Variant, Object, ObjectDeclaredAs:
				return t.Record == 0
			}
			return false
		}
		if t.Record == 0 || int(t.Record) > len(records) {
			return false
		}
		if state := states[t.Record]; state != 0 {
			return state == 2
		}
		if len(states) == 64 || len(records[t.Record-1].Fields) == 0 {
			return false
		}
		states[t.Record] = 1
		for _, field := range records[t.Record-1].Fields {
			if !validStringInfo(field.Type) || field.Type.Scalar == ArrayString && field.Type.StringLength != 0 && len(field.Bounds) == 0 {
				return false
			}
			if field.Type.Scalar == ArrayRecord {
				// Dynamic fields require an explicit host SAFEARRAY element
				// contract at runtime; inline fields retain their C array layout.
				if field.Type.Form != Value || !supported(ElementType(field.Type)) {
					return false
				}
				continue
			}
			if !supported(field.Type) {
				return false
			}
		}
		states[t.Record] = 2
		return true
	}
	return supported(t)
}

func Wide(t Type) bool { return t.Scalar == LongLong || t.Scalar == LongPtr }

// ExternalVariantViewType admits typed storage behind a Declare ByRef Variant
// header. Record values require IRecordInfo and are outside this view profile.
func ExternalVariantViewType(t Type) bool {
	if IsObject(t) {
		return RawObjectReference(t)
	}
	if t.Form != Reference || t.Class != 0 || t.Builtin != 0 || t.Record != 0 {
		return false
	}
	if Array(t) {
		element := ElementType(t)
		return element.Scalar != Record && !Wide(element) && element.StringLength == 0
	}
	return ScalarValue(t) && t.Scalar != Variant || Wide(t)
}

const ExternalCallEffects = MayRaise | WritesStorage | CallsExternal | ReadsAmbientErr | WritesAmbientErr | ManagesLifetime | ReadsFileState | WritesFileState | ReadsClock | ReadsRandomState | WritesRandomState | Synchronizes

func (t ExternalType) String() string {
	switch t.Kind {
	case ExternalAny:
		return "Any"
	case ExternalLongPtr:
		return "LongPtr"
	case ExternalLongLong:
		return "LongLong"
	case ExternalInterface:
		if t.Type == (Type{Scalar: Object}) {
			return "IUnknown"
		}
		return t.Type.String()
	case ExternalValue:
		if t.Class != 0 {
			return fmt.Sprintf("class@c%d", t.Class)
		}
		return t.Type.String()
	}
	return "invalid external type"
}

// ExternalProcedure describes a Declare Function/Sub. Class is lexical scope,
// not an implicit Me argument; class-scoped declarations must be private. Name
// is module-qualified, while Library and Alias preserve case-sensitive spelling.
// Empty Alias means the declared procedure name supplies the entry-point name.
type ExternalProcedure struct {
	ID         ExternalID
	Name       string
	Class      ClassID
	Public     bool
	PtrSafe    bool
	IsSub      bool
	Library    string
	Alias      string // Optional entry point or ordinal spelling, e.g. "#132".
	ReturnType ExternalType
	Parameters []ExternalParameter
	Source     Source

	// Concrete call-site specialization for As Any or typed ByVal overrides.
	// Zero/nil on source declarations.
	AnyOrigin   ExternalID
	AnyBindings []ExternalArgument
}

type ExternalParameter struct {
	Name       string
	Type       ExternalType
	ByRef      bool
	Array      bool
	Optional   bool
	ParamArray bool
	Default    *ExternalConstant // Evaluated and converted constant, nil for implicit defaults.
	Source     Source
}

// ExternalConstant is metadata, not an executable instruction or native value.
// Integer stores integral values and scaled Currency; Float stores Single,
// Double, or Date; Units stores UTF-16 String data, and NullString distinguishes
// a null String pointer from an allocated empty String. Variant constants with
// Integer 0/1 mean Empty/Null, and Object's zero payload means Nothing. Other
// Variant defaults retain their underlying scalar Type. Missing optional values
// are represented by a nil Default, not an invented source expression.
type ExternalConstant struct {
	Type       ExternalType
	Integer    int64
	Float      float64
	Units      []uint16
	NullString bool
	Source     Source
}

func validExternalType(t ExternalType, program *Program, checkType func(Type) bool, allowLocalInterface bool) bool {
	if t.Kind == ExternalInterface {
		_, ok := ExternalNativeType(t)
		return ok && checkType(t.Type) &&
			(allowLocalInterface || t.Type.Class == 0 || program.Classes[t.Type.Class-1].COM != nil)
	}
	if t.Kind != ExternalValue {
		return t.Kind >= ExternalAny && t.Kind <= ExternalLongLong && t.Type == (Type{}) && t.Class == 0
	}
	return checkType(t.Type) && t.Type.Form == Value && (ScalarValue(t.Type) || t.Type.Scalar == Void || t.Type.Scalar == Object || t.Type.Scalar == Record) && int(t.Class) <= len(program.Classes) && (t.Class == 0 || t.Type == (Type{Scalar: Object}))
}

func validExternalConstant(c ExternalConstant, program *Program, checkType func(Type) bool) bool {
	if !validExternalType(c.Type, program, checkType, false) || c.Type.Kind == ExternalAny {
		return false
	}
	if c.NullString && (c.Type != (ExternalType{Type: Type{Scalar: String}}) || len(c.Units) != 0) {
		return false
	}
	if c.Type.Kind == ExternalLongPtr || c.Type.Kind == ExternalLongLong {
		return math.Float64bits(c.Float) == 0 && len(c.Units) == 0 &&
			(c.Type.Kind != ExternalLongPtr || program.PointerBits != 32 || c.Integer >= math.MinInt32 && c.Integer <= math.MaxInt32)
	}
	t := c.Type.Type
	if t.Scalar == String {
		return c.Integer == 0 && math.Float64bits(c.Float) == 0
	}
	if len(c.Units) != 0 {
		return false
	}
	if Floating(t) || t.Scalar == Date {
		return c.Integer == 0 && !math.IsNaN(c.Float) && !math.IsInf(c.Float, 0) && (t.Scalar != Single || float64(float32(c.Float)) == c.Float)
	}
	if math.Float64bits(c.Float) != 0 {
		return false
	}
	if IsObject(t) {
		return c.Integer == 0
	}
	if t.Scalar == Variant {
		return c.Integer == 0 || c.Integer == 1
	}
	return fits(c.Integer, t)
}

func verifyExternals(program *Program, checkSource func(Source), checkType func(Type) bool, report func(Source, string, ...any)) {
	if len(program.Externals) == 0 {
		return
	}
	names := make(map[string]bool)
	for _, p := range program.Procedures {
		if p != nil {
			names[ast.SymbolNameKey(p.Name)] = true
		}
	}
	for _, g := range program.Globals {
		names[ast.SymbolNameKey(g.Name)] = true
	}
	for _, c := range program.Classes {
		for _, field := range c.Fields {
			names[ast.SymbolNameKey(c.Name+"."+field.Name)] = true
		}
	}
	for i, external := range program.Externals {
		checkSource(external.Source)
		if !validExternalSpecialization(program, external) {
			report(external.Source, "invalid concrete Declare specialization")
		}
		key := ast.SymbolNameKey(external.Name)
		if external.ID != ExternalID(i+1) || key == "" || names[key] || int(external.Class) > len(program.Classes) || external.Class != 0 && external.Public {
			report(external.Source, "invalid or duplicate external procedure identity or scope")
		}
		names[key] = true
		if external.Library == "" || strings.ContainsRune(external.Library, 0) || strings.ContainsRune(external.Alias, 0) {
			report(external.Source, "invalid external library or alias")
		}
		if strings.HasPrefix(external.Alias, "#") {
			ordinal := external.Alias[1:]
			if ordinal == "" || strings.IndexFunc(ordinal, func(r rune) bool { return r < '0' || r > '9' }) >= 0 {
				report(external.Source, "external ordinal alias must contain decimal digits after #")
			}
		}
		if !validExternalType(external.ReturnType, program, checkType, false) || external.ReturnType.Kind == ExternalAny || external.IsSub != (external.ReturnType == (ExternalType{Type: Type{Scalar: Void}})) {
			report(external.Source, "invalid external Function/Sub return type")
		}
		params := make(map[string]bool)
		optional := false
		for index, param := range external.Parameters {
			checkSource(param.Source)
			key := ast.SymbolNameKey(param.Name)
			allowLocalInterface := !param.ByRef || external.AnyOrigin != 0
			if key == "" || params[key] || !validExternalType(param.Type, program, checkType, allowLocalInterface) || param.Type == (ExternalType{Type: Type{Scalar: Void}}) || param.Array && !param.ByRef && !param.ParamArray {
				report(param.Source, "invalid external parameter")
			}
			params[key] = true
			if optional && !param.Optional || param.ParamArray && (index != len(external.Parameters)-1 || optional || param.Optional || param.ByRef || !param.Array || param.Type != (ExternalType{Type: Type{Scalar: Variant}})) {
				report(param.Source, "invalid external optional/ParamArray ordering or signature")
			}
			optional = optional || param.Optional
			if param.Default != nil {
				constant := *param.Default
				checkSource(constant.Source)
				variant := param.Type == (ExternalType{Type: Type{Scalar: Variant}})
				if !param.Optional || param.Array || !validExternalConstant(constant, program, checkType) || !variant && !sameExternalType(constant.Type, param.Type) {
					report(param.Source, "invalid external parameter default")
				}
				if constant.Source.FileName != param.Source.FileName || !constant.Source.Range.ContainedBy(param.Source.Range) {
					report(constant.Source, "external default provenance is outside its parameter")
				}
			}
			if param.Source.FileName != external.Source.FileName || !param.Source.Range.ContainedBy(external.Source.Range) {
				report(param.Source, "external parameter provenance is outside its declaration")
			}
		}
	}
}
