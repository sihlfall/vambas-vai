package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (b *procedureBuilder) scalarNumericTextCall(n *ast.Node, r *checker.CallResolution) (ir.ValueID, bool) {
	if len(r.Arguments) != 1 || r.Arguments[0].Expression == nil {
		return 0, false
	}
	a := r.Arguments[0]
	id := r.Signature.Declaration.Symbol.Library
	switch b.checker.GetTypeAtLocation(a.Expression).Kind {
	case checker.TypeLongLong, checker.TypeLongPtr:
		if id == stdlib.Error || id == stdlib.ErrorString {
			return 0, false
		}
	case checker.TypeBoolean, checker.TypeByte, checker.TypeInteger, checker.TypeLong, checker.TypeSingle, checker.TypeDouble, checker.TypeCurrency, checker.TypeDate:
	default:
		return 0, false
	}
	value := b.expression(a.Expression)
	if b.types[value].Scalar == ir.Currency && (id == stdlib.Hex || id == stdlib.HexString) {
		if b.program.CurrencyLongLongCompatible {
			// Hex selects Long first, then OleAut32 LongLong conversion only
			// outside that range. Keep this policy in the scalar runtime entry.
			return b.scalarLibraryOperation(n, id, ir.Type{Scalar: ir.String}, value), true
		}
		value = b.coerce(n, value, ir.Type{Scalar: ir.LongLong})
	}
	if id == stdlib.Hex || id == stdlib.HexString || id == stdlib.Oct || id == stdlib.OctString {
		if ir.Floating(b.types[value]) || b.types[value].Scalar == ir.Currency || b.types[value].Scalar == ir.Date {
			value = b.coerce(n, value, ir.Type{Scalar: ir.Long})
		}
		base := int64(16)
		if id == stdlib.Oct || id == stdlib.OctString {
			base = 8
		}
		view := b.emit(ir.Instruction{Op: ir.OpRadixView, Type: ir.Type{Scalar: ir.StringView}, Args: []ir.ValueID{value}, Integer: base, Source: source(n)})
		return b.coerce(n, view, ir.Type{Scalar: ir.String}), true
	}
	if id != stdlib.Str && id != stdlib.StrString && ir.Floating(b.types[value]) {
		value = b.coerce(n, value, ir.Type{Scalar: ir.Long})
	}
	result, ok := ir.LookupScalarLibrary(id, b.types[value])
	if !ok {
		b.unsupported(n, "unproven numeric text argument")
		return 0, true
	}
	return b.scalarLibraryOperation(n, id, result, value), true
}
