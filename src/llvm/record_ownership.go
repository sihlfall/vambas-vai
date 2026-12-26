package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) copyRecordBytes(status, destination, source, operation string, id ir.RecordID) {
	width := f.module.target.sizeType()
	name := "llvm." + operation + ".p0.p0." + width
	f.module.intrinsics[name] = fmt.Sprintf("declare void @%s(ptr, ptr, %s, i1 immarg)", name, width)
	f.line("call void @%s(ptr %s, ptr %s, %s %d, i1 false)", name, destination, source, width, f.module.recordLayouts[id].size)
	f.line("%s = add i32 0, 0", status)
}

// Record values move only through memory intrinsics, never as first-class
// aggregates: LLVM splits an aggregate load or store into one value per
// element, which is ruinous for records with large inline arrays.
func (m *module) recordCopy(destination, source string, id ir.RecordID) string {
	width := m.target.sizeType()
	name := "llvm.memcpy.p0.p0." + width
	m.intrinsics[name] = fmt.Sprintf("declare void @%s(ptr, ptr, %s, i1 immarg)", name, width)
	return fmt.Sprintf("call void @%s(ptr %s, ptr %s, %s %d, i1 false)", name, destination, source, width, m.recordLayouts[id].size)
}

// Every native UDT has an all-zero default, including managed fields, inline
// arrays, fixed Strings and padding.
func (m *module) recordClear(pointer string, id ir.RecordID) string {
	width := m.target.sizeType()
	name := "llvm.memset.p0." + width
	m.intrinsics[name] = fmt.Sprintf("declare void @%s(ptr, i8, %s, i1 immarg)", name, width)
	return fmt.Sprintf("call void @%s(ptr %s, i8 0, %s %d, i1 false)", name, pointer, width, m.recordLayouts[id].size)
}

// Transfer a record's owners to retired destination storage and leave the
// source empty, so neither drops them twice.
func (f *function) moveRecord(destination, source string, id ir.RecordID) {
	f.line("%s", f.module.recordCopy(destination, source, id))
	f.line("%s", f.module.recordClear(source, id))
}

func (f *function) loadRecord(status, destination, source string, id ir.RecordID) {
	if f.module.program.Records[id-1].PlainData {
		f.copyRecordBytes(status, destination, source, "memcpy", id)
		return
	}
	f.module.recordOwnership(id)
	f.line("%s = call i32 @vba.native.record.load%d(ptr %s, ptr %s)", status, id, destination, source)
}

// Managed record publication uses explicit IR phases. Only POD stores reach here.
func (f *function) storePlainRecord(in ir.Instruction, destination string, operand int) {
	source := in.Args[operand]
	f.copyRecordBytes(valueName(in.ID), destination, f.memory[source], "memmove", f.valueTypes[source].Record)
}

func (m *module) recordMove(id ir.RecordID) string {
	name := fmt.Sprintf("@vba.native.record.move%d", id)
	if m.recordMoves[id] {
		return name
	}
	if m.recordMoves == nil {
		m.recordMoves = make(map[ir.RecordID]bool)
	}
	m.recordMoves[id] = true
	dispose := m.recordDisposal(id)
	// Finalizers see the destination being retired in place. The incoming
	// owner is already prepared, so installation cannot fail or deep-copy.
	width := m.target.sizeType()
	memcpy, memset := "llvm.memcpy.p0.p0."+width, "llvm.memset.p0."+width
	m.intrinsics[memcpy] = fmt.Sprintf("declare void @%s(ptr,ptr,%s,i1 immarg)", memcpy, width)
	m.intrinsics[memset] = fmt.Sprintf("declare void @%s(ptr,i8,%s,i1 immarg)", memset, width)
	m.recordHelpers = append(m.recordHelpers, fmt.Sprintf(`define internal void %[1]s(ptr %%destination, ptr noalias %%temporary) {
entry:
 call void %[4]s(ptr %%destination)
 call void @%[5]s(ptr %%destination, ptr %%temporary, %[2]s %[3]d, i1 false)
 call void @%[6]s(ptr %%temporary, i8 0, %[2]s %[3]d, i1 false)
 ret void
}
`, name, width, m.recordLayouts[id].size, dispose, memcpy, memset))
	return name
}

