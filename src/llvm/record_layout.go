package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

// Fixed character buffers have byte alignment, including inside arrays. Other
// fields follow the target's pointer width and scalar alignment, capped at eight
// bytes on 64-bit targets and four on 32-bit ones (see recordWideAlignment). Bounds belong to metadata, never to the record payload.
type recordLayout struct {
	size, alignment uint64
	offsets, sizes  []uint64
}

func nativeRecordLayout(records []ir.RecordDefinition, id ir.RecordID) recordLayout {
	return (target{pointerBits: 64}).recordLayout(records, id, make(map[ir.RecordID]recordLayout))
}

func (target target) recordLayout(records []ir.RecordDefinition, id ir.RecordID, cache map[ir.RecordID]recordLayout) recordLayout {
	if l, ok := cache[id]; ok {
		return l
	}
	l := target.recordFieldsLayout(records, records[id-1].Fields, cache)
	cache[id] = l
	return l
}

// Classes and UDTs share field storage. Nested record IDs always belong to
// records, even when the containing fields belong to a class.
func (target target) recordFieldsLayout(records []ir.RecordDefinition, fields []ir.RecordField, cache map[ir.RecordID]recordLayout) recordLayout {
	l := recordLayout{alignment: 1}
	for _, f := range fields {
		n, a := target.recordFieldLayout(records, f, cache)
		l.size = (l.size + a - 1) / a * a
		l.offsets = append(l.offsets, l.size)
		l.sizes = append(l.sizes, n)
		if n > 2147483647 || l.size > 2147483647-n {
			l.size = 1 << 63
			return l
		}
		l.size += n
		l.alignment = max(l.alignment, a)
	}
	l.size = (l.size + l.alignment - 1) / l.alignment * l.alignment
	return l
}

func (target target) recordFieldLayout(records []ir.RecordDefinition, f ir.RecordField, cache map[ir.RecordID]recordLayout) (uint64, uint64) {
	t := f.Type
	if ir.Array(t) && len(f.Bounds) == 0 {
		return target.pointerBytes(), target.pointerBytes()
	}
	if ir.Array(t) {
		t = ir.ElementType(t)
	}
	var n, a uint64
	switch t.Scalar {
	case ir.String:
		n, a = target.pointerBytes(), target.pointerBytes()
	case ir.FixedString:
		n, a = uint64(t.StringLength)*2, 1
	case ir.Record:
		l := target.recordLayout(records, t.Record, cache)
		n, a = l.size, l.alignment
	case ir.Variant:
		n, a = target.variantBytes(), target.recordWideAlignment()
	case ir.Byte:
		n, a = 1, 1
	case ir.Integer, ir.Boolean:
		n, a = 2, 2
	case ir.Long, ir.Single:
		n, a = 4, 4
	case ir.Object, ir.ObjectDeclaredAs, ir.ObjectViewOf, ir.ObjectInstanceOf, ir.LongPtr:
		n, a = target.pointerBytes(), target.pointerBytes()
	default:
		n, a = 8, target.recordWideAlignment()
	}
	for _, b := range f.Bounds {
		count := uint64(int64(b.Upper) - int64(b.Lower) + 1)
		if n > 2147483647/count {
			return 1 << 63, a
		}
		n *= count
	}
	return n, a
}

func nativeRecordStorageType(l recordLayout) string {
	// The zero-sized member supplies the record's alignment without adding
	// bytes. Explicit byte storage preserves odd character offsets and padding.
	return fmt.Sprintf("{ [0 x i%d], [%d x i8] }", l.alignment*8, l.size)
}
