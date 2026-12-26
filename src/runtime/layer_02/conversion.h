#ifndef VBA_CONVERSION_H
#define VBA_CONVERSION_H
#include "variant.h"
#include "../layer_00/conversion.h"

/* Library arguments are value snapshots. Outputs commit only on success.
   Explicit coercion can extract an Error code; ordinary Let coercion cannot.
   Conversion entries forward their final locale through String coercions. */
int32_t vbv_convert_explicit(
    void *out, const VbaVariant *source, int32_t tag, const VbaLocale *locale
);
int32_t vbv_cverr(VbaVariant *out,const VbaVariant *source, const VbaLocale *conversion_locale);
int32_t vbv_iserror(
    int16_t *out, const VbaVariant *source, const VbaLocale *conversion_locale
);
int32_t vbv_cvdate(VbaVariant *out, const VbaVariant *source, const VbaLocale *locale);
int32_t vbv_cdec(VbaVariant *out, const VbaVariant *source, const VbaLocale *locale);

#endif
