package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Release managed fields in declaration order without resetting scalar bytes.
// Check nested values as their fields are reached; a later error does not
// restore fields already released. A locked array in a Variant field stops
// the walk; locked arrays in inline Variant-array elements are skipped.
// A locked typed-array field is set to NULL and the walk continues.
func (m *module) recordRetirement(id ir.RecordID) string {
	name := fmt.Sprintf("@vba.native.record.retire%d", id)
	if m.recordRetirements == nil {
		m.recordRetirements = make(map[ir.RecordID]bool)
	}
	if m.recordRetirements[id] {
		return name
	}
	m.recordRetirements[id] = true
	var out strings.Builder
	fmt.Fprintf(&out, "define internal i32 %s(ptr %%record) {\nentry:\n %%retire.status = alloca i32\n", name)
	layout := m.recordLayouts[id]
	for i, field := range m.program.Records[id-1].Fields {
		t, count := field.Type, uint64(1)
		inline := ir.Array(t) && len(field.Bounds) != 0
		if inline {
			t = ir.ElementType(t)
			for _, bound := range field.Bounds {
				count *= uint64(int64(bound.Upper) - int64(bound.Lower) + 1)
			}
		}
		if !ir.Managed(t) {
			continue
		}
		prefix := fmt.Sprintf("f%d", i)
		fmt.Fprintf(&out, " br label %%%s\n%s:\n", prefix, prefix)
		index := "0"
		if inline {
			fmt.Fprintf(&out, " br label %%%s.loop\n%s.loop:\n %%%s.index = phi i64 [0, %%%s], [%%%s.next, %%%s.advance]\n", prefix, prefix, prefix, prefix, prefix, prefix)
			index = "%" + prefix + ".index"
		}
		fmt.Fprintf(&out, " %%%s.step = mul i64 %s, %d\n %%%s.offset = add i64 %%%s.step, %d\n %%%s.cell = getelementptr i8, ptr %%record, i64 %%%s.offset\n", prefix, index, layout.sizes[i]/count, prefix, prefix, layout.offsets[i], prefix, prefix)
		m.retireCell(&out, t, "%"+prefix+".cell", prefix, inline)
		if inline {
			fmt.Fprintf(&out, " br label %%%s.advance\n%s.advance:\n %%%s.next = add i64 %%%s.index, 1\n %%%s.done = icmp eq i64 %%%s.next, %d\n br i1 %%%s.done, label %%%s.end, label %%%s.loop\n%s.end:\n", prefix, prefix, prefix, prefix, prefix, prefix, count, prefix, prefix, prefix, prefix)
		}
	}
	out.WriteString(" ret i32 0\n}\n")
	m.recordHelpers = append(m.recordHelpers, out.String())
	return name
}

// An array element, inline or dynamic, follows the element-cell policy of
// reset_data and skips a locked array silently. A field keeps its old Variant
// header visible during release and stops at a locked array with error 10.
func (m *module) retireCell(out *strings.Builder, t ir.Type, cell, prefix string, element bool) {
	line := func(format string, args ...any) { fmt.Fprintf(out, " "+format+"\n", args...) }
	status := ""
	switch {
	case ir.Array(t):
		m.intrinsics["vbv_array_retire_field"] = "declare i32 @vbv_array_retire_field(ptr,ptr,ptr)"
		line("%%%s.error = call i32 @vbv_array_retire_field(ptr %s, ptr %s, ptr %s)", prefix, cell, m.arrayOperations(t), m.arrayRetirement(t))
		status = "%" + prefix + ".error"
	case t.Scalar == ir.Record:
		line("%%%s.error = call i32 %s(ptr %s)", prefix, m.recordRetirement(t.Record), cell)
		status = "%" + prefix + ".error"
	case t.Scalar == ir.Variant && element:
		m.intrinsics["vbv_variant_clear_cell"] = "declare void @vbv_variant_clear_cell(ptr)"
		line("call void @vbv_variant_clear_cell(ptr %s)", cell)
	case t.Scalar == ir.Variant:
		m.intrinsics["vbv_variant_retire"] = "declare i32 @vbv_variant_retire(ptr,ptr)"
		line("store i32 0, ptr %%retire.status")
		line("%%%s.error = call i32 @vbv_variant_retire(ptr %%retire.status, ptr %s)", prefix, cell)
		line("%%%s.status = load i32, ptr %%retire.status", prefix)
		line("%%%s.locked = icmp eq i32 %%%s.status, 1", prefix, prefix)
		line("%%%s.result = select i1 %%%s.locked, i32 10, i32 %%%s.error", prefix, prefix, prefix)
		status = "%" + prefix + ".result"
	case ir.IsObject(t) && element:
		m.intrinsics["vbv_object_release_cell"] = "declare void @vbv_object_release_cell(ptr)"
		line("call void @vbv_object_release_cell(ptr %s)", cell)
	case t.Scalar == ir.String:
		m.intrinsics["vbv_bstr_free"] = "declare void @vbv_bstr_free(ptr)"
		line("%%%s.old = load ptr, ptr %s, align 1", prefix, cell)
		line("call void @vbv_bstr_free(ptr %%%s.old)", prefix)
		line("store ptr null, ptr %s, align 1", cell)
	case ir.IsObject(t):
		if !m.variants {
			m.intrinsics["vbv_object_clear"] = "declare void @vbv_object_clear(ptr)"
		}
		line("call void @vbv_object_clear(ptr %s)", cell)
	}
	if status != "" {
		line("%%%s.failed = icmp ne i32 %s, 0", prefix, status)
		line("br i1 %%%s.failed, label %%%s.failure, label %%%s.ok", prefix, prefix, prefix)
		fmt.Fprintf(out, "%s.failure:\n ret i32 %s\n%s.ok:\n", prefix, status, prefix)
	}
}

