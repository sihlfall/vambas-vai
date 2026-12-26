package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

// Both checks read current storage: the first precedes RHS evaluation and the
// second sees any RHS mutation. The actual memcpy runs only after a valid Try.
func (f *function) midMutation(in ir.Instruction, args []operand) {
	n := func(s string) string { return fmt.Sprintf("%%mid.%s%d", s, in.ID) }
	length, data := fmt.Sprint(args[0].typ.StringLength), args[0].text
	if args[0].typ.Scalar != ir.FixedString {
		f.line("%s = load %%vba.string, ptr %s, align 1", n("current"), args[0].text)
		f.line("%s = call i32 @vba.str.len(%%vba.string %s)", n("length"), n("current"))
		f.line("%s = extractvalue %%vba.string %s, 0", n("data"), n("current"))
		length, data = n("length"), n("data")
	}
	// start-1 is unsigned: zero and negative starts wrap above every valid
	// String length, so one comparison handles both ends without overflow.
	f.line("%s = sub i32 %s, 1", n("offset"), args[1].text)
	f.line("%s = icmp uge i32 %s, %s", n("outside"), n("offset"), length)
	f.line("%s = icmp slt i32 %s, 0", n("negative"), args[2].text)
	f.line("%s = or i1 %s, %s", n("invalid"), n("outside"), n("negative"))
	r := result{condition: n("invalid"), status: "5", recordError: true, source: in.Source}
	if in.Op == ir.OpMidAssign {
		emit := func(format string, values ...any) { r.success = append(r.success, fmt.Sprintf(format, values...)) }
		replacementLength, replacementData := n("replacement.length"), n("replacement.data")
		if args[3].typ.Scalar == ir.StringView {
			emit("%s = extractvalue %%vba.string.view %s, 0", replacementLength, args[3].text)
			emit("%s = extractvalue %%vba.string.view %s, 1", replacementData, args[3].text)
		} else {
			emit("%s = call i32 @vba.str.len(%%vba.string %s)", replacementLength, args[3].text)
			emit("%s = extractvalue %%vba.string %s, 0", replacementData, args[3].text)
		}
		emit("%s = sub i32 %s, %s", n("remaining"), length, n("offset"))
		emit("%s = icmp ult i32 %s, %s", n("shorter"), args[2].text, n("remaining"))
		emit("%s = select i1 %s, i32 %s, i32 %s", n("limit"), n("shorter"), args[2].text, n("remaining"))
		emit("%s = icmp ult i32 %s, %s", n("replacement.shorter"), replacementLength, n("limit"))
		emit("%s = select i1 %s, i32 %s, i32 %s", n("count"), n("replacement.shorter"), replacementLength, n("limit"))
		emit("%s = getelementptr i16, ptr %s, i32 %s", n("destination"), data, n("offset"))
		integer, count := f.module.target.sizeType(), n("count")
		if integer == "i64" {
			emit("%s = zext i32 %s to i64", n("wide.count"), count)
			count = n("wide.count")
		}
		emit("%s = shl %s %s, 1", n("bytes"), integer, count)
		intrinsic := "llvm.memcpy.p0.p0." + integer
		f.module.intrinsics[intrinsic] = fmt.Sprintf("declare void @%s(ptr,ptr,%s,i1 immarg)", intrinsic, integer)
		// Prepared replacement snapshots are independent of destination storage.
		emit("call void @%s(ptr align 1 %s, ptr align 1 %s, %s %s, i1 false)", intrinsic, n("destination"), replacementData, integer, n("bytes"))
	}
	f.results[in.ID] = r
}
