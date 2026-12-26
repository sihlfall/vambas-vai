#include "conversion.h"
#include "numeric_text.h"
#include "parse_double.h"
#include "currency.h"
#include "floating.h"
#include <string.h>
#include <math.h>
#include <float.h>

static int32_t scalar_text(VbaString *out, const char *text) {
    uint32_t n = (uint32_t)strlen(text);
    uint16_t *s = vbvrt_bstr_alloc(NULL, n);
    if (!s) return 14;
    for (uint32_t i = 0; i < n; i++) s[i] = (unsigned char)text[i];
    *out = (VbaString) { .data = s };
    return 0;
}

static uint32_t text_length(const uint16_t *text) {
    uint32_t n = 0;
    while (text[n]) n++;
    return n;
}

/* The numeric workers produce universal ASCII. Publish locale punctuation
   directly into the final owned BSTR, including multi-unit custom tokens. */
static int32_t locale_text(
    VbaString *out, const char *text, const VbaLocale *locale
) {
    const VbaLocale *data = vbvrt_locale_data(locale);
    uint32_t n = 0;
    for (const char *at = text; *at; at++) {
        const uint16_t *token = *at == '.' ? data->decimal_separator :
            *at == '-' ? data->negative_sign : NULL;
        uint32_t count = token ? text_length(token) : 1;
        if (count > UINT32_MAX / 2 - n) return 14;
        n += count;
    }
    uint16_t *result = vbvrt_bstr_alloc(NULL, n);
    if (!result) return 14;
    uint32_t used = 0;
    for (const char *at = text; *at; at++) {
        const uint16_t *token = *at == '.' ? data->decimal_separator :
            *at == '-' ? data->negative_sign : NULL;
        if (token) {
            while (*token) result[used++] = *token++;
        } else {
            result[used++] = (unsigned char)*at;
        }
    }
    *out = (VbaString) { .data = result };
    return 0;
}