func (m *module) arrayRetirement(t ir.Type) string {
	key := m.arrayOperationKey(t)
	name := "@vba.array.retire." + key
	if m.arrayRetirements == nil {
		m.arrayRetirements = make(map[string]bool)
	}
	if m.arrayRetirements[key] {
		return name
	}
	m.arrayRetirements[key] = true
	integer := m.target.sizeType()
	element := ir.ElementType(t)
	var out strings.Builder
	fmt.Fprintf(&out, "define internal i32 %s(ptr %%array, %s %%count) {\nentry:\n %%retire.status = alloca i32\n %%empty = icmp eq %s %%count, 0\n br i1 %%empty, label %%done, label %%prepare\nprepare:\n %%data.ptr = getelementptr %%vba.array, ptr %%array, i32 0, i32 4\n %%data = load ptr, ptr %%data.ptr, align 1\n br label %%loop\nloop:\n %%index = phi %s [0, %%prepare], [%%next, %%advance]\n %%offset = mul %s %%index, %d\n %%cell = getelementptr i8, ptr %%data, %s %%offset\n", name, integer, integer, integer, integer, m.nativeArrayElementSize(element), integer)
	m.retireCell(&out, element, "%cell", "element", true)
	fmt.Fprintf(&out, " br label %%advance\nadvance:\n %%next = add %s %%index, 1\n %%end = icmp eq %s %%next, %%count\n br i1 %%end, label %%done, label %%loop\ndone:\n ret i32 0\n}\n", integer, integer)
	m.arrayHelpers = append(m.arrayHelpers, out.String())
	return name
}

// arrayRelease is the record-array walk for cleanup while an error unwinds.
// It never stops: each row's dispose walk skips a Variant field that owns a
// locked array and continues (scope-cleanup-errors audit). Plain records
// share the operations' reset_data.
func (m *module) arrayRelease(t ir.Type) string {
	key := m.arrayOperationKey(t)
	m.arrayOperations(t)
	element := ir.ElementType(t)
	if m.program.Records[element.Record-1].PlainData {
		return "@vba.array.reset_data." + key
	}
	name := "@vba.array.release." + key
	if m.arrayReleases == nil {
		m.arrayReleases = make(map[string]bool)
	}
	if m.arrayReleases[key] {
		return name
	}
	m.arrayReleases[key] = true
	integer := m.target.sizeType()
	memset := "llvm.memset.p0." + integer
	m.intrinsics[memset] = fmt.Sprintf("declare void @%s(ptr,i8,%s,i1 immarg)", memset, integer)
	size := m.nativeArrayElementSize(element)
	var out strings.Builder
	fmt.Fprintf(&out, "define internal i32 %s(ptr %%array, %s %%count) {\nentry:\n %%empty = icmp eq %s %%count, 0\n br i1 %%empty, label %%done, label %%prepare\nprepare:\n %%data.ptr = getelementptr %%vba.array, ptr %%array, i32 0, i32 4\n %%data = load ptr, ptr %%data.ptr, align 1\n br label %%loop\n", name, integer, integer)
	fmt.Fprintf(&out, "loop:\n %%index = phi %s [0, %%prepare], [%%next, %%loop]\n %%offset = mul %s %%index, %d\n %%cell = getelementptr i8, ptr %%data, %s %%offset\n call void %s(ptr %%cell)\n %%next = add %s %%index, 1\n %%more = icmp ult %s %%next, %%count\n br i1 %%more, label %%loop, label %%zero\n", integer, integer, size, integer, m.recordDisposal(element.Record), integer, integer)
	fmt.Fprintf(&out, "zero:\n %%bytes = mul %s %%count, %d\n call void @%s(ptr %%data, i8 0, %s %%bytes, i1 false)\n br label %%done\ndone:\n ret i32 0\n}\n", integer, size, memset, integer)
	m.arrayHelpers = append(m.arrayHelpers, out.String())
	return name
}

func (m *module) recordPrepare(id ir.RecordID) string {
	name := fmt.Sprintf("@vba.native.record.prepare%d", id)
	if m.recordPreparations == nil {
		m.recordPreparations = make(map[ir.RecordID]bool)
	}
	if m.recordPreparations[id] {
		return name
	}
	m.recordPreparations[id] = true
	m.recordOwnership(id)
	for _, field := range m.program.Records[id-1].Fields {
		t := field.Type
		if ir.Array(t) {
			t = ir.ElementType(t)
		}
		if t.Scalar == ir.Record {
			m.recordPrepare(t.Record)
		}
	}
	m.recordHelpers = append(m.recordHelpers, m.recordOwnershipFunction(id, "prepare"))
	return name
}

func (m *module) recordCopyArrayOperations(t ir.Type, prepare bool) string {
	base := m.arrayOperations(t)
	if !prepare {
		return base
	}
	key := m.arrayOperationKey(t)
	name := "@vba.array.prepare.operations." + key
	if m.arrayPrepareCopies == nil {
		m.arrayPrepareCopies = make(map[string]bool)
	}
	if m.arrayPrepareCopies[key] {
		return name
	}
	m.arrayPrepareCopies[key] = true
	values := append([]string(nil), m.arrayOperationValues[key]...)
	values[0] = "ptr @vba.array.prepare." + key
	m.literals = append(m.literals, fmt.Sprintf("%s = private constant %%vba.array.operations { %s }", name, strings.Join(values, ", ")))
	m.arrayHelpers = append(m.arrayHelpers, m.arrayOperationFunction(t, key, "prepare"))
	return name
}
