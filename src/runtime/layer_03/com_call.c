#ifdef _WIN32
#define COBJMACROS
#endif
#include "com_call.h"
#include "com_public.h"
#include "com_receive.h"
#include "events.h"
#include "../layer_02/declare.h"
#include "../layer_02/errors.h"
#include "../layer_02/internal.h"
#include <stdlib.h>
#include <string.h>

_Static_assert(
    sizeof(VbaComCallException) == VBA_ABI_LAYOUT(64, 32, 32) &&
    sizeof(VbaComCallOrigin) == VBA_ABI_LAYOUT(16, 8, 8),
    "CALL exception layout"
);

#ifdef _WIN32
_Static_assert(
    sizeof(VbaComCallException) == sizeof(EXCEPINFO) &&
    offsetof(VbaComCallException, source) == offsetof(EXCEPINFO, bstrSource) &&
    offsetof(VbaComCallException, help_context) == offsetof(EXCEPINFO, dwHelpContext) &&
    offsetof(VbaComCallException, deferred) == offsetof(EXCEPINFO, pfnDeferredFillIn) &&
    offsetof(VbaComCallException, status) == offsetof(EXCEPINFO, scode),
    "CALL EXCEPINFO ABI"
);

#endif

static _Thread_local const void *call_site;
static _Thread_local const VbaComLocaleScope *locale_scope;

void vbvrt_com_locale_enter(VbaComLocaleScope *scope, const VbaLocale *locale) {
    *scope = (VbaComLocaleScope) { .previous = locale_scope, .locale = locale };
    locale_scope = scope;
}

void vbvrt_com_locale_leave(const VbaComLocaleScope *scope) {
    locale_scope = scope->previous;
}

const VbaLocale *vbvrt_com_call_locale(void) {
    return locale_scope ? locale_scope->locale : vbvrt_locale_host();
}

const void *marshal_call_site(void) {
    return call_site;
}

enum {
    CALL_UNKNOWN_NAME = (int32_t)0x80020006u,
    CALL_BAD_COUNT = (int32_t)0x8002000eu,
    CALL_NOT_A_COLLECTION = (int32_t)0x80020011u,
    CALL_EXCEPTION = (int32_t)0x80020009u
};

int32_t vbv_marshal_call_query(void **out, void *source, const uint8_t *iid) {
    VbaComCallGuard guard;
    com_call_enter(&guard);
    VbaObject *object = source;
    void *next = NULL;
    int32_t hr = object->vtbl->query_interface(object, iid, &next);
    if (hr < 0 && next) {
        VbaObject *owned = next;
        owned->vtbl->release(owned);
    }
    com_call_leave(&guard);
    if (hr < 0) return hr;
    *out = next;
    return hr;
}

void vbv_marshal_call_retain(VbaObject *view) {
    VbaComCallGuard guard;
    com_call_enter(&guard);
    vbv_object_retain(view);
    com_call_leave(&guard);
}

int32_t vbv_marshal_call_declared(void **out, VbaObject *source, const uint8_t *iid) {
    if (com_event_type(source)) return vbv_marshal_call_query(out, source, iid);
    vbv_marshal_call_retain(source);
    *out = source;
    return 0;
}

int32_t vbv_marshal_call_names(
    void *dispatch, const uint16_t *const *names, uint32_t count, int32_t *ids
) {
    static const uint8_t iid_null[16] = {0};
    VbaComCallGuard guard;
    com_call_enter(&guard);
    VbaObject *object = dispatch;
    int32_t hr = object->vtbl->ids_of_names(
        object, iid_null, (uint16_t **)names, count, 1033, ids
    );
    com_call_leave(&guard);
    return hr;
}

