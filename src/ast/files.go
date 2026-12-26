package ast

// FileStatement retains file syntax, not a synthetic procedure call. Mode is
// INPUT/OUTPUT/APPEND/BINARY/RANDOM; Newline records Print/Write's trailing separator.
type FileStatement struct {
	StatementBase
	Path, Number, Target *Node
	Position             *Node
	RecordLength         *Node
	RangeEnd             *Node
	Destination          *Node
	Access, Deny         uint8 // Read=1, Write=2; Access=0 selects the mode default.
	HasRange             bool
	Values               *NodeList
	// PrintItems retains output controls and commas in source order. Values owns
	// their non-nil expression children for ordinary traversal and binding.
	PrintItems []FilePrintItem
	Mode       Kind
	Newline    bool
}

type FilePrintItem struct {
	Kind  Kind  // NONE: value; TAB/SPC: control; COMMA: next zone.
	Value *Node // nil for bare Tab and commas.
}

func (n *Node) AsFileStatement() *FileStatement { return n.data.(*FileStatement) }
func (n *FileStatement) DeeplyEquals(other *Node) bool {
	o := other.AsFileStatement()
	if !n.Destination.DeeplyEquals(o.Destination) {
		return false
	}
	if len(n.PrintItems) != len(o.PrintItems) {
		return false
	}
	for i, item := range n.PrintItems {
		if item.Kind != o.PrintItems[i].Kind || !item.Value.DeeplyEquals(o.PrintItems[i].Value) {
			return false
		}
	}
	return n.Path.DeeplyEquals(o.Path) && n.Number.DeeplyEquals(o.Number) && n.RecordLength.DeeplyEquals(o.RecordLength) && n.Position.DeeplyEquals(o.Position) && n.RangeEnd.DeeplyEquals(o.RangeEnd) && n.Target.DeeplyEquals(o.Target) && Equals(n.Values, o.Values) && n.Mode == o.Mode && n.Newline == o.Newline && n.Access == o.Access && n.Deny == o.Deny && n.HasRange == o.HasRange
}
func (f *NodeFactory) NewFileStatement(kind Kind, n *FileStatement) *Node { return f.newNode(kind, n) }
