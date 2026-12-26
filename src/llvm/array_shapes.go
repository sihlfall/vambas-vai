package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

func (f *function) planArrayShapes() {
	f.integerConstants = make(map[ir.ValueID]int64)
	for _, statement := range f.procedure.Statements {
		for _, in := range statement.Instructions {
			if in.Op == ir.OpConstant && (in.Type.Scalar == ir.Byte || in.Type.Scalar == ir.Integer || in.Type.Scalar == ir.Long) {
				f.integerConstants[in.ID] = in.Integer
				continue
			}
			minimum, maximum := int64(-2147483648), int64(2147483647)
			switch in.Type.Scalar {
			case ir.Byte:
				minimum, maximum = 0, 255
			case ir.Integer:
				minimum, maximum = -32768, 32767
			case ir.Long:
			default:
				continue
			}
			if len(in.Args) == 0 {
				continue
			}
			value, known := f.integerConstants[in.Args[0]]
			switch in.Op {
			case ir.OpConvert, ir.OpTry:
			case ir.OpNegate:
				value = -value
			case ir.OpAdd, ir.OpSubtract, ir.OpMultiply:
				right, ok := f.integerConstants[in.Args[1]]
				known = known && ok
				switch in.Op {
				case ir.OpAdd:
					value += right
				case ir.OpSubtract:
					value -= right
				case ir.OpMultiply:
					value *= right
				}
			default:
				known = false
			}
			// Fold only successful integral results. Their original checked
			// instructions still run before ReDim, preserving error order.
			if known && value >= minimum && value <= maximum {
				f.integerConstants[in.ID] = value
			}
		}
	}
}

func (f *function) constantResizeBounds(in ir.Instruction) ([]int64, bool) {
	bounds := make([]int64, len(in.Args)-3)
	for i, id := range in.Args[3:] {
		value, ok := f.integerConstants[id]
		if !ok {
			return nil, false
		}
		bounds[i] = value
	}
	return bounds, true
}

func (m *module) preparedArrayResize(t ir.Type) string {
	m.preparedArrayShapes = true
	symbol := "vbv_array_redim_prepared"
	if t.Scalar == ir.ArrayRecord {
		symbol = "vbv_record_array_redim_prepared"
	}
	m.intrinsics[symbol] = "declare i32 @" + symbol + "(ptr,ptr,i32,i32,ptr,i32)"
	return symbol
}

func (f *function) arrayResizeAllocation(in ir.Instruction, args []operand) (string, string) {
	if bounds, ok := f.constantResizeBounds(in); ok {
		return f.module.constantArrayAllocation(args[0].typ, bounds)
	}
	// A statically invalid dimension decides the shape result after all bound
	// expressions have run. Pure arithmetic for other dimensions can be omitted.
	for i := 3; i < len(in.Args); i += 2 {
		lower, lo := f.integerConstants[in.Args[i]]
		upper, hi := f.integerConstants[in.Args[i+1]]
		if lo && hi && (upper < lower || upper-lower >= 0xffffffff) {
			return "null", "9"
		}
	}
	invalid := "false"
	var counts []string
	for i := 3; i < len(args); i += 2 {
		dimension := (i - 3) / 2
		wide := func(index int) string {
			if constant, ok := f.integerConstants[in.Args[index]]; ok {
				return fmt.Sprint(constant)
			}
			name := fmt.Sprintf("%%shape.wide%d.%d", in.ID, index)
			f.line("%s = sext i32 %s to i64", name, args[index].text)
			return name
		}
		count := ""
		lower, lo := f.integerConstants[in.Args[i]]
		upper, hi := f.integerConstants[in.Args[i+1]]
		if lo && hi {
			count = fmt.Sprint(upper - lower + 1)
		} else {
			lo64, hi64 := wide(i), wide(i+1)
			f.line("%%shape.span%d.%d = sub i64 %s, %s", in.ID, dimension, hi64, lo64)
			f.line("%%shape.bad%d.%d = icmp ugt i64 %%shape.span%d.%d, 4294967294", in.ID, dimension, in.ID, dimension)
			f.line("%%shape.invalid%d.%d = or i1 %s, %%shape.bad%d.%d", in.ID, dimension, invalid, in.ID, dimension)
			invalid = fmt.Sprintf("%%shape.invalid%d.%d", in.ID, dimension)
			f.line("%%shape.count64%d.%d = add i64 %%shape.span%d.%d, 1", in.ID, dimension, in.ID, dimension)
			count = fmt.Sprintf("%%shape.count%d.%d", in.ID, dimension)
			f.line("%s = trunc i64 %%shape.count64%d.%d to i32", count, in.ID, dimension)
		}
		counts = append(counts, count)
		for order, index := range []int{dimension, (len(args)-3)/2 - dimension - 1} {
			for field, value := range []string{count, args[i].text} {
				f.line("%%shape.cell%d.%d.%d.%d = getelementptr %%vba.array.bound, ptr %%array.bounds%d.%d, i32 %d, i32 %d", in.ID, order, dimension, field, in.ID, order, index, field)
				f.line("store i32 %s, ptr %%shape.cell%d.%d.%d.%d, align 4", value, in.ID, order, dimension, field)
			}
		}
	}
	status := fmt.Sprintf("%%shape.error%d", in.ID)
	f.line("%s = select i1 %s, i32 9, i32 0", status, invalid)
	return f.dynamicArrayAllocation(in, args[0].typ, counts), status
}

func (f *function) typedArrayResize(in ir.Instruction, args []operand) {
	name := valueName(in.ID)
	t := args[0].typ
	shape, shapeError := f.arrayResizeAllocation(in, args)
	symbol := f.module.preparedArrayResize(t)
	call := func(result string) {
		f.line("%s = call i32 @%s(ptr %s, ptr %s, i32 %s, i32 %d, ptr %s, i32 %s)", result, symbol, args[0].text, f.module.arrayOperations(t), args[2].text, (len(args)-3)/2, shape, shapeError)
	}
	if requested, ok := f.integerConstants[in.Args[1]]; ok {
		if requested == 0 || requested == int64(f.module.arrayStorageTag(t)) {
			call(name)
		} else {
			f.line("%s = add i32 0, 13", name)
		}
		return
	}
	// Verified IR may supply a dynamic requested tag. Keep its mismatch ahead
	// of shape and lock errors, without asking the runtime to resolve the tag.
	f.line("%%shape.tag.zero%d = icmp eq i32 %s, 0", in.ID, args[1].text)
	f.line("%%shape.tag.same%d = icmp eq i32 %s, %d", in.ID, args[1].text, f.module.arrayStorageTag(t))
	f.line("%%shape.tag.ok%d = or i1 %%shape.tag.zero%d, %%shape.tag.same%d", in.ID, in.ID, in.ID)
	resize, typeError, done := fmt.Sprintf("shape.resize%d", in.ID), fmt.Sprintf("shape.type.error%d", in.ID), fmt.Sprintf("shape.done%d", in.ID)
	f.current.branch(fmt.Sprintf("%%shape.tag.ok%d", in.ID), resize, typeError)
	f.current = f.newBlock(resize)
	call(fmt.Sprintf("%%shape.status%d", in.ID))
	f.current.jump(done)
	f.current = f.newBlock(typeError)
	f.current.jump(done)
	f.current = f.newBlock(done)
	f.line("%s = phi i32 [%%shape.status%d, %%shape.resize%d], [13, %%shape.type.error%d]", name, in.ID, in.ID, in.ID)
}
