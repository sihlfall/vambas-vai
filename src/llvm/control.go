package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

// Edge cleanup is local to the generated CFG. It never mutates binder flows.
func (f *function) edge(from *ir.Statement, target ir.StatementID, suffix string) string {
	return f.resourceEdge(from, target, suffix, false)
}

func (f *function) resourceEdge(from *ir.Statement, target ir.StatementID, suffix string, failure bool) string {
	to := f.procedure.Statements[target-1]
	ancestors := map[ir.ScopeID]bool{0: true}
	for id := to.Scope; id != 0; id = f.procedure.Scopes[id-1].Parent {
		ancestors[id] = true
	}
	var slots []ir.SlotID
	for id := from.Scope; !ancestors[id]; id = f.procedure.Scopes[id-1].Parent {
		if failure && f.procedure.Scopes[id-1].KeepOnError {
			continue
		}
		cleanup := f.procedure.Scopes[id-1].Cleanup
		for i := len(cleanup) - 1; i >= 0; i-- {
			slots = append(slots, cleanup[i])
		}
	}
	if len(slots) == 0 {
		return fmt.Sprintf("s%d", target)
	}
	label := fmt.Sprintf("edge%d.%s", from.ID, suffix)
	f.current = f.newBlock(label)
	for _, id := range slots {
		f.clear(f.slots[id], f.procedure.Slots[id-1].Type)
	}
	f.current.jump(fmt.Sprintf("s%d", target))
	return label
}

func (f *function) controlInstruction(in ir.Instruction, args []operand) operand {
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	switch in.Op {
	case ir.OpCondition:
		if args[0].typ.Scalar == ir.Variant {
			f.line("%s = call i32 @vbv_condition(ptr %%call%d, ptr %s, %s)", name, in.ID, f.memory[in.Args[0]], f.locale(in))
			f.pending(in)
		} else {
			value = f.toBooleanConvert(in, args[0])
		}
	case ir.OpCheckInitialized:
		condition := fmt.Sprintf("%%uninitialized%d", in.ID)
		f.line("%s = icmp eq i16 %s, 0", condition, args[0].text)
		f.results[in.ID] = result{condition: condition, status: "92", source: in.Source, recordError: true}
	case ir.OpCheckDispatch:
		condition := fmt.Sprintf("%%invalid.dispatch%d", in.ID)
		f.line("%s = icmp ugt i16 %s, 255", condition, args[0].text)
		f.results[in.ID] = result{condition: condition, status: "5", source: in.Source, recordError: true}
	case ir.OpForValue:
		f.line("%s = call i32 @vbv_for_value(ptr %%call%d, ptr %s, ptr %s, ptr %s, ptr %s, %s)", name, in.ID, f.memory[in.Args[0]], f.memory[in.Args[1]], f.memory[in.Args[2]], f.memory[in.Args[3]], f.locale(in))
		f.pending(in)
	case ir.OpForTest:
		f.line("%s = call i32 @vbv_for_test(ptr %%call%d, ptr %s, ptr %s, ptr %s)", name, in.ID, f.memory[in.Args[0]], f.memory[in.Args[1]], f.memory[in.Args[2]])
		f.pending(in)

	}
	return value
}
