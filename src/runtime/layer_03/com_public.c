#ifdef _WIN32
#define COBJMACROS
#endif
#include "com_public.h"
#include "com_call.h"
#include "com_event_sources.h"
#include "com_dispatch.h"
#include "com_errors.h"
#include "com_receive.h"
#include "../layer_02/declare.h"
#include "../layer_02/internal.h"
#include "../layer_02/errors_internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
/* Portable aliases for the native PUBLIC Automation envelope. */
typedef int32_t HRESULT, DISPID;
typedef uint32_t UINT, LCID;
typedef uint16_t WCHAR, WORD;
typedef uint16_t *LPOLESTR;
typedef const uint8_t *REFIID;
typedef VbaVariant VARIANT;
typedef VbaObject IDispatch;
typedef VbaComCallException EXCEPINFO;
typedef void VbaComTypeBinding;
typedef VbaComPublicParameters DISPPARAMS;

static const uint8_t IID_NULL[16] = {0};
static const uint8_t IID_IDispatch[16] = {0, 4, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46};
#define IsEqualIID(a, b) (!memcmp((a), (b), 16))
#define FAILED(hr) ((hr) < 0)
#define SUCCEEDED(hr) ((hr) >= 0)
#define S_OK 0
#define E_POINTER ((int32_t)0x80004003u)
#define E_INVALIDARG ((int32_t)0x80070057u)
#define E_OUTOFMEMORY ((int32_t)0x8007000eu)
#define E_UNEXPECTED ((int32_t)0x8000ffffu)
#define DISP_E_UNKNOWNINTERFACE ((int32_t)0x80020001u)
#define DISP_E_MEMBERNOTFOUND ((int32_t)0x80020003u)
#define DISP_E_PARAMNOTFOUND ((int32_t)0x80020004u)
#define DISP_E_UNKNOWNNAME ((int32_t)0x80020006u)
#define DISP_E_NONAMEDARGS ((int32_t)0x80020007u)
#define DISP_E_NOTACOLLECTION ((int32_t)0x80020011u)
#define DISP_E_BADPARAMCOUNT ((int32_t)0x8002000eu)
#define DISPID_UNKNOWN (-1)
#define DISPID_PROPERTYPUT (-3)
#define DISPID_VALUE 0
#define VT_DISPATCH V_DISPATCH
#define V_VT(v) ((v)->vt)
#define V_DISPATCH(v) ((VbaObject *)(v)->value.pointer)
#define VariantInit(v) (*(v) = (VbaVariant){0})
#define VariantClear(v) vbv_variant_clear(v)
#define SysFreeString(v) vbv_bstr_free(v)
#define bstrSource source.data
#define bstrDescription description.data
#define bstrHelpFile help_file.data
#define LOCALE_USER_DEFAULT 1033
#define IDispatch_Invoke(o, id, iid, lcid, flags, params, result, exception, bad) \
    (o)->vtbl->invoke((o), (id), (iid), (lcid), (flags), (params), (result), (exception), (bad))
#define vbvrt_com_variant_clear(v) vbv_variant_clear((VbaVariant *)(v))

static inline const VbaDispatchContract *com_type_contract(VbaComTypeBinding *binding) {
    (void)binding;
    return NULL;
}

static inline const uint8_t *com_type_iid(VbaComTypeBinding *binding) {
    (void)binding;
    return IID_IDispatch;
}

static inline DISPID com_group_id(
    const VbaDispatchContract *contract, VbaComTypeBinding *binding, uint32_t group
) {
    (void)binding;
    return contract->groups[group].id;
}

static inline const VbaDispatchGroup *com_dispatch_group(
    const VbaDispatchContract *contract, VbaComTypeBinding *binding, DISPID id
) {
    (void)binding;
    size_t low = 0, high = contract->group_count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (contract->ids[mid].id < id) low = mid + 1;
        else high = mid;
    }
    return low < contract->group_count && contract->ids[low].id == id
        ? contract->groups + contract->ids[low].group : NULL;
}

#endif

#ifdef _WIN32
#define VBA_IID_ADDRESS(iid) (&(iid))
#else
#define VBA_IID_ADDRESS(iid) (iid)
#endif

/* Validate the entire input before comparisons can stop at an early mismatch.
   Names arrive as NUL-terminated SDK UTF-16; only ASCII case is folded. */
