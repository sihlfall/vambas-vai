package ir

// ArrayReference describes language storage, independently of its lifetime.
// Bounds are declaration constants; nil means the live descriptor supplies the
// shape. Inline storage supplies the data address directly; otherwise the
// reference addresses a descriptor slot. Element layout always comes from Type.
type ArrayReference struct {
	Type   Type
	Bounds []ArrayBound
	Inline bool
}

// SlotArrayBounds resolves activation-local storage and project aliases alike.
func SlotArrayBounds(program *Program, slot Slot) []ArrayBound {
	if slot.Kind == GlobalAlias {
		if slot.Global != 0 && int(slot.Global) <= len(program.Globals) {
			return program.Globals[slot.Global-1].Bounds
		}
		return nil
	}
	return slot.Bounds
}

// DescribeArrayReference is shared by lowering, verification and backends.
// It reads semantic declarations, never source syntax or allocation code.
func DescribeArrayReference(program *Program, p *Procedure, in Instruction, receiver Type) (ArrayReference, bool) {
	var t Type
	var bounds []ArrayBound
	inline := false
	switch in.Op {
	case OpAddress:
		if in.Slot == 0 || int(in.Slot) > len(p.Slots) {
			return ArrayReference{}, false
		}
		slot := p.Slots[in.Slot-1]
		t, bounds = slot.Type, SlotArrayBounds(program, slot)
	case OpFieldRef:
		if receiver.Record == 0 || int(receiver.Record) > len(program.Records) || int(in.Field) >= len(program.Records[receiver.Record-1].Fields) {
			return ArrayReference{}, false
		}
		field := program.Records[receiver.Record-1].Fields[in.Field]
		t, bounds = field.Type, field.Bounds
		inline = len(bounds) != 0
	case OpClassFieldRef:
		if in.Class == 0 || int(in.Class) > len(program.Classes) || int(in.Field) >= len(program.Classes[in.Class-1].Fields) {
			return ArrayReference{}, false
		}
		field := program.Classes[in.Class-1].Fields[in.Field]
		t, bounds = field.Type, field.Bounds
		inline = len(bounds) != 0
	default:
		return ArrayReference{}, false
	}
	if !Array(t) {
		return ArrayReference{}, false
	}
	return ArrayReference{Type: t, Bounds: bounds, Inline: inline}, true
}

// Declared local geometry is usable only after successful entry initialization.
// Verify the declaration against that initialization instead of inferring shape
// from allocation instructions in consumers of array references.
func verifyLocalArrayInitialization(p *Procedure, report func(Source, string, ...any)) {
	pending := make(map[SlotID][]ArrayBound)
	for _, slot := range p.Slots {
		if len(slot.Bounds) != 0 {
			pending[slot.ID] = slot.Bounds
		}
	}
	if len(pending) == 0 {
		return
	}
	if len(p.Statements) != 0 && p.Statements[0] != nil {
		s := p.Statements[0]
		refs := make(map[ValueID]SlotID)
		constants := make(map[ValueID]int64)
		if s.ErrorMode == 0 {
			for i, in := range s.Instructions {
				switch in.Op {
				case OpAddress:
					refs[in.ID] = in.Slot
				case OpConstant:
					constants[in.ID] = in.Integer
				case OpArrayResize:
					if len(in.Args) < 3 {
						continue
					}
					id := refs[in.Args[0]]
					bounds := pending[id]
					flags, constant := constants[in.Args[2]]
					valid := len(bounds) != 0 && len(in.Args) == 3+2*len(bounds) && constant && flags == 2
					if valid {
						for dimension, bound := range bounds {
							lower, lc := constants[in.Args[3+2*dimension]]
							upper, uc := constants[in.Args[4+2*dimension]]
							valid = valid && lc && uc && lower == int64(bound.Lower) && upper == int64(bound.Upper)
						}
					}
					if valid && i+1 < len(s.Instructions) {
						next := s.Instructions[i+1]
						if next.Op == OpTry && len(next.Args) == 1 && next.Args[0] == in.ID && next.OnError == Propagate {
							delete(pending, id)
						}
					}
				case OpTry:
				default:
					// No array use or user code may precede initialization.
					goto done
				}
				if len(pending) == 0 {
					return
				}
			}
		}
	}
done:
	for _, slot := range p.Slots {
		if _, missing := pending[slot.ID]; missing {
			report(slot.Source, "fixed local array requires matching checked entry initialization")
		}
	}
}
