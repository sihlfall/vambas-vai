#ifdef _WIN32
#define COBJMACROS
#endif
#include "enumeration_new.h"
#include "../layer_02/internal.h"
#include "com_receive.h"
#include "../layer_02/declare.h"
#include <string.h>

_Static_assert(
    sizeof(VbaEachState) == VBA_ABI_LAYOUT(24, 24, 20) &&
    offsetof(VbaEachState, index) == VBA_ABI_LAYOUT(8, 8, 4),
    "private ENUM state layout"
);

typedef struct {
    VbaErrState saved;
    int32_t frame[4];
    void *previous;
    int32_t dll_error;
} EnumGuard;

static void enum_enter(EnumGuard *guard) {
    guard->dll_error = vbvrt_declare_last_error();
    guard->saved = vbvrt_err_save();
    memset(guard->frame, 0, sizeof(guard->frame));
    guard->previous = vbv_invocation_error_push(guard->frame);
}

static void enum_leave(const EnumGuard *guard) {
    vbvrt_err_restore(guard->saved);
    vbv_invocation_error_pop(guard->previous);
    vbvrt_declare_error_restore(guard->dll_error);
}

void vbv_each_clear(VbaEachState *state) {
    VbaEachState old = *state;
    *state = (VbaEachState){0};
    EnumGuard guard;
    enum_enter(&guard);
    if (old.kind == VBA_EACH_ARRAY) {
        vbvrt_array_unlock(old.owner);
    } else if (old.owner) {
        VbaObject *object = old.owner;
        vbv_object_clear(&object);
    }
    enum_leave(&guard);
}

static void each_publish(VbaEachState *state, VbaEachState next) {
    vbv_each_clear(state);
    *state = next;
}

int32_t vbv_each_array(VbaEachState *state, VbaArray *array, uint16_t element) {
    if (!array) return 92;
    uint32_t size = vbvrt_array_element_size(element);
    if (!size || array->element_size != size || (array->features & A_RECORD)) return 13;
    int error = vbvrt_array_lock(array);
    if (error) return error;
    each_publish(state, (VbaEachState){
        .owner = array, .kind = VBA_EACH_ARRAY, .element = element
    });
    return 0;
}

static int32_t each_foreign_result(VbaEachState *state, const VbaVariant *result) {
    /* Acquisition results are raw headers. In particular, an UNKNOWN is an
       admissible enumerator result, but not an each.acquire receiver. */
    if (result->vt != V_DISPATCH && result->vt != 13 /* VT_UNKNOWN */) return 451;
    VbaObject *object = result->value.pointer;
    if (!object) return 451;
#ifdef _WIN32
    void *iterator = NULL;
    int32_t hr = vbv_marshal_call_query(&iterator, object, (const uint8_t *)&IID_IEnumVARIANT);
    if (hr < 0 || !iterator) return 451;
    each_publish(state, (VbaEachState){.owner = iterator, .kind = VBA_EACH_FOREIGN});
    return 0;
#else
    (void)state;
    return 451;
#endif
}

int32_t vbv_each_adopt(VbaEachState *state, const VbaVariant *result) {
    if (result->vt != V_DISPATCH && result->vt != 13 /* VT_UNKNOWN */) return 451;
    VbaObject *object = result->value.pointer;
    if (vbvrt_object_native(object)) {
        if (object->kind != O_ENUMERATOR || !((VbaEnumerationObject *)object)->next) return 451;
        vbv_object_retain(object);
        each_publish(state, (VbaEachState){.owner = object, .kind = VBA_EACH_NATIVE});
        return 0;
    }
    return each_foreign_result(state, result);
}

static int32_t each_foreign(
    VbaEachState *state, VbaObject *object, const VbaLocale *conversion_locale
) {
#ifdef _WIN32
    void *dispatch = NULL;
    int32_t hr = vbv_marshal_call_query(&dispatch, object, (const uint8_t *)&IID_IDispatch);
    if (hr < 0 || !dispatch) return 92;
    VbaVariant result = {0};
    VbaComCallException exception = {0};
    uint32_t bad = 0;
    hr = vbv_marshal_call_invoke(
        dispatch, DISPID_NEWENUM, I_METHOD | I_GET, NULL, 0, NULL, 0,
        &result, &exception, &bad, conversion_locale
    );
    VbaEachState next = {0};
    int error = hr < 0 ? 92 : each_foreign_result(&next, &result);
    vbv_object_clear_guarded(&dispatch);
    vbv_marshal_call_exception_clear(&exception);
    (void)vbv_marshal_call_result_clear(&result);
    if (error) return 92;
    each_publish(state, next);
    return 0;
#else
    (void)state;
    (void)object;
    (void)conversion_locale;
    return 92;
#endif
}

