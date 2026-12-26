package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Class instances have reference identity; their payload is never copied or
// published as a value. Allocation already supplies their zero defaults, and
// the payload is freed after teardown, so only field release is generated.
func (m *module) classFieldCleanup(class ir.ClassDefinition) string {
	id, layout := uint32(class.ID), m.classLayouts[class.ID]
	for _, field := range class.Fields {
		t := field.Type
		if ir.Array(t) {
			t = ir.ElementType(t)
		}
		if t.Scalar == ir.Record {
			m.recordOwnership(t.Record)
		}
	}
	m.recordHelpers = append(m.recordHelpers, m.classFieldTeardown(id, layout, class.Fields))
	return fmt.Sprintf("@vba.native.class.fields.clear%d", id)
}

// classFieldTeardown releases the fields in declaration order, as VBA does
// after Class_Terminate (class-field-cleanup audit). A top-level field
// follows the scope cleanup rules of a local of its type; record fields and
// rows follow ordered record retirement:
//
//   - A Variant field that owns a locked array stops the walk with error 10.
//     So does such a field in a record field, a record-array row or an inline
//     record element, at that precise field. Later fields stay unreleased.
//   - A locked typed array field blocks nothing. A record array still walks
//     its rows and is left to its lock holder; other arrays are skipped.
//   - A locked array below an unlocked Variant array, or in an element of an
//     inline Variant array, is skipped without stopping.
//
// While an error unwinds, nothing stops: the same fields are skipped and the
// walk returns 0.
func (m *module) classFieldTeardown(id uint32, l recordLayout, fields []ir.RecordField) string {
	var out strings.Builder
	fmt.Fprintf(&out, "define internal i32 @vba.native.class.fields.clear%d(ptr %%fields, i32 %%unwinding) {\nentry:\n %%unwind = icmp ne i32 %%unwinding, 0\n br i1 %%unwind, label %%dispose, label %%retire\nretire:\n", id)
	m.classFieldWalk(&out, l, fields, false)
	out.WriteString(" ret i32 0\ndispose:\n")
	m.classFieldWalk(&out, l, fields, true)
	out.WriteString(" ret i32 0\n}\n")
	return out.String()
}

func (m *module) classFieldWalk(out *strings.Builder, l recordLayout, fields []ir.RecordField, unwinding bool) {
	line := func(format string, args ...any) { fmt.Fprintf(out, " "+format+"\n", args...) }
	mode := "r"
	if unwinding {
		mode = "d"
	}
	for i, field := range fields {
		t, count := field.Type, uint64(1)
		inline := ir.Array(t) && len(field.Bounds) != 0
		if inline {
			t = ir.ElementType(t)
			for _, bound := range field.Bounds {
				count *= uint64(int64(bound.Upper) - int64(bound.Lower) + 1)
			}
		}
		if !ir.Managed(t) || t.Scalar == ir.Record && m.program.Records[t.Record-1].PlainData {
			continue
		}
		prefix := fmt.Sprintf("%s%d", mode, i)
		fmt.Fprintf(out, " br label %%%s\n%s:\n", prefix, prefix)
		index := "0"
		if inline {
			fmt.Fprintf(out, " br label %%%s.loop\n%s.loop:\n %%%s.index = phi i64 [0, %%%s], [%%%s.next, %%%s.advance]\n", prefix, prefix, prefix, prefix, prefix, prefix)
			index = "%" + prefix + ".index"
		}
		fmt.Fprintf(out, " %%%s.step = mul i64 %s, %d\n %%%s.offset = add i64 %%%s.step, %d\n %%%s.cell = getelementptr i8, ptr %%fields, i64 %%%s.offset\n", prefix, index, l.sizes[i]/count, prefix, prefix, l.offsets[i], prefix, prefix)
		cell := "%" + prefix + ".cell"
		switch {
		case t.Scalar == ir.Record && (unwinding || m.program.Records[t.Record-1].ANSIOf != 0):
			line("call void %s(ptr %s)", m.recordDisposal(t.Record), cell)
		case !unwinding && (inline || t.Scalar == ir.Record):
			m.retireCell(out, t, cell, prefix, inline)
		case inline && t.Scalar == ir.Variant:
			m.intrinsics["vbv_variant_clear_cell"] = "declare void @vbv_variant_clear_cell(ptr)"
			line("call void @vbv_variant_clear_cell(ptr %s)", cell)
		case inline && ir.IsObject(t):
			m.intrinsics["vbv_object_release_cell"] = "declare void @vbv_object_release_cell(ptr)"
			line("call void @vbv_object_release_cell(ptr %s)", cell)
		case t.Scalar == ir.ArrayRecord:
			// The rows are walked even under a lock on the descriptor.
			symbol := "vbv_record_array_exit_compiled"
			m.intrinsics[symbol] = "declare i32 @" + symbol + "(ptr,ptr,ptr)"
			arguments := fmt.Sprintf("ptr %s, ptr %s", cell, m.arrayOperations(t))
			if unwinding {
				line("call i32 @%s(%s, ptr %s)", symbol, arguments, m.arrayRelease(t))
				break
			}
			line("%%%s.error = call i32 @%s(%s, ptr @vba.array.reset_data.%s)", prefix, symbol, arguments, m.arrayOperationKey(t))
			m.classFieldStop(out, prefix, "%"+prefix+".error")
		case ir.Array(t):
			if !m.variants {
				m.intrinsics["vbv_array_clear_compiled"] = "declare void @vbv_array_clear_compiled(ptr,ptr)"
			}
			line("call void @vbv_array_clear_compiled(ptr %s, ptr %s)", cell, m.arrayOperations(t))
		case t.Scalar == ir.Variant && !unwinding:
			m.intrinsics["vbv_variant_exit"] = "declare i32 @vbv_variant_exit(ptr)"
			line("%%%s.error = call i32 @vbv_variant_exit(ptr %s)", prefix, cell)
			m.classFieldStop(out, prefix, "%"+prefix+".error")
		case t.Scalar == ir.Variant:
			if !m.variants {
				m.intrinsics["vbv_variant_clear"] = "declare void @vbv_variant_clear(ptr)"
			}
			line("call void @vbv_variant_clear(ptr %s)", cell)
		default:
			// Object and String fields release exactly as retirement does.
			m.retireCell(out, t, cell, prefix, false)
		}
		if inline {
			fmt.Fprintf(out, " br label %%%s.advance\n%s.advance:\n %%%s.next = add i64 %%%s.index, 1\n %%%s.done = icmp eq i64 %%%s.next, %d\n br i1 %%%s.done, label %%%s.end, label %%%s.loop\n%s.end:\n", prefix, prefix, prefix, prefix, prefix, prefix, count, prefix, prefix, prefix, prefix)
		}
	}
}

func (m *module) classFieldStop(out *strings.Builder, prefix, status string) {
	fmt.Fprintf(out, " %%%s.failed = icmp ne i32 %s, 0\n br i1 %%%s.failed, label %%%s.failure, label %%%s.ok\n%s.failure:\n ret i32 %s\n%s.ok:\n", prefix, status, prefix, prefix, prefix, prefix, status, prefix)
}