static HRESULT name_length(size_t *out,const WCHAR *name){
 if(!name)return E_POINTER;
 size_t n=0;
 while(name[n]){
  uint16_t unit=name[n++];
  if(unit>=0xd800 && unit<=0xdbff){if(name[n]<0xdc00 || name[n]>0xdfff)return DISP_E_UNKNOWNNAME;n++;}
  else if(unit>=0xdc00 && unit<=0xdfff)return DISP_E_UNKNOWNNAME;
 }
 *out=n;return S_OK;
}
static int name_compare(const WCHAR *name,size_t length,const VbaDispatchName *entry){
 size_t count=length<entry->length?length:entry->length;
 for(size_t i=0;i<count;i++){
  uint16_t unit=name[i];if(unit>='A' && unit<='Z')unit+='a'-'A';
  if(unit!=entry->name[i])return unit<entry->name[i]?-1:1;
 }
 return (length>entry->length)-(length<entry->length);
}
static const VbaDispatchName *name_find(const VbaDispatchName *entries,uint32_t count,const WCHAR *name,size_t length){
 size_t low=0,high=count;
 while(low<high){
  size_t mid=low+(high-low)/2;int compared=name_compare(name,length,entries+mid);
  if(!compared)return entries+mid;
  if(compared>0)low=mid+1;else high=mid;
 }
 return NULL;
}
/* Reserve a stable, positive range for the target's dispatch groups. Its
   original IDs may overlap stock members or use reserved Automation IDs. */
static DISPID projected_first_id(
    const VbaDispatchContract *wrapper, VbaComTypeBinding *binding,
    const VbaDispatchContract *target
) {
    if (!target->group_count) return DISPID_UNKNOWN;
    int64_t last = INT32_MAX;
    for (;;) {
        int64_t first = last - target->group_count + 1;
        if (first <= 0) return DISPID_UNKNOWN;
        int64_t available = last;
        for (uint32_t i = 0; i < wrapper->group_count; i++) {
            DISPID id = com_group_id(wrapper, binding, i);
            if (id >= first && id <= available) available = (int64_t)id - 1;
        }
        if (last == available) return (DISPID)first;
        last = available;
    }
}

HRESULT com_public_names(
    VbaObject *owner, VbaComTypeBinding *binding, REFIID iid, LPOLESTR *names,
    UINT count, LCID locale, DISPID *out
) {
    (void)locale;
    if (!IsEqualIID(iid, VBA_IID_ADDRESS(IID_NULL))) return DISP_E_UNKNOWNINTERFACE;
    if (!count || !names || !out) return E_INVALIDARG;
    const VbaObjectView *view = vbvrt_object_view(owner);
    if (view) owner = view->owner;
    const VbaObjectType *interface_type = view ? view->contract->type : NULL;
    const VbaDispatchContract *contract = binding ? com_type_contract(binding) :
        interface_type ? interface_type->dispatch : owner->type->dispatch;
    if (!contract) return E_UNEXPECTED;
    for (UINT i = 0; i < count; i++) out[i] = DISPID_UNKNOWN;
    size_t length;
    HRESULT hr = name_length(&length, names[0]);
    if (FAILED(hr)) return hr;
    const VbaDispatchName *entry = name_find(contract->names, contract->group_count, names[0], length);
    if (entry) {
        out[0] = com_group_id(contract, binding, entry->index);
    } else {
        const VbaObjectType *projected = interface_type ? NULL : vbvrt_object_projected_type(owner);
        if (!projected || !projected->dispatch) return DISP_E_UNKNOWNNAME;
        const VbaDispatchContract *target = projected->dispatch;
        entry = name_find(target->names, target->group_count, names[0], length);
        if (!entry) return DISP_E_UNKNOWNNAME;
        DISPID first = projected_first_id(contract, binding, target);
        if (first == DISPID_UNKNOWN) return DISP_E_UNKNOWNNAME;
        out[0] = first + (DISPID)entry->index;
        contract = target;
    }
    const VbaDispatchGroup *group = contract->groups + entry->index;
    if (
        count > 1 && contract->signatures &&
        contract->signatures[group->members[0]].through & VBA_PUBLIC_FIELD_ACCESSOR
    ) {
        out[0] = DISPID_UNKNOWN; /* A field takes no named arguments. */
        return DISP_E_UNKNOWNNAME;
    }
    hr = S_OK;
    for (UINT i = 1; i < count; i++) {
        HRESULT validated = name_length(&length, names[i]);
        if (FAILED(validated)) return validated;
        entry = name_find(group->parameters, group->parameter_count, names[i], length);
        if (entry) out[i] = (DISPID)entry->index;
        else hr = DISP_E_UNKNOWNNAME;
    }
    return hr;
}
/* Invoke only resolves the foreign envelope. Declared conversions, optional
   defaults, native calls, copyback and ownership live in the compiled entry. */