static int32_t call_invoke(
    void *dispatch, int32_t member, uint16_t flags,
    VbaBorrowedVariantHeader *arguments, uint32_t count, const int32_t *named,
    uint32_t named_count, VbaVariant *result, VbaComCallException *exception,
    uint32_t *bad, const VbaLocale *conversion_locale
) {
    static const uint8_t iid_null[16] = {0};
    VbaComCallParameters params = {
        .arguments = count ? arguments : NULL,
        .named = named_count ? named : NULL,
        .count = count,
        .named_count = named_count
    };
    *exception = (VbaComCallException){0};
    if (result) *result = (VbaVariant){0};
    VbaComCallGuard guard;
    com_call_enter(&guard);
    VbaObject *object = dispatch;
    const void *previous_site = call_site;
    call_site = guard.previous;
    VbaComLocaleScope scope;
    vbvrt_com_locale_enter(&scope, conversion_locale);
    int32_t hr = object->vtbl->invoke(
        object, member, iid_null, 1033, flags, &params, result, exception, bad
    );
    vbvrt_com_locale_leave(&scope);
    call_site = previous_site;
    com_call_leave(&guard);
    return hr;
}

/* VB6 assigns o.F(1) = x to the default member of the object that a function
   F returns. Without the parentheses, o.F = x fails. */
static int32_t let_result(
    void *dispatch, int32_t member, VbaBorrowedVariantHeader *arguments, uint32_t count,
    const int32_t *named, uint32_t named_count, VbaComCallException *exception,
    uint32_t *bad, const VbaLocale *conversion_locale
) {
    VbaVariant value = {0};
    int32_t hr = call_invoke(
        dispatch, member, I_METHOD | I_GET, arguments + 1, count - 1, named + 1,
        named_count - 1, &value, exception, bad, conversion_locale
    );
    if (hr < 0) return hr;
    if (value.vt != V_DISPATCH) {
        hr = CALL_NOT_A_COLLECTION;
    } else if (!value.value.pointer) {
        hr = (int32_t)0x800a005bu;
    } else {
        hr = call_invoke(
            value.value.pointer, 0, I_LET, arguments, 1, named, 1, NULL, exception, bad,
            conversion_locale
        );
    }
    (void)vbv_marshal_call_result_clear(&value);
    return hr;
}

int32_t vbv_marshal_call_invoke(
    void *dispatch, int32_t member, uint16_t flags,
    VbaBorrowedVariantHeader *arguments, uint32_t count, const int32_t *named,
    uint32_t named_count, VbaVariant *result, VbaComCallException *exception,
    uint32_t *bad, const VbaLocale *conversion_locale
) {
    int32_t hr = call_invoke(
        dispatch, member, flags & 15, arguments, count, named, named_count, result,
        exception, bad, conversion_locale
    );
    if (hr != CALL_BAD_COUNT || !(flags & I_PARENTHESES) || !(flags & I_LET)) return hr;
    return let_result(
        dispatch, member, arguments, count, named, named_count, exception, bad,
        conversion_locale
    );
}

int32_t marshal_call_status(int32_t hresult) {
    if (hresult >= 0) return 0;
    uint32_t hr = (uint32_t)hresult;
    if ((hr & UINT32_C(0xffff0000)) == UINT32_C(0x800a0000)) return hr & 0xffff;
    switch (hr) {
    case 0x80020001: case 0x80020003: case 0x80020006:
        return 438;
    case 0x80020005: case 0x80028ca0:
        return 13;
    case 0x80020004:
        return 448;
    case 0x8002000e:
        return 450;
    case 0x8002000f:
        return 449;
    case 0x80020007:
        return 446;
    case 0x8002000a:
        return 6;
    case 0x80020008:
        return 458;
    case 0x8002000d:
        return 10;
    case 0x80020011:
        return 451;
    case 0x8002000b:
        return 9;
    case 0x80020012:
        return 11;
    case 0x8002000c:
        return 447;
    case 0x8007000e:
        return 7;
    case 0x80004002:
        return 430;
    case 0x80070057:
        return 5;
    case 0x80004001:
        return 445;
    case 0x80070005:
        return 70;
    case 0x80020009:
        return 440;
    }
    return hresult;
}

int32_t marshal_call_name_status(int32_t hresult, int32_t member) {
    if (hresult == CALL_UNKNOWN_NAME && member != -1) return 448;
    return marshal_call_status(hresult);
}