// Terminate the owners in a scalar record without resetting its plain bytes.
// The owner of the record decides whether to reset, replace, or discard them.
// A locked child cannot suppress termination of unrelated fields.
func (m *module) recordDisposal(id ir.RecordID) string {
	if m.program.Records[id-1].PlainData {
		return ""
	}
	name := fmt.Sprintf("@vba.native.record.dispose%d", id)
	if m.recordDisposals[id] {
		return name
	}
	if m.recordDisposals == nil {
		m.recordDisposals = make(map[ir.RecordID]bool)
	}
	m.recordDisposals[id] = true
	for _, f := range m.program.Records[id-1].Fields {
		t := f.Type
		if ir.Array(t) && len(f.Bounds) != 0 {
			t = ir.ElementType(t)
		}
		if t.Scalar == ir.Record {
			m.recordDisposal(t.Record)
		}
	}
	m.recordHelpers = append(m.recordHelpers, m.recordOwnershipFunction(id, "dispose"))
	return name
}

// Native record payloads have BSTR cells and inline fixed Strings. Compile
// ownership walks separately from the SDK/ANSI converters: snapshots must
// retain native owners.
func (m *module) recordOwnership(id ir.RecordID) string {
	name := fmt.Sprintf("@vba.record.ownership%d", id)
	if m.recordOwners[id] {
		return name
	}
	if m.recordOwners == nil {
		m.recordOwners = make(map[ir.RecordID]bool)
	}
	m.recordOwners[id] = true
	for _, f := range m.program.Records[id-1].Fields {
		t := f.Type
		if ir.Array(t) {
			t = ir.ElementType(t)
		}
		if t.Scalar == ir.Record {
			m.recordOwnership(t.Record)
		}
	}
	pod, publish := 0, "null"
	if m.program.Records[id-1].PlainData {
		pod = 1
	} else {
		publish = m.recordMove(id)
	}
	m.literals = append(m.literals, fmt.Sprintf("%s = private constant %%vba.record.ownership { i64 %d, i32 %d, ptr @vba.native.record.load%d, ptr @vba.native.record.clear%d, ptr @vba.native.record.check%d, ptr %s }", name, m.recordLayouts[id].size, pod, id, id, id, publish))
	for _, mode := range []string{"load", "terminate", "check"} {
		helper := m.recordOwnershipFunction(id, mode)
		m.recordHelpers = append(m.recordHelpers, helper)
	}
	m.recordHelpers = append(m.recordHelpers, nativeFieldClear("record", uint32(id), m.recordLayouts[id].size))
	for i, f := range m.program.Records[id-1].Fields {
		if ir.Array(f.Type) && len(f.Bounds) != 0 && (ir.ElementType(f.Type).Scalar == ir.Record || ir.ElementType(f.Type).Scalar == ir.Variant) {
			m.recordHelpers = append(m.recordHelpers, m.recordInlineOwnershipCheck(id, i))
		}
	}
	return name
}

// nativeFieldClear is a record's strict clear: nothing is released unless the
// whole record passes its lock check, and the plain bytes are reset after.
func nativeFieldClear(family string, id uint32, size uint64) string {
	return fmt.Sprintf(`define internal void @vba.native.%[1]s.clear%[2]d(ptr %%out) {
entry:
 %%terminated = call i1 @vba.native.%[1]s.terminate%[2]d(ptr %%out)
 br i1 %%terminated, label %%reset, label %%done
reset:
 call void @llvm.memset.p0.i64(ptr %%out, i8 0, i64 %[3]d, i1 false)
 br label %%done
done:
 ret void
}
`, family, id, size)
}

func (m *module) recordOwnershipFunction(id ir.RecordID, mode string) string {
	body := m.fieldOwnershipFunction("record", uint32(id), m.recordLayouts[id], m.program.Records[id-1].Fields, mode)
	if m.program.Records[id-1].ANSIOf != 0 && (mode == "terminate" || mode == "dispose") {
		m.intrinsics["vbv_marshal_scope_enter"] = "declare void @vbv_marshal_scope_enter(ptr)"
		m.intrinsics["vbv_marshal_scope_leave"] = "declare void @vbv_marshal_scope_leave(ptr)"
		body = strings.Replace(body, "entry:\n", "entry:\n %scope = alloca [12 x i64], align 8\n call void @vbv_marshal_scope_enter(ptr %scope)\n", 1)
		body = strings.ReplaceAll(body, " ret ", " call void @vbv_marshal_scope_leave(ptr %scope)\n ret ")
	}
	return body
}

