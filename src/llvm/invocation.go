package llvm

import (
	"fmt"
	"slices"
	"sort"
	"strconv"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/ir"
)

func classPointer(id ir.ClassID) string {
	if id == 0 {
		return "null"
	}
	return fmt.Sprintf("@vba.class.type%d", id)
}

func (m *module) objectTypePointer(class ir.ClassID, builtin int64) string {
	if builtin == 0 {
		return classPointer(class)
	}
	name := map[int64]string{
		1: "vba_assert_type",
		2: "vba_permissive_assert_type",
		3: "vba_fakes_type",
	}[builtin]
	if name == "" {
		panic(fmt.Sprintf("unknown builtin object type %d", builtin))
	}
	m.intrinsics[name] = fmt.Sprintf("@%s = external constant i8", name)
	return "@" + name
}

func (m *module) invocationParameters(out *strings.Builder, name string, parameters []ir.InvocationParameter) {
	var values []string
	for _, p := range parameters {
		flags := 0
		if p.ByRef {
			flags |= 1
		}
		if p.Optional {
			flags |= 2
		}
		if p.ParamArray {
			flags |= 4
		}
		fallback := "null"
		if p.Default != 0 {
			fallback = procedureName(p.Default)
		}
		class, builtin := p.Class, p.Builtin
		typePointer := classPointer(class)
		if p.Type.Scalar == ir.ArrayObject {
			class, builtin = p.Type.Class, p.Type.Builtin
			typePointer = classPointer(class)
		} else if ir.IsObject(p.Type) {
			typePointer = m.objectTypePointer(class, int64(builtin))
			builtin = 0
		}
		values = append(values, fmt.Sprintf("%%vba.invoke.parameter {ptr %s,i32 %d,i32 %d,ptr %s,i32 %d,ptr %s}", m.cstring(identifiers.Fold(p.Name)), flags, m.variantTag(p.Type), typePointer, builtin, fallback))
	}
	fmt.Fprintf(out, "%s = private constant [%d x %%vba.invoke.parameter] [%s]\n", name, len(values), strings.Join(values, ","))
}

func (m *module) invocationMetadata(program *ir.Program) string {
	if len(program.Classes) == 0 {
		return ""
	}
	var out strings.Builder
	for _, c := range program.Classes {
		if !m.hasDispatchContract(c) {
			continue
		}
		var members, signatures []string
		var dispatch []dispatchMember
		for _, id := range c.Members {
			p := program.Procedures[id-1]
			sig := p.Invocation
			if sig == nil {
				continue
			}
			parameters := fmt.Sprintf("@vba.invoke.parameters%d", id)
			m.invocationParameters(&out, parameters, sig.Parameters)
			isDefault := 0
			if sig.Default {
				isDefault = 1
			}
			if sig.Enumeration {
				isDefault |= 2
			}
			flags := sig.Kind
			if sig.MethodGet {
				flags |= ir.InvokeGet | ir.InvokeMethod
			}
			if flags == ir.InvokeMethod && p.ReturnType.Scalar == ir.Void {
				flags |= ir.InvokeDiscard
			}
			memberID := sig.MemberID
			if p.COMMember != nil {
				memberID = &p.COMMember.ID
			}
			members = append(members, fmt.Sprintf("%%vba.invoke.member {ptr %s,i32 %d,i32 %d,i32 %d,ptr %s,ptr null}", m.cstring(identifiers.Fold(sig.Name)), flags, isDefault, len(sig.Parameters), parameters))
			dispatch = append(dispatch, dispatchMember{name: identifiers.Fold(sig.Name), id: memberID, defaults: isDefault, parameters: sig.Parameters})
			resultTag := 24 // VT_VOID
			if p.ReturnType.Scalar != ir.Void {
				resultTag = m.variantTag(p.ReturnType)
			}
			signatures = append(signatures, m.publicSignature(c.ID, id, 0, sig.Kind, resultTag, sig.Parameters, parameters, sig.Name))
		}

		for i, field := range c.Fields {
			if !field.Public {
				continue
			}
			for _, kind := range []ir.InvocationKind{ir.InvokeGet, ir.InvokeLet, ir.InvokeSet} {
				if kind == ir.InvokeLet && ir.IsObject(field.Type) || kind == ir.InvokeSet && !ir.IsObject(field.Type) && field.Type.Scalar != ir.Variant {
					continue
				}
				name := fmt.Sprintf("@vba.field%d.%d.%d", c.ID, i, kind)
				var parameters []ir.InvocationParameter
				resultTag := m.variantTag(field.Type)
				if kind != ir.InvokeGet {
					resultTag = 24
					parameters = []ir.InvocationParameter{{Name: "value", Type: field.Type, Class: field.Class, Builtin: field.Builtin}}
				}
				m.invocationParameters(&out, name+".parameters", parameters)
				signatures = append(signatures, m.publicSignature(c.ID, 0, uint32(i+1), kind, resultTag, parameters, name+".parameters", field.Name))
				isDefault := 0
				if field.MemberID != nil && *field.MemberID == 0 {
					isDefault = 1
				}
				members = append(members, fmt.Sprintf("%%vba.invoke.member {ptr %s,i32 %d,i32 %d,i32 %d,ptr %s.parameters,ptr null}", m.cstring(identifiers.Fold(field.Name)), kind, isDefault, len(parameters), name))
				dispatch = append(dispatch, dispatchMember{name: identifiers.Fold(field.Name), id: field.MemberID, defaults: isDefault, parameters: parameters})
			}
		}
		fmt.Fprintf(&out, "@vba.class.members%d = private constant [%d x %%vba.invoke.member] [%s]\n", c.ID, len(members), strings.Join(members, ","))
		fmt.Fprintf(&out, "@vba.class.signatures%d = private constant [%d x %%vba.dispatch.signature] [%s]\n", c.ID, len(signatures), strings.Join(signatures, ","))
		m.dispatchMetadata(&out, c.ID, dispatch)

	}
	return out.String()
}

