package llvm

import (
	"fmt"
	"strconv"

	"sihlfall.ch/vambas-vai/ir"
)

type arrayDimension struct {
	lower, count string // i64 operands, either declaration constants or SSA values.
}

// emitArrayBoundValue answers a bound from the same geometry used by indexing.
// Runtime descriptors may contain an unrepresentable upper bound; declarations
// have already been checked and fold to constants here.
func emitArrayBoundValue(line func(string, ...any), prefix string, dimension arrayDimension, upper string) (value, overflow string) {
	lower, le := strconv.ParseInt(dimension.lower, 10, 64)
	count, ce := strconv.ParseInt(dimension.count, 10, 64)
	if le == nil && ce == nil {
		last := lower + count - 1
		if want, err := strconv.ParseInt(upper, 10, 32); err == nil {
			if want != 0 {
				lower = last
			}
			return fmt.Sprint(lower), strconv.FormatBool(lower < -2147483648 || lower > 2147483647)
		}
		line("%s.want = icmp ne i32 %s, 0", prefix, upper)
		line("%s.value = select i1 %s.want, i32 %d, i32 %d", prefix, prefix, last, lower)
		return prefix + ".value", "false"
	}
	line("%s.last = sub i64 %s, 1", prefix, dimension.count)
	line("%s.upper = add i64 %s, %s.last", prefix, dimension.lower, prefix)
	line("%s.want = icmp ne i32 %s, 0", prefix, upper)
	line("%s.chosen = select i1 %s.want, i64 %s.upper, i64 %s", prefix, prefix, prefix, dimension.lower)
	line("%s.low = icmp slt i64 %s.chosen, -2147483648", prefix, prefix)
	line("%s.high = icmp sgt i64 %s.chosen, 2147483647", prefix, prefix)
	line("%s.overflow = or i1 %s.low, %s.high", prefix, prefix, prefix)
	line("%s.value = trunc i64 %s.chosen to i32", prefix, prefix)
	return prefix + ".value", prefix + ".overflow"
}

// emitArrayOffset is the single column-major bounds/byte-offset calculation.
// Constant shapes and descriptor snapshots supply the same inputs; constant
// arithmetic folds here, while LLVM folds the remaining SSA expressions.
func emitArrayOffset(line func(string, ...any), prefix, suffix string, indices []string, dimensions []arrayDimension, size string) (valid, offset string) {
	valid, offset, stride := "true", "0", size
	for i, dimension := range dimensions {
		name := func(part string) string { return fmt.Sprintf("%%%s.%s%s.%d", prefix, part, suffix, i) }
		binary := func(part, op, left, right string) string {
			a, ae := strconv.ParseInt(left, 10, 64)
			b, be := strconv.ParseInt(right, 10, 64)
			if ae == nil && be == nil {
				switch op {
				case "add":
					a += b
				case "sub":
					a -= b
				case "mul":
					a *= b
				}
				return strconv.FormatInt(a, 10)
			}
			value := name(part)
			line("%s = %s i64 %s, %s", value, op, left, right)
			return value
		}
		index := indices[i]
		if _, err := strconv.ParseInt(index, 10, 64); err != nil {
			line("%s = sext i32 %s to i64", name("wide"), index)
			index = name("wide")
		}
		delta := binary("delta", "sub", index, dimension.lower)
		check := name("valid")
		d, de := strconv.ParseInt(delta, 10, 64)
		count, ce := strconv.ParseInt(dimension.count, 10, 64)
		if de == nil && ce == nil {
			check = strconv.FormatBool(uint64(d) < uint64(count))
		} else {
			line("%s = icmp ult i64 %s, %s", check, delta, dimension.count)
		}
		if valid == "true" {
			valid = check
		} else if check != "true" {
			line("%s = and i1 %s, %s", name("within"), valid, check)
			valid = name("within")
		}
		part := binary("part", "mul", delta, stride)
		offset = binary("offset", "add", offset, part)
		if i+1 < len(dimensions) {
			stride = binary("stride", "mul", stride, dimension.count)
		}
	}
	return valid, offset
}

