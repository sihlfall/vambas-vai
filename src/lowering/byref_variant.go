package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
)

// A dynamically bound Variant can denote a native owner, a forwarded binding,
// or typed storage. Preserve the source type until its runtime assignment.
// Property setters remain invocation boundaries rather than storage references.
func (b *procedureBuilder) byRefVariantAssignment(n, target, rhs *ast.Node, storage *checker.Storage) bool {
	if storage == nil || storage.Type.Kind != checker.TypeVariant || b.owningVariantSetStorage(target, storage) {
		return false
	}
	if b.isClassField(storage) && b.interfaceFields[storage.Symbol] != nil && (storage.Receiver != nil || storage.WithTarget != nil) {
		return false
	}
	op := ir.OpLetByRefVariant
	var incoming ir.ValueID
	if n.Kind == ast.KindSetStatement {
		op = ir.OpSetByRefVariant
		variantRHS := b.checker.GetTypeAtLocation(rhs).Kind == checker.TypeVariant
		incoming = b.variantSetSource(n, rhs, variantRHS)
	} else {
		incoming = b.assignmentValue(rhs, 0)
		t := b.types[incoming]
		if t.Scalar == ir.StringLiteral || t.Scalar == ir.FixedString {
			incoming = b.coerce(n, incoming, ir.Type{Scalar: ir.String})
		} else if t.Scalar == ir.Variant || !ir.ByRefVariantSource(t, false) {
			// Default-member evaluation and aggregate preparation stay in IR,
			// before destination evaluation, with ordinary failure cleanup.
			incoming = b.conversion(n, incoming, b.checker.GetAssignmentConversion(n))
		}
	}
	ref := b.reference(target, storage)
	b.operation(n, op, ir.Type{Scalar: ir.Void}, ir.MayRaise|ir.ManagesLifetime|ir.WritesStorage|ir.WritesAmbientErr, ref, incoming)
	return true
}
