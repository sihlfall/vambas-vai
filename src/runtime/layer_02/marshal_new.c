#include "marshal_new.h"
#include "../layer_00/ansi.h"
#include "declare.h"
#include "errors_internal.h"
#include <string.h>

typedef struct {
    VbaErrState state;
    int32_t error[4];
    void *previous;
    int32_t dll_error;
} MarshalScope;
_Static_assert(sizeof(MarshalScope) <= sizeof(VbaMarshalScope), "marshal scope storage");

void vbv_marshal_scope_enter(VbaMarshalScope *scope) {
    MarshalScope *saved = (MarshalScope *)scope;
    saved->state = vbvrt_err_save();
    saved->dll_error = vbvrt_declare_last_error();
    memset(saved->error, 0, sizeof(saved->error));
    saved->previous = vbv_invocation_error_push(saved->error);
}

void vbv_marshal_scope_leave(VbaMarshalScope *scope) {
    MarshalScope *saved = (MarshalScope *)scope;
    vbvrt_err_restore(saved->state);
    vbv_invocation_error_pop(saved->previous);
    vbvrt_declare_error_restore(saved->dll_error);
}

void vbv_marshal_borrow_variant_header(
    VbaBorrowedVariantHeader *out, const VbaVariant *source
) {
    memmove(&out->value, source, sizeof(*source));
}

int32_t vbv_marshal_require_unlocked(VbaArray *const *source) {
    const VbaArray *array = *source;
    return array && array->locks ? 10 : 0;
}

#ifdef _WIN32
_Static_assert(
    sizeof(VbaVariant) == sizeof(VARIANT) &&
    offsetof(VbaVariant, value) == offsetof(VARIANT, llVal),
    "Automation marshal layout"
);

typedef struct {
    VbaErrorGuard invocation;
    int32_t dll_error;
} MarshalGuard;

static void marshal_enter(MarshalGuard *guard) {
    guard->dll_error = vbvrt_declare_last_error();
    vbvrt_error_enter(&guard->invocation);
}

static void marshal_leave(const MarshalGuard *guard) {
    vbvrt_declare_error_restore(guard->dll_error);
    vbvrt_error_leave(&guard->invocation);
}

static HRESULT variant_import(VbaVariant *out, const VbaVariant *source) {
    if (source->vt == V_RECORD) {
        return com_record_value_import(out, (const VARIANT *)source);
    }
    if (
        ((source->vt & V_ARRAY) && source->value.pointer) ||
        (source->vt == V_BSTR && source->value.pointer)
    ) {
        if (vbvrt_sdk_allocation_fails()) return E_OUTOFMEMORY;
    }
    VARIANT value = {0};
    HRESULT hr = VariantCopy(&value, (VARIANT *)source);
    if (FAILED(hr)) {
        (void)VariantClear(&value);
        return hr;
    }
    memcpy(out, &value, sizeof(*out));
    return hr;
}

/* This admission profile belongs to type-library default-value export, not to
   copying incoming Variant payloads or binding declared array references. */
int vbvrt_marshal_automation_scalar(uint16_t tag) {
    switch (tag) {
    case VT_EMPTY: case VT_NULL: case VT_I2: case VT_I4: case VT_UI1:
    case VT_R4: case VT_R8: case VT_CY: case VT_DATE: case VT_BSTR:
    case VT_ERROR: case VT_BOOL: case VT_DECIMAL:
        return 1;
    default:
        return 0;
    }
}

int vbvrt_marshal_automation_array(uint16_t tag) {
    if (!(tag & VT_ARRAY)) return 0;
    switch (tag & ~VT_ARRAY) {
    case VT_UI1: case VT_I2: case VT_I4: case VT_R4: case VT_R8:
    case VT_CY: case VT_DATE: case VT_BOOL: case VT_BSTR: case VT_VARIANT:
        return 1;
    default:
        return 0;
    }
}

