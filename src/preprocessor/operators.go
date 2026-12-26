package preprocessor

import (
	"math"
	"math/big"

	"sihlfall.ch/vambas-vai/ast"
)

func unaryValue(op ast.Kind, v Value, locales ...*localeRules) (result Value, err error) {
	l := localeOrDefault(locales)
	defer func() { result.variant = v.IsVariant() }()
	if v.kind == Null {
		return v, nil
	}
	n, err := v.number(l)
	if err != nil {
		return Value{}, err
	}
	if op == ast.KindNOT {
		n, err = roundedInteger(n, l)
		if err != nil {
			return Value{}, err
		}
		if n.kind == Boolean {
			return BooleanValue(n.i == 0), nil
		}
		if n.kind == Byte {
			return ByteValue(uint8(n.i) ^ 255), nil
		}
		return integral(n.kind, ^n.i)
	}
	if n.kind == Boolean {
		n.kind = Integer
	}
	if op == ast.KindPLUS {
		return n, nil
	}
	if n.kind == Byte {
		n.kind = Integer
	}
	if n.kind == Single || n.kind == Double || n.kind == Date {
		result, err := floating(n.kind, -n.f)
		if err != nil && n.kind == Date && v.IsVariant() {
			return floating(Double, -n.f)
		}
		return result, err
	}
	if n.i == math.MinInt64 {
		return Value{}, evalError(DiagnosticOverflow, "Integer negation overflow")
	}
	if n.kind == Currency {
		return CurrencyValue(-n.i), nil
	}
	return arithmeticInteger(n.kind, -n.i, v.IsVariant())
}

func binaryValue(op ast.Kind, left, right Value, locales ...*localeRules) (result Value, err error) {
	l := localeOrDefault(locales)
	variant := left.IsVariant() || right.IsVariant()
	defer func() { result.variant = variant }()
	if op == ast.KindIS {
		if left.kind != Nothing || right.kind != Nothing {
			return Value{}, evalError(DiagnosticTypeMismatch, "Is requires object references")
		}
		return BooleanValue(true), nil
	}
	if left.kind == Nothing || right.kind == Nothing {
		return Value{}, evalError(DiagnosticTypeMismatch, "Nothing has no default value")
	}
	if op == ast.KindLIKE {
		if left.kind == Null || right.kind == Null {
			return NullValue(), nil
		}
		x, err := l.valueString(left)
		if err != nil {
			return Value{}, err
		}
		pattern, err := l.valueString(right)
		if err != nil {
			return Value{}, err
		}
		matched, err := l.like(x, pattern)
		return BooleanValue(matched), err
	}
	if op == ast.KindAMPERSAND {
		if left.kind == Null && right.kind == Null {
			return NullValue(), nil
		}
		return concatenate(left, right, l)
	}
	if op == ast.KindAND || op == ast.KindOR || op == ast.KindXOR || op == ast.KindEQV || op == ast.KindIMP {
		return logicalValue(op, left, right, l)
	}
	if left.kind == Null || right.kind == Null {
		return NullValue(), nil
	}
	if precedence(op) == 7 {
		return compareValue(op, left, right, l)
	}
	if op == ast.KindPLUS {
		if left.kind == Empty && right.kind == Empty {
			return IntegerValue(0), nil
		}
		if left.kind == Empty {
			return right, nil
		}
		if right.kind == Empty {
			return left, nil
		}
		if left.kind == String && right.kind == String || left.kind == String && !left.IsVariant() && right.IsVariant() || right.kind == String && !right.IsVariant() && left.IsVariant() {
			return concatenate(left, right, l)
		}
		if !left.IsVariant() && !right.IsVariant() && (left.kind == String || right.kind == String) {
			return Value{}, evalError(DiagnosticTypeMismatch, "Cannot add a typed String and a typed number")
		}
	}
	a, err := left.number(l)
	if err != nil {
		return Value{}, err
	}
	b, err := right.number(l)
	if err != nil {
		return Value{}, err
	}
	if op == ast.KindINTDIV || op == ast.KindMOD {
		a, err = roundedInteger(a, l)
		if err != nil {
			return Value{}, err
		}
		b, err = roundedInteger(b, l)
		if err != nil {
			return Value{}, err
		}
		if b.i == 0 {
			return Value{}, evalError(DiagnosticDivisionByZero, "Division by zero")
		}
		kind := integerKind(a, b)
		if a.i == math.MinInt64 && b.i == -1 {
			if op == ast.KindMOD {
				return integral(kind, 0)
			}
			return Value{}, evalError(DiagnosticOverflow, "Integer division overflow")
		}
		if op == ast.KindMOD {
			return integral(kind, a.i%b.i)
		}
		return arithmeticInteger(kind, a.i/b.i, variant)
	}
	if (a.kind == Date || b.kind == Date) && (op == ast.KindPLUS || op == ast.KindMINUS) {
		x, _ := a.Float64()
		y, _ := b.Float64()
		kind := Date
		if op == ast.KindMINUS {
			x -= y
			if a.kind == Date && b.kind == Date {
				kind = Double
			}
		} else {
			x += y
		}
		result, err := floating(kind, x)
		if err != nil && kind == Date && variant {
			return floating(Double, x)
		}
		return result, err
	}
	kind := numericKind(a, b)
	if op == ast.KindDIV || op == ast.KindPOW {
		kind = Double
		if op == ast.KindDIV && (a.kind == Single && (b.kind == Boolean || b.kind == Integer || b.kind == Byte || b.kind == Single) || b.kind == Single && (a.kind == Boolean || a.kind == Integer || a.kind == Byte)) {
			kind = Single
		}
	}
	if kind == Currency && op == ast.KindMULT && (a.kind == Single || a.kind == Double || b.kind == Single || b.kind == Double) {
		kind = Double
	}
	if kind == Currency {
		x, err := currencyConvert(a, l)
		if err != nil {
			return Value{}, err
		}
		y, err := currencyConvert(b, l)
		if err != nil {
			return Value{}, err
		}
		xr, yr := big.NewRat(x.i, 10000), big.NewRat(y.i, 10000)
		switch op {
		case ast.KindPLUS:
			xr.Add(xr, yr)
		case ast.KindMINUS:
			xr.Sub(xr, yr)
		case ast.KindMULT:
			xr.Mul(xr, yr)
		}
		return currencyFromRat(xr)
	}
	if kind == Single || kind == Double {
		x, _ := a.Float64()
		y, _ := b.Float64()
		var f float64
		switch op {
		case ast.KindPLUS:
			f = x + y
		case ast.KindMINUS:
			f = x - y
		case ast.KindMULT:
			f = x * y
		case ast.KindDIV:
			if y == 0 {
				return Value{}, evalError(DiagnosticDivisionByZero, "Division by zero")
			}
			f = x / y
		case ast.KindPOW:
			if x == 0 && y < 0 {
				return Value{}, evalError(DiagnosticDivisionByZero, "Zero raised to a negative power")
			}
			f = math.Pow(x, y)
		}
		v, err := floating(kind, f)
		if err != nil && variant && kind == Single {
			return floating(Double, f)
		}
		return v, err
	}
	x, y := big.NewInt(a.i), big.NewInt(b.i)
	switch op {
	case ast.KindPLUS:
		x.Add(x, y)
	case ast.KindMINUS:
		x.Sub(x, y)
	case ast.KindMULT:
		x.Mul(x, y)
	}
	if !x.IsInt64() {
		return Value{}, evalError(DiagnosticOverflow, "Integer arithmetic overflow")
	}
	return arithmeticInteger(kind, x.Int64(), variant)
}

