package checker

import "sihlfall.ch/vambas-vai/ast"

func (c *Checker) checkGraphics(node *ast.Node) {
	n := node.AsGraphicsStatement()
	receiver := n.Receiver
	if receiver == nil && n.WithTarget != nil {
		receiver = n.WithTarget.AsWithStatement().Expression
	}
	if receiver != nil {
		switch c.typeOfNode(receiver).Kind {
		case TypeClass, TypeObject, TypeVariant, TypeError:
		default:
			c.report(DiagnosticTypeMismatch, receiver, "Graphics requires an object receiver")
		}
	}
	check := func(value *ast.Node, kind TypeKind) {
		if value != nil && value.Kind != ast.KindOmittedExpression {
			c.checkConversion(value, value, c.intrinsic[kind], false)
		}
	}
	for _, point := range []*ast.Node{n.Start, n.End} {
		if point != nil {
			check(point.AsGraphicsPoint().X, TypeSingle)
			check(point.AsGraphicsPoint().Y, TypeSingle)
		}
	}
	check(n.Radius, TypeSingle)
	for i, argument := range n.Arguments.Nodes {
		kind := TypeSingle
		if i == 0 {
			kind = TypeLong
		}
		check(argument, kind)
	}
}
