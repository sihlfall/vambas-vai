package ir

import (
	"fmt"
	"math"
	"regexp"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/fixture"
	"sihlfall.ch/vambas-vai/internal/vbadate"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/stdlib"
	"sihlfall.ch/vambas-vai/typelib"
)

var nativeIdentifier = regexp.MustCompile(`^[a-z_][a-z_0-9]*$`)

type Diagnostic struct {
	Source  Source
	Message string
}

func validType(t Type) bool {
	if t.Scalar == COMPointer {
		return t == (Type{Scalar: COMPointer}) || t == (Type{Scalar: COMPointer, Form: Reference})
	}
	if t.Form > ResultReference {
		return false
	}
	if t.Scalar == StringLiteral && t.IsResult() || t.Scalar == Enumerator && t.IsResult() {
		return false
	}
	// Validate restrictions on the success payload for both Result forms.
	t = SuccessType(t)
	if !validStringInfo(t) {
		return false
	}
	if t.Scalar == BorrowedVariantHeader {
		return t == (Type{Scalar: BorrowedVariantHeader})
	}
	if t.Scalar == CallNames || t.Scalar == CallFrame || t.Scalar == InvocationCapture {
		return t == (Type{Scalar: t.Scalar})
	}
	if t.Scalar == VariantSlotRef {
		return t == (Type{Scalar: VariantSlotRef})
	}
	if t.Scalar == Receiver {
		return t == (Type{Scalar: Receiver, Record: t.Record})
	}
	if t.Scalar == RetireStatus {
		return t == (Type{Scalar: RetireStatus})
	}
	if t.Scalar == StringLiteral {
		return t == (Type{Scalar: StringLiteral})
	}
	if t.Scalar == StringView {
		return t == (Type{Scalar: StringView}) || t == (Type{Scalar: StringView, Form: Result})
	}
	if IsObject(t) {
		return t.Record == 0 && t.Builtin == 0 && (t.Scalar == Object) == (t.Class == 0) &&
			(t.Scalar != ObjectInstanceOf || t.Form == Value)
	}
	return t.Scalar >= Void && t.Scalar <= StringLiteral && (t.Scalar != GosubAddress && !InternalResource(t) || t.Form != Reference) && (t.Scalar != Void || t.Form != Reference) && (!Element(t) || t.Form != Reference) && (t.Scalar != Enumerator || t.Form == Value) && (t.Scalar == Record || t.Scalar == DeclareRecordResult || t.Scalar == ArrayRecord || t.Scalar == ElementRecord) == (t.Record != 0) && (t.Class == 0 && t.Builtin == 0 || t.Scalar == ArrayObject || t.Scalar == ElementObject) && !(t.Class != 0 && t.Builtin != 0) && t.Builtin <= 3
}

func validStringInfo(t Type) bool {
	if t.Scalar == FixedString {
		return t.StringLength >= 1 && t.StringLength <= 65535
	}
	if t.Scalar == ArrayString || t.Scalar == ElementString {
		return t.StringLength <= 65535
	}
	return t.StringLength == 0
}

// Object values widen at value boundaries. Aliases and other values match exactly.
func compatibleValueType(a, b Type) bool {
	return SameType(a, b) || ObjectWidens(a, b)
}

func numeric(t Type) bool {
	return integral(t) || t.Form == Value && Floating(t)
}
func integral(t Type) bool {
	return t.Form == Value && (t.Scalar == Byte || t.Scalar == Integer || t.Scalar == Long || Wide(t))
}

func fits(value int64, t Type) bool {
	switch t.Scalar {
	case Boolean:
		return value == 0 || value == -1
	case Byte:
		return value >= 0 && value <= 255
	case Integer:
		return value >= -32768 && value <= 32767
	case Long:
		return value >= -2147483648 && value <= 2147483647
	case Currency, LongLong, LongPtr:
		return true
	}
	return false
}

