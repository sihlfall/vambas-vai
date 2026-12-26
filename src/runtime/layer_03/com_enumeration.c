#ifdef _WIN32
#define COBJMACROS
#endif
#include "com_enumeration.h"
#include "enumeration_new.h"
#include "../layer_02/internal.h"
#include "../layer_02/declare.h"

#ifdef _WIN32
/* Outgoing view only. Native loops keep their private callback and foreign
   loops hold the original IEnumVARIANT; neither passes through this view. */
static VbaEnumerationObject *enum_owner(IEnumVARIANT *view) {
    return (VbaEnumerationObject *)((char *)view - offsetof(VbaEnumerationObject, exported));
}

static HRESULT STDMETHODCALLTYPE enum_query(IEnumVARIANT *view, REFIID iid, void **out) {
    VbaObject *object = &enum_owner(view)->object;
    return object->vtbl->query_interface(object, iid, out);
}

static ULONG STDMETHODCALLTYPE enum_retain(IEnumVARIANT *view) {
    VbaObject *object = &enum_owner(view)->object;
    return object->vtbl->add_ref(object);
}

static ULONG STDMETHODCALLTYPE enum_release(IEnumVARIANT *view) {
    VbaObject *object = &enum_owner(view)->object;
    return object->vtbl->release(object);
}

static HRESULT STDMETHODCALLTYPE enum_next(IEnumVARIANT *view, ULONG count, VARIANT *values, ULONG *fetched) {
    const VbaLocale *conversion_locale = vbvrt_com_call_locale();
    if (!values || (!fetched && count != 1)) return E_POINTER;
    if (fetched) *fetched = 0;
    VbaObject *object = &enum_owner(view)->object;
    VbaErrState saved = vbvrt_err_save();
    int32_t dll_error = vbvrt_declare_last_error();
    int32_t frame[4] = {0};
    void *previous = vbv_invocation_error_push(frame);
    vbv_object_retain(object);
    ULONG n = 0;
    int error = 0;
    while (n < count) {
        VbaVariant value = {0};
        int16_t has = 0;
        error = enumerator_next(&has, object, &value, conversion_locale);
        if (error || !has) {
            vbv_variant_clear(&value);
            break;
        }
        vbv_marshal_call_result_take((VbaVariant *)(values + n), &value);
        n++;
    }
    if (fetched) *fetched = n;
    vbv_object_clear(&object);
    vbvrt_err_restore(saved);
    vbv_invocation_error_pop(previous);
    vbvrt_declare_error_restore(dll_error);
    if (error) return error < 0 ? error : (HRESULT)(0x800a0000u | (uint32_t)error);
    return n == count ? S_OK : S_FALSE;
}

static HRESULT STDMETHODCALLTYPE enum_skip(IEnumVARIANT *view, ULONG count) {
    ULONG n = 0;
    while (n < count) {
        VARIANT value = {0};
        HRESULT hr = enum_next(view, 1, &value, NULL);
        VariantClear(&value);
        if (hr != S_OK) return hr;
        n++;
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE enum_reset(IEnumVARIANT *view) {
    (void)view;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE enum_clone(IEnumVARIANT *view, IEnumVARIANT **out) {
    (void)view;
    if (out) *out = NULL;
    return E_NOTIMPL;
}

static IEnumVARIANTVtbl enum_vtable = {
    enum_query, enum_retain, enum_release, enum_next, enum_skip, enum_reset, enum_clone
};
#endif

int32_t com_enum_query(VbaObject *object, const void *iid, void **out) {
#ifdef _WIN32
    if (object->kind != O_ENUMERATOR || !IsEqualIID((const IID *)iid, &IID_IEnumVARIANT)) return E_NOTIMPL;
    VbaEnumerationObject *iterator = (VbaEnumerationObject *)object;
    iterator->exported.vtbl = &enum_vtable;
    vbv_object_retain(object);
    *out = &iterator->exported;
    return S_OK;
#else
    (void)object;
    (void)iid;
    (void)out;
    return (int32_t)0x80004001u;
#endif
}
