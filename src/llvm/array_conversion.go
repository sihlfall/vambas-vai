package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Each generated allocator keeps its bounds buffer alive through preparation
// and allocation. Its function scope also releases dynamic stack storage when
// the same allocation instruction is executed repeatedly by a caller.
func (m *module) arrayAllocateLike(t ir.Type, tag int64) string {
	m.arrayOperations(t)
	key := m.arrayOperationKey(t)
	name := fmt.Sprintf("@vba.array.allocate.like.%s.%d", key, tag)
	if m.arrayOperationTypes[name] {
		return name
	}
	m.arrayOperationTypes[name] = true
	storage := "@vba.array.storage." + key
	allocate := "vbv_array_allocate_by_vartype"
	switch {
	case tag >= 0:
		values := m.arrayAllocationValues(t, 0, "null", "null", "0", "0", "0")
		values[8] = fmt.Sprintf("i16 %d", tag)
		storage = name + ".storage"
		m.literals = append(m.literals, fmt.Sprintf("%s = private constant %%vba.array.allocation { %s }", storage, strings.Join(values, ", ")))
		allocate = "vbv_callback_allocate_marshalling_safearray"
	case t.Scalar == ir.ArrayRecord || t.Scalar == ir.ArrayString && t.StringLength != 0:
		allocate = "vbv_callback_allocate_array_by_element_size"
	case t.Scalar == ir.ArrayObject:
		allocate = "vbv_callback_allocate_object_array_with_iid"
	}
	m.intrinsics["vbv_array_prepare_like"] = "declare i32 @vbv_array_prepare_like(ptr,ptr,ptr,ptr)"
	m.intrinsics[allocate] = "declare i32 @" + allocate + "(ptr,i32,ptr)"
	var out strings.Builder
	line := func(format string, args ...any) { fmt.Fprintf(&out, " "+format+"\n", args...) }
	line("define internal i32 %s(ptr %%out, ptr %%source) {", name)
	out.WriteString("entry:\n")
	line("%%missing = icmp eq ptr %%source, null")
	line("br i1 %%missing, label %%empty, label %%prepare")
	out.WriteString("empty:\n")
	line("store ptr null, ptr %%out")
	line("ret i32 0")
	out.WriteString("prepare:\n")
	line("%%rank.ptr = getelementptr %%vba.array, ptr %%source, i32 0, i32 0")
	line("%%rank16 = load i16, ptr %%rank.ptr, align 1")
	line("%%rank = zext i16 %%rank16 to i32")
	line("%%bounds = alloca %%vba.array.bound, i32 %%rank")
	line("%%allocation = alloca %%vba.array.allocation")
	line("%%status = call i32 @vbv_array_prepare_like(ptr %%allocation, ptr %%source, ptr %s, ptr %%bounds)", storage)
	line("%%failed = icmp ne i32 %%status, 0")
	line("br i1 %%failed, label %%failure, label %%allocate")
	out.WriteString("failure:\n")
	line("ret i32 %%status")
	out.WriteString("allocate:\n")
	line("%%allocated = call i32 @%s(ptr %%out, i32 %%rank, ptr %%allocation)", allocate)
	line("ret i32 %%allocated")
	line("}")
	m.arrayHelpers = append(m.arrayHelpers, out.String())
	return name
}

func (f *function) arrayConversionInstruction(in ir.Instruction, args []operand) operand {
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	switch in.Op {
	case ir.OpArrayAllocateLike:
		f.line("%%array.source%d = load ptr, ptr %s, align 1", in.ID, args[0].text)
		allocate := f.module.arrayAllocateLike(args[0].typ, in.Integer)
		f.line("%s = call i32 %s(ptr %%call%d, ptr %%array.source%d)", name, allocate, in.ID, in.ID)
		f.pending(in)
	case ir.OpArrayLength:
		f.line("%%array.source%d = load ptr, ptr %s, align 1", in.ID, args[0].text)
		f.module.intrinsics["vbv_array_length"] = "declare i64 @vbv_array_length(ptr)"
		f.line("%s = call i64 @vbv_array_length(ptr %%array.source%d)", name, in.ID)
	case ir.OpArrayFlatRef:
		f.line("%%array.source%d = load ptr, ptr %s, align 1", in.ID, args[0].text)
		f.line("%%array.data.slot%d = getelementptr %%vba.array, ptr %%array.source%d, i32 0, i32 4", in.ID, in.ID)
		f.line("%%array.data%d = load ptr, ptr %%array.data.slot%d, align 1", in.ID, in.ID)
		size := f.module.nativeArrayElementSize(ir.ElementType(args[0].typ))
		f.line("%%array.offset%d = mul i64 %s, %d", in.ID, args[1].text, size)
		f.line("%s = getelementptr i8, ptr %%array.data%d, i64 %%array.offset%d", name, in.ID, in.ID)
	case ir.OpArrayIsFixed:
		f.module.intrinsics["vbv_array_is_fixed"] = "declare i32 @vbv_array_is_fixed(ptr)"
		f.line("%%array.fixed%d = call i32 @vbv_array_is_fixed(ptr %s)", in.ID, args[0].text)
		f.line("%%array.fixed.bool%d = icmp ne i32 %%array.fixed%d, 0", in.ID, in.ID)
		f.line("%s = sext i1 %%array.fixed.bool%d to i16", name, in.ID)
	case ir.OpArrayReader:
		f.module.intrinsics["vbv_marshal_array_reader"] = "declare i32 @vbv_marshal_array_reader(ptr,ptr,ptr,i16)"
		tag := f.module.arrayStorageTag(args[0].typ)
		f.line("%s = call i32 @vbv_marshal_array_reader(ptr %%call%d, ptr %s, ptr %s, i16 %d)", name, in.ID, args[0].text, args[1].text, tag)
		f.pending(in)
	case ir.OpArrayReaderSlot:
		value.text = f.memory[in.Args[0]] // The resource starts with its mutable slot.
	case ir.OpArrayReaderSource:
		f.line("%%reader.backing%d = getelementptr %%vba.array.reader, ptr %s, i32 0, i32 1", in.ID, f.memory[in.Args[0]])
		f.line("%%reader.owner%d = load ptr, ptr %%reader.backing%d, align 1", in.ID, in.ID)
		f.line("%%reader.fixed%d = icmp ne ptr %%reader.owner%d, null", in.ID, in.ID)
		f.line("%s = select i1 %%reader.fixed%d, ptr %%reader.backing%d, ptr %s", name, in.ID, in.ID, f.memory[in.Args[0]])
	}
	return value
}
