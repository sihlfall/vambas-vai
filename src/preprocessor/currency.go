package preprocessor

import (
	"math"
	"math/big"
	"strconv"
	"strings"
)

func roundRat(r *big.Rat) *big.Int {
	numerator := new(big.Int).Set(r.Num())
	negative := numerator.Sign() < 0
	numerator.Abs(numerator)
	quotient, remainder := new(big.Int), new(big.Int)
	quotient.QuoRem(numerator, r.Denom(), remainder)
	cmp := remainder.Lsh(remainder, 1).Cmp(r.Denom())
	if cmp > 0 || cmp == 0 && quotient.Bit(0) != 0 {
		quotient.Add(quotient, big.NewInt(1))
	}
	if negative {
		quotient.Neg(quotient)
	}
	return quotient
}

func numericRat(v Value) (*big.Rat, error) {
	if v.isIntegral() {
		return new(big.Rat).SetInt64(v.i), nil
	}
	switch v.kind {
	case Empty:
		return new(big.Rat), nil
	case Currency:
		return big.NewRat(v.i, 10000), nil
	case Single, Double, Date:
		r := new(big.Rat).SetFloat64(v.f)
		if r != nil {
			return r, nil
		}
	}
	return nil, evalError(DiagnosticTypeMismatch, "Value cannot be converted to a number")
}

func currencyFromRat(r *big.Rat) (Value, error) {
	scaled := roundRat(new(big.Rat).Mul(r, big.NewRat(10000, 1)))
	if !scaled.IsInt64() {
		return Value{}, evalError(DiagnosticOverflow, "Currency overflow")
	}
	return CurrencyValue(scaled.Int64()), nil
}

func currencyConvert(v Value, l *localeRules) (Value, error) {
	if v.kind == String {
		scaled, code := l.table.ParseCurrency(v.s)
		return CurrencyValue(scaled), l.conversionError(code, "Currency")
	}
	if v.kind == Currency {
		return v, nil
	}
	if v.kind == Single || v.kind == Double || v.kind == Date {
		// Match binary floating-point scaling before banker's rounding.
		scaled := new(big.Rat).SetFloat64(v.f * 10000)
		if scaled == nil {
			return Value{}, evalError(DiagnosticOverflow, "Currency overflow")
		}
		n := roundRat(scaled)
		if !n.IsInt64() {
			return Value{}, evalError(DiagnosticOverflow, "Currency overflow")
		}
		return CurrencyValue(n.Int64()), nil
	}
	r, err := numericRat(v)
	if err != nil {
		return Value{}, err
	}
	return currencyFromRat(r)
}

func integerConvert(kind ValueKind, v Value, l *localeRules) (Value, error) {
	if v.kind == String {
		var bits int
		switch kind {
		case Byte:
			bits = 8
		case Integer:
			bits = 16
		case Long:
			bits = 32
		case LongLong:
			bits = 64
		}
		n, code := l.table.ParseInteger(v.s, bits, kind == Byte)
		if code != 0 {
			return Value{}, l.conversionError(code, "Integer")
		}
		return integral(kind, n)
	}
	r, err := numericRat(v)
	if err != nil {
		return Value{}, err
	}
	n := roundRat(r)
	if !n.IsInt64() {
		return Value{}, evalError(DiagnosticOverflow, "Integer conversion overflow")
	}
	return integral(kind, n.Int64())
}

func decimalRat(text string) (*big.Rat, error) {
	if len(text) > 4096 {
		return nil, evalError(DiagnosticOverflow, "Currency literal is too large")
	}
	if err := checkDecimalExponent(text); err != nil {
		return nil, err
	}
	// ParseFloat bounds exponents before exact decimal parsing allocates powers.
	f, err := strconv.ParseFloat(text, 64)
	if err != nil || math.IsInf(f, 0) || math.IsNaN(f) {
		return nil, evalError(DiagnosticOverflow, "Invalid or overflowing Currency literal")
	}
	r, ok := new(big.Rat).SetString(text)
	if !ok {
		return nil, evalError(DiagnosticTypeMismatch, "Invalid Currency literal")
	}
	return r, nil
}

func checkDecimalExponent(text string) error {
	if i := strings.IndexAny(text, "eE"); i >= 0 {
		exponent, err := strconv.Atoi(text[i+1:])
		if err != nil || exponent < -4096 || exponent > 4096 {
			return evalError(DiagnosticOverflow, "Decimal exponent exceeds the evaluation precision limit")
		}
	}
	return nil
}
