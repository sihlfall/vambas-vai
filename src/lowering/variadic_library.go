package lowering

import (
	"slices"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (b *procedureBuilder) variadicLibraryCall(n *ast.Node, r *checker.CallResolution, signature ir.LibrarySignature) ir.ValueID {
	args := make([]ir.ValueID, signature.Arity)
	var prepareIndex func()
	if r.Signature.Declaration.Symbol.Library == stdlib.Array {
		lower := 0
		if r.Target.Kind == ast.KindIdentifier {
			lower = ast.SourceFileOf(n).OptionBase
		}
		args[0] = b.literal(n, ir.Type{Scalar: ir.Long}, int64(lower))
	}
	// The array of values takes over variables at the end.
	late := make(map[int]ir.ValueID)
	arguments := slices.Clone(r.Arguments)
	runs := slices.ContainsFunc(arguments, func(a *checker.ArgumentBinding) bool { return a.ParamArrayIndex >= 0 && b.runsCode(a.Expression) })
	if len(arguments) > 1 && runs && arguments[0].ParamArrayIndex < 0 {
		b.evaluateCalls(arguments[0])
		arguments = append(arguments[1:], arguments[0]) // The index of Choose.
	}
	for i, a := range arguments {
		var value ir.ValueID
		if a.Mode == checker.ArgumentMissing {
			value = b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: ir.Type{Scalar: ir.Variant}, Integer: 2, Source: source(n)})
		} else if a.ParamArrayIndex >= 0 {
			// Library ParamArrays own value snapshots, not the writable aliases
			// used for native procedure ParamArrays. Preserve object identity.
			t := b.checker.GetTypeAtLocation(a.Expression)
			condition := r.Signature.Declaration.Symbol.Library == stdlib.Switch && a.ParamArrayIndex%2 == 0
			if (t.Kind == checker.TypeClass || t.Kind == checker.TypeObject) && !condition {
				value = b.objectExpression(a.Expression)
			} else if ref := b.lateElement(a, arguments[i+1:]); ref != 0 {
				late[len(args)] = ref
				args = append(args, 0)
				continue
			} else {
				value = b.expression(a.Expression)
			}
			value = b.coerce(n, value, ir.Type{Scalar: ir.Variant})
		} else {
			value = b.expression(a.Expression)
			if r.Signature.Declaration.Symbol.Library == stdlib.Choose {
				if b.types[value] != (ir.Type{Scalar: ir.Single}) {
					argument, raw := a, value
					prepareIndex = func() { args[argument.ParameterIndex] = b.conversion(argument.Expression, raw, argument.Conversion) }
				}
			} else {
				value = b.conversion(a.Expression, value, a.Conversion)
			}
		}
		if a.ParamArrayIndex >= 0 {
			args = append(args, value)
		} else {
			args[a.ParameterIndex] = value
		}
	}
	for i := range args {
		if ref := late[i]; ref != 0 {
			args[i] = b.coerce(n, b.readReference(n, ref), ir.Type{Scalar: ir.Variant})
		}
	}
	if prepareIndex != nil {
		prepareIndex()
	}
	result := signature.Result
	result.Form = ir.Result
	id := b.emit(ir.Instruction{Op: ir.OpLibraryCall, Library: r.Signature.Declaration.Symbol.Library, Type: result, Args: args, Effects: signature.Effects, Source: source(n)})
	return b.emit(ir.Instruction{Op: ir.OpTry, Type: signature.Result, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
}

// lateElement returns a reference to the variable a if one of the following
// arguments can change it.
func (b *procedureBuilder) lateElement(a *checker.ArgumentBinding, following []*checker.ArgumentBinding) ir.ValueID {
	storage := b.checker.GetStorageAtLocation(a.Expression)
	if storage == nil || !storage.Addressable || storage.Kind != checker.StorageVariable && storage.Kind != checker.StorageArrayElement ||
		len(b.argumentCalls(a.Expression)) != 0 ||
		!slices.ContainsFunc(following, func(arg *checker.ArgumentBinding) bool { return b.runsCode(arg.Expression) }) {
		return 0
	}
	return b.reference(a.Expression, storage)
}
