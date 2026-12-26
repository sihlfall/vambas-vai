package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"unicode/utf16"
)

func (b *procedureBuilder) callByName(n *ast.Node, r *checker.CallResolution) ir.ValueID {
	args := make([]ir.ValueID, 3)
	var tokens []ir.ValueID
	var copyBacks []argumentCopyBack
	for argumentIndex, arg := range r.Arguments {
		var value ir.ValueID
		if arg.ParamArrayIndex >= 0 {
			// Class-typed storage: an Object temporary, as for compiled calls.
			if arg.Mode == checker.ArgumentCopyBack && arg.Storage.Type.Kind == checker.TypeClass {
				object, view := b.objectVariantArgument(arg)
				copyBacks = append(copyBacks, argumentCopyBack{conversion: arg.CopyBack, node: arg.Expression, object: &object})
				args = append(args, view)
				continue
			}
			if !arg.ForcedValue && arg.Storage != nil && arg.Storage.Addressable && arg.Storage.Type.Kind == checker.TypeString && arg.Storage.Type.StringLength != 0 {
				destination, temporary := b.fixedStringArgument(arg.Expression, arg.Storage)
				tokens = append(tokens, b.referenceTokens[destination]...)
				copyBacks = append(copyBacks, argumentCopyBack{destination: destination, temporary: temporary, node: arg.Expression, fixedString: true})
				value = b.variantReference(arg.Expression, temporary)
			}
			if value == 0 && !arg.ForcedValue && arg.Mode == checker.ArgumentReference {
				t := b.scalar(arg.Expression, arg.Storage.Type, false)
				t.Form = ir.Reference
				if ir.CallBorrowReferenceSource(t) {
					ref := b.reference(arg.Expression, arg.Storage)
					value = b.operation(arg.Expression, ir.OpCallBorrowReference, ir.Type{Scalar: ir.BorrowedVariantHeader}, 0, ref)
				}
			}
			// Reuse checked ParamArray bindings: typed references, forced values,
			// Missing and element locks must survive until invocation completes.
			if value == 0 && arg.Expression != nil && (arg.Mode == checker.ArgumentValue || arg.Mode == checker.ArgumentTemporary) {
				kind := b.checker.GetTypeAtLocation(arg.Expression).Kind
				if kind == checker.TypeClass || kind == checker.TypeObject {
					value = b.coerce(arg.Expression, b.objectExpression(arg.Expression), ir.Type{Scalar: ir.Variant})
				}
			}
			if value == 0 && arg.ForcedValue {
				value = b.comVariantValue(r, argumentIndex)
			}
			if value == 0 {
				value = b.paramArrayArgument(n, arg)
			}
			args = append(args, value)
			continue
		}
		if arg.ParameterIndex == 0 {
			// Snapshot the Object reference before evaluating later arguments;
			// its default member is never selected during receiver preparation.
			value = b.coerce(arg.Expression, b.objectExpression(arg.Expression), ir.Type{Scalar: ir.Object})
		} else {
			value = b.conversion(arg.Expression, b.expression(arg.Expression), arg.Conversion)
		}
		args[arg.ParameterIndex] = value
	}
	result := b.operation(n, ir.OpCallByName, ir.Type{Scalar: ir.Variant}, ir.MayRaise|ir.ManagesLifetime|ir.WritesStorage|ir.CallsExternal, args...)
	b.copyBackArguments(copyBacks)
	for i := len(tokens) - 1; i >= 0; i-- {
		b.operation(n, ir.OpReleaseElement, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, tokens[i])
	}
	return result
}

func (b *procedureBuilder) captureInvocation(n *ast.Node, value ir.ValueID) ir.ValueID {
	if b.types[value].Scalar != ir.Variant {
		value = b.coerce(n, value, ir.Type{Scalar: ir.Variant})
	}
	return b.operation(n, ir.OpInvocationCapture, ir.Type{Scalar: ir.InvocationCapture}, ir.MayRaise|ir.ManagesLifetime, value)
}

// fieldOfObject reports whether n is a public field that is reached through an
// object, such as c.F, Me.F or .F. The field F inside its class is a variable.
func (b *procedureBuilder) fieldOfObject(n *ast.Node) bool {
	if n == nil || n.Kind != ast.KindPropertyAccessExpression {
		return false
	}
	symbol := b.checker.GetSymbolAtLocation(n)
	return symbol != nil && b.classFields[symbol].class != 0
}

