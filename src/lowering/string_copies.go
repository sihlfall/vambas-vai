package lowering

import "sihlfall.ch/vambas-vai/ir"

// elideStringCopies removes copies made by `t = s` between String variables
// when no program can tell. Both slots must be activation storage whose
// address is only read, so neither the BSTR identity nor the contents of t
// can be observed except through reads of t. While t still holds a copy of
// an unchanged s, such reads read s instead; a copy that is then never read
// is not made. The only other effect is a missing allocation, which may
// remove an out-of-memory failure.
//
// Error handlers, Resume and GoSub add implicit control flow, so procedures
// using them are left unchanged. Errors that leave the procedure need no edge.
func elideStringCopies(program *ir.Program) {
	for _, p := range program.Procedures {
		if p != nil {
			elideProcedureStringCopies(p)
		}
	}
}

// A copy is the snapshot load of a source slot moved into a target slot.
type stringCopy struct {
	load, store int // Instruction indices: load, try, store, try.
	source      ir.SlotID
	target      ir.SlotID
}

// stringFacts maps a target slot to the source slot whose unchanged contents it
// holds a copy of. A nil map is the unvisited top of the must-analysis.
type stringFacts map[ir.SlotID]ir.SlotID

func elideProcedureStringCopies(p *ir.Procedure) {
	index := make(map[ir.StatementID]int, len(p.Statements))
	for i, s := range p.Statements {
		if s == nil || s.ErrorMode != 0 || s.End == ir.Resume || s.End == ir.Gosub || s.End == ir.GosubReturn {
			return
		}
		index[s.ID] = i
	}
	if len(p.Statements) == 0 || ir.UsesGosub(p) {
		return
	}
	private := privateStringSlots(p)
	// A ByVal parameter's slot belongs to the caller, which releases its final
	// value; only locals can skip receiving a copy.
	targets := make(map[ir.SlotID]bool)
	for _, slot := range p.Slots {
		targets[slot.ID] = private[slot.ID] && slot.Kind == ir.Local
	}
	copies := make([]map[int]stringCopy, len(p.Statements)) // Keyed by store index.
	found := false
	for i, s := range p.Statements {
		copies[i] = make(map[int]stringCopy)
		for at := 0; at+3 < len(s.Instructions); at++ {
			if c, ok := matchStringCopy(s, at, private, targets); ok {
				copies[i][c.store] = c
				found = true
			}
		}
	}
	if !found {
		return
	}
	successors := func(s *ir.Statement) []int {
		var targets []ir.StatementID
		switch s.End {
		case ir.Continue:
			targets = []ir.StatementID{s.Next}
		case ir.Jump:
			targets = []ir.StatementID{s.Target}
		case ir.Branch:
			targets = []ir.StatementID{s.Target, s.FalseTarget}
		case ir.Switch:
			targets = []ir.StatementID{s.Target}
			for _, c := range s.Cases {
				targets = append(targets, c.Target)
			}
		}
		var out []int
		for _, id := range targets {
			if i, ok := index[id]; ok {
				out = append(out, i)
			}
		}
		return out
	}

	// Forward must-analysis of copy facts, to a fixed point.
	entry := make([]stringFacts, len(p.Statements))
	entry[0] = stringFacts{}
	for changed := true; changed; {
		changed = false
		for i, s := range p.Statements {
			if entry[i] == nil {
				continue
			}
			out := entry[i].clone()
			for at := range s.Instructions {
				out.step(s.Instructions[at], copies[i][at], copies[i][at].target != 0)
			}
			for _, next := range successors(s) {
				if merged := entry[next].meet(out); !merged.equal(entry[next]) {
					entry[next], changed = merged, true
				}
			}
		}
	}

	// Redirect reads of a copy to its unchanged source.
	for i, s := range p.Statements {
		if entry[i] == nil {
			continue // Unreachable.
		}
		before := make([]stringFacts, len(s.Instructions))
		facts := entry[i].clone()
		for at, in := range s.Instructions {
			before[at] = facts.clone()
			facts.step(in, copies[i][at], copies[i][at].target != 0)
		}
		users := make(map[ir.ValueID][]int)
		for at, in := range s.Instructions {
			for _, arg := range in.Args {
				users[arg] = append(users[arg], at)
			}
		}
		for at := range s.Instructions {
			in := &s.Instructions[at]
			source, ok := before[at].origin(in.Slot)
			if in.Slot == 0 || !ok {
				continue
			}
			switch in.Op {
			case ir.OpLoadManaged:
				in.Slot = source
			case ir.OpAddress:
				// The address is read by its users, so the copy must be
				// unchanged at each of them.
				redirect := true
				for _, use := range users[in.ID] {
					if origin, _ := before[use].origin(in.Slot); origin != source {
						redirect = false
					}
				}
				if redirect {
					in.Slot = source
				}
			}
		}
	}

	// Remove copies that are no longer read: backward liveness of targets.
	live := make([]map[ir.SlotID]bool, len(p.Statements))
	for i := range live {
		live[i] = make(map[ir.SlotID]bool)
	}
	liveOut := func(i int) map[ir.SlotID]bool {
		out := make(map[ir.SlotID]bool)
		for _, next := range successors(p.Statements[i]) {
			for slot := range live[next] {
				out[slot] = true
			}
		}
		return out
	}
	for changed := true; changed; {
		changed = false
		for i := len(p.Statements) - 1; i >= 0; i-- {
			current := liveOut(i)
			instructions := p.Statements[i].Instructions
			for at := len(instructions) - 1; at >= 0; at-- {
				stringLiveness(instructions[at], current)
			}
			for slot := range current {
				if !live[i][slot] {
					live[i][slot], changed = true, true
				}
			}
		}
	}
	for i, s := range p.Statements {
		dead := make(map[int]bool)
		current := liveOut(i)
		for at := len(s.Instructions) - 1; at >= 0; at-- {
			if c, ok := copies[i][at]; ok && !current[c.target] {
				dead[c.load] = true
			}
			stringLiveness(s.Instructions[at], current)
		}
		if len(dead) != 0 {
			removeStringCopies(s, dead)
		}
	}
}

