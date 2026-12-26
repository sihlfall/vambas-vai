package ast

type DefTypeStatement struct {
	StatementBase
	Keyword *TokenNode
	Ranges  *NodeList
}

func (n *Node) AsDefTypeStatement() *DefTypeStatement { return n.data.(*DefTypeStatement) }
func (n *DefTypeStatement) DeeplyEquals(other *Node) bool {
	o := other.AsDefTypeStatement()
	return n.Keyword.DeeplyEquals(o.Keyword) && Equals(n.Ranges, o.Ranges)
}
func (f *NodeFactory) NewDefTypeStatement(keyword *Node, ranges *NodeList) *Node {
	return f.newNode(KindDefTypeStatement, &DefTypeStatement{Keyword: keyword, Ranges: ranges})
}

type LetterRange struct {
	NodeBase
	First, Last *IdentifierNode // Last is nil for a single letter.
}

func (n *Node) AsLetterRange() *LetterRange { return n.data.(*LetterRange) }
func (n *LetterRange) DeeplyEquals(other *Node) bool {
	o := other.AsLetterRange()
	return n.First.DeeplyEquals(o.First) && n.Last.DeeplyEquals(o.Last)
}
func (f *NodeFactory) NewLetterRange(first, last *Node) *Node {
	return f.newNode(KindLetterRange, &LetterRange{First: first, Last: last})
}

// DefLetter accepts only the ASCII letters admitted by MS-VBAL 5.2.2.
func DefLetter(name *Node) (int, bool) {
	if name == nil || name.Kind != KindIdentifier {
		return 0, false
	}
	n := name.AsIdentifier()
	if len(n.Text) != 1 || n.TypeHint != KindNONE {
		return 0, false
	}
	c := n.Text[0]
	if c >= 'a' && c <= 'z' {
		c -= 'a' - 'A'
	}
	return int(c) - 'A', c >= 'A' && c <= 'Z'
}

// Bounds retains descending ranges; Universal distinguishes uppercase A-Z
// from an ordinary range spanning the same ASCII letters.
func (n *LetterRange) Bounds() (low, high int, universal, valid bool) {
	low, valid = DefLetter(n.First)
	if !valid {
		return
	}
	high = low
	if n.Last != nil {
		high, valid = DefLetter(n.Last)
		if !valid {
			return
		}
		universal = n.First.AsIdentifier().Text == "A" && n.Last.AsIdentifier().Text == "Z"
	}
	if low > high {
		low, high = high, low
	}
	return
}
