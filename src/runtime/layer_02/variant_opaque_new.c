#ifdef _WIN32
#define COBJMACROS
#endif
#include "variant_opaque_new.h"
#include "internal.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include "declare.h"
#include "errors_internal.h"
#include <windows.h>
#include <oleauto.h>
#endif

#ifndef _WIN32
static void unknown_release(void *unknown) {
    (void)unknown;
}
#else
static void unknown_release(void *unknown) {
    if (!unknown) return;
    VbaErrorGuard guard;
    vbvrt_error_enter(&guard);
    int32_t dll_error = vbvrt_declare_last_error();
    IUnknown_Release((IUnknown *)unknown);
    vbvrt_declare_error_restore(dll_error);
    vbvrt_error_leave(&guard);
}
#endif

void opaque_clear(VbaVariant *value) {
    if (vbvrt_opaque_replaceable(value)) return;
    VbaVariant old = *value;
    *value = (VbaVariant){0};
    if (old.vt & V_BYREF) return;
    if (old.vt & V_ARRAY) {
        vbvrt_array_destroy_automation_retire_variant(
            old.value.pointer, old.vt & ~V_ARRAY
        );
    } else if (old.vt == V_UNKNOWN) {
        unknown_release(old.value.pointer);
    }
}

#ifdef _WIN32
int32_t opaque_copy(VbaVariant *out, const VbaVariant *source) {
    if ((source->vt & V_BYREF) && !source->value.pointer) return 13;
    if ((source->vt & V_ARRAY) && vbvrt_sdk_allocation_fails()) return 7;
    VARIANT next;
    VariantInit(&next);
    HRESULT hr = VariantCopyInd(&next, (VARIANT *)(void *)source);
    if (FAILED(hr)) {
        (void)VariantClear(&next);
        return hr == E_OUTOFMEMORY ? 7 : hr == DISP_E_ARRAYISLOCKED ? 10 : 13;
    }
    next.wReserved1 = 0;
    next.wReserved2 = 0;
    next.wReserved3 = 0;
    memcpy(out, &next, sizeof(*out));
    return 0;
}
#else
/* The portable descriptor layout of vbvrt_array_create: an eight-byte
   prefix whose upper half holds the vartype, then the header and bounds. */
static int32_t array_copy(VbaArray **out, const VbaArray *source, uint16_t tag) {
    if (!source) {
        *out = NULL;
        return 0;
    }
    size_t count = vbvrt_array_count((VbaArray *)source);
    size_t bounds = (size_t)source->dimensions * sizeof(VbaArrayBound);
    size_t header = 8 + offsetof(VbaArray, bounds) + bounds;
    unsigned char *allocation = malloc(header);
    if (!allocation) return 7;
    memset(allocation, 0, header);
    uint32_t vartype = tag;
    memcpy(allocation + 4, &vartype, sizeof(vartype));
    VbaArray *copy = (VbaArray *)(allocation + 8);
    copy->dimensions = source->dimensions;
    copy->features = A_VARTYPE;
    copy->element_size = source->element_size;
    memcpy(copy->bounds, source->bounds, bounds);
    size_t bytes = count * source->element_size;
    if (bytes) {
        copy->data = malloc(bytes);
        if (!copy->data) {
            free(allocation);
            return 7;
        }
        memcpy(copy->data, source->data, bytes);
    }
    *out = copy;
    return 0;
}

int32_t opaque_copy(VbaVariant *out, const VbaVariant *source) {
    uint16_t tag = source->vt & ~V_BYREF;
    if (tag & V_ARRAY) {
        VbaArray *copy = NULL;
        int32_t error = array_copy(&copy, source->value.pointer, tag & ~V_ARRAY);
        if (error) return error;
        *out = (VbaVariant){.vt = tag, .value.pointer = copy};
        return 0;
    }
    VbaVariant next = {.vt = tag};
    if (source->vt & V_BYREF) {
        if (!source->value.pointer) return 13;
        memcpy(&next.value, source->value.pointer, vbvrt_scalar_size(tag));
    } else {
        memcpy(&next.value, &source->value, vbvrt_scalar_size(tag));
    }
    *out = next;
    return 0;
}
#endif
