package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// A contract's procedure order fixes its slots independently of the order in
// which its implementing classes declare their handlers.
func (m *module) prepareInterfaceSlots() {
	program := m.program
	members := make(map[ir.ProcedureID]bool)
	m.interfaceSizes = make(map[ir.ClassID]int)
	for _, class := range program.Classes {
		for _, iface := range class.Interfaces {
			m.interfaceSizes[iface.Class] = 0
			for _, method := range iface.Methods {
				members[method.Declaration] = true
			}
		}
	}
	m.interfaceSlots = make(map[ir.ProcedureID]int, len(members))
	for _, p := range program.Procedures {
		if members[p.ID] {
			m.interfaceSlots[p.ID] = m.interfaceSizes[p.Class]
			m.interfaceSizes[p.Class]++
		}
	}
}

func (m *module) hasDispatchContract(c ir.ClassDefinition) bool {
	_, implemented := m.interfaceSizes[c.ID]
	return c.COM == nil || implemented && c.COM.VTableSlots == 0
}

// Dispatch preserves the native signature while supplying the concrete owner
// recovered from the selected interface view.
func (m *module) interfaceDispatch(program *ir.Program) string {
	var out strings.Builder
	if len(m.interfaceSlots) != 0 {
		m.intrinsics["vba_object_view_vtable"] = "@vba_object_view_vtable = external constant i8"
	}
	for _, p := range program.Procedures {
		slot, ok := m.interfaceSlots[p.ID]
		if !ok {
			continue
		}
		parameters, arguments := []string{"ptr %error"}, []string{"ptr %error"}
		if p.ReturnType.Scalar != ir.Void {
			parameters = append(parameters, "ptr %out")
			arguments = append(arguments, "ptr %out")
		}
		for i, id := range p.Parameters {
			slot := p.Slots[id-1]
			t := m.scalar(slot.Type)
			if slot.ByRef || callerOwnedString(slot) {
				t = "ptr"
			}
			arg := fmt.Sprintf("%s %%arg%d", t, i)
			parameters = append(parameters, arg)
			if i == 0 {
				arg = "ptr %owner"
			}
			arguments = append(arguments, arg)
		}
		fallback := procedureEntryName(p)
		if p.COMMember != nil {
			fallback = "null"
		}
		if m.canDispatchSelectedInterface(p) {
			fmt.Fprintf(&out, `define internal i32 @vba.interface.view.p%d(%s) {
entry:
 %%vtable = load ptr, ptr %%arg0, align 1
 %%view = icmp eq ptr %%vtable, @vba_object_view_vtable
 br i1 %%view, label %%select, label %%exact
select:
 %%contract.slot = getelementptr %%vba.object.view, ptr %%arg0, i32 0, i32 2
 %%contract = load ptr, ptr %%contract.slot, align 1
 %%methods.slot = getelementptr %%vba.interface, ptr %%contract, i32 0, i32 2
 %%methods = load ptr, ptr %%methods.slot, align 1
 %%slot = getelementptr ptr, ptr %%methods, i32 %d
 %%method = load ptr, ptr %%slot, align 1
 %%owner.slot = getelementptr %%vba.object.view, ptr %%arg0, i32 0, i32 1
 %%owner = load ptr, ptr %%owner.slot, align 1
 %%view.result = call i32 %%method(%s)
 ret i32 %%view.result
exact:
 %%exact.result = call i32 %s(%s)
 ret i32 %%exact.result
}
`, p.ID, strings.Join(parameters, ", "), slot, strings.Join(arguments, ", "),
				fallback, strings.Join(parameters, ", "))
		}
		fmt.Fprintf(&out, `define internal i32 @vba.interface.resolve.p%d(ptr %%out, ptr %%object) alwaysinline {
entry:
 %%null = icmp eq ptr %%object, null
 br i1 %%null, label %%slow, label %%header
header:
 %%vtable = load ptr, ptr %%object, align 1
 %%is.view = icmp eq ptr %%vtable, @vba_object_view_vtable
 br i1 %%is.view, label %%view, label %%slow
view:
 %%contract.slot = getelementptr %%vba.object.view, ptr %%object, i32 0, i32 2
 %%contract = load ptr, ptr %%contract.slot, align 1
 %%type = load ptr, ptr %%contract, align 1
 %%same = icmp eq ptr %%type, @vba.class.type%d
 br i1 %%same, label %%table, label %%slow
table:
 %%methods.slot = getelementptr %%vba.interface, ptr %%contract, i32 0, i32 2
 %%methods = load ptr, ptr %%methods.slot, align 1
 %%slot = getelementptr ptr, ptr %%methods, i32 %d
 %%method = load ptr, ptr %%slot, align 1
 %%present = icmp ne ptr %%method, null
 br i1 %%present, label %%selected, label %%slow
selected:
 %%owner.slot = getelementptr %%vba.object.view, ptr %%object, i32 0, i32 1
 %%owner = load ptr, ptr %%owner.slot, align 1
 %%out.owner = getelementptr %%vba.interface.target, ptr %%out, i32 0, i32 1
 store ptr %%method, ptr %%out, align 1
 store ptr %%owner, ptr %%out.owner, align 1
 ret i32 0
slow:
 %%status = call i32 @vbv_interface_resolve_slot(ptr %%out, ptr %%object, ptr @vba.class.type%d, i32 %d, ptr %s)
 ret i32 %%status
}

define internal i32 @vba.interface.p%d(%s) {
entry:
 %%target = alloca %%vba.interface.target
 %%status = call i32 @vba.interface.resolve.p%d(ptr %%target, ptr %%arg0)
 %%ok = icmp eq i32 %%status, 0
 br i1 %%ok, label %%dispatch, label %%failure
failure:
 ret i32 %%status
dispatch:
 %%method = load ptr, ptr %%target, align 1
 %%owner.slot = getelementptr %%vba.interface.target, ptr %%target, i32 0, i32 1
 %%owner = load ptr, ptr %%owner.slot, align 1
 %%result = call i32 %%method(%s)
 ret i32 %%result
}
`, p.ID, p.Class, slot, p.Class, slot, fallback,
			p.ID, strings.Join(parameters, ", "), p.ID, strings.Join(arguments, ", "))
	}
	return out.String()
}

