package checker

import "sihlfall.ch/vambas-vai/ast"

func (c *Checker) checkStructure(symbol *ast.Symbol) {
	if symbol == nil || c.structureStates[symbol] != 0 {
		return
	}
	c.structureStates[symbol] = 1
	members := symbol.ValueDeclaration.AsTypeDeclaration().Members
	if members == nil || len(members.Nodes) == 0 {
		c.report(DiagnosticInvalidOperand, symbol.ValueDeclaration, "A user-defined type must contain at least one field")
		c.structureStates[symbol] = 2
		return
	}
	plain := true
	for _, field := range members.Nodes {
		t := c.typeOfSymbol(field.Symbol)
		if t.Kind == TypeArray {
			if t.Rank == 0 {
				plain = false
				continue
			} // Dynamic array storage does not embed its elements.
			if len(c.arrayBounds[field]) != t.Rank {
				plain = false // Invalid bounds cannot describe plain inline storage.
			}
			t = t.ElementType
		}
		switch t.Kind {
		case TypeBoolean, TypeByte, TypeInteger, TypeLong, TypeLongLong, TypeLongPtr,
			TypeSingle, TypeDouble, TypeCurrency, TypeDate:
		case TypeString:
			plain = plain && t.StringLength != 0
		case TypeStructure:
			if c.structureStates[t.Symbol] == 1 {
				c.report(DiagnosticRecursiveType, field, "A user-defined type cannot embed itself, directly or through other fixed fields")
			} else {
				c.checkStructure(t.Symbol)
			}
			plain = plain && t.PlainData
		default:
			plain = false
		}
	}
	c.typeOfSymbol(symbol).PlainData = plain
	c.structureStates[symbol] = 2
}
