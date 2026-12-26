#include "scalar.h"
#include <string.h>

extern int vbvrt_scalar_tag(uint16_t tag);

struct ExpectedVbaVariant vbvrt_scalar_borrow_resolve_ref(
    const VbaVariant *source
) {
    if (!source) return (struct ExpectedVbaVariant) { .err_code = 13 };
    if (source->vt == (V_BYREF | V_VARIANT)) {
        source = source->value.pointer;
        if (!source || source->vt == (V_BYREF | V_VARIANT)) {
            return (struct ExpectedVbaVariant) { .err_code = 13 };
        }
    }
    uint16_t tag = source->vt & ~V_BYREF;
    if (!vbvrt_scalar_tag(tag)) {
        int error = vbvrt_opaque_tag(source->vt) ?
            vbvrt_opaque_error(source->vt)
        :
            13;
        return (struct ExpectedVbaVariant) { .err_code = error };
    }
    VbaVariant value = *source;
    if (source->vt & V_BYREF) {
        if (!source->value.pointer) {
            return (struct ExpectedVbaVariant) { .err_code = 13 };
        }
        value = (VbaVariant) { .vt = tag };
        switch (tag) {
        case V_I2: case V_BOOL:
            memcpy(&value.value.i2, source->value.pointer, 2);
            break;
        case V_I4: case V_ERROR: case V_R4:
            memcpy(&value.value.i4, source->value.pointer, 4);
            break;
        case V_UI1:
            memcpy(&value.value.byte, source->value.pointer, 1);
            break;
        case V_I8: case V_R8: case V_DATE: case V_CY:
            memcpy(&value.value.r8, source->value.pointer, 8);
            break;
        case V_DECIMAL:
            memcpy(&value.decimal, source->value.pointer, 16);
            value.vt = V_DECIMAL;
            break;
        case V_BSTR:
            memcpy(&value.value.pointer, source->value.pointer, sizeof(void *));
            break;
        default:
            return (struct ExpectedVbaVariant) { .err_code = 13 };
        }
    }
    if (
        tag == V_DECIMAL && (value.decimal.scale > 28 ||
            (value.decimal.sign != 0 && value.decimal.sign != 0x80))
    ) return (struct ExpectedVbaVariant) { .err_code = 13 };
    return (struct ExpectedVbaVariant) { .value = value };
}

int scalar_copy(VbaVariant *out, const VbaVariant *source) {
    struct ExpectedVbaVariant read = vbvrt_scalar_borrow_resolve_ref(source);
    if (read.err_code) return read.err_code;
    VbaVariant value = read.value;
    if (value.vt == V_BSTR && value.value.pointer) {
        value.value.pointer = vbvrt_bstr_alloc_bytes(
            value.value.pointer, vbvrt_bstr_bytes(value.value.pointer)
        );
        if (!value.value.pointer) return 14;
    }
    *out = value;
    return 0;
}

extern inline void scalar_clear(VbaVariant *value);