int32_t vbv_each_acquire(
    VbaEachState *state, const VbaVariant *source, const VbaEachClasses *classes,
    void *error, const VbaLocale *conversion_locale
) {
    VbaVariant value = {0};
    int status = vbvrt_borrow(&value, source);
    if (status) return status;
    if (value.vt & V_ARRAY) {
        return vbv_each_array(state, value.value.pointer, value.vt & ~V_ARRAY);
    }
    if (value.vt != V_DISPATCH) return 13;
    VbaObject *object = vbvrt_object_owner(value.value.pointer);
    if (!object) return 424;
    if (!vbvrt_object_native(object)) return each_foreign(state, object, conversion_locale);
    VbaEachMember call = NULL;
    if (classes) {
        for (uint32_t i = 0; i < classes->count; i++) {
            if (classes->classes[i].type == object->type) {
                call = classes->classes[i].call;
                break;
            }
        }
    }
    const char *name = NULL;
    const VbaDispatchContract *contract = object->type->dispatch;
    if (!call && contract) {
        for (uint32_t i = 0; i < contract->group_count; i++) {
            if (contract->groups[i].id == -4) {
                name = contract->groups[i].name;
                break;
            }
        }
    }
    if (!call && !name) return 438;
    /* Keep the source alive through its call and result cleanup only. Member
       errors deliberately propagate with the member's own Err snapshot. */
    vbv_object_retain(object);
    VbaVariant result = {0};
    if (call) {
        status = call(error, &result, object, conversion_locale);
    } else {
        status = vbvrt_object_invoke(
            error, &result, &value, name, I_GET | I_METHOD, 0, NULL, conversion_locale
        );
    }
    if (!status) status = vbv_each_adopt(state, &result);
    (void)vbv_marshal_call_result_clear(&result);
    vbv_object_clear(&object);
    return status;
}

/* An object loop variable accepts no array and no plain value as the source. */
int32_t vbv_each_acquire_object(
    VbaEachState *state, const VbaVariant *source, const VbaEachClasses *classes,
    void *error, const VbaLocale *conversion_locale
) {
    VbaVariant value = {0};
    int status = vbvrt_borrow(&value, source);
    if (status) return status;
    if (value.vt != V_DISPATCH) return 424;
    return vbv_each_acquire(state, source, classes, error, conversion_locale);
}

int32_t vbv_each_clear_variant(VbaVariant *counter) {
    if (counter->vt & V_BYREF) return 13;
    int32_t hr = vbv_marshal_call_result_clear(counter);
    return marshal_call_status(hr);
}

int32_t marshal_enum_failure(
    void *enumerator, int32_t hresult, int32_t first,
    const VbaComCallOrigin *origin
) {
    if (hresult >= 0) return 0;
    int32_t status = first ? 92 : marshal_call_status(hresult);
    VbaComCallException details = {.status = status};
#ifdef _WIN32
    EnumGuard guard;
    enum_enter(&guard);
    ISupportErrorInfo *support = NULL;
    IErrorInfo *info = NULL;
    if (enumerator) {
        HRESULT hr = IUnknown_QueryInterface(
            (IUnknown *)enumerator, &IID_ISupportErrorInfo, (void **)&support
        );
        if (SUCCEEDED(hr) && support && SUCCEEDED(
            ISupportErrorInfo_InterfaceSupportsErrorInfo(support, &IID_IEnumVARIANT)
        )) {
            (void)GetErrorInfo(0, &info);
        }
    }
    if (support) ISupportErrorInfo_Release(support);
    if (info) {
        (void)IErrorInfo_GetSource(info, (BSTR *)&details.source.data);
        (void)IErrorInfo_GetDescription(info, (BSTR *)&details.description.data);
        (void)IErrorInfo_GetHelpFile(info, (BSTR *)&details.help_file.data);
        (void)IErrorInfo_GetHelpContext(info, (DWORD *)&details.help_context);
        IErrorInfo_Release(info);
    }
    enum_leave(&guard);
#else
    (void)enumerator;
#endif
    /* CALL supplies the native texts. IErrorInfo's NULL help and zero context
       do not suppress the defaults, unlike an Invoke EXCEPINFO. */
    VbaComCallException published = details;
    if (!published.help_file.data) {
        published.help_file = origin && origin->help_file.data ? origin->help_file :
            VBA_STATIC_STRING("VbLR6.chm");
    }
    if (!published.help_context) {
        uint32_t number = status > 0 && status <= UINT16_MAX ? (uint32_t)status : 440;
        published.help_context = 1000000 + number;
    }
    int32_t result = status ? vbv_marshal_call_failure(
        NULL, (int32_t)0x80020009u, &published, origin
    ) : 0;
    vbv_marshal_call_exception_clear(&details);
    return result;
}

