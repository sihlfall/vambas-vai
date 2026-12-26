package ir

// COMPublic is a typed foreign entry for one accessor. Field is one-based for
// field accessors; Member is the native procedure (including field bodies).
// The outer loop supplies borrowed headers in declaration order. Within this
// explicit-status CFG, OpCall/OpInterfaceCall return a plain Long status, Slot
// names fresh result storage (zero for Sub), and arguments are typed storage
// references. A member call uses the entry's implicit owner as its receiver;
// other calls materialize a declaration's optional default into Slot.
type COMPublic struct {
	Class      ClassID
	Member     ProcedureID
	Field      uint32
	Kind       InvocationKind
	Parameters []InvocationParameter
	Owned      []SlotID
	Exit       StatementID
}

var comPublicOpNames = [...]string{
	"variant_header_long", "com_argument_pointer", "com_result_pointer",
	"com_paramarray_pack", "com_member_status", "com_result_move", "com_result_publish", "com_missing_value",
}

func COMPublicOperation(op Op) bool { return op >= OpCOMHeaderLong && op <= OpCOMMissingValue }

// Once a program contains compiled PUBLIC entries, every native public accessor
// must have exactly one. This also catches truncated or duplicated entry tables.
func verifyCOMPublicEntries(program *Program, report func(Source, string, ...any)) {
	present := false
	for _, p := range program.Procedures {
		if p != nil && p.COMPublic != nil {
			present = true
		}
	}
	if !present {
		return
	}
	type key struct {
		class  ClassID
		member ProcedureID
		field  uint32
		kind   InvocationKind
	}
	counts := make(map[key]int)
	for _, p := range program.Procedures {
		if p == nil || p.COMPublic == nil {
			continue
		}
		r := p.COMPublic
		member := r.Member
		if r.Field != 0 {
			member = 0
		}
		counts[key{r.Class, member, r.Field, r.Kind}]++
	}
	for _, c := range program.Classes {
		if c.COM != nil {
			continue
		}
		for _, id := range c.Members {
			p := program.Procedures[id-1]
			if p.Invocation != nil && counts[key{c.ID, id, 0, p.Invocation.Kind}] != 1 {
				report(p.Source, "public member requires exactly one COM entry")
			}
		}
		for fi, f := range c.Fields {
			if !f.Public {
				continue
			}
			for _, kind := range []InvocationKind{InvokeGet, InvokeLet, InvokeSet} {
				if kind == InvokeLet && IsObject(f.Type) || kind == InvokeSet && !IsObject(f.Type) && f.Type.Scalar != Variant && f.Type.Scalar != ArrayObject {
					continue
				}
				if counts[key{c.ID, 0, uint32(fi + 1), kind}] != 1 {
					report(f.Source, "public field requires exactly one COM entry")
				}
			}
		}
	}
}

// UDT signatures remain native-only, as in the native invocation adapters.
// Their foreign entries report a mismatch without entering the native member.
func COMPublicSignatureSupported(member *Procedure, parameters []InvocationParameter) bool {
	supported := func(t Type) bool {
		return t.Scalar != Record && t.Scalar != ArrayRecord && !(t.Scalar == ArrayString && t.StringLength != 0)
	}
	if !supported(member.ReturnType) {
		return false
	}
	for _, p := range parameters {
		if !supported(p.Type) {
			return false
		}
	}
	return true
}
