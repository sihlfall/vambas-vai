package ast

// ClassHeader retains the serialized preamble of an exported .cls file.
// Properties is nil without a BEGIN/END block, and empty for an empty block.
// Its names and values describe the export, not executable VBA expressions.
type ClassHeader struct {
	StatementBase
	Version    *Node
	Properties *NodeList
}

func (n *Node) AsClassHeader() *ClassHeader { return n.data.(*ClassHeader) }
func (n *ClassHeader) DeeplyEquals(other *Node) bool {
	o := other.AsClassHeader()
	return n.Version.DeeplyEquals(o.Version) && Equals(n.Properties, o.Properties)
}
func (f *NodeFactory) NewClassHeader(version *Node, properties *NodeList) *Node {
	return f.newNode(KindClassHeader, &ClassHeader{Version: version, Properties: properties})
}

type ClassHeaderProperty struct {
	NodeBase
	Name  *IdentifierNode
	Value *Expression
}

func (n *Node) AsClassHeaderProperty() *ClassHeaderProperty { return n.data.(*ClassHeaderProperty) }
func (n *ClassHeaderProperty) DeeplyEquals(other *Node) bool {
	o := other.AsClassHeaderProperty()
	return n.Name.DeeplyEquals(o.Name) && n.Value.DeeplyEquals(o.Value)
}
func (f *NodeFactory) NewClassHeaderProperty(name, value *Node) *Node {
	return f.newNode(KindClassHeaderProperty, &ClassHeaderProperty{Name: name, Value: value})
}
