package llvm

import (
	"fmt"

	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Each incoming entry is already an executable, typed CFG. This emitter performs only
// storage layout, leaf-call ABI lowering and mechanical branch/slot emission.
// Formal choices and all publication/cleanup paths come from semantic IR.
func (m *module) comEntry(p *ir.Procedure) string {
	var out strings.Builder
	line := func(format string, args ...any) { fmt.Fprintf(&out, "  "+format+"\n", args...) }
	slot := func(id ir.SlotID) string { return fmt.Sprintf("%%receive.slot%d", id) }
	declare := func(name, result string, parameters ...string) {
		switch name {
		case "vbv_object_check", "vbv_object_retain", "vbv_object_clear", "vbv_variant_clear", "vbv_variant_to":
			return
		}
		m.intrinsics[name] = fmt.Sprintf("declare %s @%s(%s)", result, name, strings.Join(parameters, ", "))
	}
	if p.COMPublic != nil {
		fmt.Fprintf(&out, "; %s\ndefine internal i32 @vba.com.public%d(ptr %%context, ptr %%object, ptr %%arguments, i32 %%count, ptr %%result, ptr %%bad, ptr %%conversion_locale) {\nentry:\n", comment(p.Name), p.ID)
		line("%%public.error = alloca [4 x i32], align 4")
		line("store [4 x i32] zeroinitializer, ptr %%public.error")
	} else {
		fmt.Fprintf(&out, "; %s\ndefine internal i32 %s(ptr %%context, ptr %%invoke, ptr %%arguments, ptr %%bad, ptr %%conversion_locale) {\nentry:\n", comment(p.Name), comEventThunkName("receive", p.COMReceiver.Event))
	}
	for _, s := range p.Slots {
		typ := m.scalar(s.Type)
		initial := "zeroinitializer"
		if typ == "ptr" {
			initial = "null"
		} else if typ == "i32" || typ == "i16" || typ == "i8" || typ == "i64" {
			initial = "0"
		}
		line("%s = alloca %s, align 16", slot(s.ID), typ)
		line("store %s %s, ptr %s, align 16", typ, initial, slot(s.ID))
	}
	n := 0
	if p.COMReceiver != nil {
		n = len(m.program.Event(p.COMReceiver.Event).Parameters)
	}
	line("%%receive.arguments = alloca [%d x ptr], align 8", n)
	line("br label %%receive.block1")
	for _, s := range p.Statements {
		fmt.Fprintf(&out, "receive.block%d:\n", s.ID)
		values := make(map[ir.ValueID]operand)
		for _, in := range s.Instructions {
			name := valueName(in.ID)
			v := operand{text: name, typ: in.Type}
			args := make([]operand, len(in.Args))
			for i, id := range in.Args {
				args[i] = values[id]
			}
			a := func(i int) string { return args[i].text }
			leaf := func(fn string, parameters []string, actual ...string) {
				declare(fn, "i32", parameters...)
				line("%s = call i32 @%s(%s)", name, fn, strings.Join(actual, ", "))
			}
			arrayValue := func(ptr string) string {
				x := fmt.Sprintf("%%receive.array%d", in.ID)
				line("%s = load ptr, ptr %s, align 1", x, ptr)
				return x
			}
			tag := func(value string) string {
				x := fmt.Sprintf("%%receive.tag%d", in.ID)
				line("%s = trunc i32 %s to i16", x, value)
				return x
			}
			switch in.Op {
			case ir.OpConstant:
				v.text = strconv.FormatInt(in.Integer, 10)
				if in.Type.Scalar == ir.COMPointer {
					v.text = "null"
				}
			case ir.OpLoad:
				line("%s = load %s, ptr %s, align 1", name, m.scalar(in.Type), slot(in.Slot))
			case ir.OpStore:
				line("store %s %s, ptr %s, align 1", m.scalar(args[0].typ), a(0), slot(in.Slot))
			case ir.OpAddress:
				v.text = slot(in.Slot)
			case ir.OpEqual, ir.OpNotEqual, ir.OpLess:
				predicate := map[ir.Op]string{ir.OpEqual: "eq", ir.OpNotEqual: "ne", ir.OpLess: "slt"}[in.Op]
				line("%%receive.cmp%d = icmp %s %s %s, %s", in.ID, predicate, m.scalar(args[0].typ), a(0), a(1))
				line("%s = sext i1 %%receive.cmp%d to i16", name, in.ID)
			case ir.OpAnd, ir.OpOr:
				op := "and"
				if in.Op == ir.OpOr {
					op = "or"
				}
				line("%s = %s %s %s, %s", name, op, m.scalar(in.Type), a(0), a(1))
			case ir.OpCOMArgument:
				// The sink resolves positional and named arguments into a
				// declaration-ordered vector of borrowed headers.
				line("%%receive.argument%d = getelementptr ptr, ptr %%arguments, i32 %d", in.ID, in.Integer)
				line("%s = load ptr, ptr %%receive.argument%d, align 1", name, in.ID)
			case ir.OpCOMHeaderTag:
				line("%%receive.vt%d = load i16, ptr %s, align 1", in.ID, a(0))
				line("%s = zext i16 %%receive.vt%d to i32", name, in.ID)
			case ir.OpCOMHeaderPointer:
				line("%%receive.payload%d = getelementptr i8, ptr %s, i32 8", in.ID, a(0))
				line("%s = load ptr, ptr %%receive.payload%d, align 1", name, in.ID)
			case ir.OpCOMHeaderPayload:
				line("%s = getelementptr i8, ptr %s, i32 8", name, a(0))
			case ir.OpCOMPointerReference, ir.OpCOMReferencePointer:
				v.text = a(0)
			case ir.OpCOMPointerRead:
				line("%s = load ptr, ptr %s, align 1", name, a(0))
			case ir.OpCOMVariantIndirect:
				leaf("vbv_marshal_variant_indirect", []string{"ptr", "ptr"}, "ptr "+a(0), "ptr "+a(1))
			case ir.OpCOMScalarSource:
				leaf("vbv_marshal_variant_scalar_source", []string{"ptr"}, "ptr "+a(0))
			case ir.OpCOMArrayInputCheck:
				arr := arrayValue(a(0))
				element := tag(a(1))
				leaf("vbv_marshal_array_input_check", []string{"ptr", "i16"}, "ptr "+arr, "i16 "+element)
			case ir.OpCOMVariantImport:
				leaf("vbv_marshal_variant_import", []string{"ptr", "ptr"}, "ptr "+a(0), "ptr "+a(1))
			case ir.OpCOMInterfaceQuery:
				iid := [16]byte{0, 4, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46}
				if in.Class != 0 {
					iid = m.program.Classes[in.Class-1].COM.IID
				}
				global := fmt.Sprintf("vba.receive.iid.%d", in.Class)
				m.intrinsics[global] = "@" + global + " = private constant " + guidConstant(iid) + ", align 4"
				leaf("vbv_marshal_interface_query", []string{"ptr", "ptr", "ptr"}, "ptr "+a(0), "ptr "+a(1), "ptr @"+global)
			case ir.OpCOMInterfacePublish:
				declare("vbv_marshal_interface_publish", "void", "ptr", "ptr")
				line("call void @vbv_marshal_interface_publish(ptr %s, ptr %s)", a(0), a(1))
			case ir.OpCOMDispatchImport:
				leaf("vbv_marshal_dispatch_import", []string{"ptr", "ptr"}, "ptr "+a(0), "ptr "+a(1))
			case ir.OpCOMDispatchExport:
				source := arrayValue(a(1))
				leaf("vbv_com_dispatch_export", []string{"ptr", "ptr"}, "ptr "+a(0), "ptr "+source)
			case ir.OpCOMObjectConstraint:
				if in.Class != 0 {
					leaf("vbv_class_rebind", []string{"ptr", "ptr"}, "ptr "+a(0), "ptr "+classPointer(in.Class))
				} else {
					source := arrayValue(a(0))
					leaf("vbv_object_check", []string{"ptr", "i32"}, "ptr "+source, fmt.Sprintf("i32 %d", in.Integer))
				}
			case ir.OpCOMObjectSelect:
				leaf("vbv_class_select_slot", []string{"ptr", "ptr", "ptr"},
					"ptr "+a(0), "ptr "+a(1), "ptr "+classPointer(in.Class))
			case ir.OpCOMObjectRetain:
				key := in.Args[0]
				line("%%receive.retain%d = load ptr, ptr %s, align 1", key, a(1))
				declare("vbv_object_retain", "void", "ptr")
				line("call void @vbv_object_retain(ptr %%receive.retain%d)", key)
				line("store ptr %%receive.retain%d, ptr %s, align 1", key, a(0))
			case ir.OpCOMScalarConvert:
				leaf("vbv_variant_to", []string{"ptr", "ptr", "i32", "ptr"}, "ptr "+a(0), "ptr "+a(1), fmt.Sprintf("i32 %d", m.variantTag(args[0].typ)), "ptr %conversion_locale")
			case ir.OpCOMStatusHRESULT:
				status := a(0)
				oom, locked := int64(7), int64(10)
				if in.Integer == 2 {
					oom = -2147024882
					locked = -2147352563
				}
				line("%%receive.oom%d = icmp eq i32 %s, %d", in.ID, status, oom)
				oomName := fmt.Sprintf("%%receive.oom%d", in.ID)
				if in.Integer != 2 {
					line("%%receive.string.oom%d = icmp eq i32 %s, 14", in.ID, status)
					line("%%receive.any.oom%d = or i1 %s, %%receive.string.oom%d", in.ID, oomName, in.ID)
					oomName = fmt.Sprintf("%%receive.any.oom%d", in.ID)
				}
				line("%%receive.locked%d = icmp eq i32 %s, %d", in.ID, status, locked)
				other := "-2147352571"
				if in.Integer == 0 {
					line("%%receive.overflow%d = icmp eq i32 %s, 6", in.ID, status)
					line("%%receive.other%d = select i1 %%receive.overflow%d, i32 -2147352566, i32 -2147352571", in.ID, in.ID)
					other = fmt.Sprintf("%%receive.other%d", in.ID)
				}
				line("%%receive.lock.status%d = select i1 %%receive.locked%d, i32 -2147352563, i32 %s", in.ID, in.ID, other)
				line("%%receive.failed.status%d = select i1 %s, i32 -2147024882, i32 %%receive.lock.status%d", in.ID, oomName, in.ID)
				pred := "ne"
				if in.Integer == 2 {
					pred = "slt"
				}
				line("%%receive.failed%d = icmp %s i32 %s, 0", in.ID, pred, status)
				line("%s = select i1 %%receive.failed%d, i32 %%receive.failed.status%d, i32 0", name, in.ID, in.ID)
			case ir.OpCOMHandlerInvoke:
				for i, arg := range args {
					line("%%receive.invoke.arg%d = getelementptr [%d x ptr], ptr %%receive.arguments, i32 0, i32 %d", i, n, i)
					line("store ptr %s, ptr %%receive.invoke.arg%d, align 1", arg.text, i)
				}
				vector := "%receive.arguments"
				if n == 0 {
					vector = "null"
				}
				line("call void %%invoke(ptr %%context, ptr %s)", vector)
			case ir.OpCall, ir.OpInterfaceCall:
				callee := m.program.Procedures[in.Callee-1]
				actual := []string{"ptr %public.error"}
				if callee.ReturnType.Scalar != ir.Void {
					actual = append(actual, "ptr "+slot(in.Slot))
				}
				start := 0
				target := procedureEntryName(callee)
				if in.Callee == p.COMPublic.Member {
					actual = append(actual, "ptr %object")
					start = 1
					if in.Op == ir.OpInterfaceCall {
						target = fmt.Sprintf("@vba.interface.p%d", in.Callee)
					}
				}
				for i, arg := range args {
					formal := callee.Slots[callee.Parameters[i+start]-1]
					// Native bodies borrow prepared Variant storage. Passing its
					// address avoids a platform-specific C aggregate-value ABI.
					if formal.ByRef || callerOwnedString(formal) ||
						m.nativeProcedures[in.Callee] != "" && formal.Type.Scalar == ir.Variant {
						actual = append(actual, "ptr "+arg.text)
					} else {
						v := fmt.Sprintf("%%public.arg%d.%d", in.ID, i)
						line("%s = load %s, ptr %s, align 1", v, m.scalar(formal.Type), arg.text)
						actual = append(actual, m.scalar(formal.Type)+" "+v)
					}
				}
				if symbol := m.nativeProcedures[in.Callee]; symbol != "" {
					target = "@" + symbol
					actual = append(actual, "ptr %conversion_locale")
					var types []string
					for _, argument := range actual {
						types = append(types, strings.Fields(argument)[0])
					}
					declare(symbol, "i32", types...)
				}
				line("%s = call i32 %s(%s)", name, target, strings.Join(actual, ", "))
			case ir.OpCOMHeaderLong:
				line("%%public.payload%d = getelementptr i8, ptr %s, i32 8", in.ID, a(0))
				line("%s = load i32, ptr %%public.payload%d, align 1", name, in.ID)
			case ir.OpCOMArgumentPointer:
				line("%%public.argument%d = getelementptr ptr, ptr %%arguments, i32 %d", in.ID, in.Integer)
				line("%s = load ptr, ptr %%public.argument%d, align 1", name, in.ID)
			case ir.OpCOMResultPointer:
				v.text = "%result"
			case ir.OpCOMParamArrayPack:
				line("%%public.extras%d = getelementptr ptr, ptr %%arguments, i32 %s", in.ID, a(1))
				line("%%public.count%d = sub i32 %%count, %s", in.ID, a(1))
				line("%%public.bad%d = alloca i32, align 4", in.ID)
				line("store i32 0, ptr %%public.bad%d, align 4", in.ID)
				leaf("vbv_marshal_paramarray_pack", []string{"ptr", "ptr", "i32", "ptr"}, "ptr "+a(0), fmt.Sprintf("ptr %%public.extras%d", in.ID), fmt.Sprintf("i32 %%public.count%d", in.ID), fmt.Sprintf("ptr %%public.bad%d", in.ID))
				line("%%public.index%d = load i32, ptr %%public.bad%d, align 4", in.ID, in.ID)
				line("%%public.absolute%d = add i32 %%public.index%d, %s", in.ID, in.ID, a(1))
				line("store i32 %%public.absolute%d, ptr %%bad, align 1", in.ID)
			case ir.OpCOMMemberStatus:
				declare("vbv_com_public_member_status", "void", "ptr", "i32")
				line("call void @vbv_com_public_member_status(ptr %%context, i32 %s)", a(0))
			case ir.OpCOMMissingValue:
				line("store %%vba.variant %s, ptr %s, align 1", m.variantLiteral(10, -2147352572), a(0))
			case ir.OpCOMResultMove:
				t := args[1].typ
				t.Form = ir.Value
				key := in.Args[1]
				if t.Scalar == ir.Variant {
					line("%%public.move%d = load %%vba.variant, ptr %s, align 1", key, a(1))
					line("store %%vba.variant %%public.move%d, ptr %s, align 1", key, a(0))
				} else {
					line("%%public.move%d = load %s, ptr %s, align 1", key, m.scalar(t), a(1))
					line("store %%vba.variant %s, ptr %s, align 1", m.variantLiteral(in.Integer, 0), a(0))
					line("%%public.move.payload%d = getelementptr i8, ptr %s, i32 8", key, a(0))
					line("store %s %%public.move%d, ptr %%public.move.payload%d, align 1", m.scalar(t), key, key)
				}
				initial := zero(t)
				if m.scalar(t) == "ptr" {
					initial = "null"
				}
				line("store %s %s, ptr %s, align 1", m.scalar(t), initial, a(1))
			case ir.OpCOMResultPublish:
				declare("vbv_marshal_result_publish", "void", "ptr", "ptr")
				line("call void @vbv_marshal_result_publish(ptr %%result, ptr %s)", a(0))
			case ir.OpCOMClear:
				t := args[0].typ
				t.Form = ir.Value
				if ir.Array(t) {
					line("call void @vbv_array_clear_compiled(ptr %s, ptr %s)", a(0), m.arrayOperations(t))
					break
				}
				switch args[0].typ.Scalar {
				case ir.Variant:
					declare("vbv_variant_clear", "void", "ptr")
					line("call void @vbv_variant_clear(ptr %s)", a(0))
				case ir.Object, ir.ObjectDeclaredAs, ir.ObjectViewOf, ir.ObjectInstanceOf:
					declare("vbv_object_clear", "void", "ptr")
					line("call void @vbv_object_clear(ptr %s)", a(0))
				case ir.COMPointer:
					declare("vbv_object_clear_guarded", "void", "ptr")
					line("call void @vbv_object_clear_guarded(ptr %s)", a(0))
				case ir.String:
					key := in.Args[0]
					line("%%receive.string%d = load ptr, ptr %s, align 1", key, a(0))
					line("store %%vba.string zeroinitializer, ptr %s, align 1", a(0))
					declare("vbv_bstr_free", "void", "ptr")
					line("call void @vbv_bstr_free(ptr %%receive.string%d)", key)
				}
			case ir.OpCOMSetArgument:
				line("store i32 %d, ptr %%bad, align 1", in.Integer)
			default:
				panic("unverified COM receiver operation")
			}
			if in.ID != 0 {
				values[in.ID] = v
			}
		}
		switch s.End {
		case ir.Return:
			line("%%receive.result = load i32, ptr %s, align 1", slot(p.ResultSlot))
			line("ret i32 %%receive.result")
		case ir.Jump:
			line("br label %%receive.block%d", s.Target)
		case ir.Branch:
			line("%%receive.branch%d = icmp ne i16 %s, 0", s.ID, values[s.Condition].text)
			line("br i1 %%receive.branch%d, label %%receive.block%d, label %%receive.block%d", s.ID, s.Target, s.FalseTarget)
		}
	}
	out.WriteString("}\n")
	return out.String()
}
