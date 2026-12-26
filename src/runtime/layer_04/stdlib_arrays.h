#ifndef VBA_LAYER_04_STDLIB_ARRAYS_H
#define VBA_LAYER_04_STDLIB_ARRAYS_H

#include "../layer_02/arrays.h"

/* Array literals own independent snapshots, including nested arrays/objects. */
int32_t vbv_array_literal(
    VbaVariant *out, int32_t lower, int32_t count, const VbaVariant *const *values
);
/* Array snapshots accept one-dimensional String()/Variant() values. */
int32_t vbv_join_array_with_tag(
    VbaString *out, VbaArray *source, uint16_t tag, const VbaString *delimiter,
    const VbaLocale *conversion_locale
);
int32_t vbv_join(
    VbaString *out, const VbaVariant *source, const VbaString *delimiter,
    const VbaLocale *conversion_locale
);
int32_t vbv_filter_array_with_tag(
    VbaArray **out, VbaArray *source, uint16_t tag, const VbaString *match,
    int16_t include, int32_t compare, const VbaLocale *conversion_locale
);
int32_t vbv_filter(
    VbaArray **out, const VbaVariant *source, const VbaString *match,
    int16_t include, int32_t compare, const VbaLocale *conversion_locale
);
int32_t vbv_filter_prepare_array(
    VbaArray **out, VbaArray *source, uint16_t tag, int32_t compare,
    const VbaLocale *conversion_locale
);
int32_t vbv_filter_view(
    VbaArray **out, VbaArray *source, const VbaStringView *match,
    int16_t include, int32_t compare, const VbaLocale *conversion_locale
);

#endif
