package ast

// NodeFlags uses the same underlying type as typescript-go's AST node flags.
type NodeFlags uint32

const (
	NodeFlagsNone                          NodeFlags = 0
	NodeFlagsConst                         NodeFlags = 1 << 1
	NodeFlagsSynthesized                   NodeFlags = 1 << 4
	NodeFlagsContainsThis                  NodeFlags = 1 << 7
	NodeFlagsHasImplicitReturn             NodeFlags = 1 << 8
	NodeFlagsThisNodeHasError              NodeFlags = 1 << 15
	NodeFlagsThisNodeOrAnySubNodesHasError NodeFlags = 1 << 17
	NodeFlagsUnreachable                   NodeFlags = 1 << 27
	NodeFlagsDesignerDeclarationOnly       NodeFlags = 1 << 28 // Designer scope without an executable host binding.
	NodeFlagsUserControlSiteGetter         NodeFlags = 1 << 29 // Getter for the current UserControl's base object.
	NodeFlagsDesignerChildGetter           NodeFlags = 1 << 30 // Getter for a designer child or control array.
)
