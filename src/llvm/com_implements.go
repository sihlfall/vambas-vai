package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

func (m *module) implementedVTable(out *strings.Builder, c ir.ClassDefinition) string {
	if c.COM.VTableSlots == 0 {
		return "null"
	}
	if _, implemented := m.interfaceSizes[c.ID]; !implemented {
		return "null"
	}
	cc := m.target.foreignCC()
	for _, name := range []string{"query", "retain", "release"} {
		symbol := "vbv_com_interface_" + name
		params := "ptr"
		if name == "query" {
			params = "ptr, ptr, ptr"
		}
		m.intrinsics[symbol] = fmt.Sprintf("declare %s i32 @%s(%s)", cc, symbol, params)
	}
	m.intrinsics["vbv_com_interface_receiver"] = "declare i32 @vbv_com_interface_receiver(ptr,ptr)"
	m.intrinsics["vbv_marshal_scope_enter"] = "declare void @vbv_marshal_scope_enter(ptr)"
	m.intrinsics["vbv_marshal_scope_leave"] = "declare void @vbv_marshal_scope_leave(ptr)"
	table := make([]string, c.COM.VTableSlots)
	table[0], table[1], table[2] = "ptr @vbv_com_interface_query", "ptr @vbv_com_interface_retain", "ptr @vbv_com_interface_release"
	for _, id := range c.Members {
		p := m.program.Procedures[id-1]
		thunk := fmt.Sprintf("@vba.com.implementation%d", id)
		m.comImplementation(out, thunk, p)
		table[p.COMMember.VTable.Slot] = "ptr " + thunk
	}
	name := fmt.Sprintf("@vba.class.com.vtable%d", c.ID)
	fmt.Fprintf(out, "%s = private constant [%d x ptr] [%s]\n", name, len(table), strings.Join(table, ", "))
	return name
}

func (m *module) comImplementation(out *strings.Builder, name string, p *ir.Procedure) {
	parameters := []string{"ptr %this"}
	var pointers []string
	var prepare []string
	arguments := []string{"ptr %error"}
	if p.ReturnType.Scalar != ir.Void {
		pointers = append(pointers, "%result")
		t := m.scalar(p.ReturnType)
		prepare = append(prepare, fmt.Sprintf("store %s %s, ptr %%result, align 1", t, zero(p.ReturnType)))
		arguments = append(arguments, "ptr %result")
	}
	arguments = append(arguments, "ptr %receiver")
	for i, id := range p.Parameters[1:] {
		param := p.Slots[id-1]
		value := fmt.Sprintf("%%arg%d", i)
		if param.ByRef {
			parameters = append(parameters, "ptr "+value)
			pointers = append(pointers, value)
			if ir.IsObject(param.Type) || param.Type.Scalar == ir.Variant {
				prepare = append(prepare, fmt.Sprintf("store %s %s, ptr %s, align 1", m.scalar(param.Type), zero(param.Type), value))
			}
			arguments = append(arguments, "ptr "+value)
			continue
		}
		t := m.scalar(param.Type)
		if param.Type.Scalar == ir.LongPtr {
			parameters = append(parameters, "ptr "+value)
			decoded := fmt.Sprintf("%%pointer%d", i)
			prepare = append(prepare, fmt.Sprintf("%s = ptrtoint ptr %s to %s", decoded, value, t))
			value = decoded
		} else {
			parameters = append(parameters, m.foreignArgument(param.Type)+" "+value)
		}
		arguments = append(arguments, t+" "+value)
	}
	// COM retval is last on the wire but precedes the receiver in the private ABI.
	if p.ReturnType.Scalar != ir.Void {
		parameters = append(parameters, "ptr %result")
	}
	fmt.Fprintf(out, "define internal %s i32 %s(%s) {\nentry:\n", m.target.foreignCC(), name, strings.Join(parameters, ", "))
	invalid := "false"
	for i, pointer := range pointers {
		fmt.Fprintf(out, "  %%null%d = icmp eq ptr %s, null\n  %%invalid%d = or i1 %s, %%null%d\n", i, pointer, i, invalid, i)
		invalid = fmt.Sprintf("%%invalid%d", i)
	}
	fmt.Fprintf(out, "  br i1 %s, label %%bad.pointer, label %%select\nbad.pointer:\n  ret i32 -2147467261\n", invalid)
	out.WriteString(`select:
  %view = alloca ptr
  %status = call i32 @vbv_com_interface_receiver(ptr %view, ptr %this)
  %ready = icmp eq i32 %status, 0
  br i1 %ready, label %invoke, label %failure
failure:
  ret i32 %status
invoke:
  %receiver = load ptr, ptr %view
  %scope = alloca [12 x i64], align 8
  %error = alloca %vba.error
  store %vba.error zeroinitializer, ptr %error
  call void @vbv_marshal_scope_enter(ptr %scope)
`)
	for _, line := range prepare {
		fmt.Fprintln(out, "  "+line)
	}
	fmt.Fprintf(out, "  %%result.code = call i32 @vba.interface.p%d(%s)\n", p.ID, strings.Join(arguments, ", "))
	out.WriteString(`  call void @vbv_object_clear(ptr %view)
  call void @vbv_marshal_scope_leave(ptr %scope)
  %vb.error = icmp sgt i32 %result.code, 0
  %vb.hresult = or i32 %result.code, -2146828288
  %hresult = select i1 %vb.error, i32 %vb.hresult, i32 %result.code
  ret i32 %hresult
}
`)
}
