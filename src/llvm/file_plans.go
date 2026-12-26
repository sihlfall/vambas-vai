package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

const (
	filePlanScalar = iota + 1
	filePlanString
	filePlanFixedString
	filePlanVariant
	filePlanArray
	filePlanRepeat
	filePlanEnd
)

type filePlanEntry struct {
	offset, count, stride uint64
	kind, tag, end        uint32
	element, operations   string
}

// Only dynamic array storage introduces another plan. Static nested records
// contribute their leaf offsets directly, in wire order, to the current table.
func (m *module) filePlan(t ir.Type) string {
	key := fmt.Sprintf("scalar%d.width%d", t.Scalar, t.StringLength)
	if t.Scalar == ir.Record {
		key = fmt.Sprintf("record%d", t.Record)
	}
	name := "@vba.file.plan." + key
	if m.filePlans == nil {
		m.filePlans = make(map[string]bool)
	}
	if m.filePlans[key] {
		return name
	}
	m.filePlans[key] = true
	var entries []filePlanEntry
	var add func(ir.Type, uint64, uint64)
	add = func(t ir.Type, offset, count uint64) {
		stride := uint64(m.nativeArrayElementSize(t))
		if t.Scalar == ir.Record {
			begin := -1
			if count > 1 {
				begin = len(entries)
				entries = append(entries, filePlanEntry{offset: offset, count: count, stride: stride, kind: filePlanRepeat})
				offset = 0
			}
			layout := m.recordLayouts[t.Record]
			for i, field := range m.program.Records[t.Record-1].Fields {
				at := offset + layout.offsets[i]
				if !ir.Array(field.Type) {
					add(field.Type, at, 1)
				} else if len(field.Bounds) != 0 {
					n := uint64(1)
					for _, b := range field.Bounds {
						n *= uint64(int64(b.Upper) - int64(b.Lower) + 1)
					}
					add(ir.ElementType(field.Type), at, n)
				} else {
					entries = append(entries, filePlanEntry{
						offset: at, count: 1, kind: filePlanArray,
						element:    m.filePlan(ir.ElementType(field.Type)),
						operations: m.arrayOperations(field.Type),
					})
				}
			}
			if begin >= 0 {
				// Packed numeric records have the same native and wire geometry.
				// Transfer the entire fixed array once, then validate/normalize
				// its scalar cells using the flat body entries.
				at, packed := uint64(0), true
				for _, e := range entries[begin+1:] {
					if e.kind != filePlanScalar || e.offset != at {
						packed = false
						break
					}
					at += e.count * e.stride
				}
				if packed && at == stride {
					entries[begin].tag = 1
				}
				entries[begin].end = uint32(len(entries))
				entries = append(entries, filePlanEntry{kind: filePlanEnd})
			}
			return
		}
		e := filePlanEntry{offset: offset, count: count, stride: stride, kind: filePlanScalar, tag: uint32(m.variantTag(t))}
		switch t.Scalar {
		case ir.String:
			e.kind = filePlanString
		case ir.FixedString:
			e.kind, e.count, e.stride = filePlanFixedString, count*uint64(t.StringLength), 2
		case ir.Variant:
			e.kind = filePlanVariant
		}
		entries = append(entries, e)
	}
	add(t, 0, 1)
	var values []string
	for _, e := range entries {
		element, operations := e.element, e.operations
		if element == "" {
			element = "null"
		}
		if operations == "" {
			operations = "null"
		}
		values = append(values, fmt.Sprintf("%%vba.file.plan.entry { i64 %d, i64 %d, i64 %d, i32 %d, i32 %d, i32 %d, i32 0, ptr %s, ptr %s }", e.offset, e.count, e.stride, e.kind, e.tag, e.end, element, operations))
	}
	m.literals = append(m.literals,
		fmt.Sprintf("%s.entries = private constant [%d x %%vba.file.plan.entry] [%s]", name, len(entries), strings.Join(values, ", ")),
		fmt.Sprintf("%s = private constant %%vba.file.plan { i64 %d, i32 %d, i32 0, ptr %s.entries }", name, m.nativeArrayElementSize(t), len(entries), name))
	return name
}
