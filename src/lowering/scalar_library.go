package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (b *procedureBuilder) scalarLibraryCall(n *ast.Node, r *checker.CallResolution) (ir.ValueID, bool) {
	id := r.Signature.Declaration.Symbol.Library
	if id == stdlib.Hex || id == stdlib.HexString || id == stdlib.Oct || id == stdlib.OctString || id == stdlib.Str || id == stdlib.StrString || id == stdlib.Error || id == stdlib.ErrorString {
		return b.scalarNumericTextCall(n, r)
	}
	if id == stdlib.Partition && r.ResultType.Kind == checker.TypeString {
		values := make([]ir.ValueID, 4)
		for _, a := range r.Arguments {
			values[a.ParameterIndex] = b.coerce(n, b.expression(a.Expression), ir.Type{Scalar: ir.Long})
		}
		return b.scalarLibraryOperation(n, id, ir.Type{Scalar: ir.String}, values...), true
	}
	if id == stdlib.DatePart || id == stdlib.DateAdd || id == stdlib.DateDiff {
		return b.scalarDateIntervalCall(n, r)
	}
	if id == stdlib.DateSerial || id == stdlib.TimeSerial {
		return b.scalarDateConstructorCall(n, r)
	}
	if id == stdlib.Round || id == stdlib.Weekday {
		return b.scalarBinaryLibraryCall(n, r)
	}
	if id == stdlib.DateValue || id == stdlib.TimeValue {
		if len(r.Arguments) != 1 || r.Arguments[0].Expression == nil {
			return 0, false
		}
		a := r.Arguments[0]
		value := b.conversion(a.Expression, b.expression(a.Expression), a.Conversion)
		return b.scalarLibraryOperation(n, id, ir.Type{Scalar: ir.Date}, value), true
	}
	if len(r.Arguments) != 1 || r.Arguments[0].Expression == nil {
		return 0, false
	}
	a := r.Arguments[0]
	input := b.checker.GetTypeAtLocation(a.Expression)
	if id == stdlib.IsNumeric || id == stdlib.IsDate {
		if input.Kind == checker.TypeArray {
			if a.Expression.Kind != ast.KindIdentifier || b.checker.GetCallResolution(a.Expression) != nil {
				b.expression(a.Expression)
			}
			return b.literal(n, ir.Type{Scalar: ir.Boolean}, 0), true
		}
		switch input.Kind {
		case checker.TypeBoolean, checker.TypeByte, checker.TypeInteger, checker.TypeLong, checker.TypeSingle, checker.TypeDouble, checker.TypeCurrency, checker.TypeDate:
			value := b.expression(a.Expression)
			result, _ := ir.LookupScalarLibrary(id, b.types[value])
			return b.scalarLibraryOperation(n, id, result, value), true
		default:
			return 0, false
		}
	}
	if id == stdlib.IsObject && input.Kind != checker.TypeVariant {
		// Keep expression/AutoNew effects; querying a plain array variable does
		// not need to copy or even initialize its descriptor.
		if input.Kind == checker.TypeClass || input.Kind == checker.TypeObject {
			b.objectExpression(a.Expression)
		} else if a.Expression.Kind != ast.KindIdentifier || b.checker.GetCallResolution(a.Expression) != nil {
			b.expression(a.Expression)
		}
		value := int64(0)
		if input.Kind == checker.TypeClass || input.Kind == checker.TypeObject {
			value = -1
		}
		return b.literal(n, ir.Type{Scalar: ir.Boolean}, value), true
	}
	math := false
	switch id {
	case stdlib.Atn, stdlib.Cos, stdlib.Exp, stdlib.Log, stdlib.Sin, stdlib.Sqr, stdlib.Tan:
		math = true
	case stdlib.Abs, stdlib.Sgn, stdlib.Int, stdlib.Fix,
		stdlib.Year, stdlib.Month, stdlib.Day, stdlib.Hour, stdlib.Minute, stdlib.Second:
		if r.ResultType.Kind == checker.TypeVariant {
			return 0, false
		}
	default:
		return 0, false
	}
	value := b.expression(a.Expression)
	if math {
		value = b.conversion(a.Expression, value, a.Conversion)
	}
	result, ok := ir.LookupScalarLibrary(id, b.types[value])
	if !ok {
		b.unsupported(n, "unproven scalar library argument")
		return 0, true
	}
	return b.scalarLibraryOperation(n, id, result, value), true
}

func (b *procedureBuilder) scalarDateConstructorCall(n *ast.Node, r *checker.CallResolution) (ir.ValueID, bool) {
	if len(r.Arguments) != 3 {
		return 0, false
	}
	values := make([]ir.ValueID, 3)
	for _, a := range b.libraryOrder(r) {
		if a.Expression == nil {
			return 0, false
		}
		value := b.expression(a.Expression)
		if b.types[value].Scalar == ir.String {
			value = b.coerce(n, b.coerce(n, value, ir.Type{Scalar: ir.Variant}), ir.Type{Scalar: ir.Integer})
		} else {
			value = b.conversion(a.Expression, value, a.Conversion)
		}
		values[a.ParameterIndex] = value
	}
	return b.scalarLibraryOperation(n, r.Signature.Declaration.Symbol.Library, ir.Type{Scalar: ir.Date}, values...), true
}
func (b *procedureBuilder) scalarLibraryOperation(n *ast.Node, id stdlib.MemberID, result ir.Type, values ...ir.ValueID) ir.ValueID {
	effects := ir.MayRaise
	if ir.Managed(result) {
		effects |= ir.ManagesLifetime
	}
	result.Form = ir.Result
	call := b.emit(ir.Instruction{Op: ir.OpScalarLibrary, Library: id, Type: result, Args: values, Effects: effects, Source: source(n)})
	result.Form = ir.Value
	return b.emit(ir.Instruction{Op: ir.OpTry, Type: result, Args: []ir.ValueID{call}, OnError: ir.Propagate, Source: source(n)})
}
func (b *procedureBuilder) scalarBinaryLibraryCall(n *ast.Node, r *checker.CallResolution) (ir.ValueID, bool) {
	if r.ResultType.Kind == checker.TypeVariant || len(r.Arguments) != 2 {
		return 0, false
	}
	values := make([]ir.ValueID, 2)
	id := r.Signature.Declaration.Symbol.Library
	for _, a := range r.Arguments {
		var value ir.ValueID
		if a.Mode == checker.ArgumentDefault {
			defaultValue := int64(0)
			if id == stdlib.Weekday {
				defaultValue = 1
			}
			value = b.literal(n, ir.Type{Scalar: ir.Long}, defaultValue)
		} else {
			value = b.expression(a.Expression)
			if a.ParameterIndex == 1 {
				if b.types[value].Scalar == ir.String {
					value = b.coerce(n, b.coerce(n, value, ir.Type{Scalar: ir.Variant}), ir.Type{Scalar: ir.Long})
				} else {
					value = b.conversion(a.Expression, value, a.Conversion)
				}
			}
		}
		values[a.ParameterIndex] = value
	}
	result, ok := ir.LookupScalarLibrary(id, b.types[values[0]])
	if !ok {
		b.unsupported(n, "unproven scalar library operand")
		return 0, true
	}
	return b.scalarLibraryOperation(n, id, result, values...), true
}
