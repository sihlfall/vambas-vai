package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) radixView(in ir.Instruction, a operand) {
	n := func(s string) string { return fmt.Sprintf("%%radix.%s%d", s, in.ID) }
	typ := f.scalar(a.typ)
	shift := 4
	if in.Integer == 8 {
		shift = 3
	}
	entry := f.current.label
	loop := fmt.Sprintf("radix.loop%d", in.ID)
	done := fmt.Sprintf("radix.done%d", in.ID)
	f.current.jump(loop)
	f.current = f.newBlock(loop)
	f.line("%s = phi %s [ %s, %%%s ], [ %s, %%%s ]", n("remaining"), typ, a.text, entry, n("next"), loop)
	f.line("%s = phi i32 [ 22, %%%s ], [ %s, %%%s ]", n("end"), entry, n("index"), loop)
	f.line("%s = sub i32 %s, 1", n("index"), n("end"))
	f.line("%s = and %s %s, %d", n("digit"), typ, n("remaining"), (1<<shift)-1)
	f.line("%s = add %s %s, 48", n("decimal"), typ, n("digit"))
	character := n("decimal")
	if shift == 4 {
		f.line("%s = icmp ult %s %s, 10", n("number"), typ, n("digit"))
		f.line("%s = add %s %s, 55", n("letter"), typ, n("digit"))
		character = n("character")
		f.line("%s = select i1 %s, %s %s, %s %s", character, n("number"), typ, n("decimal"), typ, n("letter"))
	}
	unit := character
	if typ != "i16" {
		op := "trunc"
		if typ == "i8" {
			op = "zext"
		}
		unit = n("unit")
		f.line("%s = %s %s %s to i16", unit, op, typ, character)
	}
	f.line("%s = getelementptr [22 x i16], ptr %%radix.buffer%d, i32 0, i32 %s", n("pointer"), in.ID, n("index"))
	f.line("store i16 %s, ptr %s, align 2", unit, n("pointer"))
	f.line("%s = lshr %s %s, %d", n("next"), typ, n("remaining"), shift)
	f.line("%s = icmp eq %s %s, 0", n("finished"), typ, n("next"))
	f.current.branch(n("finished"), done, loop)
	f.current = f.newBlock(done)
	f.line("%s = sub i32 22, %s", n("length"), n("index"))
	f.line("%s = insertvalue %%vba.string.view poison, i32 %s, 0", n("partial"), n("length"))
	f.line("%s = insertvalue %%vba.string.view %s, ptr %s, 1", valueName(in.ID), n("partial"), n("pointer"))
}
