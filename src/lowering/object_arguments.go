package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
)

// objectVariantArgument is nominal object storage bound to a native ByRef
// Variant formal. As in VBA, the callee sees VT_BYREF|VT_DISPATCH over an
// Object temporary rather than the caller's slot, so it can store any object.
type objectVariantArgument struct {
	argument  *checker.ArgumentBinding
	temporary ir.ValueID
}

// The storage is read once into the temporary; an element is not locked
// during the call. Probe byref-variant-element/2026-12-19-follow-up.
func (b *procedureBuilder) objectVariantArgument(arg *checker.ArgumentBinding) (objectVariantArgument, ir.ValueID) {
	n := arg.Expression
	input := b.readReference(n, b.reference(n, arg.Storage))
	input = b.coerce(n, input, ir.Type{Scalar: ir.Object})
	temporary := b.typedArgumentTemporary(n, input, "$object.argument", ir.Type{Scalar: ir.Object})
	// An unconstrained Object view: the callee's stores are not class checked.
	view := b.emit(ir.Instruction{
		Op:     ir.OpVariantRef,
		Type:   ir.Type{Scalar: ir.Variant, Form: ir.Reference},
		Args:   []ir.ValueID{temporary},
		Source: source(n),
	})
	return objectVariantArgument{argument: arg, temporary: temporary}, view
}

// Copy back after a normal return only, as `Set storage = temporary` would:
// the storage expression, subscripts included, is evaluated again, so an
// element that no longer exists raises 9. A scalar destination is a checked
// Set (13 leaves it unchanged); an array element is stored without a class
// check, as VBA does.
func (b *procedureBuilder) copyBackObjectVariant(n *ast.Node, a objectVariantArgument, conversion *checker.Conversion) {
	value := b.readReference(n, a.temporary)
	if a.argument.Storage.Kind != checker.StorageArrayElement {
		value = b.conversion(n, value, conversion)
	}
	destination := b.reference(a.argument.Expression, a.argument.Storage)
	if a.argument.Storage.Kind == checker.StorageArrayElement && b.types[destination].Class != 0 {
		class := b.types[destination].Class
		value = b.emit(ir.Instruction{Op: ir.OpObjectUnchecked, Class: class, Type: ir.DeclaredAs(class), Args: []ir.ValueID{value}, Source: source(n)})
	}
	b.writeReference(n, destination, value)
	for i := len(b.referenceTokens[destination]) - 1; i >= 0; i-- {
		b.operation(n, ir.OpReleaseElement, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, b.referenceTokens[destination][i])
	}
}
