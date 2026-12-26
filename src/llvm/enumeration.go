package llvm

import (
	"fmt"
	"sihlfall.ch/vambas-vai/ir"
	"strings"
)

func (m *module) enumerationMetadata() string {
	var out strings.Builder
	var entries []string
	for _, class := range m.program.Classes {
		if class.COM != nil {
			continue
		}
		for _, id := range class.Members {
			p := m.program.Procedures[id-1]
			if p.Invocation == nil || !p.Invocation.Enumeration {
				continue
			}
			entries = append(entries, fmt.Sprintf("{ptr,ptr} {ptr %s,ptr @vba.each.member%d}", classPointer(class.ID), id))
			// VbaEachMember forwards the acquisition's locale. Native members take
			// it as their final argument; compiled members have no such parameter.
			locale := ""
			if p.NativeSymbol != "" {
				locale = ",ptr %conversion_locale"
			}
			fmt.Fprintf(&out, "define internal i32 @vba.each.member%d(ptr %%error,ptr %%out,ptr %%self,ptr %%conversion_locale) {\nentry:\n  %%result = alloca ptr\n  store ptr null,ptr %%result\n  %%status = call i32 %s(ptr %%error,ptr %%result,ptr %%self%s)\n  %%object = load ptr,ptr %%result\n  %%bits = ptrtoint ptr %%object to i64\n  %%header = insertvalue %%vba.variant %s,i64 %%bits,4\n  store %%vba.variant %%header,ptr %%out,align 1\n  ret i32 %%status\n}\n", id, procedureEntryName(p), locale, m.variantLiteral(9, 0))
		}
	}
	fmt.Fprintf(&out, "@vba.each.classes.entries = private constant [%d x {ptr,ptr}] [%s]\n", len(entries), strings.Join(entries, ","))
	fmt.Fprintf(&out, "@vba.each.classes = private constant {i32,ptr} {i32 %d,ptr @vba.each.classes.entries}\n", len(entries))
	return out.String()
}

func (f *function) eachReceiver(in ir.Instruction, arg operand) string {
	if arg.typ.Scalar == ir.Variant {
		if arg.typ.Form == ir.Reference {
			return arg.text
		}
		return f.memory[in.Args[0]]
	}
	f.line("%%each.bits%d = ptrtoint ptr %s to i64", in.ID, arg.text)
	f.line("%%each.header%d = insertvalue %%vba.variant %s,i64 %%each.bits%d,4", in.ID, f.module.variantLiteral(9, 0), in.ID)
	f.line("store %%vba.variant %%each.header%d,ptr %%each.receiver%d,align 1", in.ID, in.ID)
	return fmt.Sprintf("%%each.receiver%d", in.ID)
}