// locateArray consumes the same description for globals, locals and fields.
// Shape values are declaration constants or a snapshot of the live descriptor.
func (f *function) locateArray(in ir.Instruction, args []operand) {
	array := f.arrayReferences[in.Args[0]]
	if len(array.Bounds) == 0 {
		f.inlineArrayLocate(in, args)
		return
	}
	if f.invalidArrayIndex(in, array.Bounds) {
		f.line("%s = add i32 0, 9", valueName(in.ID))
		f.results[in.ID] = result{condition: "true", status: valueName(in.ID), value: "null", direct: true, recordError: true, source: in.Source}
		f.locations[in.ID] = arrayLocation{arrayType: args[0].typ, invalid: true}
		return
	}
	dimensions := make([]arrayDimension, len(array.Bounds))
	indices := make([]string, len(array.Bounds))
	for i, bound := range array.Bounds {
		dimensions[i] = arrayDimension{lower: fmt.Sprint(bound.Lower), count: fmt.Sprint(int64(bound.Upper) - int64(bound.Lower) + 1)}
		indices[i] = args[i+1].text
		if value, constant := f.integerConstants[in.Args[i+1]]; constant {
			indices[i] = fmt.Sprint(value)
		}
	}
	valid, offset := emitArrayOffset(f.line, "fixed", fmt.Sprint(in.ID), indices, dimensions, fmt.Sprint(f.module.nativeArrayElementSize(ir.ElementType(array.Type))))
	descriptor, data := "", ""
	if array.Inline {
		data = fmt.Sprintf("%%field.data%d", in.Args[0])
		if f.arrayDescriptors[in.Args[0]] {
			descriptor = fmt.Sprintf("%%field.descriptor%d", in.Args[0])
		}
	} else {
		descriptor = fmt.Sprintf("%%array.descriptor%d", in.ID)
		data = fmt.Sprintf("%%array.data%d", in.ID)
		f.line("%s = load ptr, ptr %s, align 1", descriptor, args[0].text)
		f.line("%%array.data.slot%d = getelementptr i8, ptr %s, i64 %d", in.ID, descriptor, f.module.target.arrayDataOffset())
		f.line("%s = load ptr, ptr %%array.data.slot%d, align 1", data, in.ID)
	}
	cell := fmt.Sprintf("%%fixed.cell%d", in.ID)
	f.line("%s = getelementptr i8, ptr %s, i64 %s", cell, data, offset)
	f.line("%s = select i1 %s, i32 0, i32 9", valueName(in.ID), valid)
	f.located(in, cell)
	f.locations[in.ID] = arrayLocation{arrayType: args[0].typ, descriptor: descriptor}
}

func (f *function) invalidArrayIndex(in ir.Instruction, bounds []ir.ArrayBound) bool {
	if len(in.Args)-1 != len(bounds) {
		return true
	}
	for i, bound := range bounds {
		if value, constant := f.integerConstants[in.Args[i+1]]; constant && (value < int64(bound.Lower) || value > int64(bound.Upper)) {
			return true
		}
	}
	return false
}

func (f *function) declaredArrayBound(in ir.Instruction, args []operand, bounds []ir.ArrayBound) {
	value, valid := "0", "false"
	dimension, constantDimension := f.integerConstants[in.Args[1]]
	upper, constantUpper := f.integerConstants[in.Args[2]]
	for i, bound := range bounds {
		if constantDimension && dimension != int64(i+1) {
			continue
		}
		wantUpper := args[2].text
		if constantUpper {
			wantUpper = fmt.Sprint(upper)
		}
		chosen, _ := emitArrayBoundValue(f.line, fmt.Sprintf("%%fixed.bound%d.%d", in.ID, i), arrayDimension{lower: fmt.Sprint(bound.Lower), count: fmt.Sprint(int64(bound.Upper) - int64(bound.Lower) + 1)}, wantUpper)
		if constantDimension {
			value, valid = chosen, "true"
			break
		}
		f.line("%%fixed.dimension%d.%d = icmp eq i32 %s, %d", in.ID, i, args[1].text, i+1)
		f.line("%%fixed.selected%d.%d = select i1 %%fixed.dimension%d.%d, i32 %s, i32 %s", in.ID, i, in.ID, i, chosen, value)
		f.line("%%fixed.dimension.valid%d.%d = or i1 %s, %%fixed.dimension%d.%d", in.ID, i, valid, in.ID, i)
		value, valid = fmt.Sprintf("%%fixed.selected%d.%d", in.ID, i), fmt.Sprintf("%%fixed.dimension.valid%d.%d", in.ID, i)
	}
	f.line("%s = select i1 %s, i32 0, i32 9", valueName(in.ID), valid)
	f.line("%%fixed.bound.failed%d = icmp ne i32 %s, 0", in.ID, valueName(in.ID))
	f.results[in.ID] = result{condition: fmt.Sprintf("%%fixed.bound.failed%d", in.ID), status: valueName(in.ID), value: value, direct: true, recordError: true, source: in.Source}
}
