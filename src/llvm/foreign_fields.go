package llvm

import (
	"sihlfall.ch/vambas-vai/ir"
)

// These are single-field representation/ownership leaves. Aggregate traversal,
// temporaries, failure edges and publication are generated ordinary IR.
func (f *function) foreignFieldInstruction(in ir.Instruction, args []operand) operand {
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	if in.Op == ir.OpAnsiFixedEncode || in.Op == ir.OpAnsiFixedDecode {
		fixed, direction := args[1].typ, 0
		if in.Op == ir.OpAnsiFixedDecode {
			fixed, direction = args[0].typ, 1
		}
		f.module.intrinsics["vbv_ansi_record_fixed"] = "declare i32 @vbv_ansi_record_fixed(ptr,ptr,i32,i32,i32)"
		f.line("%s = call i32 @vbv_ansi_record_fixed(ptr %s, ptr %s, i32 %s, i32 %d, i32 %d)", name, args[0].text, args[1].text, args[2].text, direction, fixed.StringLength)
	} else {
		t := ir.SuccessType(in.Type)
		leaf, parameter := "variant", 0
		if ir.Array(t) {
			leaf, parameter = "array_unicode", f.module.variantTag(ir.ElementType(t))
		}
		if ir.IsObject(t) {
			leaf = "object"
		}
		direction := 0
		if in.Op == ir.OpForeignImport {
			direction = 1
		}
		symbol := "vbv_ansi_record_" + leaf
		f.module.intrinsics[symbol] = "declare i32 @" + symbol + "(ptr,ptr,i32,i32,i32)"
		f.line("%s = call i32 @%s(ptr %%call%d, ptr %s, i32 0, i32 %d, i32 %d)", name, symbol, in.ID, args[0].text, direction, parameter)
	}
	f.pending(in)
	return value
}
