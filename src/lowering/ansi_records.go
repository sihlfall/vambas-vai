package lowering

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

// Foreign records are ordinary typed temporary storage. Only changed field
// representations differ: byte BSTR cells, compact fixed byte buffers and
// recursively converted nested records. There is no runtime adapter or plan.
type ansiRecordProcedures struct {
	storage                                 ir.RecordID
	check, encode, decode, publish, prepare ir.ProcedureID
	snapshot                                bool
}

func (l *lowerer) ansiByteBuffer(n *ast.Node, width uint32) ir.RecordID {
	if l.ansiBytes == nil {
		l.ansiBytes = make(map[uint32]ir.RecordID)
	}
	if id := l.ansiBytes[width]; id != 0 {
		return id
	}
	id := ir.RecordID(len(l.program.Records) + 1)
	l.ansiBytes[width] = id
	l.program.Records = append(l.program.Records, ir.RecordDefinition{
		ID: id, Name: fmt.Sprintf("$ansi.bytes.%d", width), Source: source(n),
		PlainData: true, ByteWidth: width,
		Fields: []ir.RecordField{{Name: "bytes", Type: ir.Type{Scalar: ir.ArrayByte},
			Bounds: []ir.ArrayBound{{Lower: 0, Upper: int32(width) - 1}}, Source: source(n)}},
	})
	return id
}

func (l *lowerer) ensureAnsiRecord(n *ast.Node, id ir.RecordID) *ansiRecordProcedures {
	if l.ansiRecords == nil {
		l.ansiRecords = make(map[ir.RecordID]*ansiRecordProcedures)
	}
	if p := l.ansiRecords[id]; p != nil {
		return p
	}
	native := l.program.Records[id-1]
	fields := append([]ir.RecordField(nil), native.Fields...)
	p := &ansiRecordProcedures{}
	l.ansiRecords[id] = p
	for i := range fields {
		t := fields[i].Type
		inline := ir.Array(t) && len(fields[i].Bounds) != 0
		if inline {
			t = ir.ElementType(t)
		}
		if t.Scalar == ir.Record {
			child := l.ensureAnsiRecord(n, t.Record)
			t.Record = child.storage
			p.snapshot = p.snapshot || child.snapshot
		} else if t.Scalar == ir.FixedString {
			t = ir.Type{Scalar: ir.Record, Record: l.ansiByteBuffer(n, t.StringLength)}
		} else if t.Scalar == ir.Variant || ir.IsObject(t) {
			p.snapshot = true
		}
		if inline {
			t = ir.ArrayOf(t)
		}
		fields[i].Type = t
	}
	p.storage = ir.RecordID(len(l.program.Records) + 1)
	l.program.Records = append(l.program.Records, ir.RecordDefinition{
		ID: p.storage, Name: "$ansi." + native.Name, Source: source(n),
		ANSIOf: id, PlainData: native.PlainData, Fields: fields,
	})
	for _, spec := range []struct {
		mode   string
		target *ir.ProcedureID
	}{
		{"check", &p.check}, {"encode", &p.encode}, {"decode", &p.decode},
		{"publish", &p.publish}, {"prepare", &p.prepare},
	} {
		mode := spec.mode
		result := ir.Type{Scalar: ir.Void}
		if mode == "encode" || mode == "prepare" {
			result = ir.Type{Scalar: ir.Record, Record: p.storage}
		}
		if mode == "decode" {
			result = ir.Type{Scalar: ir.Record, Record: id}
		}
		proc := &ir.Procedure{ID: ir.ProcedureID(len(l.program.Procedures) + 1),
			Name: fmt.Sprintf("$ansi.record.%s.%d", mode, id), Source: source(n), ReturnType: result,
			RecordConversion: &ir.RecordConversion{Record: id, Mode: mode}}
		l.program.Procedures = append(l.program.Procedures, proc)
		*spec.target = proc.ID
	}
	for _, proc := range []ir.ProcedureID{p.check, p.encode, p.decode, p.publish, p.prepare} {
		l.ansiRecordBody(n, l.program.Procedures[proc-1], p)
	}
	return p
}

func (b *procedureBuilder) generatedCall(n *ast.Node, callee ir.ProcedureID, args ...ir.ValueID) ir.ValueID {
	t := b.program.Procedures[callee-1].ReturnType
	return b.managedInstruction(n, ir.Instruction{Op: ir.OpCall, Callee: callee,
		Type: ir.ResultOf(t), Args: args, Effects: ir.MayRaise, Source: source(n)})
}

