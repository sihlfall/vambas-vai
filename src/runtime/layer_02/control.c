#include "control.h"
#include "variant_opaque_new.h"
#include "internal.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include <stdio.h>
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif

/* Truth coercion differs from CBool: Null is False in control conditions. */
int32_t vbv_condition(int16_t *out,const VbaVariant *source, const VbaLocale *conversion_locale) {
    VbaVariant value={0};
    int error=vbvrt_borrow(&value,source);
    if(error) return error;
    if(value.vt==V_NULL) { *out=0; return 0; }
    VbaVariant boolean={0};
    error=vbvrt_convert(&boolean,&value,V_BOOL, conversion_locale);
    if(!error) *out=boolean.value.boolean;
    vbv_variant_clear(&boolean);
    return error;
}
/* mode 0: both operands declared Variant; 1: numeric declared operand;
   2: String declared operand. Strings compare in binary UTF-16 order, or by the
   locale's Text mode with VBA_COMPARE_TEXT added. */
static int32_t variant_compare(
    VbaVariant *out, const VbaVariant *left, const VbaVariant *right, int32_t op,
    int32_t mode, int compatible, const VbaLocale *locale
) {
    if ((mode & ~VBA_COMPARE_TEXT) < 0 || (mode & ~VBA_COMPARE_TEXT) > 2) return 13;
    VbaVariant a, b;
    int error = vbvrt_borrow(&a, left);
    if (error) return error;
    error = vbvrt_borrow(&b, right);
    if (error) return error;
    if (
        ((a.vt | b.vt) & V_ARRAY) ||
        a.vt == V_RECORD || b.vt == V_RECORD
    ) return 13;
    return vbvrt_scalar_compare(out, &a, &b, op, mode, compatible, locale);
}

static int32_t variant_compare_dispatch(
    VbaVariant *out, const VbaVariant *left, const VbaVariant *right, int32_t op,
    int32_t mode, int compatible, const VbaLocale *locale
) {
    VbaVariant a = {0};
    VbaVariant b = {0};
    int error = vbvrt_object_operand(&a, &left, locale);
    if (!error) {
        error = vbvrt_object_operand(&b, &right, locale);
    }
    if (!error) {
        error = variant_compare(out, left, right, op, mode, compatible, locale);
    }
    vbv_variant_clear(&b);
    vbv_variant_clear(&a);
    return error;
}

int32_t vbv_variant_compare(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b, int32_t op,
    int32_t mode, const VbaLocale *locale
) {
    return variant_compare_dispatch(out, a, b, op, mode, 0, locale);
}

int32_t vbv_variant_compare_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b, int32_t op,
    int32_t mode, const VbaLocale *locale
) {
    return variant_compare_dispatch(out, a, b, op, mode, 1, locale);
}

/* Rank of an operand in a For loop with a Variant counter, or -1. */
static int for_rank(uint16_t tag) {
    switch (tag) {
    case V_EMPTY: case V_UI1: return 0;
    case V_BOOL: case V_I2: return 1;
    case V_I4: return 2;
    case V_I8: return 3;
    case V_R4: return 4;
    case V_BSTR: case V_R8: return 5;
    case V_CY: return 6;
    case V_DATE: return 7;
    case V_DECIMAL: return 8;
    default: return -1;
    }
}

/* Common type of start, limit and step, as VB6 P-code selects it:
   llvm/audits/object-values/2026-12-24-vb6-wine-assignment-targets. */
static int for_type(uint16_t *out, uint16_t start, uint16_t limit, uint16_t step) {
    static const uint16_t tags[] = {
        V_UI1, V_I2, V_I4, V_I8, V_R4, V_R8, V_CY, V_DATE, V_DECIMAL
    };
    const uint16_t operands[] = { start, limit, step };
    int highest = 0, single = 0, wide = 0;
    for (unsigned i = 0; i < 3; i++) {
        int rank = for_rank(operands[i]);
        if (rank < 0) return operands[i] == V_NULL ? 94 : 13;
        if (rank > highest) highest = rank;
        single |= operands[i] == V_R4;
        wide |= operands[i] == V_I4 || operands[i] == V_I8;
    }
    if (highest == 4 && single && wide) highest = 5;
    /* A Decimal start or step next to a Byte limit counts as a Date, and so
       does a Decimal start with a Byte step. */
    if (highest == 8 && limit != V_DECIMAL && (
        for_rank(limit) == 0 || (start == V_DECIMAL && for_rank(step) == 0)
    )) highest = 7;
    *out = tags[highest];
    return 0;
}

int32_t vbv_for_value(
    VbaVariant *out, const VbaVariant *source, const VbaVariant *start,
    const VbaVariant *limit, const VbaVariant *step, const VbaLocale *locale
) {
    VbaVariant value = {0}, a = {0}, b = {0}, c = {0};
    int error = vbvrt_borrow(&value, source);
    if (!error) error = vbvrt_borrow(&a, start);
    if (!error) error = vbvrt_borrow(&b, limit);
    if (!error) error = vbvrt_borrow(&c, step);
    if (error) return error;
    uint16_t tag = V_EMPTY;
    error = for_type(&tag, a.vt, b.vt, c.vt);
    if (error) return error;
    return vbvrt_convert(out, &value, tag, locale);
}

static int for_number(const VbaVariant *source, VbaVariant *out) {
    VbaVariant value = {0};
    int error = vbvrt_borrow(&value, source);
    if (error) return error;
    if (value.vt == V_NULL) return 94;
    if (value.vt == V_BSTR || for_rank(value.vt) < 0) return 13;
    if (value.vt == V_R4 && !isfinite(value.value.r4)) return 13;
    if (value.vt == V_R8 && !isfinite(value.value.r8)) return 13;
    *out = value;
    return 0;
}

int32_t vbv_for_test(
    int16_t *out, const VbaVariant *counter, const VbaVariant *limit,
    const VbaVariant *step
) {
    VbaVariant a = {0}, b = {0}, c = {0};
    int error = for_number(counter, &a);
    if (error) return error;
    error = for_number(limit, &b);
    if (error) return error;
    error = for_number(step, &c);
    if (error) return error;

    const int32_t less = 3, less_equal = 4, greater_equal = 6;
    const VbaVariant zero = { .vt = V_I2 };
    VbaVariant result = {0};
    error = vbvrt_scalar_compare(&result, &c, &zero, less, 0, 0, NULL);
    if (error) return error;
    int32_t op = result.value.boolean ? greater_equal : less_equal;
    error = vbvrt_scalar_compare(&result, &a, &b, op, 0, 0, NULL);
    if (error) return error;
    *out = result.value.boolean;
    return 0;
}

int32_t vbv_gosub_push_ptr(VbaGosubStack *stack,void *address) {
    if(stack->count==stack->capacity) {
        uint64_t capacity=stack->capacity ? stack->capacity*2 : 8;
        if(capacity<stack->capacity || capacity>SIZE_MAX/sizeof(void*)) return 7;
        void **entries=malloc((size_t)capacity*sizeof(void*));
        if(!entries) return 7;
        if(stack->count) memcpy(entries,stack->entries,(size_t)stack->count*sizeof(void*));
        if(stack->entries) free(stack->entries);stack->entries=entries;stack->capacity=capacity;
    }
    stack->entries[stack->count++]=address;return 0;
}
int32_t vbv_gosub_pop_ptr(void **out,VbaGosubStack *stack) {
    if(!stack->count) return 3;
    *out=stack->entries[--stack->count];return 0;
}
void vbv_gosub_clear(VbaGosubStack *stack) {
    if(stack->entries) free(stack->entries);memset(stack,0,sizeof(*stack));
}
