#ifndef VBA_INFORMATION_H
#define VBA_INFORMATION_H
#include "../layer_02/variant.h"
typedef struct VbaObjectType VbaObjectType;

/* Value snapshots; outputs commit only after all coercions and checks succeed. */
int32_t vbv_qbcolor(int32_t *out,const VbaVariant *color, const VbaLocale *conversion_locale);
/* Test the value subtype without evaluating an object's default member. */
int32_t vbv_isobject(int16_t *out,const VbaVariant *source);
/* Resolve array interface names against compiler-owned project metadata. */
int32_t vbv_typename_with_types(VbaString *out,const VbaVariant *source,const VbaObjectType *const *types,uint64_t count);
int32_t vbv_typename_vb6(
    VbaString *out, const VbaVariant *source, const VbaObjectType *const *types, uint64_t count
);
int32_t vbv_isnumeric(int16_t *out,const VbaVariant *source, const VbaLocale *conversion_locale);
int32_t vbv_isdate(int16_t *out,const VbaVariant *source, const VbaLocale *conversion_locale);
int32_t vbv_rgb(
    int32_t *out, const VbaVariant *red, const VbaVariant *green, const VbaVariant *blue,
    const VbaLocale *conversion_locale
);
#endif