HRESULT com_place_arguments(
    VARIANT **arguments, UINT *source, const DISPPARAMS *params,
    uint32_t formals, int paramarray, int setter, UINT *bad
) {
    uint32_t fixed = paramarray ? (uint32_t)paramarray - 1 : formals;
    UINT positional = params->cArgs - params->cNamedArgs;
    if (!paramarray && positional > fixed - (setter > 0 && fixed)) return DISP_E_BADPARAMCOUNT;
    for (UINT i = 0; i < positional; i++) {
        UINT index = params->cArgs - 1 - i;
        UINT target = paramarray && i >= fixed ? formals + i - fixed : i;
        arguments[target] = params->rgvarg + index;
        source[target] = index;
    }
    for (UINT i = 0; i < params->cNamedArgs; i++) {
        DISPID id = params->rgdispidNamedArgs[i];
        if (id == DISPID_PROPERTYPUT && setter < 0) return DISP_E_BADPARAMCOUNT;
        if (id == DISPID_PROPERTYPUT && setter > 0) id = (DISPID)formals - 1;
        if (id < 0 || (uint32_t)id >= formals) {
            if (bad) *bad = i;
            return DISP_E_PARAMNOTFOUND;
        }
        if (paramarray && (uint32_t)id == fixed) return DISP_E_NONAMEDARGS;
        if (arguments[id]) {
            if (bad) *bad = i;
            return DISP_E_PARAMNOTFOUND;
        }
        arguments[id] = params->rgvarg + i;
        source[id] = i;
    }
    return S_OK;
}

static HRESULT forward_result(
    VARIANT *value, WORD flags, DISPPARAMS *params, VARIANT *result,
    EXCEPINFO *exception, UINT *bad, const VbaLocale *conversion_locale
) {
    if (V_VT(value) != VT_DISPATCH) return DISP_E_NOTACOLLECTION;
    IDispatch *object = V_DISPATCH(value);
    if (!object) return DISP_E_MEMBERNOTFOUND;
    VARIANT local_result = {0};
    EXCEPINFO local_exception = {0};
    UINT local_bad = 0;
    VbaComLocaleScope scope;
    vbvrt_com_locale_enter(&scope, conversion_locale);
    HRESULT hr = IDispatch_Invoke(
        object, DISPID_VALUE, VBA_IID_ADDRESS(IID_NULL), LOCALE_USER_DEFAULT, flags, params,
        result ? result : &local_result,
        exception ? exception : &local_exception, bad ? bad : &local_bad
    );
    vbvrt_com_locale_leave(&scope);
    VariantClear(&local_result);
    SysFreeString(local_exception.bstrSource);
    SysFreeString(local_exception.bstrDescription);
    SysFreeString(local_exception.bstrHelpFile);
    return hr;
}

/* A Let to a field that holds an object goes to the default member of the
   object, with the default value of the right-hand side: the same as an
   assignment to an object variable without Set. */
static HRESULT put_through_field(
    VbaComPublicCall *call, VARIANT *field, DISPPARAMS *params,
    EXCEPINFO *exception, UINT *bad, const VbaLocale *conversion_locale
) {
    if (V_VT(field) != VT_DISPATCH) return DISP_E_MEMBERNOTFOUND;
    if (!V_DISPATCH(field)) {
        vbv_com_public_member_status(call, 91);
        return call->result;
    }
    VbaBorrowedVariantHeader source = {0};
    HRESULT hr = vbv_marshal_variant_indirect(&source, (VbaVariant *)params->rgvarg);
    if (FAILED(hr)) return hr;
    if (source.value.vt != V_DISPATCH) {
        return forward_result(
            field, I_LET, params, NULL, exception, bad, conversion_locale
        );
    }
    VbaVariant value = {0};
    int32_t error[4] = {0};
    int32_t status = source.value.value.pointer
        ? vbv_object_value_at(&value, &source.value, 1, error, conversion_locale)
        : 91;
    if (status) {
        vbv_com_public_member_status(call, status);
        return call->result;
    }
    DISPPARAMS reduced = *params;
    reduced.rgvarg = (VARIANT *)&value;
    hr = forward_result(
        field, I_LET, &reduced, NULL, exception, bad, conversion_locale
    );
    vbv_variant_clear(&value);
    return hr;
}

