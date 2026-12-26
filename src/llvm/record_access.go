package llvm

import (
	"encoding/binary"
	"fmt"
	"runtime"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Len counts nominal field sizes, excluding padding and counting fixed String
// code units rather than UTF-16 bytes. Dynamic owners contribute descriptor
// sizes regardless of their contents. Memoize shared nested record shapes.
func (m *module) recordNominalSize(id ir.RecordID) uint64 {
	if n, ok := m.recordNominalSizes[id]; ok {
		return n
	}
	if m.recordNominalSizes == nil {
		m.recordNominalSizes = make(map[ir.RecordID]uint64)
	}
	var size uint64
	for _, field := range m.program.Records[id-1].Fields {
		t := field.Type
		if ir.Array(t) && len(field.Bounds) == 0 {
			size += m.target.pointerBytes()
			continue
		}
		if ir.Array(t) {
			t = ir.ElementType(t)
		}
		var n uint64
		switch {
		case t.Scalar == ir.Record:
			n = m.recordNominalSize(t.Record)
		case t.Scalar == ir.FixedString:
			n = uint64(t.StringLength)
		default:
			n, _ = m.target.recordFieldLayout(m.program.Records, ir.RecordField{Type: t}, m.recordLayouts)
		}
		for _, bound := range field.Bounds {
			n *= uint64(int64(bound.Upper) - int64(bound.Lower) + 1)
		}
		size += n
	}
	m.recordNominalSizes[id] = size
	return size
}

// A field reference already contains a checked nominal record and field index.
// Only the storage address varies at execution time. Proxies and descriptors
// remain activation-local so their mutable state never lives in the template.
func (f *function) recordFieldReference(in ir.Instruction, receiver operand) string {
	base := receiver.text
	if receiver.typ.Form == ir.Value {
		base = f.memory[in.Args[0]]
	}
	id := receiver.typ.Record
	field := f.module.program.Records[id-1].Fields[in.Field]
	cell := fmt.Sprintf("%%field.data%d", in.ID)
	f.line("%s = getelementptr i8, ptr %s, i64 %d", cell, base, f.module.recordLayouts[id].offsets[in.Field])
	if len(field.Bounds) == 0 || !f.arrayDescriptors[in.ID] {
		return cell
	}
	template, size, prefix, dataOffset := f.module.recordArrayTemplate(id, in.Field)
	return f.inlineFieldArrayReference(in.ID, cell, template, size, prefix, dataOffset)
}

func (f *function) classFieldReference(in ir.Instruction, receiver operand) string {
	f.line("%%class.fields%d = getelementptr %%vba.class%d, ptr %s, i32 0, i32 %d", in.ID, in.Class, receiver.text, f.module.target.classFieldsIndex())
	cell := fmt.Sprintf("%%field.data%d", in.ID)
	f.line("%s = getelementptr i8, ptr %%class.fields%d, i64 %d", cell, in.ID, f.module.classLayouts[in.Class].offsets[in.Field])
	field := f.module.program.Classes[in.Class-1].Fields[in.Field]
	if len(field.Bounds) == 0 || !f.arrayDescriptors[in.ID] {
		return cell
	}
	template, size, prefix, dataOffset := f.module.classArrayTemplate(in.Class, in.Field)
	return f.inlineFieldArrayReference(in.ID, cell, template, size, prefix, dataOffset)
}

func (f *function) inlineFieldArrayReference(id ir.ValueID, cell, template string, size, prefix, dataOffset int) string {
	f.module.intrinsics["llvm.memcpy.p0.p0.i64"] = "declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1 immarg)"
	f.line("call void @llvm.memcpy.p0.p0.i64(ptr %%field.view%d, ptr %s, i64 %d, i1 false)", id, template, size)
	f.line("%%field.descriptor%d = getelementptr i8, ptr %%field.view%d, i64 %d", id, id, prefix)
	f.line("%%field.data.slot%d = getelementptr i8, ptr %%field.descriptor%d, i64 %d", id, id, dataOffset)
	f.line("store ptr %s, ptr %%field.data.slot%d, align 1", cell, id)
	f.line("store ptr %%field.descriptor%d, ptr %%field.array%d, align 1", id, id)
	return fmt.Sprintf("%%field.array%d", id)
}

// Match the native SAFEARRAY view ABI in records.c. The supported x86 targets
// are little-endian; data and locks start zero, bounds are in descriptor order.
func (m *module) recordArrayTemplate(id ir.RecordID, index uint32) (name string, size, prefix, dataOffset int) {
	return m.inlineArrayTemplate(fmt.Sprintf("@vba.record.array.view%d.%d", id, index), m.program.Records[id-1].Fields[index])
}

func (m *module) classArrayTemplate(id ir.ClassID, index uint32) (string, int, int, int) {
	return m.inlineArrayTemplate(fmt.Sprintf("@vba.class.array.view%d.%d", id, index), m.program.Classes[id-1].Fields[index])
}

func (m *module) inlineArrayTemplate(name string, field ir.RecordField) (_ string, size, prefix, dataOffset int) {
	if m.recordArrayViews[name] {
		size, prefix, dataOffset = m.inlineArrayGeometry(field)
		return name, size, prefix, dataOffset
	}
	if m.recordArrayViews == nil {
		m.recordArrayViews = make(map[string]bool)
	}
	m.recordArrayViews[name] = true
	// Match the reference hosts even when descriptor storage is on the stack.
	bytes, prefix, dataOffset := m.inlineArrayDescriptor(field, 0x2|0x4|0x10) // STATIC | EMBEDDED | FIXED.
	m.literals = append(m.literals, fmt.Sprintf("%s = private constant [%d x i8] c\"%s\", align 8", name, len(bytes), escapeBytes(bytes)))
	return name, len(bytes), prefix, dataOffset
}

// inlineArrayGeometry gives the size of a prefixed descriptor for a fixed
// array, the descriptor's offset in it, and pvData's offset in the descriptor.
func (m *module) inlineArrayGeometry(field ir.RecordField) (size, prefix, dataOffset int) {
	prefix = 24
	if m.variantTag(ir.ElementType(field.Type)) == 36 {
		prefix = 0
	}
	dataOffset, boundsOffset := m.target.arrayDataOffset(), 24
	if m.target.pointerBits == 32 {
		boundsOffset = 16
	}
	return 24 + boundsOffset + len(field.Bounds)*8, prefix, dataOffset
}

// inlineArrayDescriptor builds a prefixed fixed-array descriptor with zero data
// pointer and locks. storage selects the borrowed-storage feature flags.
func (m *module) inlineArrayDescriptor(field ir.RecordField, storage uint16) (bytes []byte, prefix, dataOffset int) {
	element := ir.ElementType(field.Type)
	tag := m.variantTag(element)
	size, prefix, dataOffset := m.inlineArrayGeometry(field)
	boundsOffset := 24
	if m.target.pointerBits == 32 {
		boundsOffset = 16
	}
	bytes = make([]byte, size)
	features := storage
	if tag != 36 {
		features |= 0x80 // VARTYPE.
		binary.LittleEndian.PutUint32(bytes[20:], uint32(tag))
	} else if !m.target.windows() && !(m.target.triple == "" && runtime.GOOS == "windows") {
		features |= 0x20 // Native Windows record views have features zero for type.
	}
	switch tag {
	case 9: // DISPATCH; IID belongs immediately before the descriptor.
		features = (features &^ 0x80) | 0x40 | 0x400
		iid := m.objectArrayIID(element)
		copy(bytes[prefix-16:], iid[:])
	case 8:
		if element.StringLength == 0 {
			features |= 0x100 // BSTR; fixed Strings are inline units.
		}
	case 12:
		features |= 0x800 // VARIANT.
	}
	width, _ := m.target.recordFieldLayout(m.program.Records, ir.RecordField{Type: element}, m.recordLayouts)
	binary.LittleEndian.PutUint16(bytes[prefix:], uint16(len(field.Bounds)))
	binary.LittleEndian.PutUint16(bytes[prefix+2:], features)
	binary.LittleEndian.PutUint32(bytes[prefix+4:], uint32(width))
	for i, bound := range field.Bounds {
		offset := prefix + boundsOffset + (len(field.Bounds)-i-1)*8
		binary.LittleEndian.PutUint32(bytes[offset:], uint32(int64(bound.Upper)-int64(bound.Lower)+1))
		binary.LittleEndian.PutUint32(bytes[offset+4:], uint32(bound.Lower))
	}
	return bytes, prefix, dataOffset
}

func escapeBytes(bytes []byte) string {
	var escaped strings.Builder
	for _, b := range bytes {
		fmt.Fprintf(&escaped, "\\%02X", b)
	}
	return escaped.String()
}

func (m *module) objectArrayIID(t ir.Type) [16]byte {
	if t.Class != 0 {
		return m.classIID(m.program.Classes[t.Class-1])
	}
	// Stable native builtin identities, shared with array_type_info.c.
	if t.Builtin == 0 {
		return [16]byte{0, 4, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46}
	}
	return [16]byte{0x91, 0x41, 0x89, 0x34, 0x8d, 0x8b, 0x44, 0x4b, 0xa8, 0xce, 0x16, 0x28, 0x78, 0x22, 0x41, byte(t.Builtin)}
}

// arrayDataOffset is the byte offset of pvData in a SAFEARRAY descriptor. Byte
// addressing keeps descriptor reads independent of the %vba.array type, which
// is defined only for modules that need the array helpers.
func (t target) arrayDataOffset() int {
	if t.pointerBits == 32 {
		return 12
	}
	return 16
}