static VbaString call_description(int32_t status) {
    if (status < 0) return VBA_STATIC_STRING("Automation error");
    /* Obtain the native default text without inheriting a previous Err's
       custom description for the same number. capture uses immutable text. */
    VbaErrState saved = vbvrt_err_save();
    vbv_err_capture(status, NULL);
    VbaString text = vbvrt_err_description(status);
    vbvrt_err_restore(saved);
    return text;
}

static int32_t com_publish_failure(
    int32_t status, const VbaComCallException *details, const VbaComCallOrigin *origin
) {
    int32_t dll_error = vbvrt_declare_last_error();
    VbaString native_source = origin ? origin->source : (VbaString){0};
    VbaString native_help = origin && origin->help_file.data ? origin->help_file :
        VBA_STATIC_STRING("VbLR6.chm");
    int supplied = details && details->description.data;
    VbaString source = details && details->source.data ? details->source : native_source;
    VbaString description = supplied ? details->description : call_description(status);
    VbaString help = supplied ? details->help_file : native_help;
    uint32_t help_number = status > 0 && status <= UINT16_MAX ? (uint32_t)status : 440;
    VbaErrState next = {
        .number = status, .last_raised = status,
        .help_context = supplied ? (int32_t)details->help_context : (int32_t)(1000000 + help_number)
    };
    if (!details || (
        !details->source.data && !details->description.data && !details->help_file.data
    )) {
        /* Default resources and the project origin are immutable. Keep them
           borrowed, as vbv_err_capture does, so publishing an ordinary error
           neither allocates nor replaces it with another allocation failure. */
        next.source = source;
        next.description = description;
        next.help_file = help;
        vbvrt_err_restore(next);
        vbvrt_declare_error_restore(dll_error);
        return status;
    }
    int error = vbvrt_string_copy_construct(&next.source, &source);
    if (error) goto failure;
    error = vbvrt_string_copy_construct(&next.description, &description);
    if (error) goto failure;
    error = vbvrt_string_copy_construct(&next.help_file, &help);
    if (error) goto failure;
    error = vbvrt_err_commit(&next);
    if (error) goto failure;
    vbvrt_declare_error_restore(dll_error);
    return status;
failure:
    vbvrt_string_drop(next.source);
    vbvrt_string_drop(next.description);
    vbvrt_string_drop(next.help_file);
    vbv_err_capture(7, origin ? &origin->source : NULL);
    vbvrt_declare_error_restore(dll_error);
    return 7;
}

int32_t vbv_marshal_call_name_failure(
    int32_t hresult, int32_t member, const VbaComCallOrigin *origin
) {
    int32_t status = marshal_call_name_status(hresult, member);
    if (!status) return 0;
    return com_publish_failure(status, NULL, origin);
}

int32_t vbv_marshal_call_failure(
    void *target, int32_t hresult, const VbaComCallException *exception,
    const VbaComCallOrigin *origin
) {
    int32_t status = marshal_call_status(hresult);
    if (!status) return 0;
    const VbaComCallException *details = hresult == CALL_EXCEPTION ? exception : NULL;
    if (details && (details->deferred || (!details->status && !details->code))) {
        details = NULL;
    }
    if (details) {
        if (details->status) {
            status = details->status < 0 ?
                marshal_call_status(details->status) : details->status;
        } else if (details->code) {
            status = details->code;
        }
    }
    if (!status) return 0;
#ifdef _WIN32
    if (target && status < 0 && (!details || !details->description.data)) {
        VbaComCallGuard guard;
        com_call_enter(&guard);
        ITypeInfo *info = NULL;
        (void)IDispatch_GetTypeInfo((IDispatch *)target, 0, 1033, &info);
        if (info) ITypeInfo_Release(info);
        com_call_leave(&guard);
    }
#else
    (void)target;
#endif
    return com_publish_failure(status, details, origin);
}

void vbv_marshal_call_result_take(VbaVariant *out, VbaVariant *owned) {
    vbv_marshal_result_publish(out, owned);
}

