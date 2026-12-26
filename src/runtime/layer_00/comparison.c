#include "comparison.h"
#include "currency.h"
#include "floating.h"
#include "numeric_text.h"
#include "parse_double.h"
#include <math.h>
#include <limits.h>

int vbvrt_comparison_truth(int comparison, int op) {
    switch (op) {
    case 1:
        return comparison == 0;
    case 2:
        return comparison != 0;
    case 3:
        return comparison < 0;
    case 4:
        return comparison <= 0;
    case 5:
        return comparison > 0;
    case 6:
        return comparison >= 0;
    default:
        return 0;
    }
}

int32_t vbv_currency_cmp_double(int64_t value, double other) {
    /* VarCmp's NaN conversion produces Currency MIN. */
    if (isnan(other)) return (value > INT64_MIN);
    if (other > 922337203685477.5) return -1;
    if (other < -922337203685477.5) return 1;
    int64_t n = vbv_double_to_currency_unchecked(other);
    return (value > n) - (value < n);
}

int32_t vbv_currency_cmp_double_exact(int64_t value, double other) {
    if (isnan(other)) return 0;
    if (isinf(other)) return other > 0 ? -1 : 1;
    if ((value < 0) != (other < 0)) return value < 0 ? -1 : 1;
    uint64_t magnitude = value < 0 ? UINT64_C(0) - (uint64_t)value : (uint64_t)value;
    uint64_t bits = vbvrt_double_bits(other) & UINT64_C(0x7fffffffffffffff);
    unsigned exponent = (unsigned)(bits >> 52);
    uint64_t fraction = bits & UINT64_C(0x000fffffffffffff);
    if (exponent) fraction |= UINT64_C(1) << 52;
    uint64_t product = fraction * 625;
    int shift = exponent ? (int)exponent - 1071 : -1070;
    int comparison;
    if (shift >= 0) {
        if (shift >= 64 || product > (UINT64_MAX >> shift)) {
            comparison = -1;
        } else {
            uint64_t n = product << shift;
            comparison = (magnitude > n) - (magnitude < n);
        }
    } else if (shift <= -64) {
        comparison = magnitude ? 1 : product ? -1 : 0;
    } else {
        uint64_t whole = product >> -shift;
        uint64_t remainder = product & ((UINT64_C(1) << -shift) - 1);
        comparison = (magnitude > whole) - (magnitude < whole);
        if (!comparison && remainder) comparison = -1;
    }
    return value < 0 || other < 0 ? -comparison : comparison;
}

int vbvrt_decimal_cmp_double(const VbaDecimal *value, double other) {
    if (isnan(other)) return -1;
    if (other >= 0x1p96) return -1;
    if (other <= -0x1p96) return 1;
    ExpectedVbaDecimal n = vbvrt_decimal_from_double(other);
    /* A finite binary64 below 2^96 fits after the measured conversion. */
    if (n.err_code) return other < 0 ? 1 : -1;
    return (int)vbvrt_decimal_cmp(value, &n.decimal) - VBA_CMP_EQ;
}

static uint32_t text_length(const VbaString *text) {
    uint32_t n = vbvrt_bstr_len(text->data);
    uint32_t i = 0;
    while (i < n && text->data[i]) i++;
    return i;
}

static int text_double(
    double *out, const uint16_t *text, uint32_t n, const VbaLocale *locale
) {
    if (!vbvrt_numeric_is_radix(text, n)) {
        return vbvrt_parse_double(out, text, n, locale);
    }
    struct ExpectedInt64 value = vbvrt_numeric_radix(text, n);
    if (value.err_code) return value.err_code;
    *out = (double)value.value;
    return 0;
}

static int publish(int16_t *out, int comparison, int op) {
    if (op < 1 || op > 6) return 13;
    *out = vbvrt_comparison_truth(comparison, op) ? -1 : 0;
    return 0;
}

int32_t vbv_compare_string_double(
    int16_t *out, const VbaString *text, double value, int32_t op,
    const VbaLocale *locale
) {
    double n;
    int error = text_double(&n, text->data, text_length(text), locale);
    if (error) return error;
    if (isnan(value)) return 6;
    return publish(out, (n > value) - (n < value), op);
}

int32_t vbv_compare_string_currency(
    int16_t *out, const VbaString *text, int64_t value, int32_t op,
    const VbaLocale *locale
) {
    uint32_t length = text_length(text);
    int64_t n;
    int error;
    if (vbvrt_numeric_is_radix(text->data, length)) {
        struct ExpectedInt64 integer = vbvrt_numeric_radix(text->data, length);
        if (integer.err_code) return integer.err_code;
        struct ExpectedInt64 result = vbvrt_longlong_to_currency(integer.value);
        if (result.err_code) return result.err_code;
        n = result.value;
    } else {
        error = vbv_currency_from_text(&n, text->data, length, locale);
        if (error) return error;
    }
    return publish(out, (n > value) - (n < value), op);
}

int32_t vbv_compare_string_boolean(
    int16_t *out, const VbaString *text, int16_t value, int32_t op,
    const VbaLocale *locale
) {
    int16_t n;
    int error = vbvrt_boolean_from_text(&n, text->data, text_length(text), locale);
    if (error) return error;
    return publish(out, (n > value) - (n < value), op);
}

int32_t vbvrt_compare_string_date(
    int16_t *out, int *clock_failed, const VbaString *text, double value,
    int32_t op, const VbaLocale *locale
) {
    uint32_t length = text_length(text);
    double n;
    int error = vbvrt_date_parse_with_clock_error(
        &n, clock_failed, text->data, length, locale
    );
    if (*clock_failed) return error;
    if (error) error = text_double(&n, text->data, length, locale);
    if (error || !vbvrt_date_valid(n)) return 13;
    if (isnan(value)) return 6;
    return publish(out, (n > value) - (n < value), op);
}

int32_t vbv_compare_string_date(
    int16_t *out, const VbaString *text, double value, int32_t op,
    const VbaLocale *locale
) {
    int clock_failed;
    return vbvrt_compare_string_date(out, &clock_failed, text, value, op, locale);
}
