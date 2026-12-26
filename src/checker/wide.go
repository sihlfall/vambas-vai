package checker

import (
	"math"
	"math/big"
	"sihlfall.ch/vambas-vai/ast"
	"strconv"
	"strings"
)

// Exact wide constant queries read immutable checker state, never float64
// metadata. Optional defaults and declared constants retain every integer bit.
func (c *Checker) GetWideConstantValue(symbol *ast.Symbol) (int64, bool) {
	v, ok := c.wideConstants[symbol]
	return v, ok && c.numberStates[symbol] == 2
}
func (c *Checker) GetWideConstantExpression(node *ast.Node) (int64, bool) {
	v, ok := c.wideExpressions[node]
	return v, ok
}

func roundWide(r *big.Rat) *big.Int {
	n := new(big.Int).Abs(r.Num())
	q, rem := new(big.Int), new(big.Int)
	q.QuoRem(n, r.Denom(), rem)
	cmp := new(big.Int).Lsh(rem, 1).Cmp(r.Denom())
	if cmp > 0 || cmp == 0 && q.Bit(0) != 0 {
		q.Add(q, big.NewInt(1))
	}
	if r.Sign() < 0 {
		q.Neg(q)
	}
	return q
}
func (c *Checker) wideExpression(node *ast.Node, depth int) (int64, bool) {
	r, ok := c.wideRational(node, depth)
	if !ok {
		return 0, false
	}
	n := roundWide(r)
	if !n.IsInt64() {
		return 0, false
	}
	value := n.Int64()
	c.wideExpressions[node] = value
	return value, true
}
func (c *Checker) wideRational(node *ast.Node, depth int) (result *big.Rat, ok bool) {
	if node == nil || depth > 128 {
		return nil, false
	}
	defer func() {
		if !ok {
			return
		}
		t := c.typeOfNode(node).Kind
		if t == TypeDouble || t == TypeSingle {
			value, _ := result.Float64()
			if t == TypeSingle {
				value = float64(float32(value))
			}
			if math.IsInf(value, 0) || math.IsNaN(value) {
				ok = false
				return
			}
			result = new(big.Rat).SetFloat64(value)
		}
		if t == TypeLongLong || t == TypeLongPtr {
			n := roundWide(result)
			minimumMagnitude := node.Kind == ast.KindNumericLiteral && node.Parent != nil && node.Parent.Kind == ast.KindPrefixUnaryExpression && node.Parent.AsPrefixUnaryExpression().Operator == ast.KindMINUS && n.Sign() > 0 && n.BitLen() == 64 && n.Cmp(new(big.Int).Lsh(big.NewInt(1), 63)) == 0
			if !n.IsInt64() && !minimumMagnitude {
				ok = false
				return
			}
		}
	}()
	if symbol := c.symbols[node]; ast.IsConstantSymbol(symbol) {
		kind := c.typeOfSymbol(symbol).Kind
		if kind == TypeLongLong || kind == TypeLongPtr {
			if _, valid := c.numericConstant(symbol); !valid {
				return nil, false
			}
			return new(big.Rat).SetInt64(c.wideConstants[symbol]), true
		}
		value, valid := c.numericConstant(symbol)
		if !valid {
			return nil, false
		}
		return new(big.Rat).SetFloat64(value), true
	}
	switch node.Kind {
	case ast.KindParenthesizedExpression:
		return c.wideRational(node.AsParenthesizedExpression().Inner, depth+1)
	case ast.KindTRUE:
		return new(big.Rat).SetInt64(-1), true
	case ast.KindFALSE, ast.KindEMPTY:
		return new(big.Rat), true
	case ast.KindNumericLiteral:
		text := strings.ToLower(node.AsNumericLiteral().Text)
		if strings.HasSuffix(text, "^") {
			text = strings.TrimSuffix(text, "^")
			base := 10
			if strings.HasPrefix(text, "&h") {
				base = 16
				text = text[2:]
			} else if strings.HasPrefix(text, "&o") {
				base = 8
				text = text[2:]
			}
			bits, err := strconv.ParseUint(text, base, 64)
			if err != nil {
				return nil, false
			}
			if base != 10 {
				return new(big.Rat).SetInt64(int64(bits)), true
			}
			return new(big.Rat).SetInt(new(big.Int).SetUint64(bits)), true
		}
		value, valid := constantNumber(text)
		if !valid {
			return nil, false
		}
		return new(big.Rat).SetFloat64(value), true
	case ast.KindPrefixUnaryExpression:
		u := node.AsPrefixUnaryExpression()
		v, valid := c.wideRational(u.Operand, depth+1)
		if !valid {
			return nil, false
		}
		switch u.Operator {
		case ast.KindPLUS:
			return v, true
		case ast.KindMINUS:
			return new(big.Rat).Neg(v), true
		case ast.KindNOT:
			return new(big.Rat).SetInt(new(big.Int).Not(roundWide(v))), true
		}
	case ast.KindBinaryExpression:
		b := node.AsBinaryExpression()
		a, va := c.wideRational(b.Left, depth+1)
		z, vz := c.wideRational(b.Right, depth+1)
		if !va || !vz {
			return nil, false
		}
		r := new(big.Rat)
		switch b.OperatorToken.Kind {
		case ast.KindPLUS:
			r.Add(a, z)
		case ast.KindMINUS:
			r.Sub(a, z)
		case ast.KindMULT:
			r.Mul(a, z)
		case ast.KindDIV:
			if z.Sign() == 0 {
				return nil, false
			}
			r.Quo(a, z)
		case ast.KindINTDIV, ast.KindMOD:
			x, y := roundWide(a), roundWide(z)
			if t := c.typeOfNode(node).Kind; (t == TypeLongLong || t == TypeLongPtr && c.pointerBits(node) == 64) && (!x.IsInt64() || !y.IsInt64()) {
				return nil, false
			}
			if y.Sign() == 0 {
				return nil, false
			}
			if b.OperatorToken.Kind == ast.KindMOD {
				r.SetInt(new(big.Int).Rem(x, y))
			} else {
				r.SetInt(new(big.Int).Quo(x, y))
			}
		case ast.KindAND:
			r.SetInt(new(big.Int).And(roundWide(a), roundWide(z)))
		case ast.KindOR:
			r.SetInt(new(big.Int).Or(roundWide(a), roundWide(z)))
		case ast.KindXOR:
			r.SetInt(new(big.Int).Xor(roundWide(a), roundWide(z)))
		default:
			return nil, false
		}
		// Narrow arithmetic is validated by the existing evaluator. A wide operand
		// must never be routed through that evaluator's floating-point metadata.
		t := c.typeOfNode(node).Kind
		if t == TypeInteger || t == TypeLong || t == TypeByte {
			if _, valid := c.numericExpression(node); !valid {
				return nil, false
			}
		}
		return r, true
	}
	return nil, false
}
