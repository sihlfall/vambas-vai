package llvm

import (
	"fmt"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ir"
)

// libraryName interns one NUL-terminated UTF-16 library constant per spelling.
func (m *module) libraryName(library string) string {
	if name, ok := m.libraryNames[library]; ok {
		return name
	}
	if m.libraryNames == nil {
		m.libraryNames = make(map[string]string)
	}
	units := append(utf16.Encode([]rune(library)), 0)
	elements := make([]string, len(units))
	for i, u := range units {
		elements[i] = fmt.Sprintf("i16 %d", u)
	}
	name := fmt.Sprintf("@vba.dll.library%d", len(m.libraryNames))
	m.libraryNames[library] = name
	m.literals = append(m.literals, fmt.Sprintf("%s = private constant [%d x i16] [%s]", name, len(units), strings.Join(elements, ", ")))
	return name
}

func (f *function) explicitExternalInstruction(in ir.Instruction, args []operand) operand {
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	switch in.Op {
	case ir.OpExternalAcquire:
		f.module.intrinsics["vbv_declare_begin_cached"] = "declare i32 @vbv_declare_begin_cached(ptr, ptr, ptr)"
		f.line("%s = call i32 @vbv_declare_begin_cached(ptr %%call%d, ptr %%declare.call%d, ptr @vba.declare.site%d)", name, in.ID, in.ID, in.External)
		f.pending(in)
	case ir.OpExternalResolve:
		x := f.module.program.Externals[in.External-1]
		lib := f.module.libraryName(x.Library)
		f.module.intrinsics["vbv_declare_resolve"] = "declare i32 @vbv_declare_resolve(ptr, ptr, ptr, ptr, i64)"
		f.line("%%external.owner%d = extractvalue %%vba.external.handle %s, 0", in.ID, args[0].text)
		f.line("%%external.entry%d = getelementptr %%vba.external.handle, ptr %s, i32 0, i32 1", in.ID, f.memory[in.Args[0]])
		f.line("%s = call i32 @vbv_declare_resolve(ptr %%external.owner%d, ptr %%external.entry%d, ptr %s, ptr %s, i64 %d)", name, in.ID, in.ID, lib, f.module.cstring(ir.ExternalEntryName(x)), len(x.Parameters))
		f.pending(in)
	case ir.OpExternalCodePage:
		f.module.intrinsics["vbv_declare_codepage"] = "declare i32 @vbv_declare_codepage(ptr)"
		f.line("%%external.owner%d = extractvalue %%vba.external.handle %s, 0", in.ID, args[0].text)
		f.line("%s = call i32 @vbv_declare_codepage(ptr %%external.owner%d)", name, in.ID)
	case ir.OpPrepareCallValue:
		if ir.CallValueDefault(in) {
			f.module.intrinsics["vbv_marshal_com_variant_default"] = "declare i32 @vbv_marshal_com_variant_default(ptr, ptr, ptr, ptr, ptr)"
			f.line("%s = call i32 @vbv_marshal_com_variant_default(ptr %s, ptr %%call%d, ptr %s, ptr %%error, %s)", name, f.callValueHeaders[in.ID], in.ID, args[0].text, f.locale(in))
			f.pending(in)
			break
		}
		f.module.intrinsics["vbv_marshal_com_variant_value"] = "declare i32 @vbv_marshal_com_variant_value(ptr, ptr, ptr)"
		f.line("%s = call i32 @vbv_marshal_com_variant_value(ptr %s, ptr %%call%d, ptr %s)", name, f.callValueHeaders[in.ID], in.ID, args[0].text)
		f.pending(in)
	case ir.OpCallValueHeader:
		f.line("%s = load %%vba.variant, ptr %s, align 16", name, f.callValueHeaders[in.Args[0]])
	case ir.OpBorrowVariantHeader:
		if args[0].typ.Scalar != ir.Variant {
			f.borrowTypedHeader(in, args[0])
			break
		}
		pointer := args[0].text
		if args[0].typ.Form != ir.Reference {
			pointer = f.memory[in.Args[0]]
		}
		f.module.intrinsics["vbv_marshal_borrow_variant_header"] = "declare void @vbv_marshal_borrow_variant_header(ptr, ptr)"
		f.line("call void @vbv_marshal_borrow_variant_header(ptr %s, ptr %s)", f.memory[in.ID], pointer)
		f.line("%s = load %%vba.variant, ptr %s, align 16", name, f.memory[in.ID])
	case ir.OpAnsiEncode:
		f.module.intrinsics["vbv_marshal_encode_ansi"] = "declare i32 @vbv_marshal_encode_ansi(ptr, ptr, i32)"
		destination := fmt.Sprintf("%%call%d", in.ID)
		if len(args) == 3 {
			destination = args[2].text
		}
		f.line("%s = call i32 @vbv_marshal_encode_ansi(ptr %s, ptr %s, i32 %s)", name, destination, f.memory[in.Args[0]], args[1].text)
		f.pending(in)
	case ir.OpAnsiDecode:
		f.module.intrinsics["vbv_marshal_decode_ansi"] = "declare i32 @vbv_marshal_decode_ansi(ptr, ptr, i32)"
		pointer := f.memory[in.Args[0]]
		if args[0].typ.Form == ir.Reference {
			pointer = args[0].text
		}
		f.line("%%ansi.source%d = load ptr, ptr %s, align 1", in.ID, pointer)
		f.line("%s = call i32 @vbv_marshal_decode_ansi(ptr %%call%d, ptr %%ansi.source%d, i32 %s)", name, in.ID, in.ID, args[1].text)
		f.pending(in)
	case ir.OpArrayAllocateLike, ir.OpArrayLength, ir.OpArrayFlatRef, ir.OpArrayIsFixed,
		ir.OpArrayReader, ir.OpArrayReaderSlot, ir.OpArrayReaderSource:
		return f.arrayConversionInstruction(in, args)

	case ir.OpDeclareRecordResultPrepare:
		f.prepareRecordResult(in)
	case ir.OpDeclareRecordResultImport:
		if f.module.podDeclareRecord(in.Type.Record) {
			f.line("%%pod.record.source%d = extractvalue %%vba.declare.record.result %s, 0, 0", in.ID, args[0].text)
			f.line("call void @vba.external.record.copy%d(ptr %%call%d, ptr %%pod.record.source%d)", in.Type.Record, in.ID, in.ID)
			f.results[in.ID] = result{condition: "false", callSlot: fmt.Sprintf("%%call%d", in.ID), source: in.Source}
			break
		}
		if !f.module.recordProfile(in.Type.Record).natural {
			f.line("%s = add i32 0,13", name)
		} else {
			f.line("%s", f.initializeStorage(fmt.Sprintf("%%call%d", in.ID), ir.Type{Scalar: ir.Record, Record: in.Type.Record}))
			f.module.intrinsics["vbv_record_transform"] = "declare i32 @vbv_record_transform(ptr,ptr,ptr)"
			f.line("%s = call i32 @vbv_record_transform(ptr %%call%d, ptr %s, ptr %s)", name, in.ID, f.memory[in.Args[0]], f.module.unicodeRecordAdapter(in.Type.Record))
		}
		f.pending(in)
	case ir.OpDeclareRecordArrayCheck:
		profile := f.module.recordProfile(args[0].typ.Record)
		status := "0"
		if !profile.natural || !profile.array {
			status = "13"
		}
		f.results[in.ID] = result{condition: fmt.Sprint(status != "0"), status: status, recordError: true, source: in.Source}
	case ir.OpExternalInvoke:
		x := f.module.program.Externals[in.External-1]
		f.line("%%external.current%d = load %%vba.external.handle, ptr %s, align 1", in.ID, f.memory[in.Args[0]])
		f.line("%%external.activation%d = extractvalue %%vba.external.handle %%external.current%d, 0", in.ID, in.ID)
		f.line("%%external.function%d = extractvalue %%vba.external.handle %%external.current%d, 1", in.ID, in.ID)
		arguments := make([]string, len(x.Parameters))
		for i, p := range x.Parameters {
			t, _ := ir.ExternalNativeType(p.Type)
			typ := f.module.foreignArgument(t)
			argument := args[i+1].text
			if p.ByRef {
				typ = "ptr"
			}
			if t.Scalar == ir.Variant && !p.ByRef && !p.Array {
				f.line("store %%vba.variant %s, ptr %%declare.byval%d.%d, align 16", argument, in.ID, i)
				argument = fmt.Sprintf("%%declare.byval%d.%d", in.ID, i)
				typ = "ptr"
				if f.module.target.pointerBits == 32 {
					typ = "ptr byval(%vba.variant) align 4"
				}
			} else if t.Scalar == ir.Variant && p.ByRef && !p.Array {
				if args[i+1].typ.Scalar == ir.BorrowedVariantHeader {
					argument = f.memory[in.Args[i+1]]
				}
			} else if p.Array && t.Scalar == ir.String {
				typ = "ptr"
			} else if p.Array {
				argument = f.prepareArrayArgument(in, i+1, args[i+1])
			} else if t.Scalar == ir.String {
				typ = "ptr"
				argument = f.memory[in.Args[i+1]]
				if !p.ByRef {
					f.line("%%external.string%d.%d = load ptr, ptr %s, align 1", in.ID, i, argument)
					argument = fmt.Sprintf("%%external.string%d.%d", in.ID, i)
				}
			}
			arguments[i] = typ + " " + argument
		}
		result, _ := ir.ExternalNativeType(x.ReturnType)
		foreignResult := f.module.foreignResult(result)
		prefix := name + " = "
		if result.Scalar == ir.Void {
			prefix = ""
			value.text = ""
		}
		if result.Scalar == ir.String {
			foreignResult = "ptr"
			prefix = fmt.Sprintf("%%external.return%d = ", in.ID)
		} else if result.Scalar == ir.Variant {
			foreignResult, prefix = "void", ""
			alignment := 16
			if f.module.target.pointerBits == 32 {
				alignment = 8
			}
			arguments = append([]string{fmt.Sprintf("ptr sret(%%vba.variant) align %d %s", alignment, f.memory[in.ID])}, arguments...)
		}
		if result.Scalar == ir.Record {
			owner := args[len(args)-1]
			f.line("%%external.record.buffer%d = extractvalue %%vba.declare.record.result %s, 0, 0", in.ID, owner.text)
			f.invokeRecordResult(in, result.Record, arguments)
			value.text = ""
		} else {
			f.line("%scall %s %s %%external.function%d(%s)", prefix, f.module.target.foreignCC(), foreignResult, in.ID, strings.Join(arguments, ", "))
		}
		// No runtime call may intervene between invocation and OS error capture.
		f.line("call void @vbv_declare_capture_error(ptr %%external.activation%d)", in.ID)
		if result.Scalar == ir.Variant {
			f.line("%s = load %%vba.variant, ptr %s, align 16", name, f.memory[in.ID])
		}
		if result.Scalar == ir.Record {
			size := f.module.recordLayouts[result.Record].size
			if size == 1 || size == 2 || size == 4 || size == 8 {
				f.line("store i%d %%external.return%d, ptr %%external.record.buffer%d, align 1", size*8, in.ID, in.ID)
			}
		}

		if result.Scalar == ir.String {
			f.line("%s = insertvalue %%vba.ansi.bstr zeroinitializer, ptr %%external.return%d, 0", name, in.ID)
		}
	case ir.OpExternalRelease, ir.OpAnsiRelease, ir.OpDispatchRelease, ir.OpArrayReaderRelease, ir.OpDeclareRecordResultRelease:
		f.clear(f.memory[in.Args[0]], args[0].typ)
		value.text = ""
	default:
		panic("LLVM backend received an unverified external operation")
	}
	return value
}