func arithmeticInteger(kind ValueKind, n int64, variant bool) (Value, error) {
	v, err := integral(kind, n)
	if err == nil || !variant {
		return v, err
	}
	if kind == Byte {
		if n >= math.MinInt16 && n <= math.MaxInt16 {
			return IntegerValue(int16(n)), nil
		}
		if n >= math.MinInt32 && n <= math.MaxInt32 {
			return LongValue(int32(n)), nil
		}
		return DoubleValue(float64(n)), nil
	}
	if kind == Integer {
		if n >= math.MinInt32 && n <= math.MaxInt32 {
			return LongValue(int32(n)), nil
		}
		return DoubleValue(float64(n)), nil
	}
	if kind == Long {
		return DoubleValue(float64(n)), nil
	}
	return v, err
}

// Bound compile-time allocation independently of source size: a chain of
// #Const X = Previous & Previous must not exhaust the process while editing.
const maxStringBytes = 16 << 20

func concatenate(a, b Value, locales ...*localeRules) (Value, error) {
	l := localeOrDefault(locales)
	// Null is treated as empty for concatenation except when both are Null.
	if a.kind == Null {
		a = Value{}
	}
	if b.kind == Null {
		b = Value{}
	}
	x, err := l.valueString(a)
	if err != nil {
		return Value{}, err
	}
	y, err := l.valueString(b)
	if err != nil {
		return Value{}, err
	}
	if len(x) > maxStringBytes-len(y) {
		return Value{}, evalError(DiagnosticOverflow, "Conditional string exceeds the 16 MiB evaluation limit")
	}
	return StringValue(x + y), nil
}

