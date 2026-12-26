package ast

// DebugPrintStatement retains Debug.Print and ? syntax without treating print separators
// as call arguments. Output contains expressions and comma/semicolon tokens in
// source order, including a trailing separator that suppresses the newline.
type DebugPrintStatement struct {
	StatementBase
	Output *NodeList
}

func (n *Node) AsDebugPrintStatement() *DebugPrintStatement {
	return n.data.(*DebugPrintStatement)
}

func (n *DebugPrintStatement) DeeplyEquals(other *Node) bool {
	return Equals(n.Output, other.AsDebugPrintStatement().Output)
}

func (f *NodeFactory) NewDebugPrintStatement(output *NodeList) *Node {
	return f.newNode(KindDebugPrintStatement, &DebugPrintStatement{Output: output})
}

// PrintMethodStatement writes to a host display target. A nil Receiver selects
// the default display, or the enclosing With target when ImplicitReceiver is set.
// WithTarget is a binding link, not a syntax child.
type PrintMethodStatement struct {
	StatementBase
	Receiver         *Expression
	ImplicitReceiver bool
	WithTarget       *Statement
	Output           *NodeList
}

func (n *Node) AsPrintMethodStatement() *PrintMethodStatement {
	return n.data.(*PrintMethodStatement)
}

func (n *PrintMethodStatement) DeeplyEquals(other *Node) bool {
	o := other.AsPrintMethodStatement()
	return n.Receiver.DeeplyEquals(o.Receiver) && n.ImplicitReceiver == o.ImplicitReceiver && Equals(n.Output, o.Output)
}

func (f *NodeFactory) NewPrintMethodStatement(receiver *Node, implicitReceiver bool, output *NodeList) *Node {
	return f.newNode(KindPrintMethodStatement, &PrintMethodStatement{Receiver: receiver, ImplicitReceiver: implicitReceiver, Output: output})
}

type DebugPrintControl struct {
	NodeBase
	Keyword  *TokenNode  // Tab or Spc, kept out of the value namespace.
	Argument *Expression // nil for bare Tab (next print zone).
}

func (n *Node) AsDebugPrintControl() *DebugPrintControl { return n.data.(*DebugPrintControl) }
func (n *DebugPrintControl) DeeplyEquals(other *Node) bool {
	o := other.AsDebugPrintControl()
	return n.Keyword.DeeplyEquals(o.Keyword) && n.Argument.DeeplyEquals(o.Argument)
}
func (f *NodeFactory) NewDebugPrintControl(keyword, argument *Node) *Node {
	return f.newNode(KindDebugPrintControl, &DebugPrintControl{Keyword: keyword, Argument: argument})
}