type dispatchMember struct {
	name       string
	id         *int32
	defaults   int
	parameters []ir.InvocationParameter
}

func (m *module) dispatchMetadata(out *strings.Builder, class ir.ClassID, members []dispatchMember) {
	type group struct {
		name       string
		id         int32
		explicit   bool
		members    []string
		parameters map[string]uint32
	}
	var groups []group
	var memberGroups []string
	byName := make(map[string]uint32)
	for i, member := range members {
		index, ok := byName[member.name]
		if !ok {
			index = uint32(len(groups))
			byName[member.name] = index
			groups = append(groups, group{name: member.name, parameters: make(map[string]uint32)})
		}
		g := &groups[index]
		g.members = append(g.members, "i32 "+strconv.Itoa(i))
		memberGroups = append(memberGroups, "i32 "+strconv.Itoa(int(index)))
		// GetIDsOfNames uses the first matching parameter across accessors in
		// member-table order, independent of the eventual invocation flags.
		for i, parameter := range member.parameters {
			name := identifiers.Fold(parameter.Name)
			if _, exists := g.parameters[name]; !exists {
				g.parameters[name] = uint32(i)
			}
		}
		if member.id != nil {
			g.id, g.explicit = *member.id, true
		}
		if member.defaults&1 != 0 {
			g.id, g.explicit = 0, true
		} else if member.defaults&2 != 0 {
			g.id, g.explicit = -4, true
		}
	}
	used := make(map[int32]bool)
	for _, g := range groups {
		if g.explicit {
			used[g.id] = true
		}
	}
	var values []string
	next := int32(1)
	for i := range groups {
		g := &groups[i]
		if !g.explicit {
			if next < int32(i+1) {
				next = int32(i + 1)
			}
			for used[next] {
				next++
			}
			g.id = next
			used[next] = true
			next++
		}
		name := fmt.Sprintf("@vba.class.group.members%d.%d", class, i)
		fmt.Fprintf(out, "%s = private constant [%d x i32] [%s]\n", name, len(g.members), strings.Join(g.members, ","))
		parameters := fmt.Sprintf("@vba.class.group.parameters%d.%d", class, i)
		dispatchNameIndex(out, parameters, g.parameters)
		values = append(values, fmt.Sprintf("{ptr,i32,i32,ptr,i32,ptr} {ptr %s,i32 %d,i32 %d,ptr %s,i32 %d,ptr %s}", m.cstring(g.name), g.id, len(g.members), name, len(g.parameters), parameters))
	}
	order := make([]int, len(groups))
	for i := range order {
		order[i] = i
	}
	sort.Slice(order, func(i, j int) bool { return groups[order[i]].id < groups[order[j]].id })
	var ids []string
	for _, i := range order {
		ids = append(ids, fmt.Sprintf("{i32,i32} {i32 %d,i32 %d}", groups[i].id, i))
	}
	fmt.Fprintf(out, "@vba.class.groups%d = private constant [%d x {ptr,i32,i32,ptr,i32,ptr}] [%s]\n", class, len(groups), strings.Join(values, ","))
	fmt.Fprintf(out, "@vba.class.member.groups%d = private constant [%d x i32] [%s]\n", class, len(members), strings.Join(memberGroups, ","))
	fmt.Fprintf(out, "@vba.class.dispids%d = private constant [%d x {i32,i32}] [%s]\n", class, len(groups), strings.Join(ids, ","))
	dispatchNameIndex(out, fmt.Sprintf("@vba.class.names%d", class), byName)
	fmt.Fprintf(out, "@vba.class.dispatch%d = private constant {i64,ptr,ptr,i32,ptr,ptr,ptr,ptr} {i64 %d,ptr @vba.class.members%d,ptr @vba.class.signatures%d,i32 %d,ptr @vba.class.groups%d,ptr @vba.class.member.groups%d,ptr @vba.class.dispids%d,ptr @vba.class.names%d}\n", class, len(members), class, class, len(groups), class, class, class, class)
}

