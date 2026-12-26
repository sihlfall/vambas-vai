package checker

import "sihlfall.ch/vambas-vai/ast"

type AlignAssignmentResolution struct {
	Storage     *Storage
	Replacement *Conversion
	Valid       bool
	Record      bool // Statically typed UDT alignment.
}

func (c *Checker) GetAlignAssignmentResolution(node *ast.Node) *AlignAssignmentResolution {
	return c.alignAssignments[node]
}

func (c *Checker) checkAlignAssignment(node *ast.Node) {
	n := node.AsAlignAssignmentStatement()
	s := c.storageOf(n.Target)
	r := &AlignAssignmentResolution{Storage: s, Valid: true}
	c.alignAssignments[node] = r
	if !c.statementTarget(s) {
		r.Valid = false
		if !c.hasBoundStorageError(n.Target) {
			c.report(DiagnosticInvalidStorage, n.Target, "LSet/RSet requires writable bound variable storage")
		}
	}
	from := c.typeOfNode(n.Expression)
	if node.Kind == ast.KindLSetStatement && (s.Type.Kind == TypeStructure || from.Kind == TypeStructure) {
		r.Record = true
		if s.Type.Kind != TypeStructure || from.Kind != TypeStructure {
			r.Valid = false
			c.report(DiagnosticTypeMismatch, n.Expression, "UDT LSet requires two UDT operands")
		}
		return // Fully typed admission is finalized after recursive POD classification.
	}
	if s.Type.Kind != TypeString && s.Type.Kind != TypeVariant && s.Type.Kind != TypeError {
		r.Valid = false
		message := "LSet requires a String, Variant, or UDT variable"
		if node.Kind == ast.KindRSetStatement {
			message = "RSet requires a String or Variant variable"
			if s.Type.Kind == TypeStructure {
				message = "RSet cannot copy user-defined types"
			}
		}
		c.report(DiagnosticTypeMismatch, n.Target, message)
		return
	}
	c.checkConversion(node, n.Expression, c.intrinsic[TypeString], false)
	r.Replacement = c.conversions[node]
	if r.Replacement == nil || r.Replacement.Kind == ConversionInvalid {
		r.Valid = false
	}
}

func (c *Checker) checkRecordAlignAssignments() {
	for node, r := range c.alignAssignments {
		if !r.Valid || !r.Record {
			continue
		}
		target, from := r.Storage.Type, c.typeOfNode(node.AsAlignAssignmentStatement().Expression)
		if target.Symbol != from.Symbol && (!target.PlainData || !from.PlainData) {
			r.Valid = false
			c.report(DiagnosticTypeMismatch, node, "LSet between different UDT types requires both types to be plain data")
		}
	}
}