func numericKind(a, b Value) ValueKind {
	if a.kind == Date || b.kind == Date {
		return Double
	}
	if a.kind == Currency || b.kind == Currency {
		return Currency
	}
	if a.kind == Double || b.kind == Double {
		return Double
	}
	if a.kind == Single || b.kind == Single {
		if a.kind == Long || b.kind == Long || a.kind == LongLong || b.kind == LongLong {
			return Double
		}
		return Single
	}
	return integerKind(a, b)
}

func integerKind(a, b Value) ValueKind {
	if a.kind == Byte && b.kind == Byte {
		return Byte
	}
	if a.kind == LongLong || b.kind == LongLong {
		return LongLong
	}
	if a.kind == Long || b.kind == Long {
		return Long
	}
	return Integer
}

func logicalValue(op ast.Kind, left, right Value, l *localeRules) (Value, error) {
	// Null propagates except where one operand determines the result in VBA's
	// three-valued logic. Both operands have already been evaluated by the parser.
	if left.kind == Null || right.kind == Null {
		v := left
		if v.kind == Null {
			v = right
		}
		if v.kind != Null {
			b, err := v.truth(l)
			if err != nil {
				return Value{}, err
			}
			if op == ast.KindAND && !b {
				return BooleanValue(false), nil
			}
			if op == ast.KindOR && b {
				return BooleanValue(true), nil
			}
			if op == ast.KindIMP && (left.kind != Null && !b || right.kind != Null && b) {
				return BooleanValue(true), nil
			}
		}
		return NullValue(), nil
	}
	a, err := roundedInteger(left, l)
	if err != nil {
		return Value{}, err
	}
	b, err := roundedInteger(right, l)
	if err != nil {
		return Value{}, err
	}
	var n int64
	switch op {
	case ast.KindAND:
		n = a.i & b.i
	case ast.KindOR:
		n = a.i | b.i
	case ast.KindXOR:
		n = a.i ^ b.i
	case ast.KindEQV:
		n = ^(a.i ^ b.i)
	case ast.KindIMP:
		n = ^a.i | b.i
	}
	if a.kind == Boolean && b.kind == Boolean {
		return BooleanValue(n != 0), nil
	}
	if a.kind == Byte && b.kind == Byte {
		return ByteValue(uint8(n)), nil
	}
	return integral(integerKind(a, b), n)
}

func compareValue(op ast.Kind, a, b Value, l *localeRules) (Value, error) {
	var cmp int
	textComparison := (a.kind == String || a.kind == Empty) && (b.kind == String || b.kind == Empty) && (a.kind == String || b.kind == String) || a.kind == String && !a.IsVariant() && b.IsVariant() || b.kind == String && !b.IsVariant() && a.IsVariant()
	if textComparison {
		x, err := l.valueString(a)
		if err != nil {
			return Value{}, err
		}
		y, err := l.valueString(b)
		if err != nil {
			return Value{}, err
		}
		cmp = l.collator.CompareString(x, y)
	} else if a.IsVariant() && b.IsVariant() && (a.kind == String || b.kind == String) {
		// Conditional bindings are Variants: numeric subtypes sort below String
		// subtypes, rather than coercing a numeric-looking String for comparison.
		cmp = -1
		if a.kind == String {
			cmp = 1
		}
	} else {
		x, err := a.number(l)
		if err != nil {
			return Value{}, err
		}
		y, err := b.number(l)
		if err != nil {
			return Value{}, err
		}
		if x.kind == Currency || y.kind == Currency {
			x, err = currencyConvert(x, l)
			if err != nil {
				return Value{}, err
			}
			y, err = currencyConvert(y, l)
			if err != nil {
				return Value{}, err
			}
		}
		if x.isIntegral() && y.isIntegral() || x.kind == Currency && y.kind == Currency {
			if x.i < y.i {
				cmp = -1
			} else if x.i > y.i {
				cmp = 1
			}
		} else {
			xf, _ := x.Float64()
			yf, _ := y.Float64()
			if x.kind == Single && y.kind == Double {
				yf = float64(float32(yf))
			}
			if y.kind == Single && x.kind == Double {
				xf = float64(float32(xf))
			}
			if xf < yf {
				cmp = -1
			} else if xf > yf {
				cmp = 1
			}
		}
	}
	var v bool
	switch op {
	case ast.KindEQ:
		v = cmp == 0
	case ast.KindNEQ:
		v = cmp != 0
	case ast.KindLT:
		v = cmp < 0
	case ast.KindLEQ:
		v = cmp <= 0
	case ast.KindGT:
		v = cmp > 0
	case ast.KindGEQ:
		v = cmp >= 0
	}
	return BooleanValue(v), nil
}
