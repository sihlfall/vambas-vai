package llvm

import (
	"fmt"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ir"
)

func (m *module) callOrigin() string {
	if _, ok := m.intrinsics["vba.call.origin"]; !ok {
		source := m.stringLiteral(utf16.Encode([]rune(m.program.Name)))
		m.intrinsics["vba.call.origin"] = fmt.Sprintf("@vba.call.origin = private constant {%%vba.string,%%vba.string} {%%vba.string %s,%%vba.string zeroinitializer}", source)
	}
	return "@vba.call.origin"
}

func (m *module) callName(name string) string {
	literal := m.stringLiteral(utf16.Encode([]rune(name)))
	return strings.TrimSuffix(strings.TrimPrefix(literal, "{ptr "), "}")
}

func (f *function) callFrameField(id ir.ValueID, field int) string {
	return fmt.Sprintf("%%call.frame%d.%d", id, field)
}

func (f *function) vtableInvoke(in ir.Instruction, args []operand) operand {
	m := f.module
	callee := m.program.Procedures[in.Callee-1]
	method := callee.COMMember.VTable
	arguments := []string{"ptr " + args[0].text}
	for i, id := range callee.Parameters[1:] {
		param := callee.Slots[id-1]
		t := "ptr"
		actual := args[i+1].text
		if param.Type.Scalar == ir.LongPtr && !param.ByRef {
			actual = fmt.Sprintf("%%vtable.pointer%d.%d", in.ID, i)
			f.line("%s = inttoptr %s %s to ptr", actual, m.scalar(param.Type), args[i+1].text)
		} else if !param.ByRef {
			t = m.foreignArgument(param.Type)
		}
		arguments = append(arguments, t+" "+actual)
	}
	result := callee.ReturnType
	returnType := m.foreignResult(result)
	name := valueName(in.ID)
	capture := name + " = "
	if method.HRESULT {
		returnType = "i32"
		capture = fmt.Sprintf("%%vtable.hr%d = ", in.ID)
		if ir.IsObject(result) {
			arguments = append(arguments, "ptr "+args[len(args)-1].text)
		} else if result.Scalar != ir.Void {
			f.line("store %s %s, ptr %%call%d", m.scalar(result), zero(result), in.ID)
			arguments = append(arguments, fmt.Sprintf("ptr %%call%d", in.ID))
		}
	} else if result.Scalar == ir.Void {
		capture = ""
		name = ""
	}
	m.intrinsics["vbv_marshal_scope_enter"] = "declare void @vbv_marshal_scope_enter(ptr)"
	m.intrinsics["vbv_marshal_scope_leave"] = "declare void @vbv_marshal_scope_leave(ptr)"
	f.line("call void @vbv_marshal_scope_enter(ptr %%vtable.scope%d)", in.ID)
	f.line("%%vtable.base%d = load ptr, ptr %s", in.ID, args[0].text)
	f.line("%%vtable.slot%d = getelementptr ptr, ptr %%vtable.base%d, i32 %d", in.ID, in.ID, method.Slot)
	f.line("%%vtable.method%d = load ptr, ptr %%vtable.slot%d", in.ID, in.ID)
	f.line("%scall %s %s %%vtable.method%d(%s)", capture, m.target.foreignCC(), returnType, in.ID, strings.Join(arguments, ", "))
	f.line("call void @vbv_marshal_scope_leave(ptr %%vtable.scope%d)", in.ID)
	if method.HRESULT {
		m.intrinsics["vbv_marshal_call_failure"] = "declare i32 @vbv_marshal_call_failure(ptr,i32,ptr,ptr)"
		f.line("%s = call i32 @vbv_marshal_call_failure(ptr null, i32 %%vtable.hr%d, ptr null, ptr %s)", name, in.ID, m.callOrigin())
		f.pending(in)
	}
	return operand{text: name, typ: in.Type}
}

