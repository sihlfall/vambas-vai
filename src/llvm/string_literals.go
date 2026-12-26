package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Literal contents always live in static UTF-16 data, including single units
// and the empty literal. A null literal alone has a null contents pointer.
func (m *module) literalContents(units []uint16) string {
	m.strings = true
	name := fmt.Sprintf("@vba.literal.%d", len(m.literals))
	values := make([]string, 0, len(units)+1)
	for _, unit := range units {
		values = append(values, fmt.Sprintf("i16 %d", unit))
	}
	values = append(values, "i16 0")
	m.literals = append(m.literals, fmt.Sprintf("%s = private unnamed_addr constant [%d x i16] [%s], align 2", name, len(values), strings.Join(values, ", ")))
	return fmt.Sprintf("{ i32 %d, ptr %s }", len(units), name)
}

func (f *function) literalConvert(in ir.Instruction, source operand) {
	if in.Type.Scalar == ir.FixedString {
		f.fixedStringConvert(in, source)
		return
	}
	// Literal definitions are the only producers of this type. In particular,
	// vbNullString remains distinguishable from an ordinary empty literal.
	if source.text == "zeroinitializer" {
		if in.Type.Scalar == ir.String {
			f.line("store %%vba.string %s, ptr %%call%d, align 1", nullString, in.ID)
		} else {
			f.line("store %%vba.variant zeroinitializer, ptr %%call%d, align 1", in.ID)
			f.line("store i16 8, ptr %%call%d, align 1", in.ID)
		}
		f.line("%s = add i32 0, 0", valueName(in.ID))
	} else if in.Type.Scalar == ir.String {
		f.line("%s = call i32 @vba.str.from.literal(ptr %%call%d, %%vba.string.view %s)", valueName(in.ID), in.ID, source.text)
	} else {
		f.module.intrinsics["vbv_variant_copy_from_string_view"] = "declare i32 @vbv_variant_copy_from_string_view(ptr,ptr)"
		f.line("%s = call i32 @vbv_variant_copy_from_string_view(ptr %%call%d, ptr %s)", valueName(in.ID), in.ID, f.memory[in.Args[0]])
	}
	f.pending(in)
}
