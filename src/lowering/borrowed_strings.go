package lowering

import "sihlfall.ch/vambas-vai/ir"

// Replace single-use String snapshots with explicit storage borrows. This is a
// region-local instruction check, not an analysis of aliases or called bodies.
// Work backward so another eliminated snapshot can expose an earlier candidate.
func borrowStringSnapshots(program *ir.Program) {
	for _, p := range program.Procedures {
		for _, s := range p.Statements {
			uses := make(map[ir.ValueID]int)
			for _, in := range s.Instructions {
				for _, arg := range in.Args {
					uses[arg]++
				}
			}
			for i := len(s.Instructions) - 1; i >= 0; i-- {
				in := s.Instructions[i]
				view := in.Op == ir.OpConvert && in.Type == (ir.Type{Scalar: ir.StringView})
				length := (in.Op == ir.OpLen || in.Op == ir.OpLenB) && in.Type.Scalar == ir.Long
				if (!view && !length && in.Op != ir.OpStringFirstByte) || len(in.Args) != 1 || uses[in.Args[0]] != 1 {
					continue
				}
				at := i - 1
				for at > 0 && s.Instructions[at].ID != in.Args[0] {
					at--
				}
				if at < 1 {
					continue
				}
				read, tried := s.Instructions[at-1], s.Instructions[at]
				if tried.Op != ir.OpTry || tried.Type != (ir.Type{Scalar: ir.String}) || len(tried.Args) != 1 || tried.Args[0] != read.ID || uses[read.ID] != 1 || read.Type != (ir.Type{Scalar: ir.String, Form: ir.Result}) || read.Effects != ir.MayRaise|ir.ManagesLifetime {
					continue
				}
				if read.Op != ir.OpLoadManaged && read.Op != ir.OpReadReference {
					continue
				}
				pure := true
				for _, between := range s.Instructions[at+1 : i] {
					if !stringBorrowPreparation(between) {
						pure = false
						break
					}
				}
				if !pure {
					continue
				}
				ref, removed := read.ID, 1
				if read.Op == ir.OpLoadManaged {
					s.Instructions[at-1] = ir.Instruction{ID: ref, Op: ir.OpAddress, Type: ir.Type{Scalar: ir.String, Form: ir.Reference}, Slot: read.Slot, Source: read.Source}
				} else {
					ref, removed = read.Args[0], 2
				}
				s.Instructions[i].Args = []ir.ValueID{ref}
				s.Instructions = append(s.Instructions[:at+1-removed], s.Instructions[at+1:]...)
				i -= removed
				cleanup := s.Cleanup[:0]
				for _, id := range s.Cleanup {
					if id != tried.ID {
						cleanup = append(cleanup, id)
					}
				}
				s.Cleanup = cleanup
			}
		}
	}
}

func stringBorrowPreparation(in ir.Instruction) bool {
	if in.Effects != 0 || in.Ownership != ir.NoOwnership {
		return false
	}
	switch in.Op {
	case ir.OpConstant, ir.OpStringLiteral, ir.OpNullString, ir.OpAddress, ir.OpConvert:
		return true
	case ir.OpLoad:
		return in.Type.Form == ir.Value && !ir.Managed(in.Type)
	}
	return false
}
