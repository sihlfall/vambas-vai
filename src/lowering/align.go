package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
)

func (b *procedureBuilder) alignAssignment(node *ast.Node) {
	n := node.AsAlignAssignmentStatement()
	r := b.checker.GetAlignAssignmentResolution(node)
	if r != nil && r.Valid && r.Record && b.recordAssignment(node, n.Target, n.Expression) {
		return
	}
	if r != nil && r.Valid && r.Record {
		ref := b.reference(n.Target, r.Storage)
		var value ir.ValueID
		if storage := b.checker.GetStorageAtLocation(n.Expression); storage != nil && storage.Addressable {
			value = b.reference(n.Expression, storage)
		} else {
			value = b.expression(n.Expression)
		}
		if r.Storage.Type.PlainData {
			b.emit(ir.Instruction{Op: ir.OpLSetBytes, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{ref, value}, Effects: ir.WritesStorage, Source: source(node)})
		} else {
			// An expression result is already an independently prepared owner.
			if b.types[value].Form == ir.Reference {
				t := b.types[value]
				t.Form = ir.Value
				value = b.operation(node, ir.OpReadReference, t, ir.MayRaise|ir.ManagesLifetime, value)
			}
			b.writeReference(node, ref, value)
		}
		return
	}
	if r == nil || !r.Valid || r.Storage.Type.Kind != checker.TypeString && r.Storage.Type.Kind != checker.TypeVariant {
		b.unsupported(node, "unresolved LSet/RSet string storage")
		return
	}
	var replacement ir.ValueID
	if storage := b.checker.GetStorageAtLocation(n.Expression); storage != nil && storage.Addressable && storage.Type.Kind == checker.TypeVariant {
		// Coerce the live Variant directly. Copying a record-valued RHS could
		// invoke a provider or fail allocation before reporting Type mismatch.
		value := b.reference(n.Expression, storage)
		replacement = b.operation(node, ir.OpUnbox, ir.Type{Scalar: ir.String}, ir.MayRaise|ir.ManagesLifetime, value)
	} else {
		replacement = b.conversion(node, b.expression(n.Expression), r.Replacement)
	}
	// The width is the one after the evaluation of the right-hand side.
	ref := b.statementTarget(n.Target, r.Storage)
	width := b.stringStorageWidth(node, ref)
	if b.types[ref].Scalar == ir.FixedString && node.Kind != ast.KindRSetStatement {
		// Fixed assignment, LSet and caller copyback share the same exact-width
		// conversion. No intermediate dynamically allocated alignment result.
		b.writeReference(node, ref, replacement)
		return
	}
	op := ir.OpLSetString
	if node.Kind == ast.KindRSetStatement {
		op = ir.OpRSetString
	}
	aligned := b.operation(node, op, ir.Type{Scalar: ir.String}, ir.MayRaise|ir.ManagesLifetime, replacement, width)
	valueType := b.types[ref]
	valueType.Form = ir.Value
	b.writeReference(node, ref, b.coerce(node, aligned, valueType))
}
