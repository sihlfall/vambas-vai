package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (l *lowerer) arrayBounds(n *ast.Node) []ir.ArrayBound {
	if n == nil {
		return nil
	}
	var bounds []ir.ArrayBound
	for _, bound := range l.checker.GetArrayBounds(n) {
		bounds = append(bounds, ir.ArrayBound{Lower: bound.Lower, Upper: bound.Upper})
	}
	return bounds
}

func (b *procedureBuilder) reference(n *ast.Node, s *checker.Storage) (result ir.ValueID) {
	if ref, ok := b.earlyReferences[n]; ok {
		delete(b.earlyReferences, n)
		return ref
	}
	defer func() {
		if b.guardedReferences != 0 && result != 0 {
			b.protectReference(n, result)
		}
	}()
	if s != nil {
		if slot := b.captures[s.Node]; slot != 0 {
			return b.withReference(n, slot)
		}
	}
	if b.isRecordField(s) {
		return b.recordFieldReference(n, s)
	}
	if b.isClassField(s) {
		return b.classFieldReference(n, s)
	}
	if s != nil && s.Resolution != nil && s.Resolution.Kind == checker.CallArrayReference {
		return b.arraySourceReference(n, s.Resolution)
	}
	if s != nil && (s.Kind == checker.StorageArrayElement || b.variantElement(s)) {
		r := s.Resolution
		if r == nil || !r.Valid || len(r.Arguments) == 0 {
			b.unsupported(n, "unresolved array element storage")
			return 0
		}
		if r.Prefix == nil && r.WithTarget != nil && !b.isRecordField(b.checker.GetStorageAtLocation(r.Target)) && !b.isClassField(b.checker.GetStorageAtLocation(r.Target)) {
			b.unsupported(n, "unresolved array element storage")
			return 0
		}
		// As for a call, the indices precede the array.
		var indices []ir.ValueID
		if r.Prefix != nil || b.runsCode(r.Target) || b.argumentsRunCode(r) {
			element := r.Prefix != nil && r.Prefix.ResultType.Kind == checker.TypeArray ||
				r.Prefix == nil && b.checker.GetTypeAtLocation(r.Target).Kind == checker.TypeArray
			for _, arg := range r.Arguments {
				if arg.Expression == nil || arg.Expression.Kind == ast.KindOmittedExpression {
					break // Reported below.
				}
				index := b.expression(arg.Expression)
				if element {
					index = b.coerce(arg.Expression, index, ir.Type{Scalar: ir.Long})
				}
				indices = append(indices, index)
			}
		}
		base := b.arraySourceReference(n, r)
		captured := b.types[base].Scalar == ir.Variant
		if captured {
			base = b.captureInvocation(n, base)
		}
		args := []ir.ValueID{base}
		for i, arg := range r.Arguments {
			if arg.Expression == nil || arg.StringValue != nil || arg.Argument.Kind == ast.KindNamedArgument || arg.Expression.Kind == ast.KindOmittedExpression {
				b.unsupported(n, "named/omitted array indices")
				return 0
			}
			var value ir.ValueID
			if i < len(indices) {
				value = indices[i]
			} else {
				value = b.expression(arg.Expression)
			}
			t := ir.Type{Scalar: ir.Long}
			if captured {
				if ir.CaptureIndex(b.types[value]) {
					t = b.types[value]
				} else {
					t = ir.Type{Scalar: ir.Variant}
				}
			}
			args = append(args, b.coerce(arg.Expression, value, t))
		}
		t := b.scalar(n, s.Type, false)
		if b.types[base].Scalar != ir.InvocationCapture {
			t.Form = ir.Reference
			fixed := int64(0)
			if b.referenceFixed[base] {
				fixed = 1
			}
			located := b.emit(ir.Instruction{Op: ir.OpArrayLocateRef, Type: ir.ResultOf(t), Args: args, Effects: ir.MayRaise, Integer: fixed, Source: source(n)})
			ref := b.emit(ir.Instruction{Op: ir.OpTry, Type: t, Args: []ir.ValueID{located}, OnError: ir.Propagate, Source: source(n)})
			array := b.types[base]
			if array.Scalar == ir.ArrayObject && r.Prefix == nil {
				storage := b.checker.GetStorageAtLocation(r.Target)
				// A field of a returned record keeps its declaration even
				// when the array is indexed through a temporary.
				if storage != nil && storage.Symbol != nil && autoNewDeclaration(storage.Symbol.ValueDeclaration) {
					b.setAutoReference(ref, array.Class, array.Builtin)
				}
			}
			if tokens := b.referenceTokens[base]; len(tokens) != 0 {
				b.referenceTokens[ref] = tokens
			}
			if owners := b.referenceObjects[base]; len(owners) != 0 {
				b.referenceObjects[ref] = owners
			}
			return ref
		}
		element := b.operation(n, ir.OpArrayIndex, ir.ElementOf(t), ir.MayRaise|ir.ManagesLifetime, args...)
		t.Form = ir.Reference
		ref := b.emit(ir.Instruction{Op: ir.OpElementRef, Type: t, Args: []ir.ValueID{element}, Source: source(n)})
		if b.referenceTokens == nil {
			b.referenceTokens = make(map[ir.ValueID][]ir.ValueID)
		}
		b.referenceTokens[ref] = append(append([]ir.ValueID(nil), b.referenceTokens[base]...), element)
		if owners := b.referenceObjects[base]; len(owners) > 0 {
			b.referenceObjects[ref] = append([]ir.ValueID(nil), owners...)
		}
		return ref
	}
	slot := b.storage(n, s)
	t := b.scalar(n, s.Type, false)
	t.Form = ir.Reference
	ref := b.emit(ir.Instruction{Op: ir.OpAddress, Type: t, Slot: slot, Source: source(n)})
	if slot != 0 {
		definition := b.procedure.Slots[slot-1]
		if definition.AutoClass != 0 || definition.AutoNew != 0 {
			b.setAutoReference(ref, definition.AutoClass, definition.AutoNew)
		}
	}
	return ref
}

