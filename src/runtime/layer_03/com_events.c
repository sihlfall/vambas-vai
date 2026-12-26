#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define COBJMACROS /* Before any header that may include the Windows SDK. */
#endif
#include "events.h"
#ifndef _WIN32
const VbaObjectType *com_event_type(VbaObject *object){(void)object;return NULL;}
const void *com_event_identity(VbaObject *object){(void)object;return NULL;}
int32_t com_event_query(VbaObject *object, const void *iid, void **out) {
    (void)object;
    (void)iid;
    (void)out;
    return (int32_t)0x80004001u;
}
int com_event_same_contract(VbaObject *a,VbaObject *b){(void)a;(void)b;return 1;}
int32_t com_event_connect(VbaEventTarget *target,VbaObject *source,uint64_t generation){(void)target;(void)source;(void)generation;return 453;}
void com_event_invalidate(void *connection){(void)connection;}
int32_t com_event_disconnect(void *connection){(void)connection;return 0;}
int32_t com_event_check_apartment(void) {
    return 453;
}
#else
#include "com_events.h"
#include "com_event_sources.h"
#include "com_public.h"
#include "../layer_02/internal.h"
#include "com_call.h"
#include "../layer_02/declare.h"
#include <olectl.h>
#include <stdlib.h>
#include <string.h>

/* Private import wrappers are recognized by their exact runtime descriptor.
   Unknown COM pointers are never cast to native objects or owner records. */
typedef struct {
 VbaObject object;
 IUnknown *identity;
 const VbaComEventTable *table;
 DWORD thread;
} EventSource;
typedef struct EventSink {
 IDispatch iface;
 LONG references;
 VbaEventTarget *target;
 const VbaComEventTable *table;
 DWORD thread;
 int active; /* Cleared once the source has accepted Unadvise or disposal began. */
} EventSink;
typedef struct {
 uint32_t references;
 IConnectionPoint *point;
 EventSink *sink;
 DWORD cookie;
} EventSubscription;
static void source_dispose(VbaObject *object) {
    EventSource *source = (EventSource *)object;
    if (source->identity) IUnknown_Release(source->identity);
}
_Static_assert(sizeof(VbaVariant)==sizeof(VARIANT) && offsetof(VbaVariant,value)==offsetof(VARIANT,llVal),"Automation event layout");
static int32_t source_invoke(
    void *error, VbaVariant *out, VbaObject *object, const char *name, int32_t flags,
    int32_t count, const VbaInvokeArg *args, const VbaLocale *conversion_locale
) {
    (void)error;
    EventSource *source = (EventSource *)object;
    if (!source->table->native_type->reference) return 438;
    if (source->thread != GetCurrentThreadId()) return (int32_t)RPC_E_WRONG_THREAD;
    return com_call_dynamic(
        out, (VbaObject *)source->identity, name, flags, count, args, 1,
        conversion_locale
    );
}
static const VbaObjectType source_type={.size=sizeof(EventSource),.dispose=source_dispose,.invoke=source_invoke};
static EventSource *as_source(VbaObject *object){return vbvrt_object_native(object) && object->type==&source_type?(EventSource*)object:NULL;}
int32_t com_event_query(VbaObject *object, const void *iid, void **out) {
    EventSource *source = as_source(object);
    if (!source) return E_NOTIMPL;
    if (source->thread != GetCurrentThreadId()) return RPC_E_WRONG_THREAD;
    return IUnknown_QueryInterface(source->identity, (const IID *)iid, out);
}
const VbaObjectType *com_event_type(VbaObject *object){EventSource *source=as_source(object);return source?source->table->native_type:NULL;}
const void *com_event_identity(VbaObject *object){EventSource *source=as_source(object);return source?source->identity:com_source_identity(object);}
int com_event_same_contract(VbaObject *a,VbaObject *b){
 EventSource *left=as_source(a),*right=as_source(b);
 return (left?left->table:com_source_events(a))==(right?right->table:com_source_events(b));
}
static uint32_t com_event_column(const VbaComEventTable *table, DISPID member) {
    const VbaComEventIndex *index = table->dispatch;
    size_t low = 0;
    size_t high = table->count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (index[mid].dispid < member) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    if (low == table->count || index[low].dispid != member) return 0;
    return index[low].index + 1;
}

