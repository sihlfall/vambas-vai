package llvm

import (
	"fmt"
	"sihlfall.ch/vambas-vai/ir"
)

func reverseComparison(op ir.Op) ir.Op {
	return map[ir.Op]ir.Op{ir.OpEqual: ir.OpEqual, ir.OpNotEqual: ir.OpNotEqual, ir.OpLess: ir.OpGreater, ir.OpLessEqual: ir.OpGreaterEqual, ir.OpGreater: ir.OpLess, ir.OpGreaterEqual: ir.OpLessEqual}[op]
}

func (f *function) typedCompare(in ir.Instruction, args []operand) {
	op := in.Op
	a, b := args[0], args[1]
	predicate := func(op ir.Op) string {
		return map[ir.Op]string{ir.OpEqual: "eq", ir.OpNotEqual: "ne", ir.OpLess: "slt", ir.OpLessEqual: "sle", ir.OpGreater: "sgt", ir.OpGreaterEqual: "sge"}[op]
	}
	n := func(s string) string { return fmt.Sprintf("%%typed.compare.%s%d", s, in.ID) }
	if a.typ.Scalar == ir.String || b.typ.Scalar == ir.String {
		index := 0
		if b.typ.Scalar == ir.String {
			a, b = b, a
			op = reverseComparison(op)
			index = 1
		}
		kind := map[ir.Scalar]string{ir.Double: "double", ir.Currency: "currency", ir.Boolean: "boolean", ir.Date: "date"}[b.typ.Scalar]
		callee := "vbv_compare_string_" + kind
		parameter := f.scalar(b.typ)
		if b.typ.Scalar == ir.Boolean && (!f.module.target.windows() || f.module.target.pointerBits == 32) {
			parameter += " signext"
		}
		f.module.intrinsics[callee] = fmt.Sprintf("declare i32 @%s(ptr,ptr,%s,i32,ptr)", callee, parameter)
		operation := map[ir.Op]int{ir.OpEqual: 1, ir.OpNotEqual: 2, ir.OpLess: 3, ir.OpLessEqual: 4, ir.OpGreater: 5, ir.OpGreaterEqual: 6}[op]
		locale := f.locale(in)
		f.line("%s = call i32 @%s(ptr %%call%d, ptr %s, %s %s, i32 %d, %s)", valueName(in.ID), callee, in.ID, f.memory[in.Args[index]], parameter, b.text, operation, locale)
		f.pending(in)
		return
	}
	if a.typ.Scalar == ir.Boolean || b.typ.Scalar == ir.Boolean {
		if b.typ.Scalar == ir.Boolean {
			a, b = b, a
			op = reverseComparison(op)
		}
		f.line("%s = trunc i16 %s to i8", n("byte"), a.text)
		pred := predicate(op)
		if pred[0] == 's' {
			pred = "u" + pred[1:]
		}
		f.line("%s = icmp %s i8 %s, %s", n("truth"), pred, n("byte"), b.text)
		f.line("%s = sext i1 %s to i16", valueName(in.ID), n("truth"))
		return
	}
	if b.typ.Scalar == ir.Currency {
		a, b = b, a
		op = reverseComparison(op)
	}
	if b.typ.Scalar == ir.LongLong {
		f.line("%s = mul i64 %s, 10000", n("scaled"), b.text)
		f.line("%s = icmp %s i64 %s, %s", n("truth"), predicate(op), a.text, n("scaled"))
		f.line("%s = sext i1 %s to i16", valueName(in.ID), n("truth"))
		return
	}
	value := b.text
	if b.typ.Scalar == ir.Single {
		f.line("%s = fpext float %s to double", n("wide"), value)
		value = n("wide")
	}
	callee := "vbv_currency_cmp_double"
	if b.typ.Scalar == ir.Date {
		callee += "_exact"
	}
	f.module.intrinsics[callee] = fmt.Sprintf("declare i32 @%s(i64,double)", callee)
	f.line("%s = call i32 @%s(i64 %s, double %s)", n("order"), callee, a.text, value)
	f.line("%s = fcmp uno double %s, %s", n("nan"), value, value)
	f.line("%s = icmp %s i32 %s, 0", n("truth"), predicate(op), n("order"))
	f.line("%s = sext i1 %s to i16", n("boolean"), n("truth"))
	f.results[in.ID] = result{condition: n("nan"), value: n("boolean"), direct: true, source: in.Source}
}
