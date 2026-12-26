package vbalocale

import (
	"fmt"
	"math"
	"math/big"
	"strconv"
	"strings"
	"unicode/utf16"
)

// Error is a VBA conversion error number. Zero denotes success.
type Error uint16

const (
	Overflow     Error = 6
	TypeMismatch Error = 13
)

// space is ASCII whitespace; conversion text also admits NBSP and narrow
// NBSP, as OleAut32 does at every captured LCID. File and Val text stay ASCII.
func space(c rune, conversion bool) bool {
	return c == ' ' || c >= 9 && c <= 13 || conversion && (c == 0xA0 || c == 0x202F)
}

func trim(text string, conversion bool) string {
	return strings.TrimFunc(text, func(c rune) bool { return space(c, conversion) })
}

// radix reads "&H" and "&O" digits as two's complement at the target's
// width, like vbvrt_numeric_radix_width: 16 bits read a value of up to
// 0xFFFF as Integer, 64 bits read every value as LongLong, and other widths
// read a value of up to 0xFFFFFFFF as Long.
func radix(text string, width int) (int64, Error) {
	text = trim(text, true)[1:]
	base := 8
	if len(text) > 0 {
		switch text[0] {
		case 'h', 'H':
			base = 16
			text = text[1:]
		case 'o', 'O':
			text = text[1:]
		}
	}
	n, err := strconv.ParseUint(text, base, 64)
	if err != nil {
		if e, ok := err.(*strconv.NumError); ok && e.Err == strconv.ErrRange {
			return 0, Overflow
		}
		return 0, TypeMismatch
	}
	if width == 16 && n <= math.MaxUint16 {
		return int64(int16(n)), 0
	}
	if width != 64 && n <= math.MaxUint32 {
		return int64(int32(n)), 0
	}
	return int64(n), 0
}

type scanned struct {
	digits   string
	scale    int
	negative bool
}

// scan admits only ISO decimal syntax. Decimal point and exponent syntax are
// shared by the floating and fixed-point paths; radix syntax is handled first.
func scan(text string, conversion bool) (scanned, Error) {
	text = trim(text, conversion)
	d := scanned{}
	if len(text) > 0 && (text[0] == '+' || text[0] == '-') {
		d.negative = text[0] == '-'
		text = trim(text[1:], conversion)
	}
	var digits strings.Builder
	point := false
	at := 0
	for ; at < len(text); at++ {
		c := text[at]
		if c == '.' && !point {
			point = true
			continue
		}
		if c < '0' || c > '9' {
			break
		}
		digits.WriteByte(c)
		if point {
			d.scale++
		}
	}
	if digits.Len() == 0 {
		return d, TypeMismatch
	}
	if at < len(text) && strings.ContainsRune("eEdD", rune(text[at])) {
		at++
		negative := false
		if at < len(text) && (text[at] == '+' || text[at] == '-') {
			negative = text[at] == '-'
			at++
		}
		start, exponent := at, 0
		cap := len(text) + 10000
		for ; at < len(text) && text[at] >= '0' && text[at] <= '9'; at++ {
			if exponent < cap {
				exponent = exponent*10 + int(text[at]-'0')
				if exponent > cap {
					exponent = cap
				}
			}
		}
		if at == start {
			return d, TypeMismatch
		}
		if negative {
			d.scale += exponent
		} else {
			d.scale -= exponent
		}
	}
	if at != len(text) {
		return d, TypeMismatch
	}
	d.digits = digits.String()
	return d, 0
}

// ParseDouble truncates to 20 significant decimal digits before rounding to
// binary64, matching the runtime's integer-only parser. Underflow keeps -0.
func ParseDouble(text string) (float64, Error) {
	text = trim(text, true)
	if strings.HasPrefix(text, "&") {
		n, e := radix(text, 32)
		return float64(n), e
	}
	d, e := scan(text, true)
	if e != 0 {
		return 0, e
	}
	return decimalDouble(d, 20)
}

// ParseUniversalDouble preserves file/Val precision rather than applying the
// conversion parser's measured 20-significant-digit truncation.
func ParseUniversalDouble(text string) (float64, Error) {
	if len(text) > 1024 {
		return 0, TypeMismatch
	}
	d, e := scan(text, false)
	if e != 0 {
		return 0, e
	}
	return decimalDouble(d, 1024)
}

