package vbalocale

import (
	"math"
	"math/big"
	"slices"
	"strings"
	"unicode"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/internal/vbalocale/collation"
)

// FormatFloatMagnitude applies the same significant-digit preparation as the
// C picture renderer. It precedes scaling and rounding to the picture's places.
func (t Table) FormatFloatMagnitude(value float64, single bool) (*big.Rat, bool) {
	if math.IsNaN(value) || math.IsInf(value, 0) {
		return nil, false
	}
	digits := t.DoubleDigits
	if single {
		digits = t.SingleDigits
		value = float64(float32(value))
		if math.IsInf(value, 0) {
			return nil, false
		}
	}
	return new(big.Rat).SetString(formatSignificant(value, digits))
}

// FormatSimpleNumberPicture handles pictures for which the layout consists of
// contiguous required digits, optional thousands grouping and percent scaling.
// Callers leave more general pictures to the runtime.
func (t Table) FormatSimpleNumberPicture(value *big.Rat, picture string) (string, bool) {
	if len(picture) > 257 {
		return "", false
	}
	percent := asciiEqual(picture, "percent")
	group := asciiEqual(picture, "standard")
	switch {
	case percent, group, asciiEqual(picture, "fixed"):
		picture = "0.00"
	case strings.HasPrefix(picture, "#,##0"):
		group = true
		picture = picture[len("#,##"):]
	}
	if strings.HasSuffix(picture, "%") {
		percent = true
		picture = strings.TrimSuffix(picture, "%")
	}
	whole, fractional, point := strings.Cut(picture, ".")
	if whole == "" || strings.Trim(whole, "0") != "" || strings.Trim(fractional, "0") != "" ||
		len(whole)+len(fractional) > 257 || point && fractional == "" {
		return "", false
	}
	magnitude := new(big.Rat).Abs(value)
	if percent {
		magnitude.Mul(magnitude, big.NewRat(100, 1))
	}
	result := magnitude.FloatString(len(fractional)) // ties away from zero
	integer, fraction, _ := strings.Cut(result, ".")
	if len(integer) < len(whole) {
		integer = strings.Repeat("0", len(whole)-len(integer)) + integer
	}
	if group && t.Group != "" {
		integer = groupPictureDigits(integer, t.Grouping, t.Group)
	}
	if point {
		integer += t.Decimal + fraction
	}
	if percent {
		integer += t.Percent.Symbol
	}
	if value.Sign() < 0 && strings.Trim(result, "0.") != "" {
		integer = t.Negative + integer
	}
	return integer, true
}

func groupPictureDigits(digits, grouping, separator string) string {
	if grouping == "" || grouping[0] == '0' {
		return digits
	}
	var groups []string
	for i := 0; ; {
		size := int(grouping[i] - '0')
		if len(digits) <= size {
			break
		}
		cut := len(digits) - size
		groups = append(groups, digits[cut:])
		digits = digits[:cut]
		if i+1 == len(grouping) {
			break
		}
		if grouping[i+2] != '0' {
			i += 2
		}
	}
	var out strings.Builder
	out.WriteString(digits)
	for i := len(groups) - 1; i >= 0; i-- {
		out.WriteString(separator)
		out.WriteString(groups[i])
	}
	return out.String()
}

// FormatCase is the Go twin of vbvrt_format_case: the case pairs of UCase and
// LCase, alike in every region. Unpaired surrogates stay unchanged.
func (t Table) FormatCase(units []uint16, upper bool) []uint16 {
	mapping := collation.Lower
	if upper {
		mapping = collation.Upper
	}
	out := slices.Clone(units)
	for i := 0; i < len(out); i++ {
		if i+1 < len(out) {
			if r := utf16.DecodeRune(rune(out[i]), rune(out[i+1])); r != unicode.ReplacementChar {
				first, second := utf16.EncodeRune(mapping(r))
				out[i], out[i+1] = uint16(first), uint16(second)
				i++
				continue
			}
		}
		out[i] = uint16(mapping(rune(out[i])))
	}
	return out
}

// FormatSimpleStringPicture handles a picture made entirely of string
// directives. The result is foldable as source text when UTF-16 survives
// decoding and encoding unchanged.
func (t Table) FormatSimpleStringPicture(text, picture string) (string, bool) {
	if picture == "" || len(picture) > 257 || strings.Trim(picture, "@&!<>") != "" {
		return "", false
	}
	units := utf16.Encode([]rune(text))
	slots := strings.Count(picture, "@") + strings.Count(picture, "&")
	left := strings.Contains(picture, "!")
	if i := strings.LastIndexAny(picture, "<>"); i >= 0 {
		units = t.FormatCase(units, picture[i] == '>')
	}
	if slots == 0 {
		if left {
			return "", true
		}
		return string(utf16.Decode(units)), true
	}
	pos := min(0, len(units)-slots)
	if left {
		pos = max(0, len(units)-slots)
	}
	var out []uint16
	for _, p := range picture {
		if p != '@' && p != '&' {
			continue
		}
		slots--
		switch {
		case pos < 0 || pos >= len(units):
			if p == '@' {
				out = append(out, ' ')
			}
		case !left && slots == 0:
			out = append(out, units[pos:]...)
		default:
			out = append(out, units[pos])
		}
		pos++
	}
	runes := utf16.Decode(out)
	return string(runes), slices.Equal(utf16.Encode(runes), out)
}