func (b *procedureBuilder) dynamicInvoke(n *ast.Node, r *checker.CallResolution, receiver ir.ValueID) ir.ValueID {
	member := ""
	var tokens []ir.ValueID
	target := r.Target
	with := r.WithTarget
	var base *ast.Node
	if target != nil && target.Kind == ast.KindPropertyAccessExpression {
		m := target.AsPropertyAccessExpression()
		if with == nil {
			with = m.WithTarget
		}
		base = m.Expression
		if m.OperatorToken.Kind == ast.KindDOT {
			member = m.Name.AsIdentifier().Text
		}
	} else {
		base = target
	}
	if target != nil && r.Receiver == target {
		storage := b.checker.GetStorageAtLocation(target)
		if b.isRecordField(storage) || b.isClassField(storage) || target == n && b.recordObject(target) != nil {
			// Applying a known Variant/Object field indexes/invokes the field's
			// value. Its containing record is not a late-bound object receiver.
			base, member, with = target, "", nil
		}
	}
	if receiver == 0 && r.Prefix == nil {
		receiver = b.capturedObjectReceiver(n, with)
	}
	// Only the receiver decides whether an argument can be an array index. It is
	// evaluated after the arguments, but its type is known before.
	object := ir.IsObject(b.types[receiver])
	storage := false // An object variable or field whose default member n calls.
	if receiver == 0 {
		if r.Prefix != nil {
			member = "" // Assign the default member of the getter's result.
			object = r.Prefix.ResultType.Kind == checker.TypeObject || r.Prefix.ResultType.Kind == checker.TypeClass
		} else if base == nil {
			b.unsupported(n, "unresolved invocation receiver")
			return 0
		} else {
			symbol := b.checker.GetSymbolAtLocation(base)
			variable := symbol != nil && symbol.Flags&ast.SymbolFlagsFunctionScopedVariable != 0
			storage = base == n && (variable || b.recordObject(base) != nil)
			kind := b.checker.GetTypeAtLocation(base).Kind
			object = storage || kind == checker.TypeObject || kind == checker.TypeClass
		}
	}
	call := &comCall{b: b, n: n, mayIndexArray: !object && member == ""}
	// An index of a value that is no object raises 13, but v!k raises 424.
	call.indexed = call.mayIndexArray && len(r.Arguments) != 0 && (r.Arguments[0].StringValue == nil || r.Prefix != nil)
	var args []ir.ValueID
	var names []string
	forced := n.Kind == ast.KindCallExpression && n.AsCallExpression().HasParentheses && n.Parent != nil && n.Parent.Kind == ast.KindCallStatement && n.Parent.AsCallStatement().CallKeyword == nil && len(r.Arguments) == 1
	assignment := directAssignment(n)
	// Whether later evaluations can change a variable from which an argument
	// borrows its value.
	changing := base != nil && b.runsCode(base) || r.Prefix != nil || b.argumentsRunCode(r) ||
		assignment != nil && b.runsCode(assignment.AsLetStatement().RExpression)
	for argumentIndex, arg := range r.Arguments { // Named arguments, too, keep the source order.
		name := ""
		if arg.Argument != nil && arg.Argument.Kind == ast.KindNamedArgument {
			name = arg.Argument.AsNamedArgument().Name.AsIdentifier().Text
		}
		var header ir.ValueID
		if arg.StringValue != nil {
			header = call.value(n, b.stringLiteral(n, utf16.Encode([]rune(*arg.StringValue)), false))
		} else if arg.Expression == nil || arg.Expression.Kind == ast.KindOmittedExpression {
			value := b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: ir.Type{Scalar: ir.Variant}, Integer: 2, Source: source(n)})
			header = call.value(n, value)
		} else {
			storage := b.checker.GetStorageAtLocation(arg.Expression)
			if !forced && !arg.ForcedValue && storage != nil && (storage.Variable() || b.variantElement(storage)) {
				if storage.Type.Kind == checker.TypeString && storage.Type.StringLength != 0 {
					var owners []ir.ValueID
					header, owners = call.fixed(arg.Expression, storage)
					tokens = append(tokens, owners...)
				} else {
					ref := b.reference(arg.Expression, storage)
					tokens = append(tokens, b.referenceTokens[ref]...)
					if auto := b.autoReferences[ref]; auto.class != 0 || auto.builtin != 0 {
						b.readReference(arg.Expression, ref)
					}
					declared := b.checker.GetTypeAtLocation(arg.Expression)
					header = call.reference(arg.Expression, ref, b.classes[declared.Symbol], int64(virtualClass(declared.Symbol)))
				}
			} else if inner := ast.SkipParentheses(arg.Expression); inner != nil && (forced || arg.ForcedValue || arg.Expression.Kind == ast.KindParenthesizedExpression) && b.checker.GetTypeAtLocation(inner).Kind == checker.TypeString {
				storage := b.checker.GetStorageAtLocation(inner)
				if !changing && storage != nil && storage.Addressable && storage.Type.StringLength == 0 {
					ref := b.reference(inner, storage)
					header = call.value(arg.Expression, ref)
				} else {
					header = call.value(arg.Expression, b.expression(arg.Expression))
				}
			} else {
				value := ir.ValueID(0)
				if !changing {
					value = b.comVariantValue(r, argumentIndex)
				}
				if value == 0 {
					value = b.expression(arg.Expression)
				}
				header = call.value(arg.Expression, value)
			}
		}
		args = append(args, header)
		names = append(names, name)
	}
	kind := ir.InvokeMethod | ir.InvokeGet
	if n.Parent != nil && n.Parent.Kind == ast.KindCallStatement {
		kind = ir.InvokeMethod | ir.InvokeDiscard
	}
	setValue := ir.ValueID(0)
	// A member receives the object itself. Only an array element takes its
	// default value, as a variable does:
	// llvm/audits/object-values/2026-12-24-vb6-wine-late-let.
	arrayValue := false
	if assignment != nil && assignment.Kind == ast.KindSetStatement {
		kind = ir.InvokeSet
		setValue = b.coerce(assignment, b.objectExpression(assignment.AsLetStatement().RExpression), ir.Type{Scalar: ir.Object})
		setValue = b.coerce(assignment, setValue, ir.Type{Scalar: ir.Variant})
	} else if assignment != nil {
		kind = ir.InvokeLet
		if n.Kind == ast.KindCallExpression && member != "" {
			kind |= ir.InvokeParentheses
		}
		rhs := assignment.AsLetStatement().RExpression
		setValue = b.coerce(assignment, b.expression(rhs), ir.Type{Scalar: ir.Variant})
		levels := b.checker.ParenthesisDefaults(rhs)
		field := b.fieldOfObject(target)
		if field {
			levels++ // So does a public field that is reached through an object.
		}
		if levels != 0 {
			setValue = b.objectValue(assignment, setValue, levels)
		}
		arrayValue = !field && call.mayIndexArray
	}
	if receiver == 0 && r.Prefix != nil {
		receiver = b.resolvedCall(n, r.Prefix, 0)
	} else if receiver == 0 && storage {
		receiver = b.objectReceiver(n, base, nil)
	} else if receiver == 0 {
		location := b.checker.GetStorageAtLocation(base)
		copied := assignment != nil && b.fieldOfObject(base)
		if b.checker.GetTypeAtLocation(base).Kind == checker.TypeVariant && location != nil && !copied && (location.Addressable || b.variantElement(location)) {
			// v(1)(0) = x applies to the element v(1) itself, not to a copy
			// of it, so a nested array or element object observes the write.
			receiver = b.reference(base, location)
			tokens = append(tokens, b.referenceTokens[receiver]...)
		} else {
			receiver = b.objectExpression(base)
		}
	}
	if !ir.IsObject(b.types[receiver]) {
		if object {
			b.unsupported(n, "receiver without an object type")
			return 0
		}
		receiver = b.captureInvocation(n, receiver)
	}
	if arrayValue {
		setValue = b.operation(assignment, ir.OpObjectValue, ir.Type{Scalar: ir.Variant}, ir.MayRaise|ir.ManagesLifetime|ir.WritesStorage, setValue, receiver)
	}
	if assignment != nil {
		args = append(args, call.value(assignment, setValue))
		names = append(names, "\x01value")
	}
	result := call.invoke(receiver, member, b.classes[r.DispatchClass], 0, kind, args, names)
	for i := len(tokens) - 1; i >= 0; i-- {
		b.operation(n, ir.OpReleaseElement, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, tokens[i])
	}
	if assignment == nil && b.types[receiver].Scalar == ir.InvocationCapture && b.codeAround(n) {
		// v(1) & F() keeps no lock on v, so F can assign a new array to v.
		b.operation(n, ir.OpReleaseElement, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, receiver)
	}
	return result
}