func dispatchNameIndex(out *strings.Builder, name string, entries map[string]uint32) {
	type entry struct {
		units []uint16
		index uint32
	}
	keys := make([]entry, 0, len(entries))
	for key, index := range entries {
		keys = append(keys, entry{utf16.Encode([]rune(key)), index})
	}
	// UTF-8 and UTF-16 order differ for supplementary characters. Match the
	// runtime's unsigned UTF-16 code-unit comparison, including prefix ordering.
	sort.Slice(keys, func(i, j int) bool { return slices.Compare(keys[i].units, keys[j].units) < 0 })
	var values []string
	for i, key := range keys {
		literal := fmt.Sprintf("%s.key%d", name, i)
		var units []string
		for _, unit := range key.units {
			units = append(units, fmt.Sprintf("i16 %d", unit))
		}
		fmt.Fprintf(out, "%s = private unnamed_addr constant [%d x i16] [%s], align 2\n", literal, len(units), strings.Join(units, ","))
		values = append(values, fmt.Sprintf("{ptr,i32,i32} {ptr %s,i32 %d,i32 %d}", literal, len(units), key.index))
	}
	fmt.Fprintf(out, "%s = private constant [%d x {ptr,i32,i32}] [%s]\n", name, len(values), strings.Join(values, ","))
}

func (f *function) callByNameInstruction(in ir.Instruction, args []operand) operand {
	for i, arg := range args[3:] {
		pointer, byref := f.memory[in.Args[i+3]], 0
		if arg.typ.Form == ir.Reference {
			pointer, byref = arg.text, 1
		}
		f.line("%%invoke.arg%d.%d = getelementptr %%vba.invoke.arg,ptr %%invoke.args%d,i32 %d", in.ID, i, in.ID, i)
		f.line("call void @vbv_invoke_argument(ptr %%invoke.arg%d.%d,ptr null,ptr %s,i32 %d)", in.ID, i, pointer, byref)
	}
	f.module.intrinsics["vbv_call_by_name"] = "declare i32 @vbv_call_by_name(ptr,ptr,ptr,ptr,i32,i32,ptr,ptr)"
	f.line("%s = call i32 @vbv_call_by_name(ptr %%error,ptr %%call%d,ptr %s,ptr %s,i32 %s,i32 %d,ptr %%invoke.args%d, %s)", valueName(in.ID), in.ID, args[0].text, f.memory[in.Args[1]], args[2].text, len(args)-3, in.ID, f.locale(in))
	f.pending(in)
	return operand{text: valueName(in.ID), typ: in.Type}
}
