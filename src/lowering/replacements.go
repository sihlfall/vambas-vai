package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

// Expose prepared String, record and whole-array assignment after copy elision.
// Copy elision reasons about slot stores; the final IR instead names retirement
// and publication separately. Existing guards span the same replacement barrier.
// Call adapters keep their own contracts. Nonconsuming record stores first
// acquire an independent owner, then retire and install it by move.
func exposePreparedReplacements(program *ir.Program) {
	for _, p := range program.Procedures {
		var next ir.ValueID
		for _, s := range p.Statements {
			for _, in := range s.Instructions {
				if in.ID > next {
					next = in.ID
				}
			}
		}
		for _, s := range p.Statements {
			types := make(map[ir.ValueID]ir.Type)
			arrays := make(map[ir.ValueID]bool)
			var out []ir.Instruction
			origin := s.Source
			add := func(in ir.Instruction) ir.ValueID {
				next++
				in.ID, in.Source = next, origin
				out = append(out, in)
				return next
			}
			for i := 0; i < len(s.Instructions); i++ {
				in := s.Instructions[i]
				origin = in.Source
				types[in.ID] = in.Type
				if ir.Array(in.Type) && in.Type.Form == ir.Reference {
					switch in.Op {
					case ir.OpAddress:
						slot := p.Slots[in.Slot-1]
						arrays[in.ID] = ir.OwningArraySlot(slot)
					case ir.OpFieldRef, ir.OpClassFieldRef:
						arrays[in.ID] = true
					}
				}
				at := ir.StoreMoveOperand(in.Op)
				ordinary := in.Source.Node != nil && (in.Source.Node.Kind == ast.KindLetStatement || in.Source.Node.Kind == ast.KindLSetStatement || in.Source.Node.Kind == ast.KindRSetStatement)
				if at < 0 {
					out = append(out, in)
					continue
				}
				t := types[in.Args[at]]
				ref := ir.ValueID(0)
				if in.Op == ir.OpWriteReference {
					ref = in.Args[0]
				}
				owningArray := ir.Array(t) && (ref != 0 && arrays[ref] || in.Op == ir.OpStoreManaged && ir.OwningArraySlot(p.Slots[in.Slot-1]))
				record := t.Scalar == ir.Record && t.Record != 0 && !program.Records[t.Record-1].PlainData
				if !record && (!ordinary || !in.MovesArg(at) || t != (ir.Type{Scalar: ir.String}) && !owningArray) {
					out = append(out, in)
					continue
				}
				if ref == 0 {
					rt := t
					rt.Form = ir.Reference
					ref = add(ir.Instruction{Op: ir.OpAddress, Type: rt, Slot: in.Slot})
				}
				value := in.Args[at]
				mode := int64(0)
				if record {
					// These stores used the copy-preserving publication contract.
					// Native addressable retirement-before-copy was lowered earlier.
					mode = ir.CopyPreserving
					if !in.MovesArg(at) {
						prepare := add(ir.Instruction{Op: ir.OpPrepareRecord, Integer: ir.CopyPreserving, Type: ir.ResultOf(t), Args: []ir.ValueID{ref, value}, Effects: ir.RecordPreparationEffects(program, t)})
						value = add(ir.Instruction{Op: ir.OpTry, Type: t, Args: []ir.ValueID{prepare}, OnError: ir.Propagate, Ownership: ir.Owned, Effects: ir.ManagesLifetime})
					}
				}
				retire := add(ir.Instruction{Op: ir.OpRetireReference, Integer: mode, Type: ir.ResultOf(ir.Type{Scalar: ir.RetireStatus}), Args: []ir.ValueID{ref}, Effects: ir.MayRaise | ir.WritesStorage | ir.ManagesLifetime | ir.WritesAmbientErr})
				status := add(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.RetireStatus}, Args: []ir.ValueID{retire}, OnError: ir.Propagate})
				check := add(ir.Instruction{Op: ir.OpRequireUnlocked, Type: ir.ResultOf(ir.Type{Scalar: ir.Void}), Args: []ir.ValueID{status}, Effects: ir.MayRaise})
				add(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{check}, OnError: ir.Propagate})
				// Reuse the store continuation's identity for its Void result.
				install := s.Instructions[i+1]
				install.Op, install.Args, install.Effects = ir.OpInstallMove, []ir.ValueID{ref, value}, ir.WritesStorage|ir.ManagesLifetime
				install.OnError = ir.NoErrorContinuation
				out = append(out, install)
				i++
			}
			s.Instructions = out
			s.Cleanup = nil
			for _, in := range out {
				if in.Ownership == ir.Owned {
					s.Cleanup = append(s.Cleanup, in.ID)
				}
			}
		}
	}
}
