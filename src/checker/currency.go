package checker

import (
	"math"
	"math/big"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
)

const currencyScale = 10000

// ParseCurrencyLiteral preserves the decimal spelling until it has rounded to
// Currency's signed, scaled integer representation.
func ParseCurrencyLiteral(spelling string) (int64, bool) {
	spelling = strings.ReplaceAll(strings.ToLower(strings.TrimSuffix(spelling, "@")), "d", "e")
	if !strings.ContainsAny(spelling, ".e") {
		spelling += ".0" // Integer-shaped Currency literals are decimal too.
	}
	value, ok := new(big.Rat).SetString(spelling)
	if !ok {
		return 0, false
	}
	return roundCurrency(value)
}

func roundCurrency(value *big.Rat) (int64, bool) {
	scaled := new(big.Rat).Mul(value, big.NewRat(currencyScale, 1))
	n := roundWide(scaled)
	return n.Int64(), n.IsInt64()
}

func currencyFloat(value int64) float64 {
	result, _ := big.NewRat(value, currencyScale).Float64()
	return result
}

func (c *Checker) recordCurrencyExpression(node *ast.Node, value int64, ok bool) (float64, bool) {
	if !ok {
		return 0, false
	}
	c.currencyExpressions[node] = value
	return currencyFloat(value), true
}

func (c *Checker) currencyCoercion(node *ast.Node) (int64, bool) {
	if text, ok := c.constantStringValue(node); ok {
		value, err := vbalocale.ParseCurrency(text)
		return value, err == 0
	}
	value, ok := c.numericExpression(node)
	if !ok {
		return 0, false
	}
	if exact, ok := c.currencyExpressions[node]; ok {
		return exact, true
	}
	return roundCurrency(new(big.Rat).SetFloat64(value))
}

func (c *Checker) currencyArithmetic(node *ast.BinaryExpression) (int64, bool) {
	left, ok := c.currencyCoercion(node.Left)
	if !ok {
		return 0, false
	}
	right, ok := c.currencyCoercion(node.Right)
	if !ok {
		return 0, false
	}
	a, b := big.NewInt(left), big.NewInt(right)
	switch node.OperatorToken.Kind {
	case ast.KindPLUS:
		a.Add(a, b)
	case ast.KindMINUS:
		a.Sub(a, b)
	case ast.KindMULT:
		product := new(big.Rat).SetFrac(a.Mul(a, b), big.NewInt(currencyScale))
		if product.Cmp(big.NewRat(math.MinInt64, 1)) < 0 || product.Cmp(big.NewRat(math.MaxInt64, 1)) > 0 {
			return 0, false
		}
		a = roundWide(product)
	}
	return a.Int64(), a.IsInt64()
}

// Currency constant queries expose prepared scaled integers without mutating
// the checker or going through the float64 numeric constant API.
func (c *Checker) GetCurrencyConstantValue(symbol *ast.Symbol) (int64, bool) {
	value, ok := c.currencyConstants[symbol]
	return value, ok && c.numberStates[symbol] == 2
}

func (c *Checker) GetCurrencyConstantExpression(node *ast.Node) (int64, bool) {
	value, ok := c.currencyExpressions[node]
	return value, ok
}

// GetCurrencyDefault returns the value after coercion to the declared
// Currency type. The expression itself may have another type.
func (c *Checker) GetCurrencyDefault(initializer *ast.Node) (int64, bool) {
	value, ok := c.currencyDefaults[initializer]
	return value, ok
}
