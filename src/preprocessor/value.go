package preprocessor

import (
	"fmt"
	"math"
	"math/big"
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
)

// ValueKind retains the Variant subtype, including Empty (the zero value).
type ValueKind = ast.ConditionalValueKind

const (
	Empty    = ast.ConditionalEmpty
	Boolean  = ast.ConditionalBoolean
	Integer  = ast.ConditionalInteger
	Long     = ast.ConditionalLong
	LongLong = ast.ConditionalLongLong
	Single   = ast.ConditionalSingle
	Double   = ast.ConditionalDouble
	String   = ast.ConditionalString
	Null     = ast.ConditionalNull
	Byte     = ast.ConditionalByte
	Currency = ast.ConditionalCurrency
	Date     = ast.ConditionalDate
	Nothing  = ast.ConditionalNothing
)

// Value is an immutable scalar. Integers remain exact through 64 bits.
type Value struct {
	kind    ValueKind
	i       int64
	f       float64
	s       string
	variant bool // A binding/Variant expression, distinct from a typed literal.
}

func BooleanValue(v bool) Value {
	if v {
		return Value{kind: Boolean, i: -1}
	}
	return Value{kind: Boolean}
}
func IntegerValue(v int16) Value  { return Value{kind: Integer, i: int64(v)} }
func LongValue(v int32) Value     { return Value{kind: Long, i: int64(v)} }
func LongLongValue(v int64) Value { return Value{kind: LongLong, i: v} }
func SingleValue(v float32) Value { return Value{kind: Single, f: float64(v)} }
func DoubleValue(v float64) Value { return Value{kind: Double, f: v} }
func StringValue(v string) Value  { return Value{kind: String, s: v} }
func NullValue() Value            { return Value{kind: Null} }
func ByteValue(v uint8) Value     { return Value{kind: Byte, i: int64(v)} }

// CurrencyValue takes the exact signed 64-bit value scaled by 10,000.
func CurrencyValue(scaled int64) Value { return Value{kind: Currency, i: scaled} }
func DateValue(serial float64) Value   { return Value{kind: Date, f: serial} }
func NothingValue() Value              { return Value{kind: Nothing} }
func (v Value) Kind() ValueKind        { return v.kind }
func (v Value) IsVariant() bool        { return v.variant || v.kind == Empty || v.kind == Null }
func (v Value) Int64() (int64, bool) {
	return v.i, v.isIntegral()
}
func (v Value) isIntegral() bool { return v.kind >= Boolean && v.kind <= LongLong || v.kind == Byte }
func (v Value) Float64() (float64, bool) {
	if v.isIntegral() {
		return float64(v.i), true
	}
	if v.kind == Currency {
		return float64(v.i) / 10000, true
	}
	return v.f, v.kind == Single || v.kind == Double || v.kind == Date
}
func (v Value) Text() (string, bool) { return v.s, v.kind == String }
func (v Value) valid() bool {
	return v.kind <= Nothing && (v.kind != Single && v.kind != Double && v.kind != Date || !math.IsInf(v.f, 0) && !math.IsNaN(v.f)) && (v.kind != Date || v.f > -657435 && v.f < 2958466)
}
func (v Value) String() string {
	switch v.kind {
	case Empty:
		return "Empty"
	case Null:
		return "Null"
	case Nothing:
		return "Nothing"
	case Currency:
		return strings.TrimRight(strings.TrimRight(big.NewRat(v.i, 10000).FloatString(4), "0"), ".")
	case Date:
		return dateTime(v.f).Format("#2006-01-02 15:04:05#")
	case Boolean:
		if v.i != 0 {
			return "True"
		}
		return "False"
	case String:
		return v.s
	case Integer, Long, LongLong, Byte:
		return strconv.FormatInt(v.i, 10)
	case Single:
		return strconv.FormatFloat(v.f, 'g', -1, 32)
	default:
		return strconv.FormatFloat(v.f, 'g', -1, 64)
	}
}

type evaluationError struct {
	code    DiagnosticCode
	message string
}

func (e *evaluationError) Error() string { return e.message }
func evalError(code DiagnosticCode, format string, args ...any) error {
	return &evaluationError{code, fmt.Sprintf(format, args...)}
}

func (v Value) number(locales ...*localeRules) (Value, error) {
	switch v.kind {
	case Empty:
		return IntegerValue(0), nil
	case String:
		l := localeOrDefault(locales)
		f, code := l.table.ParseDouble(v.s)
		return DoubleValue(f), l.conversionError(code, "Double")
	case Null:
		return Value{}, evalError(DiagnosticTypeMismatch, "Null cannot be coerced to a number")
	case Nothing:
		return Value{}, evalError(DiagnosticTypeMismatch, "Nothing has no default numeric value")
	default:
		return v, nil
	}
}

func (v Value) truth(locales ...*localeRules) (bool, error) {
	if v.kind == String {
		l := localeOrDefault(locales)
		b, code := l.table.ParseBoolean(v.s)
		return b != 0, l.conversionError(code, "Boolean")
	}
	n, err := v.number(locales...)
	if err != nil {
		return false, err
	}
	f, _ := n.Float64()
	return f != 0, nil
}

func integral(kind ValueKind, n int64) (Value, error) {
	if kind == Boolean {
		kind = Integer
	}
	if kind == Byte && (n < 0 || n > 255) || kind == Integer && (n < math.MinInt16 || n > math.MaxInt16) || kind == Long && (n < math.MinInt32 || n > math.MaxInt32) {
		return Value{}, evalError(DiagnosticOverflow, "Integer overflow")
	}
	return Value{kind: kind, i: n}, nil
}

func floating(kind ValueKind, f float64) (Value, error) {
	if kind == Single {
		f = float64(float32(f))
	}
	if math.IsInf(f, 0) || math.IsNaN(f) {
		return Value{}, evalError(DiagnosticOverflow, "Floating-point overflow or invalid arithmetic")
	}
	if kind == Date && (f <= -657435 || f >= 2958466) {
		return Value{}, evalError(DiagnosticOverflow, "Date value outside years 100 through 9999")
	}
	return Value{kind: kind, f: f}, nil
}

func roundedInteger(v Value, locales ...*localeRules) (Value, error) {
	if v.kind == String {
		return integerConvert(Long, v, localeOrDefault(locales))
	}
	v, err := v.number(locales...)
	if err != nil {
		return Value{}, err
	}
	if v.isIntegral() {
		return v, nil
	}
	f, _ := v.Float64()
	f = math.RoundToEven(f)
	if f < math.MinInt32 || f > math.MaxInt32 {
		return Value{}, evalError(DiagnosticOverflow, "Long coercion overflow")
	}
	return LongValue(int32(f)), nil
}
