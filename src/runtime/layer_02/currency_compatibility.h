#ifndef VBA_CURRENCY_COMPATIBILITY_H
#define VBA_CURRENCY_COMPATIBILITY_H
#include "variant.h"

/* Explicit opt-in entry points. Ordinary runtime APIs retain correct
   conversions. Policy is local to each operation, including recursive defaults. */
int32_t vbv_variant_to_compatible(
    void *out, const VbaVariant *source, int32_t tag, const VbaLocale *locale
);
int32_t vbv_variant_to_at_compatible(
    void *out, const VbaVariant *source, int32_t tag, void *error,
    const VbaLocale *locale
);
int32_t vbv_convert_explicit_compatible(
    void *out, const VbaVariant *source, int32_t tag, const VbaLocale *locale
);
int32_t vbv_variant_store_compatible(
    VbaVariant *out, const VbaVariant *source, const VbaLocale *locale
);
int32_t variant_move_convert_compatible(
    VbaVariant *out, VbaVariant *source, uint16_t tag, const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_longlong_compatible(
    VbaVariant *out, int64_t source, int32_t *consumed, const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_variant_compatible(
    VbaVariant *out, const VbaVariant *source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_variant_compare_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b, int32_t op,
    int32_t mode, const VbaLocale *locale
);

#endif
