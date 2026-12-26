package preprocessor

import (
	"math"
	"math/big"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/core"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
)

func allowedIntrinsic(name string) bool {
	switch name {
	case "int", "fix", "abs", "sgn", "len", "lenb", "cbool", "cbyte", "ccur", "cdate", "cdbl", "cint", "clng", "clnglng", "clngptr", "csng", "cstr", "cvar":
		return true
	}
	return false
}

func (p *expressionParser) call(name token) (Value, error) {
	key := identifiers.Fold(name.text)
	p.errorRange = name.span
	if !allowedIntrinsic(key) {
		return Value{}, evalError(DiagnosticUnsupported, "Function %q is not permitted in conditional expressions", name.text)
	}
	if _, shadowed := p.values[key]; shadowed {
		return Value{}, evalError(DiagnosticTypeMismatch, "Conditional constant %q is not callable", name.text)
	}
	p.pos++ // (
	if p.pos == len(p.tokens) || p.tokens[p.pos].kind == ast.KindRPAREN {
		return Value{}, evalError(DiagnosticSyntax, "%s requires exactly one argument", name.text)
	}
	p.errorRange = core.UndefinedTextRange()
	v, err := p.binary(1)
	if err != nil {
		return Value{}, err
	}
	if p.pos == len(p.tokens) || p.tokens[p.pos].kind != ast.KindRPAREN {
		p.errorRange = name.span
		return Value{}, evalError(DiagnosticSyntax, "%s requires exactly one positional argument and a closing parenthesis", name.text)
	}
	p.pos++
	switch key {
	case "cstr", "len", "lenb":
		p.localeDependent = p.localeDependent || vbalocale.DisplayDependence(localeValue(v)) != vbalocale.Independent
	case "cbool", "cbyte", "ccur", "cdate", "cdbl", "cint", "clng", "clnglng", "clngptr", "csng", "int", "fix", "abs", "sgn":
		p.localeDependent = p.localeDependent || v.kind == String
	}
	result, err := intrinsicValue(key, v, p.profile, p.locale)
	if err != nil {
		p.errorRange = name.span
	}
	return result, err
}

func intrinsicValue(name string, v Value, profile Profile, l *localeRules) (Value, error) {
	if name == "cvar" {
		v.variant = true
		return v, nil
	}
	if v.kind == Null {
		switch name {
		case "abs", "int", "fix", "len", "lenb":
			return NullValue(), nil
		}
		return Value{}, evalError(DiagnosticTypeMismatch, "Invalid use of Null in %s", name)
	}
	switch name {
	case "cbool":
		b, err := v.truth(l)
		return BooleanValue(b), err
	case "cbyte":
		if v.kind == Boolean {
			return ByteValue(uint8(v.i)), nil
		}
		return integerConvert(Byte, v, l)
	case "cint":
		return integerConvert(Integer, v, l)
	case "clng":
		return integerConvert(Long, v, l)
	case "clnglng", "clngptr":
		if name == "clnglng" && profile.PointerBits != 64 {
			return Value{}, evalError(DiagnosticUnsupported, "CLngLng requires a 64-bit profile")
		}
		kind := LongLong
		if profile.PointerBits == 32 {
			kind = Long
		}
		return integerConvert(kind, v, l)
	case "ccur":
		result, err := currencyConvert(v, l)
		result.variant = false
		return result, err
	case "cdate":
		if v.kind == String {
			date, code := l.table.ConvertDateInYear(v.s, l.referenceYear)
			return DateValue(date), l.conversionError(code, "Date")
		}
		n, err := v.number(l)
		if err != nil {
			return Value{}, err
		}
		f, _ := n.Float64()
		return floating(Date, f)
	case "cdbl", "csng":
		if name == "csng" && v.kind == String {
			f, code := l.table.ParseSingle(v.s)
			return SingleValue(f), l.conversionError(code, "Single")
		}
		n, err := v.number(l)
		if err != nil {
			return Value{}, err
		}
		f, _ := n.Float64()
		kind := Double
		if name == "csng" {
			kind = Single
		}
		return floating(kind, f)
	case "cstr":
		s, err := l.valueString(v)
		return StringValue(s), err
	case "len", "lenb":
		var n int
		if v.kind == String || v.IsVariant() {
			s, err := l.valueString(v)
			if err != nil {
				return Value{}, err
			}
			n = len(utf16.Encode([]rune(s)))
			if name == "lenb" {
				n *= 2
			}
		} else {
			switch v.kind {
			case Byte:
				n = 1
			case Boolean, Integer:
				n = 2
			case Long, Single:
				n = 4
			case LongLong, Double, Currency, Date:
				n = 8
			default:
				return Value{}, evalError(DiagnosticTypeMismatch, "%s requires a scalar value", name)
			}
		}
		result := LongValue(int32(n))
		result.variant = true
		return result, nil
	}
	n, err := v.number(l)
	if err != nil {
		return Value{}, err
	}
	n.variant = v.IsVariant()
	if n.kind == Boolean {
		n.kind = Integer
	}
	if name == "sgn" {
		f, _ := n.Float64()
		sign := int16(0)
		if f < 0 {
			sign = -1
		} else if f > 0 {
			sign = 1
		}
		result := IntegerValue(sign)
		result.variant = true
		return result, nil
	}
	if name == "abs" {
		if n.kind == Date {
			n.kind = Double
		}
		f, _ := n.Float64()
		if f < 0 {
			// Abs preserves the numeric subtype, even for Variant arguments;
			// unlike arithmetic negation it cannot widen an overflowing Integer.
			n.variant = false
			n, err = unaryValue(ast.KindMINUS, n, l)
		}
		n.variant = true
		return n, err
	}
	if name == "int" || name == "fix" {
		if n.isIntegral() {
			n.variant = true
			return n, nil
		}
		if n.kind == Currency {
			q, remainder := new(big.Int), new(big.Int)
			q.QuoRem(big.NewInt(n.i), big.NewInt(10000), remainder)
			if name == "int" && n.i < 0 && remainder.Sign() != 0 {
				q.Sub(q, big.NewInt(1))
			}
			result, err := currencyFromRat(new(big.Rat).SetInt(q))
			result.variant = true
			return result, err
		}
		f, _ := n.Float64()
		if name == "int" {
			f = math.Floor(f)
		} else {
			f = math.Trunc(f)
		}
		result, err := floating(n.kind, f)
		result.variant = true
		return result, err
	}
	return Value{}, evalError(DiagnosticUnsupported, "Unknown conditional intrinsic %q", name)
}
