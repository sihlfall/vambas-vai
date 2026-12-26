package preprocessor

import (
	"math"
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/core"
	"sihlfall.ch/vambas-vai/identifiers"
)

// This parser deliberately does not construct ordinary syntax nodes or resolve
// ordinary VBA symbols. Operands are evaluated eagerly, including And and Or.
type expressionParser struct {
	source                string
	locale                *localeRules
	bindings, environment map[string]Binding
	references            []ast.ConditionalReference
	tokens                []token
	pos, depth            int
	values                map[string]Value
	localeDependent       bool
	rejectUndefined       bool
	profile               Profile
	errorRange            core.TextRange
}

func (p *expressionParser) parse() (Value, error) {
	p.errorRange = core.UndefinedTextRange()
	v, err := p.binary(1)
	if err == nil && p.pos != len(p.tokens) {
		p.errorRange = p.tokens[p.pos].span
		err = evalError(DiagnosticUnsupported, "Unexpected or unsupported conditional expression syntax %q", p.tokens[p.pos].text)
	}
	return v, err
}

// Matches the ordinary parser's VBA precedence, including Not below comparisons
// and signs below exponentiation. VBA power is left-associative (unlike the
// ordinary parser's current implementation).
func precedence(kind ast.Kind) int {
	switch kind {
	case ast.KindIMP:
		return 1
	case ast.KindEQV:
		return 2
	case ast.KindXOR:
		return 3
	case ast.KindOR:
		return 4
	case ast.KindAND:
		return 5
	case ast.KindEQ, ast.KindNEQ, ast.KindLT, ast.KindLEQ, ast.KindGT, ast.KindGEQ, ast.KindIS, ast.KindLIKE:
		return 7
	case ast.KindAMPERSAND:
		return 8
	case ast.KindPLUS, ast.KindMINUS:
		return 9
	case ast.KindMOD:
		return 10
	case ast.KindINTDIV:
		return 11
	case ast.KindMULT, ast.KindDIV:
		return 12
	case ast.KindPOW:
		return 14
	}
	return 0
}

func (p *expressionParser) binary(minimum int) (Value, error) {
	p.depth++
	defer func() { p.depth-- }()
	if p.depth > 128 {
		return Value{}, evalError(DiagnosticNesting, "Conditional expression nesting limit exceeded")
	}
	left, err := p.unary()
	if err != nil {
		return Value{}, err
	}
	for p.pos < len(p.tokens) {
		op := p.tokens[p.pos]
		level := precedence(op.kind)
		if level < minimum {
			break
		}
		p.pos++
		next := level + 1
		right, err := p.binary(next)
		if err != nil {
			return Value{}, err
		}
		p.localeDependent = p.localeDependent || conditionalBinaryDependence(op.kind, left, right)
		left, err = binaryValue(op.kind, left, right, p.locale)
		if err != nil {
			p.errorRange = op.span
			return Value{}, err
		}
	}
	return left, nil
}