static int32_t each_native_next(
    int16_t *out, VbaEachState *state, VbaVariant *counter,
    const VbaLocale *conversion_locale
) {
    if (state->kind != VBA_EACH_ARRAY) {
        return enumerator_next(out, state->owner, counter, conversion_locale);
    }
    VbaArray *array = state->owner;
    if (state->index >= vbvrt_array_count(array)) {
        *out = 0;
        return 0;
    }
    void *cell = (unsigned char *)array->data + (size_t)state->index * array->element_size;
    VbaVariant view = {.vt = V_BYREF | state->element, .value.pointer = cell};
    int error = vbv_variant_store(counter, state->element == V_VARIANT ? cell : &view, conversion_locale);
    if (error) return error;
    state->index++;
    *out = -1;
    return 0;
}

static int32_t each_fetch(
    int16_t *out, VbaEachState *state, VbaVariant *counter,
    const VbaComCallOrigin *origin, const VbaLocale *conversion_locale
) {
    int16_t has = 0;
    int error = 0;
    if (state->kind == VBA_EACH_FOREIGN) {
#ifdef _WIN32
        IEnumVARIANT *iterator = state->owner;
        EnumGuard guard;
        enum_enter(&guard);
        IEnumVARIANT_AddRef(iterator);
        VbaComLocaleScope scope;
        vbvrt_com_locale_enter(&scope, conversion_locale);
        HRESULT hr = IEnumVARIANT_Next(iterator, 1, (VARIANT *)counter, NULL);
        vbvrt_com_locale_leave(&scope);
        enum_leave(&guard);
        if (FAILED(hr)) {
            int first = !state->fetched;
            /* Detach before publication, but read IErrorInfo before releasing
               either owner: a reentrant Release can replace thread error info. */
            VbaEachState failed = *state;
            *state = (VbaEachState){0};
            error = marshal_enum_failure(iterator, hr, first, origin);
            (void)vbv_marshal_call_result_clear(counter);
            vbv_each_clear(&failed);
        } else if (hr == S_FALSE) {
            vbv_each_clear(state);
        } else {
            state->fetched = 1;
            has = -1;
        }
        enum_enter(&guard);
        IEnumVARIANT_Release(iterator);
        enum_leave(&guard);
#else
        (void)origin;
        return 92;
#endif
    } else {
        error = each_native_next(&has, state, counter, conversion_locale);
        if (!error && !has) vbv_each_clear(state);
    }
    if (error) return error;
    *out = has;
    return 0;
}

static int32_t enum_capture(int32_t error, const VbaComCallOrigin *origin) {
    vbv_err_capture(error, origin ? &origin->source : NULL);
    return error;
}

int32_t vbv_each_next(
    int16_t *out, VbaEachState *state, VbaVariant *counter,
    const VbaComCallOrigin *origin, const VbaLocale *conversion_locale
) {
    if (!state->kind) return enum_capture(92, origin);
    int error = vbv_each_clear_variant(counter);
    if (error) return enum_capture(error, origin);
    if (!state->kind) return enum_capture(92, origin);
    int foreign = state->kind == VBA_EACH_FOREIGN;
    error = each_fetch(out, state, counter, origin, conversion_locale);
    if (error && !foreign) return enum_capture(error, origin);
    return error;
}

int32_t vbv_each_object_next(
    int16_t *out, VbaEachState *state, VbaObject **counter,
    const VbaObjectType *type, int32_t builtin, const VbaComCallOrigin *origin,
    const VbaLocale *conversion_locale
) {
    if (!state->kind) return enum_capture(92, origin);
    vbv_object_clear(counter);
    if (!state->kind) return enum_capture(92, origin);
    int foreign = state->kind == VBA_EACH_FOREIGN;
    VbaVariant value = {0};
    int16_t has = 0;
    int error = each_fetch(&has, state, &value, origin, conversion_locale);
    int published = error && foreign;
    if (!error && has) {
        if (value.vt != V_DISPATCH) {
            error = 424;
        } else {
            VbaObject *object = value.value.pointer;
            if (type) {
                error = vbv_class_cast(counter, object, type);
            } else {
                error = vbv_object_check(object, builtin);
            }
            if (!error && !type) {
                *counter = object;
                value = (VbaVariant){0};
            }
        }
    }
    (void)vbv_marshal_call_result_clear(&value);
    if (error) return published ? error : enum_capture(error, origin);
    *out = has;
    return 0;
}

int32_t enumerator_next(
    int16_t *out, VbaObject *object, VbaVariant *counter, const VbaLocale *conversion_locale
) {
    if (!vbvrt_object_native(object) || object->kind != O_ENUMERATOR) return 451;
    VbaEnumerationObject *iterator = (VbaEnumerationObject *)object;
    if (!iterator->next) return 451;
    vbv_object_retain(object);
    int32_t status = iterator->next(out, object, counter, conversion_locale);
    vbv_object_clear(&object);
    return status;
}

int32_t vbv_unknown_reference(VbaObject **out, const VbaVariant *source) {
    if (source->vt != V_DISPATCH && source->vt != 13 /* VT_UNKNOWN */) return 424;
    EnumGuard guard;
    enum_enter(&guard);
    VbaObject *object = source->value.pointer;
    vbv_object_retain(object);
    enum_leave(&guard);
    *out = object;
    return 0;
}
