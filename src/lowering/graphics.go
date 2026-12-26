package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

// The flags of VambasDraw, which are those of UiGraphicsFlags in
// runtime/layer_04/ui_drawing.h.
const (
	drawStart = 1 << iota
	drawStepStart
	drawStepEnd
	drawColor
	drawStartAngle
	drawEndAngle
	drawAspect
	drawBox
	drawFilled
)

// The object draws through its member VambasDraw. A graphics method without an
// object belongs to the form or UserControl whose code it is in.
func (b *procedureBuilder) graphics(node *ast.Node) {
	n := node.AsGraphicsStatement()
	surface, ok := b.drawingSurface(node, n.Receiver, n.WithTarget, "VambasDraw")
	if !ok {
		b.graphicsWithoutSurface(node)
		return
	}
	surface.call(node, b.graphicsArguments(node, n)...)
}

// drawingSurface is an object that draws or prints, with the member that does it.
type drawingSurface struct {
	b      *procedureBuilder
	object ir.ValueID
	member string
	method ir.ProcedureID // 0 if only the running program can find the member.
}

// The result is false if neither the module nor the class of the object can draw.
func (b *procedureBuilder) drawingSurface(node, object, with *ast.Node, member string) (drawingSurface, bool) {
	surface := drawingSurface{b: b, member: member}
	receiver := object
	if receiver == nil && with != nil {
		receiver = with.AsWithStatement().Expression
	}
	file := ast.SourceFileOf(node)
	if receiver != nil {
		file = nil
		if class := b.classes[b.checker.GetTypeAtLocation(receiver).Symbol]; class != 0 {
			file = ast.SourceFileOf(b.program.Classes[class-1].Source.Node)
		}
	}
	if file != nil {
		if symbol := file.Locals.Lookup(member); symbol != nil {
			if method := b.procedures[symbol.ValueDeclaration]; method != nil {
				surface.method = method.ID
			}
		}
		if surface.method == 0 && file.ReferenceLibrary == "" {
			return surface, false
		}
	}
	if receiver == nil {
		surface.object = b.me(node)
	} else {
		surface.object = b.objectReceiver(node, object, with)
	}
	if surface.method != 0 {
		class := b.program.Procedures[surface.method-1].Class
		surface.object = b.classOperation(node, ir.OpClassCheck, class, ir.MayRaise, surface.object)
	}
	return surface, true
}

func (s drawingSurface) call(node *ast.Node, args ...ir.ValueID) {
	if s.method != 0 {
		s.b.generatedCall(node, s.method, append([]ir.ValueID{s.object}, args...)...)
		return
	}
	call := &comCall{b: s.b, n: node}
	for i := range args {
		args[i] = call.value(node, args[i])
	}
	call.invoke(s.object, s.member, 0, 0, ir.InvokeMethod|ir.InvokeDiscard, args, make([]string, len(args)))
}

// The arguments of VambasDraw: the method, the flags, two points, the colour,
// two angles and the aspect. The radius takes the place of the second X.
func (b *procedureBuilder) graphicsArguments(node *ast.Node, n *ast.GraphicsStatement) []ir.ValueID {
	flags := 0
	values := make([]ir.ValueID, 8)
	value := func(at int, expression *ast.Node, typ ir.Scalar) {
		values[at] = b.coerce(expression, b.expression(expression), ir.Type{Scalar: typ})
	}
	if n.Start != nil {
		flags |= drawStart
		start := n.Start.AsGraphicsPoint()
		if start.Relative {
			flags |= drawStepStart
		}
		value(0, start.X, ir.Single)
		value(1, start.Y, ir.Single)
	}
	if n.End != nil {
		end := n.End.AsGraphicsPoint()
		if end.Relative {
			flags |= drawStepEnd
		}
		value(2, end.X, ir.Single)
		value(3, end.Y, ir.Single)
	}
	if n.Radius != nil {
		value(2, n.Radius, ir.Single)
	}
	for i, argument := range n.Arguments.Nodes {
		if argument.Kind == ast.KindOmittedExpression {
			continue
		}
		flags |= drawColor << i
		if i == 0 {
			value(4, argument, ir.Long)
		} else {
			value(4+i, argument, ir.Single)
		}
	}
	switch n.Box {
	case ast.GraphicsBoxOutline:
		flags |= drawBox
	case ast.GraphicsBoxFilled:
		flags |= drawBox | drawFilled
	}
	for i := range values {
		if values[i] == 0 {
			typ := ir.Single
			if i == 4 {
				typ = ir.Long
			}
			values[i] = b.literal(node, ir.Type{Scalar: typ}, 0)
		}
	}
	integer := ir.Type{Scalar: ir.Integer}
	head := []ir.ValueID{b.literal(node, integer, int64(n.Method)), b.literal(node, integer, int64(flags))}
	return append(head, values...)
}

// Neither the module nor the class of the object can draw. The backend reports it.
func (b *procedureBuilder) graphicsWithoutSurface(node *ast.Node) {
	n := node.AsGraphicsStatement()
	g := &ir.GraphicsOperation{Kind: ir.GraphicsKind(n.Method), Receiver: n.Receiver != nil || n.ImplicitReceiver, Box: ir.GraphicsBox(n.Box)}
	var args []ir.ValueID
	if g.Receiver {
		args = append(args, b.objectReceiver(node, n.Receiver, n.WithTarget))
	}
	value := func(expression *ast.Node, typ ir.Scalar) {
		args = append(args, b.coerce(expression, b.expression(expression), ir.Type{Scalar: typ}))
	}
	for i, point := range []*ast.Node{n.Start, n.End} {
		if point == nil {
			continue
		}
		g.Points++
		p := point.AsGraphicsPoint()
		if i == 0 {
			g.StepStart = p.Relative
		} else {
			g.StepEnd = p.Relative
		}
		value(p.X, ir.Single)
		value(p.Y, ir.Single)
	}
	if n.Radius != nil {
		value(n.Radius, ir.Single)
	}
	for i, argument := range n.Arguments.Nodes {
		if argument.Kind == ast.KindOmittedExpression {
			continue
		}
		g.Optional |= ir.GraphicsColor << uint(i)
		typ := ir.Single
		if i == 0 {
			typ = ir.Long
		}
		value(argument, typ)
	}
	result := b.emit(ir.Instruction{Op: ir.OpGraphics, Graphics: g, Type: ir.Type{Scalar: ir.Void, Form: ir.Result}, Effects: ir.GraphicsEffects, Args: args, Source: source(node)})
	b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{result}, OnError: ir.Propagate, Source: source(node)})
}