// Verify checks the complete private semantic program, including unreachable
// regions. It accepts malformed IR as input and reports diagnostics, not panics.
// There is deliberately no public/COM ABI in this representation.
func Verify(program *Program) []Diagnostic {
	var diagnostics []Diagnostic
	report := func(source Source, format string, args ...any) {
		diagnostics = append(diagnostics, Diagnostic{source, fmt.Sprintf(format, args...)})
	}
	if program == nil {
		report(Source{}, "nil IR program")
		return diagnostics
	}
	if program.Locale.Kind != LocaleUnspecified && (!ValidLocale(program, program.Locale) || program.Locale.Kind == LocaleCaller) || program.Locale.Kind == LocaleUnspecified && program.Locale.Name != "" {
		report(Source{}, "invalid program conversion locale")
	}
	if _, _, err := (vbalocale.Settings{SystemLocaleFrom: strings.Join(program.SystemLocaleFrom, ","), Tables: program.Locales}).Resolve(); err != nil {
		report(Source{}, "%s", err)
	}
	if program.PointerBits != 0 && program.PointerBits != 32 && program.PointerBits != 64 {
		report(Source{}, "unsupported native pointer width %d", program.PointerBits)
	}
	if !program.FormattingDialect.Valid() {
		report(Source{}, "unsupported formatting dialect %d", program.FormattingDialect)
	}
	checkSource := func(s Source) {
		if s.FileName == "" || !s.Range.IsValid() {
			report(s, "missing source provenance")
		}
		if s.Node != nil && s.Node.Flags&(ast.NodeFlagsThisNodeHasError|ast.NodeFlagsThisNodeOrAnySubNodesHasError) != 0 {
			report(s, "recovered syntax cannot enter semantic IR")
		}
		if s.Node != nil {
			file := ast.SourceFileOf(s.Node)
			if file == nil || s.FileName != file.FileName || s.Range != s.Node.Loc || s.Range.End() > len(file.Text) {
				report(s, "source provenance differs from checked syntax")
			}
		}
	}
	fixtureNames := map[string]bool{}
	for _, binding := range program.ObjectFixtures {
		checkSource(binding.Source)
		key := fixture.FoldProgID(binding.ProgID)
		if err := fixture.ValidateProgID(binding.ProgID); err != nil {
			report(binding.Source, "invalid fixture ProgID")
		}
		if fixtureNames[key] {
			report(binding.Source, "duplicate object fixture")
		}
		fixtureNames[key] = true
		if binding.Factory == 0 || int(binding.Factory) > len(program.Procedures) {
			report(binding.Source, "object fixture factory does not exist")
			continue
		}
		p := program.Procedures[binding.Factory-1]
		if p == nil || p.Class != 0 || len(p.Parameters) != 0 || !ObjectValue(p.ReturnType) || p.COMMember != nil {
			report(binding.Source, "invalid object fixture factory signature")
		}
		if p != nil && p.Source.Node != nil {
			n := p.Source.Node
			file := ast.SourceFileOf(n)
			if n.Kind != ast.KindFunctionDeclaration || file == nil || file.ModuleKind != ast.ModuleKindStandard || n.AsFunctionDeclaration().Modifiers()&(ast.ModifierPrivate|ast.VisibiltiyFriend) != 0 {
				report(binding.Source, "invalid object fixture factory declaration")
			}
			if binding.Source.Node != n {
				report(binding.Source, "object fixture source differs from factory declaration")
			}
		}
	}
	compareFiles := make(map[string]bool)
	for _, option := range program.CompareOptions {
		checkSource(option.Source)
		if option.Mode > CompareDatabase {
			report(option.Source, "invalid Option Compare mode")
		}
		if compareFiles[option.Source.FileName] {
			report(option.Source, "duplicate Option Compare metadata for module")
		}
		compareFiles[option.Source.FileName] = true
	}
	checkType := func(t Type) bool {
		return validType(t) && (t.Record == 0 || int(t.Record) <= len(program.Records)) && int(t.Class) <= len(program.Classes) &&
			(t.Scalar != ObjectInstanceOf || program.Classes[t.Class-1].COM == nil)
	}
	checkObjectConstraint := func(t Type, class, autoClass ClassID, builtin, autoBuiltin uint8) bool {
		return int(class) <= len(program.Classes) && int(autoClass) <= len(program.Classes) &&
			builtin <= 3 && autoBuiltin <= 3 && !(class != 0 && builtin != 0) &&
			(class == 0 && autoClass == 0 && builtin == 0 && autoBuiltin == 0 || IsObject(t)) &&
			(!IsObject(t) || t.Class == class) && (autoClass == 0 || class == autoClass) &&
			(autoBuiltin == 0 || autoBuiltin == builtin)
	}
	states := make(map[RecordID]uint8)
	plainRecords := make(map[RecordID]bool)
	var record func(RecordID, int) bool
	record = func(id RecordID, depth int) bool {
		if id == 0 || int(id) > len(program.Records) {
			return false
		}
		r := program.Records[id-1]
		if states[id] == 1 || depth > 256 {
			report(r.Source, "recursive or excessively nested UDT layout")
			return false
		}
		if states[id] == 2 {
			return plainRecords[id]
		}
		states[id] = 1
		checkSource(r.Source)
		if r.ID != id || r.Name == "" || len(r.Fields) == 0 {
			report(r.Source, "invalid UDT definition")
		}
		if r.ANSIOf != 0 && (int(r.ANSIOf) > len(program.Records) || r.ANSIOf == r.ID || program.Records[r.ANSIOf-1].ANSIOf != 0 || len(r.Fields) != len(program.Records[r.ANSIOf-1].Fields)) {
			report(r.Source, "invalid ANSI record storage identity")
		}
		if r.ByteWidth != 0 && (!r.PlainData || len(r.Fields) != 1 || r.Fields[0].Type != (Type{Scalar: ArrayByte}) || len(r.Fields[0].Bounds) != 1 || r.Fields[0].Bounds[0] != (ArrayBound{Lower: 0, Upper: int32(r.ByteWidth) - 1})) {
			report(r.Source, "invalid fixed ANSI byte buffer")
		}
		plain := len(r.Fields) != 0
		names := make(map[string]bool)
		for _, f := range r.Fields {
			if !checkObjectConstraint(f.Type, f.Class, f.AutoClass, f.Builtin, f.AutoNew) {
				report(f.Source, "invalid UDT object field constraint")
			}
			checkSource(f.Source)
			key := ast.SymbolNameKey(f.Name)
			if InternalResource(f.Type) || f.Type.Scalar == StringView || f.Type.Scalar == StringLiteral || f.Type.Scalar == BorrowedVariantHeader || f.Type.Scalar == GosubAddress || f.Type.Scalar == RetireStatus || key == "" || names[key] || !checkType(f.Type) || f.Type.Form != Value || f.Type.Scalar == Void || Element(f.Type) || f.Type.Scalar == Enumerator || f.Type.Scalar == ObjectViewOf || f.Type.Scalar == ObjectInstanceOf {
				report(f.Source, "invalid UDT field")
			}
			names[key] = true
			if len(f.Bounds) > 60 || len(f.Bounds) > 0 && !Array(f.Type) {
				report(f.Source, "invalid fixed UDT array bounds")
			}
			for _, bound := range f.Bounds {
				if bound.Lower > bound.Upper {
					report(f.Source, "reversed UDT array bounds")
				}
			}
			t := f.Type
			if Array(t) {
				if len(f.Bounds) == 0 {
					plain = false
				}
				t = ElementType(t)
			}
			switch t.Scalar {
			case Boolean, Byte, Integer, Long, LongLong, LongPtr, Single, Double, Currency, Date:
			case FixedString:
			case String:
				plain = false
			case Record:
				childPlain := record(t.Record, depth+1)
				plain = plain && childPlain
			default:
				plain = false
			}
		}
		if r.PlainData && !plain {
			report(r.Source, "plain-data UDT contains managed or invalid storage")
		}
		plainRecords[id] = plain
		states[id] = 2
		return plain
	}
	for i := range program.Records {
		record(RecordID(i+1), 0)
	}
	memberClasses := make(map[ProcedureID]ClassID)
	nativePrefixes := make(map[string]bool)
	for i, c := range program.Classes {
		checkSource(c.Source)
		if c.ID != ClassID(i+1) || c.Name == "" {
			report(c.Source, "invalid class identity")
		}
		if c.NativePrefix != "" {
			if !nativeIdentifier.MatchString(c.NativePrefix) || nativePrefixes[c.NativePrefix] || c.COM != nil {
				report(c.Source, "invalid native class prefix or ownership")
			}
			nativePrefixes[c.NativePrefix] = true
		}
		if c.NativeIID != ([16]byte{}) && c.NativePrefix == "" {
			report(c.Source, "native interface identity requires a native class")
		}
		if c.COM != nil && (c.COM.IID == ([16]byte{}) || len(c.Fields) != 0 || c.Initialize != 0 || c.Terminate != 0 || len(c.Interfaces) != 0) {
			report(c.Source, "invalid imported COM class")
		}
		names := make(map[string]bool)
		for _, f := range c.Fields {
			if f.Public && Array(f.Type) {
				report(f.Source, "class array field cannot be Public")
			}
			if !checkObjectConstraint(f.Type, f.Class, f.AutoClass, f.Builtin, f.AutoNew) {
				report(f.Source, "invalid class object field constraint")
			}
			checkSource(f.Source)
			key := ast.SymbolNameKey(f.Name)
			if key == "" || names[key] || !checkType(f.Type) || f.Type.Form != Value || f.Type.Scalar == ObjectInstanceOf || !(ScalarValue(f.Type) || Wide(f.Type) || Array(f.Type) || f.Type.Scalar == Record || IsObject(f.Type)) {
				report(f.Source, "invalid class field")
			}
			names[key] = true
			if len(f.Bounds) > 0 && !Array(f.Type) {
				report(f.Source, "class field bounds require array storage")
			}
			if len(f.Bounds) > 60 {
				report(f.Source, "class array field exceeds supported rank")
			}
			for _, b := range f.Bounds {
				if b.Upper < b.Lower {
					report(f.Source, "invalid class field bounds")
				}
			}
		}
		enumerationMembers := 0
		for _, id := range c.Members {
			if id == 0 || int(id) > len(program.Procedures) || memberClasses[id] != 0 {
				report(c.Source, "invalid or duplicate class member")
			}
			if id != 0 && int(id) <= len(program.Procedures) {
				if p := program.Procedures[id-1]; p != nil && p.Invocation != nil && p.Invocation.Enumeration {
					enumerationMembers++
				}
			}
			memberClasses[id] = c.ID
		}
		if enumerationMembers > 1 {
			report(c.Source, "multiple enumeration members in class")
		}
		verifyDispatchIDs(program, c, report)
		for _, id := range []ProcedureID{c.Initialize, c.Terminate} {
			if id != 0 && (int(id) > len(program.Procedures) || program.Procedures[id-1] == nil || program.Procedures[id-1].Class != c.ID || program.Procedures[id-1].ReturnType != (Type{Scalar: Void}) || len(program.Procedures[id-1].Parameters) != 1) {
				report(c.Source, "invalid lifecycle handler")
			}
		}
	}
	verifyEvents(program, checkSource, checkType, report)
	verifyExternals(program, checkSource, checkType, report)
	interfaceMembers := verifyInterfaces(program, report)
	implementedClasses := make(map[ClassID]bool)
	for _, class := range program.Classes {
		for _, iface := range class.Interfaces {
			implementedClasses[iface.Class] = true
		}
	}
	for _, class := range program.Classes {
		if class.Sealed && (class.COM != nil || class.COMEvents != nil || implementedClasses[class.ID]) {
			report(class.Source, "invalid sealed class")
		}
	}
	rawEntries := RawObjectParameterEntries(program)
	for i, g := range program.Globals {
		checkSource(g.Source)
		if g.Atomic && AtomicAlignment(g.Type) == 0 {
			report(g.Source, "atomic global requires Boolean, Byte, Integer or Long storage")
		}
		if g.AutoNew > 3 || g.AutoNew != 0 && g.Type != (Type{Scalar: Object}) || g.AutoClass != 0 && (g.Type.Class != g.AutoClass || !IsObject(g.Type) || int(g.AutoClass) > len(program.Classes) || g.AutoNew != 0) || g.ID != GlobalID(i+1) || g.Name == "" || !checkType(g.Type) || g.Type.Form != Value || g.Type.Scalar == ObjectInstanceOf || g.Type.Scalar == Void || InternalResource(g.Type) || g.Type.Scalar == StringView || g.Type.Scalar == StringLiteral || g.Type.Scalar == COMPointer || g.Type.Scalar == BorrowedVariantHeader || g.Type.Scalar == GosubAddress || g.Type.Scalar == RetireStatus || Element(g.Type) || g.Type.Scalar == Enumerator {
			report(g.Source, "invalid global storage")
		}
		if len(g.Bounds) > 0 && !Array(g.Type) {
			report(g.Source, "global bounds require an array")
		}
		if len(g.Bounds) > 60 {
			report(g.Source, "invalid global array rank")
		}
		for _, b := range g.Bounds {
			if b.Upper < b.Lower {
				report(g.Source, "invalid global array bounds")
			}
		}
	}
	verifyCOMPublicEntries(program, report)
	for index, p := range program.Procedures {
		if p == nil {
			report(Source{}, "nil procedure")
			continue
		}
		checkSource(p.Source)
		if p.COMReceiver != nil || p.COMPublic != nil {
			verifyCOMReceiver(program, p, index, report)
			continue
		}
		verifyCOMSender(program, p, report)
		verifyEachStates(p, report)
		verifyCOMCallRegions(p, report)
		if p.ID != ProcedureID(index+1) || p.Name == "" {
			report(p.Source, "invalid procedure identity")
		}
		if !checkType(p.ReturnType) || p.ReturnType.Form != Value || InternalResource(p.ReturnType) || p.ReturnType.Scalar == StringView || p.ReturnType.Scalar == StringLiteral || p.ReturnType.Scalar == COMPointer || p.ReturnType.Scalar == BorrowedVariantHeader || p.ReturnType.Scalar == GosubAddress || p.ReturnType.Scalar == RetireStatus || Element(p.ReturnType) || p.ReturnType.Scalar == Enumerator {
			report(p.Source, "unresolved language return type")
		}
		slot := func(id SlotID) *Slot {
			if id == 0 || int(id) > len(p.Slots) {
				return nil
			}
			return &p.Slots[id-1]
		}
		parameters := make(map[SlotID]bool)
		for _, id := range p.Parameters {
			s := slot(id)
			if s == nil || s.Kind != Parameter || parameters[id] {
				report(p.Source, "invalid or duplicate parameter slot %d", id)
			}
			parameters[id] = true
		}
		if p.Class != memberClasses[p.ID] || (p.Class == 0) != (p.Receiver == 0) || p.Class != 0 && int(p.Class) > len(program.Classes) {
			report(p.Source, "invalid class member association")
		}
		if m := p.COMMember; m != nil {
			if p.Class == 0 || int(p.Class) > len(program.Classes) || program.Classes[p.Class-1].COM == nil ||
				p.Invocation == nil || p.Invocation.Kind != m.Kind ||
				m.VTable == nil && !typelib.MemberDISPID(m.ID) && !typelib.EventDISPID(m.ID) {
				report(p.Source, "invalid imported COM member")
			}
			if v := m.VTable; v != nil && (v.Slot >= 4096 || v.PointerBits != 32 && v.PointerBits != 64 ||
				m.Kind != InvokeMethod && m.Kind != InvokeGet && m.Kind != InvokeLet) {
				report(p.Source, "invalid vtable signature")
			}
		}
		if p.Receiver != 0 {
			r := slot(p.Receiver)
			want := InstanceOf(p.Class)
			if p.Class != 0 && int(p.Class) <= len(program.Classes) && program.Classes[p.Class-1].COM != nil {
				want = ViewOf(p.Class)
			}
			if r == nil || len(p.Parameters) == 0 || p.Parameters[0] != p.Receiver || r.Type != want || r.ByRef || r.Kind != Parameter {
				report(p.Source, "invalid implicit receiver parameter")
			}
		}
		if signature := p.Invocation; signature != nil {
			if signature.MethodGet || signature.MissingArgumentError {
				if p.Class == 0 || int(p.Class) > len(program.Classes) || program.Classes[p.Class-1].NativePrefix == "" {
					report(p.Source, "native invocation compatibility requires a native class")
				}
			}
			if signature.MethodGet && (signature.Kind != InvokeMethod && signature.Kind != InvokeGet || p.ReturnType.Scalar == Void) {
				report(p.Source, "native METHOD/PROPERTYGET requires a value method or getter")
			}
			if signature.Enumeration && (signature.Kind != InvokeMethod && signature.Kind != InvokeGet || len(signature.Parameters) != 0 || !ObjectValue(p.ReturnType)) {
				report(p.Source, "invalid enumeration member signature")
			}
			if p.Class == 0 || signature.Name == "" || signature.Kind != InvokeMethod && signature.Kind != InvokeGet && signature.Kind != InvokeLet && signature.Kind != InvokeSet || len(signature.Parameters)+1 != len(p.Parameters) || (signature.Kind == InvokeLet || signature.Kind == InvokeSet) && p.ReturnType != (Type{Scalar: Void}) || signature.Kind == InvokeGet && p.ReturnType.Scalar == Void {
				report(p.Source, "invalid public invocation signature")
			}
			for i, a := range signature.Parameters {
				if a.Name == "" || !checkType(a.Type) || !checkObjectConstraint(a.Type, a.Class, 0, a.Builtin, 0) || i+1 >= len(p.Parameters) {
					report(p.Source, "invalid invocation parameter")
					continue
				}
				s := slot(p.Parameters[i+1])
				setterValue := (signature.Kind == InvokeLet || signature.Kind == InvokeSet) && i == len(signature.Parameters)-1
				if s == nil || s.Type != a.Type || s.ParamArray != a.ParamArray || a.ByRef != s.ByRef && !setterValue && !a.ParamArray {
					report(p.Source, "invocation parameter differs from member signature")
				}
				if a.Default != 0 {
					if !a.Optional || int(a.Default) > len(program.Procedures) || program.Procedures[a.Default-1] == nil || program.Procedures[a.Default-1].ReturnType != a.Type || len(program.Procedures[a.Default-1].Parameters) != 0 {
						report(p.Source, "invalid invocation default procedure")
					}
				}
			}
		}
		resultCount := 0
		for i := range p.Slots {
			s := &p.Slots[i]
			if len(s.Bounds) > 60 || len(s.Bounds) != 0 && (!Array(s.Type) || s.Kind != Local || s.ByRef) {
				report(s.Source, "invalid fixed local array bounds")
			}
			for _, bound := range s.Bounds {
				if bound.Upper < bound.Lower || int64(bound.Upper)-int64(bound.Lower) >= 0xffffffff {
					report(s.Source, "invalid fixed local array bounds")
				}
			}
			// Array snapshots, parameters, and element tokens retain their element
			// width. Only declared scalar String storage has a fixed capacity.
			checkSource(s.Source)
			if s.Source.FileName != p.Source.FileName || !s.Source.Range.ContainedBy(p.Source.Range) {
				report(s.Source, "slot provenance is outside its procedure")
			}
			if s.ID != SlotID(i+1) || !checkType(s.Type) || s.Type.Form != Value || s.Type.Scalar == Void || (InternalResource(s.Type) && !SenderSinkSlot(p, s.ID)) || s.Type.Scalar == StringView || s.Type.Scalar == StringLiteral || s.Type.Scalar == COMPointer || s.Type.Scalar == BorrowedVariantHeader || s.Type.Scalar == GosubAddress || s.Type.Scalar == RetireStatus || Element(s.Type) && s.Kind != LoopState || s.Kind > GlobalAlias || s.Type.Scalar == Enumerator && s.Kind != LoopState || s.Type.Scalar == Record && s.Kind == Parameter && !s.ByRef {
				report(s.Source, "invalid scalar slot %d", s.ID)
			}
			paramArrayPosition := len(p.Parameters) - 1
			if p.Source.Node != nil && (p.Source.Node.Kind == ast.KindLetAccessor || p.Source.Node.Kind == ast.KindSetAccessor) {
				paramArrayPosition-- // The setter value is separate from its indices.
			}
			if s.ParamArray && (s.Kind != Parameter || !s.ByRef || s.Type != (Type{Scalar: ArrayVariant}) || paramArrayPosition < 0 || p.Parameters[paramArrayPosition] != s.ID) {
				report(s.Source, "invalid ParamArray binding")
			}
			if s.Type.Scalar == ObjectViewOf && s.Kind == Parameter && s.ID != p.Receiver && rawEntries[p.ID] ||
				s.Type.Scalar == ObjectInstanceOf && s.ID != p.Receiver || s.AutoNew > 3 || s.AutoNew != 0 && s.Type != (Type{Scalar: Object}) || s.AutoClass != 0 && (s.Type.Class != s.AutoClass || !IsObject(s.Type) || int(s.AutoClass) > len(program.Classes) || s.AutoNew != 0) || s.ByRef && s.Kind != Parameter || s.Kind == Parameter && !parameters[s.ID] {
				report(s.Source, "invalid parameter alias or ownership")
			}
			if (s.Kind == GlobalAlias) != (s.Global != 0) {
				report(s.Source, "global alias identity mismatch")
			}
			if s.Kind == GlobalAlias {
				if int(s.Global) > len(program.Globals) || s.Global == 0 || s.ByRef {
					report(s.Source, "invalid global alias")
				} else if program.Globals[s.Global-1].Type != s.Type {
					report(s.Source, "global alias type mismatch")
				}
				if s.Global != 0 && int(s.Global) <= len(program.Globals) && (s.AutoClass != program.Globals[s.Global-1].AutoClass || s.AutoNew != program.Globals[s.Global-1].AutoNew) {
					report(s.Source, "global lazy initialization differs from its alias")
				}
			}
			if s.Kind == FunctionResult {
				resultCount++
				if p.ResultSlot != s.ID || s.Type != p.ReturnType {
					report(s.Source, "incorrect function result storage")
				}
			}
		}
		if p.ReturnType.Scalar == Void {
			if p.ResultSlot != 0 || resultCount != 0 {
				report(p.Source, "Sub cannot have function result storage")
			}
		} else if resultCount != 1 || slot(p.ResultSlot) == nil {
			report(p.Source, "function requires exactly one result slot")
		}
		if p.COMMember != nil {
			if len(p.Statements) != 0 || p.Effects != 0 {
				report(p.Source, "imported COM member is a signature, not an executable wrapper")
			}
			continue
		}
		if len(p.Statements) == 0 {
			report(p.Source, "procedure has no return region")
		}
		if p.NativeSymbol != "" {
			if p.Class == 0 || int(p.Class) > len(program.Classes) {
				report(p.Source, "native procedure requires a class signature")
			} else {
				prefix := program.Classes[p.Class-1].NativePrefix
				name, kind := p.Name[strings.LastIndexByte(p.Name, '.')+1:], "method"
				if p.Invocation == nil && p.Source.Node != nil {
					switch p.Source.Node.Kind {
					case ast.KindGetAccessor:
						kind = "get"
					case ast.KindLetAccessor:
						kind = "let"
					case ast.KindSetAccessor:
						kind = "set"
					}
				}
				if p.Invocation != nil {
					name = p.Invocation.Name
					kind = map[InvocationKind]string{InvokeMethod: "method", InvokeGet: "get", InvokeLet: "let", InvokeSet: "set"}[p.Invocation.Kind]
				}
				expected := "vbv_native_" + prefix + "_" + strings.ToLower(name) + "_" + kind
				if prefix == "" || p.NativeSymbol != expected || !nativeIdentifier.MatchString(p.NativeSymbol) {
					report(p.Source, "invalid native procedure symbol")
				}
				for _, id := range p.Parameters {
					if id == 0 || int(id) > len(p.Slots) {
						continue // Invalid parameter slots are diagnosed above.
					}
					parameter := p.Slots[id-1]
					if parameter.ParamArray || Array(parameter.Type) || parameter.Type.Scalar == Record || parameter.Type.Scalar == FixedString {
						report(p.Source, "unsupported native procedure parameter")
					}
				}
				if Array(p.ReturnType) || p.ReturnType.Scalar == Record || p.ReturnType.Scalar == FixedString {
					report(p.Source, "unsupported native procedure result")
				}
			}
		}
		ownedScopes := make(map[SlotID]bool)
		for i, scope := range p.Scopes {
			if scope.ID != ScopeID(i+1) || scope.Parent >= scope.ID {
				report(p.Source, "invalid resource scope identity or parent")
			}
			for _, id := range scope.Cleanup {
				s := slot(id)
				if s == nil || s.Type.Scalar != Enumerator && !Element(s.Type) && s.Type.Scalar != Receiver && s.Type.Scalar != Record && !IsObject(s.Type) && s.Type.Scalar != Variant && !Array(s.Type) || s.Kind != LoopState || ownedScopes[id] {
					report(p.Source, "invalid or duplicate resource scope ownership")
				}
				ownedScopes[id] = true
			}
		}
		for _, s := range p.Slots {
			if (s.Type.Scalar == Enumerator || s.Type.Scalar == Receiver || Element(s.Type)) && !ownedScopes[s.ID] {
				report(s.Source, "enumerator requires a resource scope")
			}
		}
		verifyLocalArrayInitialization(p, report)
		allValues := make(map[ValueID]bool)
		effects := EntryEffects(p)
		if effects&ManagesLifetime != 0 && EntryMayInvokeTermination(program, p) {
			effects |= TerminationEffects(program)
		}
		for si, statement := range p.Statements {
			if statement == nil {
				report(p.Source, "nil statement region")
				continue
			}
			s := statement
			if UsesErrors(program) {
				effects |= ErrorPolicyEffects(s)
			}
			validTarget := func(id StatementID) bool { return id != 0 && int(id) <= len(p.Statements) && p.Statements[id-1] != nil }
			if int(s.Scope) > len(p.Scopes) {
				report(s.Source, "invalid resource scope")
			}
			if s.Next != 0 && !validTarget(s.Next) {
				report(s.Source, "invalid next-statement continuation")
			}
			checkSource(s.Source)
			if s.Source.FileName != p.Source.FileName || !s.Source.Range.ContainedBy(p.Source.Range) {
				report(s.Source, "region provenance is outside its procedure")
			}
			if s.ID != StatementID(si+1) || s.Retry != s.ID {
				report(s.Source, "invalid statement identity or retry continuation")
			}
			switch s.End {
			case Continue:
				if !validTarget(s.Next) {
					report(s.Source, "invalid next-statement continuation")
				}
			case Resume:
				if s.ResumeMode < 0 || s.ResumeMode > 2 || s.ResumeMode == 2 && !validTarget(s.Target) {
					report(s.Source, "invalid Resume target")
				}
			case Return:
				if s.Next != 0 {
					report(s.Source, "return region has a next continuation")
				}
			case Halt:
				if s.Next != 0 || len(s.Instructions) == 0 || s.Instructions[len(s.Instructions)-1].Op != OpEnd {
					report(s.Source, "halt region requires a final End operation and no continuation")
				}
			case Gosub:
				if !validTarget(s.Target) || !validTarget(s.Next) {
					report(s.Source, "invalid GoSub target or continuation")
				}
			case GosubReturn:
				if !validTarget(s.Next) {
					report(s.Source, "invalid Return recovery continuation")
				}
			case Jump:
				if !validTarget(s.Target) {
					report(s.Source, "invalid jump target")
				}
			case Branch:
				if !validTarget(s.Target) || !validTarget(s.FalseTarget) {
					report(s.Source, "invalid conditional branch targets")
				}
			case Switch:
				if !validTarget(s.Target) {
					report(s.Source, "invalid switch default target")
				}
				seen := make(map[int64]bool)
				for _, item := range s.Cases {
					if seen[item.Value] || !validTarget(item.Target) {
						report(s.Source, "duplicate switch value or invalid destination")
					}
					seen[item.Value] = true
				}
			default:
				report(s.Source, "unsupported region terminator")
			}
			if s.End != Branch && (s.Condition != 0 || s.FalseTarget != 0) {
				report(s.Source, "unexpected branch payload")
			}
			if s.End != Branch && s.End != Jump && s.End != Switch && s.End != Resume && s.End != Gosub && s.Target != 0 {
				report(s.Source, "unexpected jump target")
			}
			if s.End != Return && s.ExplicitExit {
				report(s.Source, "explicit exit on a non-return region")
			}
			if s.End != GosubReturn && s.ReturnAddress != 0 {
				report(s.Source, "unexpected GoSub return address")
			}
			if s.End != Switch && (s.Selector != 0 || len(s.Cases) != 0) {
				report(s.Source, "unexpected switch payload")
			}
			if s.ErrorMode < 0 || s.ErrorMode > 4 || s.ErrorMode == 2 && !validTarget(s.Handler) || s.ErrorMode != 2 && s.Handler != 0 {
				report(s.Source, "invalid error policy")
			}
			gosubPushes, gosubPops := 0, 0
			values := make(map[ValueID]Type)
			lockOnly := make(map[ValueID]bool)
			preparedObjectArrays := make(map[ValueID]bool)
			releasedElements := make(map[ValueID]bool)
			movedElements := make(map[ValueID]bool)
			movedOwners := make(map[ValueID]bool)
			usedRecordOwners := make(map[ValueID]bool)
			referenceOwners := make(map[ValueID]ValueID)
			objectOwners := make(map[ValueID]ValueID)
			var checkedInterfaceCalls map[ValueID]int
			captures := make(map[ValueID]bool)
			externalHandles := make(map[ValueID]ExternalID)
			externalInvoked := make(map[ValueID]bool)
			externalResolved := make(map[ValueID]bool)
			// Invocation checks that every argument owner existed before lookup.
			ownersAtResolution := make(map[ValueID]int)
			ansiReleased := make(map[ValueID]bool)
			dispatchReleased := make(map[ValueID]bool)
			arrayReaderReleased := make(map[ValueID]bool)
			// Bind arguments and returned owners to their activation. Keep the
			// invocation order separately so lifetime diagnostics are deterministic.
			externalOwnerHandles := make(map[ValueID]ValueID)
			externalOwnerOrder := make(map[ValueID][]ValueID)
			arrayReaderSlots := make(map[ValueID]ValueID)
			arrayReaderArguments := make(map[ValueID]bool)
			// Record result import must follow publication of decoded scalar Strings.
			decodedAnsiOwners := make(map[ValueID]ValueID)
			ansiPublished := make(map[ValueID]bool)
			recordArrayChecks := make(map[ValueID]bool)
			ansiRecordReleased := make(map[ValueID]bool)
			var foreignPreparations []int
			ansiRecordPublished := make(map[ValueID]bool)
			var pendingRecordPublications []ValueID
			recordResults := make(map[ValueID]ValueID)
			recordResultInvoked := make(map[ValueID]bool)
			recordResultImported := make(map[ValueID]bool)
			recordResultReleased := make(map[ValueID]bool)
			externalReleased := make(map[ValueID]bool)
			var owned []ValueID
			ownedPositions := make(map[ValueID]int)
			immortalOwners := make(map[ValueID]bool)
			nullObjects := make(map[ValueID]bool)
			nativeVariantReferences := make(map[ValueID]bool)
			rawCallReferences := make(map[ValueID]Type)
			preparedCallOwners := make(map[ValueID]bool)
			borrowedHeaderOwners := make(map[ValueID]ValueID)
			owningVariantArrays := make(map[ValueID]bool)
			owningArrays := make(map[ValueID]bool)
			type retirement struct {
				reference      ValueID
				objectExchange bool
			}
			retireSources := make(map[ValueID]retirement)
			unlockedResults := make(map[ValueID]retirement)
			retired := make(map[ValueID]bool)
			objectExchangeReady := make(map[ValueID]bool)
			var pendingStringViews []ValueID
			// Provenance never owns or retains a source. Every borrow stays inside
			// this region and is consumed before any unrelated operation can run.
			viewOwners := make(map[ValueID]ValueID)
			for ii, in := range s.Instructions {
				checkSource(in.Source)
				if in.Source.FileName != s.Source.FileName || !in.Source.Range.ContainedBy(s.Source.Range) {
					report(in.Source, "instruction provenance is outside its region")
				}
				effects |= in.Effects
				bad := func(message string) { report(in.Source, "%s: %s", in.Op, message) }
				if p.Receiver != 0 && in.Slot == p.Receiver && in.Op != OpLoadManaged {
					bad("the instance receiver is read-only")
				}
				var previous Instruction
				if ii > 0 {
					previous = s.Instructions[ii-1]
				}
				borrow := BorrowedObjectOperand(in, previous)
				if borrow != 0 {
					owner := borrow
					if original := objectOwners[owner]; original != 0 {
						owner = original
					}
					if _, live := ownedPositions[owner]; !live && !nullObjects[owner] || movedOwners[owner] {
						bad("object view requires a live owner")
					}
					objectOwners[in.ID] = owner
				}

				viewArguments := StringViewArguments(in)
				if in.Op == OpTry && in.Type.Scalar == StringView {
					viewArguments = []int{0}
				}
				viewsReady := len(viewArguments) != 0 && len(pendingStringViews) == len(viewArguments)
				for i, at := range viewArguments {
					if viewsReady && (at >= len(in.Args) || in.Args[at] != pendingStringViews[i]) {
						viewsReady = false
					}
				}
				if in.Op == OpRadixView {
					if len(pendingStringViews) != 0 {
						bad("StringView conversions must immediately precede their consumer")
					}
					// This instruction owns its private activation-local buffer;
					// it never borrows or overwrites another view's backing data.
					viewOwners[in.ID] = in.ID
					pendingStringViews = append(pendingStringViews, in.ID)
				} else if in.Op == OpConvert && in.Type == (Type{Scalar: StringView}) {
					pendingStringViews = append(pendingStringViews, in.ID)
					if len(in.Args) == 1 {
						viewOwners[in.ID] = in.Args[0]
					}
					if len(pendingStringViews) > 3 {
						bad("StringView conversions must immediately precede their consumer")
					}
				} else if len(pendingStringViews) != 0 {
					if !viewsReady {
						bad("StringView conversions must immediately precede their consumer")
					}
					pendingStringViews = nil
				}
				if in.Type.Scalar == StringView && in.Op != OpRadixView && !(in.Op == OpConvert && in.Type.Form == Value) {
					origin := -1
					switch in.Op {
					case OpTry:
						origin = 0
					case OpLibraryCall:
						if signature, ok := LookupStringViewLibraryCall(in.Library); ok {
							if argument, borrowed := signature.BorrowedResultArgument(); borrowed {
								origin = argument
							}
						}
					}
					if !viewsReady || origin < 0 || origin >= len(in.Args) || viewOwners[in.Args[origin]] == 0 {
						bad("StringView result requires a live backing input from a pure borrowing operation")
					} else {
						viewOwners[in.ID] = viewOwners[in.Args[origin]]
					}
					pendingStringViews = append(pendingStringViews, in.ID)
				}
				if len(pendingRecordPublications) != 0 {
					switch in.Op {
					case OpDeclareRecordResultImport, OpAnsiDecode, OpExternalInvoke, OpExternalRelease:
						bad("record publication must complete before String publication, result import or release")
					}
				}

				if in.Op != OpGraphics && in.Graphics != nil {
					bad("unexpected graphics payload")
				}
				if in.Op != OpExternalAcquire && in.Op != OpExternalInvoke && in.Op != OpExternalResolve && in.External != 0 {
					bad("unexpected external identity")
				}
				if in.Op != OpExternalInvoke && len(in.ExternalOrder) != 0 {
					bad("unexpected external argument bindings")
				}
				if COMReceiverOperation(in.Op) || COMPublicOperation(in.Op) {
					bad("COM receiver operation outside its private entry")
				}
				if in.Op != OpRaiseEvent && in.Op != OpDispatchInvoke && !in.Event.IsZero() {
					bad("unexpected event identity")
				}
				if in.Op != OpLoad && in.Op != OpStore && in.Op != OpLoadManaged && in.Op != OpStoreManaged && in.Op != OpAddress && !EachStateOperation(in.Op) && in.Op != OpKeepElement && in.Op != OpWithCapture && in.Op != OpWithReference && in.Op != OpWithCheck && in.Slot != 0 || in.Op != OpCall && in.Op != OpInterfaceCall && in.Op != OpAddressOf && in.Op != OpVTableInvoke && in.Callee != 0 || in.Op != OpConstant && in.Op != OpVariantConstant && in.Op != OpTestAssert && in.Op != OpObjectAutoLoad && in.Op != OpVariantRef && in.Op != OpRadixView && in.Op != OpArrayResize && in.Op != OpArrayLocateRef && in.Op != OpFileGet && in.Op != OpFilePut && in.Op != OpFileReadText && in.Op != OpTypeOf && in.Op != OpPrepareRecord && in.Op != OpRetireReference && in.Op != OpObjectSlotCheck && in.Op != OpCallInvoke && in.Op != OpCallQuery && in.Op != OpCallArgument && in.Op != OpEachObjectNext && in.Op != OpEachAcquire && in.Op != OpArrayAllocateLike && in.Op != OpErrorResult && in.Op != OpObjectValue && in.Op != OpReadReference && in.Op != OpCallLet && in.Op != OpPrepareCallValue && in.Integer != 0 {
					bad("unexpected instruction payload")
				}
				if in.Op != OpTestAssert && in.Op != OpCallNames && in.Op != OpCallInvoke && len(in.Names) != 0 {
					bad("unexpected argument names")
				}
				if in.Op != OpStringLiteral && len(in.Units) != 0 {
					bad("unexpected string payload")
				}
				if in.Op != OpLibraryCall && in.Op != OpScalarLibrary && in.Library != stdlib.None {
					bad("unexpected library member payload")
				}
				if in.Op != OpDecimalConstant && in.Decimal != ([4]uint32{}) {
					bad("Decimal metadata requires decimal_constant")
				}
				if (in.Op != OpConstant || !Floating(in.Type) && in.Type.Scalar != Date) && math.Float64bits(in.Float) != 0 {
					bad("unexpected floating payload")
				}
				if in.Op != OpFieldRef && in.Op != OpClassFieldRef && in.Op != OpEventStore && in.Field != 0 {
					bad("unexpected field payload")
				}
				if in.Op >= OpClassNew && in.Op <= OpClassFieldRef || in.Op == OpInterfaceCheck || in.Op == OpEventStore || in.Op == OpObjectUnchecked || in.Op == OpRequireNonNothing {
					if in.Class == 0 && in.Op != OpClassCast && in.Op != OpClassCastMove || int(in.Class) > len(program.Classes) {
						bad("unknown class descriptor")
					}
				} else if in.Class != 0 && in.Op != OpTypeOf && in.Op != OpObjectAutoLoad && in.Op != OpVariantRef && in.Op != OpArrayResize && in.Op != OpObjectSlotCheck && in.Op != OpCallQuery && in.Op != OpEachObjectNext && in.Op != OpVTableInvoke {
					bad("unexpected class descriptor")
				}
				if in.Type.Scalar == InvocationCapture && in.Op != OpInvocationCapture && in.Op != OpTry {
					bad("invocation capture requires capture preparation")
				}
				if in.Type.Scalar == StringLiteral && in.Op != OpStringLiteral && in.Op != OpNullString {
					bad("StringLiteral requires a literal definition")
				}
				if !checkType(in.Type) {
					bad("unresolved instruction type")
				}
				args := make([]Type, len(in.Args))
				for i, id := range in.Args {
					if callIndex, ok := checkedInterfaceCalls[id]; ok && (ii != callIndex || i != 0) {
						bad("checked interface view may only be used as the receiver of the next interface call")
					}
					var ok bool
					args[i], ok = values[id]
					if args[i].Scalar == CallFrame && in.Op != OpCallFailure && in.Op != OpCallResult && in.Op != OpCallRelease {
						bad("CALL frame cannot escape its invocation")
					}
					if args[i].Scalar == CallNames && in.Op != OpCallInvoke && in.Op != OpTry {
						bad("CALL names cannot escape their invocation")
					}
					if args[i].Scalar == RetireStatus && in.Op != OpTry && in.Op != OpRequireUnlocked {
						bad("RetireStatus can only be checked by require_unlocked")
					}
					if args[i].Scalar == BorrowedVariantHeader && in.Op != OpExternalInvoke && in.Op != OpDispatchInvoke && in.Op != OpCallInvoke && in.Op != OpCallByName && in.Op != OpRaiseEvent {
						bad("borrowed Variant header cannot escape invocation")
					}
					if owner := borrowedHeaderOwners[id]; owner != 0 && movedOwners[owner] {
						bad("borrowed Variant header used after its owner was moved")
					}
					if ref, raw := rawCallReferences[id]; raw {
						if in.Op != OpCallInvoke && in.Op != OpCallByName {
							bad("raw CALL reference cannot escape CALL or CallByName")
						}
						if ref.Scalar == Variant && in.Op != OpCallByName {
							bad("raw Variant reference requires CallByName; direct CALL retains its guard")
						}
					}
					if args[i].Scalar == VariantSlotRef && in.Op != OpTry && in.Op != OpDispatchInvoke && in.Op != OpVariantSlotPublish && in.Op != OpVariantSlotRelease && in.Op != OpCallInvoke {
						bad("VariantSlotRef cannot escape the sender")
					}
					if args[i].Scalar == StringLiteral && in.Op != OpConvert && in.Op != OpStringFirstByte {
						bad("StringLiteral requires an explicit conversion or a byte read")
					}
					if !ok {
						bad("operand is undefined in this region or does not dominate use")
					}
					if args[i].Scalar == StringView {
						switch in.Op {
						case OpAnsiEncode, OpConvert, OpMidAssign, OpTry, OpLibraryCall, OpEqual, OpNotEqual, OpLess, OpLessEqual, OpGreater, OpGreaterEqual:
							if !viewsReady {
								bad("StringView consumer must consume its immediately preceding conversions")
							}
						default:
							bad("StringView cannot escape its consuming operation")
						}
					}
					if movedElements[id] && Element(args[i]) {
						bad("element token ownership was already captured")
					}
					if args[i].Scalar == ExternalHandle && args[i].Form == Value {
						if i != 0 || in.Op != OpExternalInvoke && in.Op != OpExternalRelease && in.Op != OpExternalResolve && in.Op != OpExternalCodePage && in.Op != OpDeclareRecordResultPrepare {
							bad("external handle cannot escape its call operations")
						}
						if externalReleased[id] {
							bad("external handle used after release")
						}
					}
					if args[i].Scalar == AnsiBstr && args[i].Form == Value {
						if !(i == 0 && (in.Op == OpAnsiDecode || in.Op == OpAnsiRelease) || i > 0 && in.Op == OpExternalInvoke) {
							bad("ANSI owner cannot escape its conversion/call operations")
						}
						if ansiReleased[id] {
							bad("ANSI owner used after release")
						}
					}
					if args[i].Scalar == DispatchRef && args[i].Form == Value {
						if i != 0 || in.Op != OpDispatchRelease && in.Op != OpDispatchInvoke && in.Op != OpCallNames &&
							in.Op != OpCallInvoke && in.Op != OpCallFailure && in.Op != OpVTableInvoke {
							bad("interface owner cannot escape its conversion/call operations")
						}
						if dispatchReleased[id] {
							bad("interface owner used after release")
						}
					}
					if args[i].Scalar == ArrayReader && args[i].Form == Value {
						if i != 0 || (in.Op != OpArrayReaderSlot && in.Op != OpArrayReaderSource && in.Op != OpArrayReaderRelease) {
							bad("array reader cannot escape its descriptor operations")
						}
						if arrayReaderReleased[id] {
							bad("array reader used after release")
						}
					}

					if args[i].Scalar == DeclareRecordResult && args[i].Form == Value {
						if !(in.Op == OpExternalInvoke && i == len(args)-1 || i == 0 && (in.Op == OpDeclareRecordResultImport || in.Op == OpDeclareRecordResultRelease)) {
							bad("Declare record result cannot escape its invocation/import operations")
						}
						if recordResultReleased[id] {
							bad("Declare record result used after release")
						}
					}

					if handle := externalOwnerHandles[id]; handle != 0 && externalReleased[handle] {
						bad(externalOwnerKind(args[i].Scalar) + " owner used after DLL pin release")
					}

					if args[i].IsResult() && in.Op != OpTry {
						bad("Result may only be consumed by try")
					}
					if args[i].Scalar == InvocationCapture && !args[i].IsResult() {
						if !captures[id] || !(i == 0 && (in.Op == OpCallQuery || in.Op == OpArrayIndex || in.Op == OpReleaseElement) || i == 1 && (in.Op == OpCallInvoke || in.Op == OpObjectValue)) {
							bad("captured receiver cannot escape its receiver operations")
						}
					}
					if releasedElements[id] || referenceOwners[id] != 0 && releasedElements[referenceOwners[id]] {
						bad("use after element reference release")
					}
					if reader := arrayReaderSlots[id]; reader != 0 && arrayReaderReleased[reader] {
						bad("array reader slot used after release")
					}
					if movedOwners[id] || movedOwners[objectOwners[id]] {
						bad("owner used after it was moved")
					}
				}
				preparedExchange := in.Op == OpObjectExchange && len(in.Args) > 0 && objectExchangeReady[in.Args[0]]
				fileGetRetired := in.Op == OpFileGet && len(in.Args) == 3 && retired[in.Args[2]]
				if in.Op != OpInstallMove && (ReferenceBarrier(program, in, args) || in.Effects&WritesStorage != 0 && in.Op != OpStore && in.Op != OpTry) {
					// Record preparation may call a provider that rewrites retired
					// fields. Publication intentionally does not retire them again.
					ref := ValueID(0)
					if in.Op == OpPrepareRecord && len(in.Args) > 0 && retired[in.Args[0]] {
						ref = in.Args[0]
					}
					clear(retired)
					if ref != 0 {
						retired[ref] = true
					}
					clear(retireSources)
					clear(unlockedResults)
					clear(objectExchangeReady)
				}
				if in.Moves != 0 {
					at := StoreMoveOperand(in.Op)
					if at < 0 || at >= len(in.Args) || in.Moves != 1<<uint(at) {
						bad("only a managed store can move its stored operand")
					} else {
						destination := Type{}
						if in.Op == OpStoreManaged {
							if target := slot(in.Slot); target != nil {
								destination = target.Type
							}
						} else if len(args) > 0 && args[0].Form == Reference {
							destination = args[0]
							destination.Form = Value
						}
						id := in.Args[at]
						_, owned := ownedPositions[id]
						if !StorableOwner(args[at]) || destination != args[at] || !owned {
							bad("move requires an owned String, UDT or typed array and matching destination storage")
						}
						// Unlike a String value, a record can expose field references.
						// An unused aggregate temporary cannot have such aliases.
						if usedRecordOwners[id] {
							bad("record move requires a previously unused owner")
						}
						movedOwners[id] = true
					}
				}
				if at := ConsumeOwnerOperand(in.Op); at >= 0 && at < len(in.Args) {
					id := in.Args[at]
					_, owned := ownedPositions[id]
					if in.Op == OpInstallMove {
						if !owned {
							bad("install_move requires an independently owned value")
						}
						if (args[at].Scalar == Record || args[at].Scalar == ArrayRecord) && usedRecordOwners[id] {
							bad("record installation requires a previously unused owner")
						}
						movedOwners[id] = true
					} else if !owned && !(in.Op == OpObjectExchange && nullObjects[id]) {
						bad("object consumption requires an owned Object (or Nothing for exchange)")
					} else if owned {
						movedOwners[id] = true
					}
				}
				if at := ConditionalConsumeOperand(in.Op); at >= 0 && at < len(in.Args) && Managed(args[at]) {
					id := in.Args[at]
					if _, owned := ownedPositions[id]; !owned && !immortalOwners[id] {
						bad("dynamic assignment requires an independently owned or immortal RHS")
					}
					movedOwners[id] = true
				}
				for i, id := range in.Args {
					if args[i].Form == Value && (args[i].Scalar == Record || args[i].Scalar == ArrayRecord) {
						usedRecordOwners[id] = true
					}
				}
				verifyLocale(program, p, in, args, bad)
				if in.Effects&MayRaise != 0 {
					if !in.Type.IsResult() || ii+1 >= len(s.Instructions) || s.Instructions[ii+1].Op != OpTry || len(s.Instructions[ii+1].Args) != 1 || s.Instructions[ii+1].Args[0] != in.ID {
						bad("fallible operation needs Result and an immediate try continuation")
					}
				} else if in.Type.IsResult() {
					bad("Result producer must declare MayRaise")
				}
				if in.Op != OpTry && in.OnError != NoErrorContinuation {
					bad("error continuation belongs to try")
				}
				plain := in.Type
				plain.Form = Value
				var expected Effects
				arity := func(n int) bool {
					if len(args) != n {
						bad("incorrect operand count")
						return false
					}
					return true
				}
				if in.Op != OpCallNames && in.Op != OpCallQuery && in.Op != OpCallInvoke && (in.Member != "" || in.Invocation != 0) {
					bad("unexpected invocation payload")
				}
				switch in.Op {
				case OpLSetBytes:
					expected = WritesStorage
					if !arity(2) || args[0].Scalar != Record || args[0].Form != Reference || args[1].Scalar != Record || args[1].IsResult() || plain != (Type{Scalar: Void}) {
						bad("byte LSet requires a record destination reference and record source")
					} else {
						for _, t := range args {
							if t.Record == 0 || int(t.Record) > len(program.Records) || !program.Records[t.Record-1].PlainData {
								bad("byte LSet requires cached plain-data record types")
							}
						}
					}
				case OpAlignWidth:
					expected = MayRaise
					if !arity(1) || !SameType(args[0], Type{Scalar: String, Form: Reference}) && args[0] != (Type{Scalar: Variant, Form: Reference}) || plain != (Type{Scalar: Long}) {
						bad("alignment width requires String/Variant storage and returns Long")
					}
					if len(args) > 0 && args[0].StringLength != 0 {
						bad("fixed String width must come from its declaration")
					}
				case OpLSetString, OpRSetString:
					expected = MayRaise | ManagesLifetime
					if !arity(2) || !SameType(args[0], Type{Scalar: String}) || args[1] != (Type{Scalar: Long}) || !SameType(plain, Type{Scalar: String}) {
						bad("string alignment requires String, Long and returns String")
					}
				case OpGraphics:
					expected = GraphicsEffects
					if in.Graphics == nil {
						bad("missing graphics operation")
						break
					}
					want, err := in.Graphics.OperandTypes()
					if err != nil {
						bad(err.Error())
					} else if arity(len(want)) {
						for i, typ := range want {
							if !compatibleValueType(args[i], typ) {
								bad("invalid graphics operand type")
							}
						}
					}
					if plain != (Type{Scalar: Void}) {
						bad("graphics operation must return Void")
					}
				case OpCallQuery, OpCallNames, OpCallInvoke, OpCallFailure, OpCallResult, OpCallRelease, OpCallLet, OpCallConvert, OpCallArgument, OpCallBorrowReference, OpCallVariantSlotRef:
					expected = verifyCOMCallOperation(program, in, args, bad)
					if in.Op == OpCallBorrowReference && len(args) == 1 {
						rawCallReferences[in.ID] = args[0]
					}
				case OpVTableInvoke:
					expected = verifyVTableCall(program, in, args, bad)
				case OpVTableVariantOut:
					expected = COMCallEffects | MayRaise | WritesAmbientErr
					ref := Type{Scalar: Variant, Form: Reference}
					if !arity(1) || args[0] != ref || in.Type != ResultOf(ref) {
						bad("vtable Variant output requires Variant storage")
					}
				case OpDispatchInvoke, OpArrayCell, OpVariantSlotRef, OpVariantSlotPublish, OpVariantSlotRelease, OpObjectSlotCheck, OpArrayCheck:
					expected = verifyCOMSendOperation(program, p, in, args, bad)
				case OpRaiseEvent:
					expected = RaiseEventEffects
					event := program.Event(in.Event)
					if event == nil {
						bad("unknown event")
						break
					}
					if p.Class != in.Event.Class || p.Receiver == 0 {
						bad("event can only be raised by its declaring class on Me")
					}
					if !arity(len(event.Parameters)) || plain != (Type{Scalar: Void}) {
						bad("event dispatch signature differs")
					}
					for i, param := range event.Parameters {
						want := param.Type
						if i < len(args) && !param.ByRef && want == (Type{Scalar: Variant}) && args[i] == (Type{Scalar: BorrowedVariantHeader}) && preparedCallOwners[borrowedHeaderOwners[in.Args[i]]] {
							continue
						}
						if param.ByRef {
							want.Form = Reference
						}
						if i < len(args) && (param.ByRef && args[i] != want || !param.ByRef && !compatibleValueType(args[i], want)) {
							bad("event argument violates value/alias type")
						}
					}
				case OpObjectValue:
					expected = MayRaise | ManagesLifetime | WritesStorage | InvocationEffects(program)
					if len(args) == 2 && args[1] != (Type{Scalar: InvocationCapture}) {
						bad("object value conversion requires a receiver capture")
					}
					if in.Integer < 0 || in.Integer > 2 || len(args) == 2 && in.Integer != 0 {
						bad("invalid number of default members")
					}
					if len(args) != 1 && len(args) != 2 || args[0].Scalar != Variant || args[0].Form != Value && args[0].Form != Reference || plain != (Type{Scalar: Variant}) {
						bad("invalid object value conversion")
					}
				case OpRTCCallByName:
					expected = MayRaise | ManagesLifetime | WritesStorage | CallsExternal | InvocationEffects(program)
					if !arity(5) || !ObjectValue(args[0]) || args[1] != (Type{Scalar: LongPtr}) || args[2] != (Type{Scalar: Long}) || args[3] != (Type{Scalar: ArrayVariant, Form: Reference}) || args[4] != (Type{Scalar: Long}) || plain != (Type{Scalar: Variant}) {
						bad("rtcCallByName requires Object, LongPtr, Long, Variant() storage, Long and returns Variant")
					}
				case OpCallByName:
					expected = MayRaise | ManagesLifetime | WritesStorage | CallsExternal | InvocationEffects(program)
					if len(args) < 3 || !ObjectValue(args[0]) || !SameType(args[1], Type{Scalar: String}) || args[2] != (Type{Scalar: Long}) || plain != (Type{Scalar: Variant}) {
						bad("CallByName requires Object, String, Long and returns Variant")
					}
					for i := 3; i < len(args); i++ {
						if args[i] != (Type{Scalar: BorrowedVariantHeader}) && (args[i].Scalar != Variant || args[i].IsResult()) {
							bad("CallByName arguments require Variant values, typed views or borrowed headers")
						}
					}
				case OpInvocationCapture:
					expected = MayRaise | ManagesLifetime
					if !arity(1) || args[0] != (Type{Scalar: Variant}) && args[0] != (Type{Scalar: Variant, Form: Reference}) || in.Type != ResultOf(Type{Scalar: InvocationCapture}) {
						bad("invalid receiver capture")
					}
				case OpObjectAutoLoad:
					expected = MayRaise | ManagesLifetime | WritesStorage
					ref := plain
					ref.Form = Reference
					if !arity(1) || !ObjectValue(plain) || plain.Scalar == ObjectInstanceOf || args[0] != ref ||
						plain.Class != in.Class || in.Class != 0 && (int(in.Class) > len(program.Classes) || in.Integer != 0) ||
						in.Class == 0 && (in.Integer < 1 || in.Integer > 3) {
						bad("invalid lazy object load")
					}
				case OpClassNew:
					expected = MayRaise | ManagesLifetime
					want := InstanceOf(in.Class)
					if in.Class != 0 && int(in.Class) <= len(program.Classes) && program.Classes[in.Class-1].COM != nil {
						want = ViewOf(in.Class)
					}
					if !arity(0) || plain != want {
						bad("invalid class construction")
					}
				case OpClassCast, OpClassCastMove:
					expected = MayRaise | ManagesLifetime
					want := Type{Scalar: Object}
					if in.Class != 0 {
						want = ViewOf(in.Class)
					}
					if !arity(1) || !ObjectValue(args[0]) || plain != want {
						bad("invalid object view conversion")
					} else if in.Class != 0 && compatibleValueType(args[0], want) {
						bad("already selected views require object copy or move")
					}
				case OpObjectUnchecked:
					if !arity(1) || args[0] != (Type{Scalar: Object}) || plain != DeclaredAs(in.Class) {
						bad("unchecked object requires a pointer and a declared type")
					}
				case OpObjectCopy, OpObjectMove:
					expected = ManagesLifetime
					if !arity(1) || plain.Scalar != ObjectViewOf || !compatibleValueType(args[0], plain) {
						bad("object copy or move requires a selected view")
					}
				case OpRequireNonNothing:
					expected = MayRaise
					if !arity(1) || args[0] != ViewOf(in.Class) || plain != InstanceOf(in.Class) ||
						in.Class == 0 || int(in.Class) > len(program.Classes) || !program.Classes[in.Class-1].Sealed {
						bad("require_non_nothing requires a selected view of a sealed class")
					}
				case OpClassCheck, OpInterfaceCheck:
					expected = MayRaise
					want := InstanceOf(in.Class)
					if in.Op == OpInterfaceCheck {
						want = ViewOf(in.Class)
						if ii+2 >= len(s.Instructions) {
							bad("interface check requires a try followed by its interface call")
						} else {
							extract, call := s.Instructions[ii+1], s.Instructions[ii+2]
							if extract.Op != OpTry || len(extract.Args) != 1 || extract.Args[0] != in.ID ||
								call.Op != OpInterfaceCall || len(call.Args) == 0 || call.Args[0] != extract.ID {
								bad("interface check requires a try followed by its interface call")
							} else {
								if checkedInterfaceCalls == nil {
									checkedInterfaceCalls = make(map[ValueID]int)
								}
								checkedInterfaceCalls[extract.ID] = ii + 2
							}
						}
					}
					if !arity(1) || !ObjectValue(args[0]) || plain != want ||
						in.Class != 0 && int(in.Class) <= len(program.Classes) && program.Classes[in.Class-1].COM != nil ||
						in.Op == OpInterfaceCheck && !implementedClasses[in.Class] {
						bad("invalid class receiver check")
					}
				case OpEventStore:
					expected = RaiseEventEffects
					if !arity(2) || args[0] != InstanceOf(in.Class) || !ObjectValue(args[1]) || plain != (Type{Scalar: Void}) {
						bad("event store requires an exact receiver and an Object value")
					} else if in.Class != 0 && int(in.Class) <= len(program.Classes) {
						fields := program.Classes[in.Class-1].Fields
						if int(in.Field) >= len(fields) || !fields[in.Field].WithEvents || !compatibleValueType(args[1], fields[in.Field].Type) {
							bad("event store requires a compatible WithEvents field")
						} else if class := fields[in.Field].Class; class != 0 && int(class) <= len(program.Classes) &&
							program.Classes[class-1].COM != nil && args[1] != ViewOf(class) {
							bad("imported WithEvents store requires the selected object view")
						}
					}
				case OpClassFieldRef:
					if !arity(1) || args[0] != InstanceOf(in.Class) {
						bad("field requires an exact receiver")
					} else {
						owner := objectOwners[in.Args[0]]
						if owner == 0 {
							owner = in.Args[0]
						}
						if _, live := ownedPositions[owner]; !live || movedOwners[owner] {
							bad("field requires a live receiver owner")
						}
						objectOwners[in.ID] = owner
					}
					if in.Class != 0 && int(in.Class) <= len(program.Classes) {
						fields := program.Classes[in.Class-1].Fields
						if int(in.Field) >= len(fields) {
							bad("unknown class field")
						} else {
							want := fields[in.Field].Type
							want.Form = Reference
							if in.Type != want {
								bad("class field reference type differs")
							}
						}
					}
				case OpGosubPush, OpGosubPop:
					if in.Op == OpGosubPush {
						gosubPushes++
					} else {
						gosubPops++
					}
					if ii != len(s.Instructions)-2 {
						bad("GoSub stack operation must immediately precede the region terminator")
					}
					expected = MayRaise | WritesStorage | ManagesLifetime
					if !arity(0) {
						bad("GoSub operations have no operands")
					}
					if in.Op == OpGosubPush && (plain != (Type{Scalar: Void}) || s.End != Gosub) {
						bad("push requires a GoSub region")
					}
					if in.Op == OpGosubPop && (plain != (Type{Scalar: GosubAddress}) || s.End != GosubReturn) {
						bad("pop requires a GoSub Return region")
					}
				case OpParamArrayPack:
					expected = MayRaise | WritesStorage | ManagesLifetime
					if len(args) < 1 {
						bad("missing ParamArray destination")
						break
					}
					if args[0] != (Type{Scalar: ArrayVariant, Form: Reference}) || plain != (Type{Scalar: Void}) {
						bad("invalid ParamArray destination")
					}
					for _, a := range args[1:] {
						if a != (Type{Scalar: Variant}) && a != (Type{Scalar: Variant, Form: Reference}) {
							bad("invalid ParamArray argument")
						}
					}
				case OpTypeOf:
					expected = MayRaise
					if !arity(1) || args[0] != (Type{Scalar: Variant}) || plain != (Type{Scalar: Boolean}) || int(in.Class) > len(program.Classes) || in.Integer < 0 || in.Integer > 3 || in.Class != 0 && in.Integer != 0 {
						bad("TypeOf requires a Variant snapshot and a class, built-in kind, or Object target")
					}
				case OpObjectCheck:
					expected = MayRaise
					if !arity(2) || !ObjectValue(args[0]) || args[1] != (Type{Scalar: Long}) || plain != (Type{Scalar: Void}) {
						bad("invalid virtual class check")
					}
				case OpObjectNew:
					expected = MayRaise | ManagesLifetime
					if !arity(1) || args[0] != (Type{Scalar: Long}) || plain != (Type{Scalar: Object}) {
						bad("invalid virtual constructor")
					}
				case OpObjectNull:
					if !arity(0) || !ObjectValue(in.Type) || in.Type.Scalar == ObjectInstanceOf {
						bad("invalid Nothing")
					}
					nullObjects[in.ID] = true
				case OpSkipIfSameReference:
					if !arity(2) || args[0].Form != Reference || args[0].Scalar != Record || args[1] != args[0] || in.Type != (Type{Scalar: Void}) || s.End != Continue && s.End != Jump {
						bad("alias skip requires identical nominal record references in a continuing region")
					}
				case OpPrepareRecord:
					expected = RecordPreparationEffects(program, plain)
					if !arity(2) || args[0].Form != Reference || args[0].Scalar != Record || plain != (Type{Scalar: Record, Record: args[0].Record}) || args[1].Scalar != Record || args[1].Record != args[0].Record || args[1].IsResult() || in.Integer != 0 && in.Integer != CopyPreserving || in.Integer == 0 && (args[1] != args[0] || !retired[in.Args[0]]) {
						bad("record preparation requires checked destination retirement and a matching source unless copy_preserving")
					}
				case OpRetireReference:
					if len(args) == 1 && args[0].Scalar == Record && args[0].Record != 0 && int(args[0].Record) <= len(program.Records) && program.Records[args[0].Record-1].ANSIOf != 0 {
						owner := in.Args[0]
						if externalOwnerHandles[owner] != 0 && !ansiRecordPublished[owner] {
							bad("converted record cleanup precedes publication")
						}
						ansiRecordReleased[owner] = true
					}
					expected = MayRaise | WritesStorage | ManagesLifetime | WritesAmbientErr
					t := Type{}
					if len(args) > 0 {
						t = args[0]
						t.Form = Value
					}
					if !arity(1) || args[0].Form != Reference || !RetirableOwner(t) || t.Scalar == Variant && !nativeVariantReferences[in.Args[0]] || Array(t) && !owningArrays[in.Args[0]] || plain != (Type{Scalar: RetireStatus}) || in.Integer != 0 && (in.Integer != CopyPreserving || t.Scalar != Record || t.Record == 0 || int(t.Record) > len(program.Records) || program.Records[t.Record-1].PlainData) {
						bad("retirement requires String, record, known owning Variant storage or known owning typed array storage and returns RetireStatus")
					} else {
						retireSources[in.ID] = retirement{reference: in.Args[0]}
					}
				case OpPrepareVariantSet:
					expected = MayRaise | ManagesLifetime | CallsExternal
					if !arity(1) || args[0] != (Type{Scalar: Variant}) || plain != (Type{Scalar: Variant}) {
						bad("Variant Set preparation requires a Variant value and returns Variant")
					}
				case OpPrepareObjectExchange:
					expected = MayRaise | WritesStorage | ManagesLifetime | WritesAmbientErr
					if !arity(1) || args[0] != (Type{Scalar: Variant, Form: Reference}) || !nativeVariantReferences[in.Args[0]] || plain != (Type{Scalar: RetireStatus}) {
						bad("object exchange preparation requires known owning Variant storage and returns RetireStatus")
					} else {
						retireSources[in.ID] = retirement{reference: in.Args[0], objectExchange: true}
					}
				case OpRequireUnlocked:
					expected = MayRaise
					if !arity(1) || args[0] != (Type{Scalar: RetireStatus}) && !(Array(args[0]) && args[0].Form == Reference) || plain != (Type{Scalar: Void}) {
						bad("require_unlocked requires RetireStatus or a borrowed array reference and returns Void")
					} else if args[0].Scalar == RetireStatus {
						unlockedResults[in.ID] = retireSources[in.Args[0]]
						// Checking an immutable status again is valid, but cannot
						// authorize another installation of the retired destination.
						delete(retireSources, in.Args[0])
					}
				case OpInstallMove:
					if len(in.Args) == 2 {
						if owner := decodedAnsiOwners[in.Args[1]]; owner != 0 {
							ansiPublished[owner] = true
						}
					}
					expected = WritesStorage | ManagesLifetime
					t := Type{}
					if len(args) > 0 {
						t = args[0]
						t.Form = Value
					}
					if !arity(2) || args[0].Form != Reference || !RetirableOwner(t) || args[1] != t || in.Type != (Type{Scalar: Void}) {
						bad("install_move requires matching managed storage and value and returns Void")
					} else {
						if !retired[in.Args[0]] {
							bad("install_move requires checked retirement of the same reference")
						}
						clear(retired)
						clear(retireSources)
						clear(unlockedResults)
						clear(objectExchangeReady)
					}
				case OpObjectExchange:
					expected = WritesStorage | ManagesLifetime
					want := Type{Scalar: Object}
					if arity(2) && IsObject(args[0]) {
						want = args[0]
						want.Form = Value
					}
					if !arity(2) || args[0].Form != Reference || !IsObject(args[0]) && args[0].Scalar != Variant ||
						!compatibleValueType(args[1], want) || in.Type != (Type{Scalar: Object}) {
						bad("object exchange requires Object storage and an Object owner")
					}
					if len(args) > 0 && args[0] == (Type{Scalar: Variant, Form: Reference}) && !preparedExchange {
						bad("Variant object exchange requires checked object exchange preparation of the same reference")
					}
				case OpObjectRelease:
					expected = ManagesLifetime | WritesAmbientErr | MayRaise
					if !arity(1) || !ObjectValue(args[0]) || in.Type != ResultOf(Type{Scalar: Void}) {
						bad("object release requires an Object owner and returns a Void Result")
					}
				case OpObjectEqual:
					if !arity(2) || !ObjectValue(args[0]) || !ObjectValue(args[1]) || in.Type != (Type{Scalar: Boolean}) {
						bad("invalid object identity")
					}
				case OpTestAssert:
					expected = MayRaise | ManagesLifetime | WritesStorage
					if len(args) < 1 || !ObjectValue(args[0]) || plain != (Type{Scalar: Void}) || in.Integer < 1 || in.Integer > 13 || len(in.Names) != len(args)-1 {
						bad("invalid assertion call")
					}
					for _, a := range args[1:] {
						if a != (Type{Scalar: Variant}) && !ObjectValue(a) {
							bad("invalid assertion argument")
						}
					}
				case OpErrRaise:
					expected = MayRaise | WritesStorage | ManagesLifetime | WritesAmbientErr
					if !arity(5) || plain.Scalar != Void {
						bad("invalid Err.Raise")
					}
					for _, t := range args {
						if t != (Type{Scalar: Variant}) {
							bad("Err.Raise requires value snapshots")
						}
					}
				case OpErrClear:
					expected = WritesStorage | ManagesLifetime | WritesAmbientErr
					if !arity(0) || plain.Scalar != Void {
						bad("invalid Err.Clear")
					}
				case OpErrGet:
					expected = MayRaise | ReadsAmbientErr
					if Managed(plain) {
						expected |= ManagesLifetime
					}
					if !arity(1) || args[0] != (Type{Scalar: Long}) || plain.Scalar != Long && plain.Scalar != String {
						bad("invalid Err property read")
					}
				case OpErrSet:
					expected = MayRaise | WritesStorage | ManagesLifetime | WritesAmbientErr
					if !arity(2) || args[0] != (Type{Scalar: Long}) || args[1] != (Type{Scalar: Variant}) || plain.Scalar != Void {
						bad("invalid Err property write")
					}
				case OpWithCheck:
					expected = MayRaise
					target := slot(in.Slot)
					if !arity(0) || target == nil || target.Type.Scalar != Receiver || plain.Scalar != Void {
						bad("invalid With check")
					}
				case OpKeepElement, OpWithCapture, OpWithReference:
					target := slot(in.Slot)
					if target == nil || target.Kind != LoopState {
						bad("capture requires persistent scope storage")
						break
					}
					if in.Op == OpKeepElement {
						expected = WritesStorage | ManagesLifetime
						if len(in.Args) == 1 {
							movedElements[in.Args[0]] = true
						}
						if !arity(1) || !Element(target.Type) || args[0] != target.Type || plain.Scalar != Void {
							bad("invalid captured element")
						}
					} else if in.Op == OpWithCapture {
						expected = WritesStorage
						if !arity(1) || target.Type.Scalar != Receiver || args[0] != WithReferenceType(target.Type) || plain.Scalar != Void {
							bad("invalid With capture")
						}
					} else {
						expected = 0
						if ii < 2 || s.Instructions[ii-2].Op != OpWithCheck || s.Instructions[ii-2].Slot != in.Slot {
							bad("With reference requires a checked capture")
						}
						if !arity(0) || target.Type.Scalar != Receiver || in.Type != WithReferenceType(target.Type) {
							bad("invalid With reference")
						}
					}
				case OpErrorResult:
					expected = MayRaise
					if !arity(0) || plain != (Type{Scalar: Void}) || in.Integer <= 0 || in.Integer > 65535 {
						bad("error_result requires a constant language error and Result<Void>")
					}
				case OpBorrowRecord:
					if !arity(1) || args[0].Scalar != Record || args[0].Form != Value || in.Type != (Type{Scalar: Record, Record: args[0].Record, Form: Reference}) {
						bad("record borrowing requires an owned record value and its matching reference")
					} else if _, owned := ownedPositions[in.Args[0]]; !owned {
						bad("borrowed record storage requires a region owner")
					}
				case OpFieldRef:
					if !arity(1) || args[0].Scalar != Record || args[0].IsResult() || args[0].Record == 0 || int(args[0].Record) > len(program.Records) {
						bad("field access requires a resolved UDT")
						break
					}
					fields := program.Records[args[0].Record-1].Fields
					if int(in.Field) >= len(fields) {
						bad("invalid UDT field index")
						break
					}
					want := fields[in.Field].Type
					want.Form = Reference
					if in.Type != want {
						bad("field reference type differs from its declaration")
					}
					referenceOwners[in.ID] = referenceOwners[in.Args[0]]
				case OpCondition:
					if !arity(1) || args[0].Form != Value || (args[0].Scalar < Boolean || args[0].Scalar > Variant) && !Wide(args[0]) || args[0].Scalar == String || plain.Scalar != Boolean {
						bad("invalid condition coercion")
					}
					if len(args) == 1 && args[0].Scalar == Variant {
						expected = MayRaise
					}
				case OpCheckInitialized:
					expected = MayRaise
					if !arity(1) || args[0] != (Type{Scalar: Boolean}) || plain.Scalar != Void {
						bad("initialization check requires Boolean and Void result")
					}
				case OpCheckDispatch:
					expected = MayRaise
					if !arity(1) || args[0] != (Type{Scalar: Integer}) || plain.Scalar != Void {
						bad("dispatch check requires Integer and Void result")
					}
				case OpForValue, OpForTest:
					expected = MayRaise
					if in.Op == OpForValue {
						expected |= ManagesLifetime
						if !arity(4) {
							bad("a For value requires a value, start, limit and step")
						}
					} else if !arity(3) {
						bad("a For test requires three operands")
					}
					for _, t := range args {
						if t != (Type{Scalar: Variant}) {
							bad("dynamic For operations require Variant operands")
						}
					}
					if in.Op == OpForValue && plain != (Type{Scalar: Variant}) || in.Op == OpForTest && plain.Scalar != Boolean {
						bad("invalid dynamic For result")
					}
				case OpEachArray, OpEachAdopt, OpEachAcquire,
					OpEachNext, OpEachObjectNext, OpEachClear, OpEachIndex, OpEachCount,
					OpEachElement, OpEachAdvance, OpEachObjectCheck, OpEachUnknown, OpEachMissing, OpEachSourceRelease, OpUnknownReference:
					expected = verifyEachOperation(program, p, in, args, bad)
				case OpArrayIndex:
					expected = MayRaise | ManagesLifetime
					if len(args) < 2 || len(args) > 61 || args[0] != (Type{Scalar: InvocationCapture}) || !captures[in.Args[0]] {
						bad("dynamic index requires a captured receiver and indices")
					}
					if in.Type != ResultOf(Type{Scalar: ElementVariant}) {
						bad("dynamic index requires an owned Variant element token")
					}
					for i, arg := range args {
						if i != 0 && !CaptureIndex(arg) {
							bad("dynamic indices require Long, Integer, Byte or Variant values")
						}
					}
				case OpArrayResize, OpArrayErase, OpArrayBound:
					expected = MayRaise
					minimum := 1
					if in.Op == OpArrayResize {
						minimum = 5
						expected |= WritesStorage | ManagesLifetime
					}
					if in.Op == OpArrayErase {
						expected |= WritesStorage | ManagesLifetime
					}
					if in.Op == OpArrayBound {
						minimum = 3
					}
					if len(args) < minimum || args[0].Form != Reference || !Array(args[0]) && args[0].Scalar != Variant {
						bad("array operation requires array or Variant storage and arguments")
					}
					for i, arg := range args {
						if i == 0 {
							continue
						}
						if arg != (Type{Scalar: Long}) {
							bad("array bounds/indices require Long values")
						}
					}
					switch in.Op {
					case OpArrayResize:
						fixed := len(args) > 0 && args[0].Scalar == ArrayString && in.Integer >= 0 && in.Integer <= 65535 && in.Class == 0
						if len(args) > 0 && args[0].Scalar == ArrayString && int64(args[0].StringLength) != in.Integer {
							bad("String array resize width differs from its type")
						}
						if !fixed && (int(in.Class) > len(program.Classes) || in.Integer < 0 || in.Integer > 3 || in.Class != 0 && in.Integer != 0 || (in.Class != 0 || in.Integer != 0) && len(args) > 0 && args[0].Scalar != ArrayObject && args[0].Scalar != Variant) {
							bad("invalid object array constraint")
						}
						if !fixed && len(args) > 1 && (args[0].Scalar == ArrayObject || in.Class != 0 || in.Integer != 0) {
							tagOK := false
							for _, definition := range s.Instructions[:ii] {
								if definition.ID == in.Args[1] && definition.Op == OpConstant && definition.Type == (Type{Scalar: Long}) && definition.Integer == 9 {
									tagOK = true
								}
							}
							if !tagOK || args[0].Scalar == ArrayObject && (args[0].Class != in.Class || int64(args[0].Builtin) != in.Integer) {
								bad("object array resize differs from its element constraint")
							}
						}
						if len(args) > 123 || (len(args)-3)%2 != 0 || plain.Scalar != Void {
							bad("resize requires paired bounds and Void result")
						}
					case OpArrayErase:
						if !arity(1) || plain.Scalar != Void {
							bad("erase requires Void result")
						}
					case OpArrayBound:
						if !arity(3) || plain.Scalar != Long {
							bad("array bound requires dimension, selector, and Long result")
						}
					}
				case OpArrayLocateRef:
					expected = MayRaise
					if len(args) < 2 || len(args) > 61 || args[0].Form != Reference || !Array(args[0]) {
						bad("locate_ref requires a typed array reference and subscripts")
					} else {
						element := ElementType(args[0])
						element.Form = Reference
						if in.Type != ResultOf(element) {
							bad("locate_ref result differs from the array element reference")
						}
					}
					for i, arg := range args {
						if i > 0 && arg != (Type{Scalar: Long}) {
							bad("array bounds/indices require Long values")
						}
					}
				case OpArrayRefAcquire:
					expected = MayRaise | ManagesLifetime
					if !arity(1) || args[0].Form != Reference || !Element(plain) {
						bad("reference acquisition requires an array element reference")
					} else {
						element := args[0]
						element.Form = Value
						if ElementOf(element) != plain {
							bad("reference acquisition differs from the referenced element")
						}
					}
				case OpElementRef:
					want := Type{}
					if len(args) > 0 {
						want = ElementType(args[0])
						want.Form = Reference
					}
					if !arity(1) || !Element(args[0]) || in.Type != want {
						bad("element reference differs from lock token")
					}
					if len(args) == 1 {
						referenceOwners[in.ID] = in.Args[0]
					}
				case OpReleaseElement:
					expected = ManagesLifetime
					capture := len(args) == 1 && args[0] == (Type{Scalar: InvocationCapture})
					if !arity(1) || !capture && !Element(args[0]) || args[0].Form != Value || plain.Scalar != Void {
						bad("release requires an owned element token or receiver")
					}
					if len(args) == 1 && !capture {
						releasedElements[in.Args[0]] = true
					}
				case OpLetByRefVariant, OpSetByRefVariant:
					expected = MayRaise | WritesStorage | ManagesLifetime | WritesAmbientErr
					if !arity(2) || args[0] != (Type{Scalar: Variant, Form: Reference}) || !ByRefVariantSource(args[1], in.Op == OpSetByRefVariant) || plain != (Type{Scalar: Void}) {
						bad("dynamic Variant assignment requires a Variant binding and a prepared RHS of a supported type")
					}
				case OpReadReference, OpWriteReference:
					want := Type{}
					if len(args) > 0 {
						want = args[0]
						want.Form = Value
					}
					// Integral storage has no invalid encodings: its reads and
					// writes produce no Result and need no Try.
					if !IntegralStorage(want) {
						expected = MayRaise
					}
					if in.Op == OpWriteReference {
						expected |= WritesStorage
						if IsObject(want) || want.Scalar == Variant {
							expected |= EventConnectionEffects(program)
						}
					}
					if Managed(want) {
						expected |= ManagesLifetime
					}
					if len(args) == 0 || args[0].Form != Reference || args[0].Scalar < Void || Element(args[0]) {
						bad("read/write requires typed storage")
					}
					if in.Op == OpWriteReference && want.Scalar == Record && want.Record != 0 && int(want.Record) <= len(program.Records) && !program.Records[want.Record-1].PlainData {
						bad("managed record stores require explicit preparation, retirement and install_move")
					}
					if in.Op == OpWriteReference && want == (Type{Scalar: String}) && !in.MovesArg(1) {
						bad("String reference stores require a moved operand")
					}
					if in.Op == OpReadReference && in.Integer != 0 && (in.Integer != 1 || plain != (Type{Scalar: Variant})) {
						bad("only a Variant read can keep an array reference")
					}
					if in.Op == OpReadReference {
						if !arity(1) || plain != want {
							bad("reference load type differs")
						}
					} else if !arity(2) || !compatibleValueType(args[1], want) || plain.Scalar != Void {
						bad("reference store type differs")
					}
				case OpLoadManaged, OpStoreManaged:
					expected = MayRaise | ManagesLifetime
					target := slot(in.Slot)
					if target == nil || !Managed(target.Type) {
						bad("managed storage requires String or Variant slot")
						break
					}
					if in.Op == OpLoadManaged {
						if target.AutoNew != 0 || target.AutoClass != 0 {
							expected |= WritesStorage
						}
						if !arity(0) || plain != target.Type {
							bad("managed load type differs")
						}
					} else {
						expected |= WritesStorage
						if target.Type.Scalar == Record && target.Type.Record != 0 && int(target.Type.Record) <= len(program.Records) && !program.Records[target.Type.Record-1].PlainData {
							bad("managed record stores require explicit preparation, retirement and install_move")
						}
						if target.Type.Scalar == FixedString {
							bad("fixed String destination requires an explicit fixed write")
						}
						if IsObject(target.Type) || target.Type.Scalar == Variant {
							expected |= EventConnectionEffects(program)
						}
						if !arity(1) || !compatibleValueType(args[0], target.Type) || plain.Scalar != Void {
							bad("managed store type differs")
						}
					}
				case OpBox:
					expected = MayRaise | ManagesLifetime
					if !arity(1) || !VariantPayload(args[0]) || plain != (Type{Scalar: Variant}) {
						bad("invalid Variant boxing")
					}
				case OpUnbox:
					expected = MayRaise | ManagesLifetime
					if !arity(1) || args[0] != (Type{Scalar: Variant}) && args[0] != (Type{Scalar: Variant, Form: Reference}) || !VariantPayload(plain) || IsObject(plain) && plain.Scalar != Object {
						bad("invalid Variant conversion")
					}
				case OpVariantConstant:
					if !arity(0) || in.Type != (Type{Scalar: Variant}) || in.Integer < 0 || in.Integer > 2 {
						bad("invalid Empty/Null/Missing constant")
					}
				case OpPrepareObjectArrayView:
					expected = MayRaise | WritesStorage | ManagesLifetime
					if !arity(1) || args[0].Form != Reference || args[0].Scalar != ArrayObject || in.Type != (Type{Scalar: Void, Form: Result}) {
						bad("object array Variant preparation requires declared array storage")
					}
					if len(in.Args) == 1 {
						preparedObjectArrays[in.Args[0]] = true
					}
				case OpPrepareCallValue:
					expected = MayRaise | ManagesLifetime | CallsExternal
					if CallValueDefault(in) {
						expected |= WritesStorage | InvocationEffects(program)
					}
					if in.Integer < 0 || in.Integer > 1 {
						bad("invalid number of default members")
					}
					if !arity(1) || args[0] != (Type{Scalar: Variant, Form: Reference}) || plain != (Type{Scalar: Variant}) {
						bad("call value preparation requires Variant storage and returns its optional owner")
					}
				case OpCallValueHeader:
					if !arity(1) || args[0] != (Type{Scalar: Variant}) || !preparedCallOwners[in.Args[0]] || in.Type != (Type{Scalar: BorrowedVariantHeader}) {
						bad("call value header requires a successful call value preparation owner")
					} else {
						borrowedHeaderOwners[in.ID] = in.Args[0]
					}
				case OpBorrowVariantHeader:
					if !arity(1) || !BorrowVariantHeaderSource(args[0]) || in.Type != (Type{Scalar: BorrowedVariantHeader}) {
						bad("borrowing requires scalar, String, Object or Variant values or storage")
					}
					if len(in.Args) == 1 && args[0].Form == Value {
						borrowedHeaderOwners[in.ID] = in.Args[0]
					}
				case OpVariantRef:
					if in.Class != 0 || in.Integer != 0 {
						bad("a Variant view carries no object constraint")
					}
					if !arity(1) || args[0].Form != Reference || (!ScalarValue(args[0]) || args[0].Scalar == Variant) && !Wide(args[0]) && !Array(args[0]) && !RawObjectReference(args[0]) || in.Type != (Type{Scalar: Variant, Form: Reference}) && in.Type != (Type{Scalar: BorrowedVariantHeader}) {
						bad("typed Variant alias requires typed storage")
					}
					if in.Type.Scalar != BorrowedVariantHeader && len(args) == 1 && args[0].Scalar == ArrayObject && !preparedObjectArrays[in.Args[0]] {
						bad("object array Variant alias requires checked IID descriptor preparation")
					}
					if len(args) >= 1 && args[0].Scalar == FixedString {
						bad("fixed String Variant arguments require copy-in/copy-out")
					}
					if len(args) >= 1 {
						referenceOwners[in.ID] = referenceOwners[in.Args[0]]
					}
				case OpStrPtr:
					expected = MayRaise | WritesStorage | ManagesLifetime
					if !arity(2) || args[0] != (Type{Scalar: Variant, Form: Reference}) && !((args[0].Scalar == String || args[0].Scalar == FixedString) && args[0].Form == Reference) || args[1] != (Type{Scalar: String, Form: Reference}) || plain != (Type{Scalar: LongPtr}) {
						bad("StrPtr requires String/Variant storage and String temporary, returning LongPtr")
					}
				case OpObjPtr:
					if !arity(1) || !ObjectValue(args[0]) || in.Type != (Type{Scalar: LongPtr}) {
						bad("ObjPtr requires an Object value and returns LongPtr")
					}
				case OpVarPtr:
					if !arity(1) || args[0].Form != Reference || !(ScalarValue(args[0]) || Wide(args[0]) || Array(args[0]) || args[0].Scalar == Record || RawObjectReference(args[0])) || in.Type != (Type{Scalar: LongPtr}) {
						bad("VarPtr requires native storage and returns LongPtr")
					}
					if len(args) == 1 {
						referenceOwners[in.ID] = referenceOwners[in.Args[0]]
					}
				case OpZeroMemory:
					expected = WritesStorage
					if !arity(2) || args[0] != (Type{Scalar: LongPtr}) || !SameType(args[1], args[0]) || in.Type != (Type{Scalar: Void}) {
						bad("raw zero requires a destination pointer and LongPtr byte count")
					}
				case OpAnsiStringLength:
					if !arity(1) || args[0] != (Type{Scalar: LongPtr}) || in.Type != (Type{Scalar: Long}) {
						bad("ANSI length requires a pointer and returns Long")
					}
				case OpPerformanceCounter, OpPerformanceFrequency, OpLocalSystemTime:
					expected = WritesStorage | ReadsClock
					want := Type{Scalar: Long}
					if in.Op == OpLocalSystemTime {
						expected |= MayRaise
						want = Type{Scalar: Void}
					} else {
						expected |= WritesAmbientErr
					}
					if !arity(1) || args[0] != (Type{Scalar: LongPtr}) || !SameType(plain, want) {
						bad("native clock requires an output pointer and its declared result type")
					}
				case OpSleep:
					expected = MayRaise | CallsExternal
					if !arity(1) || args[0] != (Type{Scalar: Long}) || plain != (Type{Scalar: Void}) {
						bad("sleep requires DWORD milliseconds and returns Void")
					}
				case OpMoveMemory:
					expected = WritesStorage
					if !arity(3) || args[0] != (Type{Scalar: LongPtr}) || !SameType(args[1], args[0]) || !SameType(args[2], args[0]) || in.Type != (Type{Scalar: Void}) {
						bad("raw memory copy requires destination/source pointers and a LongPtr byte count")
					}
				case OpVarType, OpIsEmpty, OpIsNull, OpIsMissing, OpIsArray:
					want := Boolean
					if in.Op == OpVarType {
						want = Integer
					}
					if in.Op != OpIsMissing && in.Type.IsResult() {
						// Without a result it queries the value itself, not a default member.
						expected = MayRaise | ManagesLifetime
					}
					if !arity(1) || args[0].Scalar != Variant || args[0].IsResult() || plain != (Type{Scalar: want}) {
						bad("invalid Variant query")
					}
				case OpDecimalConstant:
					if !arity(0) || in.Type != (Type{Scalar: Variant}) || in.Decimal[3]&^uint32(0x801f) != 0 || in.Decimal[3]&255 > 28 {
						bad("invalid Decimal constant")
					}
				case OpConstant:
					valid := fits(in.Integer, in.Type)
					if Floating(in.Type) {
						valid = in.Integer == 0 && !math.IsInf(in.Float, 0) && !math.IsNaN(in.Float) && (in.Type.Scalar != Single || float64(float32(in.Float)) == in.Float)
					}
					if in.Type.Scalar == Date {
						valid = in.Integer == 0 && vbadate.Valid(in.Float)
					}
					if !arity(0) || in.Type.Form != Value || !valid {
						bad("invalid typed literal")
					}
				case OpStringLiteral, OpNullString:
					if !arity(0) || !SameType(in.Type, Type{Scalar: StringLiteral}) || in.Op == OpNullString && len(in.Units) != 0 {
						bad("invalid String constant")
					}
				case OpConcat:
					expected = MayRaise | ManagesLifetime
					if plain.Scalar == Variant {
						if !arity(2) || !SameType(args[0], plain) || !SameType(args[1], plain) {
							bad("Variant concat requires Variant operands")
						}
						break
					}
					if !arity(2) || !SameType(args[0], Type{Scalar: String}) || !SameType(args[1], args[0]) || !SameType(plain, args[0]) {
						bad("concat requires two Strings")
					}
				case OpStaticLen, OpStaticLenB:
					if !arity(1) || args[0].Scalar != Record || args[0].Record == 0 || (args[0].Form != Reference && args[0].Form != Value) || plain != (Type{Scalar: Long}) {
						bad("static length requires record storage/value and returns Long")
					}
				case OpPointerSize:
					if !arity(0) || (plain != (Type{Scalar: Integer}) && plain != (Type{Scalar: Long})) {
						bad("pointer size requires no operands and returns Integer or Long")
					}
				case OpLen, OpLenB:
					if plain.Scalar == Variant {
						expected = MayRaise | ManagesLifetime
						if !arity(1) || args[0] != (Type{Scalar: Variant}) {
							bad("Variant length requires Variant")
						}
						break
					}
					if in.Op == OpLenB {
						expected = MayRaise
					}
					if !arity(1) || (args[0] != (Type{Scalar: String}) && args[0] != (Type{Scalar: String, Form: Reference})) || plain != (Type{Scalar: Long}) {
						bad("length requires String value/reference and returns Long")
					}
				case OpStringFirstByte:
					expected = MayRaise
					if !arity(1) || plain != (Type{Scalar: Byte}) ||
						(args[0] != (Type{Scalar: String}) && args[0] != (Type{Scalar: String, Form: Reference}) &&
							args[0] != (Type{Scalar: StringLiteral}) && !(args[0].Scalar == FixedString && args[0].Form == Value)) {
						bad("String first-byte read requires String contents and returns Byte")
					}
				case OpBootClockRead:
					expected = MayRaise | ReadsClock
					if !arity(0) || plain != (Type{Scalar: LongLong}) {
						bad("boot clock read requires no operands and returns LongLong")
					}
				case OpTickCount32:
					if !arity(1) || args[0] != (Type{Scalar: LongLong}) || plain != (Type{Scalar: Long}) {
						bad("tick count conversion requires LongLong and returns Long")
					}
				case OpChrW:
					expected = MayRaise
					if !arity(1) || args[0] != (Type{Scalar: Long}) || !SameType(plain, Type{Scalar: String}) {
						bad("ChrW requires Long and returns String")
					}
				case OpEnd:
					expected = CallsExternal | WritesStorage | ReadsFileState | WritesFileState
					if !arity(0) || plain != (Type{Scalar: Void}) || s.End != Halt || ii != len(s.Instructions)-1 {
						bad("End requires no operands, returns Void and terminates a halt region")
					}
				case OpStop, OpBeep:
					expected = CallsExternal | WritesStorage
					if in.Op == OpBeep {
						expected |= MayRaise
					}
					if !arity(0) || plain != (Type{Scalar: Void}) {
						bad("Stop/Beep requires no operands and returns Void")
					}
				case OpDebugPrint, OpDebugPrintControl:
					expected = MayRaise | CallsExternal | WritesStorage | ManagesLifetime
					first := Type{Scalar: Variant}
					if in.Op == OpDebugPrintControl {
						first = Type{Scalar: Long}
					}
					if !arity(2) || !SameType(args[0], first) || args[1] != (Type{Scalar: Long}) || plain != (Type{Scalar: Void}) {
						bad("invalid debug print operands or result")
					}
				case OpFileNumber:
					expected = MayRaise | ManagesLifetime
					if !arity(1) || args[0] != (Type{Scalar: Variant}) || plain != (Type{Scalar: Long}) {
						bad("file number requires Variant and returns Long")
					}
				case OpFileCheck:
					expected = MayRaise | ReadsFileState
					if !arity(2) || args[0] != (Type{Scalar: Long}) || !SameType(args[1], args[0]) || plain != (Type{Scalar: Void}) {
						bad("file mode check requires Long, Long and returns Void")
					}
				case OpFilePosition:
					expected = MayRaise
					if !arity(1) || args[0] != (Type{Scalar: Long}) || plain != (Type{Scalar: Void}) {
						bad("file position check requires Long and returns Void")
					}
				case OpFileOpen, OpFileClose, OpFileCloseAll, OpFilePrint, OpFilePrintControl, OpFileLock, OpFileName, OpFileLineInput, OpFileSeek, OpFileGet, OpFilePut, OpFileWrite, OpFileInput, OpFileReadText:
					expected = MayRaise | CallsExternal | ReadsFileState | WritesFileState | ManagesLifetime
					want := Type{Scalar: Void}
					types := []Type{{Scalar: Long}}
					switch in.Op {
					case OpFileOpen:
						types = []Type{{Scalar: String}, {Scalar: Long}, {Scalar: Long}, {Scalar: Long}, {Scalar: Long}, {Scalar: Long}}
					case OpFileLock:
						types = []Type{{Scalar: Long}, {Scalar: Long}, {Scalar: Long}, {Scalar: Long}}
					case OpFileName:
						types = []Type{{Scalar: String}, {Scalar: String}}
					case OpFileCloseAll:
						types = nil
					case OpFilePrint, OpFileWrite:
						types = []Type{{Scalar: Long}, {Scalar: Variant}, {Scalar: Long}}
					case OpFilePrintControl:
						types = []Type{{Scalar: Long}, {Scalar: Long}, {Scalar: Long}}
					case OpFileLineInput:
						want = Type{Scalar: String}
					case OpFileSeek:
						types = []Type{{Scalar: Long}, {Scalar: Long}}
					case OpFileInput:
						types = []Type{{Scalar: Long}, {Scalar: Long}}
						want = Type{Scalar: Variant}
					case OpFileReadText:
						types = []Type{{Scalar: Long}, {Scalar: Long}}
						want = Type{Scalar: String}
						if plain == (Type{Scalar: Variant}) {
							want = plain
						}
						if in.Integer != 0 && in.Integer != 1 {
							bad("invalid file input count mode")
						}
					case OpFileGet, OpFilePut:
						types = []Type{{Scalar: Long}, {Scalar: Long}, {Scalar: ArrayByte, Form: Reference}}
						if in.Integer < 0 || in.Integer > 65535 || in.Integer != 0 && (len(args) != 3 || args[2].Scalar != ArrayString) {
							bad("invalid fixed String file array width")
						}
						if len(args) == 3 && args[2].Scalar == ArrayString && int64(args[2].StringLength) != in.Integer {
							bad("String file array width differs from its type")
						}
						if len(args) == 3 && args[2].Scalar == ArrayRecord && args[2].Form == Reference {
							e := ElementType(args[2])
							if binaryFileRecord(e, program.Records, 0) {
								types[2] = args[2]
							}
						}
						if len(args) == 3 && (binaryFileType(args[2]) || args[2].Form == Reference && binaryFileRecord(args[2], program.Records, 0)) {
							types[2] = args[2]
						}
						if in.Op == OpFileGet {
							expected |= WritesStorage
							if len(args) == 3 && args[2].Scalar == Record && args[2].Record != 0 && int(args[2].Record) <= len(program.Records) && !program.Records[args[2].Record-1].PlainData && !fileGetRetired {
								bad("managed record Get requires checked retirement of the same destination")
							}
						}
					}
					if !arity(len(types)) || !SameType(plain, want) {
						bad("invalid file operation result/arity")
					} else {
						for i, t := range types {
							if !SameType(args[i], t) {
								bad("invalid file operand")
							}
						}
					}
				case OpMid:
					expected = MayRaise | ManagesLifetime
					if !arity(3) || args[0] != (Type{Scalar: String}) || args[1] != (Type{Scalar: Long}) || args[2] != (Type{Scalar: Long}) || plain != (Type{Scalar: String}) {
						bad("Mid requires String, Long, Long and returns String")
					}
				case OpMidCheck, OpMidAssign:
					expected = MayRaise
					count := 3
					if in.Op == OpMidAssign {
						count = 4
						expected |= WritesStorage | ManagesLifetime
					}
					if !arity(count) || (args[0] != (Type{Scalar: String, Form: Reference}) && (args[0].Scalar != FixedString || args[0].Form != Reference)) || args[1] != (Type{Scalar: Long}) || !SameType(args[2], args[1]) || plain != (Type{Scalar: Void}) {
						bad("Mid mutation requires String storage and Long bounds")
					}
					if in.Op == OpMidAssign && len(args) == 4 && (args[0].Scalar == FixedString && args[3] != (Type{Scalar: StringView}) || args[0].Scalar != FixedString && args[3] != (Type{Scalar: String})) {
						bad("Mid replacement requires String")
					}
				case OpLoad, OpStore, OpAddress:
					target := slot(in.Slot)
					if target == nil {
						bad("unknown storage")
						break
					}
					if target.Type.Scalar == Enumerator {
						bad("enumerator slots require enumeration operations")
					}
					switch in.Op {
					case OpLoad:
						if AtomicSlot(program, p, in.Slot) {
							expected |= Synchronizes
						}
						if Managed(target.Type) && !BorrowedSinkLoad(p, in) {
							bad("managed slots require a fallible managed load")
						}
						if !arity(0) || !SameType(in.Type, target.Type) {
							bad("load type differs from storage")
						}
					case OpAddress:
						if AtomicSlot(program, p, in.Slot) {
							bad("atomic global cannot have an ordinary storage alias")
						}
						want := target.Type
						want.Form = Reference
						if !arity(0) || in.Type != want {
							bad("address must alias storage of exactly the same type")
						}
					case OpStore:
						expected = WritesStorage
						if AtomicSlot(program, p, in.Slot) {
							expected |= Synchronizes
						}
						if Managed(target.Type) {
							bad("managed slots require a fallible managed store")
						}
						if !arity(1) || !compatibleValueType(args[0], target.Type) || in.Type != (Type{Scalar: Void}) || in.ID != 0 {
							bad("store requires a scalar of exactly the storage type and no result")
						}
					}
				case OpFloatAssign:
					expected = MayRaise | WritesStorage
					if len(args) == 2 && args[1].Scalar == Variant {
						expected |= ManagesLifetime
					}
					if !arity(2) || args[0].Form != Reference || !(Floating(args[0]) || args[0].Scalar == Date) || !(Floating(args[1]) || args[1] == (Type{Scalar: Variant})) || plain != (Type{Scalar: Void}) {
						bad("floating assignment requires floating storage and a typed floating or Variant source")
					}
				case OpConvert:
					if len(args) == 1 && args[0] == (Type{Scalar: StringLiteral}) {
						switch plain.Scalar {
						case StringView, FixedString:
							if in.Type.Form != Value {
								bad("literal view/fixed conversion must be infallible")
							}
						case String, Variant:
							expected = MayRaise | ManagesLifetime
						default:
							bad("StringLiteral can only convert to StringView, FixedString, String or Variant")
						}
						break
					}
					if plain.Scalar == FixedString {
						if !arity(1) || args[0] != (Type{Scalar: StringView}) || in.Type.Form != Value {
							bad("FixedString conversion requires a StringView and an exact width")
						}
						break
					}
					if len(args) == 1 && args[0].Scalar == FixedString && plain == (Type{Scalar: String}) {
						expected = MayRaise | ManagesLifetime
						if args[0].Form != Value {
							bad("FixedString conversion requires an evaluated value")
						}
						break
					}
					if len(args) == 1 && args[0] == (Type{Scalar: StringView}) {
						if plain == (Type{Scalar: Currency}) {
							expected = MayRaise
							break
						}
						expected = MayRaise | ManagesLifetime
						if plain != (Type{Scalar: String}) && plain != (Type{Scalar: Variant}) {
							bad("StringView can only materialize as String or Variant")
						}
						break
					}
					if plain.Scalar == StringView {
						if !arity(1) || (args[0] != (Type{Scalar: String}) && args[0] != (Type{Scalar: String, Form: Reference}) && (args[0].Scalar != FixedString || args[0].Form != Value)) || in.Type != (Type{Scalar: StringView}) {
							bad("StringView conversion requires a String value/reference or a FixedString value")
						}
						break
					}
					if len(args) == 1 {
						if effects, ok := TypedTextConversionEffects(args[0], plain); ok {
							expected = effects
							break
						}
					}
					if len(args) == 1 && BooleanConversion(args[0], plain) {
						effects, _ := BooleanConversionEffects(args[0], plain)
						expected = effects
						break
					}
					if len(args) == 1 {
						if effects, ok := IntegerConversionEffectsForTarget(args[0], plain, program.PointerBits); ok {
							expected = effects
							break
						}
						if effects, ok := SingleConversionEffects(args[0], plain); ok {
							expected = effects
							break
						}
						if effects, ok := DoubleConversionEffects(args[0], plain); ok {
							expected = effects
							break
						}
						if effects, ok := CurrencyConversionEffectsForProfile(args[0], plain, program.PointerBits, program.CurrencyLongLongCompatible); ok {
							expected = effects
							break
						}
					}
					if arity(1) && (Wide(args[0]) || Wide(plain)) {
						var ok bool
						expected, ok = WideConversionEffectsForTarget(args[0], plain, program.PointerBits)
						if !ok {
							bad("unsupported wide conversion")
						}
						break
					}
					if !arity(1) || (!numeric(args[0]) && !(args[0] == (Type{Scalar: Boolean}) && numeric(plain))) || !numeric(plain) || plain.Scalar == Byte || SameType(args[0], plain) {
						bad("unsupported conversion")
					} else if plain.Scalar == Integer && args[0].Scalar != Boolean && args[0].Scalar != Byte || Floating(args[0]) && (plain.Scalar == Long || plain.Scalar == Single) {
						expected = MayRaise
					}
				case OpPower, OpLike:
					expected = MayRaise
					operand := Type{Scalar: Double}
					result := operand
					if in.TextCompare && in.Op != OpLike {
						bad("text comparison requires a comparison or Like")
					}
					if in.Op == OpLike {
						operand.Scalar = String
						result.Scalar = Boolean
					}
					if plain.Scalar == Variant {
						expected |= ManagesLifetime
						operand, result = plain, plain
					}
					if !arity(2) || plain != result {
						bad("invalid power/Like operands or result")
					}
					for _, t := range args {
						if t != operand {
							bad("power/Like operands require the prepared scalar type")
						}
					}
				case OpAdd, OpSubtract, OpMultiply, OpNegate, OpDivide:
					expected = MayRaise
					if plain.Scalar == Variant {
						expected |= ManagesLifetime
					}
					n := 2
					if in.Op == OpNegate {
						n = 1
					}
					if in.Op == OpDivide && len(args) == 3 {
						n = 3
						expected |= WritesStorage
						if plain.Scalar != Double || args[2] != (Type{Scalar: Double, Form: Reference}) {
							bad("division failure destination requires ref<Double>")
						}
					}
					currency := plain == (Type{Scalar: Currency}) && (in.Op == OpAdd || in.Op == OpSubtract || in.Op == OpMultiply || in.Op == OpNegate)
					if !arity(n) || !numeric(plain) && plain.Scalar != Variant && !currency || in.Op == OpDivide && !Floating(plain) && plain.Scalar != Variant {
						bad("invalid checked arithmetic operands")
					}
					operands := args
					if in.Op == OpDivide && len(args) == 3 {
						operands = args[:2]
					}
					for _, t := range operands {
						if !SameType(t, plain) {
							bad("arithmetic operand types differ")
						}
					}

				case OpIntegerDivide, OpModulo:
					expected = MayRaise
					if plain.Scalar == Variant {
						expected |= ManagesLifetime
					}
					if !arity(2) || !integral(plain) && plain != (Type{Scalar: Variant}) {
						bad("invalid integral division result")
					}
					for _, t := range args {
						if !SameType(t, plain) {
							bad("integral division operand types differ")
						}
					}
				case OpRadixView:
					if !arity(1) || args[0].Form != Value || !(args[0].Scalar == Boolean || args[0].Scalar == Byte || args[0].Scalar == Integer || args[0].Scalar == Long || Wide(args[0])) || in.Type != (Type{Scalar: StringView}) || in.Integer != 8 && in.Integer != 16 {
						bad("radix view requires an integral value, base 8/16 and StringView result")
					}
				case OpScalarLibrary:
					expected = MayRaise
					if Managed(plain) {
						expected |= ManagesLifetime
					}
					n := stdlib.ScalarArity(in.Library)
					if arity(n) {
						result, ok := LookupScalarLibrary(in.Library, args[0])
						if !ok || !SameType(result, plain) {
							bad("invalid scalar library member, operand or result")
						}
						for i := 1; i < n; i++ {
							if !SameType(args[i], ScalarLibraryParameter(in.Library, i)) {
								bad("invalid prepared scalar library operand")
							}
						}
					}
				case OpLibraryCall:
					expected = MayRaise
					signature, ok := LookupPreparedLibraryCall(in.Library, args)
					if !ok {
						bad("unknown or unsupported library member")
					} else {
						expected = signature.Effects
						if !signature.AcceptsArity(len(args)) {
							bad("invalid library argument count")
						}
						if !SameType(plain, signature.Result) {
							bad("invalid library result type")
						}
					}
					for i, t := range args {
						if ok && !signature.AcceptsArgument(i, t) {
							if signature.Call == stdlib.SnapshotCall {
								bad("library arguments require Variant snapshots")
							} else {
								bad("library arguments require declared typed values")
							}
						}
					}
				case OpNot, OpAnd, OpOr, OpXor, OpEqv, OpImp:
					n := 2
					if in.Op == OpNot {
						n = 1
					}
					if plain.Scalar == Variant {
						expected = MayRaise | ManagesLifetime
					} else if in.Type.Form != Value || (plain.Scalar < Boolean || plain.Scalar > Long) && !Wide(plain) {
						bad("invalid logical operation")
					}
					arity(n)
					for _, t := range args {
						if !SameType(t, plain) {
							bad("logical operand types differ")
						}
					}
				case OpEqual, OpNotEqual, OpLess, OpLessEqual, OpGreater, OpGreaterEqual:
					// The final optional Long is reserved for locale/comparison mode.
					// Variant comparisons retain their separate required coercion mode.
					base := 2
					if plain.Scalar == Variant {
						base = 3
					}
					if len(args) != base && len(args) != base+1 {
						bad("invalid comparison arity")
						break
					}
					if len(args) == base+1 && args[base] != (Type{Scalar: Long}) {
						bad("comparison locale/mode must be Long")
					}
					if plain.Scalar == Variant {
						expected = MayRaise | ManagesLifetime
						if args[0] != (Type{Scalar: Variant}) || !SameType(args[1], args[0]) || args[2] != (Type{Scalar: Long}) {
							bad("dynamic comparison requires Variant operands and coercion mode")
						}
						break
					}
					if in.TextCompare {
						// The locale's Text mode can be unavailable.
						expected = MayRaise
						if len(args) != 2 || args[0] != (Type{Scalar: StringView}) {
							bad("text comparison requires two String operands")
						}
					}
					if effects, ok := TypedComparisonEffects(args[0], args[1]); ok && plain == (Type{Scalar: Boolean}) && len(args) == 2 {
						expected = effects
						break
					}
					if Floating(args[0]) {
						expected = MayRaise
					}
					if !SameType(args[0], args[1]) || args[0].Form != Value || (args[0].Scalar < Boolean || args[0].Scalar > Double) && !Wide(args[0]) && args[0].Scalar != Currency && args[0].Scalar != StringView || plain != (Type{Scalar: Boolean}) {
						bad("invalid comparison types")
					}
				case OpAddressOf:
					expected = AddressOfEffects
					if !arity(0) || plain != (Type{Scalar: LongPtr}) || in.Callee == 0 || int(in.Callee) > len(program.Procedures) || !CallbackSignature(program.Procedures[in.Callee-1], program.Records) {
						bad("invalid AddressOf callback signature")
					}
				case OpExternalAcquire:
					expected = ExternalCallEffects
					if !arity(0) || plain != (Type{Scalar: ExternalHandle}) || in.External == 0 || int(in.External) > len(program.Externals) {
						bad("invalid external acquisition")
					} else if !program.Externals[in.External-1].PtrSafe && program.PointerBits != 32 {
						bad("Declare without PtrSafe requires a 32-bit source profile")
					} else {
						x := program.Externals[in.External-1]
						if _, ok := ExternalResultType(x.ReturnType, program.Records); !ok {
							bad("unsupported external result type")
						}
						for _, p := range x.Parameters {
							if t, ok := ExternalParameterNativeType(p, program.Records); !ok || t.Scalar == Void {
								bad("unsupported external parameter")
							}
						}
					}
				case OpExternalResolve:
					expected = ExternalCallEffects
					if !arity(1) || args[0] != (Type{Scalar: ExternalHandle}) || plain != (Type{Scalar: Void}) || in.External == 0 || externalHandles[in.Args[0]] != in.External || externalResolved[in.Args[0]] {
						bad("resolve requires its matching unresolved external handle")
					} else {
						externalResolved[in.Args[0]] = true
						ownersAtResolution[in.Args[0]] = len(owned)
					}
				case OpExternalCodePage:
					if !arity(1) || args[0] != (Type{Scalar: ExternalHandle}) || plain != (Type{Scalar: Long}) || externalHandles[in.Args[0]] == 0 {
						bad("code page requires an acquired external handle")
					}
				case OpAnsiEncode:
					expected = MayRaise | ManagesLifetime
					if len(args) == 3 {
						expected |= WritesStorage
					}
					if len(args) != 2 && len(args) != 3 || args[0] != (Type{Scalar: StringView}) || args[1] != (Type{Scalar: Long}) || len(args) == 2 && plain != (Type{Scalar: AnsiBstr}) || len(args) == 3 && (args[2] != (Type{Scalar: String, Form: Reference}) || plain != (Type{Scalar: Void})) {
						bad("ANSI encoding requires a StringView and code page")
					}
				case OpAnsiDecode:
					expected = MayRaise | ManagesLifetime
					if !arity(2) || args[0] != (Type{Scalar: AnsiBstr}) && args[0] != (Type{Scalar: String, Form: Reference}) || args[1] != (Type{Scalar: Long}) || plain != (Type{Scalar: String}) {
						bad("ANSI decoding requires an ANSI owner and code page")
					} else if args[0].Scalar == AnsiBstr && externalOwnerHandles[in.Args[0]] == 0 {
						bad("ANSI decoding requires an invoked owner")
					}
				case OpAnsiRelease:
					expected = ManagesLifetime
					if !arity(1) || args[0] != (Type{Scalar: AnsiBstr}) || plain != (Type{Scalar: Void}) {
						bad("ANSI release requires an ANSI owner")
					} else {
						ansiReleased[in.Args[0]] = true
					}
				case OpDispatchRelease:
					expected = ExternalCallEffects &^ MayRaise
					if !arity(1) || args[0] != (Type{Scalar: DispatchRef}) || plain != (Type{Scalar: Void}) {
						bad("interface release requires an owned interface")
					} else {
						dispatchReleased[in.Args[0]] = true
					}
				case OpArrayAllocateLike:
					expected = MayRaise | ManagesLifetime
					t := Type{}
					if len(args) != 0 {
						t = args[0]
						t.Form = Value
					}
					if !arity(1) || !Array(t) || args[0].Form != Reference || plain != t || (in.Integer != -1 && (t != (Type{Scalar: ArrayString}) || in.Integer != 0 && in.Integer != 8)) {
						bad("array allocation requires a typed array reference and compatible storage metadata")
					}
				case OpArrayLength, OpArrayIsFixed:
					want := Type{Scalar: LongLong}
					if in.Op == OpArrayIsFixed {
						want = Type{Scalar: Boolean}
					}
					if !arity(1) || !Array(args[0]) || args[0].Form != Reference || plain != want {
						bad("array geometry requires a typed array reference")
					}
				case OpArrayFlatRef:
					want := Type{}
					if len(args) != 0 {
						want = ElementType(args[0])
						want.Form = Reference
					}
					if !arity(2) || !Array(args[0]) || args[0].Form != Reference || args[1] != (Type{Scalar: LongLong}) || in.Type != want {
						bad("flat array access requires typed storage and a bounded flat index")
					}
				case OpArrayReader:
					expected = MayRaise | ManagesLifetime | WritesStorage
					if !arity(2) || args[0] != (Type{Scalar: ArrayString, Form: Reference}) || args[1] != args[0] || plain != (Type{Scalar: ArrayReader}) {
						bad("array reader requires an owned variable-String array reference and its binding")
					}
				case OpArrayReaderSlot, OpArrayReaderSource:
					if !arity(1) || args[0] != (Type{Scalar: ArrayReader}) || in.Type != (Type{Scalar: ArrayString, Form: Reference}) {
						bad("array reader projection requires a live descriptor owner")
					} else {
						arrayReaderSlots[in.ID] = in.Args[0]
						arrayReaderArguments[in.ID] = in.Op == OpArrayReaderSlot
					}
				case OpArrayReaderRelease:
					expected = ExternalCallEffects &^ MayRaise
					if !arity(1) || args[0] != (Type{Scalar: ArrayReader}) || plain != (Type{Scalar: Void}) {
						bad("array reader release requires a descriptor owner")
					} else {
						arrayReaderReleased[in.Args[0]] = true
					}

				case OpAnsiFixedEncode, OpAnsiFixedDecode:
					expected = MayRaise | ManagesLifetime | WritesStorage
					if !arity(3) || plain != (Type{Scalar: Void}) || args[2] != (Type{Scalar: Long}) {
						bad("fixed ANSI conversion requires destination, source and codepage")
					} else {
						fixed, bytes := args[1], args[0]
						if in.Op == OpAnsiFixedDecode {
							fixed, bytes = bytes, fixed
						}
						if fixed.Scalar != FixedString || fixed.Form != Reference || bytes.Scalar != Record || bytes.Form != Reference || bytes.Record == 0 || int(bytes.Record) > len(program.Records) || program.Records[bytes.Record-1].ByteWidth != fixed.StringLength {
							bad("fixed ANSI conversion requires matching Unicode width and byte buffer")
						}
					}
				case OpForeignExport, OpForeignImport:
					expected = MayRaise | ManagesLifetime | CallsExternal
					if !arity(1) || args[0].Form != Reference || !(Array(plain) || plain.Scalar == Variant || RawObjectReference(args[0])) {
						bad("foreign ownership copy requires a Variant, Object or typed array reference")
					} else {
						want := plain
						want.Form = Reference
						if args[0] != want {
							bad("foreign ownership copy changes its field type")
						}
					}

				case OpDeclareRecordResultPrepare:
					expected = ExternalCallEffects
					if len(in.Args) != 0 {
						for _, position := range foreignPreparations {
							if position > ownedPositions[in.Args[0]] {
								bad("record result storage must precede converted argument preparation")
							}
						}
					}

					if !arity(1) || args[0] != (Type{Scalar: ExternalHandle}) || plain.Scalar != DeclareRecordResult || externalHandles[in.Args[0]] == 0 || int(externalHandles[in.Args[0]]) > len(program.Externals) || externalResolved[in.Args[0]] || recordResults[in.Args[0]] != 0 {
						bad("record result preparation requires an acquired unresolved handle and independent owner")
					} else {
						x := program.Externals[externalHandles[in.Args[0]]-1]
						result, _ := ExternalNativeType(x.ReturnType)
						if result != (Type{Scalar: Record, Record: plain.Record}) {
							bad("record result owner must match its record result declaration")
						}
					}
				case OpDeclareRecordResultImport:
					expected = ExternalCallEffects
					if !arity(1) || args[0].Scalar != DeclareRecordResult || args[0].Form != Value || plain != (Type{Scalar: Record, Record: args[0].Record}) || !recordResultInvoked[in.Args[0]] || recordResultImported[in.Args[0]] {
						bad("record result import requires its matching invoked unused owner")
					} else {
						for _, owner := range externalOwnerOrder[externalOwnerHandles[in.Args[0]]] {
							if values[owner].Scalar == AnsiBstr && !ansiPublished[owner] {
								bad("record result import requires complete argument publication")
							}
						}
						recordResultImported[in.Args[0]] = true
					}
				case OpDeclareRecordResultRelease:
					expected = ExternalCallEffects &^ MayRaise
					if !arity(1) || args[0].Scalar != DeclareRecordResult || args[0].Form != Value || plain != (Type{Scalar: Void}) {
						bad("record result release requires an owning result")
					} else {
						if recordResultInvoked[in.Args[0]] && !recordResultImported[in.Args[0]] {
							bad("record result must be imported before normal release")
						}
						if recordResultInvoked[in.Args[0]] {
							for _, owner := range externalOwnerOrder[externalOwnerHandles[in.Args[0]]] {
								if owner == in.Args[0] {
									continue
								}
								released := false
								switch values[owner].Scalar {
								case AnsiBstr:
									released = ansiReleased[owner]
								case Record:
									released = ansiRecordReleased[owner] || program.Records[values[owner].Record-1].PlainData
								case ArrayReader:
									released = arrayReaderReleased[owner]
								}
								if !released {
									bad("record result cleanup must follow argument cleanup")
								}
							}
						}

						recordResultReleased[in.Args[0]] = true
					}

				case OpDeclareRecordArrayCheck:
					expected = MayRaise
					if !arity(1) || args[0].Scalar != ArrayRecord || args[0].Form != Reference || plain != (Type{Scalar: Void}) {
						bad("Declare record array check requires nominal array storage")
					} else {
						recordArrayChecks[in.Args[0]] = true
					}
				case OpExternalInvoke:
					expected = ExternalCallEffects &^ MayRaise
					if in.External == 0 || int(in.External) > len(program.Externals) {
						bad("invalid explicit external invocation")
						break
					}
					x := program.Externals[in.External-1]
					result, ok := ExternalResultType(x.ReturnType, program.Records)
					recordResult := result.Scalar == Record
					resultRecord := result.Record
					extra := 0
					if recordResult {
						result = Type{Scalar: Void}
						extra = 1
					}
					switch result.Scalar {
					case String:
						result = Type{Scalar: AnsiBstr}
					}
					if !ok || plain != result || !arity(len(x.Parameters)+1+extra) {
						bad("invalid explicit external signature")
						break
					}
					if args[0] != (Type{Scalar: ExternalHandle}) || externalHandles[in.Args[0]] != in.External || !externalResolved[in.Args[0]] || externalInvoked[in.Args[0]] {
						bad("invocation requires its matching resolved unused external handle")
						break
					}
					if recordResult {
						owner := in.Args[len(in.Args)-1]
						if args[len(args)-1] != (Type{Scalar: DeclareRecordResult, Record: resultRecord}) || recordResults[in.Args[0]] != owner || recordResultInvoked[owner] {
							bad("record invocation requires its matching prepared result owner")
						}
						recordResultInvoked[owner] = true
					}

					externalInvoked[in.Args[0]] = true
					for i, parameter := range x.Parameters {
						want, _ := ExternalNativeType(parameter.Type)
						if parameter.Array && want.Scalar == String {
							want = Type{Scalar: ArrayString, Form: Reference}
							if !arrayReaderArguments[in.Args[i+1]] {
								bad("String array argument requires a converted array reader slot")
							}
						} else if parameter.Array {
							if want.Scalar == Record && !recordArrayChecks[in.Args[i+1]] {
								bad("Declare record array requires a declaration layout check")
							}
							want = ArrayOf(want)
							want.Form = Reference
						} else if want.Scalar == Record {
							if DeclareAnsiRecordFields(program.Records, want.Record) {
								storage := RecordID(0)
								for _, record := range program.Records {
									if record.ANSIOf == want.Record {
										storage = record.ID
										break
									}
								}
								want = Type{Scalar: Record, Record: storage, Form: Reference}
							} else {
								want.Form = Reference
							}
						} else if want.Scalar == Variant && parameter.ByRef {
							want.Form = Reference
							if args[i+1] == (Type{Scalar: BorrowedVariantHeader}) {
								want = args[i+1]
							}
						} else if want.Scalar == Variant {
							want = Type{Scalar: BorrowedVariantHeader}
						} else if want.Scalar == String {
							want = Type{Scalar: AnsiBstr}
						} else if parameter.ByRef {
							want.Form = Reference
						}
						if want.Scalar == Record && want.Record != 0 && int(want.Record) <= len(program.Records) && program.Records[want.Record-1].ANSIOf != 0 {
							owner := in.Args[i+1]
							if externalOwnerHandles[owner] != 0 {
								bad("converted record arguments require independent storage")
							}
							externalOwnerHandles[owner] = in.Args[0]
							externalOwnerOrder[in.Args[0]] = append(externalOwnerOrder[in.Args[0]], owner)
						}
						if !compatibleValueType(args[i+1], want) {
							bad("external argument violates value/alias type")
						}
						if InternalResource(want) || arrayReaderSlots[in.Args[i+1]] != 0 {
							owner := in.Args[i+1]
							if reader := arrayReaderSlots[owner]; reader != 0 {
								owner = reader
							}
							if recordResult && ownedPositions[recordResults[in.Args[0]]] >= ownedPositions[owner] {
								bad("record result storage must be prepared before argument owners")
							}
							kind := externalOwnerKind(values[owner].Scalar)
							if position, ok := ownedPositions[owner]; !ok || position <= ownedPositions[in.Args[0]] {
								bad(kind + " owners must be acquired after their DLL activation")
							} else if position >= ownersAtResolution[in.Args[0]] {
								bad(kind + " arguments must be prepared before external resolution")
							}
							if externalOwnerHandles[owner] != 0 {
								bad(kind + " arguments require independent unused owners")
							}
							externalOwnerHandles[owner] = in.Args[0]
							externalOwnerOrder[in.Args[0]] = append(externalOwnerOrder[in.Args[0]], owner)
						}
					}
					if len(in.ExternalOrder) != 0 {
						seen := make(map[int]bool)
						if len(in.ExternalOrder) != len(x.Parameters) {
							bad("external invocation requires a source-order permutation")
						}
						for _, index := range in.ExternalOrder {
							if index < 0 || index >= len(x.Parameters) || seen[index] {
								bad("external invocation requires a source-order permutation")
							}
							seen[index] = true
						}
					}
					for _, index := range DeclareRecordPublicationOrder(x, in.ExternalOrder) {
						if t := values[in.Args[index+1]]; t.Scalar == Record && t.Record != 0 && program.Records[t.Record-1].ANSIOf != 0 {
							pendingRecordPublications = append(pendingRecordPublications, in.Args[index+1])
						}
					}

					// Foreign managed results are owned immediately, before any fallible
					// publication/import. Their cleanup needs the same DLL pin as arguments.
					if InternalResource(result) {
						externalOwnerHandles[in.ID] = in.Args[0]
						externalOwnerOrder[in.Args[0]] = append(externalOwnerOrder[in.Args[0]], in.ID)
					}

				case OpExternalRelease:
					expected = ExternalCallEffects &^ MayRaise
					if len(in.Args) != 0 {
						for _, owner := range externalOwnerOrder[in.Args[0]] {
							var released bool
							switch values[owner].Scalar {
							case AnsiBstr:
								released = ansiReleased[owner]
							case Record:
								released = ansiRecordReleased[owner] || program.Records[values[owner].Record-1].PlainData
							case ArrayReader:
								released = arrayReaderReleased[owner]
							case DeclareRecordResult:
								released = recordResultReleased[owner]
							}
							if !released {
								bad(fmt.Sprintf("%s owner %%%d must be released before its DLL pin", externalOwnerKind(values[owner].Scalar), owner))
							}
						}
					}

					if !arity(1) || args[0] != (Type{Scalar: ExternalHandle}) || externalHandles[in.Args[0]] == 0 || plain != (Type{Scalar: Void}) {
						bad("release requires an owned external handle")
					} else {
						externalReleased[in.Args[0]] = true
					}
				case OpCall, OpInterfaceCall:
					if in.Op == OpCall && in.Callee != 0 && int(in.Callee) <= len(program.Procedures) && program.Procedures[in.Callee-1].COMMember != nil {
						bad("imported COM member requires a CALL boundary at its source site")
					}
					if in.Callee == 0 || int(in.Callee) > len(program.Procedures) || program.Procedures[in.Callee-1] == nil {
						bad("unknown callee")
						break
					}
					callee := program.Procedures[in.Callee-1]
					if c := callee.RecordConversion; c != nil && c.Mode == "prepare" {
						foreignPreparations = append(foreignPreparations, ii)
					}

					if conversion := callee.RecordConversion; conversion != nil && conversion.Mode == "publish" && len(in.Args) == 3 {
						owner := in.Args[1]
						if len(pendingRecordPublications) == 0 || pendingRecordPublications[0] != owner || ansiRecordPublished[owner] {
							bad("record publication requires reverse source order and independent invoked storage")
						} else {
							ansiRecordPublished[owner] = true
							pendingRecordPublications = pendingRecordPublications[1:]
						}
					}
					if !callee.Sender.IsZero() || callee.COMReceiver != nil || callee.COMPublic != nil {
						bad("sender procedures cannot be called from IR")
					}
					if callee.Class != 0 {
						want := InstanceOf(callee.Class)
						if in.Op == OpInterfaceCall {
							want = ViewOf(callee.Class)
						}
						if len(args) == 0 || !compatibleValueType(args[0], want) {
							bad("instance call requires the receiver proof")
						}
					}
					expected = CallEffects(callee)
					if in.Op == OpInterfaceCall {
						expected = InterfaceCallEffects(program, in.Callee)
						if !interfaceMembers[in.Callee] {
							bad("callee is not an interface contract")
						}
					}
					if !arity(len(callee.Parameters)) || plain != callee.ReturnType {
						bad("call signature differs")
					}
					for i, id := range callee.Parameters {
						if i >= len(args) || id == 0 || int(id) > len(callee.Slots) {
							bad("invalid call parameter")
							continue
						}
						param := callee.Slots[id-1]
						want := param.Type
						if i == 0 && in.Op == OpInterfaceCall {
							want = ViewOf(callee.Class)
						}
						if param.ByRef {
							want.Form = Reference
						}
						if param.ByRef && args[i] != want || !param.ByRef && !compatibleValueType(args[i], want) {
							bad("call argument violates value/alias type")
						}
					}
				case OpTry:
					if ii > 0 && s.Instructions[ii-1].Op == OpPrepareCallValue {
						preparedCallOwners[in.ID] = true
					}
					if ii > 0 {
						previous := s.Instructions[ii-1]
						if previous.Op == OpAnsiDecode && len(previous.Args) == 2 {
							decodedAnsiOwners[in.ID] = previous.Args[0]
						} else if previous.Op == OpWriteReference && len(previous.Args) == 2 {
							if owner := decodedAnsiOwners[previous.Args[1]]; owner != 0 {
								ansiPublished[owner] = true
							}
						}
					}
					if plain.Scalar == DeclareRecordResult && ii > 0 && s.Instructions[ii-1].Op == OpDeclareRecordResultPrepare && len(s.Instructions[ii-1].Args) == 1 {
						handle := s.Instructions[ii-1].Args[0]
						recordResults[handle] = in.ID
						externalOwnerHandles[in.ID] = handle
						externalOwnerOrder[handle] = append(externalOwnerOrder[handle], in.ID)
					}

					if plain.Scalar == ExternalHandle && ii > 0 && s.Instructions[ii-1].Op == OpExternalAcquire {
						externalHandles[in.ID] = s.Instructions[ii-1].External
					}

					want := Type{}
					if len(args) > 0 {
						want = SuccessType(args[0])
					}
					if ii > 0 && s.Instructions[ii-1].Op == OpInvocationCapture {
						captures[in.ID] = true
					}
					if Managed(in.Type) && borrow == 0 {
						expected = ManagesLifetime
					}
					if !arity(1) || !args[0].IsResult() || in.Type != want || ii == 0 || s.Instructions[ii-1].ID != in.Args[0] || s.Instructions[ii-1].Effects&MayRaise == 0 || in.OnError != Propagate && in.OnError != PropagateOutOfMemory {
						bad("try must extract the immediately preceding Result with success and propagation continuations")
					}
				default:
					bad("unsupported operation")
				}
				if in.Type.Form&Reference != 0 && objectOwners[in.ID] == 0 {
					for _, id := range in.Args {
						if owner := objectOwners[id]; owner != 0 {
							objectOwners[in.ID] = owner
							break
						}
					}
				}
				if in.Type == (Type{Scalar: Variant, Form: Reference}) {
					switch in.Op {
					case OpAddress:
						if target := slot(in.Slot); target != nil && !target.ByRef {
							nativeVariantReferences[in.ID] = true
						}
					case OpFieldRef, OpClassFieldRef:
						nativeVariantReferences[in.ID] = true
					case OpTry:
						if ii > 0 && s.Instructions[ii-1].Op == OpArrayLocateRef && len(s.Instructions[ii-1].Args) > 0 && owningVariantArrays[s.Instructions[ii-1].Args[0]] {
							nativeVariantReferences[in.ID] = true
						}
					}
				}
				if in.Type == (Type{Scalar: ArrayVariant, Form: Reference}) {
					switch in.Op {
					case OpAddress:
						if target := slot(in.Slot); target != nil && !target.ByRef && !target.ParamArray {
							owningVariantArrays[in.ID] = true
						}
					case OpFieldRef, OpClassFieldRef:
						owningVariantArrays[in.ID] = true
					}
				}
				if Array(in.Type) && in.Type.Form == Reference {
					switch in.Op {
					case OpAddress:
						if target := slot(in.Slot); target != nil && OwningArraySlot(*target) {
							owningArrays[in.ID] = true
						}
					case OpFieldRef, OpClassFieldRef:
						owningArrays[in.ID] = true
					}
				}
				if in.Type.Scalar == RetireStatus && in.Op != OpRetireReference && in.Op != OpPrepareObjectExchange && in.Op != OpTry {
					bad("RetireStatus must come from retirement")
				}
				if in.Op == OpTry && len(in.Args) == 1 {
					if source := retireSources[in.Args[0]]; source.reference != 0 {
						retireSources[in.ID] = source
					}
					if source := unlockedResults[in.Args[0]]; source.reference != 0 {
						if source.objectExchange {
							objectExchangeReady[source.reference] = true
						} else {
							retired[source.reference] = true
						}
					}
				}
				if in.Op == OpClassNew || in.Op == OpObjectAutoLoad {
					expected |= InitializationEffects(program, in.Class)
				}
				if in.Op == OpLoadManaged {
					if s := slot(in.Slot); s != nil {
						expected |= InitializationEffects(program, s.AutoClass)
					}
				}
				expected |= DefaultInvocationEffects(program, in)
				var firstArg Type
				if len(args) > 0 {
					firstArg = args[0]
				}
				lockOnly[in.ID] = in.Op == OpArrayRefAcquire || in.Op == OpTry && len(in.Args) == 1 && lockOnly[in.Args[0]]
				lockRelease := in.Op == OpReleaseElement && len(in.Args) == 1 && lockOnly[in.Args[0]]
				if expected&ManagesLifetime != 0 && !lockOnly[in.ID] && !lockRelease && InstructionMayInvokeTermination(program, in, firstArg) {
					expected |= TerminationEffects(program)
				}
				if in.Unchecked != 0 {
					if in.Unchecked != FloatingChecks || !FloatingCheckOperation(in.Op, args, in.Type) {
						bad("unchecked floating requires typed floating arithmetic, comparison, conversion or assignment")
					}
					expected &^= MayRaise
				}
				wantForm := Value
				if in.Op == OpBorrowRecord || in.Op == OpAddress || in.Op == OpArrayCell || in.Op == OpArrayFlatRef || in.Op == OpArrayReaderSlot || in.Op == OpArrayReaderSource || in.Op == OpVariantRef && in.Type.Scalar != BorrowedVariantHeader || in.Op == OpElementRef || in.Op == OpFieldRef || in.Op == OpClassFieldRef || in.Op == OpWithReference || in.Op == OpArrayLocateRef || in.Op == OpEachElement || in.Op == OpVTableVariantOut {
					wantForm = Reference
				} else if in.Op == OpTry && len(args) == 1 {
					wantForm = SuccessType(args[0]).Form
				}
				if expected&MayRaise != 0 {
					wantForm |= Result
				}
				if in.Type.Form != wantForm || in.Effects != expected {
					bad("incorrect effects or result form")
				}
				ownership := NoOwnership
				if in.Op == OpConvert && len(in.Args) == 1 && (plain.Scalar == StringView || plain.Scalar == FixedString) {
					decodedAnsiOwners[in.ID] = decodedAnsiOwners[in.Args[0]]
				}
				if Managed(in.Type) && borrow == 0 && !BorrowedSinkLoad(p, in) {
					ownership = Owned
					if in.Op == OpStringLiteral || in.Op == OpNullString || in.Op == OpVariantConstant || in.Op == OpDecimalConstant || in.Op == OpObjectNull {
						ownership = Immortal
					}
				}
				if in.Ownership != ownership {
					bad("incorrect managed value ownership")
				}
				if ownership == Owned {
					ownedPositions[in.ID] = len(owned)
					owned = append(owned, in.ID)
				}
				if ownership == Immortal {
					immortalOwners[in.ID] = true
				}
				if in.Op != OpStore {
					if in.ID == 0 || allValues[in.ID] {
						bad("invalid or duplicate value identity")
					}
					allValues[in.ID] = true
					values[in.ID] = in.Type
				}
			}
			if len(pendingStringViews) != 0 {
				report(s.Source, "StringView conversions must immediately precede their consumer")
			}
			verifyArrayBorrows(program, p, s, report)
			if s.End == Gosub && gosubPushes != 1 || s.End == GosubReturn && gosubPops != 1 {
				report(s.Source, "GoSub terminator requires exactly one matching stack operation")
			}
			if s.End == GosubReturn && values[s.ReturnAddress] != (Type{Scalar: GosubAddress}) {
				report(s.Source, "Return requires an extracted GoSub address")
			}
			if s.End == Branch && values[s.Condition] != (Type{Scalar: Boolean}) {
				report(s.Source, "branch condition must be a Boolean defined in its region")
			}
			if s.End == Switch {
				t := values[s.Selector]
				if !integral(t) {
					report(s.Source, "switch selector must be an Integer/Long defined in its region")
				}
				for _, item := range s.Cases {
					if !fits(item.Value, t) {
						report(s.Source, "switch value is outside its selector type")
					}
				}
			}
			if len(pendingRecordPublications) != 0 {
				report(s.Source, "missing record publication")
			}
			if len(owned) != len(s.Cleanup) {
				report(s.Source, "managed cleanup must cover every owned value")
			} else {
				for i, id := range owned {
					if s.Cleanup[i] != id {
						report(s.Source, "managed cleanup has incorrect ownership or order")
					}
				}
			}
		}
		if UsesErrors(program) && effects&MayRaise != 0 {
			effects |= WritesAmbientErr
		}
		if p.Effects != effects {
			report(p.Source, "procedure effects do not match its operations")
		}
	}
	return diagnostics
}

// externalOwnerKind names resources whose foreign cleanup requires a DLL pin.
func externalOwnerKind(s Scalar) string {
	switch s {
	case AnsiBstr:
		return "ANSI"
	case ArrayReader:
		return "array reader"
	case DeclareRecordResult:
		return "Declare record result"
	}
	return "external"
}