// variantElement reports whether reference can address s as an element of a
// Variant application, such as v(1) within v(1)(0), without evaluating a copy.
// Named members on late-bound receivers are values, even when their result
// type is Variant. Known Variant fields remain addressable array bases.
func (b *procedureBuilder) variantElement(s *checker.Storage) bool {
	if s == nil || s.Kind != checker.StorageDynamic {
		return false
	}
	r := s.Resolution
	if r == nil || !r.Valid || r.Prefix != nil || len(r.Arguments) == 0 || r.Target == nil {
		return false
	}
	if b.checker.GetTypeAtLocation(r.Target).Kind != checker.TypeVariant {
		return false
	}
	for _, arg := range r.Arguments {
		if arg.Expression == nil || arg.StringValue != nil || arg.Argument.Kind == ast.KindNamedArgument || arg.Expression.Kind == ast.KindOmittedExpression {
			return false
		}
	}
	if b.fieldOfObject(r.Target) {
		return false // o.F is a property, so an array in it is a copy.
	}
	target := b.checker.GetStorageAtLocation(r.Target)
	return target != nil && (target.Addressable && target.Kind != checker.StorageDynamic || b.variantElement(target))
}

// statementTarget returns the storage to which a statement such as Mid or Input #
// writes.
func (b *procedureBuilder) statementTarget(n *ast.Node, s *checker.Storage) ir.ValueID {
	if s.Kind == checker.StorageDynamic && !b.variantElement(s) {
		// The array in o.F(1) is a copy, because o.F is a property.
		return b.argumentTemporary(n, b.coerce(n, b.expression(n), ir.Type{Scalar: ir.Variant}), "$statement.target")
	}
	return b.reference(n, s)
}