// Field selection and lock/cleanup order of native UDT ownership. Class
// payloads have their own teardown (classFieldTeardown). Nested records
// always refer to UDT helpers, regardless of family.
func (m *module) fieldOwnershipFunction(family string, id uint32, l recordLayout, fields []ir.RecordField, mode string) string {
	operation := mode
	prepare := mode == "prepare"
	if prepare {
		mode = "load"
	}
	load, terminate, check := mode == "load", mode == "terminate", mode == "check"
	drop := terminate || mode == "dispose"
	result, params := "void", "ptr %out"
	if load {
		result, params = "i32", "ptr %out, ptr %in"
	} else if check {
		result = "i32"
	} else if terminate {
		result = "i1"
	}
	var out strings.Builder
	fmt.Fprintf(&out, "define internal %s @vba.native.%s.%s%d(%s) {\nentry:\n", result, family, operation, id, params)
	call := func(symbol, signature, arguments string, fallible bool, n int) {
		ret := "void"
		if fallible {
			ret = "i32"
		}
		// The shared Variant runtime already declares these native leaves.
		shared := symbol == "vbv_array_copy_compiled" || symbol == "vbv_array_clear_compiled" || symbol == "vbv_variant_load" || symbol == "vbv_variant_clear" || symbol == "vbv_object_load" || symbol == "vbv_object_clear"
		if !shared || !m.variants {
			m.intrinsics[symbol] = fmt.Sprintf("declare %s @%s(%s)", ret, symbol, signature)
		}
		if fallible {
			fmt.Fprintf(&out, " %%status%d = call i32 @%s(%s)\n", n, symbol, arguments)
		} else {
			fmt.Fprintf(&out, " call void @%s(%s)\n", symbol, arguments)
		}
	}
	m.intrinsics["llvm.memcpy.p0.p0.i64"] = "declare void @llvm.memcpy.p0.p0.i64(ptr,ptr,i64,i1 immarg)"
	m.intrinsics["llvm.memset.p0.i64"] = "declare void @llvm.memset.p0.i64(ptr,i8,i64,i1 immarg)"
	if load || check {
		out.WriteString(" %error = alloca i32\n store i32 0, ptr %error\n")
	}
	if check && family == "record" && m.program.Records[id-1].ANSIOf != 0 {
		out.WriteString(" ret i32 0\n}\n")
		return out.String()
	}
	if terminate {
		fmt.Fprintf(&out, " %%guard = call i32 @vba.native.%s.check%d(ptr %%out)\n %%locked = icmp ne i32 %%guard, 0\n br i1 %%locked, label %%return, label %%begin\nbegin:\n", family, id)
	}
	managed := func(t ir.Type) bool {
		return ir.Array(t) || t.Scalar == ir.Variant || ir.IsObject(t) || t.Scalar == ir.String || t.Scalar == ir.Record && !m.program.Records[t.Record-1].PlainData
	}
	if load {
		fmt.Fprintf(&out, " call void @llvm.memcpy.p0.p0.i64(ptr %%out, ptr %%in, i64 %d, i1 false)\n", l.size)
		// Detach all owners before the first fallible copy. A failure must
		// never release owners borrowed by the initial byte copy.
		for i, f := range fields {
			t := f.Type
			if ir.Array(t) && len(f.Bounds) != 0 {
				t = ir.ElementType(t)
			}
			if managed(t) {
				fmt.Fprintf(&out, " %%detach%d = getelementptr i8, ptr %%out, i64 %d\n call void @llvm.memset.p0.i64(ptr %%detach%d, i8 0, i64 %d, i1 false)\n", i, l.offsets[i], i, l.sizes[i])
			}
		}
	}
	for i := range fields {
		f := fields[i]
		t, count := f.Type, uint64(1)
		inline := ir.Array(t) && len(f.Bounds) != 0
		dynamic := ir.Array(t) && !inline
		if inline {
			t = ir.ElementType(t)
			for _, b := range f.Bounds {
				count *= uint64(int64(b.Upper) - int64(b.Lower) + 1)
			}
		}
		nested := !dynamic && t.Scalar == ir.Record
		if load || drop {
			if !managed(t) {
				continue
			}
		} else if check {
			if !dynamic && !nested && t.Scalar != ir.Variant {
				continue
			}
		}
		fmt.Fprintf(&out, " br label %%field%d\nfield%d:\n", i, i)
		foreign := family == "record" && m.program.Records[id-1].ANSIOf != 0
		inlineGuard := terminate && inline && !foreign && (nested || t.Scalar == ir.Variant)
		if inlineGuard {
			// Earlier Releases can change locks after the root check. Native
			// inline-array cleanup checks every child again before clearing any.
			fmt.Fprintf(&out, " %%inline%d = getelementptr i8, ptr %%out, i64 %d\n %%guard%d = call i32 @vba.native.%s.inline.check%d.%d(ptr %%inline%d)\n %%blocked%d = icmp ne i32 %%guard%d, 0\n br i1 %%blocked%d, label %%skip%d, label %%clear%d\nclear%d:\n", i, l.offsets[i], i, family, id, i, i, i, i, i, i, i, i)
		}
		index := "0"
		if count > 1 {
			predecessor := fmt.Sprintf("field%d", i)
			if inlineGuard {
				predecessor = fmt.Sprintf("clear%d", i)
			}
			fmt.Fprintf(&out, " br label %%loop%d\nloop%d:\n %%index%d = phi i64 [0, %%%s], [%%next%d, %%advance%d]\n", i, i, i, predecessor, i, i)
			index = fmt.Sprintf("%%index%d", i)
			if foreign && drop && !nested {
				fmt.Fprintf(&out, " %%reverse%d = sub i64 %d, %%index%d\n", i, count-1, i)
				index = fmt.Sprintf("%%reverse%d", i)
			}
		}
		// Record fields and inline elements both terminate in declaration order.
		fmt.Fprintf(&out, " %%step%d = mul i64 %s, %d\n %%offset%d = add i64 %%step%d, %d\n %%cell%d = getelementptr i8, ptr %%out, i64 %%offset%d\n", i, index, l.sizes[i]/count, i, i, l.offsets[i], i, i)
		cell := fmt.Sprintf("ptr %%cell%d", i)
		source := fmt.Sprintf("ptr %%source%d", i)
		if load {
			fmt.Fprintf(&out, " %%source%d = getelementptr i8, ptr %%in, i64 %%offset%d\n", i, i)
		}
		fallible := load || check
		if nested {
			arguments := cell
			if load {
				arguments += ", " + source
			}
			if fallible {
				fmt.Fprintf(&out, " %%status%d = call i32 @vba.native.record.%s%d(%s)\n", i, operation, t.Record, arguments)
			} else if terminate {
				fmt.Fprintf(&out, " call i1 @vba.native.record.terminate%d(%s)\n", t.Record, arguments)
			} else {
				fmt.Fprintf(&out, " call void @vba.native.record.%s%d(%s)\n", mode, t.Record, arguments)
			}
		} else if drop && family == "record" && m.program.Records[id-1].ANSIOf != 0 {
			leaf := "string"
			if dynamic {
				leaf = "array"
			} else if t.Scalar == ir.Variant {
				leaf = "variant"
			} else if ir.IsObject(t) {
				leaf = "object"
			}
			call("vbv_ansi_record_"+leaf+"_clear", "ptr", cell, false, i)
		} else if dynamic {
			switch mode {
			case "load":
				fmt.Fprintf(&out, " %%array%d = load ptr, ptr %%source%d\n", i, i)
				call("vbv_array_copy_compiled", "ptr,ptr,ptr", fmt.Sprintf("%s, ptr %%array%d, ptr %s", cell, i, m.recordCopyArrayOperations(t, prepare)), true, i)
			case "terminate", "dispose":
				call("vbv_array_clear_field", "ptr,ptr", cell+", ptr "+m.arrayOperations(t), false, i)
			case "check":
				// Only the field's own descriptor lock blocks. Its rows report
				// their errors when a cleanup walk reaches them.
				m.arrayOperations(t)
				fmt.Fprintf(&out, " %%array%[1]d = load ptr, %[2]s, align 1\n %%null%[1]d = icmp eq ptr %%array%[1]d, null\n br i1 %%null%[1]d, label %%present%[1]d, label %%descriptor%[1]d\ndescriptor%[1]d:\n %%locks.ptr%[1]d = getelementptr %%vba.array, ptr %%array%[1]d, i32 0, i32 3\n %%locks%[1]d = load i32, ptr %%locks.ptr%[1]d, align 1\n %%held%[1]d = icmp ne i32 %%locks%[1]d, 0\n %%blocked%[1]d = select i1 %%held%[1]d, i32 10, i32 0\n br label %%present%[1]d\npresent%[1]d:\n %%status%[1]d = phi i32 [0, %%field%[1]d], [%%blocked%[1]d, %%descriptor%[1]d]\n", i, cell)
			}
		} else {
			switch mode {
			case "load":
				switch t.Scalar {
				case ir.String:
					// VBA copies every String byte-exactly, including elements
					// of fixed-size arrays (audits/bstr-copy-semantics).
					fmt.Fprintf(&out, " %%text%d = load %%vba.string, %s, align 1\n %%status%d = call i32 @vba.str.copy(%s, %%vba.string %%text%d)\n", i, source, i, cell, i)
				case ir.Variant:
					symbol := "vbv_variant_load"
					if prepare {
						symbol = "vbv_record_variant_copy"
					}
					call(symbol, "ptr,ptr", cell+", "+source, true, i)
				case ir.Object, ir.ObjectDeclaredAs, ir.ObjectViewOf, ir.ObjectInstanceOf:
					call("vbv_object_load", "ptr,ptr,i32", cell+", "+source+", i32 0", true, i)
				}
			case "terminate", "dispose":
				if t.Scalar == ir.String {
					fmt.Fprintf(&out, " call void @vba.str.clear(%s)\n", cell)
				} else {
					symbol := "vbv_object_clear"
					if t.Scalar == ir.Variant {
						symbol = "vbv_record_variant_dispose"
					}
					call(symbol, "ptr", cell, false, i)
				}
			case "check":
				flag := 0
				if inline {
					flag = 1
				}
				call("vbv_record_variant_check", "ptr,i32", fmt.Sprintf("%s, i32 %d", cell, flag), true, i)
			}
		}
		if fallible {
			fmt.Fprintf(&out, " store i32 %%status%d, ptr %%error\n %%failed%d = icmp ne i32 %%status%d, 0\n br i1 %%failed%d, label %%failure, label %%ok%d\nok%d:\n", i, i, i, i, i, i)
		}
		if count > 1 {
			fmt.Fprintf(&out, " br label %%advance%d\nadvance%d:\n %%next%d = add i64 %%index%d, 1\n %%done%d = icmp eq i64 %%next%d, %d\n br i1 %%done%d, label %%end%d, label %%loop%d\nend%d:\n", i, i, i, i, i, i, count, i, i, i, i)
		}
		if inlineGuard {
			fmt.Fprintf(&out, " br label %%skip%d\nskip%d:\n", i, i)
		}
	}
	if terminate {
		out.WriteString(" ret i1 true\nreturn:\n ret i1 false\n")
	} else if load || check {
		out.WriteString(" ret i32 0\nfailure:\n")
		if load {
			fmt.Fprintf(&out, " call void @vba.native.%s.clear%d(ptr %%out)\n", family, id)
		}
		out.WriteString(" %result = load i32, ptr %error\n ret i32 %result\n")
	} else {
		out.WriteString(" ret void\n")
	}
	out.WriteString("}\n")
	return out.String()
}

