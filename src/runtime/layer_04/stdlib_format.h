#ifndef VBA_STDLIB_FORMAT_H
#define VBA_STDLIB_FORMAT_H
#include "../layer_02/variant.h"

enum { VBA_FORMAT_NUMBER=0,VBA_FORMAT_PERCENT=1,VBA_FORMAT_CURRENCY=2 };
/* Locale-aware numeric-family worker. Options are prepared Long values;
   Expression is consumed after later arguments. Output is committed on success.
   Precision normalization above 255 remains a P7 follow-up. */
int32_t vbv_format_numeric(
    VbaString *out, const VbaVariant *expression, int32_t places, int32_t leading,
    int32_t parens, int32_t grouping, int32_t operation, void *error_context,
    int32_t dialect, const VbaLocale *locale
);
/* Shared Format/Format$ renderer. variant selects Variant(String) publication. */
int32_t vbv_format_pattern(
    void *out, const VbaVariant *expression, const VbaVariant *format,
    const VbaVariant *first_day, const VbaVariant *first_week, int32_t variant,
    void *error_context, int32_t dialect, const VbaLocale *locale
);
int32_t vbv_format_datetime(
    VbaString *out, const VbaVariant *expression, const VbaVariant *named,
    void *error_context, const VbaLocale *locale
);
#endif
