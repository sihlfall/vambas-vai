package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/compat"
	"sihlfall.ch/vambas-vai/ir"
)

// Keep element locks and expression owners alive through the consuming
// statement. Raw addresses must never point at a boxed/coerced copy of storage.
func (b *procedureBuilder) rawArgumentReference(a *checker.ArgumentBinding) ir.ValueID {
	s := a.Storage
	dynamic := b.variantElement(s)
	var ref ir.ValueID
	if !a.ForcedValue && s != nil && (s.Addressable || dynamic) {
		ref = b.reference(a.Expression, s)
		if _, accessor := b.interfaceReferences[ref]; accessor {
			b.unsupported(a.Expression, "raw memory access through an interface accessor")
			return 0
		}
	} else {
		ref = b.argumentTemporary(a.Expression, b.expression(a.Expression), "$pointer.value")
	}
	return ref
}

func (b *procedureBuilder) moveMemoryCall(n *ast.Node, r *checker.CallResolution) ir.ValueID {
	args := make([]ir.ValueID, 3)
	for _, a := range r.Arguments { // Evaluate in source order, including named arguments.
		var value ir.ValueID
		if a.ParameterIndex == 2 {
			value = b.conversion(a.Expression, b.expression(a.Expression), a.Conversion)
			value = b.coerce(a.Expression, value, ir.Type{Scalar: ir.LongPtr})
		} else if a.ExternalByVal || !a.Parameter.IsByRef() {
			value = b.coerce(a.Expression, b.expression(a.Expression), ir.Type{Scalar: ir.LongPtr})
		} else {
			ref := b.rawArgumentReference(a)
			value = b.operation(a.Expression, ir.OpVarPtr, ir.Type{Scalar: ir.LongPtr}, 0, ref)
		}
		args[a.ParameterIndex] = value
	}
	return b.operation(n, ir.OpMoveMemory, ir.Type{Scalar: ir.Void}, ir.WritesStorage, args...)
}

func (b *procedureBuilder) hostImportCall(n *ast.Node, r *checker.CallResolution, intrinsic compat.Intrinsic) ir.ValueID {
	args := make([]ir.ValueID, len(r.Arguments))
	for _, a := range r.Arguments {
		var value ir.ValueID
		if intrinsic == compat.Sleep || intrinsic == compat.AnsiStringLength || intrinsic == compat.ZeroMemory && a.ParameterIndex == 1 {
			value = b.conversion(a.Expression, b.expression(a.Expression), a.Conversion)
			if intrinsic != compat.Sleep {
				value = b.coerce(a.Expression, value, ir.Type{Scalar: ir.LongPtr})
			}
		} else if intrinsic == compat.ZeroMemory {
			if a.ExternalByVal || !a.Parameter.IsByRef() {
				value = b.coerce(a.Expression, b.expression(a.Expression), ir.Type{Scalar: ir.LongPtr})
			} else {
				value = b.operation(a.Expression, ir.OpVarPtr, ir.Type{Scalar: ir.LongPtr}, 0, b.rawArgumentReference(a))
			}
		} else {
			var ref ir.ValueID
			if a.Mode == checker.ArgumentReference {
				ref = b.reference(a.Expression, a.Storage)
			} else {
				ref = b.argumentTemporary(a.Expression, b.conversion(a.Expression, b.expression(a.Expression), a.Conversion), "$clock.argument")
			}
			value = b.operation(a.Expression, ir.OpVarPtr, ir.Type{Scalar: ir.LongPtr}, 0, ref)
		}
		args[a.ParameterIndex] = value
	}
	op, scalar, effects := ir.OpZeroMemory, ir.Void, ir.WritesStorage
	switch intrinsic {
	case compat.AnsiStringLength:
		op, scalar, effects = ir.OpAnsiStringLength, ir.Long, 0
	case compat.PerformanceCounter:
		op, scalar, effects = ir.OpPerformanceCounter, ir.Long, ir.WritesStorage|ir.ReadsClock|ir.WritesAmbientErr
	case compat.PerformanceFrequency:
		op, scalar, effects = ir.OpPerformanceFrequency, ir.Long, ir.WritesStorage|ir.ReadsClock|ir.WritesAmbientErr
	case compat.LocalSystemTime:
		op, effects = ir.OpLocalSystemTime, ir.WritesStorage|ir.ReadsClock|ir.MayRaise
	case compat.Sleep:
		op, effects = ir.OpSleep, ir.MayRaise|ir.CallsExternal
	}
	return b.operation(n, op, ir.Type{Scalar: scalar}, effects, args...)
}
