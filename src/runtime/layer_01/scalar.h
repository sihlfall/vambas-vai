#ifndef VBA_LAYER_01_SCALAR_H
#define VBA_LAYER_01_SCALAR_H
#include "variant.h"
#include "../layer_00/operators.h"
#include "../layer_00/locale.h"

/* Ordinary scalar tags include Empty, Null and Error, but no array, record,
   object or opaque Automation payload. String pointers remain directly visible.
   Reference resolution reads through at most one Variant envelope and typed
   ByRef storage, without acquiring owners. A successful value borrows its String
   storage; the source owner must outlive it. On failure only err_code is valid.
   Copy/convert require fresh output; failure leaves it untouched. Clear accepts
   only independently owned scalar temporaries (or Empty), never borrowed views.
   Conversion retains the platform's numeric destination-tag handling; objects,
   records, arrays and provider interfaces are never produced or executed. */
inline int vbvrt_scalar_tag(uint16_t tag) {
    switch (tag) {
    case V_EMPTY: case V_NULL: case V_BOOL: case V_UI1: case V_I2:
    case V_I4: case V_I8: case V_R4: case V_R8: case V_CY: case V_DATE:
    case V_DECIMAL: case V_BSTR: case V_ERROR:
        return 1;
    default:
        return 0;
    }
}
struct ExpectedVbaVariant vbvrt_scalar_borrow_resolve_ref(
    const VbaVariant *source
);
int scalar_copy(VbaVariant *out, const VbaVariant *source);
inline void scalar_clear(VbaVariant *value) {
    if (value->vt == V_BSTR) vbv_bstr_free(value->value.pointer);
    *value = (VbaVariant) {0};
}
int vbvrt_scalar_convert(
    VbaVariant *out, const VbaVariant *source, uint16_t tag, int compatible,
    const VbaLocale *locale
);
/* Numeric-only coercion of an admitted scalar snapshot, for file protocols.
   String/ByRef/composite inputs and String destinations are rejected before
   entering the converter; this path never needs a conversion locale. */
int vbvrt_scalar_convert_number(
    VbaVariant *out, const VbaVariant *source, uint16_t tag
);
int32_t vbvrt_scalar_convert_explicit(
    void *out, const VbaVariant *source, int32_t tag, int compatible,
    const VbaLocale *locale
);
/* Implicit floating stores can publish a quieted signaling NaN before error 6.
   Explicit conversions continue to leave their output untouched on failure. */
int32_t vbvrt_scalar_assign_float(
    void *out, const VbaVariant *source, uint16_t tag, const VbaLocale *locale
);
/* Typed floating Let can publish before returning overflow. */
int vbvrt_scalar_assign_typed_float(void *out, const VbaVariant *source, uint16_t tag);
int32_t vbvrt_scalar_to_longlong(
    int64_t *out, const VbaVariant *source, const VbaLocale *locale
);
/* Added to a comparison mode under Option Compare Text. */
enum { VBA_COMPARE_TEXT = 4 };
/* Scalar comparison: op/mode match the higher-level comparison ABI.
   Operands must already be admitted scalar values; objects are evaluated above.
   Both compatibility entries use the measured comparison rules; compatible
   remains an ABI parameter and does not alter comparison policy. */
int32_t vbvrt_scalar_compare(
    VbaVariant *out, const VbaVariant *left, const VbaVariant *right, int32_t op,
    int32_t mode, int compatible, const VbaLocale *locale
);

typedef enum {
    VBA_NUMERIC_ABS=1, VBA_NUMERIC_SGN=2, VBA_NUMERIC_INT=3, VBA_NUMERIC_FIX=4
} VbaNumericOperation;

/* Scalar library workers borrow scalar values and scalar ByRef storage. They
   never resolve objects, inspect providers or own input String buffers. Results
   are returned by value; only err_code is valid on failure. */
VBA_INTERNAL struct ExpectedVbaVariant vbvrt_scalar_unary(
    const VbaVariant *value, int operation, const VbaLocale *conversion_locale
);
VBA_INTERNAL struct ExpectedVbaVariant vbvrt_scalar_round(
    const VbaVariant *value, int places, const VbaLocale *conversion_locale
);

/* VBA's arithmetic and logical operators for generated code. The caller
   supplies value snapshots: ByRef dereferencing and recursive default-member
   evaluation happen before this call. Operands remain borrowed and the caller
   releases its snapshots.
   Numeric Strings are parsed directly; String concatenation allocates a fresh
   result. A failure is a runtime error number to raise, never an Error Variant.
   out is written only on success and may alias neither operand. The caller
   owns the result, which never shares an owner with an operand. The final
   locale argument is forwarded to every text coercion, including those in
   compatibility entries. */
int32_t vbv_variant_add(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_subtract(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_multiply(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_divide(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_concat(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_integer_divide(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_modulo(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_power(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_like(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
/* Like under Option Compare Text. */
int32_t vbv_variant_like_text(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_bitwise_and(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_bitwise_or(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_bitwise_xor(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_bitwise_eqv(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_bitwise_imp(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_bitwise_not(
    VbaVariant *out, const VbaVariant *source, const VbaLocale *locale
);
int32_t vbv_variant_negate(
    VbaVariant *out, const VbaVariant *source, const VbaLocale *locale
);

int32_t vbv_variant_add_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_integer_divide_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_modulo_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_bitwise_and_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_bitwise_or_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_bitwise_xor_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_bitwise_eqv_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
int32_t vbv_variant_bitwise_imp_compatible(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b,
    const VbaLocale *locale
);
#endif
