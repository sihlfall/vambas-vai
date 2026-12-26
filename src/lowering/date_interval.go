package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (b *procedureBuilder) scalarDateIntervalCall(n *ast.Node, r *checker.CallResolution) (ir.ValueID, bool) {
	if r.ResultType.Kind == checker.TypeVariant {
		return 0, false
	}
	id := r.Signature.Declaration.Symbol.Library
	if id == stdlib.DatePart && b.canFoldLocale() {
		if value, code, ok := b.checker.LocaleWeekConstant(n, b.localeTable()); ok {
			result := ir.Type{Scalar: ir.Integer}
			if code != 0 {
				return b.localeError(n, code, result), true
			}
			return b.literal(n, result, int64(value)), true
		}
	}
	values := make([]ir.ValueID, len(r.Signature.Parameters))
	for _, a := range r.Arguments {
		var value ir.ValueID
		if a.Mode == checker.ArgumentDefault {
			value = b.literal(n, ir.Type{Scalar: ir.Long}, 1)
		} else {
			value = b.expression(a.Expression)
			if a.Parameter.Type.Kind != checker.TypeVariant {
				if a.Parameter.Type.Kind == checker.TypeLong && b.types[value].Scalar == ir.String {
					value = b.coerce(n, b.coerce(n, value, ir.Type{Scalar: ir.Variant}), ir.Type{Scalar: ir.Long})
				} else {
					value = b.conversion(a.Expression, value, a.Conversion)
				}
			}
		}
		values[a.ParameterIndex] = value
	}
	var args []ir.ValueID
	if id == stdlib.DatePart {
		args = []ir.ValueID{values[1], values[0], values[2], values[3]}
	}
	if id == stdlib.DateAdd {
		args = []ir.ValueID{values[2], values[1], values[0]}
	}
	if id == stdlib.DateDiff {
		args = []ir.ValueID{values[1], values[2], values[0], values[3], values[4]}
	}
	result, ok := ir.LookupScalarLibrary(id, b.types[args[0]])
	if !ok {
		b.unsupported(n, "unproven date interval operand")
		return 0, true
	}
	return b.scalarLibraryOperation(n, id, result, args...), true
}