int32_t com_event_check_apartment(void) {
    APTTYPE apartment;
    APTTYPEQUALIFIER qualifier;
    HRESULT hr = CoGetApartmentType(&apartment, &qualifier);
    if (FAILED(hr)) return hr;
    if (apartment != APTTYPE_STA && apartment != APTTYPE_MAINSTA) return RPC_E_WRONG_THREAD;
    return 0;
}
HRESULT com_event_import_compiled(VbaObject **out,IUnknown *source,const VbaObjectType *type){
 if(!out || !source)return E_POINTER;
 if(!type || !type->com_events || type->com_events->native_type!=type)return E_INVALIDARG;
 const VbaComEventTable *table=type->com_events;
 HRESULT hr=com_event_check_apartment();
 if(FAILED(hr))return hr;
 IUnknown *identity=NULL;
 hr=IUnknown_QueryInterface(source,&IID_IUnknown,(void**)&identity);
 if(FAILED(hr))return hr;
 VbaObject *local=com_source_recover(identity,table);
 if(local){IUnknown_Release(identity);*out=local;return S_OK;}
 VbaObject *object=NULL;int32_t status=vbvrt_object_allocate(&object,&source_type,0);
 if(status){IUnknown_Release(identity);return E_OUTOFMEMORY;}
 EventSource *wrapper=(EventSource*)object;
 wrapper->identity=identity;wrapper->table=table;wrapper->thread=GetCurrentThreadId();
 *out=object;return S_OK;
}
static HRESULT STDMETHODCALLTYPE sink_query(IDispatch *iface,REFIID iid,void **out){
 if(!out)return E_POINTER;*out=NULL;
 EventSink *sink=(EventSink*)iface;
 if(!IsEqualIID(iid,&IID_IUnknown) && !IsEqualIID(iid,&IID_IDispatch) && !IsEqualIID(iid,&sink->table->source_iid))return E_NOINTERFACE;
 IDispatch_AddRef(iface);*out=iface;return S_OK;
}
static ULONG STDMETHODCALLTYPE sink_addref(IDispatch *iface){return (ULONG)InterlockedIncrement(&((EventSink*)iface)->references);}
static ULONG STDMETHODCALLTYPE sink_release(IDispatch *iface){
 EventSink *sink=(EventSink*)iface;LONG count=InterlockedDecrement(&sink->references);
 if(!count){event_target_release(sink->target);free(sink);}return (ULONG)count;
}
static HRESULT STDMETHODCALLTYPE sink_type_count(IDispatch *iface,UINT *out){(void)iface;if(!out)return E_POINTER;*out=0;return S_OK;}
static HRESULT STDMETHODCALLTYPE sink_type_info(IDispatch *iface,UINT index,LCID locale,ITypeInfo **out){(void)iface;(void)index;(void)locale;if(!out)return E_POINTER;*out=NULL;return DISP_E_BADINDEX;}
static HRESULT STDMETHODCALLTYPE sink_names(IDispatch *iface,REFIID iid,LPOLESTR *names,UINT count,LCID locale,DISPID *out){
 (void)iface;(void)names;(void)locale;if(!IsEqualIID(iid,&IID_NULL))return DISP_E_UNKNOWNINTERFACE;if(count && !out)return E_POINTER;for(UINT i=0;i<count;i++)out[i]=DISPID_UNKNOWN;return DISP_E_UNKNOWNNAME;
}

typedef struct {
    VbaObject *receiver;
    VbaEventCall call;
    int invoked;
} EventInvocation;

/* An unhandled handler error ends the program; VBA shows its unhandled-error
   dialog here and returns nothing useful to the foreign source. */
static void invoke_handler(void *context, void **arguments) {
    EventInvocation *invocation = context;
    invocation->invoked = 1;
    int32_t error[4] = {0};
    void *previous = vbv_invocation_error_push(error);
    event_scope_enter();
    int32_t status = invocation->call(error, invocation->receiver, arguments);
    event_scope_leave();
    vbv_invocation_error_pop(previous);
    if (status) event_unhandled_error(status);
}

/* Put the incoming headers in declaration order: positional arguments fill
   the first parameters from the end of rgvarg, named arguments their DISPID.
   source receives each parameter's rgvarg index. Excel accepts a named
   argument and rejects DISPID_PROPERTYPUT with DISP_E_BADPARAMCOUNT
   (llvm/audits/com-receive-validation/2026-12-10); an unknown or repeated
   name and a missing parameter follow the IDispatch conventions. */