func decimalDouble(d scanned, keep int) (float64, Error) {
	digits := strings.TrimLeft(d.digits, "0")
	if digits == "" {
		if d.negative {
			return math.Copysign(0, -1), 0
		}
		return 0, 0
	}
	exponent := len(digits) - d.scale
	if len(digits) > keep {
		digits = digits[:keep]
	}
	exponent -= len(digits)
	canonical := digits + "e" + strconv.Itoa(exponent)
	if d.negative {
		canonical = "-" + canonical
	}
	n, err := strconv.ParseFloat(canonical, 64)
	if math.IsInf(n, 0) {
		return 0, Overflow
	}
	if err != nil && n != 0 {
		return 0, TypeMismatch
	}
	return n, 0
}

func ParseSingle(text string) (float32, Error) {
	n, e := ParseDouble(text)
	if e != 0 {
		return 0, e
	}
	if math.Abs(n) > math.MaxFloat32 {
		return 0, Overflow
	}
	return float32(n), 0
}

func ParseBoolean(text string) (int16, Error) {
	t := ISOTable()
	word := trim(text, true)
	if asciiEqual(word, t.True) || asciiEqual(word, "#TRUE#") {
		return -1, 0
	}
	if asciiEqual(word, t.False) || asciiEqual(word, "#FALSE#") {
		return 0, 0
	}
	n, e := ParseDouble(text)
	if e != 0 {
		return 0, e
	}
	if n != 0 {
		return -1, 0
	}
	return 0, 0
}

type DecimalValue struct {
	Coefficient  *big.Int // Signed, exact integer coefficient.
	Scale        int
	NegativeZero bool // Named-locale Decimal parsing preserves an input -0 payload.
}

// fixed reads radix text at radixBits, as radix explains.
func fixed(text string, radixBits int) (scanned, *big.Int, Error) {
	length := len(utf16.Encode([]rune(text)))
	text = trim(text, true)
	if strings.HasPrefix(text, "&") {
		n, e := radix(text, radixBits)
		v := big.NewInt(n)
		negative := n < 0
		return scanned{negative: negative}, v.Abs(v), e
	}
	if length == 0 || length > 1024 {
		return scanned{}, nil, TypeMismatch
	}
	d, e := scan(text, true)
	if e != 0 {
		return d, nil, e
	}
	n, _ := new(big.Int).SetString(d.digits, 10)
	if n.BitLen() > 256 {
		return d, nil, Overflow
	}
	if d.scale < 0 {
		n.Mul(n, pow10(-d.scale))
		d.scale = 0
	}
	if n.BitLen() > 256 {
		return d, nil, Overflow
	}
	return d, n, 0
}

func pow10(n int) *big.Int { return new(big.Int).Exp(big.NewInt(10), big.NewInt(int64(n)), nil) }
func rounded(n *big.Int, places int) (*big.Int, *big.Int) {
	if places <= 0 {
		return new(big.Int).Set(n), new(big.Int)
	}
	divisor := pow10(places)
	q, r := new(big.Int), new(big.Int)
	q.QuoRem(n, divisor, r)
	cmp := new(big.Int).Lsh(new(big.Int).Set(r), 1).Cmp(divisor)
	if cmp > 0 || cmp == 0 && q.Bit(0) != 0 {
		q.Add(q, big.NewInt(1))
	}
	return q, r
}

// ParseInteger reads radix text at the width of its target: 8-bit Byte text
// at 32 bits, as the runtime's Byte conversion does, and otherwise at `bits`.
func ParseInteger(text string, bits int, unsigned bool) (int64, Error) {
	radixBits := bits
	if radixBits < 16 {
		radixBits = 32
	}
	d, n, e := fixed(text, radixBits)
	if e != 0 {
		return 0, e
	}
	q, _ := rounded(n, d.scale)
	if d.negative {
		q.Neg(q)
	}
	limit := new(big.Int).Lsh(big.NewInt(1), uint(bits))
	if !unsigned {
		limit.Rsh(limit, 1)
	}
	if q.Sign() < 0 {
		if unsigned || new(big.Int).Neg(q).Cmp(limit) > 0 {
			return 0, Overflow
		}
	} else if q.Cmp(limit) >= 0 {
		return 0, Overflow
	}
	return q.Int64(), 0
}

func ParseCurrency(text string) (int64, Error) {
	d, n, e := fixed(text, 32)
	if e != 0 {
		return 0, e
	}
	if d.scale < 4 {
		n.Mul(n, pow10(4-d.scale))
		d.scale = 4
	}
	limit := new(big.Int).Lsh(big.NewInt(1), 63)
	if !d.negative {
		limit.Sub(limit, big.NewInt(1))
	}
	// Currency checks the unrounded magnitude against its signed limit.
	bound := new(big.Int).Mul(limit, pow10(d.scale-4))
	if n.Cmp(bound) > 0 {
		return 0, Overflow
	}
	q, _ := rounded(n, d.scale-4)
	if d.negative {
		q.Neg(q)
	}
	return q.Int64(), 0
}

