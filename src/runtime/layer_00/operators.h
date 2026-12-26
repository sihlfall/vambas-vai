#ifndef VBA_OPERATORS_H
#define VBA_OPERATORS_H
#include "strings.h"
#include "text_search.h"

/* Checked typed operators. Inputs are borrowed; outputs commit on success. */
int32_t vbv_power(double *out, double base, double exponent);
int32_t vbv_string_like(
    int16_t *out, const VbaString *text, const VbaString *pattern
);
/* Like under Option Compare Text. */
int32_t vbv_string_like_text(
    int16_t *out, const VbaString *text, const VbaString *pattern,
    const VbaLocale *locale
);
/* UTF-16 Like matcher shared by typed and Variant entries. */
VBA_INTERNAL int vbvrt_like_pattern(
    const uint16_t *text, uint32_t length,
    const uint16_t *pattern, uint32_t count, VbaSearchMode mode, int *result
);
#endif
