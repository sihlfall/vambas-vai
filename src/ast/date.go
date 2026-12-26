package ast

type DateLiteral struct {
	Expression
	LiteralLikeBase // Text is the original text between the # delimiters.
}

func (n *Node) AsDateLiteral() *DateLiteral { return n.data.(*DateLiteral) }
func (n *DateLiteral) DeeplyEquals(other *Node) bool {
	return other.Kind == KindDateLiteral && n.LiteralLikeBase.DeeplyEquals(&other.AsDateLiteral().LiteralLikeBase)
}
func (f *NodeFactory) NewDateLiteral(text string) *Node {
	return f.newNode(KindDateLiteral, &DateLiteral{LiteralLikeBase: LiteralLikeBase{Text: text}})
}
