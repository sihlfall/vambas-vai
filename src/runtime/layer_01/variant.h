#ifndef VBA_LAYER_01_VARIANT_H
#define VBA_LAYER_01_VARIANT_H
#include "../layer_00/platform.h"
#include "../layer_00/decimal_type.h"
#include "../layer_00/strings.h"
#include <math.h>

/* Automation VARIANT layout.
   Includes the BRECORD arm that makes Win64 size 24.
   DECIMAL overlays the entire union; reserved fields are always initialized. */
typedef struct VbaVariant VbaVariant;
struct VbaVariant {
    union {
        struct {
            uint16_t vt, reserved1, reserved2, reserved3;
            union {
                int16_t i2, boolean;
                int32_t i4, error;
                int64_t i8; /* Currency: scaled signed integer, never a Double. */
                uint8_t byte;
                float r4;
                double r8;
                void *pointer;
                struct { void *record, *info; } record;
            } value;
        };
        VbaDecimal decimal;
    };
};

/* err_code is zero on success; on failure value is not valid. */
struct ExpectedVbaVariant {
    int32_t err_code;
    VbaVariant value;
};

/* These constructors copy the value without acquiring or releasing owners. */
inline struct ExpectedVbaVariant vbrt_variant_expected(VbaVariant v) {
    return (struct ExpectedVbaVariant) { .value = v };
}

inline struct ExpectedVbaVariant vbrt_variant_failure(int32_t err_code) {
    return (struct ExpectedVbaVariant) { .err_code = err_code };
}

_Static_assert(offsetof(VbaVariant, vt) == 0, "VARIANT vt offset");
_Static_assert(offsetof(VbaVariant, value) == 8, "VARIANT payload offset");
_Static_assert(sizeof(VbaVariant) == (sizeof(void*) == 8 ? 24 : 16), "VARIANT size");

enum { V_EMPTY=0, V_NULL=1, V_I2=2, V_I4=3, V_R4=4, V_R8=5, V_CY=6, V_DATE=7,
       V_BSTR=8, V_ERROR=10, V_BOOL=11, V_VARIANT=12, V_DECIMAL=14, V_UI1=17, V_I8=20, V_BYREF=0x4000 };

enum {
    V_UNKNOWN = 13,
    V_I1 = 16,
    V_UI2 = 18,
    V_UI4 = 19,
    V_UI8 = 21,
    V_INT = 22,
    V_UINT = 23
};

/* Object references use Automation's VT_DISPATCH: the payload is a COM
   interface pointer, either a native object (whose first word is the shared
   native vtable) or a foreign one. */
enum { V_DISPATCH=9 };
/* Object ByRef views (VT_BYREF|VT_DISPATCH) are plain Automation views, as in
   VBA: they carry no class or interface, and a store through one is not
   checked. Class-dependent uses check their receiver instead.
   Array Variants carry their identity in the standard SAFEARRAY IID. */
/* A boxed UDT is an Automation VT_RECORD with its provider's own IRecordInfo.
   Only type-library records are boxed; project records never are (records.h).
   No typed BYREF or ARRAY form is supported. */
enum { V_RECORD=36 };
enum { V_ARRAY = 0x2000 };

/* Fresh scalar Variants by value; reserved fields are zero. */
inline VbaVariant box_byte(uint8_t val) {
    return (VbaVariant) { .vt = V_UI1, .value.byte = val };
}
inline VbaVariant box_integer(int16_t val) {
    return (VbaVariant) { .vt = V_I2, .value.i2 = val };
}
inline VbaVariant box_long(int32_t val) {
    return (VbaVariant) { .vt = V_I4, .value.i4 = val };
}
inline VbaVariant box_longlong(int64_t val) {
    return (VbaVariant) { .vt = V_I8, .value.i8 = val };
}
inline VbaVariant box_single(float val) {
    return (VbaVariant) { .vt = V_R4, .value.r4 = val };
}
inline VbaVariant box_double(double val) {
    return (VbaVariant) { .vt = V_R8, .value.r8 = val };
}
inline VbaVariant box_boolean(int16_t val) {
    return (VbaVariant) { .vt = V_BOOL, .value.boolean = val };
}
inline VbaVariant box_currency(int64_t val) {
    return (VbaVariant) { .vt = V_CY, .value.i8 = val };
}
inline VbaVariant box_date(double val) {
    return (VbaVariant) { .vt = V_DATE, .value.r8 = val };
}
/* The Decimal's reserved field overlays vt. */
inline VbaVariant box_decimal(VbaDecimal val) {
    val.reserved = V_DECIMAL;
    return (VbaVariant) { .decimal = val };
}

