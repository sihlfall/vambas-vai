#ifndef VBA_WIDE_H
#define VBA_WIDE_H
#include "variant.h"
#include "../layer_00/conversion.h"
int32_t vbv_wide_from_variant(
    int64_t *out, const VbaVariant *value, const VbaLocale *locale
);
#endif
