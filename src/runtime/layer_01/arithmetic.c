#include "scalar_internal.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <limits.h>
#include <float.h>
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif

/* Variant arithmetic: +, - and * ----------------------------------------
   Follows VBA as measured in Excel x64: for each operator a matrix of every
   operand pair, and for + also overflow probes. Each "UNSURE:" marks
   behaviour the measurements do not cover. */

enum { ARITH_ADD, ARITH_SUBTRACT, ARITH_MULTIPLY };

static inline struct ExpectedVbaVariant expected(VbaVariant v) {
    return (struct ExpectedVbaVariant) { .value = v };
}

static inline struct ExpectedVbaVariant failed(int32_t err_code) {
    return (struct ExpectedVbaVariant) { .err_code = err_code };
}

static int either_is(VbaVariant a, VbaVariant b, uint16_t vt) {
    return a.vt == vt || b.vt == vt;
}

/* Error, object, array and record values are not arithmetic operands. */
static int arith_operand(uint16_t vt) {
    switch (vt) {
    case V_EMPTY: case V_NULL: case V_BOOL: case V_UI1: case V_I2:
    case V_I4: case V_I8: case V_R4: case V_R8: case V_CY: case V_DATE:
    case V_DECIMAL: case V_BSTR:
        return 1;
    default:
        return 0;
    }
}

/* The error for operands outside arith_operand: an opaque operand's own
   (458 for the non-VBA integer types), otherwise 13. */
static int32_t operand_error(uint16_t a, uint16_t b) {
    return vbvrt_opaque_tag(a) ?
        vbvrt_opaque_error(a)
    : vbvrt_opaque_tag(b) ?
        vbvrt_opaque_error(b)
    :
        13;
}

/* Numeric operands returned unchanged by + Empty and - Empty. */
static int unchanged_by_empty(uint16_t vt) {
    switch (vt) {
    case V_UI1: case V_I2: case V_I4: case V_I8: case V_R4: case V_R8:
    case V_CY: case V_DATE: case V_DECIMAL:
        return 1;
    default:
        return 0;
    }
}

/* Converters to each result type. Every operand tag is handled, so a
   converter never depends on the branch that calls it.
   A String starting with '&' is an integer in radix form, handled by
   integer_from_variant. Other Strings use the runtime's portable numeric
   text profile (ASCII digits, '.', an optional exponent, outer whitespace).
   The locale is forwarded to layer 00; locale-specific parsing will replace
   that profile separately. */

static int radix_text(const uint16_t *text) {
    return vbvrt_numeric_is_radix(text, vbvrt_bstr_len(text));
}

/* Empty, Boolean, Byte, Integer, Long, LongLong and radix Strings. Any
   nonzero Boolean is True, -1. Other tags and Strings return 13. */
static struct ExpectedInt64 integer_from_variant(VbaVariant v) {
    switch (v.vt) {
    case V_EMPTY:
        return (struct ExpectedInt64) { .value = 0 };
    case V_BOOL:
        return (struct ExpectedInt64) { .value = v.value.boolean ? -1 : 0 };
    case V_UI1:
        return (struct ExpectedInt64) { .value = v.value.byte };
    case V_I2:
        return (struct ExpectedInt64) { .value = v.value.i2 };
    case V_I4:
        return (struct ExpectedInt64) { .value = v.value.i4 };
    case V_I8:
        return (struct ExpectedInt64) { .value = v.value.i8 };
    case V_BSTR:
        return vbvrt_numeric_radix(v.value.pointer, vbvrt_bstr_len(v.value.pointer));
    default:
        return (struct ExpectedInt64) { .err_code = 13 };
    }
}

static struct ExpectedDouble double_from_variant(VbaVariant v, const VbaLocale *locale) {
    switch (v.vt) {
    case V_R4:
        return (struct ExpectedDouble) { .value = v.value.r4 };
    case V_R8: case V_DATE:
        return (struct ExpectedDouble) { .value = v.value.r8 };
    case V_CY:
        return (struct ExpectedDouble) {
            .value = vbv_currency_to_double(v.value.i8)
        };
    case V_DECIMAL:
        return vbvrt_decimal_to_double(&v.decimal);
    case V_BSTR: {
        if (radix_text(v.value.pointer)) break;
        double n = 0;
        int32_t error = vbvrt_parse_double(
            &n,
            v.value.pointer,
            vbvrt_bstr_len(v.value.pointer),
            locale
        );
        if (error) return (struct ExpectedDouble) { .err_code = error };
        return (struct ExpectedDouble) { .value = n };
    }
    default:
        break;
    }
    struct ExpectedInt64 n = integer_from_variant(v);
    if (n.err_code) return (struct ExpectedDouble) { .err_code = n.err_code };
    return (struct ExpectedDouble) { .value = (double)n.value };
}

/* The raw Currency integer, scaled by 10000. Floating values round to
   nearest, ties to even; values outside the Currency range return 6. */
static struct ExpectedInt64 currency_from_variant(
    VbaVariant v, int compatible, const VbaLocale *locale
) {
    if (v.vt == V_I8) {
        return compatible ?
            vbvrt_longlong_to_currency_oleaut32(v.value.i8)
        :
            vbvrt_longlong_to_currency(v.value.i8);
    }
    switch (v.vt) {
    case V_CY:
        return (struct ExpectedInt64) { .value = v.value.i8 };
    case V_R4: case V_R8: case V_DATE: {
        double n = v.vt == V_R4 ? v.value.r4 : v.value.r8;
        if (!(n >= -922337203685477.5 && n <= 922337203685477.5)) {
            return (struct ExpectedInt64) { .err_code = 6 };
        }
        return (struct ExpectedInt64) {
            .value = vbv_double_to_currency_unchecked(n)
        };
    }
    case V_DECIMAL:
        return vbvrt_decimal_to_currency(&v.decimal);
    case V_BSTR: {
        if (radix_text(v.value.pointer)) break;
        int64_t n = 0;
        int32_t error = vbv_currency_from_text(
            &n,
            v.value.pointer,
            vbvrt_bstr_len(v.value.pointer),
            locale
        );
        if (error) return (struct ExpectedInt64) { .err_code = error };
        return (struct ExpectedInt64) { .value = n };
    }
    default:
        break;
    }
    struct ExpectedInt64 n = integer_from_variant(v);
    if (n.err_code) return n;
    if (n.value > INT64_MAX / 10000 || n.value < INT64_MIN / 10000) {
        return (struct ExpectedInt64) { .err_code = 6 };
    }
    return (struct ExpectedInt64) { .value = n.value * 10000 };
}

