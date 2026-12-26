package vbalocale

import (
	"math"
	"math/big"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/internal/vbaformat"
)

const (
	FormatNumber = iota
	FormatPercent
	FormatCurrency
)

// FormatNumeric renders an already prepared finite magnitude. It is the Go
// twin of vbv_format_numeric; nil represents an Empty or Null expression.
func (t Table) FormatNumeric(value *big.Rat, options [4]int32, operation int) (string, Error) {
	return t.formatNumeric(value, 0, options, operation, vbaformat.Vba)
}

// FormatNumericFloat preserves nonfinite payloads and applies the measured
// Single/Double significant-digit preparation before percent scaling.
func (t Table) FormatNumericFloat(value float64, single bool, options [4]int32, operation int, dialect vbaformat.Dialect) (string, Error) {
	if single {
		value = float64(float32(value))
	}
	if math.IsInf(value, 0) || math.IsNaN(value) {
		return t.formatNumeric(nil, math.Float64bits(value), options, operation, dialect)
	}
	magnitude, _ := t.FormatFloatMagnitude(value, single)
	return t.formatNumeric(magnitude, 0, options, operation, dialect)
}

func (t Table) formatNumeric(value *big.Rat, bits uint64, options [4]int32, operation int, dialect vbaformat.Dialect) (string, Error) {
	places, leading, parens, grouping := options[0], options[1], options[2], options[3]
	if operation < FormatNumber || operation > FormatCurrency || places < -1 || places > 255 {
		return "", 5
	}
	for _, flag := range options[1:] {
		if flag != -2 && flag != -1 && flag != 0 {
			return "", 5
		}
	}
	if value == nil && bits == 0 {
		return "", 0
	}
	decimal, separator, groups := t.Decimal, t.Group, t.Grouping
	digits, zero, group, style := t.Digits, t.LeadingZero, t.GroupDigits, t.NegativeFormat
	currency, percent := operation == FormatCurrency, operation == FormatPercent
	if currency {
		decimal, separator, groups = t.CurrencyDecimal, t.CurrencyGroup, t.CurrencyGrouping
		digits, zero, group = t.CurrencyDigits, t.CurrencyLeadingZero, t.CurrencyGroupDigits
	} else if percent {
		decimal, separator, groups = t.Percent.Decimal, t.Percent.Group, t.Percent.Grouping
		digits, zero, group, style = t.Percent.Digits, t.Percent.LeadingZero, t.Percent.GroupDigits, t.Percent.NegativeFormat
	}
	if places == -1 {
		places = int32(digits)
	}
	if leading != -2 {
		zero = leading != 0
	}
	if grouping != -2 {
		group = grouping != 0
	}
	var integer, fraction string
	negative := bits>>63 != 0
	if bits != 0 {
		if dialect == vbaformat.Vb6 {
			if bits&0x7fffffffffffffff == 0x7ff0000000000000 {
				if negative {
					return "-1.#INF", 0
				}
				return "1.#INF", 0
			}
			if bits == 0xfff8000000000000 {
				return "-1.#IND", 0
			}
			integer = "1" + decimal + "#R"
			if percent {
				integer = "1#Q" + decimal + "NB"
			}
		} else {
			integer = strings.TrimPrefix(formatNumericNonfinite(bits), "-")
			if percent {
				integer += "00"
			}
			if group {
				integer = groupPictureDigits(integer, groups, separator)
			}
			if places != 0 {
				integer += decimal + strings.Repeat("0", int(places))
			}
		}
	} else {
		magnitude := new(big.Rat).Abs(value)
		if percent {
			magnitude.Mul(magnitude, big.NewRat(100, 1))
		}
		rounded := magnitude.FloatString(int(places))
		integer, fraction, _ = strings.Cut(rounded, ".")
		negative = value.Sign() < 0 && strings.Trim(rounded, "0.") != ""
		if !zero && integer == "0" {
			integer = ""
		}
		if group {
			integer = groupPictureDigits(integer, groups, separator)
		}
		if places != 0 {
			integer += decimal + fraction
		}
	}
	picture := "n"
	if percent {
		picture = "n%"
	}
	if currency {
		positive := [...]string{"$n", "n$", "$ n", "n $"}
		picture = positive[t.CurrencyPositiveFormat]
		if negative {
			styles := [...]string{"($n)", "-$n", "$-n", "$n-", "(n$)", "-n$", "n-$", "n$-", "-n $", "-$ n", "n $-", "$ n-", "$ -n", "n- $", "($ n)", "(n $)"}
			style = t.CurrencyNegativeFormat
			if parens == -1 {
				style = [...]uint8{0, 0, 0, 0, 4, 4, 4, 4, 15, 14, 15, 14, 14, 15, 14, 15}[style]
			}
			if parens == 0 {
				switch style {
				case 0:
					style = 1
				case 4:
					style = 5
				case 14:
					style = 9
				case 15:
					style = 8
				}
			}
			picture = styles[style]
		}
	} else if negative {
		if parens == -1 {
			style = 0
		}
		if parens == 0 && style == 0 {
			style = 1
		}
		picture = [...]string{"(n)", "-n", "- n", "n-", "n -"}[style]
		if percent {
			picture = [...]string{"(n%)", "-n%", "- n%", "n-%", "n -%"}[style]
		}
	}
	var out strings.Builder
	for _, c := range picture {
		switch c {
		case '$':
			out.WriteString(t.CurrencySymbol)
		case '-':
			out.WriteString(t.Negative)
		case '%':
			out.WriteString(t.Percent.Symbol)
		case 'n':
			out.WriteString(integer)
		default:
			out.WriteRune(c)
		}
	}
	text := out.String()
	if len(utf16.Encode([]rune(text))) > 8192 {
		return "", 5
	}
	return text, 0
}

func formatNumericNonfinite(bits uint64) string {
	magnitude := bits & 0x7fffffffffffffff
	if magnitude == 0x7ff0000000000000 {
		return "inf"
	}
	if bits == 0xfff8000000000000 {
		return "nan(ind)"
	}
	if magnitude&0x0008000000000000 == 0 {
		return "nan(snan)"
	}
	return "nan"
}