static HRESULT bind_arguments(
    VARIANT **arguments, UINT *source, const DISPPARAMS *params,
    uint32_t count, UINT *bad
) {
    for (uint32_t i = 0; i < count; i++) {
        arguments[i] = NULL;
    }
    HRESULT hr = com_place_arguments(arguments, source, params, count, 0, -1, bad);
    if (FAILED(hr)) return hr;
    for (uint32_t i = 0; i < count; i++) {
        if (!arguments[i]) return DISP_E_PARAMNOTOPTIONAL;
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE sink_invoke(
    IDispatch *iface, DISPID member, REFIID iid, LCID locale, WORD flags,
    DISPPARAMS *params, VARIANT *result, EXCEPINFO *exception, UINT *arg_error
) {
    (void)locale;
    EventSink *sink = (EventSink *)iface;
    if (result) VariantInit(result);
    if (exception) memset(exception, 0, sizeof(*exception));
    if (arg_error) *arg_error = 0;
    if (GetCurrentThreadId() != sink->thread) return RPC_E_WRONG_THREAD;
    /* A sink that outlives its observer reports a dead server (B5, B8). */
    if (!sink->target->owner) return RPC_E_SERVER_DIED;
    if (!IsEqualIID(iid, &IID_NULL)) return DISP_E_UNKNOWNINTERFACE;
    /* Excel reports every other flag combination as a count mismatch. */
    if (flags != DISPATCH_METHOD && flags != (DISPATCH_METHOD | DISPATCH_PROPERTYGET)) {
        return DISP_E_BADPARAMCOUNT;
    }
    if (
        !params ||
        (params->cArgs && !params->rgvarg) ||
        (params->cNamedArgs && !params->rgdispidNamedArgs)
    ) {
        return E_POINTER;
    }
    if (params->cNamedArgs > params->cArgs) return E_INVALIDARG;
    uint32_t column = com_event_column(sink->table, member);
    /* Excel ignores a DISPID its sink does not handle. */
    if (!column) return S_OK;
    const VbaComPreparedEvent *descriptor = &sink->table->events[column - 1];
    VARIANT *arguments[60];
    UINT source[60];
    if (descriptor->count > sizeof(arguments) / sizeof(*arguments)) return E_UNEXPECTED;
    if (params->cArgs > descriptor->count) return DISP_E_BADPARAMCOUNT;
    UINT bad = 0;
    HRESULT bound = bind_arguments(arguments, source, params, descriptor->count, &bad);
    if (FAILED(bound)) {
        if (arg_error) *arg_error = bad;
        return bound;
    }
    if (!sink->active) return S_OK;
    /* Delivery does not depend on the field: a sink whose Unadvise failed and
       one still inside Advise both reach the handler (B4, B7). */
    VbaObject *receiver = NULL;
    VbaEventCall call = NULL;
    if (!event_target_capture(
        sink->target, sink->target->generation, column, &receiver, &call
    )) {
        return S_OK;
    }
    IDispatch_AddRef(iface);
    VbaErrState saved = vbvrt_err_save();
    int32_t dll_error = vbvrt_declare_last_error();
    int32_t invocation_error[4] = {0};
    void *invocation = vbv_invocation_error_push(invocation_error);
    EventInvocation context = {.receiver = receiver, .call = call};
    uint32_t index = 0;
    HRESULT hr = descriptor->receiver(
        &context, invoke_handler, arguments, &index, vbvrt_com_call_locale()
    );
    /* Only a rejected argument names an index; publication failures do not. */
    if (FAILED(hr) && !context.invoked && index < descriptor->count && arg_error) {
        *arg_error = source[index];
    }
    vbv_object_clear(&receiver);
    IDispatch_Release(iface);
    /* SetErrorInfo releases the previous foreign object and can itself reenter.
       Restore the caller's native state after that final callback boundary. */
    if (FAILED(hr) && !exception) (void)SetErrorInfo(0, NULL);
    vbvrt_err_restore(saved);
    vbv_invocation_error_pop(invocation);
    vbvrt_declare_error_restore(dll_error);
    return hr;
}
static IDispatchVtbl sink_vtable={sink_query,sink_addref,sink_release,sink_type_count,sink_type_info,sink_names,sink_invoke};

void com_event_invalidate(void *connection){if(connection)((EventSubscription*)connection)->sink->active=0;}
/* Returns nonzero only when this release performed an Unadvise that failed.
   VB ignores that failure and records no error (event-boundary B4, B5). */
static int subscription_release(EventSubscription *subscription) {
    if (--subscription->references) return 0;
    int failed = 0;
    if (subscription->cookie) {
        SetErrorInfo(0, NULL);
        failed = FAILED(IConnectionPoint_Unadvise(subscription->point, subscription->cookie));
    }
    IConnectionPoint_Release(subscription->point);
    IDispatch_Release(&subscription->sink->iface);
    free(subscription);
    return failed;
}

/* A sink whose Unadvise fails stays active and keeps delivering, as in VB. */
int32_t com_event_disconnect(void *connection) {
    if (!connection) return 0;
    EventSubscription *subscription = connection;
    EventSink *sink = subscription->sink;
    IDispatch_AddRef(&sink->iface);
    if (!subscription_release(subscription)) sink->active = 0;
    IDispatch_Release(&sink->iface);
    return 0;
}

/* Connection failures use VB's numbers with their ordinary text: the foreign
   source's IErrorInfo is not consulted (event-boundary B1-B3). */
static int32_t connect_failure(HRESULT hr, int32_t number) {
    int32_t status = number ? number : hr == E_OUTOFMEMORY ? 7 : (int32_t)hr;
    vbv_err_capture(status, NULL);
    vbvrt_invocation_error_status(status);
    return status;
}

int32_t com_event_connect(
    VbaEventTarget *target, VbaObject *object, uint64_t generation
) {
    const VbaObjectType *type = target->field->source;
    const VbaComEventTable *table;
    IUnknown *identity;
    DWORD thread = GetCurrentThreadId();
    if (type && type->reference && type->com_events) {
        table = type->com_events;
        identity = (IUnknown *)object;
    } else {
        EventSource *source = as_source(object);
        if (!source) return 459;
        if (source->thread != thread) return connect_failure(RPC_E_WRONG_THREAD, 0);
        table = source->table;
        identity = source->identity;
    }
    SetErrorInfo(0, NULL);
    if (!target->owner || target->generation != generation) return 0;

    IConnectionPointContainer *container = NULL;
    HRESULT hr = IUnknown_QueryInterface(identity, &IID_IConnectionPointContainer, (void **)&container);
    if (FAILED(hr)) return connect_failure(hr, hr == E_NOINTERFACE ? 430 : 0);
    if (!target->owner || target->generation != generation) {
        IConnectionPointContainer_Release(container);
        return 0;
    }
    SetErrorInfo(0, NULL);
    if (!target->owner || target->generation != generation) {
        IConnectionPointContainer_Release(container);
        return 0;
    }

    IConnectionPoint *point = NULL;
    hr = IConnectionPointContainer_FindConnectionPoint(container, &table->source_iid, &point);
    int32_t status = FAILED(hr) ? connect_failure(hr, hr == CONNECT_E_NOCONNECTION ? 459 : 0) : 0;
    IConnectionPointContainer_Release(container);
    if (status) return status;
    if (!target->owner || target->generation != generation) {
        IConnectionPoint_Release(point);
        return 0;
    }

    EventSubscription *subscription = malloc(sizeof(*subscription));
    EventSink *sink = malloc(sizeof(*sink));
    if (!subscription || !sink) {
        status = connect_failure(E_OUTOFMEMORY, 0);
        free(subscription);
        free(sink);
        IConnectionPoint_Release(point);
        return status;
    }
    event_target_retain(target);
    *sink = (EventSink){
        .iface = {.lpVtbl = &sink_vtable}, .references = 1, .target = target,
        .table = table, .thread = thread, .active = 1
    };
    *subscription = (EventSubscription){.references = 2, .point = point, .sink = sink};
    target->connection = subscription; /* Published before Advise can call back. */
    SetErrorInfo(0, NULL);
    if (!target->owner || target->generation != generation) {
        if (target->connection == subscription) {
            target->connection = NULL;
            com_event_invalidate(subscription);
            (void)subscription_release(subscription);
        }
        (void)subscription_release(subscription);
        return 0;
    }

    DWORD cookie = 0;
    hr = IConnectionPoint_Advise(point, (IUnknown *)&sink->iface, &cookie);
    status = FAILED(hr) ? connect_failure(hr, 0) : 0;
    if (SUCCEEDED(hr)) subscription->cookie = cookie;
    if (status && target->connection == subscription) {
        target->connection = NULL;
        com_event_invalidate(subscription);
        (void)subscription_release(subscription);
    }
    /* A reentrant replacement may already have dropped the owner's reference.
       The local reference keeps cookie/output storage alive until Advise returns. */
    (void)subscription_release(subscription);
    return status;
}
#endif
