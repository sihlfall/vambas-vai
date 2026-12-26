package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) comSendInstruction(in ir.Instruction, args []operand) operand {
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	switch in.Op {
	case ir.OpDispatchInvoke:
		member := f.module.classEvents[in.Event.Class-1].com.dispids[in.Event.Column-1]
		count := len(args) - 1
		for i, arg := range args[1:] {
			header := arg.text
			if arg.typ.Scalar == ir.VariantSlotRef {
				header = fmt.Sprintf("%%send.header%d.%d", in.ID, i)
				// The resource starts with the argument header; its pointers
				// still name the stable preparation storage, never this copy.
				f.line("%s = load %%vba.variant, ptr %s, align 8", header, f.memory[in.Args[i+1]])
			}
			f.line("%%send.arg%d.%d = getelementptr [%d x %%vba.variant], ptr %%send.args%d, i32 0, i32 %d", in.ID, i, count, in.ID, count-i-1)
			f.line("store %%vba.variant %s, ptr %%send.arg%d.%d, align 1", header, in.ID, i)
		}
		f.module.intrinsics["vbv_marshal_dispatch_invoke"] = "declare i32 @vbv_marshal_dispatch_invoke(ptr, i32, ptr, i32,ptr)"
		f.line("%s = call i32 @vbv_marshal_dispatch_invoke(ptr %s, i32 %d, ptr %%send.args%d, i32 %d, %s)", name, args[0].text, member, in.ID, count, f.locale(in))
	case ir.OpArrayCell:
		f.module.intrinsics["vbv_marshal_array_cell"] = "declare ptr @vbv_marshal_array_cell(ptr, ptr)"
		f.line("%s = call ptr @vbv_marshal_array_cell(ptr %%send.cell%d, ptr %s)", name, in.ID, args[0].text)
	case ir.OpVariantSlotRef, ir.OpCallVariantSlotRef:
		helper := "vbv_marshal_variant_slot_ref"
		if in.Op == ir.OpCallVariantSlotRef {
			helper = "vbv_marshal_call_variant_slot_ref"
		}
		f.module.intrinsics[helper] = "declare i32 @" + helper + "(ptr, ptr)"
		f.line("%s = call i32 @%s(ptr %s, ptr %s)", name, helper, f.memory[in.ID], args[0].text)
		f.pending(in)
		pending := f.results[in.ID]
		pending.callSlot, pending.direct, pending.value = "", true, "zeroinitializer"
		f.results[in.ID] = pending
	case ir.OpVariantSlotPublish:
		f.module.intrinsics["vbv_marshal_variant_slot_publish"] = "declare i32 @vbv_marshal_variant_slot_publish(ptr,ptr)"
		f.line("%s = call i32 @vbv_marshal_variant_slot_publish(ptr %s, %s)", name, f.memory[in.Args[0]], f.locale(in))
		f.pending(in)
	case ir.OpVariantSlotRelease:
		f.clear(f.memory[in.Args[0]], args[0].typ)
		value.text = ""
	case ir.OpObjectSlotCheck:
		f.module.intrinsics["vbv_marshal_object_check"] = "declare i32 @vbv_marshal_object_check(ptr, ptr, i32)"
		f.line("%s = call i32 @vbv_marshal_object_check(ptr %s, ptr %s, i32 %d)", name, args[0].text, classPointer(in.Class), in.Integer)
		f.pending(in)
		pending := f.results[in.ID]
		pointer := fmt.Sprintf("%%selected%d", in.ID)
		pending.direct, pending.value, pending.callSlot = true, pointer, ""
		pending.success = []string{
			fmt.Sprintf("%s = load ptr, ptr %s, align 1", pointer, args[0].text),
			fmt.Sprintf("call void @vbv_object_retain(ptr %s)", pointer),
		}
		f.results[in.ID] = pending
	case ir.OpArrayCheck:
		f.module.intrinsics["vbv_marshal_array_check"] = "declare i32 @vbv_marshal_array_check(ptr, i16)"
		f.line("%s = call i32 @vbv_marshal_array_check(ptr %s, i16 %d)", name, args[0].text, f.module.variantTag(ir.ElementType(args[0].typ)))
		f.pending(in)
	}
	return value
}

// Build an ABI header directly from known storage/value types. This is a
// borrowed payload: no copying, conversion, ownership acquisition or Date check.
func (f *function) borrowTypedHeader(in ir.Instruction, arg operand) {
	t := arg.typ
	t.Form = ir.Value
	source := arg.text
	if arg.typ.Form == ir.Reference {
		source = fmt.Sprintf("%%send.value%d", in.ID)
		f.line("%s = load %s, ptr %s, align 1", source, f.scalar(t), arg.text)
	}
	f.line("store %%vba.variant %s, ptr %s, align 16", f.module.variantLiteral(int64(f.module.variantTag(t)), 0), f.memory[in.ID])
	f.line("%%send.payload%d = getelementptr i8, ptr %s, i32 8", in.ID, f.memory[in.ID])
	f.line("store %s %s, ptr %%send.payload%d, align 1", f.scalar(t), source, in.ID)
	f.line("%s = load %%vba.variant, ptr %s, align 16", valueName(in.ID), f.memory[in.ID])
}