static HRESULT missing_default(VbaObject *owner, EXCEPINFO *exception) {
    VbaErrState saved = vbvrt_err_save();
    int32_t status = vbvrt_object_projected_error(owner);
    VbaComPublicCall call = {.exception = exception, .iid = VBA_IID_ADDRESS(IID_IDispatch)};
    if (status) vbv_com_public_member_status(&call, status);
    vbvrt_err_restore(saved);
#ifdef _WIN32
    if (call.published) {
        (void)SetErrorInfo(0, call.published);
        IErrorInfo_Release((IErrorInfo *)call.published);
    }
#endif
    return status ? call.result : DISP_E_MEMBERNOTFOUND;
}

HRESULT com_public_invoke(
    VbaObject *owner, VbaComTypeBinding *binding, DISPID id, REFIID iid, LCID locale,
    WORD flags, DISPPARAMS *params, VARIANT *result, EXCEPINFO *exception, UINT *bad,
    const VbaLocale *conversion_locale
) {
    (void)locale;
    if (result) VariantInit(result);
    if (exception) memset(exception, 0, sizeof(*exception));
    if (!IsEqualIID(iid, VBA_IID_ADDRESS(IID_NULL))) return DISP_E_UNKNOWNINTERFACE;
    if (
        !params || (params->cArgs && !params->rgvarg) ||
        (params->cNamedArgs && !params->rgdispidNamedArgs) ||
        params->cNamedArgs > params->cArgs
    ) {
        return E_INVALIDARG;
    }
    const VbaObjectView *view = vbvrt_object_view(owner);
    if (view) owner = view->owner;
    const VbaObjectType *interface_type = view ? view->contract->type : NULL;
    const VbaDispatchContract *contract = binding ? com_type_contract(binding) :
        interface_type ? interface_type->dispatch : owner->type->dispatch;
    if (!contract) return E_UNEXPECTED;
    const VbaDispatchGroup *group = com_dispatch_group(contract, binding, id);
    if (!group && !interface_type) {
        VbaObject *target = vbvrt_object_projected_target(owner);
        if (!target && id == DISPID_VALUE) return missing_default(owner, exception);
        if (!target || !target->type->dispatch) return DISP_E_MEMBERNOTFOUND;
        const VbaDispatchContract *dispatch = target->type->dispatch;
        if (id == DISPID_VALUE) {
            group = com_dispatch_group(dispatch, NULL, id);
        } else {
            DISPID first = projected_first_id(contract, binding, dispatch);
            if (first != DISPID_UNKNOWN && id >= first && (uint32_t)(id - first) < dispatch->group_count) {
                group = dispatch->groups + (id - first);
            }
        }
        owner = target;
        contract = dispatch;
        binding = NULL;
    }
    if (!group) return DISP_E_MEMBERNOTFOUND;
    if (!contract->signatures) return E_UNEXPECTED;
    const VbaDispatchSignature *signature = NULL;
    const VbaMember *member = NULL;
    const int kinds[] = {I_LET, I_SET, I_METHOD, I_GET};
    for (size_t k = 0; k < sizeof(kinds) / sizeof(*kinds) && !member; k++) {
        if (!(flags & kinds[k])) continue;
        for (uint32_t i = 0; i < group->count; i++) {
            uint32_t index = group->members[i];
            if (contract->members[index].flags & kinds[k]) {
                member = contract->members + index;
                signature = contract->signatures + index;
                break;
            }
        }
    }
    UINT puts = 0;
    for (UINT i = 0; i < params->cNamedArgs; i++) {
        if (params->rgdispidNamedArgs[i] == DISPID_PROPERTYPUT) puts++;
    }
    /* Arguments of a member without parameters apply to its value, and so does
       a Let to a property that can only be read. In both cases, the getter runs
       first. A repeated put value counts as an argument. */
    int indexed = member && (member->flags & (I_LET | I_SET)) &&
        (puts > 1 || (puts && signature->count == 1 && params->cArgs > params->cNamedArgs));
    if ((!member && (flags & I_LET)) || indexed) {
        member = NULL;
        for (uint32_t i = 0; i < group->count; i++) {
            uint32_t index = group->members[i];
            if (contract->members[index].flags & I_GET) {
                member = contract->members + index;
                signature = contract->signatures + index;
                break;
            }
        }
    }
    if (!member) {
        int field = contract->signatures[group->members[0]].through & VBA_PUBLIC_FIELD_ACCESSOR;
        return field && (flags & I_METHOD) ? DISP_E_MEMBERNOTFOUND : DISP_E_BADPARAMCOUNT;
    }
    if (!signature->entry) return E_UNEXPECTED;
    int setter = (member->flags & (I_LET | I_SET)) != 0;
    if (setter && puts != 1) return DISP_E_PARAMNOTFOUND;
    int paramarray = 0;
    for (int32_t i = 0; i < signature->count; i++) {
        if (signature->parameters[i].flags & P_PARAMARRAY) paramarray = i + 1;
    }
    int through = (signature->through & VBA_PUBLIC_THROUGH_MASK);
    int extra = !setter && !signature->count && params->cArgs;
    if (extra && (through == VBA_PUBLIC_NONE || through == VBA_PUBLIC_ARRAY)) return DISP_E_BADPARAMCOUNT;
    if (extra && !puts && !(flags & I_GET)) return DISP_E_BADPARAMCOUNT;
    int index_extender_property = extra && !puts && !interface_type &&
        (member->flags & I_GET) && vbvrt_object_projected_type(owner);
    int put_field = extra && through == VBA_PUBLIC_FIELD &&
        (flags & (I_LET | I_SET)) == I_LET && params->cArgs == 1 && puts == 1;
    /* o.P(i) = x with a parameter of a read-only P: the value receives x alone. */
    DISPPARAMS getter = *params, put = *params;
    int put_result = !setter && signature->count && puts == 1 && params->rgdispidNamedArgs[0] == DISPID_PROPERTYPUT;
    if (put_result) {
        getter.rgvarg++;
        getter.rgdispidNamedArgs++;
        getter.cArgs--;
        getter.cNamedArgs--;
        put.cArgs = put.cNamedArgs = 1;
        params = &getter;
    }
    if (params->cArgs > INT32_MAX || signature->count < 0) return E_OUTOFMEMORY;
    size_t capacity = (size_t)signature->count + params->cArgs;
    if (capacity > SIZE_MAX / (sizeof(VbaVariant *) + sizeof(UINT))) return E_OUTOFMEMORY;
    VARIANT **arguments = capacity ? malloc(capacity * sizeof(*arguments)) : NULL;
    UINT *source = capacity ? malloc(capacity * sizeof(*source)) : NULL;
    if (capacity && (!arguments || !source)) {
        free(arguments);
        free(source);
        return E_OUTOFMEMORY;
    }
    if (capacity) memset(arguments, 0, capacity * sizeof(*arguments));
    for (size_t i = 0; i < capacity; i++) source[i] = UINT_MAX;
    HRESULT hr = extra ? S_OK : com_place_arguments(
        arguments, source, params, signature->count, paramarray, setter, NULL
    );
    if (FAILED(hr)) {
        free(arguments);
        free(source);
        return hr;
    }
    uint32_t count = signature->count;
    if (paramarray) {
        UINT positional = params->cArgs - params->cNamedArgs;
        uint32_t fixed = (uint32_t)paramarray - 1;
        if (positional > fixed) count += positional - fixed;
    }
    vbv_object_retain(owner);
    VbaErrState saved = vbvrt_err_save();
    int32_t dll_error = vbvrt_declare_last_error();
    int32_t error[4] = {0};
    void *previous = vbv_invocation_error_push(error);
#ifdef _WIN32
    (void)SetErrorInfo(0, NULL);
#endif
    VbaComPublicCall call = {
        .exception = exception,
        .iid = binding ? com_type_iid(binding) : VBA_IID_ADDRESS(IID_IDispatch)
    };
    VARIANT returned = {0};
    UINT rejected = UINT_MAX;
    hr = signature->entry(
        &call, owner, (VbaVariant *const *)arguments, extra ? 0 : count,
        (VbaVariant *)(extra || put_result ? &returned : setter ? NULL : result), &rejected,
        conversion_locale
    );
    if (FAILED(call.result)) hr = call.result;
    if (FAILED(hr) && !call.entered && bad && rejected < capacity && source[rejected] != UINT_MAX) {
        *bad = source[rejected];
    }
    vbv_object_clear(&owner);
    if (SUCCEEDED(hr) && put_field) {
        hr = put_through_field(&call, &returned, params, exception, bad, conversion_locale);
    } else if (SUCCEEDED(hr) && put_result) {
        hr = forward_result(&returned, flags, &put, result, exception, bad, conversion_locale);
    } else if (SUCCEEDED(hr) && extra) {
        if (index_extender_property && V_VT(&returned) != VT_DISPATCH) {
            /* VB6 reports 385 for extra indices on a scalar extender property. */
            vbv_com_public_member_status(&call, 385);
            hr = call.result;
        } else {
            hr = forward_result(&returned, flags, params, result, exception, bad, conversion_locale);
        }
    }
    vbvrt_com_variant_clear(&returned);
    free(arguments);
    free(source);
    /* The forwarded Invoke owns its pending error info. An entry's snapshot
       is published only after all of its owners have been released. */
#ifdef _WIN32
    if (!(extra || put_result) || FAILED(call.result)) {
        (void)SetErrorInfo(0, call.published);
    }
    if (call.published) IErrorInfo_Release((IErrorInfo *)call.published);
#endif
    vbvrt_err_restore(saved);
    vbv_invocation_error_pop(previous);
    vbvrt_declare_error_restore(dll_error);
    return hr;
}

