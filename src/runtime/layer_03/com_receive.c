#ifdef _WIN32
#define COBJMACROS
#endif
#include "com_receive.h"
#include "com_dispatch.h"
#include "com_call.h"
#include "com_send.h"
#include "../layer_02/declare.h"
#include "../layer_02/errors_internal.h"
#include <string.h>

/* HRESULTs also used by the portable operations. */
enum {
    RECEIVE_TYPE_MISMATCH = (int32_t)0x80020005u,
    RECEIVE_BAD_VARTYPE = (int32_t)0x80020008u,
    RECEIVE_PARAM_NOT_FOUND = (int32_t)0x80020004u,
    RECEIVE_PARAM_NOT_OPTIONAL = (int32_t)0x8002000Fu,
    RECEIVE_INVALID_ARGUMENT = (int32_t)0x80070057u,
    RECEIVE_NOT_IMPLEMENTED = (int32_t)0x80004001u
};

static size_t pointee_size(uint16_t tag) {
    switch (tag) {
    case V_I1: case V_UI1:
        return 1;
    case V_I2: case V_BOOL: case V_UI2:
        return 2;
    case V_I4: case V_R4: case V_ERROR: case V_UI4: case V_INT: case V_UINT:
        return 4;
    case V_R8: case V_DATE: case V_CY: case V_I8: case V_UI8:
        return 8;
    case V_BSTR: case V_DISPATCH: case V_UNKNOWN:
        return sizeof(void *);
    }
    return tag & V_ARRAY ? sizeof(void *) : 0;
}

int32_t vbv_marshal_variant_indirect(
    VbaBorrowedVariantHeader *out, const VbaVariant *source
) {
    if (!(source->vt & V_BYREF)) {
        out->value = *source;
        return 0;
    }
    if (!source->value.pointer) return RECEIVE_TYPE_MISMATCH;
    uint16_t tag = source->vt & ~V_BYREF;
    VbaVariant next = {.vt = tag};
    if (tag == V_VARIANT) {
        next = *(const VbaVariant *)source->value.pointer;
    } else if (tag == V_DECIMAL) {
        memcpy(&next.decimal, source->value.pointer, sizeof(next.decimal));
        next.vt = V_DECIMAL;
    } else {
        size_t size = pointee_size(tag);
        if (!size) return RECEIVE_BAD_VARTYPE;
        memcpy(&next.value, source->value.pointer, size);
    }
    out->value = next;
    return 0;
}

static VbaVariant unsigned_decimal(uint64_t number) {
    VbaVariant value = {.vt = V_DECIMAL};
    value.decimal.lo = number;
    return value;
}

int32_t vbv_marshal_variant_scalar_source(VbaBorrowedVariantHeader *value) {
    VbaVariant v = value->value;
    if (v.vt & V_BYREF) return RECEIVE_INVALID_ARGUMENT;
    if (
        v.vt == V_DECIMAL &&
        (v.decimal.scale > 28 || (v.decimal.sign != 0 && v.decimal.sign != 0x80))
    ) return RECEIVE_INVALID_ARGUMENT;
    if (v.vt == V_ERROR && v.value.i4 == RECEIVE_PARAM_NOT_FOUND) {
        return RECEIVE_PARAM_NOT_OPTIONAL;
    }
    switch (v.vt) {
    case V_I1:
        value->value = (VbaVariant){.vt = V_I2, .value.i2 = (int8_t)v.value.byte};
        break;
    case V_UI2: {
        uint16_t number;
        memcpy(&number, &v.value, sizeof(number));
        value->value = (VbaVariant){.vt = V_I4, .value.i4 = number};
        break;
    }
    case V_INT:
        value->value = (VbaVariant){.vt = V_I4, .value.i4 = v.value.i4};
        break;
    case V_UI4: case V_UINT:
        value->value = unsigned_decimal((uint32_t)v.value.i4);
        break;
    case V_UI8:
        value->value = unsigned_decimal((uint64_t)v.value.i8);
        break;
    }
    return 0;
}

#ifdef _WIN32
typedef struct {
    VbaErrorGuard invocation;
    int32_t dll_error;
} ReceiveGuard;

static void receive_enter(ReceiveGuard *guard) {
    guard->dll_error = vbvrt_declare_last_error();
    vbvrt_error_enter(&guard->invocation);
}

static void receive_leave(const ReceiveGuard *guard) {
    vbvrt_declare_error_restore(guard->dll_error);
    vbvrt_error_leave(&guard->invocation);
}

#endif

int32_t vbv_marshal_dispatch_import(VbaObject **out, void *source) {
#ifdef _WIN32
    ReceiveGuard guard;
    receive_enter(&guard);
    IUnknown *value = source;
    IUnknown_AddRef(value);
    HRESULT status = vbv_com_dispatch_import(out, value);
    IUnknown_Release(value);
    receive_leave(&guard);
#else
    int32_t status = vbv_com_dispatch_import(out, source);
#endif
    return status == (int32_t)0x80004002u ? RECEIVE_TYPE_MISMATCH : status;
}

int32_t vbv_marshal_interface_query(void **out, void *source, const uint8_t *iid) {
#ifdef _WIN32
    if (!source) {
        *out = NULL;
        return S_OK;
    }
    ReceiveGuard guard;
    receive_enter(&guard);
    IUnknown *value = source;
    IUnknown_AddRef(value);
    void *next = NULL;
    HRESULT hr = IUnknown_QueryInterface(value, (const IID *)iid, &next);
    IUnknown_Release(value);
    if (FAILED(hr) && next) IUnknown_Release((IUnknown *)next);
    receive_leave(&guard);
    if (hr == E_NOINTERFACE) return DISP_E_TYPEMISMATCH;
    if (FAILED(hr)) return hr;
    *out = next;
    return S_OK;
#else
    if (!source) {
        *out = NULL;
        return 0;
    }
    int32_t hr = vbv_marshal_call_query(out, source, iid);
    return hr == (int32_t)0x80004002u ? RECEIVE_TYPE_MISMATCH : hr;
#endif
}

void vbv_marshal_interface_publish(void **actual, void **owned) {
    void *next = *owned;
    *owned = NULL;
    VbaObject *old = *actual;
    *actual = next;
#ifdef _WIN32
    ReceiveGuard guard;
    receive_enter(&guard);
#endif
    vbv_object_clear(&old);
#ifdef _WIN32
    receive_leave(&guard);
#endif
}