func ParseDecimal(text string) (DecimalValue, Error) {
	d, n, e := fixed(text, 32)
	if e != 0 {
		return DecimalValue{}, e
	}
	target := d.scale
	if target > 28 {
		target = 28
	}
	for target >= 0 {
		q, _ := rounded(n, d.scale-target)
		if q.BitLen() <= 96 {
			if d.negative {
				q.Neg(q)
			}
			return DecimalValue{Coefficient: q, Scale: target}, 0
		}
		target--
	}
	return DecimalValue{}, Overflow
}

func FormatInteger(n int64) string { return strconv.FormatInt(n, 10) }
func FormatBoolean(n int16) string {
	t := ISOTable()
	if n != 0 {
		return t.True
	}
	return t.False
}
func FormatFloat(n float64, single bool) (string, Error) {
	bits := math.Float64bits(n)
	if bits&0x7ff8000000000000 == 0x7ff0000000000000 && bits&0x0007ffffffffffff != 0 {
		return "", Overflow
	}
	if math.IsInf(n, 0) {
		if math.Signbit(n) {
			return "-inf", 0
		}
		return "inf", 0
	}
	if math.IsNaN(n) {
		if bits == 0xfff8000000000000 {
			return "-nan(ind)", 0
		}
		if math.Signbit(n) {
			return "-nan", 0
		}
		return "nan", 0
	}
	t := ISOTable()
	digits := t.DoubleDigits
	if single {
		if math.Abs(n) > math.MaxFloat32 {
			return "", Overflow
		}
		n = float64(float32(n))
		digits = t.SingleDigits
	}
	return formatSignificant(n, digits), 0
}

// formatSignificant rounds to `digits` significant digits with exact decimal
// ties away from zero, as OleAut32 does. It uses fixed notation unless the
// value reaches 10^digits or needs more than `digits` fractional digits.
func formatSignificant(n float64, digits int) string {
	sign := ""
	if math.Signbit(n) {
		sign = "-"
		n = -n
	}
	if n == 0 {
		return sign + "0"
	}
	// 800 fractional digits hold every binary64 value exactly.
	exact := strconv.FormatFloat(n, 'e', 800, 64)
	mark := strings.IndexByte(exact, 'e')
	order, _ := strconv.Atoi(exact[mark+1:])
	all := exact[:1] + exact[2:mark]
	text := []byte(all[:digits])
	if all[digits] >= '5' {
		i := digits - 1
		for i >= 0 && text[i] == '9' {
			text[i] = '0'
			i--
		}
		if i >= 0 {
			text[i]++
		} else {
			text = append([]byte{'1'}, text[:digits-1]...)
			order++
		}
	}
	kept := strings.TrimRight(string(text), "0")
	places := len(kept) - 1 - order
	if order >= digits || places > digits {
		mantissa := kept[:1]
		if len(kept) > 1 {
			mantissa += "." + kept[1:]
		}
		exponent := "+"
		if order < 0 {
			exponent = "-"
			order = -order
		}
		return sign + mantissa + "E" + exponent + fmt.Sprintf("%02d", order)
	}
	if order < 0 {
		return sign + "0." + strings.Repeat("0", -order-1) + kept
	}
	if len(kept) <= order+1 {
		return sign + kept + strings.Repeat("0", order+1-len(kept))
	}
	return sign + kept[:order+1] + "." + kept[order+1:]
}
func FormatFixed(d DecimalValue) string {
	negative := d.Coefficient.Sign() < 0
	text := new(big.Int).Abs(d.Coefficient).String()
	if d.Scale > 0 {
		if len(text) <= d.Scale {
			text = strings.Repeat("0", d.Scale-len(text)+1) + text
		}
		point := len(text) - d.Scale
		text = text[:point] + "." + text[point:]
		text = strings.TrimRight(strings.TrimRight(text, "0"), ".")
	}
	if negative {
		text = "-" + text
	}
	return text
}

func asciiEqual(a, b string) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range len(a) {
		x, y := a[i], b[i]
		if x >= 'A' && x <= 'Z' {
			x += 'a' - 'A'
		}
		if y >= 'A' && y <= 'Z' {
			y += 'a' - 'A'
		}
		if x != y {
			return false
		}
	}
	return true
}
