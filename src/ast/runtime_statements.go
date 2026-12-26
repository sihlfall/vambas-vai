package ast

// FormStatement retains Load/Unload without treating the keyword as a callee.
type FormStatement struct {
	StatementBase
	Target *Expression
}

func (n *Node) AsFormStatement() *FormStatement { return n.data.(*FormStatement) }
func (n *FormStatement) DeeplyEquals(other *Node) bool {
	return n.Target.DeeplyEquals(other.AsFormStatement().Target)
}
func (f *NodeFactory) NewFormStatement(kind Kind, target *Node) *Node {
	return f.newNode(kind, &FormStatement{Target: target})
}