static HRESULT automation_array_validate(SAFEARRAY *array, uint16_t tag) {
    if (!array) return S_OK;
    unsigned storage = FADF_AUTO | FADF_STATIC | FADF_EMBEDDED | FADF_FIXEDSIZE;
    if ((array->fFeatures & storage) || array->cLocks) return DISP_E_ARRAYISLOCKED;
    unsigned allowed = FADF_HAVEVARTYPE | FADF_BSTR | FADF_VARIANT | A_CREATEVECTOR;
    if (array->fFeatures & ~allowed) return DISP_E_BADVARTYPE;
    uint16_t element = tag & ~VT_ARRAY;
    VARTYPE actual = VT_EMPTY;
    if (!array->cDims || array->cDims > 60) return DISP_E_TYPEMISMATCH;
    HRESULT hr = SafeArrayGetVartype(array, &actual);
    if (FAILED(hr)) return DISP_E_TYPEMISMATCH;
    if (actual != element) return DISP_E_TYPEMISMATCH;
    if (array->cbElements != vbvrt_array_element_size(element)) {
        return DISP_E_TYPEMISMATCH;
    }
    unsigned managed = array->fFeatures & (FADF_BSTR | FADF_VARIANT);
    unsigned expected = element == VT_BSTR ?
        FADF_BSTR
    : element == VT_VARIANT ?
        FADF_VARIANT
    :
        0;
    if (managed != expected) return DISP_E_BADVARTYPE;
    size_t count = 1;
    for (UINT i = 0; i < array->cDims; i++) {
        SAFEARRAYBOUND bound = array->rgsabound[i];
        int64_t upper = (int64_t)bound.lLbound + (int64_t)bound.cElements - 1;
        if (upper < INT32_MIN || upper > INT32_MAX) return DISP_E_OVERFLOW;
        if (bound.cElements && count > SIZE_MAX / bound.cElements) return E_OUTOFMEMORY;
        count *= bound.cElements;
    }
    if (count > SIZE_MAX / array->cbElements) return E_OUTOFMEMORY;
    if (count && !array->pvData) return E_INVALIDARG;
    if (element == VT_VARIANT) {
        VARIANT *values = NULL;
        hr = SafeArrayAccessData(array, (void **)&values);
        if (FAILED(hr)) return hr;
        for (size_t i = 0; i < count; i++) {
            if (!vbvrt_marshal_automation_scalar(V_VT(values + i))) {
                hr = DISP_E_BADVARTYPE;
                break;
            }
        }
        HRESULT unlock = SafeArrayUnaccessData(array);
        if (SUCCEEDED(hr)) hr = unlock;
        return hr;
    }
    return S_OK;
}
static HRESULT array_export(SAFEARRAY **out, VbaArray *array, uint16_t tag) {
    HRESULT hr = automation_array_validate((SAFEARRAY *)array, tag);
    if (FAILED(hr)) return hr;
    if (!array) {
        *out = NULL;
        return S_OK;
    }
    return SafeArrayCopy((SAFEARRAY *)array, out);
}
HRESULT vbvrt_marshal_automation_array_copy(
    SAFEARRAY **out, SAFEARRAY *source, uint16_t tag
) {
    if (!out) return E_POINTER;
    if (!vbvrt_marshal_automation_array(tag)) return DISP_E_BADVARTYPE;
    return array_export(out, (VbaArray *)source, tag);
}

#endif

int32_t vbv_marshal_encode_ansi(
    void **out, const VbaStringView *source, uint32_t codepage
) {
#ifdef _WIN32
    MarshalGuard guard;
    marshal_enter(&guard);
    void *bytes = NULL;
    int32_t error = vbvrt_ansi_encode(&bytes, source, codepage);
    marshal_leave(&guard);
    if (error) return error;
    *out = bytes;
    return 0;
#else
    (void)out;
    (void)source;
    (void)codepage;
    return 453;
#endif
}

int32_t vbv_marshal_decode_ansi(
    VbaString *out, const void *source, uint32_t codepage
) {
#ifdef _WIN32
    MarshalGuard guard;
    marshal_enter(&guard);
    VbaString text = {0};
    int32_t error = vbvrt_ansi_decode(&text, source, codepage);
    marshal_leave(&guard);
    if (error) return error;
    *out = text;
    return 0;
#else
    (void)out;
    (void)source;
    (void)codepage;
    return 453;
#endif
}

int32_t vbv_marshal_variant_import(VbaVariant *out, const VbaVariant *source) {
    /* References remain borrowed after the receiver's one-level dereference.
       DECIMAL contents and a NULL BSTR need no SDK operation or validation. */
    if (
        (source->vt & V_BYREF) || source->vt == V_DECIMAL ||
        (source->vt == V_BSTR && !source->value.pointer)
    ) {
        *out = *source;
        return 0;
    }
#ifdef _WIN32
    MarshalGuard guard;
    marshal_enter(&guard);
    VbaVariant value = {0};
    HRESULT hr = variant_import(&value, source);
    marshal_leave(&guard);
    if (FAILED(hr)) return hr;
    *out = value;
    return hr;
#else
    int error = vbv_variant_load(out, source);
    if (!error) return 0;
    if (error == 7 || error == 14) return (int32_t)0x8007000eu;
    return error == 10 ? (int32_t)0x8002000du : (int32_t)0x80020005u;
#endif
}

