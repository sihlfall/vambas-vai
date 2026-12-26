package ast

type CompareMode uint8

const (
	CompareBinary CompareMode = iota // Default when the module has no directive.
	CompareText
	CompareDatabase
)

type OptionCompareStatement struct {
	StatementBase
	Mode CompareMode
}

func (n *Node) AsOptionCompareStatement() *OptionCompareStatement {
	return n.data.(*OptionCompareStatement)
}
func (n *OptionCompareStatement) DeeplyEquals(other *Node) bool {
	return n.Mode == other.AsOptionCompareStatement().Mode
}
func (f *NodeFactory) NewOptionCompareStatement(mode CompareMode) *Node {
	return f.newNode(KindOptionCompareStatement, &OptionCompareStatement{Mode: mode})
}
