#include "parse_double.h"
#include "numeric_text.h"

#include <assert.h>
#include <float.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Integer-only parsing and rounding, followed by a binary64 bit copy.
 *
 * Models the observed VBA decimal path: truncate the absolute value to 20
 * significant decimal digits, then round directly to binary64, nearest with
 * ties to even. The output is the encoding as an integer, not a byte array.
 *
 * Syntax: dot decimal, optional sign and E/e/D/d exponent, outer whitespace
 * and whitespace after the leading sign. Locale punctuation, currency, radix
 * prefixes, Variant coercion, and VBA type suffixes are outside this parser.
 * Strip the VBA '#' suffix before passing a source literal to this parser.
 */

_Static_assert(sizeof(double) == sizeof(uint64_t) && FLT_RADIX == 2 &&
               DBL_MANT_DIG == 53 && DBL_MIN_EXP == -1021 && DBL_MAX_EXP == 1024,
               "decimal parsing requires a binary64 double");

typedef enum vba_decimal_status {
    VBA_TEXT_DECIMAL_OK = 0,
    VBA_TEXT_DECIMAL_INVALID,
    VBA_TEXT_DECIMAL_OVERFLOW,
    VBA_TEXT_DECIMAL_UNDERFLOW_TO_ZERO
} vba_decimal_status;

typedef struct vba_decimal_result {
    vba_decimal_status status;
    uint64_t bits;
} vba_decimal_result;

enum { vba_dec_priv_exponent_limit = 4096, vba_dec_priv_limbs = 160 };

typedef struct vba_dec_priv_decimal {
    unsigned char digits[1024];
    int count;
    int order;
    int negative;
} vba_dec_priv_decimal;

typedef struct vba_dec_priv_uint {
    uint32_t word[vba_dec_priv_limbs];
    int used;
} vba_dec_priv_uint;

static inline int dec_priv_is_digit(uint16_t c) {
    return c >= '0' && c <= '9';
}

