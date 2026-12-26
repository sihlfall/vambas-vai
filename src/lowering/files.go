package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
)

func (b *procedureBuilder) fileNumber(n *ast.Node) ir.ValueID {
	v := b.coerce(n, b.expression(n), ir.Type{Scalar: ir.Variant})
	return b.operation(n, ir.OpFileNumber, ir.Type{Scalar: ir.Long}, ir.MayRaise|ir.ManagesLifetime, v)
}
func (b *procedureBuilder) fileStatement(node *ast.Node) {
	n := node.AsFileStatement()
	effects := ir.MayRaise | ir.CallsExternal | ir.ReadsFileState | ir.WritesFileState | ir.ManagesLifetime
	void, long := ir.Type{Scalar: ir.Void}, ir.Type{Scalar: ir.Long}
	switch node.Kind {
	case ast.KindNameStatement:
		a := b.coerce(n.Path, b.expression(n.Path), ir.Type{Scalar: ir.String})
		z := b.coerce(n.Destination, b.expression(n.Destination), ir.Type{Scalar: ir.String})
		b.operation(node, ir.OpFileName, void, effects, a, z)
	case ast.KindOpenStatement:
		path := b.coerce(n.Path, b.expression(n.Path), ir.Type{Scalar: ir.String})
		number := b.fileNumber(n.Number)
		mode := int64(1)
		if n.Mode == ast.KindOUTPUT {
			mode = 2
		}
		if n.Mode == ast.KindAPPEND {
			mode = 8
		}
		if n.Mode == ast.KindBINARY {
			mode = 32
		}
		length := b.literal(node, long, 0)
		if n.Mode == ast.KindRANDOM {
			mode = 4
			length = b.literal(node, long, 128)
		}
		if n.Mode != ast.KindBINARY {
			if n.RecordLength != nil {
				value := b.coerce(n.RecordLength, b.expression(n.RecordLength), ir.Type{Scalar: ir.Variant})
				length = b.coerce(n.RecordLength, b.coerce(n.RecordLength, value, ir.Type{Scalar: ir.Integer}), long)
				b.operation(node, ir.OpFilePosition, void, ir.MayRaise, length)
			}
		}
		b.operation(node, ir.OpFileOpen, void, effects, path, number, b.literal(node, long, mode), length, b.literal(node, long, int64(n.Access)), b.literal(node, long, int64(n.Deny)))
	case ast.KindLockStatement, ast.KindUnlockStatement:
		number := b.fileNumber(n.Number)
		b.operation(node, ir.OpFileCheck, void, ir.MayRaise|ir.ReadsFileState, number, b.literal(node, long, 0))
		start := b.literal(node, long, 1)
		if n.Position != nil {
			start = b.coerce(n.Position, b.coerce(n.Position, b.expression(n.Position), ir.Type{Scalar: ir.Variant}), long)
		}
		end := start
		if n.RangeEnd != nil {
			end = b.coerce(n.RangeEnd, b.coerce(n.RangeEnd, b.expression(n.RangeEnd), ir.Type{Scalar: ir.Variant}), long)
		}
		flags := int64(0)
		if n.HasRange {
			flags = 1
		}
		if node.Kind == ast.KindUnlockStatement {
			flags |= 2
		}
		b.operation(node, ir.OpFileLock, void, effects, number, start, end, b.literal(node, long, flags))
	case ast.KindSeekStatement, ast.KindGetStatement, ast.KindPutStatement:
		number := b.fileNumber(n.Number)
		check := int64(0) // Any open mode for Seek; Binary/Random for Get/Put.
		if node.Kind != ast.KindSeekStatement {
			check = 5
			if node.Kind == ast.KindPutStatement {
				check = 6
			}
		}
		b.operation(node, ir.OpFileCheck, void, ir.MayRaise|ir.ReadsFileState, number, b.literal(node, long, check))
		position := b.literal(node, long, 0) // Omitted Get/Put position.
		if n.Position != nil {
			value := b.coerce(n.Position, b.expression(n.Position), ir.Type{Scalar: ir.Variant})
			position = b.coerce(n.Position, value, long)
			b.operation(node, ir.OpFilePosition, void, ir.MayRaise, position)
		}
		if node.Kind == ast.KindSeekStatement {
			b.operation(node, ir.OpFileSeek, void, effects, number, position)
		} else {
			storage := b.checker.GetStorageAtLocation(n.Target)
			op, ref := ir.OpFileGet, ir.ValueID(0)
			if node.Kind == ast.KindPutStatement {
				op = ir.OpFilePut
				ref = b.reference(n.Target, storage)
			} else {
				ref = b.statementTarget(n.Target, storage)
			}
			if t := b.types[ref]; op == ir.OpFileGet && t.Scalar == ir.Record && !b.program.Records[t.Record-1].PlainData {
				b.retireReference(node, ref)
			}
			ioEffects := effects
			if op == ir.OpFileGet {
				ioEffects |= ir.WritesStorage
			}
			fixed := int64(0)
			if t := b.checker.GetStorageAtLocation(n.Target).Type; t.Kind == checker.TypeArray {
				fixed = int64(t.ElementType.StringLength)
			}
			result := void
			result.Form = ir.Result
			id := b.emit(ir.Instruction{Op: op, Type: result, Args: []ir.ValueID{number, position, ref}, Integer: fixed, Effects: ioEffects, Source: source(node)})
			b.emit(ir.Instruction{Op: ir.OpTry, Type: void, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(node)})
		}
	case ast.KindCloseStatement:
		if len(nodes(n.Values)) == 0 {
			b.operation(node, ir.OpFileCloseAll, void, effects)
		}
		for _, value := range nodes(n.Values) {
			b.operation(node, ir.OpFileClose, void, effects, b.fileNumber(value))
		}
	case ast.KindInputStatement:
		number := b.fileNumber(n.Number)
		b.operation(node, ir.OpFileCheck, void, ir.MayRaise|ir.ReadsFileState, number, b.literal(node, long, 4))
		for _, target := range nodes(n.Values) {
			s := b.checker.GetStorageAtLocation(target)
			ref := b.statementTarget(target, s)
			t := b.scalar(target, s.Type, false)
			value := b.operation(node, ir.OpFileInput, ir.Type{Scalar: ir.Variant}, effects, number, b.literal(node, long, arrayTag(t)))
			b.writeReference(node, ref, b.coerce(node, value, t))
		}
	case ast.KindPrintStatement:
		number := b.fileNumber(n.Number)
		b.operation(node, ir.OpFileCheck, void, ir.MayRaise|ir.ReadsFileState, number, b.literal(node, long, 2))
		for _, item := range n.PrintItems {
			if item.Kind == ast.KindNONE {
				v := b.coerce(item.Value, b.expression(item.Value), ir.Type{Scalar: ir.Variant})
				b.operation(node, ir.OpFilePrint, void, effects, number, v, b.literal(node, long, 0))
				continue
			}
			kind, amount := int64(0), b.literal(node, long, 0) // Next print zone.
			if item.Value != nil {
				v := b.coerce(item.Value, b.expression(item.Value), ir.Type{Scalar: ir.Variant})
				amount = b.coerce(item.Value, b.coerce(item.Value, v, ir.Type{Scalar: ir.Integer}), long)
				kind = 1 // Absolute Tab.
				if item.Kind == ast.KindSPC {
					kind = 2
				}
			}
			b.operation(node, ir.OpFilePrintControl, void, effects, number, amount, b.literal(node, long, kind))
		}
		if n.Newline {
			empty := b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: ir.Type{Scalar: ir.Variant}, Source: source(node)})
			b.operation(node, ir.OpFilePrint, void, effects, number, empty, b.literal(node, long, 1))
		}
	case ast.KindWriteStatement:
		number := b.fileNumber(n.Number)
		b.operation(node, ir.OpFileCheck, void, ir.MayRaise|ir.ReadsFileState, number, b.literal(node, long, 2))
		values := nodes(n.Values)
		if len(values) == 0 {
			values = []*ast.Node{nil}
		}
		for i, value := range values {
			var v ir.ValueID
			if value == nil {
				v = b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: ir.Type{Scalar: ir.Variant}, Source: source(node)})
			} else {
				v = b.coerce(value, b.expression(value), ir.Type{Scalar: ir.Variant})
			}
			newline := int64(0)
			if i == len(values)-1 && n.Newline {
				newline = 1
			}
			b.operation(node, ir.OpFileWrite, void, effects, number, v, b.literal(node, long, newline))
		}
	case ast.KindLineInputStatement:
		number := b.fileNumber(n.Number)
		b.operation(node, ir.OpFileCheck, void, ir.MayRaise|ir.ReadsFileState, number, b.literal(node, long, 1))
		s := b.checker.GetStorageAtLocation(n.Target)
		ref := b.statementTarget(n.Target, s)
		value := b.operation(node, ir.OpFileLineInput, ir.Type{Scalar: ir.String}, effects, number)
		value = b.coerce(node, value, b.scalar(n.Target, s.Type, false))
		b.writeReference(node, ref, value)
	}
}
