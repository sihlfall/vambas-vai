package ast

// DeclareDeclaration is an external signature without an executable body.
// Keeping it separate from FunctionDeclaration prevents consumers from treating
// imported functions as ordinary VBA procedures with empty bodies.
type DeclareDeclaration struct {
	StatementBase
	Modifiers  Modifiers
	PtrSafe    *TokenNode
	Keyword    *TokenNode // Function or Sub.
	Name       *IdentifierNode
	Library    *Node // StringLiteral; case and exact spelling are retained.
	Alias      *Node // Optional StringLiteral, including an ordinal spelling.
	Parameters *NodeList
	Type       *Node // Function result annotation; nil for Sub or an implicit result type.
}

func (n *Node) AsDeclareDeclaration() *DeclareDeclaration { return n.data.(*DeclareDeclaration) }
func (n *DeclareDeclaration) DeeplyEquals(other *Node) bool {
	o := other.AsDeclareDeclaration()
	return n.Modifiers == o.Modifiers && n.PtrSafe.DeeplyEquals(o.PtrSafe) && n.Keyword.DeeplyEquals(o.Keyword) && n.Name.DeeplyEquals(o.Name) && n.Library.DeeplyEquals(o.Library) && n.Alias.DeeplyEquals(o.Alias) && Equals(n.Parameters, o.Parameters) && n.Type.DeeplyEquals(o.Type)
}
func (f *NodeFactory) NewDeclareDeclaration(modifiers Modifiers, ptrSafe, keyword, name, library, alias *Node, parameters *NodeList, resultType *Node) *Node {
	return f.newNode(KindDeclareDeclaration, &DeclareDeclaration{Modifiers: modifiers, PtrSafe: ptrSafe, Keyword: keyword, Name: name, Library: library, Alias: alias, Parameters: parameters, Type: resultType})
}