func (f *function) comCallInstruction(in ir.Instruction, args []operand) operand {
	m := f.module
	name := valueName(in.ID)
	value := operand{text: name, typ: in.Type}
	switch in.Op {
	case ir.OpCallArgument:
		m.intrinsics["vbv_marshal_call_argument"] = "declare i32 @vbv_marshal_call_argument(ptr,ptr,i16,ptr)"
		f.line("%s = call i32 @vbv_marshal_call_argument(ptr %%call%d,ptr %s,i16 %d, %s)", name, in.ID, f.memory[in.Args[0]], in.Integer, f.locale(in))
		f.pending(in)
	case ir.OpCallLet:
		m.intrinsics["vbv_marshal_call_let"] = "declare i32 @vbv_marshal_call_let(ptr,ptr,i32,ptr,ptr)"
		f.line("%s = call i32 @vbv_marshal_call_let(ptr %%call%d,ptr %s,i32 %d,ptr %s, %s)", name, in.ID, f.memory[in.Args[0]], in.Integer, m.callOrigin(), f.locale(in))
		f.pending(in)
	case ir.OpCallConvert:
		if ir.IsObject(in.Type) {
			m.intrinsics["vbv_marshal_call_set"] = "declare i32 @vbv_marshal_call_set(ptr,ptr)"
			f.line("%s = call i32 @vbv_marshal_call_set(ptr %%call%d,ptr %s)", name, in.ID, f.memory[in.Args[0]])
			f.pending(in)
			break
		}
		m.intrinsics["vbv_marshal_call_scalar_source"] = "declare i32 @vbv_marshal_call_scalar_source(ptr,ptr,i16)"
		f.line("%%call.scalar.status%d = call i32 @vbv_marshal_call_scalar_source(ptr %%call.scalar%d,ptr %s,i16 %d)", in.ID, in.ID, f.memory[in.Args[0]], m.variantTag(in.Type))
		f.line("%%call.scalar.ok%d = icmp eq i32 %%call.scalar.status%d,0", in.ID, in.ID)
		convert, reject, done := fmt.Sprintf("call.convert%d", in.ID), fmt.Sprintf("call.convert.reject%d", in.ID), fmt.Sprintf("call.convert.done%d", in.ID)
		f.current.branch(fmt.Sprintf("%%call.scalar.ok%d", in.ID), convert, reject)
		f.current = f.newBlock(convert)
		f.line("%%call.convert.status%d = call i32 @vbv_variant_to_at(ptr %%call%d,ptr %%call.scalar%d,i32 %d,ptr %%error, %s)", in.ID, in.ID, in.ID, m.variantTag(in.Type), f.locale(in))
		f.current.jump(done)
		f.current = f.newBlock(reject)
		f.current.jump(done)
		f.current = f.newBlock(done)
		f.line("%s = phi i32 [%%call.convert.status%d,%%%s],[%%call.scalar.status%d,%%%s]", name, in.ID, convert, in.ID, reject)
		f.pending(in)
	case ir.OpCallQuery:
		source := args[0].text
		receiver := fmt.Sprintf("%%call.query%d", in.ID)
		if args[0].typ.Scalar == ir.InvocationCapture {
			m.intrinsics["vbv_marshal_call_object"] = "declare i32 @vbv_marshal_call_object(ptr,ptr,i32)"
			application := 0
			if in.Member == "" {
				application = 1 + int(in.Integer)
			}
			f.line("%%call.receiver.status%d = call i32 @vbv_marshal_call_object(ptr %%call.source%d,ptr %s,i32 %d)", in.ID, in.ID, f.memory[in.Args[0]], application)
			f.line("%%call.receiver%d = load ptr,ptr %%call.source%d", in.ID, in.ID)
			source = fmt.Sprintf("%%call.receiver%d", in.ID)
			f.line("%%call.receiver.ok%d = icmp eq i32 %%call.receiver.status%d,0", in.ID, in.ID)
			f.line("%%call.has.receiver%d = icmp ne ptr %s,null", in.ID, source)
			f.line("%s = and i1 %%call.receiver.ok%d,%%call.has.receiver%d", receiver, in.ID, in.ID)
		} else {
			f.line("%s = icmp ne ptr %s,null", receiver, source)
			f.line("%%call.receiver.status%d = select i1 %s,i32 0,i32 91", in.ID, receiver)
		}
		query, skip, done := fmt.Sprintf("call.query.block%d", in.ID), fmt.Sprintf("call.skip%d", in.ID), fmt.Sprintf("call.queried%d", in.ID)
		f.current.branch(receiver, query, skip)
		f.current = f.newBlock(query)
		m.intrinsics["vbv_marshal_call_failure"] = "declare i32 @vbv_marshal_call_failure(ptr,i32,ptr,ptr)"
		queryStatus := "0"
		declared := in.Class != 0 && args[0].typ == ir.DeclaredAs(in.Class)
		selected := in.Class != 0 && args[0].typ == ir.ViewOf(in.Class)
		if selected || declared && m.target.triple != "" && !m.target.windows() {
			f.line("%s", m.retainSelectedObject(args[0]))
			f.line("store ptr %s, ptr %%call%d, align 1", source, in.ID)
		} else {
			iid := "@vba.call.iid.dispatch"
			if in.Class == 0 {
				m.intrinsics["vba.call.iid.dispatch"] = "@vba.call.iid.dispatch = private constant [16 x i8] [i8 0,i8 4,i8 2,i8 0,i8 0,i8 0,i8 0,i8 0,i8 -64,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0,i8 70]"
			} else {
				iid = fmt.Sprintf("@vba.class.reference%d", in.Class)
			}
			acquire := "vbv_marshal_call_query"
			if declared {
				acquire = "vbv_marshal_call_declared"
			}
			m.intrinsics[acquire] = fmt.Sprintf("declare i32 @%s(ptr,ptr,ptr)", acquire)
			f.line("%%call.query.hr%d = call i32 @%s(ptr %%call%d,ptr %s,ptr %s)", in.ID, acquire, in.ID, source, iid)
			queryStatus = fmt.Sprintf("%%call.query.status%d", in.ID)
			f.line("%s = call i32 @vbv_marshal_call_failure(ptr null,i32 %%call.query.hr%d,ptr null,ptr %s)", queryStatus, in.ID, m.callOrigin())
		}
		f.current.jump(done)
		f.current = f.newBlock(skip)
		f.line("%%call.receiver.hr%d = or i32 %%call.receiver.status%d,-2146828288", in.ID, in.ID)
		f.line("%%call.receiver.failure%d = call i32 @vbv_marshal_call_failure(ptr null,i32 %%call.receiver.hr%d,ptr null,ptr %s)", in.ID, in.ID, m.callOrigin())
		f.current.jump(done)
		f.current = f.newBlock(done)
		f.line("%s = phi i32 [%s,%%%s],[%%call.receiver.failure%d,%%%s]", name, queryStatus, query, in.ID, skip)
		f.pending(in)
	case ir.OpCallNames:
		count := len(in.Names) + 1
		var names []string
		for _, text := range append([]string{in.Member}, in.Names...) {
			names = append(names, "ptr "+m.callName(text))
		}
		global := fmt.Sprintf("@vba.call.names.%d.%d", f.procedure.ID, in.ID)
		m.intrinsics[global] = fmt.Sprintf("%s = private constant [%d x ptr] [%s]", global, count, strings.Join(names, ","))
		for i := 0; i < count; i++ {
			f.line("%%call.id%d.%d = getelementptr [%d x i32],ptr %%call.ids%d,i32 0,i32 %d", in.ID, i, count, in.ID, i)
			f.line("store i32 -1,ptr %%call.id%d.%d", in.ID, i)
		}
		m.intrinsics["vbv_marshal_call_names"] = "declare i32 @vbv_marshal_call_names(ptr,ptr,i32,ptr)"
		m.intrinsics["vbv_marshal_call_name_failure"] = "declare i32 @vbv_marshal_call_name_failure(i32,i32,ptr)"
		f.line("%%call.names.hr%d = call i32 @vbv_marshal_call_names(ptr %s,ptr %s,i32 %d,ptr %%call.ids%d)", in.ID, args[0].text, global, count, in.ID)
		f.line("%%call.member%d = load i32,ptr %%call.ids%d", in.ID, in.ID)
		f.line("%s = call i32 @vbv_marshal_call_name_failure(i32 %%call.names.hr%d,i32 %%call.member%d,ptr %s)", name, in.ID, in.ID, m.callOrigin())
		f.pending(in)
		r := f.results[in.ID]
		r.callSlot, r.direct, r.value = "", true, fmt.Sprintf("%%call.ids%d", in.ID)
		f.results[in.ID] = r
	case ir.OpCallInvoke:
		start, member, ids := 2, fmt.Sprint(in.Integer), ""
		if len(args) > start && args[start].typ.Scalar == ir.CallNames {
			ids = args[start].text
			f.line("%%call.dispid%d = load i32,ptr %s", in.ID, ids)
			member = fmt.Sprintf("%%call.dispid%d", in.ID)
			start++
		}
		count := len(args) - start
		for i, arg := range args[start:] {
			header := arg.text
			if arg.typ.Scalar == ir.VariantSlotRef {
				header = fmt.Sprintf("%%call.header%d.%d", in.ID, i)
				f.line("%s = load %%vba.variant,ptr %s,align 8", header, f.memory[in.Args[start+i]])
			}
			f.line("%%call.arg%d.%d = getelementptr [%d x %%vba.variant],ptr %%call.args%d,i32 0,i32 %d", in.ID, i, count, in.ID, i)
			f.line("store %%vba.variant %s,ptr %%call.arg%d.%d,align 1", header, in.ID, i)
		}
		parameter := 1
		for i, text := range in.Names {
			id := "-3"
			if text != "\x01value" {
				f.line("%%call.named.id%d.%d = getelementptr i32,ptr %s,i32 %d", in.ID, i, ids, parameter)
				f.line("%%call.named.value%d.%d = load i32,ptr %%call.named.id%d.%d", in.ID, i, in.ID, i)
				id = fmt.Sprintf("%%call.named.value%d.%d", in.ID, i)
				parameter++
			}
			f.line("%%call.named%d.%d = getelementptr [%d x i32],ptr %%call.named%d,i32 0,i32 %d", in.ID, i, len(in.Names), in.ID, i)
			f.line("store i32 %s,ptr %%call.named%d.%d", id, in.ID, i)
		}
		result := f.callFrameField(in.ID, 0)
		if in.Invocation&ir.InvokeDiscard != 0 || in.Invocation&(ir.InvokeLet|ir.InvokeSet) != 0 {
			result = "null"
		}
		m.intrinsics["vbv_marshal_call_invoke"] = "declare i32 @vbv_marshal_call_invoke(ptr,i32,i16,ptr,i32,ptr,i32,ptr,ptr,ptr,ptr)"
		locale := f.locale(in)
		array := args[1].typ.Scalar == ir.InvocationCapture && ids == "" && in.Integer == 0
		if array {
			f.line("%%call.is.array%d = icmp eq ptr %s,null", in.ID, args[0].text)
			f.current.branch(fmt.Sprintf("%%call.is.array%d", in.ID), fmt.Sprintf("call.array%d", in.ID), fmt.Sprintf("call.dispatch%d", in.ID))
			f.current = f.newBlock(fmt.Sprintf("call.array%d", in.ID))
			m.intrinsics["vbv_marshal_call_array"] = "declare i32 @vbv_marshal_call_array(ptr,ptr,i16,ptr,i32,ptr)"
			f.line("%%call.array.hr%d = call i32 @vbv_marshal_call_array(ptr %s,ptr %s,i16 %d,ptr %%call.args%d,i32 %d, %s)", in.ID, result, f.memory[in.Args[1]], in.Invocation&^ir.InvokeDiscard, in.ID, count, locale)
			f.current.jump(fmt.Sprintf("call.invoked%d", in.ID))
			f.current = f.newBlock(fmt.Sprintf("call.dispatch%d", in.ID))
		}
		f.line("%%call.dispatch.hr%d = call i32 @vbv_marshal_call_invoke(ptr %s,i32 %s,i16 %d,ptr %%call.args%d,i32 %d,ptr %%call.named%d,i32 %d,ptr %s,ptr %s,ptr %s, %s)", in.ID, args[0].text, member, in.Invocation&^ir.InvokeDiscard, in.ID, count, in.ID, len(in.Names), result, f.callFrameField(in.ID, 1), f.callFrameField(in.ID, 3), locale)
		if array {
			f.current.jump(fmt.Sprintf("call.invoked%d", in.ID))
			f.current = f.newBlock(fmt.Sprintf("call.invoked%d", in.ID))
			f.line("%%call.hr%d = phi i32 [%%call.array.hr%d,%%call.array%d],[%%call.dispatch.hr%d,%%call.dispatch%d]", in.ID, in.ID, in.ID, in.ID, in.ID)
		} else {
			f.line("%%call.hr%d = add i32 %%call.dispatch.hr%d,0", in.ID, in.ID)
		}

		f.line("store i32 %%call.hr%d,ptr %s", in.ID, f.callFrameField(in.ID, 2))
		value.text = "zeroinitializer"
	case ir.OpCallFailure:
		frame := in.Args[1]
		m.intrinsics["vbv_marshal_call_failure"] = "declare i32 @vbv_marshal_call_failure(ptr,i32,ptr,ptr)"
		f.line("%%call.status.hr%d = load i32,ptr %s", in.ID, f.callFrameField(frame, 2))
		f.line("%s = call i32 @vbv_marshal_call_failure(ptr %s,i32 %%call.status.hr%d,ptr %s,ptr %s)", name, args[0].text, in.ID, f.callFrameField(frame, 1), m.callOrigin())
		f.pending(in)
	case ir.OpCallResult:
		m.intrinsics["vbv_marshal_call_result_take"] = "declare void @vbv_marshal_call_result_take(ptr,ptr)"
		f.line("call void @vbv_marshal_call_result_take(ptr %s,ptr %s)", f.memory[in.ID], f.callFrameField(in.Args[0], 0))
		f.line("%s = load %%vba.variant,ptr %s,align 1", name, f.memory[in.ID])
	case ir.OpCallRelease:
		f.clear(f.memory[in.Args[0]], args[0].typ)
		value.text = ""
	}
	if in.Op == ir.OpCallFailure || in.Op == ir.OpCallNames || in.Op == ir.OpCallQuery || in.Op == ir.OpCallLet {
		r := f.results[in.ID]
		r.capturedErr = true
		f.results[in.ID] = r
	}
	return value
}
