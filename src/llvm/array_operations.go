package llvm

import (
	"fmt"
	"runtime"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) storeArray(in ir.Instruction, destination string, index int, source operand) {
	symbol, value := "vbv_array_store_compiled", source.text
	if in.MovesArg(index) {
		symbol = "vbv_array_move_compiled"
		f.module.intrinsics[symbol] = "declare i32 @" + symbol + "(ptr, ptr, ptr)"
		value = f.memory[in.Args[index]]
	}
	f.line("%s = call i32 @%s(ptr %s, ptr %s, ptr %s)", valueName(in.ID), symbol, destination, value, f.module.arrayOperations(source.typ))
}

// Element semantics are declaration facts. The runtime invokes these walks
// around its shared allocation, lock validation, and publication protocol.
// reset_data retains the array's allocation and shape; reset_fixed supplies
// the fixed-array Erase policy around that element walk.
func (m *module) arrayOperations(t ir.Type) string {
	key := m.arrayOperationKey(t)
	name := "@vba.array.operations." + key
	if m.arrayOperationTypes == nil {
		m.arrayOperationTypes = make(map[string]bool)
	}
	if !m.arrayOperationTypes[key] {
		m.arrayOperationTypes[key] = true
		storage := "@vba.array.storage." + key
		values := m.arrayAllocationValues(t, 0, "null", "null", "0", "0", "0")
		m.preparedArrayShapes = true
		m.literals = append(m.literals, fmt.Sprintf("%s = private constant %%vba.array.allocation { %s }", storage, strings.Join(values, ", ")))
		resetFixed := "vbv_callback_fixed_array_reset"
		boxTag, copyError := m.arrayStorageTag(t), 14
		switch {
		case t.Scalar == ir.ArrayRecord:
			boxTag = 0
		case t.Scalar == ir.ArrayString && t.StringLength != 0:
			boxTag = 0
		case t.Scalar == ir.ArrayString && (m.target.windows() || m.target.triple == "" && runtime.GOOS == "windows"):
			copyError = 7
		}
		m.intrinsics[resetFixed] = "declare i32 @" + resetFixed + "(ptr,ptr," + m.target.sizeType() + ")"
		operationValues := []string{"ptr @vba.array.copy." + key, "ptr @vba.array.reset_data." + key, "ptr " + storage, "ptr @" + resetFixed, fmt.Sprintf("i32 %d", boxTag), fmt.Sprintf("i32 %d", copyError)}
		if m.arrayOperationValues == nil {
			m.arrayOperationValues = make(map[string][]string)
		}
		m.arrayOperationValues[key] = operationValues
		m.literals = append(m.literals, fmt.Sprintf("%s = private constant %%vba.array.operations { %s }", name, strings.Join(operationValues, ", ")))

		if t.Scalar == ir.ArrayRecord {
			m.recordOwnership(t.Record)
		}
		for _, mode := range []string{"copy", "reset_data"} {
			helper := m.arrayOperationFunction(t, key, mode)
			m.arrayHelpers = append(m.arrayHelpers, helper)
		}
	}
	return name
}

