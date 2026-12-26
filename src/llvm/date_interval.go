package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (f *function) intervalLiteral(id ir.ValueID) string {
	for _, s := range f.procedure.Statements {
		for _, in := range s.Instructions {
			if in.ID != id {
				continue
			}
			// Ordinary arguments now have explicit materialization and Try nodes.
			// Retain constant interval specialization through those conversions.
			if (in.Op == ir.OpTry || in.Op == ir.OpConvert) && in.Type.Scalar == ir.String && len(in.Args) == 1 {
				return f.intervalLiteral(in.Args[0])
			}
			if in.Op != ir.OpStringLiteral {
				return ""
			}
			var text strings.Builder
			for _, unit := range in.Units {
				if unit > 127 {
					return ""
				}
				text.WriteByte(byte(unit))
			}
			return strings.ToLower(text.String())
		}
	}
	return ""
}

func (f *function) scalarDateIntervalInstruction(in ir.Instruction, args []operand) {
	if in.Library == stdlib.DatePart {
		literal := f.intervalLiteral(in.Args[1])
		member := map[string]stdlib.MemberID{"yyyy": stdlib.Year, "m": stdlib.Month, "d": stdlib.Day, "h": stdlib.Hour, "n": stdlib.Minute, "s": stdlib.Second, "q": stdlib.Month}[literal]
		if member != 0 {
			lowered := in
			lowered.Library = member
			lowered.Args = in.Args[:1]
			operands := args[:1]
			f.scalarDateInstruction(lowered, operands)
			r := f.results[in.ID]
			n := func(s string) string { return fmt.Sprintf("%%part.%s.%d", s, in.ID) }
			if literal == "q" {
				f.line("%s = load i16, ptr %s", n("month"), r.callSlot)
				f.line("%s = sub i16 %s, 1", n("zero"), n("month"))
				f.line("%s = udiv i16 %s, 3", n("quarter"), n("zero"))
				f.line("%s = add i16 %s, 1", n("value"), n("quarter"))
				r.direct = true
				r.value = n("value")
			}
			f.line("%s = icmp ugt i32 %s, 7", n("first.bad"), args[2].text)
			f.line("%s = icmp ugt i32 %s, 3", n("week.bad"), args[3].text)
			f.line("%s = or i1 %s, %s", n("flags.bad"), n("first.bad"), n("week.bad"))
			f.line("%s = or i1 %s, %s", n("failed"), n("flags.bad"), r.condition)
			status := r.status
			if status == "" {
				status = "6"
			}
			f.line("%s = select i1 %s, i32 5, i32 %s", n("status"), n("flags.bad"), status)
			r.condition = n("failed")
			r.status = n("status")
			r.recordError = true
			f.results[in.ID] = r
			return
		}
		f.module.intrinsics["vbv_datepart_date_locale"] = "declare i32 @vbv_datepart_date_locale(ptr, double, ptr, i32, i32, i32, ptr)"
		locale := f.locale(in)
		f.line("%s = call i32 @vbv_datepart_date_locale(ptr %%call%d, double %s, ptr %s, i32 %s, i32 %s, i32 %d, %s)",
			valueName(in.ID), in.ID, args[0].text, f.memory[in.Args[1]], args[2].text, args[3].text, f.module.program.FormattingDialect, locale)
	} else if in.Library == stdlib.DateAdd {
		f.module.intrinsics["vbv_dateadd_date"] = "declare i32 @vbv_dateadd_date(ptr, double, double, ptr)"
		f.line("%s = call i32 @vbv_dateadd_date(ptr %%call%d, double %s, double %s, ptr %s)", valueName(in.ID), in.ID, args[0].text, args[1].text, f.memory[in.Args[2]])
	} else {
		f.module.intrinsics["vbv_datediff_date"] = "declare i32 @vbv_datediff_date(ptr, double, double, ptr, i32, i32)"
		f.line("%s = call i32 @vbv_datediff_date(ptr %%call%d, double %s, double %s, ptr %s, i32 %s, i32 %s)", valueName(in.ID), in.ID, args[0].text, args[1].text, f.memory[in.Args[2]], args[3].text, args[4].text)
	}
	f.pending(in)
}
