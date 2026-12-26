#ifndef VBA_LAYER_02_NUMERIC_H
#define VBA_LAYER_02_NUMERIC_H

#include "variant.h"

/* General numeric library entry points can evaluate default members and own
   temporary Variants. Their scalar workers remain in layers 00 and 01. */
/* Abs/Int/Fix propagate Null; Sgn(Null) raises 94. Scalar work is in layer 01;
   this entry resolves default members and releases their owned results. */
int32_t vbv_numeric_unary(
    VbaVariant *out, const VbaVariant *source, int32_t operation, const VbaLocale *conversion_locale
);
int32_t vbv_round(
    VbaVariant *out, const VbaVariant *source, const VbaVariant *digits,
    const VbaLocale *conversion_locale
);

enum {VBA_TEXT_HEX = 1, VBA_TEXT_OCT = 2, VBA_TEXT_STR = 3};
/* Unboxed primitive payload: integral for Boolean/Byte/Integer/Long/Currency,
   floating for Single/Double/Date. Fresh String output commits on success. */
int32_t vbv_numeric_text_value(
    VbaString *out, int64_t integral, double floating, int32_t tag, int32_t operation,
    const VbaLocale *conversion_locale
);
int32_t vbv_numeric_text(
    void *out, const VbaVariant *source, int32_t operation, int32_t dollar,
    const VbaLocale *conversion_locale
);
int32_t vbv_numeric_text_value_compatible(
    VbaString *out, int64_t integral, double floating, int32_t tag, int32_t operation,
    const VbaLocale *conversion_locale
);
int32_t vbv_numeric_text_compatible(
    void *out, const VbaVariant *source, int32_t operation, int32_t dollar,
    const VbaLocale *conversion_locale
);
int32_t vbv_val(double *out, const VbaString *source, const VbaLocale *conversion_locale);

#endif