#ifdef _WIN32
int32_t marshal_variant_export(VbaVariant *out, const VbaVariant *source) {
    if (source->vt == V_BSTR && !source->value.pointer) {
        *out = *source;
        return S_OK;
    }
    MarshalGuard guard;
    marshal_enter(&guard);
    VARIANT value = {0};
    HRESULT hr;
    if (source->vt & V_BYREF) {
        hr = VariantCopyInd(&value, (VARIANT *)source);
    } else {
        hr = VariantCopy(&value, (VARIANT *)source);
    }
    if (FAILED(hr)) {
        (void)VariantClear(&value);
    }
    marshal_leave(&guard);
    if (FAILED(hr)) return hr;
    memcpy(out, &value, sizeof(*out));
    return hr;
}
#endif

int32_t vbv_marshal_array_input_check(VbaArray *array, uint16_t element) {
    if (!array) return 0;
#ifdef _WIN32
    VARTYPE actual = VT_EMPTY;
    HRESULT hr = SafeArrayGetVartype((SAFEARRAY *)array, &actual);
    if (FAILED(hr)) return DISP_E_TYPEMISMATCH;
#else
    uint32_t actual = array->features & A_RECORD ? 36 :
        array->features & A_HAVEIID ? (array->features & A_DISPATCH ? V_DISPATCH : 13) :
        array->features & A_VARIANT ? V_VARIANT :
        array->features & A_BSTR ? V_BSTR :
        array->features & A_DISPATCH ? V_DISPATCH : 0;
    if (!actual && (array->features & A_VARTYPE)) {
        memcpy(&actual, (const unsigned char *)array - 4, sizeof(actual));
    }
    if (!actual) return 0;
#endif
    return actual == element ? 0 : (int32_t)0x80020005u;
}

int32_t vbv_marshal_array_reader(
    VbaArrayReader *out, VbaArray **source, VbaArray *const *binding, uint16_t tag
) {
#ifdef _WIN32
    MarshalGuard guard;
    marshal_enter(&guard);
    VbaArrayReader next = {.value = *source};
    VbaArray *actual = *binding;
    int32_t error = 0;
    if (next.value && actual && (actual->features & (A_FIXED | A_BORROWED_STORAGE))) {
        SAFEARRAY *reader = NULL;
        HRESULT hr = SafeArrayAllocDescriptorEx(tag, next.value->dimensions, &reader);
        if (FAILED(hr)) {
            error = hr == E_OUTOFMEMORY ? 7 : 13;
        } else {
            size_t bytes = offsetof(VbaArray, bounds) +
                (size_t)next.value->dimensions * sizeof(VbaArrayBound);
            memcpy(reader, next.value, bytes);
            reader->fFeatures |= FADF_STATIC | FADF_FIXEDSIZE;
            next.owner = next.value;
            next.reader = (VbaArray *)reader;
            next.value = next.reader;
        }
    }
    if (!error) {
        *source = NULL;
        *out = next;
    }
    marshal_leave(&guard);
    return error;
#else
    (void)out;
    (void)source;
    (void)binding;
    (void)tag;
    return 453;
#endif
}

void vbv_marshal_array_reader_clear(VbaArrayReader *value) {
    VbaArrayReader owned = *value;
    *value = (VbaArrayReader){0};
#ifdef _WIN32
    MarshalGuard guard;
    marshal_enter(&guard);
    if (owned.owner) {
        if (owned.value == owned.reader && owned.reader->data == owned.owner->data) {
            owned.reader->locks = 0;
            (void)SafeArrayDestroyDescriptor((SAFEARRAY *)owned.reader);
            owned.value = NULL;
        }
        (void)SafeArrayDestroy((SAFEARRAY *)owned.owner);
    }
    if (owned.value) (void)SafeArrayDestroy((SAFEARRAY *)owned.value);
    marshal_leave(&guard);
#else
    (void)owned;
#endif
}