_Static_assert(
    sizeof(VbaComPublicCall) == VBA_ABI_LAYOUT(32, 20, 20),
    "public call record layout"
);

/* The object vtable uses the same fixed-width header on every target. */
int32_t com_view_names(
    VbaObject *view, const void *iid, uint16_t **names, uint32_t count,
    uint32_t locale, int32_t *ids
) {
    return com_public_names(view, NULL, iid, (LPOLESTR *)names, count, locale, (DISPID *)ids);
}

int32_t com_view_invoke(
    VbaObject *view, int32_t member, const void *iid, uint32_t locale,
    uint16_t flags, void *params, void *result, void *exception, uint32_t *bad
) {
    return com_public_invoke(
        view, NULL, member, iid, locale, flags, params, result, exception,
        (UINT *)bad, vbvrt_com_call_locale()
    );
}

/* HRESULTs also used by the portable operations. */
enum {
    PUBLIC_TYPE_MISMATCH = (int32_t)0x80020005u,
    PUBLIC_EXCEPTION = (int32_t)0x80020009u,
    PUBLIC_OUT_OF_MEMORY = (int32_t)0x8007000Eu
};

#ifdef _WIN32
/* Without pExcepInfo VBA still returns DISP_E_EXCEPTION; the details travel
   as an IErrorInfo which the outer loop publishes after cleanup. */
