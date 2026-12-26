#ifndef VBA_CONTROL_H
#define VBA_CONTROL_H
#include "arrays.h"
typedef struct VbaObject VbaObject;
int32_t vbv_condition(int16_t *out,const VbaVariant *value, const VbaLocale *conversion_locale);
int32_t vbv_variant_compare(
    VbaVariant *out, const VbaVariant *left, const VbaVariant *right, int32_t op,
    int32_t mode, const VbaLocale *locale
);
/* Convert source, one of start, limit and step, to their common type. */
int32_t vbv_for_value(
    VbaVariant *out, const VbaVariant *source, const VbaVariant *start,
    const VbaVariant *limit, const VbaVariant *step, const VbaLocale *locale
);
int32_t vbv_for_test(int16_t *out,const VbaVariant *counter,const VbaVariant *limit,const VbaVariant *step);
/* Per-procedure resumption list. Addresses are opaque and never interpreted by C. */
typedef struct {void **entries;uint64_t count,capacity;} VbaGosubStack;
_Static_assert(sizeof(VbaGosubStack)==VBA_ABI_LAYOUT(24,24,20),"private GoSub stack layout");
int32_t vbv_gosub_push_ptr(VbaGosubStack *stack,void *address);
int32_t vbv_gosub_pop_ptr(void **out,VbaGosubStack *stack);
void vbv_gosub_clear(VbaGosubStack *stack);

#endif