// Typed array results need addressable storage for indexing and ByRef element
// arguments. Evaluate the producer once, after the indices, and use a managed
// statement temporary. Writes affect that result, never the producer's storage.
func (b *procedureBuilder) arraySourceReference(n *ast.Node, r *checker.CallResolution) ir.ValueID {
	if r.Prefix != nil {
		value := b.resolvedCall(n, r.Prefix, 0)
		return b.argumentTemporary(n, value, "$array.result")
	}
	storage := b.checker.GetStorageAtLocation(r.Target)
	if storage != nil && !storage.Addressable && storage.Type.Kind == checker.TypeArray {
		return b.argumentTemporary(n, b.expression(r.Target), "$array.result")
	}
	return b.reference(r.Target, storage)
}

func (b *procedureBuilder) readReference(n *ast.Node, ref ir.ValueID) ir.ValueID {
	if field, ok := b.interfaceReferences[ref]; ok {
		return b.interfaceCall(n, field.accessors[ast.KindGetAccessor], field.receiver)
	}
	t := b.types[ref]
	t.Form = ir.Value
	if auto := b.autoReferences[ref]; auto.class != 0 || auto.builtin != 0 {
		result := t
		result.Form = ir.Result
		id := b.emit(ir.Instruction{Op: ir.OpObjectAutoLoad, Class: auto.class, Integer: int64(auto.builtin), Type: result, Args: []ir.ValueID{ref}, Effects: ir.MayRaise | ir.ManagesLifetime | ir.WritesStorage, Source: source(n)})
		return b.emit(ir.Instruction{Op: ir.OpTry, Type: t, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
	}
	value := b.snapshotReference(n, ref)
	// Once a value snapshot is acquired its array need not remain locked. A
	// ByRef argument keeps the token instead, through later arguments and calls.
	for i := len(b.referenceTokens[ref]) - 1; i >= 0; i-- {
		b.operation(n, ir.OpReleaseElement, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, b.referenceTokens[ref][i])
	}
	return value
}

// snapshotReference reads ref and keeps it usable for a later write.
func (b *procedureBuilder) snapshotReference(n *ast.Node, ref ir.ValueID) ir.ValueID {
	t := b.types[ref]
	t.Form = ir.Value
	effects := ir.MayRaise
	if ir.IntegralStorage(t) {
		effects = 0
	} else if ir.Managed(t) {
		effects |= ir.ManagesLifetime
	}
	value := b.operation(n, ir.OpReadReference, t, effects, ref)
	if t == (ir.Type{Scalar: ir.Variant}) && b.fieldOfObject(n) {
		// c.F hands out a reference to an array as it is, so that writes reach
		// the array. An array in the field itself is copied.
		read := &b.statement.Instructions[len(b.statement.Instructions)-2]
		read.Integer = 1
	}
	return value
}

func (b *procedureBuilder) writeReference(n *ast.Node, ref, value ir.ValueID) {
	if field, ok := b.eventReferences[ref]; ok {
		sourceClass := b.program.Classes[field.Class-1].Fields[field.Field].Class
		if sourceClass != 0 && b.program.Classes[sourceClass-1].COM != nil && b.types[value] != ir.ViewOf(sourceClass) {
			value = b.classOperation(n, ir.OpClassCast, sourceClass, ir.MayRaise|ir.ManagesLifetime, value)
		}
		field.Op, field.Type = ir.OpEventStore, ir.Type{Scalar: ir.Void, Form: ir.Result}
		field.Args = []ir.ValueID{field.Args[0], value}
		field.Effects, field.Source = ir.RaiseEventEffects, source(n)
		id := b.emit(field)
		b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
		return
	}
	if field, ok := b.interfaceReferences[ref]; ok {
		kind := ast.KindLetAccessor
		if ir.IsObject(b.types[value]) || n.Kind == ast.KindSetStatement {
			kind = ast.KindSetAccessor
		}
		callee := field.accessors[kind]
		if callee == 0 {
			b.unsupported(n, "interface field assignment mode")
			return
		}
		b.interfaceCall(n, callee, field.receiver, value)
		return
	}
	if ir.IsObject(b.types[ref]) && ir.ObjectValue(b.types[value]) && b.canMoveObject(value) {
		b.exchangeObject(n, ref, value)
		return
	}
	if n.Kind == ast.KindLetStatement && b.types[ref] == (ir.Type{Scalar: ir.Variant, Form: ir.Reference}) && b.types[value] == (ir.Type{Scalar: ir.Variant}) && b.owningVariantReference(ref) {
		b.retireAndInstall(n, ref, value)
		return
	}
	if t := b.types[value]; t.Scalar == ir.Record && !b.program.Records[t.Record-1].PlainData && b.storeMove(t, value, 1) != 0 {
		b.retireAndInstall(n, ref, value)
		return
	}
	target := b.types[ref]
	target.Form = ir.Value
	if ir.IntegralStorage(target) {
		b.emit(ir.Instruction{Op: ir.OpWriteReference, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{ref, value}, Effects: ir.WritesStorage, Source: source(n)})
		return
	}
	effects := ir.MayRaise | ir.WritesStorage
	if ir.Managed(b.types[value]) {
		effects |= ir.ManagesLifetime
	}
	in := ir.Instruction{Op: ir.OpWriteReference, Type: ir.Type{Scalar: ir.Void, Form: ir.Result}, Args: []ir.ValueID{ref, value}, Effects: effects, Source: source(n)}
	if t := b.types[ref]; t.Scalar == ir.FixedString {
		t.Form = ir.Value
		in.Args[1] = b.coerce(n, value, t)
		in.Effects = ir.MayRaise | ir.WritesStorage
	} else {
		t.Form = ir.Value
		in.Moves = b.storeMove(t, value, 1)
	}
	id := b.emit(in)
	b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
}

func (b *procedureBuilder) arrayDimensions(n *ast.Node, dimensions *ast.NodeList) []ir.ValueID {
	var bounds []ir.ValueID
	for _, bound := range dimensions.Nodes {
		d := bound.AsArrayDimension()
		lower := ir.ValueID(0)
		if d.LowerBound == nil {
			lower = b.literal(n, ir.Type{Scalar: ir.Long}, int64(ast.SourceFileOf(n).OptionBase))
		} else {
			lower = b.coerce(d.LowerBound, b.expression(d.LowerBound), ir.Type{Scalar: ir.Long})
		}
		upper := b.coerce(d.UpperBound, b.expression(d.UpperBound), ir.Type{Scalar: ir.Long})
		bounds = append(bounds, lower, upper)
	}
	return bounds
}

func (b *procedureBuilder) resize(n *ast.Node, ref ir.ValueID, element *checker.Type, bounds []ir.ValueID, preserve, fixed bool) {
	tag := int64(0)
	if element != nil && element.Kind != checker.TypeUnknown {
		tag = arrayTag(b.scalar(n, element, false))
	}
	flags := int64(0)
	if preserve {
		flags |= 1
	}
	if fixed {
		flags |= 2
	}
	args := []ir.ValueID{ref, b.literal(n, ir.Type{Scalar: ir.Long}, tag), b.literal(n, ir.Type{Scalar: ir.Long}, flags)}
	args = append(args, bounds...)
	in := ir.Instruction{Op: ir.OpArrayResize, Type: ir.Type{Scalar: ir.Void, Form: ir.Result}, Effects: ir.MayRaise | ir.WritesStorage | ir.ManagesLifetime, Args: args, Source: source(n)}
	if element != nil && (element.Kind == checker.TypeClass || element.Kind == checker.TypeObject) {
		in.Class, in.Integer = b.classes[element.Symbol], int64(virtualClass(element.Symbol))
	}
	if element != nil && element.Kind == checker.TypeString {
		in.Integer = int64(element.StringLength)
	}
	id := b.emit(in)
	b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
}

func arrayTag(t ir.Type) int64 {
	switch t.Scalar {
	case ir.Object, ir.ObjectDeclaredAs, ir.ObjectViewOf, ir.ObjectInstanceOf:
		return 9 // VT_DISPATCH
	case ir.Record:
		return 36
	case ir.Boolean:
		return 11
	case ir.Byte:
		return 17
	case ir.Integer:
		return 2
	case ir.Long:
		return 3
	case ir.Single:
		return 4
	case ir.Double:
		return 5
	case ir.Date:
		return 7
	case ir.Currency:
		return 6
	case ir.String, ir.FixedString:
		return 8
	case ir.Variant:
		return 12
	}
	return 0
}

func (b *procedureBuilder) reDim(n *ast.Node) {
	for _, declaration := range n.AsReDimStatement().Declarations.Nodes {
		r := b.checker.GetReDimResolution(declaration)
		if r == nil || !r.Valid || r.Storage.Kind != checker.StorageVariable && r.Storage.Kind != checker.StorageArrayElement && r.Storage.Kind != checker.StorageDynamic {
			b.unsupported(declaration, "unresolved ReDim storage")
			continue
		}
		d := declaration.AsReDimDeclaration()
		bounds := b.arrayDimensions(declaration, d.Dimensions)
		ref := b.reference(d.Expression, r.Storage)
		b.resize(declaration, ref, r.ArrayType.ElementType, bounds, r.Preserve, false)
	}
}

func (b *procedureBuilder) arrayBound(n *ast.Node, r *checker.CallResolution) ir.ValueID {
	var ref, dimension ir.ValueID
	for _, arg := range r.Arguments {
		if arg.ParameterIndex == 0 {
			s := b.checker.GetStorageAtLocation(arg.Expression)
			if s.Addressable {
				ref = b.reference(arg.Expression, s)
			} else {
				value := b.expression(arg.Expression)
				t := b.types[value]
				if !ir.Array(t) && t.Scalar != ir.Variant {
					b.unsupported(n, "bounds of non-array values")
					return 0
				}
				slot := b.addSlot(n, nil, "$bounds", t, ir.Temporary, false)
				b.store(n, slot, value)
				t.Form = ir.Reference
				ref = b.emit(ir.Instruction{Op: ir.OpAddress, Type: t, Slot: slot, Source: source(n)})
			}
		} else if arg.Expression != nil {
			dimension = b.coerce(arg.Expression, b.expression(arg.Expression), ir.Type{Scalar: ir.Long})
		}
	}
	if dimension == 0 {
		dimension = b.literal(n, ir.Type{Scalar: ir.Long}, 1)
	}
	upper := int64(0)
	if r.Signature.Declaration.Symbol.Library == stdlib.UBound {
		upper = 1
	}
	return b.operation(n, ir.OpArrayBound, ir.Type{Scalar: ir.Long}, ir.MayRaise, ref, dimension, b.literal(n, ir.Type{Scalar: ir.Long}, upper))
}
