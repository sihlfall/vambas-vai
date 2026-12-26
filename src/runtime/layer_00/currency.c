#include "currency.h"
#include <stdbool.h>
#include <string.h>

/* Supply the external definitions for the header's C11 inline functions. */
extern inline struct ExpectedInt64 vbvrt_currency_add(int64_t a, int64_t b);
extern inline struct ExpectedInt64 vbvrt_currency_subtract(int64_t a, int64_t b);

/* Binary exponent of the nonzero rational magnitude/10000. */
static int currency_exponent(uint64_t magnitude) {
    int exponent = 50 - __builtin_clzll(magnitude);
    if (exponent > 0) {
        if (magnitude < (UINT64_C(10000) << exponent)) exponent--;
    } else {
        if ((magnitude << -exponent) < 10000) exponent--;
    }
    return exponent;
}

static uint64_t round_quotient(
    uint64_t quotient, uint64_t remainder, uint64_t half
) {
    return quotient + (remainder > half || (remainder == half && (quotient & 1)));
}

double vbv_currency_to_double(int64_t value) {
    if (!value) return 0;
    uint64_t magnitude = value < 0 ? UINT64_C(0) - (uint64_t)value : (uint64_t)value;
    int exponent = currency_exponent(magnitude);
    int shift = 52 - exponent;

    /* The scaled numerator needs up to 67 bits. Divide before shifting its
       last four bits, carrying the remainder, so every intermediate fits. */
    int left = shift > 4 ? shift - 4 : 0;
    int last = shift > 4 ? 4 : shift;
    uint64_t numerator = magnitude << left;
    uint64_t tail = (numerator % 10000) << last;
    uint64_t quotient = ((numerator / 10000) << last) + tail / 10000;
    uint64_t rounded = round_quotient(quotient, tail % 10000, 5000);
    uint64_t bits = ((uint64_t)(exponent + 1022) << 52) + rounded;
    if (value < 0) bits |= UINT64_C(1) << 63;
    double result;
    memcpy(&result, &bits, sizeof(result));
    return result;
}

float vbv_currency_to_single(int64_t value) {
    if (!value) return 0;
    uint64_t magnitude = value < 0 ? UINT64_C(0) - (uint64_t)value : (uint64_t)value;
    int exponent = currency_exponent(magnitude);
    int shift = 23 - exponent;
    uint64_t numerator = magnitude << (shift > 0 ? shift : 0);
    uint64_t denominator = UINT64_C(10000) << (shift > 0 ? 0 : -shift);
    uint64_t rounded = round_quotient(
        numerator / denominator, numerator % denominator, denominator / 2
    );
    /* Adding the significand also handles carry into the next exponent. */
    uint32_t bits = ((uint32_t)(exponent + 126) << 23) + (uint32_t)rounded;
    if (value < 0) bits |= UINT32_C(1) << 31;
    float result;
    memcpy(&result, &bits, sizeof(result));
    return result;
}

int64_t vbv_double_to_currency_unchecked(double value) {
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    int exponent = (int)((bits >> 52) & 2047);
    uint64_t fraction = bits & UINT64_C(0xfffffffffffff);
    if (exponent) fraction |= UINT64_C(1) << 52;
    /* 10000 = 625 * 2^4. Multiplication by 625 fits in unsigned i64. */
    uint64_t product = fraction * 625;
    int shift = exponent ? exponent - 1071 : -1070;
    uint64_t magnitude;
    if (shift >= 0) {
        magnitude = product << shift;
    } else if (shift <= -64) {
        magnitude = 0;
    } else {
        uint64_t unit = UINT64_C(1) << -shift;
        magnitude = round_quotient(product >> -shift, product & (unit - 1), unit / 2);
    }
    if (bits >> 63) magnitude = UINT64_C(0) - magnitude;
    int64_t result;
    memcpy(&result, &magnitude, sizeof(result));
    return result;
}

int64_t vbv_currency_to_longlong(int64_t value) {
    int64_t n = value / 10000;
    int64_t r = value % 10000;
    if (r < 0) r = -r;
    if (r > 5000 || (r == 5000 && n % 2 != 0)) {
        n += value < 0 ? -1 : 1;
    }
    return n;
}

struct ExpectedInt64 vbvrt_currency_round(int64_t value, int digits) {
    if (digits < 0 || digits > 28) return (struct ExpectedInt64) { .err_code = 5 };
    if (digits >= 4) return (struct ExpectedInt64) { .value = value };
    static const uint64_t powers[] = {10000, 1000, 100, 10};
    uint64_t factor = powers[digits];
    uint64_t magnitude = value < 0 ? UINT64_C(0) - (uint64_t)value : (uint64_t)value;
    uint64_t rounded = round_quotient(magnitude / factor, magnitude % factor, factor / 2);
    uint64_t limit = (uint64_t)INT64_MAX + (value < 0);
    if (rounded > limit / factor) return (struct ExpectedInt64) { .err_code = 6 };
    uint64_t bits = rounded * factor;
    if (value < 0) bits = UINT64_C(0) - bits;
    int64_t result;
    memcpy(&result, &bits, sizeof(result));
    return (struct ExpectedInt64) { .value = result };
}

