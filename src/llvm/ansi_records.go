package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Unicode aggregate results still use their separate SDK adapter. ANSI
// argument conversion is generated in lowering/ansi_records.go as ordinary IR.
func (m *module) unicodeRecordAdapter(id ir.RecordID) string {
	const family = "unicode"
	name := fmt.Sprintf("@vba.%s.record.adapter%d", family, id)
	if m.recordAdapters[name] {
		return name
	}
	if m.recordAdapters == nil {
		m.recordAdapters = make(map[string]bool)
	}
	m.recordAdapters[name] = true
	for _, field := range m.program.Records[id-1].Fields {
		t := field.Type
		if ir.Array(t) && len(field.Bounds) != 0 {
			t = ir.ElementType(t)
		}
		if t.Scalar == ir.Record {
			m.unicodeRecordAdapter(t.Record)
		}
	}
	l := m.recordLayouts[id]
	snapshot := 1
	ownership := m.recordOwnership(id)
	m.literals = append(m.literals, fmt.Sprintf("%s = private constant %%vba.ansi.record.adapter { ptr @vba.record.type%d, i64 %d, i64 %d, i32 %d, ptr @vba."+family+".record.check%d, ptr @vba."+family+".record.export%d, ptr @vba."+family+".record.import%d, ptr @vba."+family+".record.clear%d, ptr %s }", name, id, l.size, m.recordLayouts[id].alignment, snapshot, id, id, id, id, ownership))
	for _, mode := range []string{"check", "export", "import", "clear"} {
		m.recordHelpers = append(m.recordHelpers, m.unicodeRecordConversionFunction(id, mode))
	}
	return name
}

