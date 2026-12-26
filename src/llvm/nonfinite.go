package llvm

import (
	"fmt"
	"sihlfall.ch/vambas-vai/ir"
)

// Test the IEEE encoding with integer operations, without quieting its payload.
func (f *function) signalingNaN(id ir.ValueID, t ir.Type, value string) (string, string) {
	bits, mask, exponent, payload, quiet := 64, "9221120237041090560", "9218868437227405312", "2251799813685247", "2251799813685248"
	if t.Scalar == ir.Single {
		bits, mask, exponent, payload, quiet = 32, "2143289344", "2139095040", "4194303", "4194304"
	}
	n := func(s string) string { return fmt.Sprintf("%%nan.%s%d", s, id) }
	f.line("%s = bitcast %s %s to i%d", n("bits"), f.scalar(t), value, bits)
	f.line("%s = and i%d %s, %s", n("exponent"), bits, n("bits"), mask)
	f.line("%s = icmp eq i%d %s, %s", n("signaling"), bits, n("exponent"), exponent)
	f.line("%s = and i%d %s, %s", n("payload"), bits, n("bits"), payload)
	f.line("%s = icmp ne i%d %s, 0", n("nonzero"), bits, n("payload"))
	f.line("%s = and i1 %s, %s", n("invalid"), n("signaling"), n("nonzero"))
	f.line("%s = or i%d %s, %s", n("quiet.bits"), bits, n("bits"), quiet)
	f.line("%s = bitcast i%d %s to %s", n("quiet.value"), bits, n("quiet.bits"), f.scalar(t))
	f.line("%s = select i1 %s, %s %s, %s %s", n("value"), n("invalid"), f.scalar(t), n("quiet.value"), f.scalar(t), value)
	return n("invalid"), n("value")
}

func (f *function) floatAssignment(in ir.Instruction, args []operand) {
	target := args[0].typ
	target.Form = ir.Value
	if args[1].typ.Scalar == ir.Variant {
		f.module.intrinsics["vbv_assign_float"] = "declare i32 @vbv_assign_float(ptr,ptr,i32,ptr, ptr)"
		f.line("%s = call i32 @vbv_assign_float(ptr %s, ptr %s, i32 %d, ptr %%error, %s)", valueName(in.ID), args[0].text, f.memory[in.Args[1]], f.module.variantTag(target), f.locale(in))
		f.pending(in)
		return
	}
	store := func(value string) {
		if args[0].slot != 0 {
			f.storeSlot(args[0].slot, value)
		} else {
			f.line("store %s %s, ptr %s, align 1", f.scalar(target), value, args[0].text)
		}
	}
	if !in.Type.IsResult() {
		// Unchecked: convert and store without signaling NaN or range checks.
		converted := args[1].text
		if f.scalar(target) != f.scalar(args[1].typ) {
			op := "fpext"
			if target.Scalar == ir.Single {
				op = "fptrunc"
			}
			converted = fmt.Sprintf("%%assign.float%d", in.ID)
			f.line("%s = %s %s %s to %s", converted, op, f.scalar(args[1].typ), args[1].text, f.scalar(target))
		}
		store(converted)
		return
	}
	invalid, value := f.signalingNaN(in.ID, args[1].typ, args[1].text)
	converted := value
	if f.scalar(target) != f.scalar(args[1].typ) {
		op := "fpext"
		if target.Scalar == ir.Single {
			op = "fptrunc"
		}
		converted = fmt.Sprintf("%%assign.float%d", in.ID)
		f.line("%s = %s %s %s to %s", converted, op, f.scalar(args[1].typ), value, f.scalar(target))
	}
	if target.Scalar == ir.Date {
		f.line("%%assign.lower%d = fcmp ogt double %s, -6.574350e+05", in.ID, converted)
		f.line("%%assign.upper%d = fcmp olt double %s, 2.958466e+06", in.ID, converted)
		f.line("%%assign.valid%d = and i1 %%assign.lower%d, %%assign.upper%d", in.ID, in.ID, in.ID)
		invalid = fmt.Sprintf("%%assign.invalid%d", in.ID)
		f.line("%s = xor i1 %%assign.valid%d, true", invalid, in.ID)
		f.results[in.ID] = result{condition: invalid, direct: true, source: in.Source}
		// Date validation finishes before publication.
		success, failed, done := fmt.Sprintf("date.assign%d", in.ID), fmt.Sprintf("date.reject%d", in.ID), fmt.Sprintf("date.done%d", in.ID)
		f.current.branch(invalid, failed, success)
		f.current = f.newBlock(success)
		store(converted)
		f.current.jump(done)
		f.current = f.newBlock(failed)
		f.current.jump(done)
		f.current = f.newBlock(done)
		return
	}
	if target.Scalar == ir.Single && args[1].typ.Scalar == ir.Double {
		outside := f.singleOverflow(in.ID, args[1].text)
		combined := fmt.Sprintf("%%assign.invalid%d", in.ID)
		f.line("%s = or i1 %s, %s", combined, invalid, outside)
		invalid = combined
	}
	// Typed floating Let publishes even when the read or narrowing raises 6.
	store(converted)
	f.results[in.ID] = result{condition: invalid, direct: true, source: in.Source}
}