static ExpectedVbaDecimal decimal_from_variant(VbaVariant v, const VbaLocale *locale) {
    switch (v.vt) {
    case V_CY:
        return (ExpectedVbaDecimal) {
            .decimal = vbvrt_decimal_from_currency(v.value.i8)
        };
    case V_R4:
        return vbvrt_decimal_from_single(v.value.r4);
    case V_R8: case V_DATE:
        return vbvrt_decimal_from_double(v.value.r8);
    case V_DECIMAL:
        /* reserved holds the Variant tag, which would read as error 14. */
        v.decimal.reserved = 0;
        return (ExpectedVbaDecimal) { .decimal = v.decimal };
    case V_BSTR:
        if (radix_text(v.value.pointer)) break;
        return vbvrt_decimal_from_text(
            v.value.pointer,
            vbvrt_bstr_len(v.value.pointer),
            locale
        );
    default:
        break;
    }
    struct ExpectedInt64 n = integer_from_variant(v);
    if (n.err_code) return (ExpectedVbaDecimal) { .err_code = n.err_code };
    return (ExpectedVbaDecimal) { .decimal = vbvrt_decimal_from_int64(n.value) };
}

/* One helper per result type: convert both operands, apply the operation
   with a range check, box the result. */

static double double_op(int op, double x, double y) {
    return op == ARITH_ADD ?
        x + y
    : op == ARITH_SUBTRACT ?
        x - y
    :
        x * y;
}

/* Allocate one independent result for both + and &. Strings with an odd number of
   bytes join without a gap. */
static struct ExpectedVbaVariant concat_text(const uint16_t *x, const uint16_t *y) {
    uint32_t nx = vbvrt_bstr_bytes(x);
    uint32_t ny = vbvrt_bstr_bytes(y);
    if ((uint64_t)nx + ny > UINT32_MAX - 1) return failed(14);
    uint16_t *s = vbvrt_bstr_alloc_bytes(NULL, nx + ny);
    if (!s) return failed(14);
    if (nx) memcpy(s, x, nx);
    if (ny) memcpy((unsigned char *)s + nx, y, ny);
    return expected((VbaVariant) { .vt = V_BSTR, .value.pointer = s });
}

/* + only: String with String or Empty. Empty contributes no characters. */
static struct ExpectedVbaVariant add_strings(VbaVariant a, VbaVariant b) {
    return concat_text(
        a.vt == V_BSTR ? a.value.pointer : NULL,
        b.vt == V_BSTR ? b.value.pointer : NULL
    );
}

/* Unlike + and *, these operators also interpret Automation's other integer
   scalars. Their admission remains specific to these operators. */
static int operator_operand(uint16_t vt) {
    return arith_operand(vt) || vt == V_I1 || vt == V_UI2 ||
        vt == V_UI4 || vt == V_UI8 || vt == V_INT || vt == V_UINT;
}

/* Preserve unsigned magnitudes for text and Double conversion. Integer
   division has its own signed, wrapping conversion below. */
static VbaVariant operator_number(VbaVariant v) {
    switch (v.vt) {
    case V_I1:
        return box_long((int8_t)v.value.byte);
    case V_UI2:
        return box_long((uint16_t)v.value.i2);
    case V_UI4: case V_UINT:
        return box_longlong((uint32_t)v.value.i4);
    case V_INT:
        return box_long(v.value.i4);
    case V_UI8:
        return box_decimal((VbaDecimal) { .lo = (uint64_t)v.value.i8 });
    default:
        return v;
    }
}

/* Operators validate Error operands before calling the explicit CStr
   conversion, which otherwise permits Error text. */
static int32_t operator_text(VbaVariant *out, VbaVariant v, const VbaLocale *locale) {
    if (
        (v.vt == V_R4 && !isfinite(v.value.r4)) ||
        (v.vt == V_R8 && !isfinite(v.value.r8))
    ) return 6;
    v = operator_number(v);
    VbaString text = {0};
    int32_t error = scalar_explicit_default(&text, &v, V_BSTR, locale);
    if (error) return error;
    *out = (VbaVariant) { .vt = V_BSTR, .value.pointer = text.data };
    return 0;
}

static struct ExpectedVbaVariant concat_values(
    VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    if (!operator_operand(a.vt) || !operator_operand(b.vt)) return failed(13);
    if (a.vt == V_NULL && b.vt == V_NULL) {
        return expected((VbaVariant) { .vt = V_NULL });
    }
    VbaVariant x = {0}, y = {0};
    int32_t error = 0;
    if (a.vt != V_NULL) error = operator_text(&x, a, locale);
    if (error) return failed(error);
    if (b.vt != V_NULL) error = operator_text(&y, b, locale);
    if (error) {
        scalar_clear(&x);
        return failed(error);
    }
    struct ExpectedVbaVariant result = concat_text(x.value.pointer, y.value.pointer);
    scalar_clear(&y);
    scalar_clear(&x);
    return result;
}

