package lowering

import (
	"cmp"
	"slices"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
)

type argumentCopyBack struct {
	destination, temporary ir.ValueID
	conversion             *checker.Conversion
	node                   *ast.Node
	fixedString            bool
	object                 *objectVariantArgument
}

// Named arguments are evaluated in parameter order, but copied back in source
// order: audits/fixed-string-bindings/2026-11-30. Keep publication after the
// call's Try in the same region, so a call or copy-back error skips later ones.
// Region cleanup still releases all temporaries and captured destinations.
func (b *procedureBuilder) copyBackArguments(copyBacks []argumentCopyBack) {
	slices.SortStableFunc(copyBacks, func(a, b argumentCopyBack) int {
		return cmp.Compare(a.node.Loc.Pos(), b.node.Loc.Pos())
	})
	for _, copyBack := range copyBacks {
		if copyBack.object != nil {
			b.copyBackObjectVariant(copyBack.node, *copyBack.object, copyBack.conversion)
			continue
		}
		if copyBack.fixedString {
			b.copyBackString(copyBack.node, copyBack.destination, copyBack.temporary)
			continue
		}
		value := b.conversion(copyBack.node, b.readReference(copyBack.node, copyBack.temporary), copyBack.conversion)
		b.writeReference(copyBack.node, copyBack.destination, value)
	}
}