/* Conversions also admit NBSP and narrow NBSP; the file/Val grammar stays ASCII. */
static inline int dec_priv_is_space(uint16_t c, int conversion) {
    return conversion ?
        vbvrt_conversion_space(c)
    :
        c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

/* Clamp only after taking a possible cancellation into account. */
static inline int dec_priv_sum_exponents(size_t a, int a_negative,
                                             size_t b, int b_negative) {
    const size_t limit = vba_dec_priv_exponent_limit;
    int magnitude;
    if (a_negative == b_negative) {
        if (a >= limit || b >= limit - a)
            return a_negative ? -vba_dec_priv_exponent_limit : vba_dec_priv_exponent_limit;
        magnitude = (int)(a + b);
        return a_negative ? -magnitude : magnitude;
    } else {
        const int a_is_larger = a >= b;
        const size_t distance = a_is_larger ? a - b : b - a;
        magnitude = (int)(distance > limit ? limit : distance);
        return (a_is_larger ? a_negative : b_negative) ? -magnitude : magnitude;
    }
}

static inline int dec_priv_scan(
    const uint16_t *text, size_t length, vba_dec_priv_decimal *out, int keep,
    int conversion, const VbaLocale *locale
) {
    const size_t margin = vba_dec_priv_exponent_limit;
    size_t i = 0, total = 0, whole = 0, first = SIZE_MAX, exponent = 0;
    int point = 0, exponent_negative = 0;

    if (!text || length > SIZE_MAX / sizeof(*text) || length > SIZE_MAX - margin) return 0;
    if (conversion) {
        VbaNumericText value;
        if (vbvrt_numeric_prepare(&value, text, length, locale)) return 0;
        text = value.text;
        length = value.length;
        out->negative = value.negative;
    } else {
        while (length && dec_priv_is_space(*text, 0)) { ++text; --length; }
        while (length && dec_priv_is_space(text[length - 1], 0)) --length;
        if (length && (*text == '+' || *text == '-')) {
            out->negative = *text == '-';
            ++text;
            --length;
            while (length && dec_priv_is_space(*text, 0)) { ++text; --length; }
        }
    }

    for (; i < length; ++i) {
        size_t used = 1;
        const uint32_t c = conversion ?
            vbvrt_numeric_token(text + i, length - i, locale, &used) : text[i];
        if (c == VBA_NUMERIC_GROUP) {
            if (!total) return 0;
            i += used - 1;
            continue;
        }
        if (c == '.' && !point) {
            point = 1;
            i += used - 1;
            continue;
        }
        if (!dec_priv_is_digit(c)) break;
        if (!point) ++whole;
        if (first == SIZE_MAX && c != '0') first = total;
        if (first != SIZE_MAX && out->count < keep)
            out->digits[out->count++] = (unsigned char)(c - '0');
        ++total;
    }
    if (!total) return 0;

    if (i < length && (text[i] == 'E' || text[i] == 'e' || text[i] == 'D' || text[i] == 'd')) {
        size_t start;
        const size_t cap = length + margin;
        ++i;
        size_t used = 1;
        uint32_t sign = i < length && conversion ?
            vbvrt_numeric_token(text + i, length - i, locale, &used) :
            i < length ? text[i] : 0;
        if (sign == '+' || sign == '-') {
            exponent_negative = sign == '-';
            i += used;
        }
        start = i;
        /* Above cap, the mantissa cannot bring the order back into range. */
        for (; i < length && dec_priv_is_digit(text[i]); ++i) {
            const size_t digit = (size_t)(text[i] - '0');
            exponent = exponent > (cap - digit) / 10 ? cap : exponent * 10 + digit;
        }
        if (i == start) return 0;
    }
    if (i != length) return 0;
    if (out->count) {
        const size_t first_end = first + 1;
        const int negative = whole < first_end;
        const size_t position = negative ? first_end - whole : whole - first_end;
        out->order = dec_priv_sum_exponents(exponent, exponent_negative, position, negative);
    }
    return 1;
}

/* Within the decimal orders not settled by early range checks, conversion
 * parsing needs fewer than 1200 bits. The universal file/Val parser retains
 * up to 1024 digits; its scaled integers need fewer than 4600 bits. */
static inline void dec_priv_mul10_add(vba_dec_priv_uint *a, uint32_t digit) {
    uint64_t carry = digit;
    int i;
    for (i = 0; i < a->used; ++i) {
        carry += (uint64_t)a->word[i] * 10;
        a->word[i] = (uint32_t)carry;
        carry >>= 32;
    }
    if (carry) {
        assert(a->used < vba_dec_priv_limbs);
        a->word[a->used++] = (uint32_t)carry;
    }
}

static inline int dec_priv_bit_length(const vba_dec_priv_uint *a) {
    int bits;
    uint32_t high;
    if (!a->used) return 0;
    bits = (a->used - 1) * 32;
    for (high = a->word[a->used - 1]; high; high >>= 1) ++bits;
    return bits;
}

static inline vba_dec_priv_uint dec_priv_shift(const vba_dec_priv_uint *a, int bits) {
    vba_dec_priv_uint out = {{0}, 0};
    int i, skip, part;
    assert(bits >= 0);
    if (!a->used) return out;
    skip = bits / 32;
    part = bits % 32;
    assert(a->used + skip <= vba_dec_priv_limbs);
    out.used = a->used + skip;
    for (i = 0; i < a->used; ++i) {
        const int pos = i + skip;
        const uint64_t chunk = (uint64_t)a->word[i] << part;
        out.word[pos] |= (uint32_t)chunk;
        if (chunk >> 32) {
            assert(pos + 1 < vba_dec_priv_limbs);
            out.word[pos + 1] = (uint32_t)(chunk >> 32);
            if (i + 1 == a->used) ++out.used;
        }
    }
    return out;
}

static inline int dec_priv_compare(const vba_dec_priv_uint *a, const vba_dec_priv_uint *b) {
    int i;
    if (a->used != b->used) return a->used < b->used ? -1 : 1;
    for (i = a->used; i > 0;) {
        --i;
        if (a->word[i] != b->word[i]) return a->word[i] < b->word[i] ? -1 : 1;
    }
    return 0;
}

static inline void dec_priv_subtract(vba_dec_priv_uint *a, const vba_dec_priv_uint *b) {
    uint64_t borrow = 0;
    int i;
    assert(dec_priv_compare(a, b) >= 0);
    for (i = 0; i < a->used; ++i) {
        const uint64_t take = (i < b->used ? (uint64_t)b->word[i] : 0) + borrow;
        const uint64_t old = a->word[i];
        a->word[i] = (uint32_t)(old - take);
        borrow = old < take;
    }
    assert(!borrow);
    while (a->used && !a->word[a->used - 1]) --a->used;
}

static inline int dec_priv_binary_order(const vba_dec_priv_uint *n, const vba_dec_priv_uint *d) {
    const int estimate = dec_priv_bit_length(n) - dec_priv_bit_length(d);
    int cmp;
    if (estimate >= 0) {
        const vba_dec_priv_uint scaled = dec_priv_shift(d, estimate);
        cmp = dec_priv_compare(n, &scaled);
    } else {
        const vba_dec_priv_uint scaled = dec_priv_shift(n, -estimate);
        cmp = dec_priv_compare(&scaled, d);
    }
    return cmp < 0 ? estimate - 1 : estimate;
}

static inline uint64_t dec_priv_rounded_quotient(vba_dec_priv_uint n, const vba_dec_priv_uint *d) {
    uint64_t q = 0;
    int bit = dec_priv_bit_length(&n) - dec_priv_bit_length(d);
    assert(bit <= 53);
    for (; bit >= 0; --bit) {
        const vba_dec_priv_uint step = dec_priv_shift(d, bit);
        if (dec_priv_compare(&n, &step) >= 0) {
            dec_priv_subtract(&n, &step);
            q |= UINT64_C(1) << bit;
        }
    }
    {
        const vba_dec_priv_uint twice_remainder = dec_priv_shift(&n, 1);
        const int cmp = dec_priv_compare(&twice_remainder, d);
        if (cmp > 0 || (cmp == 0 && (q & 1))) ++q;
    }
    return q;
}

static inline vba_decimal_result dec_priv_result(vba_decimal_status status, uint64_t bits) {
    vba_decimal_result out;
    out.status = status;
    out.bits = bits;
    return out;
}

/* `length` excludes a terminating NUL. Invalid input returns zero bits.
 * Overflow returns signed infinity bits. Underflow-to-zero returns signed
 * zero; subnormal values that survive rounding already have status OK. */
static inline vba_decimal_result decimal_parse(
    const uint16_t *text, size_t length, int keep, int conversion,
    const VbaLocale *locale
) {
    const uint64_t hidden = UINT64_C(1) << 52;
    const uint64_t infinity = UINT64_C(0x7ff) << 52;
    vba_dec_priv_decimal p = {{0}, 0, 0, 0};
    vba_dec_priv_uint n = {{0}, 0}, d = {{1}, 1};
    uint64_t sign, q;
    int e, exp10, i, shift;

    if (!dec_priv_scan(text, length, &p, keep, conversion, locale)) {
        return dec_priv_result(VBA_TEXT_DECIMAL_INVALID, 0);
    }
    sign = p.negative ? UINT64_C(1) << 63 : 0;
    if (!p.count) return dec_priv_result(VBA_TEXT_DECIMAL_OK, sign);
    if (p.order > 308) return dec_priv_result(VBA_TEXT_DECIMAL_OVERFLOW, sign | infinity);
    if (p.order < -324) return dec_priv_result(VBA_TEXT_DECIMAL_UNDERFLOW_TO_ZERO, sign);

    exp10 = p.order - (p.count - 1);
    for (i = 0; i < p.count; ++i) dec_priv_mul10_add(&n, p.digits[i]);
    for (i = 0; i < exp10; ++i) dec_priv_mul10_add(&n, 0);
    for (i = 0; i > exp10; --i) dec_priv_mul10_add(&d, 0);

    e = dec_priv_binary_order(&n, &d);
    if (e > 1023) return dec_priv_result(VBA_TEXT_DECIMAL_OVERFLOW, sign | infinity);
    if (e < -1022) {
        q = dec_priv_rounded_quotient(dec_priv_shift(&n, 1074), &d);
        /* q == 2^52 encodes the smallest normal without a special case. */
        return dec_priv_result(q ? VBA_TEXT_DECIMAL_OK : VBA_TEXT_DECIMAL_UNDERFLOW_TO_ZERO, sign | q);
    }

    shift = 52 - e;
    if (shift >= 0) {
        q = dec_priv_rounded_quotient(dec_priv_shift(&n, shift), &d);
    } else {
        const vba_dec_priv_uint scaled = dec_priv_shift(&d, -shift);
        q = dec_priv_rounded_quotient(n, &scaled);
    }
    if (q == 2 * hidden) {
        q = hidden;
        if (++e > 1023) return dec_priv_result(VBA_TEXT_DECIMAL_OVERFLOW, sign | infinity);
    }
    assert(q >= hidden && q < 2 * hidden);
    return dec_priv_result(VBA_TEXT_DECIMAL_OK, sign | ((uint64_t)(e + 1023) << 52) | (q - hidden));
}

int32_t vbvrt_parse_double(
    double *out, const uint16_t *buf, size_t len, const VbaLocale *locale
) {
    locale = vbvrt_locale_data(locale);
    if (
        !out || !buf || len > SIZE_MAX / sizeof(*buf) ||
        len > SIZE_MAX - vba_dec_priv_exponent_limit
    ) return 13;
    if (len <= UINT32_MAX && vbvrt_numeric_is_radix(buf, (uint32_t)len)) {
        struct ExpectedInt64 n = vbvrt_numeric_radix(buf, (uint32_t)len);
        if (n.err_code) return n.err_code;
        *out = (double)n.value;
        return 0;
    }
    vba_decimal_result result = decimal_parse(buf, len, 20, 1, locale);
    if (result.status == VBA_TEXT_DECIMAL_INVALID) return 13;
    if (result.status == VBA_TEXT_DECIMAL_OVERFLOW) return 6;
    memcpy(out, &result.bits, sizeof(result.bits));
    return 0;
}

int32_t vbvrt_parse_double_universal(double *out, const uint16_t *buf, size_t len) {
    if (!out || !buf || len > 1024) return 13;
    vba_decimal_result result = decimal_parse(buf, len, 1024, 0, NULL);
    if (result.status == VBA_TEXT_DECIMAL_INVALID) return 13;
    if (result.status == VBA_TEXT_DECIMAL_OVERFLOW) return 6;
    memcpy(out, &result.bits, sizeof(result.bits));
    return 0;
}

int vbvrt_float_text(char *out, double value, int digits) {
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    int negative = (int)(bits >> 63);
    unsigned exponent = (unsigned)((bits >> 52) & 2047);
    uint64_t mantissa = bits & UINT64_C(0x000fffffffffffff);
    assert(exponent != 2047 && digits >= 1 && digits <= 17);
    int used = 0;
    if (negative) out[used++] = '-';
    if (!exponent && !mantissa) {
        out[used++] = '0';
        out[used] = 0;
        return used;
    }
    if (exponent) mantissa |= UINT64_C(1) << 52;
    int power = exponent ? (int)exponent - 1075 : -1074;
    vba_dec_priv_uint n = {{(uint32_t)mantissa, (uint32_t)(mantissa >> 32)}, 2};
    if (!n.word[1]) n.used = 1;
    vba_dec_priv_uint d = {{1}, 1};
    if (power >= 0) {
        n = dec_priv_shift(&n, power);
    } else {
        d = dec_priv_shift(&d, -power);
    }
    int order = 0;
    while (dec_priv_compare(&n, &d) < 0) {
        dec_priv_mul10_add(&n, 0);
        order--;
    }
    for (;;) {
        vba_dec_priv_uint next = d;
        dec_priv_mul10_add(&next, 0);
        if (dec_priv_compare(&n, &next) < 0) break;
        d = next;
        order++;
    }
    char text[18];
    for (int i = 0; i < digits; i++) {
        int digit = 0;
        while (dec_priv_compare(&n, &d) >= 0) {
            dec_priv_subtract(&n, &d);
            digit++;
        }
        text[i] = (char)('0' + digit);
        if (i + 1 < digits) dec_priv_mul10_add(&n, 0);
    }
    /* OleAut32 rounds exact decimal ties away from zero (2026-12-18 capture). */
    vba_dec_priv_uint twice = dec_priv_shift(&n, 1);
    if (dec_priv_compare(&twice, &d) >= 0) {
        int i = digits - 1;
        while (i >= 0 && text[i] == '9') text[i--] = '0';
        if (i >= 0) {
            text[i]++;
        } else {
            text[0] = '1';
            order++;
        }
    }
    int count = digits;
    while (count > 1 && text[count - 1] == '0') count--;
    /* Fixed notation unless the value reaches 10^digits or needs more than
       `digits` fractional digits: CStr(1E-8) is "0.00000001" in VBA and
       CStr(1 / 30) is "3.33333333333333E-02". */
    int places = count - 1 - order;
    if (order >= digits || places > digits) {
        out[used++] = text[0];
        if (count > 1) out[used++] = '.';
        for (int i = 1; i < count; i++) out[used++] = text[i];
        out[used++] = 'E';
        out[used++] = order < 0 ? '-' : '+';
        unsigned magnitude = (unsigned)(order < 0 ? -order : order);
        if (magnitude >= 100) out[used++] = (char)('0' + magnitude / 100);
        out[used++] = (char)('0' + magnitude / 10 % 10);
        out[used++] = (char)('0' + magnitude % 10);
    } else {
        for (int i = 0; i <= order || i < count; i++) {
            if (i == 0 && order < 0) {
                out[used++] = '0';
                out[used++] = '.';
                for (int j = -1; j > order; j--) out[used++] = '0';
            }
            out[used++] = i < count ? text[i] : '0';
            if (i == order && i + 1 < count) out[used++] = '.';
        }
    }
    out[used] = 0;
    return used;
}
