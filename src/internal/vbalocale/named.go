package vbalocale

import (
	"math"
	"math/big"
	"strings"
	"unicode/utf16"
)

// normalize implements the measured conversion grammar, leaving universal
// numeric rounding to the existing twins. It preserves every significant digit.
func (t Table) normalize(text string) (string, Error) {
	text = trim(text, true)
	if strings.HasPrefix(text, "&") {
		return text, 0
	}
	sign, currency, negative := false, false, false
	if t.Name != "iso" && strings.HasPrefix(text, "(") {
		if !strings.HasSuffix(text, ")") {
			return "", TypeMismatch
		}
		sign, negative = true, true
		text = trim(text[1:len(text)-1], true)
	}
	for {
		n, minus := 0, false
		if strings.HasPrefix(text, t.Negative) && t.Negative != "" {
			n, minus = len(t.Negative), true
		} else if strings.HasPrefix(text, "+") {
			n = 1
		}
		if n != 0 {
			if sign {
				return "", TypeMismatch
			}
			sign, negative = true, minus
			text = text[n:]
		} else if t.Name != "iso" && t.CurrencySymbol != "" && strings.HasPrefix(text, t.CurrencySymbol) {
			if currency {
				return "", TypeMismatch
			}
			currency = true
			text = text[len(t.CurrencySymbol):]
		} else if t.Name != "iso" && t.Negative != "" && strings.HasSuffix(text, t.Negative) {
			if sign {
				return "", TypeMismatch
			}
			sign, negative = true, true
			text = text[:len(text)-len(t.Negative)]
		} else if t.Name != "iso" && strings.HasSuffix(text, "+") {
			if sign {
				return "", TypeMismatch
			}
			sign = true
			text = text[:len(text)-1]
		} else if t.Name != "iso" && t.CurrencySymbol != "" && strings.HasSuffix(text, t.CurrencySymbol) {
			if currency {
				return "", TypeMismatch
			}
			currency = true
			text = text[:len(text)-len(t.CurrencySymbol)]
		} else {
			break
		}
		text = trim(text, true)
	}
	if text == "" {
		return "", TypeMismatch
	}
	var out strings.Builder
	if negative {
		out.WriteByte('-')
	}
	digits, exponent := false, false
	tokens := []struct{ text, replacement string }{{t.Decimal, "."}}
	if t.Name != "iso" {
		tokens = append(tokens, struct{ text, replacement string }{t.CurrencyDecimal, "."},
			struct{ text, replacement string }{t.Group, ""},
			struct{ text, replacement string }{t.CurrencyGroup, ""})
	}
	if t.Name != "iso" && (t.Group == "\u202f" || t.Group == "\u00a0") {
		tokens = append(tokens, struct{ text, replacement string }{" ", ""})
	}
	tokens = append(tokens, struct{ text, replacement string }{t.Negative, "-"})
	for len(text) > 0 {
		matched := false
		for _, token := range tokens {
			if token.text == "" || !strings.HasPrefix(text, token.text) {
				continue
			}
			if token.replacement == "" && (!digits || exponent) {
				return "", TypeMismatch
			}
			if exponent && token.replacement == "." {
				return "", TypeMismatch
			}
			out.WriteString(token.replacement)
			text = text[len(token.text):]
			matched = true
			break
		}
		if matched {
			continue
		}
		c := text[0]
		if c == '.' {
			return "", TypeMismatch
		}
		if c >= '0' && c <= '9' {
			digits = true
		}
		if strings.ContainsRune("EeDd", rune(c)) {
			exponent = true
		}
		out.WriteByte(c)
		text = text[1:]
	}
	return out.String(), 0
}

func (t Table) ParseDouble(text string) (float64, Error) {
	normalized, e := t.normalize(text)
	if e != 0 {
		return 0, e
	}
	return ParseDouble(normalized)
}
func (t Table) ParseSingle(text string) (float32, Error) {
	n, e := t.ParseDouble(text)
	if e != 0 {
		return 0, e
	}
	if math.Abs(n) > math.MaxFloat32 {
		return 0, Overflow
	}
	return float32(n), 0
}
func (t Table) ParseInteger(text string, bits int, unsigned bool) (int64, Error) {
	if len(utf16.Encode([]rune(text))) > 1024 && !strings.HasPrefix(trim(text, true), "&") {
		return 0, TypeMismatch
	}
	normalized, e := t.normalize(text)
	if e != 0 {
		return 0, e
	}
	return ParseInteger(normalized, bits, unsigned)
}
func (t Table) ParseCurrency(text string) (int64, Error) {
	if len(utf16.Encode([]rune(text))) > 1024 && !strings.HasPrefix(trim(text, true), "&") {
		return 0, TypeMismatch
	}
	normalized, e := t.normalize(text)
	if e != 0 {
		return 0, e
	}
	return ParseCurrency(normalized)
}
func (t Table) ParseDecimal(text string) (DecimalValue, Error) {
	if len(utf16.Encode([]rune(text))) > 1024 && !strings.HasPrefix(trim(text, true), "&") {
		return DecimalValue{}, TypeMismatch
	}
	normalized, e := t.normalize(text)
	if e != 0 {
		return DecimalValue{}, e
	}
	value, e := ParseDecimal(normalized)
	if e != 0 || t.Name == "iso" {
		return value, e
	}
	value.NegativeZero = value.Coefficient.Sign() == 0 && strings.HasPrefix(normalized, "-")
	for value.Scale > 0 {
		q, r := new(big.Int), new(big.Int)
		q.QuoRem(value.Coefficient, big.NewInt(10), r)
		if r.Sign() != 0 {
			break
		}
		value.Coefficient = q
		value.Scale--
	}
	return value, 0
}
func (t Table) ParseBoolean(text string) (int16, Error) {
	word := trim(text, true)
	if asciiEqual(word, t.True) || asciiEqual(word, "#TRUE#") {
		return -1, 0
	}
	if asciiEqual(word, t.False) || asciiEqual(word, "#FALSE#") {
		return 0, 0
	}
	n, e := t.ParseDouble(text)
	if e != 0 {
		return 0, e
	}
	if n != 0 {
		return -1, 0
	}
	return 0, 0
}
func (t Table) FormatBoolean(n int16) string {
	if n != 0 {
		return t.True
	}
	return t.False
}
func (t Table) localize(text string) string {
	return strings.NewReplacer(".", t.Decimal, "-", t.Negative).Replace(text)
}
func (t Table) FormatFloat(n float64, single bool) (string, Error) {
	text, e := FormatFloat(n, single)
	if e != 0 || math.IsInf(n, 0) || math.IsNaN(n) {
		return text, e
	}
	return t.localize(text), 0
}
func (t Table) FormatFixed(d DecimalValue) string { return t.localize(FormatFixed(d)) }
