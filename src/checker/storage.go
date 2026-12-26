package checker

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (c *Checker) storageOf(node *ast.Node) *Storage {
	if s := c.storage[node]; s != nil {
		return s
	}
	s := &Storage{Node: node, Kind: StorageValue, Type: c.intrinsic[TypeUnknown]}
	if node == nil {
		return s
	}
	c.storage[node] = s
	s.Type, s.Symbol = c.typeOfNode(node), c.symbols[node]
	if node.Kind == ast.KindPropertyAccessExpression {
		s.WithTarget = node.AsPropertyAccessExpression().WithTarget
	}
	if node.Kind == ast.KindParenthesizedExpression || isDeclarationName(node) || node.Parent != nil && node.Parent.Kind == ast.KindNamedArgument && node.Parent.AsNamedArgument().Name == node {
		return s // Parentheses force value evaluation, even around a variable.
	}
	if parent := node.Parent; parent != nil && parent.Kind == ast.KindPropertyAccessExpression && parent.AsPropertyAccessExpression().Name == node {
		if parent.AsPropertyAccessExpression().OperatorToken.Kind == ast.KindDOT {
			*s = *c.storageOf(parent)
			s.Node = node
		}
		return s
	}
	if r := c.calls[node]; r != nil {
		s.Resolution, s.Receiver, s.WithTarget = r, r.Receiver, r.WithTarget
		switch r.Kind {
		case CallArrayReference:
			// Empty parentheses refer to the same whole array, including
			// its field receiver and concrete storage symbol.
			*s = *c.storageOf(r.Target)
			s.Node, s.Resolution = node, r
			return s
		case CallArrayIndex:
			s.Kind, s.Writable, s.Addressable = StorageArrayElement, r.Valid, r.Valid
			for _, a := range r.Arguments {
				s.Indices = append(s.Indices, a.Expression)
			}
			return s
		case CallPropertyGet, CallPropertyLet, CallPropertySet:
			s.Kind = StorageProperty
			s.Type = r.ResultType
			s.Writable = r.Valid && (r.Kind == CallPropertyLet || r.Kind == CallPropertySet)
			if !s.Writable && r.Signature != nil && r.Signature.Declaration.Symbol != nil {
				if r.Kind == CallPropertyGet {
					s.Writable = c.propertyWritable(r.Signature.Declaration.Symbol, node)
				}
			}
			return s
		case CallDynamic:
			s.Kind, s.Writable = StorageDynamic, true
			return s
		case CallInvalid:
			s.Kind = StorageInvalid
			return s
		}
	}
	if symbol := s.Symbol; symbol != nil {
		if symbol.Library == stdlib.Err ||
			symbol.Parent != nil && symbol.Parent.Library == stdlib.Err && symbol.Flags&ast.SymbolFlagsFunctionScopedVariable != 0 {
			// The catalog declares writable Err members as variables. VB6
			// reads their property values into temporaries for ByRef arguments.
			s.Kind, s.Writable = StorageProperty, true
		} else if symbol.Flags&ast.SymbolFlagsProperty != 0 && node.Kind == ast.KindPropertyAccessExpression {
			s.Kind, s.Receiver = StorageVariable, c.memberReceiver(node)
			base := c.storageOf(s.Receiver)
			s.Writable, s.Addressable = base.Writable, base.Addressable
		} else if symbol.Flags&ast.SymbolFlagsFunctionScopedVariable != 0 && !ast.IsConstantSymbol(symbol) && (node.Kind == ast.KindIdentifier || node.Kind == ast.KindPropertyAccessExpression) {
			s.Kind, s.Writable, s.Addressable = StorageVariable, true, true
			if node.Kind == ast.KindPropertyAccessExpression {
				s.Receiver = c.memberReceiver(node)
				s.Field = s.Receiver != nil && s.Type.Kind != TypeArray && c.typeOfNode(s.Receiver).Kind == TypeClass
			}
		} else if ast.DefaultInstance(symbol) && (node.Kind == ast.KindIdentifier || node.Kind == ast.KindPropertyAccessExpression) {
			s.Kind, s.Writable, s.Addressable = StorageVariable, true, true
		} else if symbol.Flags&ast.SymbolFlagsAccessor != 0 {
			s.Kind, s.Writable = StorageProperty, c.propertyWritable(symbol, node)
		}
	}
	// A public field viewed through an implemented default interface is a
	// property contract, and cannot expose concrete payload storage ByRef.
	if s.Kind == StorageVariable && s.Symbol != nil && c.interfaceTargets[s.Symbol.Parent] && s.Symbol.Parent.Exports.Lookup(s.Symbol.Name) == s.Symbol && (s.Receiver != nil || s.WithTarget != nil) {
		s.Addressable = false
	}
	// WithEvents variables have property-like argument semantics even inside
	// their declaring class (and even when Private). Excel/VB6 pass a snapshot
	// to ByRef callees without copying back into the subscription field.
	if s.Kind == StorageVariable && s.Symbol != nil {
		if d := s.Symbol.ValueDeclaration; d != nil && d.Kind == ast.KindVariableDeclaration && d.AsVariableDeclaration().WithEvents != nil {
			s.Addressable = false
		}
	}
	return s
}

func (c *Checker) propertyWritable(symbol *ast.Symbol, site *ast.Node) bool {
	for _, kind := range []ast.Kind{ast.KindLetAccessor, ast.KindSetAccessor} {
		decl := ast.PropertyAccessor(symbol, kind)
		if decl != nil && ast.CallableAccessible(decl, site, c.owners[site]) {
			return true
		}
	}
	return false
}

func (c *Checker) collectStorage(node *ast.Node) {
	if node.Kind == ast.KindAttributeStatement || node.Kind == ast.KindClassHeader || node.Kind == ast.KindDesignerHeader {
		return
	}
	switch node.Kind {
	case ast.KindIdentifier, ast.KindPropertyAccessExpression, ast.KindCallExpression, ast.KindParenthesizedExpression:
		c.storageOf(node)
	}
	node.ForEachChild(func(child *ast.Node) bool { c.collectStorage(child); return false })
}

// A ParamArray entity has array query/index syntax, but cannot itself be the
// target of Erase or ReDim. Its Variant elements remain ordinary storage.
func (c *Checker) paramArrayStorage(s *Storage) bool {
	if s == nil {
		return false
	}
	if s.Resolution != nil && s.Resolution.Kind == CallArrayReference {
		return c.paramArrayStorage(c.storageOf(s.Resolution.Target))
	}
	if s.Kind != StorageVariable || s.Symbol == nil || s.Symbol.ValueDeclaration == nil {
		return false
	}
	d := s.Symbol.ValueDeclaration
	return d.Kind == ast.KindParameter && d.AsParameterDeclaration().Modifiers&ast.ParameterParamArray != 0
}

// statementTarget reports whether a statement such as Mid, LSet or Input # can
// write to s: a variable, or an element of an array in a Variant.
func (c *Checker) statementTarget(s *Storage) bool {
	return s.Writable && s.Variable() || c.variantElement(s)
}

func (c *Checker) variantElement(s *Storage) bool {
	if s.Kind != StorageDynamic || s.Resolution == nil || s.Resolution.Target == nil || len(s.Resolution.Arguments) == 0 {
		return false
	}
	target := s.Resolution.Target
	base := c.storageOf(target)
	return c.typeOfNode(target).Kind == TypeVariant && (base.Kind != StorageDynamic && base.Addressable || c.variantElement(base))
}
