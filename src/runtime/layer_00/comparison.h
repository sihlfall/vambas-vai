#ifndef VBA_COMPARISON_H
#define VBA_COMPARISON_H
#include "conversion.h"

/* Numeric comparison primitives return -1, 0 or 1. These are comparison
   coercions, not ordinary scalar conversions: out-of-range floats order past
   Currency/Decimal, and Variant NaNs have the measured VarCmp ordering. */
int32_t vbv_currency_cmp_double(int64_t value, double other);
int32_t vbv_currency_cmp_double_exact(int64_t value, double other);
VBA_INTERNAL int vbvrt_decimal_cmp_double(const VbaDecimal *value, double other);

/* Typed String comparison uses numeric comparison parsing (including radix
   and a NUL-terminated prefix). op is =, <>, <, <=, >, >=, numbered 1..6.
   Failure leaves the Boolean destination untouched. */
int32_t vbv_compare_string_double(
    int16_t *out, const VbaString *text, double value, int32_t op,
    const VbaLocale *locale
);
int32_t vbv_compare_string_currency(
    int16_t *out, const VbaString *text, int64_t value, int32_t op,
    const VbaLocale *locale
);
int32_t vbv_compare_string_boolean(
    int16_t *out, const VbaString *text, int16_t value, int32_t op,
    const VbaLocale *locale
);
int32_t vbv_compare_string_date(
    int16_t *out, const VbaString *text, double value, int32_t op,
    const VbaLocale *locale
);
VBA_INTERNAL int32_t vbvrt_compare_string_date(
    int16_t *out, int *clock_failed, const VbaString *text, double value,
    int32_t op, const VbaLocale *locale
);

VBA_INTERNAL int vbvrt_comparison_truth(int comparison, int op);
#endif
