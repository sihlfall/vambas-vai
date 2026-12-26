package checker

import "sihlfall.ch/vambas-vai/ast"

func (c *Checker) checkFileStatement(node *ast.Node) {
	n := node.AsFileStatement()
	if n.Destination != nil {
		c.checkConversion(n.Destination, n.Destination, c.intrinsic[TypeString], false)
	}
	if n.Path != nil {
		c.checkConversion(n.Path, n.Path, c.intrinsic[TypeString], false)
	}
	var numbers []*ast.Node
	if n.Number != nil {
		numbers = append(numbers, n.Number)
	}
	if n.Position != nil {
		c.checkConversion(n.Position, n.Position, c.intrinsic[TypeLong], false)
	}
	if n.RangeEnd != nil {
		c.checkConversion(n.RangeEnd, n.RangeEnd, c.intrinsic[TypeLong], false)
	}
	if node.Kind == ast.KindOpenStatement && n.Access != 0 && (n.Mode == ast.KindINPUT && n.Access != 1 || n.Mode == ast.KindOUTPUT && n.Access != 2 || n.Mode == ast.KindAPPEND && n.Access == 1) {
		c.report(DiagnosticTypeMismatch, node, "Open access is incompatible with this file mode")
	}
	if n.RecordLength != nil && n.Mode != ast.KindBINARY {
		c.checkConversion(n.RecordLength, n.RecordLength, c.intrinsic[TypeInteger], false)
	}
	if node.Kind == ast.KindCloseStatement {
		numbers = append(numbers, n.Values.Nodes...)
	}
	for _, number := range numbers {
		t := c.typeOfNode(number)
		if t.Kind == TypeArray || t.Kind == TypeStructure || t.Kind == TypeModule || t.Kind == TypeVoid {
			c.report(DiagnosticTypeMismatch, number, "A file number requires a scalar expression")
		}
		if t.Kind == TypeClass && c.interfaceTargets[t.Symbol] {
			c.simpleType(number)
		}
	}
	if node.Kind == ast.KindInputStatement || node.Kind == ast.KindWriteStatement {
		for _, value := range n.Values.Nodes {
			if node.Kind == ast.KindInputStatement {
				s := c.storageOf(value)
				if !c.statementTarget(s) || !fileScalar(s.Type.Kind) || s.Type.Kind == TypeLongLong || s.Type.Kind == TypeLongPtr {
					c.report(DiagnosticInvalidStorage, value, "Input # requires writable scalar variable storage")
				}
			} else {
				t := c.typeOfNode(value)
				if t.Kind == TypeClass && c.interfaceTargets[t.Symbol] {
					t = c.simpleType(value)
				}
				if !fileScalar(t.Kind) && t.Kind != TypeClass && t.Kind != TypeObject {
					c.report(DiagnosticTypeMismatch, value, "Write # requires scalar values")
				}
			}
		}
	}
	if node.Kind == ast.KindPrintStatement {
		for _, item := range n.PrintItems {
			value := item.Value
			if value == nil {
				continue
			}
			if item.Kind == ast.KindTAB || item.Kind == ast.KindSPC {
				c.checkConversion(value, value, c.intrinsic[TypeInteger], false)
				continue
			}
			t := c.typeOfNode(value)
			if t.Kind == TypeClass && c.interfaceTargets[t.Symbol] {
				t = c.simpleType(value)
			}
			if !fileScalar(t.Kind) && t.Kind != TypeObject && t.Kind != TypeClass {
				c.report(DiagnosticTypeMismatch, value, "Print # requires scalar values")
			}
		}
	}
	if n.Target != nil {
		s := c.storageOf(n.Target)
		if node.Kind == ast.KindGetStatement || node.Kind == ast.KindPutStatement {
			valid := c.binaryFileValue(s.Type, 0)
			target := s.Addressable
			if node.Kind == ast.KindGetStatement {
				target = c.statementTarget(s)
			}
			if !target || !valid {
				c.report(DiagnosticInvalidStorage, n.Target, "Get/Put require scalar, typed array, or record variable storage without object members")
			}
			return
		}
		if !c.statementTarget(s) || (s.Type.Kind != TypeString && s.Type.Kind != TypeVariant && s.Type.Kind != TypeError) {
			c.report(DiagnosticInvalidStorage, n.Target, "Line Input requires writable String or Variant variable storage")
		}
	}
}

func (c *Checker) binaryFileValue(t *Type, depth int) bool {
	if depth > 256 {
		return false
	}
	if t.Kind == TypeArray {
		return c.binaryFileValue(t.ElementType, depth+1)
	}
	if t.Kind != TypeStructure {
		return fileScalar(t.Kind) && t.Kind != TypeError && t.Kind != TypeLongLong && t.Kind != TypeLongPtr
	}
	if t.Symbol == nil {
		return false
	}
	for _, field := range t.Symbol.ValueDeclaration.AsTypeDeclaration().Members.Nodes {
		member := c.typeOfSymbol(field.Symbol)
		if !c.binaryFileValue(member, depth+1) {
			return false
		}
	}
	return true
}

func fileScalar(kind TypeKind) bool {
	switch kind {
	case TypeError, TypeVariant, TypeBoolean, TypeByte, TypeInteger, TypeLong, TypeLongLong, TypeLongPtr, TypeSingle, TypeDouble, TypeCurrency, TypeDate, TypeString:
		return true
	}
	return false
}
