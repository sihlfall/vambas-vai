package ast

// Event signatures describe callback arguments, not procedure bodies or local
// variable bindings. Events occupy a separate namespace from ordinary members.
type EventDeclaration struct {
	StatementBase
	Modifiers  Modifiers
	Name       *IdentifierNode
	Parameters *NodeList // nil when the optional parentheses were omitted.
}

func (n *Node) AsEventDeclaration() *EventDeclaration { return n.data.(*EventDeclaration) }
func (n *EventDeclaration) DeeplyEquals(other *Node) bool {
	o := other.AsEventDeclaration()
	return n.Modifiers == o.Modifiers && n.Name.DeeplyEquals(o.Name) && Equals(n.Parameters, o.Parameters)
}
func (f *NodeFactory) NewEventDeclaration(modifiers Modifiers, name *Node, parameters *NodeList) *Node {
	return f.newNode(KindEventDeclaration, &EventDeclaration{Modifiers: modifiers, Name: name, Parameters: parameters})
}

type RaiseEventStatement struct {
	StatementBase
	Name      *IdentifierNode
	Arguments *NodeList // nil for an argumentless RaiseEvent without parentheses.
}

func (n *Node) AsRaiseEventStatement() *RaiseEventStatement { return n.data.(*RaiseEventStatement) }
func (n *RaiseEventStatement) DeeplyEquals(other *Node) bool {
	o := other.AsRaiseEventStatement()
	return n.Name.DeeplyEquals(o.Name) && Equals(n.Arguments, o.Arguments)
}
func (f *NodeFactory) NewRaiseEventStatement(name *Node, arguments *NodeList) *Node {
	return f.newNode(KindRaiseEventStatement, &RaiseEventStatement{Name: name, Arguments: arguments})
}