int32_t vbv_marshal_call_result_clear(VbaVariant *owned) {
    if ((owned->vt & (V_ARRAY | V_BYREF)) == V_ARRAY) {
        const VbaArray *array = owned->value.pointer;
        if (array && array->locks) return (int32_t)0x8002000du;
    }
    VbaVariant old = *owned;
    *owned = (VbaVariant){0};
    VbaComCallGuard guard;
    com_call_enter(&guard);
#ifdef _WIN32
    int32_t hr = VariantClear((VARIANT *)&old);
#else
    vbv_variant_clear(&old);
    int32_t hr = old.vt == V_EMPTY ? 0 : (int32_t)0x8002000du;
#endif
    com_call_leave(&guard);
    return hr;
}

void vbv_marshal_call_exception_clear(VbaComCallException *exception) {
    VbaComCallException old = *exception;
    *exception = (VbaComCallException){0};
    vbv_bstr_free(old.source.data);
    vbv_bstr_free(old.description.data);
    vbv_bstr_free(old.help_file.data);
}

int32_t vbv_marshal_call_variant_slot_ref(VbaVariantSlotRef *out, VbaVariant *slot) {
    VbaComCallGuard guard;
    com_call_enter(&guard);
    int error = vbv_marshal_variant_slot_ref(out, slot);
    com_call_leave(&guard);
    if (error) return error;
    if (out->form != VBA_SLOT_VARIANT) out->argument = out->header;
    return 0;
}

/* CallByName and runtime default-member applications have a dynamic argument
   vector. Compose the same leaves here; ordinary compiled sites build their
   headers, ordering and publications in semantic IR. */
static uint16_t *wide_name(const char *text) {
    size_t length = strlen(text);
    if (length > SIZE_MAX / sizeof(uint16_t) - 1) return NULL;
    uint16_t *wide = malloc((length + 1) * sizeof(*wide));
    if (!wide) return NULL;
    size_t at = 0;
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        uint32_t code = *p++;
        unsigned n = code < 0x80 ? 0 : code < 0xe0 ? 1 : code < 0xf0 ? 2 : 3;
        if (n) code &= (1u << (6 - n)) - 1;
        for (unsigned i = 0; i < n; i++) {
            if ((*p & 0xc0) != 0x80) {
                free(wide);
                return NULL;
            }
            code = (code << 6) | (*p++ & 63);
        }
        if (code > 0xffff) {
            wide[at++] = (uint16_t)(0xd800 + ((code - 0x10000) >> 10));
            wide[at++] = (uint16_t)(0xdc00 + ((code - 0x10000) & 1023));
        } else wide[at++] = (uint16_t)code;
    }
    wide[at] = 0;
    return wide;
}