static int32_t integer_text(VbaString *out, int64_t value) {
    char text[32];
    char *at = text + sizeof(text);
    *--at = 0;
    uint64_t n = value < 0 ? UINT64_C(0) - (uint64_t)value : (uint64_t)value;
    do {
        *--at = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    if (value < 0) *--at = '-';
    return scalar_text(out, at);
}

int32_t vbv_wide_to_string(
    VbaString *out, int64_t value, const VbaLocale *locale
) {
    (void)vbvrt_locale_data(locale);
    return integer_text(out, value);
}

/* Radix text is read at `radix_bits`, as vbvrt_numeric_radix_width explains. */
static int32_t string_integer(
    int64_t *out, const VbaString *value, int radix_bits,
    uint64_t positive_limit, uint64_t negative_limit,
    const VbaLocale *locale
) {
    NumericDecimal d = {0};
    int32_t error = vbvrt_numeric_parse_width(
        &d, value->data, vbvrt_bstr_len(value->data), radix_bits, locale
    );
    if (error) return error;
    return vbvrt_numeric_integer_from_decimal(out, d, positive_limit, negative_limit);
}

int32_t vbv_string_to_byte(
    uint8_t *out, const VbaString *value, const VbaLocale *locale
) {
    int64_t n = 0;
    int32_t error = string_integer(&n, value, 32, UINT8_MAX, 0, locale);
    if (error) return error;
    *out = (uint8_t)n;
    return 0;
}

int32_t vbv_string_to_integer(
    int16_t *out, const VbaString *value, const VbaLocale *locale
) {
    int64_t n = 0;
    int32_t error = string_integer(
        &n, value, 16, INT16_MAX, UINT64_C(32768), locale
    );
    if (error) return error;
    *out = (int16_t)n;
    return 0;
}

int32_t vbv_string_to_long(
    int32_t *out, const VbaString *value, const VbaLocale *locale
) {
    int64_t n = 0;
    int32_t error = string_integer(
        &n, value, 32, INT32_MAX, UINT64_C(2147483648), locale
    );
    if (error) return error;
    *out = (int32_t)n;
    return 0;
}

int32_t vbv_string_to_longlong(
    int64_t *out, const VbaString *value, const VbaLocale *locale
) {
    int64_t n = 0;
    int32_t error = string_integer(
        &n, value, 64, INT64_MAX, UINT64_C(9223372036854775808), locale
    );
    if (error) return error;
    *out = (int64_t)n;
    return 0;
}

int32_t vbv_string_to_currency(
    int64_t *out, const VbaString *value, const VbaLocale *locale
) {
    return vbv_currency_from_text(
        out, value->data, vbvrt_bstr_len(value->data), locale
    );
}

int32_t vbv_string_to_double(
    double *out, const VbaString *value, const VbaLocale *locale
) {
    return vbvrt_parse_double(
        out, value->data, vbvrt_bstr_len(value->data), locale
    );
}

int32_t vbv_string_to_single(
    float *out, const VbaString *value, const VbaLocale *locale
) {
    double n = 0;
    int32_t error = vbv_string_to_double(&n, value, locale);
    if (error) return error;
    if (fabs(n) > FLT_MAX) return 6;
    *out = (float)n;
    return 0;
}

int32_t vbv_string_to_date(
    double *out, const VbaString *value, const VbaLocale *locale
) {
    double n = 0;
    int clock_failed;
    int32_t error = vbvrt_date_parse_with_clock_error(
        &n, &clock_failed, value->data, vbvrt_bstr_len(value->data), locale
    );
    if (clock_failed) return error;
    /* Every captured failure is 13, out-of-range serials included
       (2026-12-18). UNSURE: an overflowing number such as "1E400" is assumed
       to fail the same way instead of with 6. */
    if (error) {
        error = vbv_string_to_double(&n, value, locale);
        if (error) return 13;
    }
    if (!vbvrt_date_valid(n)) return 13;
    *out = n;
    return 0;
}

static int boolean_word(const uint16_t *text, uint32_t length, const uint16_t *word) {
    uint32_t i = 0;
    for (; i < length && word[i]; i++) {
        uint16_t a = text[i], b = word[i];
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return i == length && !word[i];
}

int32_t vbvrt_boolean_from_text(
    int16_t *out, const uint16_t *text, uint32_t n, const VbaLocale *locale
) {
    while (n && vbvrt_conversion_space(*text)) {
        text++;
        n--;
    }
    while (n && vbvrt_conversion_space(text[n - 1])) n--;
    const VbaLocale *data = vbvrt_locale_data(locale);
    int16_t result;
    if (
        boolean_word(text, n, data->true_text) ||
        boolean_word(text, n, (const uint16_t *)u"#TRUE#")
    ) {
        result = -1;
    } else if (
        boolean_word(text, n, data->false_text) ||
        boolean_word(text, n, (const uint16_t *)u"#FALSE#")
    ) {
        result = 0;
    } else {
        double number = 0;
        int32_t error = vbvrt_parse_double(&number, text, n, locale);
        if (error) return error;
        result = number != 0 ? -1 : 0;
    }
    *out = result;
    return 0;
}

int32_t vbv_string_to_boolean(
    int16_t *out, const VbaString *value, const VbaLocale *locale
) {
    return vbvrt_boolean_from_text(
        out, value->data, vbvrt_bstr_len(value->data), locale
    );
}

int32_t vbv_boolean_to_string(
    VbaString *out, int16_t value, const VbaLocale *locale
) {
    const VbaLocale *data = vbvrt_locale_data(locale);
    const uint16_t *text = value ? data->true_text : data->false_text;
    uint32_t n = 0;
    while (text[n]) n++;
    VbaStringView view = { n, text };
    return vbvrt_string_from_view(out, &view);
}

int32_t vbv_byte_to_string(
    VbaString *out, uint8_t value, const VbaLocale *locale
) {
    (void)vbvrt_locale_data(locale);
    return integer_text(out, value);
}

int32_t vbv_integer_to_string(
    VbaString *out, int16_t value, const VbaLocale *locale
) {
    (void)vbvrt_locale_data(locale);
    return integer_text(out, value);
}

int32_t vbv_long_to_string(
    VbaString *out, int32_t value, const VbaLocale *locale
) {
    (void)vbvrt_locale_data(locale);
    return integer_text(out, value);
}

int32_t vbv_single_to_string(
    VbaString *out, float value, const VbaLocale *locale
) {
    if (vbvrt_single_signaling(value)) return 6;
    if (!isfinite(value)) {
        return scalar_text(out, vbvrt_nonfinite_text(vbvrt_double_bits((double)value)));
    }
    if (value == 0 && signbit(value)) return locale_text(out, "-0", locale);
    char text[64];
    vbvrt_float_text(text, value, vbvrt_locale_data(locale)->single_digits);
    return locale_text(out, text, locale);
}

int32_t vbv_double_to_string(
    VbaString *out, double value, const VbaLocale *locale
) {
    if (vbvrt_double_signaling(value)) return 6;
    if (!isfinite(value)) return scalar_text(out, vbvrt_nonfinite_text(vbvrt_double_bits(value)));
    if (value == 0 && signbit(value)) return locale_text(out, "-0", locale);
    char text[64];
    vbvrt_float_text(text, value, vbvrt_locale_data(locale)->double_digits);
    return locale_text(out, text, locale);
}

int32_t vbv_currency_to_string(
    VbaString *out, int64_t value, const VbaLocale *locale
) {
    VbaDecimal d = vbvrt_decimal_from_currency(value);
    return vbv_decimal_to_string(out, &d, locale);
}

int32_t vbv_decimal_to_string(
    VbaString *out, const VbaDecimal *value, const VbaLocale *locale
) {
    if (
        !value || value->scale > 28 ||
        (value->sign != 0 && value->sign != 0x80)
    ) return 13;
    NumericDecimal d = { .scale = value->scale, .negative = value->sign != 0 };
    d.magnitude = vbvrt_nb_u64(value->lo);
    d.magnitude.w[2] = value->hi;
    char text[100];
    vbvrt_numeric_format(text, d);
    return locale_text(out, text, locale);
}

int32_t vbvrt_fixed_to_string(VbaString *out, const VbaDecimal *value) {
    return vbv_decimal_to_string(out, value, &vbv_locale_iso);
}

int32_t vbv_date_to_string(
    VbaString *out, double value, const VbaLocale *locale
) {
    if (!vbvrt_date_valid(value)) return 6;
    int n = vbvrt_date_format(NULL, value, locale);
    uint16_t *text = vbvrt_bstr_alloc(NULL, (uint32_t)n);
    if (!text) return 14;
    vbvrt_date_format(text, value, locale);
    out->data = text;
    return 0;
}