int32_t vbv_variant_concat(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = concat_values(*a, *b, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

static struct ExpectedVbaVariant power_values(
    VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    if (!operator_operand(a.vt) || !operator_operand(b.vt)) return failed(13);
    struct ExpectedDouble x = a.vt == V_NULL ?
        (struct ExpectedDouble) {0}
    :
        double_from_variant(operator_number(a), locale);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedDouble y = b.vt == V_NULL ?
        (struct ExpectedDouble) {0}
    :
        double_from_variant(operator_number(b), locale);
    if (y.err_code) return failed(y.err_code);
    if (!isfinite(x.value) || !isfinite(y.value)) return failed(6);
    if (either_is(a, b, V_NULL)) {
        return expected((VbaVariant) { .vt = V_NULL });
    }
    double n = 0;
    int32_t error = vbv_power(&n, x.value, y.value);
    if (error) return failed(error);
    return expected(box_double(n));
}

int32_t vbv_variant_power(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = power_values(*a, *b, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

static struct ExpectedVbaVariant like_values(
    VbaVariant a, VbaVariant b, VbaSearchMode mode, const VbaLocale *locale
) {
    if (!operator_operand(a.vt) || !operator_operand(b.vt)) return failed(13);
    if (either_is(a, b, V_NULL)) {
        return expected((VbaVariant) { .vt = V_NULL });
    }
    VbaVariant text = {0}, pattern = {0};
    int32_t error = operator_text(&text, a, locale);
    if (error) return failed(error);
    error = operator_text(&pattern, b, locale);
    if (error) {
        scalar_clear(&text);
        return failed(error);
    }
    int matched = 0;
    error = vbvrt_like_pattern(
        text.value.pointer, vbvrt_bstr_len(text.value.pointer),
        pattern.value.pointer, vbvrt_bstr_len(pattern.value.pointer),
        mode, &matched
    );
    scalar_clear(&pattern);
    scalar_clear(&text);
    if (error) return failed(error);
    return expected(box_boolean(matched ? -1 : 0));
}

int32_t vbv_variant_like(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = like_values(*a, *b, VBA_SEARCH_BINARY, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_like_text(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    VbaSearchMode mode;
    int32_t error = vbvrt_search_mode(&mode, 1, locale);
    if (error) return error;
    struct ExpectedVbaVariant result = like_values(*a, *b, mode, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

static struct ExpectedVbaVariant arith_decimal(
    int op, VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    ExpectedVbaDecimal x = decimal_from_variant(a, locale);
    if (x.err_code) return failed(x.err_code);
    ExpectedVbaDecimal y = decimal_from_variant(b, locale);
    if (y.err_code) return failed(y.err_code);
    ExpectedVbaDecimal s = op == ARITH_ADD ?
        vbvrt_decimal_add(&x.decimal, &y.decimal)
    : op == ARITH_SUBTRACT ?
        vbvrt_decimal_sub(&x.decimal, &y.decimal)
    :
        vbvrt_decimal_mul(&x.decimal, &y.decimal);
    return s.err_code ?
        failed(s.err_code)
    :
        expected(box_decimal(s.decimal));
}

/* + and - with one Date. The result is computed as Double; outside the Date
   range it stays a Double. A String partner is parsed as a number, not as a
   date: Date + "1/2/2000" fails with 13. */
static struct ExpectedVbaVariant arith_date(
    int op, VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    struct ExpectedDouble x = double_from_variant(a, locale);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedDouble y = double_from_variant(b, locale);
    if (y.err_code) return failed(y.err_code);
    double n = double_op(op, x.value, y.value);
    if (!isfinite(n)) return failed(6);
    return vbvrt_date_valid(n) ?
        expected(box_date(n))
    :
        expected(box_double(n));
}

/* Products are exact before one ties-to-even rounding to scale four. */
static struct ExpectedInt64 currency_op(int op, int64_t x, int64_t y) {
    if (op == ARITH_ADD) return vbvrt_currency_add(x, y);
    if (op == ARITH_SUBTRACT) return vbvrt_currency_subtract(x, y);
    struct OptionalI64 p = vbv_currency_multiply(x, y);
    return p.has_value ?
        (struct ExpectedInt64) { .value = p.value }
    :
        (struct ExpectedInt64) { .err_code = 6 };
}

/* Currency does not promote; overflow raises 6. */
static struct ExpectedVbaVariant arith_currency(
    int op, VbaVariant a, VbaVariant b, int compatible, const VbaLocale *locale
) {
    struct ExpectedInt64 x = currency_from_variant(a, compatible, locale);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedInt64 y = currency_from_variant(b, compatible, locale);
    if (y.err_code) return failed(y.err_code);
    struct ExpectedInt64 s = currency_op(op, x.value, y.value);
    return s.err_code ?
        failed(s.err_code)
    :
        expected(box_currency(s.value));
}

static struct ExpectedVbaVariant arith_double(
    int op, VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    struct ExpectedDouble x = double_from_variant(a, locale);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedDouble y = double_from_variant(b, locale);
    if (y.err_code) return failed(y.err_code);
    double n = double_op(op, x.value, y.value);
    if (!isfinite(n)) return failed(6);
    return expected(box_double(n));
}

/* Partners are Single, Integer, Byte, Boolean or Empty, all exact in Single.
   Their sum, difference and product are therefore rounded only once, to
   Double exactly and then to Single. A result outside the Single range
   becomes a Double. The range is checked before rounding: FLT_MAX + 1E+31
   gives a Double, although it would round to FLT_MAX. */
static struct ExpectedVbaVariant arith_single(
    int op, VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    struct ExpectedDouble x = double_from_variant(a, locale);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedDouble y = double_from_variant(b, locale);
    if (y.err_code) return failed(y.err_code);
    double n = double_op(op, x.value, y.value);
    if (!isfinite(n)) return failed(6);
    return fabs(n) > FLT_MAX ?
        expected(box_double(n))
    :
        expected(box_single((float)n));
}

/* On overflow *n holds the result wrapped to 64 bits. */
static int int64_op_overflows(int op, int64_t x, int64_t y, int64_t *n) {
    return op == ARITH_ADD ?
        __builtin_add_overflow(x, y, n)
    : op == ARITH_SUBTRACT ?
        __builtin_sub_overflow(x, y, n)
    :
        __builtin_mul_overflow(x, y, n);
}

/* + and - detect int64 overflow exactly and then give the Double result:
   2^63 - 1 + 1 and 0 - -2^63 are Double 2^63. * instead range-checks its
   product in Double, +-2^63 included, so a product that rounds to exactly
   +-2^63 gives the wrapped LongLong: 2^62 * 2, 2^32 * 2^31 and -2^63 * -1
   are LongLong -2^63, and (2^62 + 1) * 2 is LongLong -2^63 + 2. Beyond
   that, 3037000500 * 3037000500 is a Double.
   UNSURE: the Double is computed from operands rounded to Double; VBA may
   round the exact result once instead. 2^63 - 1 + 1025 tells: 2^63 + 2048
   here, 2^63 when rounded once. */
static struct ExpectedVbaVariant arith_longlong(
    int op,
    VbaVariant a,
    VbaVariant b
) {
    struct ExpectedInt64 x = integer_from_variant(a);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedInt64 y = integer_from_variant(b);
    if (y.err_code) return failed(y.err_code);

    int64_t n;
    int overflow = int64_op_overflows(op, x.value, y.value, &n);
    double d = double_op(op, (double)x.value, (double)y.value);
    if (op == ARITH_MULTIPLY) {
        return d >= -0x1p63 && d <= 0x1p63 ?
            expected(box_longlong(n))
        :
            expected(box_double(d));
    }
    return overflow ?
        expected(box_double(d))
    :
        expected(box_longlong(n));
}

/* Long, Integer, Byte, Boolean and Empty. Boolean ranks as Integer. Empty
   counts as 0 and takes its partner's type; two Empties give Integer. Byte
   stays Byte only with Byte or Empty. Overflow, including a negative Byte,
   promotes Byte to Integer, Integer to Long and Long to Double; the int64
   result itself cannot overflow. */
static struct ExpectedVbaVariant arith_integral(
    int op,
    VbaVariant a,
    VbaVariant b
) {
    struct ExpectedInt64 x = integer_from_variant(a);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedInt64 y = integer_from_variant(b);
    if (y.err_code) return failed(y.err_code);
    int64_t n = op == ARITH_ADD ?
        x.value + y.value
    : op == ARITH_SUBTRACT ?
        x.value - y.value
    :
        x.value * y.value;

    int byte = either_is(a, b, V_UI1) &&
        (a.vt == V_UI1 || a.vt == V_EMPTY) &&
        (b.vt == V_UI1 || b.vt == V_EMPTY);
    if (byte && n >= 0 && n <= UINT8_MAX) {
        return expected(box_byte((uint8_t)n));
    }
    if (!either_is(a, b, V_I4) && n >= INT16_MIN && n <= INT16_MAX) {
        return expected(box_integer((int16_t)n));
    }
    if (n >= INT32_MIN && n <= INT32_MAX) {
        return expected(box_long((int32_t)n));
    }
    return expected(box_double((double)n));
}

/* The ranks below Currency, shared by +, - and *: Double and numeric String,
   Single (Double with a Long or LongLong partner), LongLong, then Long,
   Integer and Byte. */
static struct ExpectedVbaVariant arith_low_ranks(
    int op, VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    if (either_is(a, b, V_R8) || either_is(a, b, V_BSTR)) {
        return arith_double(op, a, b, locale);
    }
    if (either_is(a, b, V_R4)) {
        return either_is(a, b, V_I4) || either_is(a, b, V_I8) ?
            arith_double(op, a, b, locale)
        :
            arith_single(op, a, b, locale);
    }
    if (either_is(a, b, V_I8)) return arith_longlong(op, a, b);
    return arith_integral(op, a, b);
}

/* Order of precision for +: Byte, Integer (and Boolean), Long, LongLong,
   Single, Double, Currency, Decimal. Exceptions: Single with Long or LongLong
   gives Double, and Date with any type except Decimal gives Date. A numeric
   String counts as Double. */
static struct ExpectedVbaVariant add_values(
    VbaVariant a, VbaVariant b, int compatible, const VbaLocale *locale
) {
    /* An Error operand fails with 13 even when the other operand is Null. */
    if (!arith_operand(a.vt) || !arith_operand(b.vt)) return failed(operand_error(a.vt, b.vt));
    if (either_is(a, b, V_NULL)) {
        return expected((VbaVariant) { .vt = V_NULL });
    }
    if (a.vt == V_EMPTY && b.vt == V_EMPTY) {
        return expected(box_integer(0));
    }
    /* Empty with Boolean gives Integer, unlike the other numeric types. */
    if (a.vt == V_EMPTY && unchanged_by_empty(b.vt)) return expected(b);
    if (b.vt == V_EMPTY && unchanged_by_empty(a.vt)) return expected(a);
    if (
        (a.vt == V_BSTR || a.vt == V_EMPTY) &&
        (b.vt == V_BSTR || b.vt == V_EMPTY)
    ) {
        return add_strings(a, b);
    }
    /* Decimal ranks above Date, and Date above Currency. */
    if (either_is(a, b, V_DECIMAL)) return arith_decimal(ARITH_ADD, a, b, locale);
    if (either_is(a, b, V_DATE)) return arith_date(ARITH_ADD, a, b, locale);
    if (either_is(a, b, V_CY)) return arith_currency(ARITH_ADD, a, b, compatible, locale);
    return arith_low_ranks(ARITH_ADD, a, b, locale);
}

/* -, * and / with a Null operand. Unlike +, they parse a String partner
   first: Null - "a" and Null / "a" fail with 13, while Null + "a" is Null. A
   numeric String outside the Double range fails too: Null - "1E+400"
   raises 6. */
static struct ExpectedVbaVariant null_after_numeric_text(
    VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    VbaVariant text = a.vt == V_BSTR ? a : b;
    if (text.vt == V_BSTR) {
        struct ExpectedDouble n = double_from_variant(text, locale);
        if (n.err_code) return failed(n.err_code);
    }
    return expected((VbaVariant) { .vt = V_NULL });
}

/* The order of precision of +, without concatenation: Strings are always
   parsed as numbers, so "2" - Empty gives Double. Empty counts as 0: X -
   Empty is X unchanged, while Empty - X takes X's type, with a negative
   Byte promoted to Integer. Two Dates give Double. Overflow promotes as for
   +, and a Date result outside the Date range becomes a Double. */
static struct ExpectedVbaVariant subtract_values(
    VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    if (!arith_operand(a.vt) || !arith_operand(b.vt)) return failed(operand_error(a.vt, b.vt));
    if (either_is(a, b, V_NULL)) return null_after_numeric_text(a, b, locale);
    if (b.vt == V_EMPTY && unchanged_by_empty(a.vt)) return expected(a);
    if (either_is(a, b, V_DECIMAL)) {
        return arith_decimal(ARITH_SUBTRACT, a, b, locale);
    }
    if (a.vt == V_DATE && b.vt == V_DATE) {
        return arith_double(ARITH_SUBTRACT, a, b, locale);
    }
    if (either_is(a, b, V_DATE)) return arith_date(ARITH_SUBTRACT, a, b, locale);
    if (either_is(a, b, V_CY)) return arith_currency(ARITH_SUBTRACT, a, b, 0, locale);
    return arith_low_ranks(ARITH_SUBTRACT, a, b, locale);
}

/* The order of precision for * differs from +: Byte, Integer (and Boolean),
   Long, LongLong, Single, Currency, Double, Decimal. Date counts as Double,
   so Date * 2 gives Double, and Currency * Single gives Double too. Empty
   counts as 0 and takes its partner's type. Overflow promotes as for +,
   except for LongLong (see arith_longlong). Currency products round ties
   to even: 0.0001 * 0.5 is 0 and 0.0003 * 0.5 is 0.0002. */
static struct ExpectedVbaVariant multiply_values(
    VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    if (!arith_operand(a.vt) || !arith_operand(b.vt)) return failed(operand_error(a.vt, b.vt));
    if (either_is(a, b, V_NULL)) return null_after_numeric_text(a, b, locale);
    if (either_is(a, b, V_DECIMAL)) {
        return arith_decimal(ARITH_MULTIPLY, a, b, locale);
    }
    if (
        either_is(a, b, V_R8) ||
        either_is(a, b, V_BSTR) ||
        either_is(a, b, V_DATE)
    ) {
        return arith_double(ARITH_MULTIPLY, a, b, locale);
    }
    if (either_is(a, b, V_CY)) {
        return either_is(a, b, V_R4) ?
            arith_double(ARITH_MULTIPLY, a, b, locale)
        :
            arith_currency(ARITH_MULTIPLY, a, b, 0, locale);
    }
    return arith_low_ranks(ARITH_MULTIPLY, a, b, locale);
}

/* Division: the quotient type rarely follows the operands. */

/* A zero divisor raises 11, but 0 / 0 overflows and raises 6. A zero
   Single, Double, String or Date divided by Empty raises 11 nevertheless,
   while a zero Integer, Boolean, Currency or Empty raises 6. */
static int32_t division_by_zero(int zero_dividend, VbaVariant a, VbaVariant b) {
    int floating = a.vt == V_R4 ||
        a.vt == V_R8 ||
        a.vt == V_BSTR ||
        a.vt == V_DATE;
    return !zero_dividend || (b.vt == V_EMPTY && floating) ? 11 : 6;
}

/* Operands of a Single quotient: Single, Integer, Byte, Boolean and Empty,
   all exact in Single. Their Double quotient rounds once more to Single
   without double-rounding error. */
static int single_quotient_operand(uint16_t vt) {
    switch (vt) {
    case V_R4: case V_I2: case V_UI1: case V_BOOL: case V_EMPTY:
        return 1;
    default:
        return 0;
    }
}

/* Double, or Single when single is set. A Single quotient outside the
   Single range becomes a Double, checked before rounding as for +. */
static struct ExpectedVbaVariant divide_floating(
    VbaVariant a, VbaVariant b, int single, const VbaLocale *locale
) {
    struct ExpectedDouble x = double_from_variant(a, locale);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedDouble y = double_from_variant(b, locale);
    if (y.err_code) return failed(y.err_code);
    if (y.value == 0) return failed(division_by_zero(x.value == 0, a, b));
    double n = x.value / y.value;
    if (!isfinite(n)) return failed(6);
    return single && fabs(n) <= FLT_MAX ?
        expected(box_single((float)n))
    :
        expected(box_double(n));
}

/* Unlike the other types, every zero Decimal divisor raises 11, even for
   0 / 0 and 0 / Empty; vbvrt_decimal_div does so already. */
static struct ExpectedVbaVariant divide_decimal(
    VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    ExpectedVbaDecimal x = decimal_from_variant(a, locale);
    if (x.err_code) return failed(x.err_code);
    ExpectedVbaDecimal y = decimal_from_variant(b, locale);
    if (y.err_code) return failed(y.err_code);
    ExpectedVbaDecimal q = vbvrt_decimal_div(&x.decimal, &y.decimal);
    return q.err_code ?
        failed(q.err_code)
    :
        expected(box_decimal(q.decimal));
}

/* / gives Double, with two exceptions: Decimal with any type, Currency
   included, gives Decimal, and a Single with Single, Integer, Byte, Boolean
   or Empty gives Single. Integer / Integer and Byte / Byte give Double,
   although the documentation names Single for them. */
static struct ExpectedVbaVariant divide_values(
    VbaVariant a, VbaVariant b, const VbaLocale *locale
) {
    if (!arith_operand(a.vt) || !arith_operand(b.vt)) return failed(operand_error(a.vt, b.vt));
    if (either_is(a, b, V_NULL)) return null_after_numeric_text(a, b, locale);
    if (either_is(a, b, V_DECIMAL)) return divide_decimal(a, b, locale);
    int single = either_is(a, b, V_R4) &&
        single_quotient_operand(a.vt) &&
        single_quotient_operand(b.vt);
    return divide_floating(a, b, single, locale);
}

/* Entry points for generated code --------------------------------------- */

int32_t vbv_variant_add(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = add_values(*a, *b, 0, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_add_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = add_values(*a, *b, 1, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_subtract(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = subtract_values(*a, *b, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_multiply(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = multiply_values(*a, *b, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_divide(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = divide_values(*a, *b, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

/* Preserve integral low bits and round fixed-point values exactly. */
static struct ExpectedInt64 rounded_integer_from_variant(
    VbaVariant v, int compatible, const VbaLocale *locale
) {
    if (v.vt == V_CY) {
        int64_t n = compatible ?
            vbvrt_currency_to_longlong_oleaut32(v.value.i8)
        :
            vbv_currency_to_longlong(v.value.i8);
        return (struct ExpectedInt64) { .value = n };
    }
    if (
        v.vt == V_DECIMAL ||
        (v.vt == V_BSTR && !radix_text(v.value.pointer))
    ) {
        ExpectedVbaDecimal n = decimal_from_variant(v, locale);
        if (n.err_code) return (struct ExpectedInt64) { .err_code = n.err_code };
        return vbvrt_decimal_to_longlong(&n.decimal);
    }
    if (v.vt == V_R4 || v.vt == V_R8 || v.vt == V_DATE) {
        double n = v.vt == V_R4 ? v.value.r4 : v.value.r8;
        if (!isfinite(n)) return (struct ExpectedInt64) { .err_code = 6 };
        n = vbvrt_round_to_even(n);
        if (n < -0x1p63 || n >= 0x1p63) {
            return (struct ExpectedInt64) { .err_code = 6 };
        }
        return (struct ExpectedInt64) { .value = (int64_t)n };
    }
    return integer_from_variant(v);
}

/* Division uses Long unless an operand is LongLong. The unsigned 32-bit
   Automation types wrap as Long, but retain their magnitude as LongLong. */
static struct ExpectedInt64 division_integer(
    VbaVariant v, int wide, int compatible, const VbaLocale *locale
) {
    switch (v.vt) {
    case V_NULL:
        return (struct ExpectedInt64) {0};
    case V_I1:
        return (struct ExpectedInt64) { .value = (int8_t)v.value.byte };
    case V_UI2:
        return (struct ExpectedInt64) { .value = (uint16_t)v.value.i2 };
    case V_UI4: case V_UINT:
        return (struct ExpectedInt64) {
            .value = wide ? (int64_t)(uint32_t)v.value.i4 : v.value.i4
        };
    case V_UI8:
        if (!wide && (uint64_t)v.value.i8 > INT32_MAX) {
            return (struct ExpectedInt64) { .err_code = 6 };
        }
        return (struct ExpectedInt64) { .value = v.value.i8 };
    case V_INT:
        return (struct ExpectedInt64) { .value = v.value.i4 };
    default:
        break;
    }
    /* Excel rejects floating -2^63, although Decimal -2^63 converts. */
    if (
        wide &&
        ((v.vt == V_R4 && v.value.r4 <= -0x1p63) ||
         (v.vt == V_R8 && v.value.r8 <= -0x1p63))
    ) return (struct ExpectedInt64) { .err_code = 6 };
    struct ExpectedInt64 n = rounded_integer_from_variant(v, wide && compatible, locale);
    if (n.err_code) return n;
    if (!wide && (n.value < INT32_MIN || n.value > INT32_MAX)) {
        return (struct ExpectedInt64) { .err_code = 6 };
    }
    return n;
}

static int small_division_operand(uint16_t vt) {
    return vt == V_EMPTY || vt == V_BOOL || vt == V_UI1 || vt == V_I2;
}

static struct ExpectedVbaVariant integral_division_values(
    VbaVariant a, VbaVariant b, int modulo, int compatible, const VbaLocale *locale
) {
    if (!operator_operand(a.vt) || !operator_operand(b.vt)) return failed(13);
    int wide = either_is(a, b, V_I8);
    if (wide && either_is(a, b, V_INT)) return failed(13);
    struct ExpectedInt64 x = division_integer(a, wide, compatible, locale);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedInt64 y = division_integer(b, wide, compatible, locale);
    if (y.err_code) return failed(y.err_code);
    if (either_is(a, b, V_NULL)) {
        return expected((VbaVariant) { .vt = V_NULL });
    }
    if (!y.value) return failed(11);

    int64_t n;
    if (x.value == INT64_MIN && y.value == -1) {
        if (!modulo) return failed(6);
        n = 0;
    } else {
        n = modulo ? x.value % y.value : x.value / y.value;
    }
    if (wide) return expected(box_longlong(n));
    if (n < INT32_MIN || n > INT32_MAX) return failed(6);
    if (a.vt == V_UI1 && b.vt == V_UI1) return expected(box_byte((uint8_t)n));
    if (
        small_division_operand(a.vt) && small_division_operand(b.vt) &&
        n >= INT16_MIN && n <= INT16_MAX
    ) return expected(box_integer((int16_t)n));
    return expected(box_long((int32_t)n));
}

static struct ExpectedVbaVariant integer_divide_values(
    VbaVariant a, VbaVariant b, int compatible, const VbaLocale *locale
) {
    return integral_division_values(a, b, 0, compatible, locale);
}

static struct ExpectedVbaVariant modulo_values(
    VbaVariant a, VbaVariant b, int compatible, const VbaLocale *locale
) {
    return integral_division_values(a, b, 1, compatible, locale);
}

int32_t vbv_variant_integer_divide(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = integer_divide_values(*a, *b, 0, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_integer_divide_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = integer_divide_values(*a, *b, 1, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_modulo(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = modulo_values(*a, *b, 0, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_modulo_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = modulo_values(*a, *b, 1, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

static int small_bitwise_operand(uint16_t vt) {
    return vt == V_EMPTY || vt == V_NULL || vt == V_BOOL ||
        vt == V_UI1 || vt == V_I2;
}

static struct ExpectedVbaVariant bitwise_and_values(
    VbaVariant a, VbaVariant b, int compatible, const VbaLocale *locale
) {
    if (!arith_operand(a.vt) || !arith_operand(b.vt)) return failed(operand_error(a.vt, b.vt));
    if (a.vt == V_BOOL && b.vt == V_BOOL) {
        return expected(box_boolean(a.value.boolean & b.value.boolean));
    }
    if (a.vt == V_UI1 && b.vt == V_UI1) {
        return expected(box_byte(a.value.byte & b.value.byte));
    }

    int wide = a.vt == V_I8 || b.vt == V_I8;
    struct ExpectedInt64 x = a.vt == V_NULL ?
        (struct ExpectedInt64) {0}
    :
        rounded_integer_from_variant(a, wide && compatible, locale);
    if (x.err_code) return failed(x.err_code);
    if (!wide && (x.value < INT32_MIN || x.value > INT32_MAX)) return failed(6);
    struct ExpectedInt64 y = b.vt == V_NULL ?
        (struct ExpectedInt64) {0}
    :
        rounded_integer_from_variant(b, wide && compatible, locale);
    if (y.err_code) return failed(y.err_code);
    if (!wide && (y.value < INT32_MIN || y.value > INT32_MAX)) return failed(6);

    if (a.vt == V_NULL || b.vt == V_NULL) {
        if (
            (a.vt == V_NULL && b.vt == V_NULL) ||
            x.value != 0 || y.value != 0
        ) return expected((VbaVariant) { .vt = V_NULL });
        if (a.vt == V_BOOL || b.vt == V_BOOL) return expected(box_boolean(0));
        if (a.vt == V_UI1 || b.vt == V_UI1) return expected(box_byte(0));
    }

    int64_t n = x.value & y.value;
    if (wide) return expected(box_longlong(n));
    if (small_bitwise_operand(a.vt) && small_bitwise_operand(b.vt)) {
        return expected(box_integer((int16_t)n));
    }
    return expected(box_long((int32_t)n));
}

int32_t vbv_variant_bitwise_and(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = bitwise_and_values(*a, *b, 0, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_bitwise_and_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = bitwise_and_values(*a, *b, 1, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

/* Binary logical operators: Excel x64 probes from 2026-12-08.
   The caller supplies scalar values, resolving ByRef and default members
   beforehand, as for bitwise And. Inputs remain borrowed; only a successful
   result is published. The compatibility entries reproduce the measured
   Currency/LongLong quirks; ordinary entries use correct conversions. */

/* All binary logical operators use the same checked integral conversion.
   Null contributes no bits here; each operator decides its meaning below. */
static struct ExpectedInt64 bitwise_integer_from_variant(
    VbaVariant v, int wide, int compatible, const VbaLocale *locale
) {
    if (v.vt == V_NULL) return (struct ExpectedInt64) {0};
    struct ExpectedInt64 n = rounded_integer_from_variant(v, wide && compatible, locale);
    if (n.err_code) return n;
    if (!wide && (n.value < INT32_MIN || n.value > INT32_MAX)) {
        return (struct ExpectedInt64) { .err_code = 6 };
    }
    return n;
}

/* Call only after applying the operator's Null rules. Boolean and Byte
   keep their subtype together and when the other operand was Null. */
static struct ExpectedVbaVariant bitwise_result(
    VbaVariant a, VbaVariant b, int64_t n, int wide
) {
    if (
        (a.vt == V_BOOL && (b.vt == V_BOOL || b.vt == V_NULL)) ||
        (a.vt == V_NULL && b.vt == V_BOOL)
    ) return expected(box_boolean((int16_t)n));
    if (
        (a.vt == V_UI1 && (b.vt == V_UI1 || b.vt == V_NULL)) ||
        (a.vt == V_NULL && b.vt == V_UI1)
    ) return expected(box_byte((uint8_t)n));
    if (wide) return expected(box_longlong(n));
    if (small_bitwise_operand(a.vt) && small_bitwise_operand(b.vt)) {
        return expected(box_integer((int16_t)n));
    }
    return expected(box_long((int32_t)n));
}

static struct ExpectedVbaVariant bitwise_or_values(
    VbaVariant a, VbaVariant b, int compatible, const VbaLocale *locale
) {
    if (!arith_operand(a.vt) || !arith_operand(b.vt)) return failed(operand_error(a.vt, b.vt));
    int wide = a.vt == V_I8 || b.vt == V_I8;
    struct ExpectedInt64 x = bitwise_integer_from_variant(a, wide, compatible, locale);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedInt64 y = bitwise_integer_from_variant(b, wide, compatible, locale);
    if (y.err_code) return failed(y.err_code);

    /* A nonzero operand decides Or, including a partial bit pattern. */
    if ((a.vt == V_NULL || b.vt == V_NULL) && !x.value && !y.value) {
        return expected((VbaVariant) { .vt = V_NULL });
    }
    return bitwise_result(a, b, x.value | y.value, wide);
}

static struct ExpectedVbaVariant bitwise_xor_values(
    VbaVariant a, VbaVariant b, int compatible, const VbaLocale *locale
) {
    if (!arith_operand(a.vt) || !arith_operand(b.vt)) return failed(operand_error(a.vt, b.vt));
    int wide = a.vt == V_I8 || b.vt == V_I8;
    struct ExpectedInt64 x = bitwise_integer_from_variant(a, wide, compatible, locale);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedInt64 y = bitwise_integer_from_variant(b, wide, compatible, locale);
    if (y.err_code) return failed(y.err_code);

    if (a.vt == V_NULL || b.vt == V_NULL) {
        return expected((VbaVariant) { .vt = V_NULL });
    }
    return bitwise_result(a, b, x.value ^ y.value, wide);
}

static struct ExpectedVbaVariant bitwise_eqv_values(
    VbaVariant a, VbaVariant b, int compatible, const VbaLocale *locale
) {
    if (!arith_operand(a.vt) || !arith_operand(b.vt)) return failed(operand_error(a.vt, b.vt));
    int wide = a.vt == V_I8 || b.vt == V_I8;
    struct ExpectedInt64 x = bitwise_integer_from_variant(a, wide, compatible, locale);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedInt64 y = bitwise_integer_from_variant(b, wide, compatible, locale);
    if (y.err_code) return failed(y.err_code);

    if (a.vt == V_NULL || b.vt == V_NULL) {
        return expected((VbaVariant) { .vt = V_NULL });
    }
    return bitwise_result(a, b, ~(x.value ^ y.value), wide);
}

static struct ExpectedVbaVariant bitwise_imp_values(
    VbaVariant a, VbaVariant b, int compatible, const VbaLocale *locale
) {
    if (!arith_operand(a.vt) || !arith_operand(b.vt)) return failed(operand_error(a.vt, b.vt));
    int wide = a.vt == V_I8 || b.vt == V_I8;
    /* Excel rounds the left Currency through Long in this order only.
       The right operand and final result remain LongLong. */
    int left_wide = wide;
    if (compatible && a.vt == V_CY && b.vt == V_I8) left_wide = 0;
    struct ExpectedInt64 x = bitwise_integer_from_variant(a, left_wide, compatible, locale);
    if (x.err_code) return failed(x.err_code);
    struct ExpectedInt64 y = bitwise_integer_from_variant(b, wide, compatible, locale);
    if (y.err_code) return failed(y.err_code);

    if (a.vt == V_NULL) {
        if (!y.value) return expected((VbaVariant) { .vt = V_NULL });
        return bitwise_result(a, b, y.value, wide);
    }
    if (b.vt == V_NULL) {
        /* For Byte, complement only the eight bits in the result. */
        int64_t all = a.vt == V_UI1 ? UINT8_MAX : -1;
        if (x.value == all) return expected((VbaVariant) { .vt = V_NULL });
        return bitwise_result(a, b, ~x.value, wide);
    }
    return bitwise_result(a, b, ~x.value | y.value, wide);
}

int32_t vbv_variant_bitwise_or(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = bitwise_or_values(*a, *b, 0, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_bitwise_or_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = bitwise_or_values(*a, *b, 1, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_bitwise_xor(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = bitwise_xor_values(*a, *b, 0, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_bitwise_xor_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = bitwise_xor_values(*a, *b, 1, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_bitwise_eqv(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = bitwise_eqv_values(*a, *b, 0, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_bitwise_eqv_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = bitwise_eqv_values(*a, *b, 1, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_bitwise_imp(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = bitwise_imp_values(*a, *b, 0, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_bitwise_imp_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = bitwise_imp_values(*a, *b, 1, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

/* Unary operators use the same scalar snapshot contract as the binary entries.
   The generic unary API retains its ByRef and default-member resolution. */
static struct ExpectedVbaVariant bitwise_not_values(
    VbaVariant v, const VbaLocale *locale
) {
    if (!arith_operand(v.vt)) return failed(13);
    if (v.vt == V_NULL) return expected((VbaVariant) { .vt = V_NULL });

    struct ExpectedInt64 n = bitwise_integer_from_variant(v, v.vt == V_I8, 0, locale);
    if (n.err_code) return failed(n.err_code);
    int64_t bits = ~n.value;
    switch (v.vt) {
    case V_BOOL:
        return expected(box_boolean((int16_t)bits));
    case V_UI1:
        return expected(box_byte((uint8_t)bits));
    case V_EMPTY: case V_I2:
        return expected(box_integer((int16_t)bits));
    case V_I8:
        return expected(box_longlong(bits));
    default:
        return expected(box_long((int32_t)bits));
    }
}

/* Excel x64 promotes integral minima. Floating negation flips the sign bit,
   including zero; Decimal negation preserves its coefficient and scale. */
static struct ExpectedVbaVariant negate_values(VbaVariant v, const VbaLocale *locale) {
    switch (v.vt) {
    case V_EMPTY:
        return expected(box_integer(0));
    case V_NULL:
        return expected((VbaVariant) { .vt = V_NULL });
    case V_BOOL:
        return expected(box_integer(v.value.boolean ? 1 : 0));
    case V_UI1:
        if (!v.value.byte) return expected(box_byte(0));
        return expected(box_integer(-(int16_t)v.value.byte));
    case V_I2:
        if (v.value.i2 == INT16_MIN) return expected(box_long(32768));
        return expected(box_integer(-v.value.i2));
    case V_I4:
        if (v.value.i4 == INT32_MIN) return expected(box_double(0x1p31));
        return expected(box_long(-v.value.i4));
    case V_I8:
        if (v.value.i8 == INT64_MIN) return expected(box_double(0x1p63));
        return expected(box_longlong(-v.value.i8));
    case V_CY:
        if (v.value.i8 == INT64_MIN) return failed(6);
        return expected(box_currency(-v.value.i8));
    case V_R4:
        if (!isfinite(v.value.r4)) return failed(6);
        return expected(box_single(-v.value.r4));
    case V_R8: case V_DATE: case V_BSTR: {
        struct ExpectedDouble n = double_from_variant(v, locale);
        if (n.err_code) return failed(n.err_code);
        if (!isfinite(n.value)) return failed(6);
        double result = -n.value;
        if (v.vt == V_DATE && vbvrt_date_valid(result)) {
            return expected(box_date(result));
        }
        return expected(box_double(result));
    }
    case V_DECIMAL: {
        if (
            v.decimal.scale > 28 ||
            (v.decimal.sign != 0 && v.decimal.sign != 0x80)
        ) return failed(13);
        VbaDecimal n = vbvrt_decimal_negative(&v.decimal);
        return expected(box_decimal(n));
    }
    default:
        return failed(13);
    }
}

int32_t vbv_variant_bitwise_not(
    VbaVariant *out, const VbaVariant *source, const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = bitwise_not_values(*source, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}

int32_t vbv_variant_negate(
    VbaVariant *out, const VbaVariant *source, const VbaLocale *locale
) {
    struct ExpectedVbaVariant result = negate_values(*source, locale);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}