int32_t com_call_dynamic(
    VbaVariant *out, VbaObject *object, const char *member, int32_t flags,
    int32_t count, const VbaInvokeArg *actual, int32_t argument_error,
    const VbaLocale *conversion_locale
) {
    static const uint8_t iid[16] = {0, 4, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46};
    if (!object) return 91;
    if (count < 0 || (count && !actual)) return 5;
    size_t capacity = (size_t)count + 1;
    if (capacity > SIZE_MAX / sizeof(VbaVariantSlotRef)) return 7;
    /* Default members nest through this frame, so it stays small. */
    enum { LOCAL_CAPACITY = 4 };
    VbaVariantSlotRef local_views[LOCAL_CAPACITY];
    VbaBorrowedVariantHeader local_headers[LOCAL_CAPACITY];
    uint16_t *local_names[LOCAL_CAPACITY];
    int32_t local_ids[LOCAL_CAPACITY], local_named[LOCAL_CAPACITY];
    int heap = capacity > LOCAL_CAPACITY;
    VbaVariantSlotRef *views = heap ? malloc(capacity * sizeof(*views)) : local_views;
    VbaBorrowedVariantHeader *headers = heap ? malloc(capacity * sizeof(*headers)) : local_headers;
    uint16_t **names = heap ? malloc(capacity * sizeof(*names)) : local_names;
    int32_t *ids = heap ? malloc(capacity * sizeof(*ids)) : local_ids;
    int32_t *named = heap ? malloc(capacity * sizeof(*named)) : local_named;
    void *dispatch = NULL;
    VbaVariant result = {0};
    VbaComCallException exception = {0};
    if (views) memset(views, 0, capacity * sizeof(*views));
    if (names) memset(names, 0, capacity * sizeof(*names));
    int error = 0, captured = 0;
    uint32_t prepared = 0, n_names = 1, n_named = 0;
    if (!views || !headers || !names || !ids || !named) {
        error = 7;
        goto cleanup;
    }
    if (*member) {
        names[0] = wide_name(member);
        if (!names[0]) {
            error = 7;
            goto cleanup;
        }
    }
    for (int32_t i = 0; i < count; i++) {
        if (actual[i].name && *actual[i].name && actual[i].name[0] != '\1') {
            names[n_names] = wide_name(actual[i].name);
            if (!names[n_names++]) {
                error = 7;
                goto cleanup;
            }
        }
    }
    int32_t hr = vbv_marshal_call_query(&dispatch, object, iid);
    error = vbv_marshal_call_failure(NULL, hr, NULL, NULL);
    if (error) {
        captured = 1;
        goto cleanup;
    }
    for (uint32_t i = 0; i < n_names; i++) ids[i] = -1;
    int32_t id = 0;
    if (*member) {
        hr = vbv_marshal_call_names(dispatch, (const uint16_t *const *)names, n_names, ids);
        error = vbv_marshal_call_name_failure(hr, ids[0], NULL);
        if (error) {
            captured = 1;
            goto cleanup;
        }
        id = ids[0];
    }
    for (int32_t i = 0; i < count; i++) {
        VbaVariant *source = (VbaVariant *)&actual[i].value;
        if (source->vt & V_BYREF) {
            error = vbv_marshal_call_variant_slot_ref(views + i, source);
            if (error) goto cleanup;
        } else {
            views[i].argument = *source;
            if (source->vt != V_DECIMAL) {
                views[i].argument.reserved1 = 0;
                views[i].argument.reserved2 = 0;
                views[i].argument.reserved3 = 0;
            }
        }
        prepared++;
    }
    uint32_t at = 0, resolved = 1;
    for (int pass = 0; pass < 2; pass++) {
        for (int32_t i = 0; i < count; i++) {
            const char *name = actual[i].name;
            if (!name || !*name || (name[0] == '\1') != (pass == 0)) continue;
            headers[at++].value = views[i].argument;
            named[n_named++] = pass == 0 ? -3 : ids[resolved++];
        }
    }
    for (int32_t i = count; i > 0; i--) {
        if (!actual[i-1].name || !*actual[i-1].name) headers[at++].value = views[i-1].argument;
    }
    uint32_t bad = 0;
    uint16_t invoke_flags = flags & 15;
    hr = vbv_marshal_call_invoke(
        dispatch, id, invoke_flags, headers, (uint32_t)count, named, n_named,
        flags & I_DISCARD ? NULL : &result, &exception, argument_error ? &bad : NULL, conversion_locale
    );
    error = vbv_marshal_call_failure(dispatch, hr, &exception, NULL);
    if (error) {
        captured = 1;
        goto cleanup;
    }
    for (uint32_t i = 0; i < prepared; i++) {
        error = vbv_marshal_variant_slot_publish(views + i, conversion_locale);
        if (error) goto cleanup;
    }
    vbv_marshal_call_result_take(out, &result);
cleanup:
    if (error && !captured) {
        error = vbv_marshal_call_failure(NULL, (int32_t)(0x800a0000u | (uint32_t)error), NULL, NULL);
    }
    for (uint32_t i = prepared; i > 0; i--) vbv_marshal_variant_slot_release(views + i-1);
    vbv_object_clear_guarded(&dispatch);
    (void)vbv_marshal_call_result_clear(&result);
    vbv_marshal_call_exception_clear(&exception);
    if (names) for (uint32_t i = 0; i < n_names; i++) free(names[i]);
    if (heap) {
        free(names);
        free(views);
        free(headers);
        free(ids);
        free(named);
    }
    if (error) vbvrt_invocation_error_status(error);
    return error;
}

