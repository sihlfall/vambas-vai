package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
)

// Select native owners before evaluating either side. Generic formals, proxies
// and interface accessors retain their existing conversion/publication paths.
func (b *procedureBuilder) owningVariantSetStorage(n *ast.Node, s *checker.Storage) bool {
	if s == nil || s.Type.Kind != checker.TypeVariant {
		return false
	}
	if b.isRecordField(s) {
		return true
	}
	if b.isClassField(s) {
		return b.interfaceFields[s.Symbol] == nil || s.Receiver == nil && s.WithTarget == nil
	}
	if s.Kind == checker.StorageArrayElement {
		if s.Resolution == nil || s.Resolution.Prefix != nil {
			return false
		}
		base := b.checker.GetStorageAtLocation(s.Resolution.Target)
		if base == nil || base.Type.Kind != checker.TypeArray {
			return false
		}
		if b.isRecordField(base) {
			return true
		}
		if b.isClassField(base) {
			return b.interfaceFields[base.Symbol] == nil || base.Receiver == nil && base.WithTarget == nil
		}
		if base.Kind != checker.StorageVariable {
			return false
		}
		id := b.storage(n, base)
		if id == 0 {
			return false
		}
		slot := b.procedure.Slots[id-1]
		return !slot.ByRef && !slot.ParamArray
	}
	if s.Kind != checker.StorageVariable {
		return false
	}
	id := b.storage(n, s)
	return id != 0 && !b.procedure.Slots[id-1].ByRef
}

// These are the measured VB6 P-code sequences on MSVBVM60 6.00.8176 with
// OleAut32 6.1.7601.17514 under Wine. The static RHS carrier selects ordering;
// coercing a Variant RHS to Object must not turn it into the Object-RHS case.
func (b *procedureBuilder) variantSetAssignment(n, target, rhs *ast.Node, storage *checker.Storage) bool {
	if !b.owningVariantSetStorage(n, storage) {
		return false
	}
	variantRHS := b.checker.GetTypeAtLocation(rhs).Kind == checker.TypeVariant
	incoming := b.variantSetSource(n, rhs, variantRHS)
	ref := b.reference(target, storage)
	if !b.owningVariantReference(ref) {
		b.unsupported(n, "Variant Set destination without a known native owner")
		return true
	}
	if variantRHS {
		// The live old header stays visible until retirement completes. Only
		// the final consuming installation publishes the prepared Variant.
		b.retireAndInstall(n, ref, incoming)
		return true
	}
	// An existing Object remains live for exchange. Other payloads retire
	// here, including rejecting an initially locked array before publication.
	status := b.operation(n, ir.OpPrepareObjectExchange, ir.Type{Scalar: ir.RetireStatus}, ir.MayRaise|ir.WritesStorage|ir.ManagesLifetime|ir.WritesAmbientErr, ref)
	b.operation(n, ir.OpRequireUnlocked, ir.Type{Scalar: ir.Void}, ir.MayRaise, status)
	b.exchangeObject(n, ref, incoming)
	return true
}

// A Variant Set copy accepts UNKNOWN as a value, preserving its tag and owning
// one independent reference. Set into an Object still uses object extraction,
// which rejects UNKNOWN (Excel x64 variant-types reference collection).
func (b *procedureBuilder) variantSetSource(n, rhs *ast.Node, variantRHS bool) ir.ValueID {
	incoming := b.objectExpression(rhs)
	if variantRHS && b.types[incoming].Scalar == ir.Variant {
		return b.operation(n, ir.OpPrepareVariantSet, ir.Type{Scalar: ir.Variant}, ir.MayRaise|ir.ManagesLifetime|ir.CallsExternal, incoming)
	}
	incoming = b.coerce(n, incoming, ir.Type{Scalar: ir.Object})
	if variantRHS {
		incoming = b.coerce(n, incoming, ir.Type{Scalar: ir.Variant})
	}
	return incoming
}