func (f *function) enumerationInstruction(in ir.Instruction, args []operand) operand {
	name, m := valueName(in.ID), f.module
	value := operand{text: name, typ: in.Type}
	state := f.slots[in.Slot]
	switch in.Op {
	case ir.OpEachArray:
		m.intrinsics["vbv_each_array"] = "declare i32 @vbv_each_array(ptr,ptr,i16)"
		f.line("%%each.array%d = load ptr,ptr %s,align 1", in.ID, args[0].text)
		f.line("%s = call i32 @vbv_each_array(ptr %s,ptr %%each.array%d,i16 %d)", name, state, in.ID, m.arrayStorageTag(args[0].typ))
		f.pending(in)

	case ir.OpEachAdopt:
		source := f.eachReceiver(in, args[0])
		m.intrinsics["vbv_each_adopt"] = "declare i32 @vbv_each_adopt(ptr,ptr)"
		f.line("%s = call i32 @vbv_each_adopt(ptr %s,ptr %s)", name, state, source)
		f.pending(in)
	case ir.OpEachAcquire:
		source := f.eachReceiver(in, args[0])
		callee := "vbv_each_acquire"
		if in.Integer == 1 {
			callee = "vbv_each_acquire_object"
		}
		m.intrinsics[callee] = "declare i32 @" + callee + "(ptr,ptr,ptr,ptr,ptr)"
		f.line("store %%vba.error zeroinitializer,ptr %%error,align 1")
		f.line("%s = call i32 @%s(ptr %s,ptr %s,ptr @vba.each.classes,ptr %%error, %s)", name, callee, state, source, f.locale(in))
		f.pending(in)
		r := f.results[in.ID]
		r.runtimeOrigin = true
		f.results[in.ID] = r
	case ir.OpEachNext:
		m.intrinsics["vbv_each_next"] = "declare i32 @vbv_each_next(ptr,ptr,ptr,ptr,ptr)"
		f.line("%s = call i32 @vbv_each_next(ptr %%call%d,ptr %s,ptr %s,ptr %s, %s)", name, in.ID, state, args[0].text, m.callOrigin(), f.locale(in))
		f.pending(in)
		r := f.results[in.ID]
		r.capturedErr = true
		f.results[in.ID] = r
	case ir.OpEachObjectNext:
		m.intrinsics["vbv_each_object_next"] = "declare i32 @vbv_each_object_next(ptr,ptr,ptr,ptr,i32,ptr,ptr)"
		f.line("%s = call i32 @vbv_each_object_next(ptr %%call%d,ptr %s,ptr %s,ptr %s,i32 %d,ptr %s, %s)", name, in.ID, state, args[0].text, classPointer(in.Class), in.Integer, m.callOrigin(), f.locale(in))
		f.pending(in)
		r := f.results[in.ID]
		r.capturedErr = true
		f.results[in.ID] = r
	case ir.OpEachUnknown:
		f.line("%s = add i32 0,13", name)
		f.pending(in)
	case ir.OpEachObjectCheck, ir.OpEachMissing:
		f.line("%%each.nothing%d = icmp eq ptr %s,null", in.ID, args[0].text)
		status := 0
		if in.Op == ir.OpEachMissing {
			status = 438
		}
		f.line("%s = select i1 %%each.nothing%d,i32 424,i32 %d", name, in.ID, status)
		f.pending(in)
	case ir.OpEachClear:
		m.intrinsics["vbv_each_clear_variant"] = "declare i32 @vbv_each_clear_variant(ptr)"
		f.line("%s = call i32 @vbv_each_clear_variant(ptr %s)", name, args[0].text)
		f.pending(in)
	case ir.OpEachIndex:
		f.line("%%each.kind.ptr%d = getelementptr %%vba.enumerator,ptr %s,i32 0,i32 2", in.ID, state)
		f.line("%%each.kind%d = load i32,ptr %%each.kind.ptr%d", in.ID, in.ID)
		f.line("%%each.inactive%d = icmp eq i32 %%each.kind%d,0", in.ID, in.ID)
		f.line("%%each.index.ptr%d = getelementptr %%vba.enumerator,ptr %s,i32 0,i32 1", in.ID, state)
		f.line("%s = load i64,ptr %%each.index.ptr%d", name, in.ID)
		f.results[in.ID] = result{condition: fmt.Sprintf("%%each.inactive%d", in.ID), status: "92", direct: true, value: name, recordError: true, source: in.Source}
	case ir.OpEachCount:
		m.eachArrays = true
		f.line("%%each.descriptor%d = load ptr,ptr %s", in.ID, state)
		f.line("%s = call i64 @vba.each.count(ptr %%each.descriptor%d)", name, in.ID)
	case ir.OpEachElement:
		m.eachArrays = true
		f.line("%%each.descriptor%d = load ptr,ptr %s", in.ID, state)
		f.line("%%each.data.ptr%d = getelementptr %%vba.array,ptr %%each.descriptor%d,i32 0,i32 4", in.ID, in.ID)
		f.line("%%each.data%d = load ptr,ptr %%each.data.ptr%d,align 1", in.ID, in.ID)
		element := ir.SuccessType(in.Type)
		element.Form = ir.Value
		f.line("%s = getelementptr %s,ptr %%each.data%d,i64 %s", name, f.scalar(element), in.ID, args[0].text)
	case ir.OpEachAdvance:
		f.line("%%each.index.ptr%d = getelementptr %%vba.enumerator,ptr %s,i32 0,i32 1", in.ID, state)
		f.line("%%each.index%d = load i64,ptr %%each.index.ptr%d", in.ID, in.ID)
		f.line("%%each.advanced%d = add i64 %%each.index%d,1", in.ID, in.ID)
		f.line("store i64 %%each.advanced%d,ptr %%each.index.ptr%d", in.ID, in.ID)
		value.text = ""
	case ir.OpEachSourceRelease:
		f.line("%%each.source.tag%d = load i16,ptr %s,align 1", in.ID, args[0].text)
		f.line("%%each.source.array%d = and i16 %%each.source.tag%d,8192", in.ID, in.ID)
		f.line("%%each.source.keep%d = icmp ne i16 %%each.source.array%d,0", in.ID, in.ID)
		drop, done := fmt.Sprintf("each.source.drop%d", in.ID), fmt.Sprintf("each.source.done%d", in.ID)
		f.current.branch(fmt.Sprintf("%%each.source.keep%d", in.ID), done, drop)
		f.current = f.newBlock(drop)
		f.line("call void @vbv_variant_clear(ptr %s)", args[0].text)
		f.current.jump(done)
		f.current = f.newBlock(done)
		value.text = ""
	case ir.OpUnknownReference:
		m.intrinsics["vbv_unknown_reference"] = "declare i32 @vbv_unknown_reference(ptr,ptr)"
		f.line("%s = call i32 @vbv_unknown_reference(ptr %%call%d,ptr %s)", name, in.ID, f.memory[in.Args[0]])
		f.pending(in)
	}
	return value
}

const eachCountHelper = `define internal i64 @vba.each.count(ptr %array) alwaysinline nounwind {
entry:
  %rank16 = load i16,ptr %array,align 1
  %rank = zext i16 %rank16 to i32
  br label %dimensions
dimensions:
  %dimension = phi i32 [0,%entry],[%next,%bound]
  %count = phi i64 [1,%entry],[%product,%bound]
  %more = icmp ult i32 %dimension,%rank
  br i1 %more,label %bound,label %done
bound:
  %cell = getelementptr %vba.array,ptr %array,i32 0,i32 5,i32 %dimension,i32 0
  %extent32 = load i32,ptr %cell,align 1
  %extent = zext i32 %extent32 to i64
  %product = mul i64 %count,%extent
  %next = add i32 %dimension,1
  br label %dimensions
done:
  ret i64 %count
}`