/* Reads the default member once. An object without one that can be read without
   arguments is no error: found stays 0. A form raises 450 (0x800a01c2) for that.
   Other errors raised in the member propagate. */
int32_t com_default_value(
    VbaVariant *out, VbaObject *object, int32_t *found, const VbaLocale *conversion_locale
) {
    static const uint8_t iid[16] = {0, 4, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46};
    *found = 0;
    void *dispatch = NULL;
    int32_t hr = vbv_marshal_call_query(&dispatch, object, iid);
    if (hr < 0 || !dispatch) return 0;
    VbaVariant result = {0};
    VbaComCallException exception = {0};
    uint32_t bad = 0;
    hr = vbv_marshal_call_invoke(
        dispatch, 0, I_GET | I_METHOD, NULL, 0, NULL, 0, &result, &exception, &bad,
        conversion_locale
    );
    int32_t error = 0;
    if (hr >= 0) {
        *found = 1;
        vbv_marshal_call_result_take(out, &result);
    } else if (hr == CALL_EXCEPTION && exception.status != (int32_t)0x800a01c2u) {
        error = vbv_marshal_call_failure(dispatch, hr, &exception, NULL);
    }
    vbv_object_clear_guarded(&dispatch);
    (void)vbv_marshal_call_result_clear(&result);
    vbv_marshal_call_exception_clear(&exception);
    if (error) vbvrt_invocation_error_status(error);
    return error;
}

int32_t vbv_marshal_call_object(
    void **out, const VbaInvocationCapture *source, int32_t application
) {
    if (application != VBA_CALL_MEMBER && source->kind == VBA_CAPTURE_ARRAY) {
        *out = NULL;
        return 0;
    }
    if (source->kind != VBA_CAPTURE_VALUE) return 424;
    VbaVariant value = {0};
    int error = vbvrt_borrow(&value, &source->value);
    if (error) return error;
    if (value.vt != V_DISPATCH) return application == VBA_CALL_INDEX ? 13 : 424;
    if (!value.value.pointer) return 91;
    *out = value.value.pointer;
    return 0;
}

int32_t vbv_marshal_call_array(
    VbaVariant *result, const VbaInvocationCapture *receiver, uint16_t flags,
    const VbaBorrowedVariantHeader *arguments, uint32_t count,
    const VbaLocale *conversion_locale
) {
    int setter = (flags & (I_LET | I_SET)) != 0;
    if (count < (uint32_t)setter + 1 || count > 60 + (uint32_t)setter) {
        return (int32_t)0x800a0009u;
    }
    VbaVariant indices[60];
    uint32_t rank = count - setter;
    for (uint32_t i = 0; i < rank; i++) indices[i] = arguments[count - 1 - i].value;
    VbaElement element = {0};
    int error = vbv_capture_index(&element, receiver, (int32_t)rank, indices, conversion_locale);
    if (error) return (int32_t)(0x800a0000u | (uint32_t)error);
    VbaVariant *value = vbv_variant_element_address(&element);
    if (setter) error = vbv_variant_store(value, &arguments[0].value, conversion_locale);
    else if (result) error = vbv_variant_load(result, value);
    vbvrt_array_unlock(element.array);
    return error ? (int32_t)(0x800a0000u | (uint32_t)error) : 0;
}

