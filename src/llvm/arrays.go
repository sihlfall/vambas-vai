package llvm

import (
	"fmt"
	"sihlfall.ch/vambas-vai/ir"
	"strings"
)

func objectArrayPointer(t ir.Type) string {
	if t.Class != 0 {
		return fmt.Sprintf("@vba.objectarray.class%d", t.Class)
	}
	return fmt.Sprintf("@vba.objectarray.builtin%d", t.Builtin)
}
func objectArrayMetadata(classes []ir.ClassDefinition) string {
	var out strings.Builder
	out.WriteString("%vba.objectarray.type = type { ptr, i32, ptr }\n")
	out.WriteString("%vba.array.operations = type { ptr, ptr, ptr, ptr, i32, i32 }\n")
	for i := 0; i <= 4; i++ {
		fmt.Fprintf(&out, "@vba.objectarray.builtin%d = private constant %%vba.objectarray.type { ptr null, i32 %d, ptr null }\n", i, i)
	}
	for _, c := range classes {
		fmt.Fprintf(&out, "@vba.objectarray.class%d = private constant %%vba.objectarray.type { ptr @vba.class.type%d, i32 0, ptr null }\n", c.ID, c.ID)
	}
	return out.String()
}

func (m *module) arrayStorageTag(t ir.Type) int {
	if ir.Array(t) {
		return m.variantTag(ir.ElementType(t))
	}
	return 0
}

// Typed arrays retain their declared element semantics through storage aliases
// and value copies, including fixed String widths. Variant sources still need
// runtime type recovery when unboxing.
func (m *module) arrayOperationKey(t ir.Type) string {
	key := fmt.Sprintf("tag%d.record%d.class%d.builtin%d", m.arrayStorageTag(t), t.Record, t.Class, t.Builtin)
	if t.StringLength != 0 {
		key += fmt.Sprintf(".fixed%d", t.StringLength)
	}
	return key
}

// Keep binding guards in emitted LLVM so known-valid slots and existing
// descriptors avoid a runtime call. The C entry only creates fresh storage.
func (m *module) objectArrayDescriptorHelper() string {
	const name = "@vba.objectarray.ensure_iid_descriptor"
	if m.objectArrayDescriptorGuard {
		return name
	}
	m.objectArrayDescriptorGuard = true
	m.arrayHelpers = append(m.arrayHelpers, `define internal i32 @vba.objectarray.ensure_iid_descriptor(ptr %slot, ptr %type) alwaysinline nounwind {
entry:
  %invalid = icmp eq ptr %slot, null
  br i1 %invalid, label %invalid.slot, label %check.array
invalid.slot:
  ret i32 13
check.array:
  %array = load ptr, ptr %slot, align 1
  %existing = icmp ne ptr %array, null
  br i1 %existing, label %done, label %create
done:
  ret i32 0
create:
  %error = call i32 @vbv_create_empty_object_array(ptr %slot, ptr %type)
  ret i32 %error
}
`)
	return name
}