// privateStringSlots selects dynamic String activation slots whose storage
// only this activation can reach: only managed loads/stores name them, and
// their addresses are only read.
func privateStringSlots(p *ir.Procedure) map[ir.SlotID]bool {
	private := make(map[ir.SlotID]bool)
	for _, slot := range p.Slots {
		if slot.Type == (ir.Type{Scalar: ir.String}) && !slot.ByRef && slot.Global == 0 && (slot.Kind == ir.Local || slot.Kind == ir.Parameter) && slot.ID != p.ResultSlot {
			private[slot.ID] = true
		}
	}
	for _, s := range p.Statements {
		users := make(map[ir.ValueID][]ir.Instruction)
		for _, in := range s.Instructions {
			for _, arg := range in.Args {
				users[arg] = append(users[arg], in)
			}
		}
		for _, in := range s.Instructions {
			if in.Slot == 0 || !private[in.Slot] {
				continue
			}
			switch in.Op {
			case ir.OpLoadManaged, ir.OpStoreManaged:
			case ir.OpAddress:
				for _, use := range users[in.ID] {
					if !stringAddressReader(use) {
						private[in.Slot] = false
					}
				}
			default:
				private[in.Slot] = false
			}
		}
	}
	return private
}

// stringAddressReader reports a pure read of String storage through its address.
func stringAddressReader(in ir.Instruction) bool {
	if len(in.Args) != 1 {
		return false
	}
	switch in.Op {
	case ir.OpConvert:
		return in.Type == (ir.Type{Scalar: ir.StringView})
	case ir.OpLen, ir.OpLenB:
		return in.Type.Scalar == ir.Long
	case ir.OpReadReference:
		return in.Type == (ir.Type{Scalar: ir.String, Form: ir.Result}) && in.Integer == 0
	}
	return false
}

