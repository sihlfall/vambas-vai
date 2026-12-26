package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Argument count and binding modes are call-site facts. Share code only between
// identical mode sequences; no argument-description table reaches the runtime.
func (m *module) paramArrayPack(modes string) string {
	key := modes
	if key == "" {
		key = "empty"
	}
	name := "@vba.paramarray.pack." + key
	if m.paramArrayPacks == nil {
		m.paramArrayPacks = make(map[string]bool)
	}
	if m.paramArrayPacks[key] {
		return name
	}
	m.paramArrayPacks[key] = true
	t := ir.Type{Scalar: ir.ArrayVariant}
	operations := m.arrayOperations(t)
	allocation := "@vba.paramarray.empty.allocation"
	if len(modes) != 0 {
		allocation, _ = m.constantArrayAllocation(t, []int64{0, int64(len(modes) - 1)})
	} else {
		bounds := "@vba.paramarray.empty.bounds"
		values := m.arrayAllocationValues(t, 1, bounds, bounds, "0", "0", "0")
		m.literals = append(m.literals,
			bounds+" = private constant %vba.array.bound { i32 0, i32 0 }",
			allocation+" = private constant %vba.array.allocation { "+strings.Join(values, ", ")+" }")
	}
	integer := m.target.sizeType()
	m.intrinsics["vbv_array_allocate_by_vartype"] = "declare i32 @vbv_array_allocate_by_vartype(ptr,i32,ptr)"
	m.intrinsics["vbv_paramarray_bind"] = "declare i32 @vbv_paramarray_bind(ptr,ptr)"
	m.intrinsics["vbv_paramarray_publish"] = "declare i32 @vbv_paramarray_publish(ptr,ptr,ptr)"
	m.intrinsics["vbv_array_destroy_compiled"] = "declare i32 @vbv_array_destroy_compiled(ptr,ptr," + integer + ")"
	var out strings.Builder
	line := func(format string, args ...any) { fmt.Fprintf(&out, " "+format+"\n", args...) }
	parameters := []string{"ptr %out"}
	for i := range modes {
		parameters = append(parameters, fmt.Sprintf("ptr %%arg%d", i))
	}
	line("define internal i32 %s(%s) {", name, strings.Join(parameters, ", "))
	out.WriteString("entry:\n")
	line("%%slot = alloca ptr")
	line("store ptr null, ptr %%slot")
	line("%%allocation = call i32 @vbv_array_allocate_by_vartype(ptr %%slot, i32 1, ptr %s)", allocation)
	line("%%failed = icmp ne i32 %%allocation, 0")
	line("br i1 %%failed, label %%allocation.failure, label %%allocated")
	out.WriteString("allocation.failure:\n")
	line("ret i32 %%allocation")
	out.WriteString("allocated:\n")
	line("%%next = load ptr, ptr %%slot")
	if len(modes) != 0 {
		line("%%data.ptr = getelementptr %%vba.array, ptr %%next, i32 0, i32 4")
		line("%%data = load ptr, ptr %%data.ptr, align 1")
	}
	var failures []string
	for i, mode := range modes {
		block := "allocated"
		if i != 0 {
			block = fmt.Sprintf("argument%d", i)
			fmt.Fprintf(&out, "%s:\n", block)
		}
		line("%%cell%d = getelementptr %%vba.variant, ptr %%data, %s %d", i, integer, i)
		symbol := "vbv_variant_load"
		if mode == 'r' {
			symbol = "vbv_paramarray_bind"
		}
		line("%%status%d = call i32 @%s(ptr %%cell%d, ptr %%arg%d)", i, symbol, i, i)
		line("%%failed%d = icmp ne i32 %%status%d, 0", i, i)
		next := "publish"
		if i+1 != len(modes) {
			next = fmt.Sprintf("argument%d", i+1)
		}
		line("br i1 %%failed%d, label %%failure, label %%%s", i, next)
		failures = append(failures, fmt.Sprintf("[%%status%d, %%%s]", i, block))
	}
	if len(modes) == 0 {
		line("br label %%publish")
	}
	out.WriteString("publish:\n")
	line("%%commit = call i32 @vbv_paramarray_publish(ptr %%out, ptr %%next, ptr %s)", operations)
	line("%%commit.failed = icmp ne i32 %%commit, 0")
	line("br i1 %%commit.failed, label %%failure, label %%done")
	failures = append(failures, "[%commit, %publish]")
	out.WriteString("failure:\n")
	line("%%error = phi i32 %s", strings.Join(failures, ", "))
	line("%%discard = call i32 @vbv_array_destroy_compiled(ptr %%next, ptr %s, %s %d)", operations, integer, len(modes))
	line("ret i32 %%error")
	out.WriteString("done:\n")
	line("ret i32 0")
	out.WriteString("}\n")
	m.arrayHelpers = append(m.arrayHelpers, out.String())
	return name
}
