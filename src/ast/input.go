package ast

// InputExpression is the fixed-length Input/InputB file-reading expression.
// Its optional # is syntax belonging to FileNumber, not a general unary operator.
type InputExpression struct {
	NodeBase
	Count, FileNumber *Expression
	HasFileMarker     bool
	StringResult      bool
	ByteCount         bool
}

func (n *Node) AsInputExpression() *InputExpression { return n.data.(*InputExpression) }

func (n *InputExpression) DeeplyEquals(other *Node) bool {
	o := other.AsInputExpression()
	return n.Count.DeeplyEquals(o.Count) && n.FileNumber.DeeplyEquals(o.FileNumber) &&
		n.HasFileMarker == o.HasFileMarker && n.StringResult == o.StringResult && n.ByteCount == o.ByteCount
}

func (f *NodeFactory) NewInputExpression(count, number *Node, marker, stringResult bool) *Node {
	return f.newNode(KindInputExpression, &InputExpression{
		Count: count, FileNumber: number, HasFileMarker: marker, StringResult: stringResult,
	})
}
