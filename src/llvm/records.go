package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// UDT offsets follow the selected native target layout at the backend boundary.
// Class payloads use the same storage and lifecycle metadata as native UDTs.
func (m *module) recordMetadata(records []ir.RecordDefinition) string {
	shapes := m.shapeMetadata(records, "record", true)
	if m.notebookCell() {
		return shapes
	}
	return shapes + m.recordExports(records)
}

func (m *module) shapeMetadata(records []ir.RecordDefinition, prefix string, declarations bool) string {
	if len(records) == 0 {
		return ""
	}
	var out strings.Builder
	layout := func(id ir.RecordID) recordLayout {
		if prefix == "class.fields" {
			return m.classLayouts[ir.ClassID(id)]
		}
		return m.recordLayouts[id]
	}
	if declarations {
		out.WriteString("%vba.record.field = type { i32, i32, i64, i64, ptr, i32, ptr }\n%vba.record.type = type { i64, i32, i32, ptr }\n")
	}
	for _, r := range records {
		fmt.Fprintf(&out, "%%vba.%s%d = type %s\n", prefix, r.ID, nativeRecordStorageType(layout(r.ID)))
	}
	size := func(t string) string {
		return fmt.Sprintf("ptrtoint (ptr getelementptr (%s, ptr null, i32 1) to i64)", t)
	}
	for _, r := range records {
		l := layout(r.ID)
		var fields []string
		for i, f := range r.Fields {
			kind, tag, nested, bounds := 0, 0, "null", "null"
			switch {
			case ir.IsObject(f.Type):
				kind = 5
			case f.Type.Scalar == ir.Record:
				kind = 4
				nested = fmt.Sprintf("@vba.record.type%d", f.Type.Record)
			case f.Type.Scalar == ir.FixedString:
				kind, tag = 8, 8
			case f.Type.Scalar == ir.String:
				kind, tag = 7, 8
			case f.Type.Scalar == ir.Variant:
				kind, tag = 2, 12
			case ir.Array(f.Type):
				kind, tag = 3, m.variantTag(ir.ElementType(f.Type))
				if f.Type.Scalar == ir.ArrayRecord {
					nested = fmt.Sprintf("@vba.record.type%d", f.Type.Record)
				}
				if f.Type.Scalar == ir.ArrayObject {
					nested = objectArrayPointer(f.Type)
				}
			default:
				tag = m.variantTag(f.Type)
			}
			if len(f.Bounds) > 0 {
				kind = 9
				bounds = fmt.Sprintf("@vba.%s.bounds%d.%d", prefix, r.ID, i)
				var values []string
				for _, b := range f.Bounds {
					values = append(values, fmt.Sprintf("i32 %d", b.Lower), fmt.Sprintf("i32 %d", b.Upper))
				}
				fmt.Fprintf(&out, "%s = private constant [%d x i32] [%s]\n", bounds, len(values), strings.Join(values, ", "))
			}
			offset := fmt.Sprint(l.offsets[i])
			fieldSize := fmt.Sprint(l.sizes[i])
			rank := uint32(len(f.Bounds))
			if kind == 8 {
				rank = f.Type.StringLength
			}
			if (kind == 3 || kind == 9) && f.Type.StringLength != 0 {
				tag |= int(f.Type.StringLength) << 16
			}
			fields = append(fields, fmt.Sprintf("%%vba.record.field { i32 %d, i32 %d, i64 %s, i64 %s, ptr %s, i32 %d, ptr %s }", kind, tag, offset, fieldSize, nested, rank, bounds))
		}
		fmt.Fprintf(&out, "@vba.%s.fields%d = private constant [%d x %%vba.record.field] [%s]\n", prefix, r.ID, len(fields), strings.Join(fields, ", "))
		flags := 0
		if r.PlainData {
			flags = 1
		}
		fmt.Fprintf(&out, "@vba.%s.type%d = private constant %%vba.record.type { i64 %s, i32 %d, i32 %d, ptr @vba.%s.fields%d }\n", prefix, r.ID, size(fmt.Sprintf("%%vba.%s%d", prefix, r.ID)), len(fields), flags, prefix, r.ID)
	}
	return out.String()
}
