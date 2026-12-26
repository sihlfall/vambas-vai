package lowering

import (
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func fixedString(annotation *ast.Node) bool {
	return annotation != nil && annotation.Kind == ast.KindTypeReference && annotation.AsTypeReference().Length != nil
}

// Keep the captured destination and its element locks alive through copyback.
// The temporary is always a dynamic String, even for a Variant formal.
func (b *procedureBuilder) fixedStringArgument(n *ast.Node, storage *checker.Storage) (ir.ValueID, ir.ValueID) {
	destination := b.reference(n, storage)
	b.protectReference(n, destination)
	input := b.stringSnapshot(n, destination)
	return destination, b.argumentTemporary(n, input, "$fixed.string.argument")
}

// Snapshot without releasing a captured destination's element lock: copyback
// still owns that reference. Fixed storage is read as its exact inline type.
func (b *procedureBuilder) stringSnapshot(n *ast.Node, reference ir.ValueID) ir.ValueID {
	t := b.types[reference]
	t.Form = ir.Value
	effects := ir.MayRaise
	if ir.Managed(t) {
		effects |= ir.ManagesLifetime
	}
	value := b.operation(n, ir.OpReadReference, t, effects, reference)
	return b.coerce(n, value, ir.Type{Scalar: ir.String})
}

func (b *procedureBuilder) copyBackString(n *ast.Node, destination, temporary ir.ValueID) {
	value := b.readReference(n, temporary)
	b.writeReference(n, destination, value)
}

func (b *procedureBuilder) stringStorageWidth(n *ast.Node, ref ir.ValueID) ir.ValueID {
	if t := b.types[ref]; t.Scalar == ir.FixedString {
		return b.literal(n, ir.Type{Scalar: ir.Long}, int64(t.StringLength))
	}
	if b.types[ref].Scalar == ir.Variant {
		text := b.operation(n, ir.OpUnbox, ir.Type{Scalar: ir.String}, ir.MayRaise|ir.ManagesLifetime, ref)
		return b.operation(n, ir.OpLen, ir.Type{Scalar: ir.Long}, 0, text)
	}
	return b.operation(n, ir.OpAlignWidth, ir.Type{Scalar: ir.Long}, ir.MayRaise, ref)
}

func (b *procedureBuilder) stringLiteral(n *ast.Node, units []uint16, null bool) ir.ValueID {
	op := ir.OpStringLiteral
	if null {
		op = ir.OpNullString
	}
	literal := b.emit(ir.Instruction{Op: op, Type: ir.Type{Scalar: ir.StringLiteral}, Units: units, Source: source(n)})
	return b.coerce(n, literal, ir.Type{Scalar: ir.String})
}

func (b *procedureBuilder) stringPointer(n *ast.Node, r *checker.CallResolution) ir.ValueID {
	result, tokens := b.stringPointerArgument(n, r.Arguments[0])
	for i := len(tokens) - 1; i >= 0; i-- {
		b.operation(n, ir.OpReleaseElement, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, tokens[i])
	}
	return result
}

func (b *procedureBuilder) stringPointerArgument(n *ast.Node, a *checker.ArgumentBinding) (ir.ValueID, []ir.ValueID) {
	s := b.checker.GetStorageAtLocation(a.Expression)
	var ref ir.ValueID
	dynamic := b.variantElement(s)
	// Observe the caller's storage, including a Variant's existing BSTR. An
	// ordinary value load would copy the String or Variant's BSTR first.
	if !a.ForcedValue && s != nil && (s.Addressable || dynamic) && (s.Type.Kind == checker.TypeString || s.Type.Kind == checker.TypeVariant) {
		ref = b.reference(a.Expression, s)
	} else {
		value := b.conversion(a.Expression, b.expression(a.Expression), a.Conversion)
		ref = b.argumentTemporary(a.Expression, value, "$strptr.value")
	}
	view := ref
	if b.types[ref].Scalar != ir.String && b.types[ref].Scalar != ir.FixedString {
		view = b.variantReference(a.Expression, ref)
	}
	// Non-String Variants may need a String conversion. Keep its owner in a
	// managed slot through the surrounding expression/call, including errors.
	temporary := b.argumentTemporary(n, b.stringLiteral(n, nil, true), "$strptr.conversion")
	result := b.operation(n, ir.OpStrPtr, ir.Type{Scalar: ir.LongPtr}, ir.MayRaise|ir.WritesStorage|ir.ManagesLifetime, view, temporary)
	return result, b.referenceTokens[view]
}

// Const evaluation is required by the language, independently of optimization.
// Keep it bounded and limited to checked String constants; calls/coercions remain
// unsupported rather than accidentally becoming a second VBA evaluator.
func (l *lowerer) constantString(n *ast.Node, depth int) ([]uint16, bool, bool) {
	if n == nil || depth > 256 {
		return nil, false, false
	}
	// Ambient literal initializers have no source owner and need no file walk.
	if n.Kind == ast.KindStringLiteral {
		return utf16.Encode([]rune(n.AsStringLiteral().Text)), false, true
	}
	if l.checker.GetTypeAtLocation(n).Kind != checker.TypeString {
		return nil, false, false
	}
	switch n.Kind {
	case ast.KindParenthesizedExpression:
		return l.constantString(n.AsParenthesizedExpression().Inner, depth+1)
	case ast.KindIdentifier, ast.KindPropertyAccessExpression:
		s := l.checker.GetSymbolAtLocation(n)
		if s == nil || !ast.IsConstantSymbol(s) || s.ValueDeclaration == nil || s.ValueDeclaration.Kind != ast.KindVariableDeclaration {
			return nil, false, false
		}
		if s.Library == stdlib.NullString {
			return nil, true, true
		}
		if units, ok := l.checker.GetFixedStringConstantValue(s); ok {
			return units, false, true
		}
		return l.constantString(s.ValueDeclaration.AsVariableDeclaration().Initializer, depth+1)
	case ast.KindBinaryExpression:
		e := n.AsBinaryExpression()
		if e.OperatorToken.Kind != ast.KindAMPERSAND && e.OperatorToken.Kind != ast.KindPLUS {
			return nil, false, false
		}
		a, _, okA := l.constantString(e.Left, depth+1)
		b, _, okB := l.constantString(e.Right, depth+1)
		if !okA || !okB || len(a)+len(b) > 1<<20 {
			return nil, false, false
		}
		return append(append([]uint16(nil), a...), b...), false, true
	}
	return nil, false, false
}

func (l *lowerer) constantDeclarations(n *ast.Node) {
	for _, d := range nodes(n.AsVariableStatement().DeclarationList.AsVariableDeclarationList().Declarations) {
		decl := d.AsVariableDeclaration()
		t := l.checker.GetTypeOfSymbol(d.Symbol)
		l.scalar(d, t, false)
		if t.StringLength != 0 {
			continue // The checker evaluated the value at its declared width.
		}
		_, _, text := l.constantString(decl.Initializer, 0)
		_, number := l.checker.GetNumericConstantValue(d.Symbol)
		empty := t.Kind == checker.TypeVariant && l.constantEmpty(decl.Initializer, 0)
		if !text && !number && !empty {
			l.unsupported(d, "unsupported Const expressions")
		}
	}
}

func (b *procedureBuilder) lengthCall(n *ast.Node, r *checker.CallResolution) ir.ValueID {
	a := r.Arguments[0]
	kind := r.Signature.Declaration.Symbol.Library
	argumentKind := b.checker.GetTypeAtLocation(a.Expression).Kind
	if argumentKind == checker.TypeStructure {
		var value ir.ValueID
		if s := b.checker.GetStorageAtLocation(a.Expression); s != nil && s.Addressable {
			value = b.reference(a.Expression, s)
		} else {
			value = b.expression(a.Expression)
		}
		op := ir.OpStaticLen
		if kind == stdlib.LenB {
			op = ir.OpStaticLenB
		}
		length := b.operation(n, op, ir.Type{Scalar: ir.Long}, 0, value)
		for i := len(b.referenceTokens[value]) - 1; i >= 0; i-- {
			b.operation(n, ir.OpReleaseElement, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, b.referenceTokens[value][i])
		}
		return length
	}
	size := checker.NumericStorageBytes(argumentKind)
	numeric := size != 0 || argumentKind == checker.TypeLongPtr
	if numeric && r.ResultType.Kind != checker.TypeVariant {
		// The unqualified intrinsic uses the declared type, even for an array
		// element whose subscript would call code or raise an error.
		result := b.scalar(n, r.ResultType, false)
		if argumentKind == checker.TypeLongPtr {
			return b.operation(n, ir.OpPointerSize, result, 0)
		}
		return b.literal(n, result, size)
	}
	if argumentKind == checker.TypeVariant || argumentKind == checker.TypeObject || argumentKind == checker.TypeClass || numeric {
		op := ir.OpLen
		if kind == stdlib.LenB {
			op = ir.OpLenB
		}
		variant := ir.Type{Scalar: ir.Variant}
		value := b.coerce(a.Expression, b.expression(a.Expression), variant)
		return b.operation(n, op, variant, ir.MayRaise|ir.ManagesLifetime, value)
	}
	if argumentKind != checker.TypeString {
		b.unsupported(n, "Len/LenB of non-String values")
		return 0
	}
	value := b.valueExpression(a.Expression)
	if typ := b.types[value]; typ.Scalar == ir.FixedString {
		n := int64(typ.StringLength)
		if kind == stdlib.LenB {
			n *= 2
		}
		return b.literal(a.Expression, ir.Type{Scalar: ir.Long}, n)
	}
	op, effects := ir.OpLen, ir.Effects(0)
	if kind == stdlib.LenB {
		op, effects = ir.OpLenB, ir.MayRaise
	}
	return b.operation(n, op, ir.Type{Scalar: ir.Long}, effects, value)
}

func (b *procedureBuilder) midCall(n *ast.Node, r *checker.CallResolution) ir.ValueID {
	// Use the typed String operation when source and Length need no runtime
	// Variant policy. Other calls preserve Variant snapshots and Missing,
	// deferring Length coercion until every argument ran.
	fast := false
	for _, argument := range r.Arguments {
		if argument.ParameterIndex == 0 && argument.Expression != nil {
			fast = b.checker.GetTypeAtLocation(argument.Expression).Kind == checker.TypeString
		}
	}
	for _, argument := range r.Arguments {
		if argument.ParameterIndex == 2 && argument.Expression != nil {
			switch b.checker.GetTypeAtLocation(argument.Expression).Kind {
			case checker.TypeByte, checker.TypeBoolean, checker.TypeInteger, checker.TypeLong:
			default:
				fast = false
			}
		}
	}
	if !fast {
		signature, _ := ir.LookupLibraryCall(r.Signature.Declaration.Symbol.Library)
		return b.coerce(n, b.libraryCall(n, r, signature), b.scalar(n, r.ResultType, false))
	}
	args := make([]ir.ValueID, 3)
	for _, argument := range r.Arguments {
		i := argument.ParameterIndex
		if i < 0 || i > 2 {
			b.unsupported(n, "Mid argument form")
			return 0
		}
		if i == 2 && argument.Mode == checker.ArgumentMissing {
			args[i] = b.literal(n, ir.Type{Scalar: ir.Long}, 2147483647)
			continue
		}
		if argument.Expression == nil {
			b.unsupported(n, "Mid argument form")
			return 0
		}
		value := b.expression(argument.Expression)
		if i != 0 {
			value = b.coerce(argument.Expression, value, ir.Type{Scalar: ir.Long})
		}
		args[i] = value
	}
	return b.operation(n, ir.OpMid, ir.Type{Scalar: ir.String}, ir.MayRaise|ir.ManagesLifetime, args...)
}

func (b *procedureBuilder) midAssignment(node *ast.Node) {
	n := node.AsMidAssignmentStatement()
	r := b.checker.GetMidAssignmentResolution(node)
	if r == nil || !r.Valid ||
		(r.Storage.Type.Kind != checker.TypeString && r.Storage.Type.Kind != checker.TypeVariant) {
		b.unsupported(node, "unresolved Mid assignment")
		return
	}
	address := b.statementTarget(n.Target, r.Storage)
	start := b.conversion(n.Start, b.expression(n.Start), r.Start)
	length := ir.ValueID(0)
	if n.Length == nil {
		length = b.literal(node, ir.Type{Scalar: ir.Long}, 2147483647)
	} else {
		length = b.conversion(n.Length, b.expression(n.Length), r.Length)
	}
	// Retain the variable address, not a stale value snapshot, across RHS calls.
	target := address
	variant := r.Storage.Type.Kind == checker.TypeVariant
	// VB6 evaluates the right-hand side before it checks the bounds. With a
	// literal, the order does not matter, and a check in advance allows a fixed
	// String to take the literal without a temporary String.
	literal := !variant && n.Expression.Kind == ast.KindStringLiteral
	if literal {
		b.operation(node, ir.OpMidCheck, ir.Type{Scalar: ir.Void}, ir.MayRaise, target, start, length)
	}
	replacement := b.conversion(node, b.expression(n.Expression), r.Replacement)
	if variant {
		target = b.midVariantString(n.Target, address)
	}
	if !literal {
		b.operation(node, ir.OpMidCheck, ir.Type{Scalar: ir.Void}, ir.MayRaise, target, start, length)
	}
	if b.types[target].Scalar == ir.FixedString {
		replacement = b.coerce(node, replacement, ir.Type{Scalar: ir.StringView})
	}
	b.operation(node, ir.OpMidAssign, ir.Type{Scalar: ir.Void}, ir.MayRaise|ir.WritesStorage|ir.ManagesLifetime, target, start, length, replacement)
	if variant {
		value := b.readReference(n.Target, target)
		b.writeReference(node, address, b.coerce(node, value, ir.Type{Scalar: ir.Variant}))
	}
}

func (b *procedureBuilder) midVariantString(n *ast.Node, address ir.ValueID) ir.ValueID {
	var value ir.ValueID
	if _, accessor := b.interfaceReferences[address]; accessor {
		value = b.readReference(n, address)
	} else {
		// The destination remains live through the final write, including when
		// evaluating the RHS can resize an array containing the target.
		value = b.operation(n, ir.OpReadReference, ir.Type{Scalar: ir.Variant}, ir.MayRaise|ir.ManagesLifetime, address)
	}
	text := b.coerce(n, value, ir.Type{Scalar: ir.String})
	return b.argumentTemporary(n, text, "$mid.target")
}