struct ExpectedInt64 vbvrt_longlong_to_currency(int64_t value) {
    if (value < INT64_MIN / 10000 || value > INT64_MAX / 10000) {
        return (struct ExpectedInt64) { .err_code = VBA_ERR_CODE_OVERFLOW };
    }
    return (struct ExpectedInt64) { .value = value * 10000 };
}

int64_t vbv_longlong_to_currency_unchecked(int64_t value) {
    uint64_t bits = (uint64_t)value * UINT64_C(10000);
    int64_t result;
    memcpy(&result, &bits, sizeof(result));
    return result;
}

int64_t vbvrt_currency_to_longlong_oleaut32(int64_t value) {
    /* Only high word zero uses the ordinary rounding rule. */
    if (value >= 0 && value < (INT64_C(1) << 32)) {
        return vbv_currency_to_longlong(value);
    }
    int64_t n = value / 10000;
    if (value >= 0) return n + 1;
    /* High word 0x80000000 has two exceptional negative remainders. */
    if (
        value < INT64_MIN + (INT64_C(1) << 32) &&
        value % 10000 >= -1
    ) return n;
    return n - 1;
}

struct ExpectedInt64 vbvrt_longlong_to_currency_oleaut32(int64_t value) {
    if (value <= INT64_MIN / 10000 || value >= INT64_MAX / 10000) {
        return (struct ExpectedInt64) { .err_code = VBA_ERR_CODE_OVERFLOW };
    }
    return (struct ExpectedInt64) { .value = value * 10000 };
}

#ifdef __SIZEOF_INT128__
static struct OptionalI64 mul_fixed_wide(int64_t a, int64_t b) {
    __int128 p = (__int128)a * b;
    /* MS-VBAL 5.6.9.3 checks the exact result's range before Let-coercion. */
    if (p < (__int128)INT64_MIN * 10000 || p > (__int128)INT64_MAX * 10000) {
        return (struct OptionalI64) { .has_value = 0, .value = 0 };
    }
    __int128 q = p / 10000;
    int r = (int)(p - q * 10000);
    if (r < 0) r = -r;

    if (r > 5000 || (r == 5000 && q % 2 != 0)) {
        q += p < 0 ? -1 : 1;
    }

    return (struct OptionalI64) { .has_value = 1, .value = (int64_t)q };
}
#else
/* Targets without int128 use only unsigned 64-bit partial products. */
static uint64_t mag(int64_t x) {
    return x < 0 ? -(uint64_t)x : (uint64_t)x;
}

static struct OptionalI64 mul_fixed_narrow(int64_t a, int64_t b) {
    const uint64_t scale = 10000;
    const uint64_t mask = (UINT64_C(1) << 25) - 1;
    bool neg = (a < 0) != (b < 0);
    uint64_t limit = (uint64_t)INT64_MAX + neg;
    uint64_t x = mag(a);
    uint64_t y = mag(b);

    if (x < y) {
        uint64_t tmp = x;
        x = y;
        y = tmp;
    }

    /* If even the smaller magnitude is this large, the result can't fit. */
    if (y >= (UINT64_C(1) << 39))
        return (struct OptionalI64) { .has_value = 0, .value = 0 };

    /* Multiply in two 25-bit pieces so each partial product fits. */
    uint64_t hi = x / scale;
    uint64_t upper = (hi >> 25) * y;
    if (upper > (limit >> 25))
        return (struct OptionalI64) { .has_value = 0, .value = 0 };

    uint64_t base = upper << 25;
    uint64_t lower = (hi & mask) * y;
    if (lower > limit - base)
        return (struct OptionalI64) { .has_value = 0, .value = 0 };

    uint64_t tail = (x % scale) * y;
    uint64_t q = base + lower + tail / scale;
    uint64_t r = tail % scale;
    if (q > limit || (q == limit && r)) {
        return (struct OptionalI64) { .has_value = 0, .value = 0 };
    }

    /* Round to nearest, with ties to even. */
    q += r > scale / 2 || (r == scale / 2 && (q & 1));

    return (q > limit) ?
        (struct OptionalI64) { .has_value = 0, .value = 0 }
    : (neg && q == limit) ?
        (struct OptionalI64) { .has_value = 1, .value = INT64_MIN }
    : neg ?
        (struct OptionalI64) { .has_value = 1, .value = -(int64_t)q }
    :
        (struct OptionalI64) { .has_value = 1, .value = (int64_t)q };
}
#endif

struct OptionalI64 vbv_currency_multiply(int64_t a, int64_t b) {
#ifdef __SIZEOF_INT128__
    return mul_fixed_wide(a, b);
#else
    return mul_fixed_narrow(a, b);
#endif
}