func (l *lowerer) ansiRecordBody(n *ast.Node, proc *ir.Procedure, helpers *ansiRecordProcedures) {
	b := &procedureBuilder{lowerer: l, procedure: proc, slots: make(map[*ast.Symbol]ir.SlotID),
		types: make(map[ir.ValueID]ir.Type), nextSet: make(map[*ir.Statement]bool)}
	mode, id := proc.RecordConversion.Mode, proc.RecordConversion.Record
	native := ir.Type{Scalar: ir.Record, Record: id}
	foreign := ir.Type{Scalar: ir.Record, Record: helpers.storage}
	from, to := native, foreign
	if mode == "decode" || mode == "publish" {
		from, to = foreign, native
	}
	var dest ir.SlotID
	if mode == "publish" {
		dest = b.addSlot(n, nil, "$destination", native, ir.Parameter, true)
		proc.Parameters = append(proc.Parameters, dest)
	} else if mode != "check" {
		dest = b.addSlot(n, nil, "$result", to, ir.FunctionResult, false)
		proc.ResultSlot = dest
	}
	input := b.addSlot(n, nil, "$source", from, ir.Parameter, true)
	proc.Parameters = append(proc.Parameters, input)
	var cp ir.SlotID
	if mode != "check" {
		cp = b.addSlot(n, nil, "$codepage", ir.Type{Scalar: ir.Long}, ir.Parameter, false)
		proc.Parameters = append(proc.Parameters, cp)
	}
	address := func(slot ir.SlotID) ir.ValueID {
		t := proc.Slots[slot-1].Type
		t.Form = ir.Reference
		return b.emit(ir.Instruction{Op: ir.OpAddress, Type: t, Slot: slot, Source: source(n)})
	}
	field := func(base ir.ValueID, record ir.RecordID, index int) ir.ValueID {
		t := l.program.Records[record-1].Fields[index].Type
		t.Form = ir.Reference
		return b.emit(ir.Instruction{Op: ir.OpFieldRef, Type: t, Field: uint32(index), Args: []ir.ValueID{base}, Source: source(n)})
	}
	b.newStatement(n)
	if mode == "check" && !l.ansiRecordLayoutSupported(id) {
		// A dynamic UDT-array field has no admitted foreign element layout.
		// This is a declaration fact; reject at preparation before DLL lookup.
		b.managedInstruction(n, ir.Instruction{Op: ir.OpErrorResult,
			Type: ir.ResultOf(ir.Type{Scalar: ir.Void}), Integer: 13,
			Effects: ir.MayRaise, Source: source(n)})
		b.statement.End = ir.Return
		b.resolveEdges()
		return
	}
	if mode == "prepare" {
		inputRef := address(input)
		b.generatedCall(n, helpers.check, inputRef)
		if helpers.snapshot {
			inputRef = b.argumentTemporary(n, b.readReference(n, inputRef), "$snapshot")
		}
		b.store(n, dest, b.generatedCall(n, helpers.encode, inputRef, b.load(n, cp)))
	} else if mode == "publish" {
		value := b.generatedCall(n, helpers.decode, address(input), b.load(n, cp))
		target := address(dest)
		if l.program.Records[id-1].PlainData {
			b.writeReference(n, target, value)
		} else {
			// Keep the existing copy-preserving replacement contract while
			// expressing retirement and installation as ordinary operations.
			status := b.managedInstruction(n, ir.Instruction{Op: ir.OpRetireReference,
				Type: ir.ResultOf(ir.Type{Scalar: ir.RetireStatus}), Integer: ir.CopyPreserving,
				Args: []ir.ValueID{target}, Effects: ir.MayRaise | ir.ManagesLifetime | ir.WritesStorage | ir.WritesAmbientErr, Source: source(n)})
			b.operation(n, ir.OpRequireUnlocked, ir.Type{Scalar: ir.Void}, ir.MayRaise, status)
			b.installMove(n, target, value)
		}
	} else {
		for i, f := range l.program.Records[id-1].Fields {
			t := f.Type
			inline := ir.Array(t) && len(f.Bounds) != 0
			if inline {
				t = ir.ElementType(t)
			}
			if mode == "check" && !(ir.Array(t) && ir.NumericArrayElement(ir.ElementType(t))) && t.Scalar != ir.Record {
				continue
			}
			var index ir.SlotID
			var test, body, done *ir.Statement
			var count int64 = 1
			if inline {
				for _, bound := range f.Bounds {
					count *= int64(bound.Upper) - int64(bound.Lower) + 1
				}
				index = b.addSlot(n, nil, "$index", ir.Type{Scalar: ir.LongLong}, ir.Temporary, false)
				b.store(n, index, b.literal(n, ir.Type{Scalar: ir.LongLong}, 0))
				test, body, done = b.block(n), b.block(n), b.block(n)
				b.jump(test)
				b.activate(test)
				b.branch(b.compare(n, ir.OpLess, b.load(n, index), b.literal(n, ir.Type{Scalar: ir.LongLong}, count)), body, done)
				b.activate(body)
			}
			sourceRef := field(address(input), from.Record, i)
			var target ir.ValueID
			if mode != "check" {
				target = field(address(dest), to.Record, i)
			}
			if inline {
				element := func(ref ir.ValueID) ir.ValueID {
					et := ir.ElementType(b.types[ref])
					et.Form = ir.Reference
					return b.operation(n, ir.OpArrayFlatRef, et, 0, ref, b.load(n, index))
				}
				sourceRef = element(sourceRef)
				if mode != "check" {
					target = element(target)
				}
			}
			switch {
			case mode == "check":
				if t.Scalar == ir.Record {
					b.generatedCall(n, l.ansiRecords[t.Record].check, sourceRef)
				} else {
					b.operation(n, ir.OpRequireUnlocked, ir.Type{Scalar: ir.Void}, ir.MayRaise, sourceRef)
				}
			case t.Scalar == ir.Record:
				callee := l.ansiRecords[t.Record].encode
				if mode == "decode" {
					callee = l.ansiRecords[t.Record].decode
				}
				b.writeReference(n, target, b.generatedCall(n, callee, sourceRef, b.load(n, cp)))
			case t.Scalar == ir.FixedString:
				op := ir.OpAnsiFixedEncode
				if mode == "decode" {
					op = ir.OpAnsiFixedDecode
				}
				b.operation(n, op, ir.Type{Scalar: ir.Void}, ir.MayRaise|ir.ManagesLifetime|ir.WritesStorage, target, sourceRef, b.load(n, cp))
			case t.Scalar == ir.String:
				if mode == "encode" {
					page := b.load(n, cp)
					view := b.coerce(n, sourceRef, ir.Type{Scalar: ir.StringView})
					b.operation(n, ir.OpAnsiEncode, ir.Type{Scalar: ir.Void}, ir.MayRaise|ir.ManagesLifetime|ir.WritesStorage, view, page, target)
				} else {
					b.writeReference(n, target, b.operation(n, ir.OpAnsiDecode, ir.Type{Scalar: ir.String}, ir.MayRaise|ir.ManagesLifetime, sourceRef, b.load(n, cp)))
				}
			case t.Scalar == ir.ArrayString:
				l.ensureAnsiArrays(n)
				callee := l.ansiArrays[0]
				if mode == "decode" {
					callee = l.ansiArrays[1]
				}
				b.writeReference(n, target, b.generatedCall(n, callee, sourceRef, b.load(n, cp)))
			case ir.Array(t) || t.Scalar == ir.Variant || ir.IsObject(t):
				op := ir.OpForeignExport
				if mode == "decode" {
					op = ir.OpForeignImport
				}
				value := b.operation(n, op, t, ir.MayRaise|ir.ManagesLifetime|ir.CallsExternal, sourceRef)
				b.writeReference(n, target, value)
			default:
				b.writeReference(n, target, b.readReference(n, sourceRef))
			}
			if inline {
				b.store(n, index, b.operation(n, ir.OpAdd, ir.Type{Scalar: ir.LongLong}, ir.MayRaise, b.load(n, index), b.literal(n, ir.Type{Scalar: ir.LongLong}, 1)))
				b.jump(test)
				b.activate(done)
			}
		}
	}
	b.statement.End = ir.Return
	b.resolveEdges()
}

// Dynamic UDT arrays retain their native element contract. A scalar ANSI
// conversion cannot invent an SDK record-element binding for those fields.
func (l *lowerer) ansiRecordLayoutSupported(id ir.RecordID) bool {
	for _, field := range l.program.Records[id-1].Fields {
		t := field.Type
		if ir.Array(t) {
			if t.Scalar == ir.ArrayRecord && len(field.Bounds) == 0 {
				return false
			}
			t = ir.ElementType(t)
		}
		if t.Scalar == ir.Record && !l.ansiRecordLayoutSupported(t.Record) {
			return false
		}
	}
	return true
}