// matchStringCopy recognizes `t = s`: a snapshot of s moved into t, with the
// snapshot used only by that store.
func matchStringCopy(s *ir.Statement, at int, private, targets map[ir.SlotID]bool) (stringCopy, bool) {
	load, tried, store, done := s.Instructions[at], s.Instructions[at+1], s.Instructions[at+2], s.Instructions[at+3]
	if load.Op != ir.OpLoadManaged || !private[load.Slot] || tried.Op != ir.OpTry || len(tried.Args) != 1 || tried.Args[0] != load.ID {
		return stringCopy{}, false
	}
	if store.Op != ir.OpStoreManaged || !private[store.Slot] || !targets[store.Slot] || store.Slot == load.Slot || !store.MovesArg(0) || len(store.Args) != 1 || store.Args[0] != tried.ID {
		return stringCopy{}, false
	}
	if done.Op != ir.OpTry || len(done.Args) != 1 || done.Args[0] != store.ID {
		return stringCopy{}, false
	}
	for i, in := range s.Instructions {
		if i == at+2 {
			continue
		}
		for _, arg := range in.Args {
			if arg == tried.ID {
				return stringCopy{}, false
			}
		}
	}
	return stringCopy{load: at, store: at + 2, source: load.Slot, target: store.Slot}, true
}

// step applies one instruction. A store to a slot ends every fact naming it;
// a recognized copy then starts its own fact.
func (f stringFacts) step(in ir.Instruction, c stringCopy, copied bool) {
	if in.Op != ir.OpStoreManaged && in.Op != ir.OpStore || in.Slot == 0 {
		return
	}
	for target, source := range f {
		if target == in.Slot || source == in.Slot {
			delete(f, target)
		}
	}
	if copied {
		f[c.target] = c.source
	}
}

// origin follows copies of copies: a copy of an unchanged copy of s also
// equals s. A store ends every fact naming its slot, so chains have no cycles.
func (f stringFacts) origin(slot ir.SlotID) (ir.SlotID, bool) {
	source, ok := f[slot]
	for ok {
		next, more := f[source]
		if !more {
			break
		}
		source = next
	}
	return source, ok
}

func (f stringFacts) clone() stringFacts {
	if f == nil {
		return nil
	}
	out := make(stringFacts, len(f))
	for k, v := range f {
		out[k] = v
	}
	return out
}

// meet intersects facts; an unvisited (nil) side contributes no constraint.
func (f stringFacts) meet(other stringFacts) stringFacts {
	if f == nil {
		return other.clone()
	}
	out := make(stringFacts)
	for k, v := range f {
		if other[k] == v {
			out[k] = v
		}
	}
	return out
}

func (f stringFacts) equal(other stringFacts) bool {
	if (f == nil) != (other == nil) || len(f) != len(other) {
		return false
	}
	for k, v := range f {
		if w, ok := other[k]; !ok || w != v {
			return false
		}
	}
	return true
}

// stringLiveness updates slot liveness backward across one instruction.
func stringLiveness(in ir.Instruction, live map[ir.SlotID]bool) {
	if in.Slot == 0 {
		return
	}
	switch in.Op {
	case ir.OpStoreManaged, ir.OpStore:
		delete(live, in.Slot)
	case ir.OpLoadManaged, ir.OpAddress:
		live[in.Slot] = true
	}
}

// removeStringCopies deletes each dead copy's load, try, store and try. The
// snapshot leaves the region's cleanup with them.
func removeStringCopies(s *ir.Statement, loads map[int]bool) {
	removed := make(map[ir.ValueID]bool)
	kept := s.Instructions[:0]
	for at := 0; at < len(s.Instructions); at++ {
		if loads[at] {
			removed[s.Instructions[at+1].ID] = true
			at += 3
			continue
		}
		kept = append(kept, s.Instructions[at])
	}
	s.Instructions = kept
	cleanup := s.Cleanup[:0]
	for _, id := range s.Cleanup {
		if !removed[id] {
			cleanup = append(cleanup, id)
		}
	}
	s.Cleanup = cleanup
}
