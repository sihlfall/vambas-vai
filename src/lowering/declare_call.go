package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

// declareCall contains evaluated arguments in declaration order and their
// source-order publication contract. It is lowering state, never an IR opcode.
type declareCall struct {
	external ir.ExternalID
	bindings []ir.ExternalArgument
	// A zero ByVal String value defers its snapshot to preparation from stringTargets.
	values, stringTargets []ir.ValueID
	order, views          []int
	released              map[ir.ValueID]bool
}

// emitDeclareCall runs only after all source arguments have been evaluated.
// Preparation can reenter; invocation, publication and cleanup must
// therefore remain separate from argument evaluation.
func (b *procedureBuilder) emitDeclareCall(n *ast.Node, call *declareCall) ir.ValueID {
	call.external = b.internDeclare(call.external, call.bindings)
	x := b.program.Externals[call.external-1]
	b.borrowDeclareVariant(call.values, x)
	appendInstruction := b.emit
	emit := func(op ir.Op, t ir.Type, e ir.Effects, args ...ir.ValueID) ir.ValueID {
		return appendInstruction(ir.Instruction{Op: op, Type: t, Effects: e, Args: args, Source: source(n)})
	}
	checked := func(op ir.Op, t ir.Type, e ir.Effects, args ...ir.ValueID) ir.ValueID {
		t.Form = ir.Result
		id := emit(op, t, e|ir.MayRaise, args...)
		t.Form = ir.Value
		var effects ir.Effects
		if ir.Managed(t) {
			effects = ir.ManagesLifetime
		}
		return appendInstruction(ir.Instruction{Op: ir.OpTry, Type: t, Effects: effects, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
	}
	acquire := appendInstruction(ir.Instruction{Op: ir.OpExternalAcquire, External: call.external, Type: ir.Type{Scalar: ir.ExternalHandle, Form: ir.Result}, Effects: ir.ExternalCallEffects, Source: source(n)})
	handle := appendInstruction(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.ExternalHandle}, Effects: ir.ManagesLifetime, Args: []ir.ValueID{acquire}, OnError: ir.Propagate, Source: source(n)})
	resultType, _ := ir.ExternalNativeType(x.ReturnType)
	var recordResult ir.ValueID
	if resultType.Scalar == ir.Record {
		recordResult = checked(ir.OpDeclareRecordResultPrepare, ir.Type{Scalar: ir.DeclareRecordResult, Record: resultType.Record}, ir.ExternalCallEffects, handle)
	}
	hasStrings := resultType.Scalar == ir.String
	for _, p := range x.Parameters {
		t, _ := ir.ExternalNativeType(p.Type)
		hasStrings = hasStrings || t.Scalar == ir.String || t.Scalar == ir.Record && !p.Array && ir.DeclareAnsiRecordFields(b.program.Records, t.Record)
	}
	var codepage ir.ValueID
	if hasStrings {
		codepage = emit(ir.OpExternalCodePage, ir.Type{Scalar: ir.Long}, 0, handle)
	}
	arguments := append([]ir.ValueID{handle}, call.values...)
	targets := make(map[int]ir.ValueID)
	paths := make(map[int]declareDestination)
	encoded := make(map[int]ir.ValueID)
	ansiRecords := make(map[int]ir.ValueID)
	arrayReaders := make(map[int]ir.ValueID)
	views := make(map[int]bool)
	for _, i := range call.views {
		views[i] = true
	}
	fixedViews := make(map[int]ir.ValueID)
	for index, p := range x.Parameters {
		t, _ := ir.ExternalNativeType(p.Type)
		if views[index] {
			actual := b.types[call.values[index]]
			reference := call.values[index]
			if actual.Scalar == ir.FixedString {
				snapshot := b.stringSnapshot(n, reference)
				reference = b.argumentTemporary(n, snapshot, "$declare.string.view")
				fixedViews[index] = reference
				targets[index] = call.values[index]
				if path, ok := b.declareDestination(call.values[index]); ok {
					call.releaseEarly(path, source(n), appendInstruction)
					paths[index] = path
				}
			}
			arguments[index+1] = emit(ir.OpVariantRef, ir.Type{Scalar: ir.BorrowedVariantHeader}, 0, reference)
			continue
		}
		if t.Scalar == ir.Variant && !p.Array {
			if !p.ByRef {
				arguments[index+1] = emit(ir.OpBorrowVariantHeader, ir.Type{Scalar: ir.BorrowedVariantHeader}, 0, call.values[index])
			}
			continue
		}
		if p.Array {
			if t.Scalar == ir.String {
				b.ensureAnsiArrays(n)
				id := appendInstruction(ir.Instruction{Op: ir.OpCall, Callee: b.ansiArrays[0], Type: ir.ResultOf(ir.Type{Scalar: ir.ArrayString}), Effects: ir.MayRaise, Args: []ir.ValueID{call.values[index], codepage}, Source: source(n)})
				snapshot := appendInstruction(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.ArrayString}, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
				cell := b.argumentTemporary(n, snapshot, "$declare.encoded.array")
				arrayReaders[index] = checked(ir.OpArrayReader, ir.Type{Scalar: ir.ArrayReader}, ir.ManagesLifetime|ir.WritesStorage, cell, call.values[index])
				arguments[index+1] = emit(ir.OpArrayReaderSlot, ir.Type{Scalar: ir.ArrayString, Form: ir.Reference}, 0, arrayReaders[index])

			} else if t.Scalar == ir.Record {
				checked(ir.OpDeclareRecordArrayCheck, ir.Type{Scalar: ir.Void}, ir.MayRaise, call.values[index])
			}
			// Native array references already have the internal-call ABI.
			continue
		}

		if t.Scalar == ir.Record {
			if ir.DeclareAnsiRecordFields(b.program.Records, t.Record) {
				helpers := b.ensureAnsiRecord(n, t.Record)
				value := b.generatedCall(n, helpers.prepare, call.values[index], codepage)
				reference := b.types[value]
				reference.Form = ir.Reference
				ansiRecords[index] = emit(ir.OpBorrowRecord, reference, 0, value)
				arguments[index+1] = ansiRecords[index]
				targets[index] = call.values[index]
				if path, ok := b.declareDestination(call.values[index]); ok {
					call.releaseEarly(path, source(n), appendInstruction)
					paths[index] = path
				}
			}
			continue
		}

		if t.Scalar != ir.String {
			continue
		}
		snapshot, destination := call.values[index], call.values[index]
		if !p.ByRef {
			destination = call.stringTargets[index]
		}
		if p.ByRef || snapshot == 0 {
			snapshot = b.stringSnapshot(n, destination)
		}
		targets[index] = destination
		view := b.coerce(n, snapshot, ir.Type{Scalar: ir.StringView})
		encoded[index] = checked(ir.OpAnsiEncode, ir.Type{Scalar: ir.AnsiBstr}, ir.ManagesLifetime, view, codepage)
		arguments[index+1] = encoded[index]
		if path, ok := b.declareDestination(destination); ok {
			call.releaseEarly(path, source(n), appendInstruction)
			paths[index] = path
		}
	}
	resolve := appendInstruction(ir.Instruction{Op: ir.OpExternalResolve, External: call.external, Type: ir.Type{Scalar: ir.Void, Form: ir.Result}, Effects: ir.ExternalCallEffects, Args: []ir.ValueID{handle}, Source: source(n)})
	appendInstruction(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{resolve}, OnError: ir.Propagate, Source: source(n)})
	foreignType := resultType
	switch resultType.Scalar {
	case ir.String:
		foreignType = ir.Type{Scalar: ir.AnsiBstr}
	}
	if recordResult != 0 {
		foreignType = ir.Type{Scalar: ir.Void}
		arguments = append(arguments, recordResult)
	}
	invoke := ir.Instruction{Op: ir.OpExternalInvoke, External: call.external, Type: foreignType, Effects: ir.ExternalCallEffects &^ ir.MayRaise, Args: arguments, ExternalOrder: append([]int(nil), call.order...), Source: source(n)}
	returned := appendInstruction(invoke)
	order := call.order
	if len(order) == 0 {
		order = make([]int, len(x.Parameters))
		for j := range order {
			order[j] = j
		}
	}
	for _, index := range ir.DeclareRecordPublicationOrder(x, call.order) {
		if owner, ok := ansiRecords[index]; ok {
			target, tokens := targets[index], []ir.ValueID(nil)
			if path, ok := paths[index]; ok {
				target, tokens = rebuildDeclareDestination(path, appendInstruction)
			}
			native := b.program.Records[b.types[owner].Record-1].ANSIOf
			b.generatedCall(n, b.ansiRecords[native].publish, target, owner, codepage)
			releaseDeclareDestination(tokens, source(n), appendInstruction)
		}
	}

	for _, index := range order {
		if temporary, ok := fixedViews[index]; ok {
			target, tokens := targets[index], []ir.ValueID(nil)
			if path, ok := paths[index]; ok {
				target, tokens = rebuildDeclareDestination(path, appendInstruction)
			}
			view := b.coerce(n, temporary, ir.Type{Scalar: ir.StringView})
			fixedType := b.types[target]
			fixedType.Form = ir.Value
			fixed := b.coerce(n, view, fixedType)
			b.writeReference(n, target, fixed)
			releaseDeclareDestination(tokens, source(n), appendInstruction)
			continue
		}
		if reader, ok := arrayReaders[index]; ok {
			input := emit(ir.OpArrayReaderSource, ir.Type{Scalar: ir.ArrayString, Form: ir.Reference}, 0, reader)
			id := appendInstruction(ir.Instruction{Op: ir.OpCall, Callee: b.ansiArrays[2], Type: ir.ResultOf(ir.Type{Scalar: ir.Void}), Effects: ir.MayRaise, Args: []ir.ValueID{call.values[index], input, codepage}, Source: source(n)})
			appendInstruction(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
			continue
		}

		bytes, ok := encoded[index]
		if !ok {
			continue
		}
		target, tokens := targets[index], []ir.ValueID(nil)
		if path, ok := paths[index]; ok {
			target, tokens = rebuildDeclareDestination(path, appendInstruction)
		}
		if b.types[target].Scalar == ir.String {
			status := checked(ir.OpRetireReference, ir.Type{Scalar: ir.RetireStatus}, ir.WritesStorage|ir.ManagesLifetime|ir.WritesAmbientErr, target)
			checked(ir.OpRequireUnlocked, ir.Type{Scalar: ir.Void}, 0, status)
			decoded := checked(ir.OpAnsiDecode, ir.Type{Scalar: ir.String}, ir.ManagesLifetime, bytes, codepage)
			emit(ir.OpInstallMove, ir.Type{Scalar: ir.Void}, ir.WritesStorage|ir.ManagesLifetime, target, decoded)
		} else {
			decoded := checked(ir.OpAnsiDecode, ir.Type{Scalar: ir.String}, ir.ManagesLifetime, bytes, codepage)
			b.writeReference(n, target, decoded)
		}
		releaseDeclareDestination(tokens, source(n), appendInstruction)
	}
	result := returned
	if recordResult != 0 {
		result = checked(ir.OpDeclareRecordResultImport, ir.Type{Scalar: ir.Record, Record: resultType.Record}, ir.ExternalCallEffects, recordResult)
	} else if resultType.Scalar == ir.String {
		result = checked(ir.OpAnsiDecode, ir.Type{Scalar: ir.String}, ir.ManagesLifetime, returned, codepage)
		emit(ir.OpAnsiRelease, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, returned)
	}
	for index := len(x.Parameters) - 1; index >= 0; index-- {
		if owner, ok := ansiRecords[index]; ok {
			if b.program.Records[b.types[owner].Record-1].PlainData {
				continue
			}
			status := appendInstruction(ir.Instruction{Op: ir.OpRetireReference, Type: ir.ResultOf(ir.Type{Scalar: ir.RetireStatus}), Integer: ir.CopyPreserving, Args: []ir.ValueID{owner}, Effects: ir.MayRaise | ir.ManagesLifetime | ir.WritesStorage | ir.WritesAmbientErr, Source: source(n)})
			retired := appendInstruction(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.RetireStatus}, Args: []ir.ValueID{status}, OnError: ir.Propagate, Source: source(n)})
			checked(ir.OpRequireUnlocked, ir.Type{Scalar: ir.Void}, 0, retired)
		}
		if owner, ok := arrayReaders[index]; ok {
			emit(ir.OpArrayReaderRelease, ir.Type{Scalar: ir.Void}, ir.ExternalCallEffects&^ir.MayRaise, owner)
		}
		if bytes, ok := encoded[index]; ok {
			emit(ir.OpAnsiRelease, ir.Type{Scalar: ir.Void}, ir.ManagesLifetime, bytes)
		}
	}
	if recordResult != 0 {
		emit(ir.OpDeclareRecordResultRelease, ir.Type{Scalar: ir.Void}, ir.ExternalCallEffects&^ir.MayRaise, recordResult)
	}
	emit(ir.OpExternalRelease, ir.Type{Scalar: ir.Void}, ir.ExternalCallEffects&^ir.MayRaise, handle)
	return result
}