func (m *module) canDispatchSelectedInterface(p *ir.Procedure) bool {
	// A native COM event contract may also be represented by an import
	// wrapper, whose layout differs from the owner and its embedded views.
	class := m.program.Classes[p.Class-1]
	return p.COMMember == nil && class.COMEvents == nil && class.NativePrefix == ""
}

func (f *function) prepareInterfaceCall(s *ir.Statement, in ir.Instruction, receiver operand) string {
	if receiver.typ.Scalar == ir.ObjectInstanceOf || f.interfaceMethods[in.ID] != "" {
		return ""
	}
	callee := f.module.program.Procedures[in.Callee-1]
	success := fmt.Sprintf("interface.call.ready%d", in.ID)
	failed := fmt.Sprintf("%%interface.call.failed%d", in.ID)
	o := origin{record: true}
	if f.module.errors {
		o.capture = "vbv_err_capture"
	}
	if f.module.canDispatchSelectedInterface(callee) {
		f.line("%s = icmp eq ptr %s, null", failed, receiver.text)
		f.failOrigin(s, failed, "91", in.Source.Range.Pos(), o, success)
		f.current = f.newBlock(success)
		return fmt.Sprintf("@vba.interface.view.p%d", callee.ID)
	}
	target := fmt.Sprintf("%%interface.call.slot%d", in.ID)
	f.blocks[0].lines = append([]string{target + " = alloca %vba.interface.target"}, f.blocks[0].lines...)
	if f.interfaceMethods == nil {
		f.interfaceMethods = make(map[ir.ValueID]string)
	}
	f.interfaceMethods[in.ID] = target
	status := fmt.Sprintf("%%interface.call.status%d", in.ID)
	f.line("%s = call i32 @vba.interface.resolve.p%d(ptr %s, ptr %s)", status, callee.ID, target, receiver.text)
	f.line("%s = icmp ne i32 %s, 0", failed, status)
	f.failOrigin(s, failed, status, in.Source.Range.Pos(), o, success)
	f.current = f.newBlock(success)
	return ""
}
