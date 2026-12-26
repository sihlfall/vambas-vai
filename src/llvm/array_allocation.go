package llvm

import (
	"fmt"
	"runtime"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

func (m *module) arrayAllocationValues(t ir.Type, rank int, bounds, descriptor, count, bytes, allocationError string) []string {
	integer := m.target.sizeType()
	tag, features, prefix, iid := m.arrayStorageTag(t), 0x80, 8, "null"
	switch tag {
	case 36:
		features, prefix = 0x20, 0
		if m.target.windows() || m.target.triple == "" && runtime.GOOS == "windows" {
			features = 0
		}
	case 9:
		features, prefix = 0x440, 16
		iid = m.objectArrayIIDPointer(t)
	case 8:
		if ir.ElementType(t).Scalar == ir.FixedString {
			features, prefix = 0, 0
		} else {
			features |= 0x100
		}
	case 12:
		features |= 0x800
	}
	header := 24
	if m.target.pointerBits == 32 {
		header = 16
	}
	return []string{
		"ptr " + bounds, "ptr " + descriptor, "ptr " + iid,
		integer + " " + count, integer + " " + bytes,
		fmt.Sprintf("%s %d", integer, prefix+header+rank*8), fmt.Sprintf("%s %d", integer, rank*8),
		fmt.Sprintf("i32 %d", m.nativeArrayElementSize(ir.ElementType(t))),
		fmt.Sprintf("i16 %d", tag), fmt.Sprintf("i16 %d", features),
		fmt.Sprintf("i32 %d", prefix), "i32 " + allocationError,
	}
}

func (m *module) constantArrayAllocation(t ir.Type, bounds []int64) (string, string) {
	var cells []string
	count, maximum := uint64(1), ^uint64(0)
	if m.target.pointerBits == 32 {
		maximum = 0xffffffff
	}
	allocationError := "0"
	for i := 0; i < len(bounds); i += 2 {
		n := bounds[i+1] - bounds[i] + 1
		if n <= 0 || n > 0xffffffff {
			return "null", "9"
		}
		cells = append(cells, fmt.Sprintf("%%vba.array.bound { i32 %d, i32 %d }", n, bounds[i]))
		if count > maximum/uint64(n) {
			allocationError, count = "7", 0
		} else {
			count *= uint64(n)
		}
	}
	size := uint64(m.nativeArrayElementSize(ir.ElementType(t)))
	if count > maximum/size {
		allocationError = "7"
	}
	bytes := count * size
	if allocationError != "0" {
		count, bytes = 0, 0
	}
	reversed := make([]string, len(cells))
	for i, cell := range cells {
		reversed[len(cells)-1-i] = cell
	}
	source, descriptor := strings.Join(cells, ", "), strings.Join(reversed, ", ")
	values := m.arrayAllocationValues(t, len(cells), "BOUNDS", "DESCRIPTOR", fmt.Sprint(count), fmt.Sprint(bytes), allocationError)
	key := source + ";" + strings.Join(values, ", ")
	if m.arrayAllocations == nil {
		m.arrayAllocations = make(map[string]string)
	}
	if name, ok := m.arrayAllocations[key]; ok {
		return name, "0"
	}
	name := fmt.Sprintf("@vba.array.shape.%d", len(m.arrayAllocations))
	m.arrayAllocations[key] = name
	values[0], values[1] = "ptr "+name+".bounds", "ptr "+name+".descriptor"
	if source == descriptor {
		values[1] = values[0]
	} else {
		m.literals = append(m.literals, fmt.Sprintf("%s.descriptor = private constant [%d x %%vba.array.bound] [%s]", name, len(cells), descriptor))
	}
	m.literals = append(m.literals,
		fmt.Sprintf("%s.bounds = private constant [%d x %%vba.array.bound] [%s]", name, len(cells), source),
		fmt.Sprintf("%s = private constant %%vba.array.allocation { %s }", name, strings.Join(values, ", ")))
	return name, "0"
}

func (f *function) dynamicArrayAllocation(in ir.Instruction, t ir.Type, counts []string) string {
	integer := f.module.target.sizeType()
	name := "llvm.umul.with.overflow." + integer
	f.module.intrinsics[name] = fmt.Sprintf("declare { %s, i1 } @%s(%s,%s)", integer, name, integer, integer)
	count, overflow := "1", "false"
	for i, cell := range counts {
		value := cell
		if integer != "i32" {
			value = fmt.Sprintf("%%allocation.count%d.%d", in.ID, i)
			f.line("%s = zext i32 %s to %s", value, cell, integer)
		}
		f.line("%%allocation.product%d.%d = call { %s, i1 } @%s(%s %s, %s %s)", in.ID, i, integer, name, integer, count, integer, value)
		count = fmt.Sprintf("%%allocation.total%d.%d", in.ID, i)
		f.line("%s = extractvalue { %s, i1 } %%allocation.product%d.%d, 0", count, integer, in.ID, i)
		f.line("%%allocation.bad%d.%d = extractvalue { %s, i1 } %%allocation.product%d.%d, 1", in.ID, i, integer, in.ID, i)
		f.line("%%allocation.overflow%d.%d = or i1 %s, %%allocation.bad%d.%d", in.ID, i, overflow, in.ID, i)
		overflow = fmt.Sprintf("%%allocation.overflow%d.%d", in.ID, i)
	}
	f.line("%%allocation.payload%d = call { %s, i1 } @%s(%s %s, %s %d)", in.ID, integer, name, integer, count, integer, f.module.nativeArrayElementSize(ir.ElementType(t)))
	f.line("%%allocation.bytes%d = extractvalue { %s, i1 } %%allocation.payload%d, 0", in.ID, integer, in.ID)
	f.line("%%allocation.payload.bad%d = extractvalue { %s, i1 } %%allocation.payload%d, 1", in.ID, integer, in.ID)
	f.line("%%allocation.failed%d = or i1 %s, %%allocation.payload.bad%d", in.ID, overflow, in.ID)
	f.line("%%allocation.error%d = select i1 %%allocation.failed%d, i32 7, i32 0", in.ID, in.ID)
	values := f.module.arrayAllocationValues(t, len(counts), fmt.Sprintf("%%array.bounds%d.0", in.ID), fmt.Sprintf("%%array.bounds%d.1", in.ID), count, fmt.Sprintf("%%allocation.bytes%d", in.ID), fmt.Sprintf("%%allocation.error%d", in.ID))
	aggregate := "zeroinitializer"
	for i, value := range values {
		next := fmt.Sprintf("%%allocation.value%d.%d", in.ID, i)
		f.line("%s = insertvalue %%vba.array.allocation %s, %s, %d", next, aggregate, value, i)
		aggregate = next
	}
	f.line("store %%vba.array.allocation %s, ptr %%array.shape%d", aggregate, in.ID)
	return fmt.Sprintf("%%array.shape%d", in.ID)
}

func (m *module) objectArrayIIDPointer(t ir.Type) string {
	iid := ""
	if t.Class != 0 {
		iid = fmt.Sprintf("@vba.class.iid%d", t.Class)
	} else {
		iid = fmt.Sprintf("@vba.array.builtin.iid%d", t.Builtin)
		if m.arrayAllocationIIDs == nil {
			m.arrayAllocationIIDs = make(map[uint8]bool)
		}
		if !m.arrayAllocationIIDs[t.Builtin] {
			m.arrayAllocationIIDs[t.Builtin] = true
			// ElementType intentionally erases Object nominal constraints.
			value := m.objectArrayIID(t)
			var escaped string
			for _, b := range value {
				escaped += fmt.Sprintf("\\%02X", b)
			}
			m.literals = append(m.literals, fmt.Sprintf("%s = private constant [16 x i8] c\"%s\"", iid, escaped))
		}
	}
	return iid
}
