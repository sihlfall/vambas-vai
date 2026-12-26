#include "conversion.h"
#include "internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* MS-VBAL 6.1.2.3: explicit conversion functions differ from Let coercion for
   Error values. Keep that exception out of vbvrt_convert(), assignment and ByRef stores. */

static int32_t convert_explicit(
    void *out, const VbaVariant *source, int32_t tag, int compatible,
    const VbaLocale *locale
) {
    switch (tag) {
    case V_UI1: case V_I2: case V_I4: case V_BOOL:
    case V_R4: case V_R8: case V_CY: case V_DATE: case V_BSTR:
        break;
    default:
        return 13;
    }
    VbaVariant value = {0};
    int error = vbvrt_borrow(&value, source);
    if (error) return error;
    if (vbvrt_scalar_tag(value.vt)) {
        return vbvrt_scalar_convert_explicit(
            out, &value, tag, compatible, locale
        );
    }
    return compatible ?
        vbv_variant_to_compatible(out, &value, tag, locale)
    :
        vbv_variant_to(out, &value, tag, locale);
}

int32_t vbv_convert_explicit(
    void *out, const VbaVariant *source, int32_t tag, const VbaLocale *locale
) {
    return convert_explicit(out, source, tag, 0, locale);
}

int32_t vbv_convert_explicit_compatible(
    void *out, const VbaVariant *source, int32_t tag, const VbaLocale *locale
) {
    return convert_explicit(out, source, tag, 1, locale);
}

int32_t vbv_cvdate(
    VbaVariant *out, const VbaVariant *source, const VbaLocale *locale
) {
    return vbvrt_convert(out, source, V_DATE, locale);
}

int32_t vbv_cdec(
    VbaVariant *out, const VbaVariant *source, const VbaLocale *locale
) {
    return vbvrt_convert(out, source, V_DECIMAL, locale);
}

int32_t vbv_cverr(VbaVariant *out,const VbaVariant *source, const VbaLocale *conversion_locale) {
    VbaVariant value={0};
    int error=vbvrt_borrow(&value,source);
    if(error) return error;
    if(value.vt==V_ERROR) { *out=value; return 0; }
    int32_t code=0;
    error = vbv_variant_to(&code, &value, V_I4, conversion_locale);
    if(error) return error;
    if(code<0 || code>65535) return 5;
    int32_t status = code ? (int32_t)(UINT32_C(0x800a0000) | (uint32_t)code) : 0;
    *out = (VbaVariant){.vt = V_ERROR, .value.error = status};
    return 0;
}

int32_t vbv_iserror(
    int16_t *out, const VbaVariant *source, const VbaLocale *conversion_locale
) {
    VbaVariant value = {0};
    int error = vbvrt_borrow(&value, source);
    if (error) return error;
    return vbvrt_variant_query_content(out, &value, 6, conversion_locale);
}
