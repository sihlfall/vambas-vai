package ast

type GraphicsKind uint8

const (
	GraphicsLine GraphicsKind = iota
	GraphicsPSet
	GraphicsCircle
	GraphicsScale
)

type GraphicsBox uint8

const (
	GraphicsNoBox GraphicsBox = iota
	GraphicsBoxOutline
	GraphicsBoxFilled
)

// GraphicsPoint is a coordinate pair, not a parenthesized call argument.
type GraphicsPoint struct {
	NodeBase
	Relative bool // Step, relative to the current graphics position.
	X, Y     *Expression
}

func (n *Node) AsGraphicsPoint() *GraphicsPoint { return n.data.(*GraphicsPoint) }
func (n *GraphicsPoint) DeeplyEquals(other *Node) bool {
	o := other.AsGraphicsPoint()
	return n.Relative == o.Relative && n.X.DeeplyEquals(o.X) && n.Y.DeeplyEquals(o.Y)
}
func (f *NodeFactory) NewGraphicsPoint(relative bool, x, y *Node) *Node {
	return f.newNode(KindGraphicsPoint, &GraphicsPoint{Relative: relative, X: x, Y: y})
}

// Start is the optional Line start, the PSet point, Circle center, or Scale
// origin. End is the Line endpoint or Scale opposite corner. Scale without
// points resets the coordinate system. Arguments retain optional color and,
// for Circle, start angle, end angle, and aspect, including omitted entries.
// WithTarget is a binding link, not a syntax child. B/BF never bind as names.
type GraphicsStatement struct {
	StatementBase
	Method           GraphicsKind
	Receiver         *Expression
	ImplicitReceiver bool
	WithTarget       *Statement
	Start, End       *Node
	Radius           *Expression
	Arguments        *NodeList
	Box              GraphicsBox
}

func (n *Node) AsGraphicsStatement() *GraphicsStatement { return n.data.(*GraphicsStatement) }
func (n *GraphicsStatement) DeeplyEquals(other *Node) bool {
	o := other.AsGraphicsStatement()
	return n.Method == o.Method && n.Receiver.DeeplyEquals(o.Receiver) && n.ImplicitReceiver == o.ImplicitReceiver && n.Start.DeeplyEquals(o.Start) && n.End.DeeplyEquals(o.End) && n.Radius.DeeplyEquals(o.Radius) && Equals(n.Arguments, o.Arguments) && n.Box == o.Box
}
func (f *NodeFactory) NewGraphicsStatement(method GraphicsKind, receiver *Node, implicit bool, start, end, radius *Node, arguments *NodeList, box GraphicsBox) *Node {
	return f.newNode(KindGraphicsStatement, &GraphicsStatement{Method: method, Receiver: receiver, ImplicitReceiver: implicit, Start: start, End: end, Radius: radius, Arguments: arguments, Box: box})
}