func (m *module) arrayOperationFunction(t ir.Type, key, mode string) string {
	prepare := mode == "prepare"
	operation := mode
	if prepare {
		mode = "copy"
	}
	var out strings.Builder
	line := func(format string, args ...any) { fmt.Fprintf(&out, " "+format+"\n", args...) }
	integer := m.target.sizeType()
	element := ir.ElementType(t)
	size := m.nativeArrayElementSize(element)
	plainRecord := element.Scalar == ir.Record && m.program.Records[element.Record-1].PlainData
	parameters := fmt.Sprintf("ptr %%array, %s %%count", integer)
	if mode == "copy" {
		parameters = fmt.Sprintf("ptr %%array, ptr %%source, %s %%count", integer)
	}
	line("define internal i32 @vba.array.%s.%s(%s) {", operation, key, parameters)
	out.WriteString("entry:\n")
	line("%%empty = icmp eq %s %%count, 0", integer)
	line("br i1 %%empty, label %%done, label %%prepare")
	out.WriteString("prepare:\n")
	line("%%data.ptr = getelementptr %%vba.array, ptr %%array, i32 0, i32 4")
	line("%%data = load ptr, ptr %%data.ptr, align 1")
	stride := fmt.Sprint(size)
	sourceStride := stride
	if mode == "copy" {
		line("%%source.data.ptr = getelementptr %%vba.array, ptr %%source, i32 0, i32 4")
		line("%%source.data = load ptr, ptr %%source.data.ptr, align 1")
	}
	bulk := !ir.Managed(element) || plainRecord
	// Record rows use the ordered retirement walk. It stops at the first
	// field error; plain bytes are zeroed only after every row succeeds.
	retire := mode == "reset_data" && element.Scalar == ir.Record && !plainRecord && m.program.Records[element.Record-1].ANSIOf == 0
	memset := func(pointer, count string) {
		name := "llvm.memset.p0." + integer
		m.intrinsics[name] = fmt.Sprintf("declare void @%s(ptr,i8,%s,i1 immarg)", name, integer)
		line("call void @%s(ptr %s, i8 0, %s %s, i1 false)", name, pointer, integer, count)
	}
	memcpy := func(count string) {
		name := "llvm.memcpy.p0.p0." + integer
		m.intrinsics[name] = fmt.Sprintf("declare void @%s(ptr,ptr,%s,i1 immarg)", name, integer)
		line("call void @%s(ptr %%data, ptr %%source.data, %s %s, i1 false)", name, integer, count)
	}
	if retire {
		line("%%status = call i32 %s(ptr %%array, %s %%count)", m.arrayRetirement(t), integer)
		line("%%failed = icmp ne i32 %%status, 0")
		line("br i1 %%failed, label %%failure, label %%zero")
		out.WriteString("failure:\n")
		line("ret i32 %%status")
		out.WriteString("zero:\n")
		line("%%bytes = mul %s %%count, %s", integer, stride)
		memset("%data", "%bytes")
		line("br label %%done")
	} else if bulk {
		line("%%bytes = mul %s %%count, %s", integer, stride)
		if mode == "copy" {
			memcpy("%bytes")
		} else {
			memset("%data", "%bytes")
		}
		line("br label %%done")
	} else {
		line("br label %%walk")
		out.WriteString("walk:\n")
		line("br label %%loop")
		out.WriteString("loop:\n")
		line("%%index = phi %s [0, %%walk], [%%next, %%advance]", integer)
		line("%%offset = mul %s %%index, %s", integer, stride)
		line("%%cell = getelementptr i8, ptr %%data, %s %%offset", integer)
		if mode == "copy" {
			line("%%source.offset = mul %s %%index, %s", integer, sourceStride)
			line("%%source.cell = getelementptr i8, ptr %%source.data, %s %%source.offset", integer)
		}
		fallible := mode != "reset_data"
		switch mode {
		case "copy":
			switch element.Scalar {
			case ir.String:
				line("%%text = load %%vba.string, ptr %%source.cell, align 1")
				line("%%status = call i32 @vba.str.copy(ptr %%cell, %%vba.string %%text)")
			case ir.Variant:
				symbol := "vbv_record_variant_copy"
				m.intrinsics[symbol] = "declare i32 @" + symbol + "(ptr,ptr)"
				line("%%status = call i32 @%s(ptr %%cell, ptr %%source.cell)", symbol)
			case ir.Record:
				if prepare {
					line("%%status = call i32 %s(ptr %%cell, ptr %%source.cell)", m.recordPrepare(element.Record))
				} else {
					line("%%status = call i32 @vba.native.record.load%d(ptr %%cell, ptr %%source.cell)", element.Record)
				}
			case ir.Object, ir.ObjectDeclaredAs, ir.ObjectViewOf, ir.ObjectInstanceOf:
				line("%%object = load ptr, ptr %%source.cell, align 1")
				line("call void @vbv_object_retain(ptr %%object)")
				line("store ptr %%object, ptr %%cell, align 1")
				fallible = false
			}
		case "reset_data":
			// Cells are released in place, in index order. A Variant cell is
			// emptied before its payload is released; an Object cell keeps
			// its object until that release ends. Both also release a value
			// a callback installs in the current cell.
			switch element.Scalar {
			case ir.String:
				line("call void @vba.str.clear(ptr %%cell)")
			case ir.Variant:
				m.intrinsics["vbv_variant_clear_cell"] = "declare void @vbv_variant_clear_cell(ptr)"
				line("call void @vbv_variant_clear_cell(ptr %%cell)")
			case ir.Object, ir.ObjectDeclaredAs, ir.ObjectViewOf, ir.ObjectInstanceOf:
				m.intrinsics["vbv_object_release_cell"] = "declare void @vbv_object_release_cell(ptr)"
				line("call void @vbv_object_release_cell(ptr %%cell)")
			case ir.Record:
				// ANSI views own marshalling buffers, not native owners.
				line("call i1 @vba.native.record.terminate%d(ptr %%cell)", element.Record)
			}
		}
		if fallible {
			line("%%failed = icmp ne i32 %%status, 0")
			line("br i1 %%failed, label %%failure, label %%advance")
			out.WriteString("failure:\n")
			line("ret i32 %%status")
		} else {
			line("br label %%advance")
		}
		out.WriteString("advance:\n")
		line("%%next = add %s %%index, 1", integer)
		line("%%more = icmp ult %s %%next, %%count", integer)
		next := "done"
		if mode == "reset_data" {
			next = "zero"
		}
		line("br i1 %%more, label %%loop, label %%%s", next)
		if mode == "reset_data" {
			out.WriteString("zero:\n")
			line("%%bytes = mul %s %%count, %s", integer, stride)
			memset("%data", "%bytes")
			line("br label %%done")
		}
	}
	out.WriteString("done:\n")
	line("ret i32 0")
	out.WriteString("}\n")
	return out.String()
}
