package ast

// DesignerHeader retains an exported .frm/.ctl designer preamble. Metadata is
// syntax, not executable expressions or declarations in the value namespace.
type DesignerHeader struct {
	StatementBase
	Version    string
	Components *NodeList // Object = ... references preceding the root block.
	Root       *Node
}

func (n *Node) AsDesignerHeader() *DesignerHeader { return n.data.(*DesignerHeader) }
func (n *DesignerHeader) DeeplyEquals(other *Node) bool {
	o := other.AsDesignerHeader()
	return n.Version == o.Version && Equals(n.Components, o.Components) && n.Root.DeeplyEquals(o.Root)
}
func (f *NodeFactory) NewDesignerHeader(version string, components *NodeList, root *Node) *Node {
	return f.newNode(KindDesignerHeader, &DesignerHeader{Version: version, Components: components, Root: root})
}

// DesignerBlock describes a control, container, menu or designer root. TypeName
// is qualified, a bare legacy type, or a CLSID; Items preserve source order.
type DesignerBlock struct {
	NodeBase
	TypeName, Name string
	Items          *NodeList
}

func (n *Node) AsDesignerBlock() *DesignerBlock { return n.data.(*DesignerBlock) }
func (n *DesignerBlock) DeeplyEquals(other *Node) bool {
	o := other.AsDesignerBlock()
	return n.TypeName == o.TypeName && n.Name == o.Name && Equals(n.Items, o.Items)
}
func (f *NodeFactory) NewDesignerBlock(typeName, name string, items *NodeList) *Node {
	return f.newNode(KindDesignerBlock, &DesignerBlock{TypeName: typeName, Name: name, Items: items})
}

type DesignerPropertyGroup struct {
	NodeBase
	Name, ClassID string // Name may include an indexed property path.
	Items         *NodeList
}

func (n *Node) AsDesignerPropertyGroup() *DesignerPropertyGroup {
	return n.data.(*DesignerPropertyGroup)
}
func (n *DesignerPropertyGroup) DeeplyEquals(other *Node) bool {
	o := other.AsDesignerPropertyGroup()
	return n.Name == o.Name && n.ClassID == o.ClassID && Equals(n.Items, o.Items)
}
func (f *NodeFactory) NewDesignerPropertyGroup(name, classID string, items *NodeList) *Node {
	return f.newNode(KindDesignerPropertyGroup, &DesignerPropertyGroup{Name: name, ClassID: classID, Items: items})
}

type DesignerProperty struct {
	NodeBase
	Name  string // Qualified/indexed designer path, never a bound VB identifier.
	Value *Node
}

func (n *Node) AsDesignerProperty() *DesignerProperty { return n.data.(*DesignerProperty) }
func (n *DesignerProperty) DeeplyEquals(other *Node) bool {
	o := other.AsDesignerProperty()
	return n.Name == o.Name && n.Value.DeeplyEquals(o.Value)
}
func (f *NodeFactory) NewDesignerProperty(name string, value *Node) *Node {
	return f.newNode(KindDesignerProperty, &DesignerProperty{Name: name, Value: value})
}

type DesignerValueKind uint8

const (
	DesignerText DesignerValueKind = iota
	DesignerNumber
	DesignerString
	DesignerResource
	DesignerComponent
	DesignerShortcut
	DesignerGUID
)

// DesignerValue preserves the original spelling (including any continuations).
// Strings contains decoded VB strings for string/resource/component values.
// ResourceOffset retains hexadecimal digits without integer-size assumptions;
// Indirect distinguishes $"file.frx":offset from "file.frx":offset.
type DesignerValue struct {
	NodeBase
	Text           string
	ValueKind      DesignerValueKind
	Strings        []string
	ResourceOffset string
	Indirect       bool
}

func (n *Node) AsDesignerValue() *DesignerValue { return n.data.(*DesignerValue) }
func (n *DesignerValue) DeeplyEquals(other *Node) bool {
	o := other.AsDesignerValue()
	if n.Text != o.Text || n.ValueKind != o.ValueKind || n.ResourceOffset != o.ResourceOffset || n.Indirect != o.Indirect || len(n.Strings) != len(o.Strings) {
		return false
	}
	for i := range n.Strings {
		if n.Strings[i] != o.Strings[i] {
			return false
		}
	}
	return true
}
func (f *NodeFactory) NewDesignerValue(text string, kind DesignerValueKind, strings []string, offset string, indirect bool) *Node {
	return f.newNode(KindDesignerValue, &DesignerValue{Text: text, ValueKind: kind, Strings: strings, ResourceOffset: offset, Indirect: indirect})
}
