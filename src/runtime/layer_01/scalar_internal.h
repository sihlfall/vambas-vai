#ifndef VBA_LAYER_01_SCALAR_INTERNAL_H
#define VBA_LAYER_01_SCALAR_INTERNAL_H
#include "scalar.h"
#include "../layer_00/currency.h"
#include "../layer_00/conversion.h"
#include "../layer_00/comparison.h"
#include "../layer_00/floating.h"
#include "../layer_00/numeric_text.h"
#include "../layer_00/parse_double.h"
#include <math.h>

static inline int scalar_convert_default(
    VbaVariant *out, const VbaVariant *source, uint16_t tag, const VbaLocale *locale
) {
    return vbvrt_scalar_convert(out, source, tag, 0, locale);
}

static inline int32_t scalar_explicit_default(
    void *out, const VbaVariant *source, int32_t tag, const VbaLocale *locale
) {
    return vbvrt_scalar_convert_explicit(out, source, tag, 0, locale);
}

/* The successful String result owns its BSTR; input text remains borrowed. */
VBA_INTERNAL struct ExpectedVbaVariant vbvrt_scalar_numeric_bstr(
    const char *text
);
#endif