static HRESULT exception_snapshot(VbaComPublicCall *call, int32_t status) {
    EXCEPINFO local = {0};
    HRESULT hr = com_exception_info(&local, status);
    if (hr != DISP_E_EXCEPTION) return hr;
    REFIID iid = call->iid ? call->iid : &IID_NULL;
    HRESULT snapshot = com_error_info_take((IErrorInfo **)&call->published, &local, iid);
    SysFreeString(local.bstrSource);
    SysFreeString(local.bstrDescription);
    SysFreeString(local.bstrHelpFile);
    return FAILED(snapshot) ? snapshot : DISP_E_EXCEPTION;
}
#endif

void vbv_com_public_member_status(VbaComPublicCall *call, int32_t status) {
    call->entered = 1;
    if (!status) {
        call->result = 0;
        return;
    }
#ifdef _WIN32
    call->result = call->exception
        ? com_exception_info(call->exception, status)
        : exception_snapshot(call, status);
#else
    call->result = PUBLIC_EXCEPTION;
    VbaComCallException *exception = call->exception;
    if (!exception) return;
    VbaErrState saved = vbvrt_err_save();
    if (saved.number != status) vbv_err_capture(status, NULL);
    VbaErrState details = vbvrt_err_save();
    VbaComCallException next = {.status = status < 0 ? status : (int32_t)(0x800a0000u | (uint32_t)status)};
    int error = vbvrt_string_copy_construct(&next.source, &details.source);
    if (!error) error = vbvrt_string_copy_construct(&next.description, &details.description);
    if (!error) error = vbvrt_string_copy_construct(&next.help_file, &details.help_file);
    vbvrt_err_restore(details);
    vbvrt_err_restore(saved);
    if (error) {
        vbv_marshal_call_exception_clear(&next);
        call->result = PUBLIC_OUT_OF_MEMORY;
        return;
    }
    next.help_context = (uint32_t)details.help_context;
    *exception = next;
#endif
}

void vbv_marshal_result_publish(VbaVariant *out, VbaVariant *owned) {
    VbaVariant next = *owned;
    *owned = (VbaVariant){0};
    if (next.vt != V_DECIMAL) {
        next.reserved1 = 0;
        next.reserved2 = 0;
        next.reserved3 = 0;
    }
    *out = next;
}

