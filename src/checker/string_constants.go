package checker

import (
	"math/big"
	"slices"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/stdlib"
)

// Required constant coercions use the fixed ISO compile-time grammar.
func (c *Checker) constantStringValue(node *ast.Node) (string, bool) {
	units, ok := c.constantStringUnits(node, 0)
	return string(utf16.Decode(units)), ok
}

func (c *Checker) constantStringUnits(node *ast.Node, depth int) ([]uint16, bool) {
	if node == nil || depth > 128 {
		return nil, false
	}
	switch node.Kind {
	case ast.KindStringLiteral:
		return utf16.Encode([]rune(node.AsStringLiteral().Text)), true
	case ast.KindParenthesizedExpression:
		return c.constantStringUnits(node.AsParenthesizedExpression().Inner, depth+1)
	case ast.KindBinaryExpression:
		b := node.AsBinaryExpression()
		if b.OperatorToken.Kind == ast.KindAMPERSAND || b.OperatorToken.Kind == ast.KindPLUS {
			left, leftOK := c.constantStringUnits(b.Left, depth+1)
			right, rightOK := c.constantStringUnits(b.Right, depth+1)
			if leftOK && rightOK && len(left)+len(right) <= 1<<20 {
				return slices.Concat(left, right), true
			}
		}
	case ast.KindIdentifier, ast.KindPropertyAccessExpression:
		symbol := c.symbols[node]
		if !ast.IsConstantSymbol(symbol) || symbol.ValueDeclaration == nil || symbol.ValueDeclaration.Kind != ast.KindVariableDeclaration {
			return nil, false
		}
		t := c.typeOfSymbol(symbol)
		if t.Kind != TypeString {
			return nil, false
		}
		if symbol.Library == stdlib.NullString {
			return nil, true
		}
		if t.StringLength != 0 {
			units, ok := c.fixedStringValues[symbol]
			return units, ok
		}
		return c.constantStringUnits(symbol.ValueDeclaration.AsVariableDeclaration().Initializer, depth+1)
	}
	return nil, false
}

func (c *Checker) fixedStringConstant(initializer *ast.Node, width int) ([]uint16, bool) {
	units, ok := c.constantStringUnits(initializer, 0)
	if !ok {
		text, ok := c.constantScalarText(initializer)
		if !ok {
			return nil, false
		}
		units = utf16.Encode([]rune(text))
	}
	if len(units) >= width {
		return units[:width], true
	}
	padded := make([]uint16, width)
	copy(padded, units)
	for i := len(units); i < width; i++ {
		padded[i] = ' '
	}
	return padded, true
}

func (c *Checker) constantScalarText(node *ast.Node) (string, bool) {
	kind := c.constantValueType(node).Kind
	if kind == TypeLongLong || kind == TypeLongPtr {
		value, ok := c.wideExpression(node, 0)
		return vbalocale.FormatInteger(value), ok
	}
	value, ok := c.numericExpression(node)
	if !ok {
		return "", false
	}
	switch kind {
	case TypeBoolean:
		return vbalocale.FormatBoolean(int16(value)), true
	case TypeByte, TypeInteger, TypeLong:
		return vbalocale.FormatInteger(int64(value)), true
	case TypeSingle, TypeDouble:
		text, err := vbalocale.FormatFloat(value, kind == TypeSingle)
		return text, err == 0
	case TypeDate:
		text, err := vbalocale.FormatDate(value)
		return text, err == 0
	case TypeCurrency:
		scaled, ok := c.currencyExpressions[node]
		if ok {
			return vbalocale.FormatFixed(vbalocale.DecimalValue{Coefficient: big.NewInt(scaled), Scale: 4}), true
		}
	}
	return "", false
}

// GetFixedStringConstantValue returns a copy of the UTF-16 value after
// applying the constant's declared width.
func (c *Checker) GetFixedStringConstantValue(symbol *ast.Symbol) ([]uint16, bool) {
	value, ok := c.fixedStringValues[symbol]
	return slices.Clone(value), ok
}
