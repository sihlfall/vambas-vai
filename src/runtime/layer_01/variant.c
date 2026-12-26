#include "variant.h"
#include "arrays.h"
#include <string.h>
#include <math.h>

/* Supply the external definitions for the header's C11 inline functions. */
extern inline struct ExpectedVbaVariant vbrt_variant_expected(VbaVariant v);
extern inline struct ExpectedVbaVariant vbrt_variant_failure(int32_t err_code);


extern inline VbaVariant box_byte(uint8_t val);
extern inline VbaVariant box_integer(int16_t val);
extern inline VbaVariant box_long(int32_t val);
extern inline VbaVariant box_longlong(int64_t val);
extern inline VbaVariant box_single(float val);
extern inline VbaVariant box_double(double val);
extern inline VbaVariant box_boolean(int16_t val);
extern inline VbaVariant box_currency(int64_t val);
extern inline VbaVariant box_date(double val);
extern inline VbaVariant box_decimal(VbaDecimal val);

/* Link-time guards used by managed 32-bit IR, including when a compiler driver
   overrides its target triple. The x64 runtime exports none of these. */
#if UINTPTR_MAX == UINT32_MAX
#if defined(__wasm32__)
void vbv_runtime_require_wasm32_abi(void) {}
#elif defined(_WIN32)
void vbv_runtime_require_win32_abi(void) {}
#else
void vbv_runtime_require_i386_abi(void) {}
#endif
#endif
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
_Static_assert(sizeof(VbaVariant) == sizeof(VARIANT), "Windows SDK VARIANT size");
_Static_assert(_Alignof(VbaVariant) == _Alignof(VARIANT), "Windows SDK alignment");
_Static_assert(offsetof(VbaVariant, vt) == offsetof(VARIANT, vt), "Windows SDK vt");
_Static_assert(offsetof(VbaVariant, value) == offsetof(VARIANT, lVal), "Windows SDK payload");
_Static_assert(sizeof(((VbaVariant*)0)->value.i8) == sizeof(CY), "Windows SDK Currency storage");
_Static_assert(sizeof(((VbaVariant*)0)->value.r8) == sizeof(DATE), "Windows SDK Date storage");
/* COM code writes VT_* for these shared Variant tags; private-only tags keep V_PRIVATE_*. */
_Static_assert(V_EMPTY==VT_EMPTY && V_NULL==VT_NULL && V_I2==VT_I2 && V_I4==VT_I4 && V_R4==VT_R4 && V_R8==VT_R8 &&
    V_CY==VT_CY && V_DATE==VT_DATE && V_BSTR==VT_BSTR && V_ERROR==VT_ERROR && V_BOOL==VT_BOOL &&
    V_VARIANT==VT_VARIANT && V_DECIMAL==VT_DECIMAL && V_UI1==VT_UI1 && V_I8==VT_I8 && V_BYREF==VT_BYREF && V_ARRAY==VT_ARRAY,
    "private Variant tags match Windows SDK VARTYPEs");
_Static_assert(sizeof(((VbaVariant*)0)->decimal) == sizeof(DECIMAL), "Windows SDK Decimal storage");
_Static_assert(offsetof(VbaVariant, decimal.scale) == offsetof(DECIMAL, scale), "Windows SDK Decimal scale");
_Static_assert(offsetof(VbaVariant, decimal.sign) == offsetof(DECIMAL, sign), "Windows SDK Decimal sign");
_Static_assert(offsetof(VbaVariant, decimal.hi) == offsetof(DECIMAL, Hi32), "Windows SDK Decimal high bits");
_Static_assert(offsetof(VbaVariant, decimal.lo) == offsetof(DECIMAL, Lo64), "Windows SDK Decimal low bits");
_Static_assert(sizeof(VbaArray)==sizeof(SAFEARRAY), "Windows SDK SAFEARRAY size");
_Static_assert(_Alignof(VbaArray)==_Alignof(SAFEARRAY), "Windows SDK SAFEARRAY alignment");
_Static_assert(offsetof(VbaArray,dimensions)==offsetof(SAFEARRAY,cDims) &&
    offsetof(VbaArray,features)==offsetof(SAFEARRAY,fFeatures) &&
    offsetof(VbaArray,element_size)==offsetof(SAFEARRAY,cbElements) &&
    offsetof(VbaArray,locks)==offsetof(SAFEARRAY,cLocks), "Windows SDK SAFEARRAY header");
_Static_assert(offsetof(VbaArray,data)==offsetof(SAFEARRAY,pvData), "Windows SDK SAFEARRAY data");
_Static_assert(offsetof(VbaArray,bounds)==offsetof(SAFEARRAY,rgsabound), "Windows SDK SAFEARRAY bounds");
_Static_assert(A_AUTO==FADF_AUTO && A_STATIC==FADF_STATIC && A_EMBEDDED==FADF_EMBEDDED &&
    A_FIXED==FADF_FIXEDSIZE && A_VARTYPE==FADF_HAVEVARTYPE, "Windows SDK SAFEARRAY flags");
#endif

extern inline uint32_t vbvrt_scalar_size(uint16_t tag);
extern inline int vbvrt_foreign_integer_tag(uint16_t vt);
extern inline int vbvrt_supported_tag(uint16_t vt);

int32_t vbv_variant_copy_from_string_view(
    VbaVariant *out, const VbaStringView *view
) {
    VbaString s;
    int32_t error = vbvrt_string_from_view(&s, view);
    if (error) return error;
    *out = (VbaVariant) { .vt = V_BSTR, .value.pointer = s.data };
    return 0;
}

extern inline int32_t vbvrt_variant_box_number(VbaVariant *out, int32_t tag, int64_t n);

int32_t vbv_variant_copy_from_string(VbaVariant *out, const VbaString *s) {
    VbaString copy;
    int32_t error = vbvrt_string_copy_construct(&copy, s);
    if (error) return error;
    *out = (VbaVariant) { .vt = V_BSTR, .value.pointer = copy.data };
    return 0;
}

extern inline int32_t vbvrt_variant_box_float(VbaVariant *out,int32_t tag,double n);

extern inline int vbvrt_opaque_tag(uint16_t vt);

extern inline int32_t vbvrt_opaque_error(uint16_t vt);

int32_t vbvrt_opaque_replaceable(const VbaVariant *value) {
    if (!(value->vt & V_ARRAY)) return 0;
    const VbaArray *array = value->value.pointer;
    return array && array->locks ? 10 : 0;
}

int32_t vbvrt_opaque_type_name(VbaStringView *out, const VbaVariant *value) {
    uint16_t vt = value->vt;
    uint16_t tag = vt & ~(V_BYREF | V_ARRAY);
    if (vbvrt_foreign_integer_tag(tag)) return 458;
    VbaString name;
    if (vt & V_ARRAY) {
        name = tag == V_DECIMAL ?
            VBA_STATIC_STRING("Decimal()")
        : tag == V_ERROR ?
            VBA_STATIC_STRING("Error()")
        :
            VBA_STATIC_STRING("Unknown()");
    } else {
        void *unknown = value->value.pointer;
        if ((vt & V_BYREF) && unknown) memcpy(&unknown, value->value.pointer, sizeof(unknown));
        name = unknown ?
            VBA_STATIC_STRING("Unknown")
        :
            VBA_STATIC_STRING("Nothing");
    }
    *out = vbvrt_string_view(&name);
    return 0;
}
