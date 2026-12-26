package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

// Fixed owning storage lends a pointer slot for this argument. Its descriptor
// stays shared; replacing the slot affects the bound reference, not the owner.
// Inline projections already have an argument slot. Forwarded parameters and
// dynamic arrays pass their existing slot through both native and Declare calls.
func (f *function) prepareArrayArgument(in ir.Instruction, index int, argument operand) string {
	array := f.arrayReferences[in.Args[index]]
	if len(array.Bounds) == 0 || array.Inline {
		return argument.text
	}
	f.line("%%array.descriptor%d.%d = load ptr, ptr %s, align 1", in.ID, index, argument.text)
	cell := fmt.Sprintf("%%array.argument%d.%d", in.ID, index)
	f.line("store ptr %%array.descriptor%d.%d, ptr %s, align 1", in.ID, index, cell)
	return cell
}