func (p *expressionParser) unary() (Value, error) {
	if p.pos == len(p.tokens) {
		return Value{}, evalError(DiagnosticSyntax, "Conditional expression expected")
	}
	t := p.tokens[p.pos]
	if t.kind == ast.KindMINUS || t.kind == ast.KindPLUS || t.kind == ast.KindNOT {
		p.pos++
		// The positive magnitude of a signed minimum cannot be represented by
		// its explicit suffix type. Fold only this boundary case, without
		// changing normal sign/exponent precedence.
		if t.kind == ast.KindMINUS && p.pos+1 < len(p.tokens) {
			n, s := p.tokens[p.pos], p.tokens[p.pos+1]
			if (n.kind == ast.KindNumericLiteral || n.kind == ast.KindLineNumber) && n.span.End() == s.span.Pos() && (p.pos+2 == len(p.tokens) || p.tokens[p.pos+2].kind != ast.KindPOW) {
				var v Value
				found := true
				switch n.text + s.text {
				case "32768%":
					v = IntegerValue(math.MinInt16)
				case "2147483648&":
					v = LongValue(math.MinInt32)
				case "9223372036854775808^":
					if p.profile.PointerBits == 64 {
						v = LongLongValue(math.MinInt64)
					} else {
						found = false
					}
				case "922337203685477.5808@":
					v = CurrencyValue(math.MinInt64)
				default:
					found = false
				}
				if found {
					p.pos += 2
					return v, nil
				}
			}
		}
		level := 13
		if t.kind == ast.KindNOT {
			level = 6
		}
		v, err := p.binary(level)
		if err == nil {
			p.localeDependent = p.localeDependent || v.kind == String
			v, err = unaryValue(t.kind, v, p.locale)
		}
		if err != nil && !p.errorRange.IsValid() {
			p.errorRange = t.span
		}
		return v, err
	}
	p.pos++
	switch t.kind {
	case ast.KindLPAREN:
		v, err := p.binary(1)
		if err != nil {
			return Value{}, err
		}
		if p.pos == len(p.tokens) || p.tokens[p.pos].kind != ast.KindRPAREN {
			p.errorRange = t.span
			return Value{}, evalError(DiagnosticSyntax, "Missing closing parenthesis")
		}
		p.pos++
		return v, nil
	case ast.KindTRUE:
		return BooleanValue(true), nil
	case ast.KindFALSE:
		return BooleanValue(false), nil
	case ast.KindEMPTY:
		return Value{}, nil
	case ast.KindNULL:
		return NullValue(), nil
	case ast.KindNOTHING:
		return NothingValue(), nil
	case ast.KindHASH:
		start := p.pos
		for p.pos < len(p.tokens) && p.tokens[p.pos].kind != ast.KindHASH {
			p.pos++
		}
		if p.pos == len(p.tokens) {
			p.errorRange = t.span
			return Value{}, evalError(DiagnosticSyntax, "Unterminated Date literal")
		}
		end := p.tokens[p.pos].span.Pos()
		p.pos++
		if start >= p.pos-1 {
			p.errorRange = t.span
			return Value{}, evalError(DiagnosticSyntax, "Empty Date literal")
		}
		v, err := p.locale.parseDateLiteral(p.source[t.span.End():end])
		if err != nil {
			p.errorRange = t.span.WithEnd(end + 1)
		}
		return v, err
	case ast.KindStringLiteral:
		return StringValue(t.value), nil
	case ast.KindNumericLiteral, ast.KindLineNumber:
		text := t.text
		if p.pos < len(p.tokens) && p.tokens[p.pos].span.Pos() == t.span.End() {
			if s := suffix(p.tokens[p.pos].kind); s != "" && s != "$" {
				text += s
				p.pos++
			}
		}
		v, err := numberLiteral(text, p.profile)
		if err != nil {
			p.errorRange = t.span
		}
		return v, err
	}
	if !startsName(t) {
		p.errorRange = t.span
		return Value{}, evalError(DiagnosticUnsupported, "Unsupported conditional expression syntax %q", t.text)
	}
	name, end := t.text, t.span.End()
	if p.pos < len(p.tokens) && p.tokens[p.pos].kind == ast.KindLPAREN {
		return p.call(t)
	}
	if p.pos < len(p.tokens) && p.tokens[p.pos].span.Pos() == end && suffix(p.tokens[p.pos].kind) != "" {
		name += p.tokens[p.pos].text
		end = p.tokens[p.pos].span.End()
		p.pos++
	}
	if p.pos < len(p.tokens) && (p.tokens[p.pos].kind == ast.KindLPAREN || p.tokens[p.pos].kind == ast.KindDOT || p.tokens[p.pos].kind == ast.KindEXCLAMATIONPOINT) {
		p.errorRange = t.span
		return Value{}, evalError(DiagnosticUnsupported, "Only direct whitelisted intrinsic calls are permitted in conditional expressions")
	}
	key, valid := nameKey(name)
	if !valid {
		p.errorRange = t.span
		return Value{}, evalError(DiagnosticSyntax, "Invalid conditional constant name")
	}
	v, found := p.values[key]
	ref := ast.ConditionalReference{Name: name, Range: t.span.WithEnd(end), Origin: "undefined", Declaration: core.UndefinedTextRange()}
	if found {
		if binding, ok := p.bindings[key]; ok {
			ref.Origin, ref.Declaration = "module", binding.Range
		} else if binding, ok := p.environment[key]; ok {
			ref.Origin = binding.Origin
		}
	} else if p.profile.Language == VB6 {
		v = IntegerValue(0)
	}
	ref.Value = v
	p.references = append(p.references, ref)
	if !found && p.rejectUndefined {
		p.errorRange = t.span
		return Value{}, evalError(DiagnosticUndefinedConstant, "Undefined conditional constant %q in #Const initializer", name)
	}
	v.variant = true
	return v, nil
}

