package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// A ByVal String parameter aliases a private, caller-owned BSTR slot. It is
// distinct from the original source variable, and is cleared by the caller.
func callerOwnedString(slot ir.Slot) bool {
	return slot.Kind == ir.Parameter && !slot.ByRef && slot.Type.Scalar == ir.String
}

// A single-use owned snapshot already is an independent parameter temporary.
// Count SSA uses only: values shared by arguments or other consumers need a
// separate copy. No storage aliases or mutation summaries are inspected.
func (f *function) planStringArguments() {
	uses := make(map[ir.ValueID]int)
	f.stringArgumentReuse = make(map[ir.ValueID]bool)
	f.stringArgumentSlots = make(map[ir.StatementID][]string)
	f.stringCallSlots = make(map[ir.ValueID]map[int]string)
	for _, region := range f.procedure.Statements {
		for _, in := range region.Instructions {
			if in.Type == (ir.Type{Scalar: ir.String}) && in.Ownership == ir.Owned {
				f.stringArgumentReuse[in.ID] = true
			}
			for _, id := range in.Args {
				uses[id]++
			}
		}
	}
	for id := range f.stringArgumentReuse {
		f.stringArgumentReuse[id] = uses[id] == 1
	}
	for _, region := range f.procedure.Statements {
		for _, in := range region.Instructions {
			if in.Op != ir.OpCall && in.Op != ir.OpInterfaceCall {
				continue
			}
			callee := f.module.program.Procedures[in.Callee-1]
			for i, parameter := range callee.Parameters {
				if !callerOwnedString(callee.Slots[parameter-1]) || f.stringArgumentReuse[in.Args[i]] {
					continue
				}
				name := fmt.Sprintf("%%argument%d.%d", in.ID, i)
				f.line("%s = alloca %%vba.string", name)
				f.line("store %%vba.string zeroinitializer, ptr %s, align 1", name)
				if f.stringCallSlots[in.ID] == nil {
					f.stringCallSlots[in.ID] = make(map[int]string)
				}
				f.stringCallSlots[in.ID][i] = name
				f.stringArgumentSlots[region.ID] = append(f.stringArgumentSlots[region.ID], name)
				f.stringArgumentOwners = append(f.stringArgumentOwners, name)
			}
		}
	}
}

func (f *function) prepareStringArgument(region *ir.Statement, in ir.Instruction, index int, value operand) string {
	if f.stringArgumentReuse[in.Args[index]] {
		return f.memory[in.Args[index]]
	}
	address := f.stringCallSlots[in.ID][index]
	label := fmt.Sprintf("argument%d.%d", in.ID, index)
	status := "%" + label + ".status"
	f.line("%s = call i32 @vba.str.copy(ptr %s, %%vba.string %s)", status, address, value.text)
	f.line("%%%s.failed = icmp ne i32 %s, 0", label, status)
	f.failOrigin(region, "%"+label+".failed", status, in.Source.Range.Pos(), origin{capture: f.errUpdate(result{}), record: true}, label+".success")
	f.current = f.newBlock(label + ".success")
	return address
}

// Foreign/event adapters may receive borrowed String values rather than owned
// parameter slots. This adapter prepares and clears its own String arguments.
func stringValueProcedureName(p *ir.Procedure) string {
	if !p.Sender.IsZero() {
		return procedureName(p.ID)
	}
	for _, id := range p.Parameters {
		if callerOwnedString(p.Slots[id-1]) {
			return procedureName(p.ID) + ".values"
		}
	}
	return procedureName(p.ID)
}

func (m *module) stringValueAdapter(p *ir.Procedure) string {
	name := stringValueProcedureName(p)
	if name == procedureName(p.ID) {
		return ""
	}
	parameters, arguments := []string{"ptr %error"}, []string{"ptr %error"}
	if p.ReturnType.Scalar != ir.Void {
		parameters = append(parameters, "ptr %result")
		arguments = append(arguments, "ptr %result")
	}
	var owners []int
	for i, id := range p.Parameters {
		slot := p.Slots[id-1]
		typ := m.scalar(slot.Type)
		if slot.ByRef {
			typ = "ptr"
		}
		parameters = append(parameters, fmt.Sprintf("%s %%arg%d", typ, i))
		if callerOwnedString(slot) {
			owners = append(owners, i)
			arguments = append(arguments, fmt.Sprintf("ptr %%string%d", i))
		} else {
			arguments = append(arguments, fmt.Sprintf("%s %%arg%d", typ, i))
		}
	}
	var out strings.Builder
	fmt.Fprintf(&out, "define internal i32 %s(%s) {\nentry:\n", name, strings.Join(parameters, ", "))
	for _, i := range owners {
		fmt.Fprintf(&out, " %%string%d = alloca %%vba.string\n store %%vba.string zeroinitializer, ptr %%string%d, align 1\n", i, i)
	}
	fmt.Fprintf(&out, " br label %%prepare%d\n", owners[0])
	var statuses []string
	for at, i := range owners {
		next := "invoke"
		if at+1 < len(owners) {
			next = fmt.Sprintf("prepare%d", owners[at+1])
		}
		fmt.Fprintf(&out, "prepare%d:\n %%copy%d = call i32 @vba.str.copy(ptr %%string%d, %%vba.string %%arg%d)\n %%failed%d = icmp ne i32 %%copy%d, 0\n br i1 %%failed%d, label %%failure%d, label %%%s\nfailure%d:\n", i, i, i, i, i, i, i, i, next, i)
		fmt.Fprintf(&out, " %%error%d = insertvalue %%vba.error {i32 0, i32 %d, i32 0, i32 %d}, i32 %%copy%d, 0\n store %%vba.error %%error%d, ptr %%error, align 1\n", i, p.ID, p.Slots[p.Parameters[i]-1].Source.Range.Pos(), i, i)
		if m.errors {
			fmt.Fprintf(&out, " call void @vbv_err_capture(i32 %%copy%d, ptr @vba.err.source%d)\n", i, p.ID)
		}
		out.WriteString(" br label %cleanup\n")
		statuses = append(statuses, fmt.Sprintf("[%%copy%d, %%failure%d]", i, i))
	}
	fmt.Fprintf(&out, "invoke:\n %%called = call i32 %s(%s)\n br label %%cleanup\ncleanup:\n", procedureName(p.ID), strings.Join(arguments, ", "))
	statuses = append(statuses, "[%called, %invoke]")
	fmt.Fprintf(&out, " %%status = phi i32 %s\n", strings.Join(statuses, ", "))
	for at := len(owners) - 1; at >= 0; at-- {
		fmt.Fprintf(&out, " call void @vba.str.clear(ptr %%string%d)\n", owners[at])
	}
	out.WriteString(" ret i32 %status\n}\n\n")
	return out.String()
}