inline uint32_t vbvrt_scalar_size(uint16_t tag) {
    return tag == V_I1 ?
        1
    : tag == V_UI2 ?
        2
    : tag == V_UI4 || tag == V_INT || tag == V_UINT ?
        4
    : tag == V_UI8 ?
        8
    : tag == V_UNKNOWN ?
        (uint32_t)sizeof(void *)
    :
        0;
}

/* Integer types VBA holds and converts but does not compute with. */
inline int vbvrt_foreign_integer_tag(uint16_t tag) {
    return tag == V_I1 ||
        tag == V_UI2 ||
        tag == V_UI4 ||
        tag == V_UI8 ||
        tag == V_INT ||
        tag == V_UINT;
}

/* Fresh scalar boxes; no object evaluation or owner retirement. */
inline int32_t vbvrt_variant_box_number(
    VbaVariant *out, int32_t tag, int64_t n
) {
    VbaVariant v = {0};
    v.vt = (uint16_t)tag;
    if (tag == V_UI1) {
        v.value.byte = (uint8_t)n;
    } else if (tag == V_I2 || tag == V_BOOL) {
        v.value.i2 = (int16_t)n;
    } else if (tag == V_I4) {
        v.value.i4 = (int32_t)n;
    } else if (tag == V_CY || tag == V_I8) {
        v.value.i8 = n;
    } else {
        return 13;
    }
    *out = v;
    return 0;
}

inline int32_t vbvrt_variant_box_float(
    VbaVariant *out, int32_t tag, double n
) {
    VbaVariant v = {0};
    v.vt = (uint16_t)tag;
    if (tag == V_R4) {
        v.value.r4 = (float)n;
    } else if (tag == V_R8) {
        v.value.r8 = n;
    } else if (tag == V_DATE) {
        if (!isfinite(n) || n <= -657435.0 || n >= 2958466.0) return 6;
        v.value.r8 = n;
    } else {
        return 13;
    }
    *out = v;
    return 0;
}
/* Construct a fresh String Variant with an independent BSTR copy. Failure
   leaves out untouched; no existing owner is retired. String copies preserve
   null pointers and odd byte lengths. View copies allocate even when empty. */
int32_t vbv_variant_copy_from_string(VbaVariant *out, const VbaString *value);
int32_t vbv_variant_copy_from_string_view(
    VbaVariant *out, const VbaStringView *source
);
VBA_INTERNAL inline int vbvrt_supported_tag(uint16_t vt) {
    if(vt==V_RECORD)return 1;
    if (vt&V_ARRAY) {
        switch(vt & ~(V_ARRAY|V_BYREF)) {
        case V_UI1: case V_I2: case V_I4: case V_I8: case V_R4: case V_R8: case V_CY: case V_DATE: case V_BOOL: case V_BSTR: case V_VARIANT: case V_DISPATCH: return 1;
        default: return 0;
        }
    }
    switch (vt & ~V_BYREF) {
    case V_EMPTY: case V_NULL: case V_I2: case V_I4: case V_R4: case V_R8:
    case V_I8: case V_CY: case V_DATE: case V_DECIMAL: case V_BSTR: case V_ERROR: case V_BOOL: case V_UI1: case V_DISPATCH: return 1;
    case V_VARIANT: return vt == (V_VARIANT|V_BYREF);
    default: return 0;
    }
}

inline int vbvrt_opaque_tag(uint16_t vt) {
    uint16_t tag = vt & ~(V_BYREF | V_ARRAY);
    if (vt & V_ARRAY) {
        if (vt & V_BYREF) return 0;
        return vbvrt_scalar_size(tag) || tag == V_DECIMAL || tag == V_ERROR;
    }
    return vbvrt_scalar_size(tag) != 0;
}
inline int32_t vbvrt_opaque_error(uint16_t vt) {
    return vbvrt_foreign_integer_tag(vt & ~(V_BYREF | V_ARRAY)) ? 458 : 13;
}
/* 10 for a directly owned array whose root is locked, otherwise 0. */
int32_t vbvrt_opaque_replaceable(const VbaVariant *value);
/* TypeName: "Unknown" ("Nothing" for a NULL pointer), "Decimal()",
   "Error()" or "Unknown()" in view; 458 for the non-VBA integer types. A
   VT_BYREF value names its referenced type. */
int32_t vbvrt_opaque_type_name(VbaStringView *out, const VbaVariant *value);
/* VBA's CVErr uses FACILITY_CONTROL for nonzero unsigned error numbers. */
static inline int32_t vbvrt_error_code(int32_t status) {
    return ((uint32_t)status & UINT32_C(0xffff0000)) == UINT32_C(0x800a0000) ?
        status & 65535
    :
        status;
}

#endif