func directAssignment(n *ast.Node) *ast.Node {
	if n.Parent != nil && (n.Parent.Kind == ast.KindLetStatement || n.Parent.Kind == ast.KindSetStatement) && n.Parent.AsLetStatement().LExpression == n {
		return n.Parent
	}
	return nil
}

// Borrow a record payload only while evaluation and earlier conversions cannot
// replace its owner. More complex expressions retain owned snapshots until
// their parent/snapshot lifetimes have reference evidence.
func (b *procedureBuilder) comVariantValue(r *checker.CallResolution, index int) ir.ValueID {
	arg := r.Arguments[index]
	expression := ast.SkipParentheses(arg.Expression)
	if expression == nil || expression.Kind != ast.KindIdentifier {
		return 0
	}
	storage := b.checker.GetStorageAtLocation(expression)
	if storage == nil || !storage.Addressable || storage.Type.Kind != checker.TypeVariant {
		return 0
	}
	for i, other := range r.Arguments {
		if i == index || other.Expression == nil || arg.ParamArrayIndex >= 0 && other.ParamArrayIndex < 0 {
			continue
		}
		node := ast.SkipParentheses(other.Expression)
		switch node.Kind {
		case ast.KindNumericLiteral, ast.KindStringLiteral, ast.KindOmittedExpression:
			continue
		case ast.KindIdentifier:
			actual := b.checker.GetStorageAtLocation(node)
			if actual == nil || !actual.Addressable {
				return 0
			}
			if actual.Type.Kind == checker.TypeClass || actual.Type.Kind == checker.TypeObject || actual.Type.Kind == checker.TypeArray || actual.Type.Kind == checker.TypeVariant && (actual.Symbol != storage.Symbol || actual.Symbol == nil) {
				return 0
			}
		default:
			return 0
		}
	}
	ref := b.reference(expression, storage)
	in := ir.Instruction{
		Op: ir.OpPrepareCallValue, Type: ir.ResultOf(ir.Type{Scalar: ir.Variant}), Args: []ir.ValueID{ref},
		Effects: ir.MayRaise | ir.ManagesLifetime | ir.CallsExternal, Source: source(arg.Expression),
	}
	if _, ok := b.checker.GetArgumentDefault(arg.Expression); ok {
		in.Integer = 1
		in.Effects |= ir.WritesStorage
	}
	owner := b.managedInstruction(arg.Expression, in)
	return b.operation(arg.Expression, ir.OpCallValueHeader, ir.Type{Scalar: ir.BorrowedVariantHeader}, 0, owner)
}
