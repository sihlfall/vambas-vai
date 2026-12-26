package ast

// AlignAssignmentStatement retains the LSet/RSet special form. Kind distinguishes
// left from right alignment; UDT LSet remains available to syntax consumers.
type AlignAssignmentStatement struct {
	StatementBase
	Target, Expression *Node
}

func (n *Node) AsAlignAssignmentStatement() *AlignAssignmentStatement {
	return n.data.(*AlignAssignmentStatement)
}
func (n *AlignAssignmentStatement) DeeplyEquals(other *Node) bool {
	o := other.AsAlignAssignmentStatement()
	return n.Target.DeeplyEquals(o.Target) && n.Expression.DeeplyEquals(o.Expression)
}
func (f *NodeFactory) NewAlignAssignmentStatement(kind Kind, target, expression *Node) *Node {
	return f.newNode(kind, &AlignAssignmentStatement{Target: target, Expression: expression})
}