func (m *module) recordInlineOwnershipCheck(id ir.RecordID, field int) string {
	return m.inlineFieldOwnershipCheck("record", uint32(id), field, m.program.Records[id-1].Fields[field], m.recordLayouts[id].sizes[field])
}

func (m *module) inlineFieldOwnershipCheck(family string, id uint32, field int, f ir.RecordField, size uint64) string {
	t, count := ir.ElementType(f.Type), uint64(1)
	for _, b := range f.Bounds {
		count *= uint64(int64(b.Upper) - int64(b.Lower) + 1)
	}
	var out strings.Builder
	fmt.Fprintf(&out, "define internal i32 @vba.native.%s.inline.check%d.%d(ptr %%out) {\nentry:\n br label %%loop\nloop:\n %%index = phi i64 [0, %%entry], [%%next, %%advance]\n %%offset = mul i64 %%index, %d\n %%cell = getelementptr i8, ptr %%out, i64 %%offset\n", family, id, field, size/count)
	if t.Scalar == ir.Record {
		fmt.Fprintf(&out, " %%status = call i32 @vba.native.record.check%d(ptr %%cell)\n", t.Record)
	} else {
		out.WriteString(" %status = call i32 @vbv_record_variant_check(ptr %cell, i32 1)\n")
	}
	fmt.Fprintf(&out, " %%failed = icmp ne i32 %%status, 0\n br i1 %%failed, label %%failure, label %%advance\nadvance:\n %%next = add i64 %%index, 1\n %%done = icmp eq i64 %%next, %d\n br i1 %%done, label %%success, label %%loop\nsuccess:\n ret i32 0\nfailure:\n ret i32 %%status\n}\n", count)
	return out.String()
}