func suffix(kind ast.Kind) string {
	switch kind {
	case ast.KindPERCENT:
		return "%"
	case ast.KindAMPERSAND:
		return "&"
	case ast.KindPOW:
		return "^"
	case ast.KindEXCLAMATIONPOINT:
		return "!"
	case ast.KindHASH:
		return "#"
	case ast.KindAT:
		return "@"
	case ast.KindDOLLAR:
		return "$"
	}
	return ""
}

func numberLiteral(text string, profile Profile) (Value, error) {
	text = identifiers.Fold(text)
	kind := Empty
	suffixed := false
	if len(text) > 0 {
		switch text[len(text)-1] {
		case '%':
			kind, suffixed = Integer, true
		case '&':
			kind, suffixed = Long, true
		case '^':
			kind, suffixed = LongLong, true
		case '!':
			kind, suffixed = Single, true
		case '#':
			kind, suffixed = Double, true
		case '@':
			kind, suffixed = Currency, true
		}
	}
	if suffixed {
		text = text[:len(text)-1]
	}
	if kind == Currency {
		r, err := decimalRat(strings.ReplaceAll(text, "d", "e"))
		if err != nil {
			return Value{}, err
		}
		return currencyFromRat(r)
	}
	if kind == LongLong && profile.PointerBits != 64 {
		return Value{}, evalError(DiagnosticUnsupported, "LongLong literals require a 64-bit profile")
	}
	if strings.HasPrefix(text, "&h") || strings.HasPrefix(text, "&o") {
		base := 16
		if text[1] == 'o' {
			base = 8
		}
		n, err := strconv.ParseUint(text[2:], base, 64)
		if err != nil {
			return Value{}, evalError(DiagnosticOverflow, "Invalid or overflowing radix literal")
		}
		if kind == Empty {
			kind = Integer
			if n > math.MaxUint16 {
				kind = Long
			}
		}
		switch kind {
		case Integer:
			if n <= math.MaxUint16 {
				return IntegerValue(int16(n)), nil
			}
		case Long:
			if n <= math.MaxUint32 {
				return LongValue(int32(n)), nil
			}
		case LongLong:
			return LongLongValue(int64(n)), nil
		default:
			return Value{}, evalError(DiagnosticUnsupported, "Radix literal requires an integer type suffix")
		}
		return Value{}, evalError(DiagnosticOverflow, "Radix literal overflow")
	}
	floatingText := strings.ContainsAny(text, ".ed")
	if !floatingText && kind != Single && kind != Double {
		n, err := strconv.ParseInt(text, 10, 64)
		if err == nil {
			if kind == Empty {
				switch {
				case n <= math.MaxInt16:
					kind = Integer
				case n <= math.MaxInt32:
					kind = Long
				default:
					kind = Double
				}
			}
			if kind != Double {
				return integral(kind, n)
			}
		} else if kind != Empty {
			return Value{}, evalError(DiagnosticOverflow, "Integer literal overflow")
		}
	}
	if kind == Integer || kind == Long || kind == LongLong {
		return Value{}, evalError(DiagnosticSyntax, "Integer suffix requires an integer literal")
	}
	if kind == Empty {
		kind = Double
	}
	f, err := strconv.ParseFloat(strings.ReplaceAll(text, "d", "e"), 64)
	if err != nil {
		return Value{}, evalError(DiagnosticOverflow, "Invalid or overflowing numeric literal")
	}
	return floating(kind, f)
}