// Emit field operations rather than a runtime field program. Repeated inline
// elements use loops with constant counts/strides, so large bounds do not grow
// the module. Nested calls share helpers for each declared record type.
func (m *module) unicodeRecordConversionFunction(id ir.RecordID, mode string) string {
	const family = "unicode"
	clear, importing, check := mode == "clear", mode == "import", mode == "check"
	result, params := "i32", "ptr %out, ptr %in, i32 %codepage"
	if clear {
		result, params = "void", "ptr %out"
	} else if check {
		params = "ptr %out"
	}
	var out strings.Builder
	fmt.Fprintf(&out, "define internal %s @vba."+family+".record.%s%d(%s) {\nentry:\n", result, mode, id, params)
	l, native := m.recordLayouts[id], m.recordLayouts[id]
	out.WriteString(" br label %field0\n")
	fields := m.program.Records[id-1].Fields
	for block := range fields {
		i := block
		if clear {
			i = len(fields) - 1 - block
		}
		field := fields[i]
		fmt.Fprintf(&out, "field%d:\n", block)
		t, count, dynamic := field.Type, uint64(1), ir.Array(field.Type) && len(field.Bounds) == 0
		if ir.Array(t) && !dynamic {
			t = ir.ElementType(t)
			for _, b := range field.Bounds {
				count *= uint64(int64(b.Upper) - int64(b.Lower) + 1)
			}
		}
		leaf, parameter := "", uint32(0)
		switch {
		case dynamic:
			leaf, parameter = "array_unicode", uint32(m.variantTag(ir.ElementType(t)))
		case t.Scalar == ir.FixedString:
		case t.Scalar == ir.String:
			leaf = "string_unicode"
		case t.Scalar == ir.Variant:
			leaf = "variant"
			if len(field.Bounds) != 0 {
				parameter = 1
			}
		case ir.IsObject(t):
			leaf = "object"
		}
		managed := leaf != "" && leaf != "fixed" || t.Scalar == ir.Record
		// Only numeric source-array locks have reference evidence here.
		needsCheck := dynamic && ir.NumericArrayElement(ir.ElementType(t)) || t.Scalar == ir.Record && m.unicodeRecordPayloadChecks(t.Record)
		if clear && !managed || check && !needsCheck {
			if clear {
				// Unicode SDK cleanup detaches every field in reverse order,
				// including plain bytes, before a later Release can reenter.
				fmt.Fprintf(&out, " %%plain%d = getelementptr i8, ptr %%out, i64 %d\n call void @llvm.memset.p0.i64(ptr %%plain%d, i8 0, i64 %d, i1 false)\n", i, l.offsets[i], i, l.sizes[i])
			}
			fmt.Fprintf(&out, " br label %%field%d\n", block+1)
			continue
		}
		plain := leaf == "" && t.Scalar != ir.Record
		if plain {
			count = 1 // An entire plain inline array is one byte-copy operation.
		}
		ns, fs := native.sizes[i]/count, l.sizes[i]/count
		to, from, toStride, fromStride := l.offsets[i], native.offsets[i], fs, ns
		if importing {
			to, from, toStride, fromStride = from, to, ns, fs
		}
		if clear {
			to, toStride = l.offsets[i], fs
		} else if check {
			to, toStride = native.offsets[i], ns
		}
		index := "0"
		if count > 1 {
			fmt.Fprintf(&out, " br label %%loop%d\nloop%d:\n %%index%d = phi i64 [0, %%field%d], [%%next%d, %%advance%d]\n", i, i, i, block, i, i)
			index = fmt.Sprintf("%%index%d", i)
			if clear {
				// Foreign leaf-array cleanup runs in reverse element order.
				fmt.Fprintf(&out, " %%reverse%d = sub i64 %d, %%index%d\n", i, count-1, i)
				index = fmt.Sprintf("%%reverse%d", i)
			}
		}
		fmt.Fprintf(&out, " %%step.out%d = mul i64 %s, %d\n %%offset.out%d = add i64 %%step.out%d, %d\n %%out%d = getelementptr i8, ptr %%out, i64 %%offset.out%d\n", i, index, toStride, i, i, to, i, i)
		if !clear && !check {
			fmt.Fprintf(&out, " %%step.in%d = mul i64 %s, %d\n %%offset.in%d = add i64 %%step.in%d, %d\n %%in%d = getelementptr i8, ptr %%in, i64 %%offset.in%d\n", i, index, fromStride, i, i, from, i, i)
		}
		fallible := !clear && !plain
		switch {
		case check:
			if t.Scalar == ir.Record {
				fmt.Fprintf(&out, " %%status%d = call i32 @vba."+family+".record.check%d(ptr %%out%d)\n", i, t.Record, i)
			} else {
				symbol := "vbv_marshal_require_unlocked"
				m.intrinsics[symbol] = "declare i32 @" + symbol + "(ptr)"
				fmt.Fprintf(&out, " %%status%d = call i32 @%s(ptr %%out%d)\n", i, symbol, i)
			}
		case t.Scalar == ir.Record:
			if clear {
				fmt.Fprintf(&out, " call void @vba."+family+".record.clear%d(ptr %%out%d)\n", t.Record, i)
			} else {
				fmt.Fprintf(&out, " %%status%d = call i32 @vba."+family+".record.%s%d(ptr %%out%d, ptr %%in%d, i32 %%codepage)\n", i, mode, t.Record, i, i)
			}
		case plain:
			m.intrinsics["llvm.memcpy.p0.p0.i64"] = "declare void @llvm.memcpy.p0.p0.i64(ptr,ptr,i64,i1 immarg)"
			fmt.Fprintf(&out, " call void @llvm.memcpy.p0.p0.i64(ptr %%out%d, ptr %%in%d, i64 %d, i1 false)\n", i, i, ns)
		case clear:
			symbol := "vbv_ansi_record_" + strings.TrimSuffix(leaf, "_unicode") + "_clear"
			m.intrinsics[symbol] = "declare void @" + symbol + "(ptr)"
			fmt.Fprintf(&out, " call void @%s(ptr %%out%d)\n", symbol, i)
		default:
			symbol, direction := "vbv_ansi_record_"+leaf, 0
			if importing {
				direction = 1
			}
			m.intrinsics[symbol] = "declare i32 @" + symbol + "(ptr,ptr,i32,i32,i32)"
			fmt.Fprintf(&out, " %%status%d = call i32 @%s(ptr %%out%d, ptr %%in%d, i32 %%codepage, i32 %d, i32 %d)\n", i, symbol, i, i, direction, parameter)
		}
		next := fmt.Sprintf("field%d", block+1)
		if count > 1 {
			next = fmt.Sprintf("advance%d", i)
		}
		if fallible {
			fmt.Fprintf(&out, " %%failed%d = icmp ne i32 %%status%d, 0\n br i1 %%failed%d, label %%failure%d, label %%%s\nfailure%d:\n ret i32 %%status%d\n", i, i, i, i, next, i, i)
		} else {
			fmt.Fprintf(&out, " br label %%%s\n", next)
		}
		if count > 1 {
			fmt.Fprintf(&out, "advance%d:\n %%next%d = add i64 %%index%d, 1\n %%done%d = icmp eq i64 %%next%d, %d\n br i1 %%done%d, label %%field%d, label %%loop%d\n", i, i, i, i, i, count, i, block+1, i)
		}
	}
	fmt.Fprintf(&out, "field%d:\n", len(fields))
	if clear {
		m.intrinsics["llvm.memset.p0.i64"] = "declare void @llvm.memset.p0.i64(ptr,i8,i64,i1 immarg)"
		fmt.Fprintf(&out, " call void @llvm.memset.p0.i64(ptr %%out, i8 0, i64 %d, i1 false)\n ret void\n}\n", l.size)
	} else {
		out.WriteString(" ret i32 0\n}\n")
	}
	return out.String()
}

func (m *module) unicodeRecordPayloadChecks(id ir.RecordID) bool {
	for _, f := range m.program.Records[id-1].Fields {
		t := f.Type
		if ir.Array(t) {
			if len(f.Bounds) == 0 {
				if ir.NumericArrayElement(ir.ElementType(t)) {
					return true
				}
				continue
			}
			t = ir.ElementType(t)
		}
		if t.Scalar == ir.Record && m.unicodeRecordPayloadChecks(t.Record) {
			return true
		}
	}
	return false
}