func (f *function) arrayInstruction(in ir.Instruction, args []operand) operand {
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	switch in.Op {
	case ir.OpPrepareObjectArrayView:
		f.line("%s = call i32 %s(ptr %s, ptr %s)", name, f.module.objectArrayDescriptorHelper(), args[0].text, objectArrayPointer(args[0].typ))
		f.pending(in)
	case ir.OpParamArrayPack:
		var modes strings.Builder
		arguments := []string{"ptr " + args[0].text}
		for i, arg := range args[1:] {
			pointer := f.memory[in.Args[i+1]]
			if arg.typ.Form == ir.Reference {
				pointer = arg.text
				modes.WriteByte('r')
			} else {
				modes.WriteByte('v')
			}
			arguments = append(arguments, "ptr "+pointer)
		}
		f.line("%s = call i32 %s(%s)", name, f.module.paramArrayPack(modes.String()), strings.Join(arguments, ", "))
		f.pending(in)
	case ir.OpReleaseElement:
		f.clear(f.memory[in.Args[0]], args[0].typ)
		value.text = "0"
	case ir.OpArrayLocateRef:
		// Every typed locate is planned: fixed geometry, a stable snapshot, or
		// an ephemeral snapshot filled here from the evaluated reference.
		f.locateArray(in, args)
		f.arrayReferenceCheck(in)
	case ir.OpArrayRefAcquire:
		f.elementAcquire(in, args)
	case ir.OpArrayResize, ir.OpArrayIndex:
		if in.Op == ir.OpArrayResize && ir.Array(args[0].typ) {
			f.typedArrayResize(in, args)
			f.pending(in)
			break
		}
		if in.Op == ir.OpArrayIndex {
			f.captureIndex(in, args)
			f.pending(in)
			break
		}
		for i, arg := range args[3:] {
			f.line("%%array.arg%d.%d = getelementptr i32, ptr %%array.args%d, i32 %d", in.ID, i, in.ID, i)
			f.line("store i32 %s, ptr %%array.arg%d.%d, align 4", arg.text, in.ID, i)
		}
		iid := "null"
		if in.Class != 0 || in.Integer != 0 {
			iid = f.module.objectArrayIIDPointer(ir.Type{Scalar: ir.ArrayObject, Class: in.Class, Builtin: uint8(in.Integer)})
		}
		f.line("%s = call i32 @vbv_array_redim_variant(ptr %s, i32 %s, ptr %s, i32 %s, i32 %d, ptr %%array.args%d)", name, args[0].text, args[1].text, iid, args[2].text, (len(args)-3)/2, in.ID)
		f.pending(in)
	case ir.OpElementRef:
		if in.Type.Scalar == ir.FixedString {
			if pointer := f.elementPointers[in.Args[0]]; pointer != "" {
				value.text = pointer
			} else {
				f.line("%%fixed.element.slot%d = getelementptr %%vba.element, ptr %s, i32 0, i32 1", in.ID, f.memory[in.Args[0]])
				f.line("%s = load ptr, ptr %%fixed.element.slot%d, align 1", name, in.ID)
			}
			break
		}
		if in.Type.Scalar == ir.Variant {
			if f.variantOwners == nil {
				f.variantOwners = make(map[ir.ValueID]string)
			}
			f.variantOwners[in.ID] = f.memory[in.Args[0]]
		}
		if pointer := f.elementPointers[in.Args[0]]; pointer != "" {
			value.text = pointer
		} else if in.Type.Scalar == ir.Variant {
			f.line("%s = call ptr @vbv_variant_element_address(ptr %s)", name, f.memory[in.Args[0]])
		} else {
			f.line("%%element.slot%d = getelementptr %%vba.element, ptr %s, i32 0, i32 1", in.ID, f.memory[in.Args[0]])
			f.line("%s = load ptr, ptr %%element.slot%d, align 1", name, in.ID)
		}
	case ir.OpArrayErase:
		if args[0].typ.Scalar == ir.ArrayRecord {
			// Record rows retire while the old binding stays published.
			symbol := "vbv_record_array_erase_compiled"
			f.module.intrinsics[symbol] = "declare i32 @" + symbol + "(ptr,ptr)"
			f.line("%s = call i32 @%s(ptr %s, ptr %s)", name, symbol, args[0].text, f.module.arrayOperations(args[0].typ))
		} else if ir.Array(args[0].typ) {
			f.line("%s = call i32 @vbv_array_erase_compiled(ptr %s, ptr %s)", name, args[0].text, f.module.arrayOperations(args[0].typ))
		} else {
			f.line("%s = call i32 @vbv_array_erase_variant(ptr %s)", name, args[0].text)
		}
		f.pending(in)
	case ir.OpArrayBound:
		if bounds := f.arrayReferences[in.Args[0]].Bounds; len(bounds) != 0 {
			f.declaredArrayBound(in, args, bounds)
			break
		}
		if ir.Array(args[0].typ) {
			f.inlineArrayBound(in, args)
			break
		}
		f.line("%s = call i32 @vbv_array_bound_variant(ptr %%call%d, ptr %s, i32 %s, i32 %s)", name, in.ID, args[0].text, args[1].text, args[2].text)
		f.pending(in)
	case ir.OpReadReference:
		if ir.IntegralStorage(in.Type) {
			f.line("%s = load %s, ptr %s, align 1", name, f.scalar(in.Type), args[0].text)
			break
		}
		if ir.IsObject(in.Type) {
			f.line("%s = call i32 @vbv_object_load(ptr %%call%d, ptr %s, i32 0)", name, in.ID, args[0].text)
		} else if in.Type.Scalar == ir.Record {
			f.loadRecord(name, fmt.Sprintf("%%call%d", in.ID), args[0].text, in.Type.Record)
		} else if ir.Array(in.Type) {
			f.line("%%read%d = load ptr, ptr %s, align 1", in.ID, args[0].text)
			f.line("%s = call i32 @vbv_array_copy_compiled(ptr %%call%d, ptr %%read%d, ptr %s)", name, in.ID, in.ID, f.module.arrayOperations(in.Type))
		} else if in.Type.Scalar == ir.String {
			f.loadString(name, fmt.Sprintf("%%call%d", in.ID), args[0].text)
		} else if in.Type.Scalar == ir.Variant {
			load := "vbv_variant_load"
			if in.Integer != 0 {
				load = "vbv_variant_load_field"
			}
			f.line("%s = call i32 @%s(ptr %%call%d,ptr %s)", name, load, in.ID, args[0].text)
		} else {
			f.line("%%read%d = load %s, ptr %s, align 1", in.ID, f.scalar(in.Type), args[0].text)
			f.line("store %s %%read%d, ptr %%call%d, align 1", f.scalar(in.Type), in.ID, in.ID)
			f.line("%s = add i32 0, 0", name)
		}
		f.pending(in)
	case ir.OpWriteReference:
		target := args[0].typ
		target.Form = ir.Value
		if ir.IntegralStorage(target) {
			f.line("store %s %s, ptr %s, align 1", f.scalar(args[1].typ), args[1].text, args[0].text)
			break
		}
		if ir.IsObject(args[1].typ) {
			f.line("%s = call i32 @vbv_object_store(ptr %s, ptr %s)", name, args[0].text, args[1].text)
		} else if args[1].typ.Scalar == ir.Record {
			f.storePlainRecord(in, args[0].text, 1)
		} else if ir.Array(args[1].typ) {
			f.storeArray(in, args[0].text, 1, args[1])
		} else if ir.Managed(args[1].typ) {
			if args[1].typ.Scalar == ir.Variant {
				f.line("%s = call i32 @vbv_variant_store(ptr %s, ptr %s, %s)", name, args[0].text, f.memory[in.Args[1]], f.locale(in))
			} else {
				f.moveString(in, args[0].text, 1)
			}
		} else {
			f.line("store %s %s, ptr %s, align 1", f.scalar(args[1].typ), args[1].text, args[0].text)
			f.line("%s = add i32 0, 0", name)
		}
		f.pending(in)
	default:
		panic(fmt.Sprintf("unverified array operation %s", in.Op))
	}
	return value
}

// captureIndex indexes a captured Variant. Typed arrays use OpArrayLocateRef.
// The headers of the indices are borrowed until the call returns.
func (f *function) captureIndex(in ir.Instruction, args []operand) {
	for i, arg := range args[1:] {
		slot := fmt.Sprintf("%%array.arg%d.%d", in.ID, i)
		f.line("%s = getelementptr %%vba.variant, ptr %%array.args%d, i32 %d", slot, in.ID, i)
		if arg.typ.Scalar == ir.Variant {
			header := fmt.Sprintf("%%array.index%d.%d", in.ID, i)
			f.line("%s = load %%vba.variant, ptr %s, align 1", header, f.memory[in.Args[i+1]])
			f.line("store %%vba.variant %s, ptr %s, align 1", header, slot)
			continue
		}
		lines, _ := f.module.boxNumber("", slot, arg.typ, arg.text, fmt.Sprintf("%d.%d", in.ID, i))
		for _, line := range lines {
			f.line("%s", line)
		}
	}
	f.line("%s = call i32 @vbv_capture_index(ptr %%call%d,ptr %s,i32 %d,ptr %%array.args%d, %s)", valueName(in.ID), in.ID, f.memory[in.Args[0]], len(args)-1, in.ID, f.locale(in))
}
