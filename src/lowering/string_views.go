package lowering

import "sihlfall.ch/vambas-vai/ir"

// reborrowString eliminates an owned boundary only within an immediate pure
// borrowing chain. Move independent, infallible scalar preparation before the
// first borrow; calls, managed loads and fallible coercions are barriers.
// This does not retain owners or postpone their cleanup.
func (b *procedureBuilder) reborrowString(value ir.ValueID) (ir.ValueID, bool) {
	ins := b.statement.Instructions
	at := -1
	for i := len(ins) - 1; i > 0; i-- {
		if ins[i].ID == value {
			at = i
			break
		}
	}
	if at < 1 || ins[at].Op != ir.OpTry || len(ins[at].Args) != 1 {
		return 0, false
	}
	materialize := ins[at-1]
	if materialize.Op != ir.OpConvert || materialize.Type != (ir.Type{Scalar: ir.String, Form: ir.Result}) || ins[at].Args[0] != materialize.ID || len(materialize.Args) != 1 {
		return 0, false
	}
	input := b.types[materialize.Args[0]]
	if input.Scalar != ir.FixedString && input.Scalar != ir.StringLiteral && input != (ir.Type{Scalar: ir.StringView}) {
		return 0, false
	}
	start := at - 1
	for start > 0 && ins[start-1].Type.Scalar == ir.StringView {
		start--
	}
	if start == at-1 && input.Scalar != ir.FixedString && input.Scalar != ir.StringLiteral {
		return 0, false
	}
	borrowed := make(map[ir.ValueID]bool)
	for _, in := range ins[start : at+1] {
		borrowed[in.ID] = true
	}
	for _, in := range ins[at+1:] {
		if in.Effects != 0 {
			return 0, false
		}
		switch in.Op {
		case ir.OpConstant, ir.OpStringLiteral, ir.OpNullString:
		case ir.OpLoad:
			if ir.Managed(in.Type) || in.Type.Form != ir.Value {
				return 0, false
			}
		case ir.OpConvert:
			if in.Type.Scalar == ir.StringView {
				return 0, false
			}
		default:
			return 0, false
		}
		for _, arg := range in.Args {
			if borrowed[arg] {
				return 0, false
			}
		}
	}
	ordered := append([]ir.Instruction(nil), ins[:start]...)
	ordered = append(ordered, ins[at+1:]...)
	ordered = append(ordered, ins[start:at-1]...)
	b.statement.Instructions = ordered
	cleanup := b.statement.Cleanup[:0]
	for _, id := range b.statement.Cleanup {
		if id != value && id != materialize.ID {
			cleanup = append(cleanup, id)
		}
	}
	b.statement.Cleanup = cleanup
	if input.Scalar == ir.FixedString || input.Scalar == ir.StringLiteral {
		return b.emit(ir.Instruction{Op: ir.OpConvert, Type: ir.Type{Scalar: ir.StringView}, Args: materialize.Args, Source: materialize.Source}), true
	}
	return materialize.Args[0], true
}

// Literal contents cannot change during argument evaluation. A subsequent
// conversion can use the static literal directly when its provisional String
// has no other uses. Ordinary String calls and stores retain their owned
// boundary. No borrowed view is created here.
func (b *procedureBuilder) literalConversionInput(value ir.ValueID) ir.ValueID {
	ins := b.statement.Instructions
	for at, in := range ins {
		if in.ID != value || in.Op != ir.OpTry || at == 0 || len(in.Args) != 1 {
			continue
		}
		convert := ins[at-1]
		if convert.Op != ir.OpConvert || convert.ID != in.Args[0] || convert.Type != (ir.Type{Scalar: ir.String, Form: ir.Result}) || len(convert.Args) != 1 || b.types[convert.Args[0]] != (ir.Type{Scalar: ir.StringLiteral}) {
			return value
		}
		// A shared computed value must retain its original owned boundary.
		for _, other := range ins {
			for _, arg := range other.Args {
				if arg == value {
					return value
				}
			}
		}
		b.statement.Instructions = append(ins[:at-1], ins[at+1:]...)
		cleanup := b.statement.Cleanup[:0]
		for _, id := range b.statement.Cleanup {
			if id != value && id != convert.ID {
				cleanup = append(cleanup, id)
			}
		}
		b.statement.Cleanup = cleanup
		return convert.Args[0]
	}
	return value
}
