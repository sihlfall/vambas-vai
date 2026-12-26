package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

// Catalog identity selects both helper-backed and specialized calls. Keep
// storage-aware operations separate from the Variant-snapshot helper ABI.
func (b *procedureBuilder) catalogCall(n *ast.Node, r *checker.CallResolution) ir.ValueID {
	kind := r.Signature.Declaration.Symbol.Library
	if (kind == stdlib.CVDate || kind == stdlib.DateValue || kind == stdlib.TimeValue || kind == stdlib.IsDate || kind == stdlib.IsNumeric) && len(r.Arguments) == 1 && r.Arguments[0].Expression != nil {
		if value, ok := b.foldDateCall(n, r.Arguments[0].Expression, kind); ok {
			return value
		}
	}
	if kind == stdlib.CDec && len(r.Arguments) == 1 && r.Arguments[0].Expression != nil {
		if value, ok := b.foldDecimalCall(n, r.Arguments[0].Expression); ok {
			return value
		}
	}
	// Like VB6 executables, native code omits Debug.Assert and its argument.
	if kind == stdlib.DebugAssert {
		return 0
	}
	if value, ok := b.scalarConversionCall(n, r); ok {
		return value
	}
	if len(r.Arguments) == 1 && r.Arguments[0].Expression != nil {
		arg := r.Arguments[0].Expression
		input := b.checker.GetTypeAtLocation(arg).Kind
		wide := kind == stdlib.CLngLng || kind == stdlib.CLngPtr
		conversion := kind == stdlib.CInt || kind == stdlib.CLng || kind == stdlib.CByte || kind == stdlib.CBool || kind == stdlib.CSng || kind == stdlib.CDbl || kind == stdlib.CStr
		if wide || (input == checker.TypeLongLong || input == checker.TypeLongPtr) && conversion {
			return b.coerce(n, b.expression(arg), b.scalar(n, r.ResultType, false))
		}
	}
	if field, ok := errorField(kind); ok {
		return b.errorGet(n, field, b.scalar(n, r.ResultType, false))
	}
	if kind == stdlib.TypeName {
		return b.typeNameCall(n, r)
	}
	if kind == stdlib.Mid || kind == stdlib.MidString {
		return b.midCall(n, r)
	}
	if kind == stdlib.AscB && b.hasStringArgument(r) {
		value := b.literalConversionInput(b.valueExpression(r.Arguments[0].Expression))
		first := b.operation(n, ir.OpStringFirstByte, ir.Type{Scalar: ir.Byte}, ir.MayRaise, value)
		return b.coerce(n, first, ir.Type{Scalar: ir.Integer})
	}
	if value, ok := b.scalarLibraryCall(n, r); ok {
		return value
	}
	if signature, ok := ir.LookupLibraryCall(kind); ok {
		return b.libraryCall(n, r, signature)
	}
	switch kind {
	case stdlib.CallByName:
		return b.callByName(n, r)
	case stdlib.ErrRaise, stdlib.ErrClear:
		return b.errorCall(n, r)
	case stdlib.LBound, stdlib.UBound:
		return b.arrayBound(n, r)
	}
	if len(r.Arguments) != 1 || r.Arguments[0].Expression == nil {
		b.unsupported(n, "library argument form")
		return 0
	}
	switch kind {
	case stdlib.ObjPtr:
		a := r.Arguments[0]
		value := b.conversion(a.Expression, b.objectExpression(a.Expression), a.Conversion)
		return b.operation(n, ir.OpObjPtr, ir.Type{Scalar: ir.LongPtr}, 0, value)
	case stdlib.VarPtr:
		ref := b.rawArgumentReference(r.Arguments[0])
		return b.operation(n, ir.OpVarPtr, ir.Type{Scalar: ir.LongPtr}, 0, ref)
	case stdlib.StrPtr:
		return b.stringPointer(n, r)
	case stdlib.VarType, stdlib.IsEmpty, stdlib.IsNull,
		stdlib.IsMissing, stdlib.IsArray, stdlib.CVar:
		return b.variantLibraryCall(n, r)
	case stdlib.Len, stdlib.LenB:
		return b.lengthCall(n, r)
	case stdlib.ChrW, stdlib.ChrWString:
		a := r.Arguments[0]
		value := b.conversion(a.Expression, b.expression(a.Expression), a.Conversion)
		return b.operation(n, ir.OpChrW, ir.Type{Scalar: ir.String}, ir.MayRaise, value)
	}
	b.unsupported(n, "runtime library function")
	return 0
}

func (b *procedureBuilder) scalarConversionCall(n *ast.Node, r *checker.CallResolution) (ir.ValueID, bool) {
	switch r.Signature.Declaration.Symbol.Library {
	case stdlib.CBool, stdlib.CByte, stdlib.CInt, stdlib.CLng,
		stdlib.CLngLng, stdlib.CLngPtr, stdlib.CSng, stdlib.CDbl,
		stdlib.CCur, stdlib.CDate, stdlib.CStr:
	default:
		return 0, false
	}
	if len(r.Arguments) != 1 || r.Arguments[0].Expression == nil {
		return 0, false
	}
	arg := r.Arguments[0].Expression
	input := b.checker.GetTypeAtLocation(arg)
	switch input.Kind {
	case checker.TypeVariant:
		if b.program.Locale.Kind == ir.LocaleFixed && r.Signature.Declaration.Symbol.Library == stdlib.CStr {
			// Fold a pure nested CDec call without evaluating an unknown Variant twice.
			inner := b.checker.GetCallResolution(arg)
			if inner != nil && inner.Signature != nil && inner.Signature.Declaration.Symbol.Library == stdlib.CDec && len(inner.Arguments) == 1 && inner.Arguments[0].Expression != nil {
				if _, _, ok := b.constantString(inner.Arguments[0].Expression, 0); ok {
					return b.coerce(n, b.expression(arg), ir.Type{Scalar: ir.String}), true
				}
			}
		}
		return 0, false
	case checker.TypeBoolean, checker.TypeByte, checker.TypeInteger, checker.TypeLong,
		checker.TypeLongLong, checker.TypeLongPtr, checker.TypeSingle,
		checker.TypeDouble, checker.TypeCurrency, checker.TypeDate, checker.TypeString:
	default:
		return 0, false
	}
	to := b.scalar(n, r.ResultType, false)
	if input.Kind == checker.TypeDate && to.Scalar == ir.Date {
		value := b.coerce(n, b.expression(arg), ir.Type{Scalar: ir.Double})
		return b.coerce(n, value, to), true
	}
	return b.coerce(n, b.expression(arg), to), true
}
