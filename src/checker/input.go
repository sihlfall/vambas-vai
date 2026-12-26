package checker

import "sihlfall.ch/vambas-vai/ast"

func (c *Checker) checkInputExpression(node *ast.Node) {
	n := node.AsInputExpression()
	c.checkConversion(n.Count, n.Count, c.intrinsic[TypeLong], false)
	c.checkConversion(n.FileNumber, n.FileNumber, c.intrinsic[TypeInteger], false)
}