/* Runtime-owned providers expose their existing native services as IDispatch.
   Compiled classes always use their compiler-owned PUBLIC contract instead.
   The services' signatures belong to these providers, never to a CALL site. */
static const VbaInvokeParameter assertion_parameters[] = {
    {.name = "Expected"}, {.name = "Actual"}, {.name = "Message"}
};
static const VbaInvokeParameter condition_parameters[] = {{.name = "Condition"}, {.name = "Message"}};
static const VbaInvokeParameter value_parameters[] = {{.name = "Value"}, {.name = "Message"}};
static const VbaInvokeParameter message_parameters[] = {{.name = "Message"}};
static const VbaMember assertion_members[] = {
    {.name = "AreEqual", .count = 3, .parameters = assertion_parameters},
    {.name = "AreNotEqual", .count = 3, .parameters = assertion_parameters},
    {.name = "AreSame", .count = 3, .parameters = assertion_parameters},
    {.name = "AreNotSame", .count = 3, .parameters = assertion_parameters},
    {.name = "IsTrue", .count = 2, .parameters = condition_parameters},
    {.name = "IsFalse", .count = 2, .parameters = condition_parameters},
    {.name = "IsNothing", .count = 2, .parameters = value_parameters},
    {.name = "IsNotNothing", .count = 2, .parameters = value_parameters},
    {.name = "SequenceEquals", .count = 3, .parameters = assertion_parameters},
    {.name = "NotSequenceEquals", .count = 3, .parameters = assertion_parameters},
    {.name = "Fail", .count = 1, .parameters = message_parameters},
    {.name = "Inconclusive", .count = 1, .parameters = message_parameters},
    {.name = "Succeed", .count = 1, .parameters = message_parameters}
};

static const VbaMember *members(VbaObject *object, uint32_t *count) {
    if (object->kind == O_ASSERT || object->kind == O_PERMISSIVE_ASSERT) {
        *count = sizeof(assertion_members) / sizeof(*assertion_members);
        return assertion_members;
    }
    return NULL;
}

