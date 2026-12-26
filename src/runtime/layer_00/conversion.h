#ifndef VBA_LAYER_00_CONVERSION_H
#define VBA_LAYER_00_CONVERSION_H
#include "strings.h"
#include "decimal_type.h"
#include "locale.h"

/* Typed scalar/String coercions; fresh output is untouched on failure. Every
   conversion receives its locale, including integer formatting. */
int32_t vbv_boolean_to_string(
    VbaString *out, int16_t value, const VbaLocale *locale
);
int32_t vbv_string_to_boolean(
    int16_t *out, const VbaString *value, const VbaLocale *locale
);
/* Counted worker shared with comparison, whose measured grammar stops at NUL. */
VBA_INTERNAL int32_t vbvrt_boolean_from_text(
    int16_t *out, const uint16_t *text, uint32_t length, const VbaLocale *locale
);
int32_t vbv_byte_to_string(
    VbaString *out, uint8_t value, const VbaLocale *locale
);
int32_t vbv_string_to_byte(
    uint8_t *out, const VbaString *value, const VbaLocale *locale
);
int32_t vbv_integer_to_string(
    VbaString *out, int16_t value, const VbaLocale *locale
);
int32_t vbv_string_to_integer(
    int16_t *out, const VbaString *value, const VbaLocale *locale
);
int32_t vbv_long_to_string(
    VbaString *out, int32_t value, const VbaLocale *locale
);
int32_t vbv_string_to_long(
    int32_t *out, const VbaString *value, const VbaLocale *locale
);
int32_t vbv_string_to_longlong(
    int64_t *out, const VbaString *value, const VbaLocale *locale
);
int32_t vbv_single_to_string(
    VbaString *out, float value, const VbaLocale *locale
);
int32_t vbv_string_to_single(
    float *out, const VbaString *value, const VbaLocale *locale
);
int32_t vbv_double_to_string(
    VbaString *out, double value, const VbaLocale *locale
);
int32_t vbv_string_to_double(
    double *out, const VbaString *value, const VbaLocale *locale
);
int32_t vbv_currency_to_string(
    VbaString *out, int64_t value, const VbaLocale *locale
);
int32_t vbv_decimal_to_string(
    VbaString *out, const VbaDecimal *value, const VbaLocale *locale
);
int32_t vbv_string_to_currency(
    int64_t *out, const VbaString *value, const VbaLocale *locale
);
int32_t vbv_date_to_string(
    VbaString *out, double value, const VbaLocale *locale
);
int32_t vbv_string_to_date(
    double *out, const VbaString *value, const VbaLocale *locale
);
int32_t vbv_wide_to_string(
    VbaString *out, int64_t value, const VbaLocale *locale
);

/* Exact fixed-point text for file protocols: '.' and no grouping, with
   trailing fractional zeros removed. Independent of the host locale.
   Invalid Decimal metadata returns 13; failure leaves output untouched. */
VBA_INTERNAL int32_t vbvrt_fixed_to_string(
    VbaString *out, const VbaDecimal *value
);

VBA_INTERNAL int vbvrt_date_valid(double value);
VBA_INTERNAL int vbvrt_date_parse(
    double *out, const uint16_t *units, uint32_t length,
    const VbaLocale *locale
);
/* A clock error can share a code with a text conversion error. Callers that
   handle invalid text separately use this flag to propagate host failures. */
VBA_INTERNAL int vbvrt_date_parse_with_clock_error(
    double *out, int *clock_failed, const uint16_t *units, uint32_t length,
    const VbaLocale *locale
);
/* The universal date format of Write # and Input #, independent of any
   locale: yyyy-mm-dd and/or hh:mm:ss, separated by a space or T. */
VBA_INTERNAL int vbvrt_date_parse_universal(
    double *out, const uint16_t *units, uint32_t length
);
/* Exact portable numeric text, rounded ties to even to at most 28 decimal
   places. Invalid text returns 13, overflow 6; reserved is zero on success. */
VBA_INTERNAL ExpectedVbaDecimal vbvrt_decimal_from_text(
    const uint16_t *text, uint32_t length, const VbaLocale *locale
);
#endif
