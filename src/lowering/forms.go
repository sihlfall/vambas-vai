package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

func (b *procedureBuilder) formStatement(n *ast.Node) {
	target := n.AsFormStatement().Target
	t := b.checker.GetTypeAtLocation(target)
	var file *ast.SourceFile
	if t != nil && t.Symbol != nil && t.Symbol.ValueDeclaration != nil {
		file = ast.SourceFileOf(t.Symbol.ValueDeclaration)
	}
	if file == nil || !file.NativeForm && !(file.ReferenceLibrary == "VB" && file.ModuleName == "Form") {
		if b.formGlobals == nil {
			b.unsupported(n, "Load/Unload requires a UserForm host")
			return
		}
		b.loadObject(n)
		return
	}
	name := "VambasLoad"
	if n.Kind == ast.KindUnloadStatement {
		name = "VambasUnload"
	}
	callee := b.procedures[file.Locals.Lookup(name).ValueDeclaration]
	receiver := b.objectExpression(target)
	op, check := ir.OpCall, ir.OpClassCheck
	if b.interfaceClasses[callee.Class] {
		op, check = ir.OpInterfaceCall, ir.OpInterfaceCheck
	}
	args := []ir.ValueID{receiver}
	if n.Kind == ast.KindUnloadStatement {
		args = append(args, b.literal(n, ir.Type{Scalar: ir.Integer}, 1))
	}
	args[0] = b.classOperation(n, check, callee.Class, ir.MayRaise, receiver)
	result := callee.ReturnType
	result.Form = ir.Result
	call := b.emit(ir.Instruction{Op: op, Type: result, Callee: callee.ID, Args: args, Effects: ir.MayRaise, Source: source(n)})
	result.Form = ir.Value
	b.emit(ir.Instruction{Op: ir.OpTry, Type: result, Args: []ir.ValueID{call}, OnError: ir.Propagate, Source: source(n)})
}

// The object can be a form or a reference to a control array element. The VB
// library decides at run time, as VB6 does.
func (b *procedureBuilder) loadObject(n *ast.Node) {
	name := "VambasLoadObject"
	if n.Kind == ast.KindUnloadStatement {
		name = "VambasUnloadObject"
	}
	callee := b.procedures[b.formGlobals.Locals.Lookup(name).ValueDeclaration]
	target := b.coerce(n, b.objectExpression(n.AsFormStatement().Target), ir.Type{Scalar: ir.Object})
	result := callee.ReturnType
	result.Form = ir.Result
	call := b.emit(ir.Instruction{Op: ir.OpCall, Type: result, Callee: callee.ID, Args: []ir.ValueID{target}, Effects: ir.MayRaise, Source: source(n)})
	result.Form = ir.Value
	b.emit(ir.Instruction{Op: ir.OpTry, Type: result, Args: []ir.ValueID{call}, OnError: ir.Propagate, Source: source(n)})
}
