package lowering

import (
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/internal/vbaformat"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (b *procedureBuilder) typeNameCall(n *ast.Node, r *checker.CallResolution) ir.ValueID {
	a := r.Arguments[0].Expression
	t := b.checker.GetTypeAtLocation(a)
	array := t.Kind == checker.TypeArray
	element := t
	if array {
		element = t.ElementType
	}
	names := map[checker.TypeKind]string{checker.TypeBoolean: "Boolean", checker.TypeByte: "Byte", checker.TypeInteger: "Integer", checker.TypeLong: "Long", checker.TypeSingle: "Single", checker.TypeDouble: "Double", checker.TypeCurrency: "Currency", checker.TypeDate: "Date", checker.TypeString: "String"}
	name := names[element.Kind]
	if array && element.Kind == checker.TypeVariant {
		name = "Variant"
	}
	if array && (element.Kind == checker.TypeObject ||
		element.Kind == checker.TypeClass && b.program.FormattingDialect == vbaformat.Vb6) {
		name = "Object"
	} else if array && element.Kind == checker.TypeClass && element.Symbol != nil {
		name = element.Symbol.Name
	}
	if name != "" {
		// A direct variable query needs no String/array copy or descriptor
		// initialization. Calls, indexing and property reads still evaluate.
		if a.Kind != ast.KindIdentifier || b.checker.GetCallResolution(a) != nil {
			b.expression(a)
		}
		if array {
			name += "()"
		}
		return b.stringLiteral(n, utf16.Encode([]rune(name)), false)
	}
	var value ir.ValueID
	if t.Kind == checker.TypeClass || t.Kind == checker.TypeObject {
		value = b.objectExpression(a)
	} else {
		value = b.expression(a)
	}
	value = b.coerce(n, value, ir.Type{Scalar: ir.Variant})
	signature, _ := ir.LookupLibraryCall(stdlib.TypeName)
	result := signature.Result
	result.Form = ir.Result
	id := b.emit(ir.Instruction{Op: ir.OpLibraryCall, Library: stdlib.TypeName, Type: result, Args: []ir.ValueID{value}, Effects: signature.Effects, Source: source(n)})
	return b.emit(ir.Instruction{Op: ir.OpTry, Type: signature.Result, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
}
