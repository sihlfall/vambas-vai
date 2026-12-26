package ast

// TypeOfExpression tests a value against a name resolved in type space.
type TypeOfExpression struct {
	Expression
	Operand  *Expression
	TypeName *Node
}

func (n *Node) AsTypeOfExpression() *TypeOfExpression { return n.data.(*TypeOfExpression) }
func (n *TypeOfExpression) DeeplyEquals(other *Node) bool {
	o := other.AsTypeOfExpression()
	return n.Operand.DeeplyEquals(o.Operand) && n.TypeName.DeeplyEquals(o.TypeName)
}
func (f *NodeFactory) NewTypeOfExpression(operand, name *Node) *Node {
	return f.newNode(KindTypeOfExpression, &TypeOfExpression{Operand: operand, TypeName: name})
}
