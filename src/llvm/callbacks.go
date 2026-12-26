package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

func callbackTargets(program *ir.Program) map[ir.ProcedureID]bool {
	used := make(map[ir.ProcedureID]bool)
	for _, p := range program.Procedures {
		for _, s := range p.Statements {
			for _, in := range s.Instructions {
				if in.Op == ir.OpAddressOf {
					used[in.Callee] = true
				}
			}
		}
	}
	return used
}

func (m *module) callbackThunks() string {
	if len(m.callbackTargets) == 0 {
		return ""
	}
	var out strings.Builder
	out.WriteString("declare i32 @vbv_callback_bind(ptr, ptr, ptr)\ndeclare i32 @vbv_callback_invoke(ptr, ptr, ptr, ptr)\n")
	for _, p := range m.program.Procedures { // Stable order, one entry per target.
		if !m.callbackTargets[p.ID] {
			continue
		}
		n := len(p.Parameters)
		fmt.Fprintf(&out, "@vba.callback.owner%d = internal global %s 0, align %d\n", p.ID, m.scalar(ir.Type{Scalar: ir.LongPtr}), m.target.pointerBytes())
		fmt.Fprintf(&out, "define internal i32 @vba.callback.bridge%d(ptr %%error, ptr %%out, ptr %%arguments) {\nentry:\n", p.ID)
		args, params := []string{"ptr %error"}, []string{}
		if p.ReturnType.Scalar != ir.Void {
			args = append(args, "ptr %out")
		}
		for i, id := range p.Parameters {
			s := p.Slots[id-1]
			typ := m.scalar(s.Type)
			fmt.Fprintf(&out, " %%slot%d = getelementptr ptr, ptr %%arguments, i32 %d\n %%address%d = load ptr, ptr %%slot%d\n", i, i, i, i)
			if s.ByRef {
				// Forward the original pointer so VarPtr can observe null.
				typ = "ptr"
				args = append(args, fmt.Sprintf("ptr %%address%d", i))
			} else {
				fmt.Fprintf(&out, " %%value%d = load %s, ptr %%address%d, align 1\n", i, typ, i)
				args = append(args, fmt.Sprintf("%s %%value%d", typ, i))
			}
			foreign := typ
			if !s.ByRef {
				foreign = m.foreignArgument(s.Type)
			}
			params = append(params, fmt.Sprintf("%s %%arg%d", foreign, i))
		}
		fmt.Fprintf(&out, " %%status = call i32 %s(%s)\n ret i32 %%status\n", procedureName(p.ID), strings.Join(args, ", "))
		out.WriteString("}\n")
		typ := m.scalar(p.ReturnType)
		fmt.Fprintf(&out, "define internal %s %s @vba.callback%d(%s) {\nentry:\n %%arguments = alloca [%d x ptr]\n", m.target.foreignCC(), m.foreignResult(p.ReturnType), p.ID, strings.Join(params, ", "), n)
		result := "null"
		if p.ReturnType.Scalar != ir.Void {
			out.WriteString(" %out = alloca ")
			out.WriteString(typ)
			out.WriteByte('\n')
			result = "%out"
		}
		for i, id := range p.Parameters {
			s := p.Slots[id-1]
			address := fmt.Sprintf("%%arg%d", i)
			if !s.ByRef {
				address = fmt.Sprintf("%%snapshot%d", i)
				fmt.Fprintf(&out, " %s = alloca %s\n store %s %%arg%d, ptr %s, align 1\n", address, m.scalar(s.Type), m.scalar(s.Type), i, address)
			}
			fmt.Fprintf(&out, " %%slot%d = getelementptr [%d x ptr], ptr %%arguments, i32 0, i32 %d\n store ptr %s, ptr %%slot%d\n", i, n, i, address, i)
		}
		fmt.Fprintf(&out, " %%status = call i32 @vbv_callback_invoke(ptr @vba.callback.owner%d, ptr @vba.callback.bridge%d, ptr %s, ptr %%arguments)\n", p.ID, p.ID, result)
		if p.ReturnType.Scalar == ir.Void {
			out.WriteString(" ret void\n}\n")
		} else {
			fmt.Fprintf(&out, " %%success = icmp eq i32 %%status, 0\n br i1 %%success, label %%ok, label %%failed\nok:\n %%value = load %s, ptr %%out, align 1\n ret %s %%value\nfailed:\n ret %s zeroinitializer\n}\n", typ, typ, typ)
		}
	}
	return out.String()
}

func (f *function) nullableCallbackSlot(slot ir.SlotID) bool {
	return f.module.callbackTargets[f.procedure.ID] && slot != 0 && f.procedure.Slots[slot-1].ByRef
}

func (f *function) guardCallbackReferences(s *ir.Statement, index int, args []operand) {
	in := s.Instructions[index]
	if in.Op != ir.OpAddress && f.nullableCallbackSlot(in.Slot) {
		f.guardCallbackReference(s, in.Source, index, 0, f.slots[in.Slot])
	}
	// VarPtr only observes the address. A With capture checks its receiver
	// when the body accesses it.
	if in.Op == ir.OpVarPtr || in.Op == ir.OpWithCapture {
		return
	}
	for i, arg := range args {
		if arg.nullable {
			f.guardCallbackReference(s, in.Source, index, i+1, arg.text)
		}
	}
}

func (f *function) guardCallbackReference(s *ir.Statement, source ir.Source, index, operand int, address string) {
	label := fmt.Sprintf("s%d.byref%d.%d", s.ID, index, operand)
	missing := "%" + label + ".missing"
	f.line("%s = icmp eq ptr %s, null", missing, address)
	f.failOrigin(s, missing, "5", source.Range.Pos(), origin{capture: "vbv_err_capture", record: true}, label)
	f.current = f.newBlock(label)
}

func (f *function) addressOf(in ir.Instruction) {
	f.line("%s = call i32 @vbv_callback_bind(ptr %%call%d, ptr @vba.callback%d, ptr @vba.callback.owner%d)", valueName(in.ID), in.ID, in.Callee, in.Callee)
	f.pending(in)
}