int32_t vbv_marshal_call_let(
    VbaVariant *out, VbaVariant *owned, int32_t levels,
    const VbaComCallOrigin *origin, const VbaLocale *conversion_locale
) {
    static const uint8_t iid[16] = {0, 4, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46};
    VbaVariant value = {0};
    vbv_marshal_call_result_take(&value, owned);
    int error = 0, captured = 0;
    for (int32_t depth = 0; value.vt == V_DISPATCH && (!levels || depth < levels); depth++) {
        if (!value.value.pointer) {
            error = 91;
            break;
        }
        if (depth == 64) {
            error = 28;
            break;
        }
        void *dispatch = NULL;
        int32_t hr = vbv_marshal_call_query(&dispatch, value.value.pointer, iid);
        error = vbv_marshal_call_failure(NULL, hr, NULL, origin);
        if (error) {
            captured = 1;
            break;
        }
        VbaVariant result = {0};
        VbaComCallException exception = {0};
        uint32_t bad = 0;
        hr = vbv_marshal_call_invoke(
            dispatch, 0, I_METHOD | I_GET, NULL, 0, NULL, 0,
            &result, &exception, &bad, conversion_locale
        );
        error = vbv_marshal_call_failure(dispatch, hr, &exception, origin);
        if (error) captured = 1;
        vbv_object_clear_guarded(&dispatch);
        vbv_marshal_call_exception_clear(&exception);
        (void)vbv_marshal_call_result_clear(&value);
        value = result;
        if (error) break;
    }
    if (!error && value.vt == 13 /* VT_UNKNOWN */) error = 13;
    if (error) {
        (void)vbv_marshal_call_result_clear(&value);
        return captured ? error : com_publish_failure(error, NULL, origin);
    }
    vbv_marshal_call_result_take(out, &value);
    return 0;
}

int32_t vbv_marshal_call_argument(
    VbaVariant *out, const VbaVariant *source, uint16_t tag, const VbaLocale *locale
) {
#ifdef _WIN32
    VbaBorrowedVariantHeader value = {0};
    int32_t hr = vbv_marshal_variant_indirect(&value, source);
    if (hr < 0) return marshal_call_status(hr);
    if (value.value.vt == V_DECIMAL) {
        hr = vbv_marshal_variant_scalar_source(&value);
        if (hr < 0) return marshal_call_status(hr);
    }
    if (value.value.vt == tag) {
        *out = value.value;
        return 0;
    }
    if ((value.value.vt & (V_BYREF | V_ARRAY)) || value.value.vt == V_RECORD) return 13;

    VARIANT result = {0};
    VbaComCallGuard guard;
    com_call_enter(&guard);
    LCID lcid = locale && locale->lcid ? locale->lcid : LOCALE_INVARIANT;
    hr = VariantChangeTypeEx(&result, (VARIANT *)&value.value, lcid, VARIANT_NOVALUEPROP, tag);
    if (hr >= 0 && V_VT(&result) != tag) hr = DISP_E_TYPEMISMATCH;
    if (hr < 0) (void)VariantClear(&result);
    com_call_leave(&guard);
    if (hr < 0) return marshal_call_status(hr);
    memcpy(out, &result, sizeof(*out));
    return 0;
#else
    (void)out;
    (void)source;
    (void)tag;
    (void)locale;
    return 445;
#endif
}

int32_t vbv_marshal_call_scalar_source(
    VbaBorrowedVariantHeader *out, const VbaVariant *source, uint16_t destination
) {
    VbaBorrowedVariantHeader next = {0};
    int32_t hr = vbv_marshal_variant_indirect(&next, source);
    if (hr < 0) return marshal_call_status(hr);
    if (next.value.vt == V_ERROR) return 13;
    if (next.value.vt == 19 /* VT_UI4 */ && destination == V_I4) {
        next.value.vt = V_I4;
    } else {
        hr = vbv_marshal_variant_scalar_source(&next);
        if (hr < 0) return marshal_call_status(hr);
    }
    *out = next;
    return 0;
}

int32_t vbv_marshal_call_set(VbaObject **out, const VbaVariant *source) {
    VbaBorrowedVariantHeader value = {0};
    int32_t hr = vbv_marshal_variant_indirect(&value, source);
    if (hr < 0 || value.value.vt != V_DISPATCH) return 424;
    VbaComCallGuard guard;
    com_call_enter(&guard);
    VbaObject *object = value.value.value.pointer;
    vbv_object_retain(object);
    com_call_leave(&guard);
    *out = object;
    return 0;
}