static int equal(const uint16_t *wide, const char *text) {
    while (*wide && *text) {
        uint16_t a = *wide++;
        unsigned char b = (unsigned char)*text++;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return !*wide && !*text;
}

int32_t com_builtin_names(
    VbaObject *object, const void *iid, uint16_t **names, uint32_t count,
    uint32_t locale, int32_t *ids
) {
    (void)locale;
    static const uint8_t iid_null[16] = {0};
    if (memcmp(iid, iid_null, 16)) return (int32_t)0x80020001u;
    if (!count || !names || !ids) return (int32_t)0x80070057u;
    for (uint32_t i = 0; i < count; i++) ids[i] = -1;
    uint32_t length = 0;
    const VbaMember *table = members(object, &length);
    for (uint32_t i = 0; i < length; i++) {
        if (!equal(names[0], table[i].name)) continue;
        ids[0] = table[i].is_default & 1 ? 0 : table[i].is_default & 2 ? -4 : (int32_t)i + 1;
        int32_t status = 0;
        for (uint32_t j = 1; j < count; j++) {
            for (int32_t k = 0; k < table[i].count; k++) {
                if (equal(names[j], table[i].parameters[k].name)) {
                    ids[j] = k;
                    break;
                }
            }
            if (ids[j] == -1) status = (int32_t)0x80020006u;
        }
        return status;
    }
    return (int32_t)0x80020006u;
}

int32_t com_builtin_invoke(
    VbaObject *object, int32_t id, const void *iid, uint32_t locale, uint16_t flags,
    void *parameters, void *result, void *exception, uint32_t *bad,
    const VbaLocale *conversion_locale
) {
    (void)locale;
    (void)bad;
    static const uint8_t iid_null[16] = {0};
    if (memcmp(iid, iid_null, 16)) return (int32_t)0x80020001u;
    uint32_t length = 0;
    const VbaMember *table = members(object, &length), *member = NULL;
    for (uint32_t i = 0; i < length; i++) {
        if ((id == 0 && (table[i].is_default & 1)) ||
            (id == -4 && (table[i].is_default & 2)) ||
            (id > 0 && (uint32_t)id == i + 1)
        ) {
            member = table + i;
            break;
        }
    }
    if (!member) return (int32_t)0x80020003u;
    VbaComCallParameters *params = parameters;
    if (params->count > INT32_MAX || params->named_count > params->count) return (int32_t)0x80070057u;
    VbaInvokeArg local_args[8];
    VbaInvokeArg *args = params->count > 8 ?
        malloc((size_t)params->count * sizeof(*args)) : local_args;
    if (!args) return (int32_t)0x8007000eu;
    uint32_t at = 0;
    for (uint32_t i = params->count; i > params->named_count; i--) {
        args[at++] = (VbaInvokeArg){.name = "", .value = params->arguments[i-1].value};
    }
    for (uint32_t i = 0; i < params->named_count; i++) {
        int32_t parameter = params->named[i];
        const char *name = parameter == -3 ? "\1value" :
            parameter >= 0 && parameter < member->count ? member->parameters[parameter].name : NULL;
        if (!name) {
            if (args != local_args) free(args);
            return (int32_t)0x80020004u;
        }
        args[at++] = (VbaInvokeArg){.name = name, .value = params->arguments[i].value};
    }
    int32_t error[4] = {0};
    const void *site = marshal_call_site();
    if (site) memcpy(error, site, sizeof(error));
    VbaVariant returned = {0};
    int32_t native_flags = flags | (result ? I_ALLOW_SUB : I_DISCARD);
    int32_t status = object->type->invoke(
        error, &returned, object, member->name, native_flags, (int32_t)params->count,
        args, conversion_locale
    );
    if (args != local_args) free(args);
    VbaComPublicCall call = {.exception = exception};
    vbv_com_public_member_status(&call, status);
    if (!status && result) vbv_marshal_call_result_take(result, &returned);
    (void)vbv_marshal_call_result_clear(&returned);
    return call.result;
}

#ifdef _WIN32
/* Destroying a packed array can release foreign objects. Their error frame
   and LastDllError must not replace the entry's. */
typedef struct {
    VbaErrorGuard invocation;
    int32_t dll_error;
} CleanupGuard;

static void cleanup_enter(CleanupGuard *guard) {
    guard->dll_error = vbvrt_declare_last_error();
    vbvrt_error_enter(&guard->invocation);
}

static void cleanup_leave(const CleanupGuard *guard) {
    vbvrt_declare_error_restore(guard->dll_error);
    vbvrt_error_leave(&guard->invocation);
}

#else
typedef struct {
    VbaErrState saved;
    int32_t error[4];
    void *previous;
    int32_t dll_error;
} CleanupGuard;

static void cleanup_enter(CleanupGuard *guard) {
    *guard = (CleanupGuard){0};
    guard->dll_error = vbvrt_declare_last_error();
    guard->saved = vbvrt_err_save();
    guard->previous = vbv_invocation_error_push(guard->error);
}

static void cleanup_leave(const CleanupGuard *guard) {
    vbvrt_err_restore(guard->saved);
    vbv_invocation_error_pop(guard->previous);
    vbvrt_declare_error_restore(guard->dll_error);
}
#endif

/* A reference is borrowed as the caller's header, without the reserved bytes
   in which a native producer may keep private metadata. */
static int32_t paramarray_element(VbaVariant *out, const VbaVariant *source) {
    if (!(source->vt & V_BYREF)) return vbv_marshal_variant_import(out, source);
    if (!source->value.pointer) return PUBLIC_TYPE_MISMATCH;
    *out = (VbaVariant){.vt = source->vt, .value.pointer = source->value.pointer};
    return 0;
}

int32_t vbv_marshal_paramarray_pack(
    VbaArray **out, VbaVariant *const *extras, uint32_t count, uint32_t *index
) {
    if (count > INT32_MAX) {
        *index = 0;
        return PUBLIC_OUT_OF_MEMORY;
    }
    VbaArrayBound bound = {.count = count, .lower = 0};
    VbaArray *next = NULL;
    int error = vbvrt_array_create(&next, V_VARIANT, 1, &bound);
    if (error) {
        *index = 0;
        return PUBLIC_OUT_OF_MEMORY;
    }
    VbaVariant *elements = next->data;
    for (uint32_t i = 0; i < count; i++) {
        int32_t hr = paramarray_element(&elements[i], extras[i]);
        if (hr < 0) {
            CleanupGuard guard;
            cleanup_enter(&guard);
            next->locks++;
            for (uint32_t j = 0; j < count; j++) vbv_variant_clear(&elements[j]);
            if (count) memset(next->data, 0, (size_t)count * next->element_size);
            if (!--next->locks) {
                (void)vbvrt_array_release_automation_layout_storage(next);
            }
            cleanup_leave(&guard);
            *index = i;
            return hr;
        }
    }
    *out = next;
    return 0;
}

