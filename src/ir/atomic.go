package ir

// AtomicAlignment is the natural storage alignment for the flag types supported
// by the vambas-atomic declaration annotation. Zero means unsupported.
func AtomicAlignment(t Type) int {
	if t != (Type{Scalar: t.Scalar}) {
		return 0
	}
	switch t.Scalar {
	case Byte:
		return 1
	case Boolean, Integer:
		return 2
	case Long:
		return 4
	}
	return 0
}

// AtomicSlot follows project-storage aliases; activation and ByRef slots cannot
// carry this annotation. Rejecting their address prevents non-atomic aliases.
func AtomicSlot(program *Program, p *Procedure, id SlotID) bool {
	if id == 0 || int(id) > len(p.Slots) {
		return false
	}
	s := p.Slots[id-1]
	return s.Kind == GlobalAlias && s.Global != 0 && int(s.Global) <= len(program.Globals) && program.Globals[s.Global-1].Atomic
}
