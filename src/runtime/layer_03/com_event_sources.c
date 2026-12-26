#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define COBJMACROS /* Before any header that may include the Windows SDK. */
#endif
#include "events.h"
#ifndef _WIN32
int32_t com_source_allocation(const VbaObjectType *type,uint64_t *extra){(void)type;*extra=0;return 0;}
void com_source_initialize(VbaObject *owner){(void)owner;}
void com_source_dispose(VbaObject *owner){(void)owner;}
const void *com_source_identity(VbaObject *owner){(void)owner;return NULL;}
int32_t com_source_view_status(VbaObject *owner){(void)owner;return 0;}
int32_t com_source_query(VbaObject *owner,const void *iid,void **out){(void)owner;(void)iid;*out=NULL;return (int32_t)0x80004002u;}
int32_t com_source_fire(
    void *error, VbaObject *owner, VbaComEventDelivery *delivery, void **arguments,
    VbaEventLink *link, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    (void)owner;
    (void)delivery;
    (void)arguments;
    (void)link;
    return 0;
}
#else
#include "com_event_sources.h"
#include "com_public.h"
#include "ocx.h"
#include "../layer_02/internal.h"
#include "../layer_02/declare.h"
#include <olectl.h>
#include <stdlib.h>
#include <string.h>

/* These records live after the native payload and fixed event storage.
   Every public view has an actual SDK vtable and an explicit owner backpointer. */
typedef struct Registration {
 struct Registration *next;
 const VbaComEventTable *table;
 DWORD thread;
 uint64_t live;
} Registration;
/* A foreign sink, linked into the owner's native subscriber list. */
typedef struct Connection {
 VbaEventLink link; /* First member: a connection is found from its link. */
 uint64_t references;
 DWORD cookie;
 IUnknown *sink;
} Connection;
typedef struct {IConnectionPointContainer iface;VbaObject *owner;DWORD thread;} ContainerView;
typedef struct {
    IConnectionPoint iface;
    VbaObject *owner;
    DWORD thread;
    const IID *iid;
    VbaEventLink **links;
    uint64_t cookie;
    Connection **cookies;
    uint32_t cookie_capacity, cookie_count;
} PointView;
typedef struct {
    union {
        IDispatch iface;
        const void *native_vtable;
    };
    VbaObject *owner;
    DWORD thread;
    VbaComTypeBinding *binding;
} DispatchView;
_Static_assert(offsetof(ContainerView,owner)==sizeof(void*) && offsetof(PointView,owner)==sizeof(void*),"public source owner backpointers");
typedef struct SourceViews {
 Registration *registration;
 VbaOcxView *ocx;
 ContainerView container;
 PointView point;
 PointView properties;
 VbaEventLink *property_links;
 DispatchView dispatch;
 DispatchView interfaces[]; /* One reserved slot per native Implements entry. */
} SourceViews;
static Registration *registrations;
static LONG live_sources;
LONG com_source_live(void){return InterlockedCompareExchange(&live_sources,0,0);}
static IConnectionPointContainerVtbl container_vtable;
static IConnectionPointVtbl point_vtable;
static IDispatchVtbl dispatch_vtable;
static Registration *registration_for(const VbaObjectType *type){for(Registration *r=registrations;r;r=r->next)if(r->table->native_type==type)return r;return NULL;}
/* Views follow the owner's fixed native prefix. The flag records that
   this allocation reserved and registered them; a type registered later does not
   give older instances that space. Lookups are constant time. */
static SourceViews *source_views(VbaObject *owner){return (SourceViews*)((char*)owner+(vbvrt_object_view_end(owner->type)+7)/8*8);}
static SourceViews *source_for(VbaObject *owner){return vbvrt_object_native(owner) && (owner->flags&VBA_OBJECT_COM_SOURCE)?source_views(owner):NULL;}
static HRESULT apartment(void){APTTYPE type;APTTYPEQUALIFIER qualifier;HRESULT hr=CoGetApartmentType(&type,&qualifier);return FAILED(hr)?hr:type==APTTYPE_STA || type==APTTYPE_MAINSTA?S_OK:RPC_E_WRONG_THREAD;}
static HRESULT source_status(SourceViews *source){
 if(!source || !source->container.owner || (source->container.owner->flags&4))return CO_E_OBJNOTCONNECTED;
 return GetCurrentThreadId()==source->container.thread?S_OK:RPC_E_WRONG_THREAD;
}
int32_t com_source_view_status(VbaObject *owner) {
    SourceViews *source = source_for(owner);
    return source ? source_status(source) : S_OK;
}
static void connection_retain(Connection *connection){connection->references++;}
static void connection_release(Connection *connection){if(!--connection->references){IUnknown_Release(connection->sink);free(connection);}}
static Connection *connection_link(VbaEventLink *link){return link->kind==VBA_EVENT_LINK_CONNECTION?(Connection*)link:NULL;}
/* Unlinks every connection before the first foreign Release and chains them
   through their now unused next fields, in connection order. */
static Connection *detach_connections(PointView *point) {
    VbaEventLink **list = point->links;
    point->owner = NULL;
    free(point->cookies);
    point->cookies = NULL;
    if (!list) return NULL;
    Connection *first = NULL;
    Connection *last = NULL;
    VbaEventLink *link = *list;
    while (link) {
        VbaEventLink *next = link->next;
        Connection *connection = connection_link(link);
        if (connection) {
            event_link_remove(link);
            if (last) {
                last->link.next = &connection->link;
            } else {
                first = connection;
            }
            last = connection;
        }
        link = next;
    }
    return first;
}
/* Cookies index an open-addressing table with linear probing. Its capacity is
   a power of two and it is at most half full. Multiplying by an odd constant
   permutes the slots, so consecutive cookies take distinct home slots. Removal
   shifts later entries of the probe run back, leaving no tombstones. */
static uint32_t cookie_home(DWORD cookie, uint32_t capacity) {
    return (uint32_t)(cookie * 2654435769u) & (capacity - 1);
}

/* The slot holding cookie, or the empty slot that ends its probe run. */
static Connection **cookie_slot(Connection **cookies, uint32_t capacity, DWORD cookie) {
    uint32_t i = cookie_home(cookie, capacity);
    while (cookies[i] && cookies[i]->cookie != cookie) i = (i + 1) & (capacity - 1);
    return cookies + i;
}

static int cookie_insert(PointView *source, Connection *connection) {
    uint32_t capacity = source->cookie_capacity;
    if (((uint64_t)source->cookie_count + 1) * 2 > capacity) {
        if (capacity > UINT32_MAX / 2) return 0;
        uint32_t grown = capacity ? capacity * 2 : 8;
        uint64_t bytes = (uint64_t)grown * sizeof(Connection *);
        if (bytes > SIZE_MAX) return 0;
        Connection **cookies = malloc((size_t)bytes);
        if (!cookies) return 0;
        memset(cookies, 0, (size_t)bytes);
        for (uint32_t i = 0; i < capacity; i++) {
            Connection *entry = source->cookies[i];
            if (entry) *cookie_slot(cookies, grown, entry->cookie) = entry;
        }
        free(source->cookies);
        source->cookies = cookies;
        source->cookie_capacity = grown;
    }
    *cookie_slot(source->cookies, source->cookie_capacity, connection->cookie) = connection;
    source->cookie_count++;
    return 1;
}

/* Removes and returns the connection for cookie, or returns NULL. */
static Connection *cookie_take(PointView *source, DWORD cookie) {
    uint32_t capacity = source->cookie_capacity;
    if (!capacity) return NULL;
    Connection **cookies = source->cookies;
    Connection **slot = cookie_slot(cookies, capacity, cookie);
    Connection *connection = *slot;
    if (!connection) return NULL;
    uint32_t mask = capacity - 1;
    uint32_t i = (uint32_t)(slot - cookies);
    uint32_t j = i;
    cookies[i] = NULL;
    for (;;) {
        j = (j + 1) & mask;
        Connection *entry = cookies[j];
        if (!entry) break;
        /* An entry whose home lies cyclically in (i, j] stays reachable. */
        uint32_t home = cookie_home(entry->cookie, capacity);
        int stays = i < j ? i < home && home <= j : i < home || home <= j;
        if (stays) continue;
        cookies[i] = entry;
        cookies[j] = NULL;
        i = j;
    }
    source->cookie_count--;
    return connection;
}

HRESULT com_event_register_compiled(const VbaObjectType *type){
 if(!type || !type->com_events || type->com_events->native_type!=type || type->reference)return E_INVALIDARG;
 if(registrations && registrations->thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
 HRESULT hr=apartment();if(FAILED(hr))return hr;
 Registration *existing=registration_for(type);
 if(existing)return existing->thread==GetCurrentThreadId()?S_FALSE:RPC_E_WRONG_THREAD;
 Registration *entry=malloc(sizeof(*entry));if(!entry)return E_OUTOFMEMORY;
 *entry=(Registration){.next=registrations,.table=type->com_events,.thread=GetCurrentThreadId()};registrations=entry;return S_OK;
}
HRESULT com_event_unregister_source(const VbaObjectType *type){
 Registration **entry=&registrations;
 while(*entry && (*entry)->table->native_type!=type)entry=&(*entry)->next;
 if(!*entry)return S_FALSE;
 Registration *r=*entry;if(r->thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
 if(r->live)return HRESULT_FROM_WIN32(ERROR_BUSY);
 *entry=r->next;free(r);return S_OK;
}
int32_t com_source_allocation(const VbaObjectType *type,uint64_t *extra){
 *extra=0;Registration *r=registration_for(type);if(!r && !type->dispatch)return 0;
 if(r){
  if(r->thread!=GetCurrentThreadId())return (int32_t)RPC_E_WRONG_THREAD;
  HRESULT hr=apartment();if(FAILED(hr))return (int32_t)hr;
 }
 HRESULT hr=com_type_thread(com_type_binding(type));if(FAILED(hr))return (int32_t)hr;
 for(uint64_t i=0;i<type->interface_count;i++){hr=com_type_thread(com_type_binding(type->interfaces[i].type));if(FAILED(hr))return (int32_t)hr;}
 if(type->interface_count>(SIZE_MAX-sizeof(SourceViews)-7)/sizeof(DispatchView))return 7;
 *extra=(8-vbvrt_object_view_end(type)%8)%8+sizeof(SourceViews)+type->interface_count*sizeof(DispatchView);return 0;
}
void com_source_initialize(VbaObject *owner){
 if(!(owner->flags&VBA_OBJECT_COM_STORAGE))return;
 Registration *r=registration_for(owner->type);if(!r && !owner->type->dispatch)return;
 SourceViews *source=source_views(owner);
 DWORD thread=GetCurrentThreadId();
 *source=(SourceViews){.registration=r,.container={{&container_vtable},owner,thread},.dispatch={.iface={&dispatch_vtable},.owner=owner,.thread=thread,.binding=com_type_binding(owner->type)}};
    if (r) {
        source->point = (PointView){
            .iface = {&point_vtable}, .owner = owner, .thread = thread,
            .iid = &r->table->source_iid, .links = event_subscribers(owner),
        };
    }
 com_type_retain(source->dispatch.binding);
    for (uint64_t i = 0; i < owner->type->interface_count; i++) {
        const VbaObjectType *type = owner->type->interfaces[i].type;
        const VbaComReference *reference = type->reference;
        VbaComTypeBinding *binding = com_type_binding(type);
        DispatchView view = {.iface = {&dispatch_vtable}, .owner = owner, .thread = thread, .binding = binding};
        if (reference && reference->implementation) {
            view.native_vtable = reference->implementation;
        }
        source->interfaces[i] = view;
        com_type_retain(binding);
    }
 if(r)r->live++;InterlockedIncrement(&live_sources);owner->flags|=VBA_OBJECT_COM_SOURCE;
}
void com_source_dispose(VbaObject *owner){
 SourceViews *source=source_for(owner);if(!source)return;
 owner->flags&=~(uint32_t)VBA_OBJECT_COM_SOURCE;
 source->container.owner=NULL;
 Connection *connections=detach_connections(&source->point);
 Connection *properties=detach_connections(&source->properties);
 int32_t dll_error=vbvrt_declare_last_error();VbaErrState saved=vbvrt_err_save();int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
 ocx_view_dispose(source->ocx);
 while(connections){Connection *next=(Connection*)connections->link.next;connections->link.next=NULL;connection_release(connections);connections=next;}
 while(properties){Connection *next=(Connection*)properties->link.next;properties->link.next=NULL;connection_release(properties);properties=next;}
 if(source->registration)source->registration->live--;
 com_type_release(source->dispatch.binding);
 for(uint64_t i=0;i<owner->type->interface_count;i++)com_type_release(source->interfaces[i].binding);
 InterlockedDecrement(&live_sources);
 vbvrt_err_restore(saved);vbv_invocation_error_pop(previous);vbvrt_declare_error_restore(dll_error);
}
HRESULT com_ocx_attach(VbaObject *owner, const VbaOcxClass *type) {
    SourceViews *source = source_for(owner);
    HRESULT hr = source_status(source);
    if (FAILED(hr)) return hr;
    if (source->ocx) return E_UNEXPECTED;
    VbaOcxView *view = ocx_view_create(owner, type);
    if (!view) return E_OUTOFMEMORY;
    source->ocx = view;
    if (type->kind == VBA_OCX_CONTROL) {
        source->properties = (PointView){
            .iface = {&point_vtable}, .owner = owner, .thread = source->container.thread,
            .iid = &IID_IPropertyNotifySink, .links = &source->property_links,
        };
    }
    return ocx_view_prepare(view);
}
const void *com_source_identity(VbaObject *owner){
 SourceViews *source=source_for(owner);return source && SUCCEEDED(source_status(source))?vbvrt_object_unknown(owner):NULL;
}
const VbaComEventTable *com_source_events(VbaObject *owner){SourceViews *source=source_for(owner);return source && source->registration && SUCCEEDED(source_status(source))?source->registration->table:NULL;}
VbaObject *com_source_recover(IUnknown *identity,const VbaComEventTable *table){
 VbaObject *owner=vbvrt_object_owner((VbaObject*)identity);
 if(!vbvrt_object_native(owner))return NULL;
 SourceViews *s=source_for(owner);
 if(!owner->references || (owner->flags&4) || (s && FAILED(source_status(s))))return NULL;
 if(table && (!s || !s->registration || s->registration->table!=table))return NULL;
 vbv_object_retain(owner);return owner;
}
HRESULT com_event_export_source(VbaObject *owner,IConnectionPointContainer **out){
 if(!out)return E_POINTER;*out=NULL;
 SourceViews *source=source_for(owner);if(!source || !source->registration)return E_NOINTERFACE;
 HRESULT hr=source_status(source);if(FAILED(hr))return hr;
 vbv_object_retain(owner);*out=&source->container.iface;return S_OK;
}
static HRESULT source_query(VbaObject *owner,DWORD thread,REFIID iid,void **out){
 if(!out)return E_POINTER;*out=NULL;
 if(!iid)return E_POINTER;
 if(thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
 SourceViews *source=source_for(owner);HRESULT hr=source_status(source);if(FAILED(hr))return hr;
 if(IsEqualIID(iid,&IID_IUnknown))*out=vbvrt_object_unknown(owner);
 else if(IsEqualIID(iid,&IID_IConnectionPointContainer) && (source->point.iid || source->properties.iid))*out=&source->container.iface;
 else if(IsEqualIID(iid,&IID_IConnectionPoint) && source->registration)*out=&source->point.iface;
 else if(IsEqualIID(iid,&IID_IDispatch) && owner->type->dispatch)*out=&source->dispatch.iface;
 else {
  if(source->dispatch.binding && IsEqualIID(iid,com_type_iid(source->dispatch.binding)))*out=&source->dispatch.iface;
    for (uint64_t i = 0; !*out && i < owner->type->interface_count; i++) {
        const VbaObjectType *type = owner->type->interfaces[i].type;
        const VbaComReference *reference = type->reference;
        DispatchView *view = &source->interfaces[i];
        if (reference && !memcmp(iid, reference->iid, sizeof(reference->iid))) {
            if (reference->implementation) {
                *out = view;
            } else {
                *out = vbvrt_object_interface(owner, i);
            }
        } else if (view->binding && IsEqualIID(iid, com_type_iid(view->binding))) {
            *out = &view->iface;
        }
    }
  if(!*out)*out=ocx_view_query(source->ocx,iid);
  if(!*out)return E_NOINTERFACE;
 }
 hr=source_status(source);if(FAILED(hr)){*out=NULL;return hr;}
 vbv_object_retain(owner);return S_OK;
}
static ULONG source_addref(VbaObject *owner){SourceViews *source=source_for(owner);if(FAILED(source_status(source)))return 0;vbv_object_retain(owner);return (ULONG)owner->references;}
static ULONG source_release(VbaObject *owner){
 SourceViews *source=source_for(owner);if(FAILED(source_status(source)))return 0;ULONG remaining=(ULONG)(owner->references-1);
 int32_t dll_error=vbvrt_declare_last_error();VbaErrState saved=vbvrt_err_save();int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
 vbv_object_clear(&owner);vbvrt_err_restore(saved);vbv_invocation_error_pop(previous);vbvrt_declare_error_restore(dll_error);return remaining;
}
int32_t com_source_query(VbaObject *owner,const void *iid,void **out){
 *out=NULL;SourceViews *source=source_for(owner);if(!source)return E_NOINTERFACE;
 return source_query(owner,source->container.thread,(REFIID)iid,out);
}
IDispatch *com_source_dispatch(VbaObject *owner){
 SourceViews *source=source_for(owner);
 return source && owner->type->dispatch && SUCCEEDED(source_status(source))?&source->dispatch.iface:NULL;
}
HRESULT com_public_export(VbaObject *owner,IDispatch **out){
 if(!out)return E_POINTER;
 SourceViews *source=source_for(owner);if(!source || !owner->type->dispatch)return E_NOINTERFACE;
 HRESULT hr=source_status(source);if(FAILED(hr))return hr;
 vbv_object_retain(owner);*out=&source->dispatch.iface;return S_OK;
}
HRESULT STDMETHODCALLTYPE vbv_com_interface_query(IDispatch *iface, REFIID iid, void **out) {
    DispatchView *view = (DispatchView *)iface;
    return source_query(view->owner, view->thread, iid, out);
}

ULONG STDMETHODCALLTYPE vbv_com_interface_retain(IDispatch *iface) {
    DispatchView *view = (DispatchView *)iface;
    return view->thread == GetCurrentThreadId() ? source_addref(view->owner) : 0;
}

ULONG STDMETHODCALLTYPE vbv_com_interface_release(IDispatch *iface) {
    DispatchView *view = (DispatchView *)iface;
    return view->thread == GetCurrentThreadId() ? source_release(view->owner) : 0;
}

int32_t vbv_com_interface_receiver(VbaObjectView **out, IDispatch *iface) {
    DispatchView *view = (DispatchView *)iface;
    SourceViews *source = source_for(view->owner);
    HRESULT hr = source_status(source);
    if (FAILED(hr)) return hr;

    vbv_object_retain(view->owner);
    *out = vbvrt_object_interface(view->owner, (uint64_t)(view - source->interfaces));
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE dispatch_type_count(IDispatch *iface,UINT *out){
 if(((DispatchView*)iface)->thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
 if(!out)return E_POINTER;*out=((DispatchView*)iface)->binding?1:0;return S_OK;
}
static HRESULT STDMETHODCALLTYPE dispatch_type_info(IDispatch *iface,UINT index,LCID locale,ITypeInfo **out){
 (void)locale;DispatchView *view=(DispatchView*)iface;if(view->thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
 if(!out)return E_POINTER;*out=NULL;if(index)return DISP_E_BADINDEX;return com_type_info(view->binding,out);
}
static HRESULT STDMETHODCALLTYPE dispatch_names(IDispatch *iface,REFIID iid,LPOLESTR *names,UINT count,LCID locale,DISPID *out){
 DispatchView *view=(DispatchView*)iface;if(view->thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
 return com_public_names(view->owner,view->binding,iid,names,count,locale,out);
}
static HRESULT STDMETHODCALLTYPE dispatch_invoke(IDispatch *iface,DISPID member,REFIID iid,LCID locale,WORD flags,DISPPARAMS *params,VARIANT *result,EXCEPINFO *exception,UINT *bad){
 DispatchView *view=(DispatchView*)iface;if(view->thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
 return com_public_invoke(view->owner,view->binding,member,iid,locale,flags,params,result,exception,bad, vbvrt_com_call_locale());
}
static IDispatchVtbl dispatch_vtable={vbv_com_interface_query,vbv_com_interface_retain,vbv_com_interface_release,dispatch_type_count,dispatch_type_info,dispatch_names,dispatch_invoke};
static HRESULT STDMETHODCALLTYPE container_query(IConnectionPointContainer *iface,REFIID iid,void **out){return source_query(((ContainerView*)iface)->owner,((ContainerView*)iface)->thread,iid,out);}
static ULONG STDMETHODCALLTYPE container_addref(IConnectionPointContainer *iface){return ((ContainerView*)iface)->thread==GetCurrentThreadId()?source_addref(((ContainerView*)iface)->owner):0;}
static ULONG STDMETHODCALLTYPE container_release(IConnectionPointContainer *iface){return ((ContainerView*)iface)->thread==GetCurrentThreadId()?source_release(((ContainerView*)iface)->owner):0;}
static HRESULT STDMETHODCALLTYPE point_query(IConnectionPoint *iface, REFIID iid, void **out) {
    PointView *point = (PointView *)iface;
    if (!iid || !IsEqualIID(iid, &IID_IConnectionPoint)) {
        return source_query(point->owner, point->thread, iid, out);
    }
    if (!out) return E_POINTER;
    *out = NULL;
    if (point->thread != GetCurrentThreadId()) return RPC_E_WRONG_THREAD;
    HRESULT hr = source_status(source_for(point->owner));
    if (FAILED(hr)) return hr;
    vbv_object_retain(point->owner);
    *out = iface;
    return S_OK;
}
static ULONG STDMETHODCALLTYPE point_addref(IConnectionPoint *iface){return ((PointView*)iface)->thread==GetCurrentThreadId()?source_addref(((PointView*)iface)->owner):0;}
static ULONG STDMETHODCALLTYPE point_release(IConnectionPoint *iface){return ((PointView*)iface)->thread==GetCurrentThreadId()?source_release(((PointView*)iface)->owner):0;}
static HRESULT STDMETHODCALLTYPE container_find(
    IConnectionPointContainer *iface, REFIID iid, IConnectionPoint **out
) {
    if (!out) return E_POINTER;
    *out = NULL;
    if (!iid) return E_POINTER;
    ContainerView *container = (ContainerView *)iface;
    if (container->thread != GetCurrentThreadId()) return RPC_E_WRONG_THREAD;
    SourceViews *source = source_for(container->owner);
    HRESULT hr = source_status(source);
    if (FAILED(hr)) return hr;
    PointView *point = &source->point;
    if (!point->iid || !IsEqualIID(iid, point->iid)) point = &source->properties;
    if (!point->iid || !IsEqualIID(iid, point->iid)) return CONNECT_E_NOCONNECTION;
    vbv_object_retain(container->owner);
    *out = &point->iface;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE point_interface(IConnectionPoint *iface, IID *out) {
    if (!out) return E_POINTER;
    PointView *point = (PointView *)iface;
    if (point->thread != GetCurrentThreadId()) return RPC_E_WRONG_THREAD;
    HRESULT hr = source_status(source_for(point->owner));
    if (FAILED(hr)) return hr;
    *out = *point->iid;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE point_container(IConnectionPoint *iface, IConnectionPointContainer **out) {
    PointView *point = (PointView *)iface;
    return source_query(point->owner, point->thread, &IID_IConnectionPointContainer, (void **)out);
}
static HRESULT STDMETHODCALLTYPE point_advise(IConnectionPoint *iface, IUnknown *unknown, DWORD *cookie) {
    if (!cookie) return E_POINTER;
    *cookie = 0;
    if (!unknown) return E_POINTER;
    PointView *point = (PointView *)iface;
    if (point->thread != GetCurrentThreadId()) return RPC_E_WRONG_THREAD;
    VbaObject *owner = point->owner;
    HRESULT hr = source_status(source_for(owner));
    if (FAILED(hr)) return hr;
    if (!point->links) return CONNECT_E_CANNOTCONNECT;
    if (point->cookie == UINT32_MAX) return CONNECT_E_ADVISELIMIT;
    Connection *connection = malloc(sizeof(*connection));
    if (!connection) return E_OUTOFMEMORY;

    vbv_object_retain(owner);
    DWORD reserved = (DWORD)++point->cookie;
    IUnknown *sink = NULL;
    SetErrorInfo(0, NULL);
    hr = IUnknown_QueryInterface(unknown, point->iid, (void **)&sink);
    if (FAILED(hr) || !sink) {
        free(connection);
        hr = CONNECT_E_CANNOTCONNECT;
    } else {
        *connection = (Connection){
            .link = {.kind = VBA_EVENT_LINK_CONNECTION},
            .references = 1, .cookie = reserved, .sink = sink,
        };
        if (!cookie_insert(point, connection)) {
            connection_release(connection);
            hr = E_OUTOFMEMORY;
        } else {
            event_link_append(point->links, &connection->link);
            *cookie = reserved;
            hr = S_OK;
        }
    }
    vbv_object_clear(&owner);
    return hr;
}
static HRESULT STDMETHODCALLTYPE point_unadvise(IConnectionPoint *iface, DWORD cookie) {
    PointView *point = (PointView *)iface;
    if (point->thread != GetCurrentThreadId()) return RPC_E_WRONG_THREAD;
    VbaObject *owner = point->owner;
    HRESULT hr = source_status(source_for(owner));
    if (FAILED(hr)) return hr;
    Connection *old = cookie_take(point, cookie);
    if (!old) return CONNECT_E_NOCONNECTION;
    vbv_object_retain(owner);
    event_link_remove(&old->link);
    connection_release(old);
    vbv_object_clear(&owner);
    return S_OK;
}

/* Point enumerators anchor the owner. Connection enumerators own a snapshot
   of sink references, independently of the source and later Unadvise calls. */
typedef struct Enumeration {
 union {IEnumConnectionPoints points;IEnumConnections connections;} iface;
 LONG references;
 DWORD thread;
 int points;
 VbaObject *owner;
 ULONG index,count;
 CONNECTDATA data[];
} Enumeration;
static IEnumConnectionPointsVtbl points_vtable;
static IEnumConnectionsVtbl connections_vtable;
static HRESULT enum_status(Enumeration *e){return e->thread!=GetCurrentThreadId()?RPC_E_WRONG_THREAD:e->references<=0?CO_E_OBJNOTCONNECTED:S_OK;}
static ULONG enum_retain(Enumeration *e){if(FAILED(enum_status(e)))return 0;return (ULONG)InterlockedIncrement(&e->references);}
static ULONG enum_release(Enumeration *e){
 if(FAILED(enum_status(e)))return 0;LONG remaining=InterlockedDecrement(&e->references);
 if(!remaining){
  if(e->points)vbv_object_clear(&e->owner);
  else for(ULONG i=0;i<e->count;i++)IUnknown_Release(e->data[i].pUnk);
  free(e);
 }
 return (ULONG)remaining;
}
static HRESULT enum_query(Enumeration *e,REFIID iid,void **out){
 if(!out)return E_POINTER;*out=NULL;HRESULT hr=enum_status(e);if(FAILED(hr))return hr;
 if(!IsEqualIID(iid,&IID_IUnknown) && !IsEqualIID(iid,e->points?&IID_IEnumConnectionPoints:&IID_IEnumConnections))return E_NOINTERFACE;
 enum_retain(e);*out=e;return S_OK;
}
static HRESULT STDMETHODCALLTYPE points_query(IEnumConnectionPoints *iface,REFIID iid,void **out){return enum_query((Enumeration*)iface,iid,out);}
static ULONG STDMETHODCALLTYPE points_addref(IEnumConnectionPoints *iface){return enum_retain((Enumeration*)iface);}
static ULONG STDMETHODCALLTYPE points_release(IEnumConnectionPoints *iface){return enum_release((Enumeration*)iface);}
static HRESULT STDMETHODCALLTYPE connections_query(IEnumConnections *iface,REFIID iid,void **out){return enum_query((Enumeration*)iface,iid,out);}
static ULONG STDMETHODCALLTYPE connections_addref(IEnumConnections *iface){return enum_retain((Enumeration*)iface);}
static ULONG STDMETHODCALLTYPE connections_release(IEnumConnections *iface){return enum_release((Enumeration*)iface);}
static Enumeration *enum_allocate(int points,ULONG count,int node_space){
 size_t element=sizeof(CONNECTDATA)+(node_space?sizeof(Connection*):0);
 if((uint64_t)count>(SIZE_MAX-sizeof(Enumeration))/element)return NULL;
 Enumeration *e=malloc(sizeof(*e)+(size_t)count*element);if(!e)return NULL;
 *e=(Enumeration){.references=1,.thread=GetCurrentThreadId(),.points=points,.count=count};
 if(points)e->iface.points.lpVtbl=&points_vtable;else e->iface.connections.lpVtbl=&connections_vtable;
 return e;
}
static HRESULT STDMETHODCALLTYPE container_enum(IConnectionPointContainer *iface, IEnumConnectionPoints **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    ContainerView *container = (ContainerView *)iface;
    if (container->thread != GetCurrentThreadId()) return RPC_E_WRONG_THREAD;
    SourceViews *source = source_for(container->owner);
    HRESULT hr = source_status(source);
    if (FAILED(hr)) return hr;
    Enumeration *e = enum_allocate(1, 0, 0);
    if (!e) return E_OUTOFMEMORY;
    e->count = (source->point.iid != NULL) + (source->properties.iid != NULL);
    e->owner = container->owner;
    vbv_object_retain(e->owner);
    *out = &e->iface.points;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE point_enum(IConnectionPoint *iface, IEnumConnections **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    PointView *point = (PointView *)iface;
    if (point->thread != GetCurrentThreadId()) return RPC_E_WRONG_THREAD;
    VbaObject *owner = point->owner;
    HRESULT hr = source_status(source_for(owner));
    if (FAILED(hr)) return hr;
    ULONG count = point->cookie_count;
    Enumeration *e = enum_allocate(0, count, 1);
    if (!e) return E_OUTOFMEMORY;

    vbv_object_retain(owner);
    Connection **nodes = (Connection **)(e->data + count);
    ULONG index = 0;
    /* Capture the connections in order before calling foreign AddRef. */
    for (VbaEventLink *link = point->links ? *point->links : NULL; link; link = link->next) {
        Connection *connection = connection_link(link);
        if (!connection) continue;
        connection_retain(connection);
        nodes[index++] = connection;
    }
    for (ULONG i = 0; i < count; ++i) {
        Connection *connection = nodes[i];
        IUnknown *sink = connection->sink;
        IUnknown_AddRef(sink);
        e->data[i] = (CONNECTDATA){.pUnk = sink, .dwCookie = connection->cookie};
        connection_release(connection);
    }
    vbv_object_clear(&owner);
    *out = &e->iface.connections;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE points_next(
    IEnumConnectionPoints *iface, ULONG count, IConnectionPoint **out, ULONG *fetched
) {
    if (fetched) *fetched = 0;
    if ((count && !out) || (count > 1 && !fetched)) return E_POINTER;
    Enumeration *e = (Enumeration *)iface;
    HRESULT hr = enum_status(e);
    if (FAILED(hr)) return hr;
    SourceViews *source = source_for(e->owner);
    ULONG available = e->count - e->index;
    ULONG taken = count < available ? count : available;
    for (ULONG i = 0; i < taken; ++i) {
        vbv_object_retain(e->owner);
        out[i] = source->point.iid && e->index == 0 ?
            &source->point.iface : &source->properties.iface;
        ++e->index;
    }
    if (fetched) *fetched = taken;
    return taken == count ? S_OK : S_FALSE;
}
static HRESULT STDMETHODCALLTYPE connections_next(IEnumConnections *iface,ULONG count,CONNECTDATA *out,ULONG *fetched){
 Enumeration *e=(Enumeration*)iface;if(fetched)*fetched=0;if((count && !out) || (count>1 && !fetched))return E_POINTER;
 HRESULT hr=enum_status(e);if(FAILED(hr))return hr;enum_retain(e);
 ULONG start=e->index,available=e->count-start,taken=count<available?count:available;e->index+=taken;
 for(ULONG i=0;i<taken;i++){IUnknown_AddRef(e->data[start+i].pUnk);out[i]=e->data[start+i];}
 if(fetched)*fetched=taken;hr=taken==count?S_OK:S_FALSE;enum_release(e);return hr;
}
static HRESULT enum_skip(Enumeration *e,ULONG count){
 HRESULT hr=enum_status(e);if(FAILED(hr))return hr;enum_retain(e);ULONG available=e->count-e->index,taken=count<available?count:available;e->index+=taken;hr=taken==count?S_OK:S_FALSE;enum_release(e);return hr;
}
static HRESULT enum_reset(Enumeration *e){HRESULT hr=enum_status(e);if(FAILED(hr))return hr;enum_retain(e);e->index=0;enum_release(e);return S_OK;}
static HRESULT enum_clone(Enumeration *e,void **out){
 if(!out)return E_POINTER;*out=NULL;HRESULT hr=enum_status(e);if(FAILED(hr))return hr;enum_retain(e);
 Enumeration *copy=enum_allocate(e->points,e->points?0:e->count,0);
 if(!copy)hr=E_OUTOFMEMORY;
 else {
  copy->count=e->count;copy->index=e->index;copy->owner=e->owner;
  if(e->points)vbv_object_retain(copy->owner);
  else for(ULONG i=0;i<e->count;i++){IUnknown_AddRef(e->data[i].pUnk);copy->data[i]=e->data[i];}
  *out=copy;
 }
 enum_release(e);return hr;
}
static HRESULT STDMETHODCALLTYPE points_skip(IEnumConnectionPoints *iface,ULONG count){return enum_skip((Enumeration*)iface,count);}
static HRESULT STDMETHODCALLTYPE points_reset(IEnumConnectionPoints *iface){return enum_reset((Enumeration*)iface);}
static HRESULT STDMETHODCALLTYPE points_clone(IEnumConnectionPoints *iface,IEnumConnectionPoints **out){return enum_clone((Enumeration*)iface,(void**)out);}
static HRESULT STDMETHODCALLTYPE connections_skip(IEnumConnections *iface,ULONG count){return enum_skip((Enumeration*)iface,count);}
static HRESULT STDMETHODCALLTYPE connections_reset(IEnumConnections *iface){return enum_reset((Enumeration*)iface);}
static HRESULT STDMETHODCALLTYPE connections_clone(IEnumConnections *iface,IEnumConnections **out){return enum_clone((Enumeration*)iface,(void**)out);}
static IEnumConnectionPointsVtbl points_vtable={points_query,points_addref,points_release,points_next,points_skip,points_reset,points_clone};
static IEnumConnectionsVtbl connections_vtable={connections_query,connections_addref,connections_release,connections_next,connections_skip,connections_reset,connections_clone};
static IConnectionPointContainerVtbl container_vtable={container_query,container_addref,container_release,container_enum,container_find};
static IConnectionPointVtbl point_vtable={point_query,point_addref,point_release,point_interface,point_container,point_advise,point_unadvise,point_enum};

int32_t com_source_property_changed(VbaObject *owner, const VbaString *name) {
    owner = vbvrt_object_owner(owner);
    SourceViews *source = source_for(owner);
    if (FAILED(source_status(source)) || !source->properties.cookie_count) return 0;

    DISPID id = DISPID_UNKNOWN;
    LPOLESTR key = (LPOLESTR)name->data;
    if (key && *key) {
        com_public_names(owner, source->dispatch.binding, &IID_NULL, &key, 1, LOCALE_USER_DEFAULT, &id);
    }

    /* The VB6 probe observed a snapshot of the sinks at the start of OnChanged. */
    vbv_object_retain(owner);
    int32_t dll_error = vbvrt_declare_last_error();
    VbaErrState saved = vbvrt_err_save();
    int32_t error[4] = {0};
    void *previous = vbv_invocation_error_push(error);
    IErrorInfo *previous_info = NULL;
    GetErrorInfo(0, &previous_info);

    IEnumConnections *connections = NULL;
    HRESULT hr = point_enum(&source->properties.iface, &connections);
    if (SUCCEEDED(hr)) {
        Enumeration *snapshot = (Enumeration *)connections;
        for (ULONG i = 0; i < snapshot->count; ++i) {
            IPropertyNotifySink *sink = (IPropertyNotifySink *)snapshot->data[i].pUnk;
            IPropertyNotifySink_OnChanged(sink, id);
        }
        IEnumConnections_Release(connections);
    }
    vbv_object_clear(&owner);
    SetErrorInfo(0, previous_info);
    if (previous_info) IErrorInfo_Release(previous_info);
    vbv_invocation_error_pop(previous);
    vbvrt_err_restore(saved);
    vbvrt_declare_error_restore(dll_error);
    return hr == E_OUTOFMEMORY ? 7 : 0;
}

int32_t com_source_fire(
    void *error, VbaObject *owner, VbaComEventDelivery *delivery, void **arguments,
    VbaEventLink *link, const VbaLocale *conversion_locale
) {
    SourceViews *source = source_for(owner);
    if (FAILED(source_status(source))) return 0;
    Connection *connection = connection_link(link);
    if (!connection) return 0;
    connection_retain(connection);
    uint32_t column = delivery->pending_column;
    if (column) {
        const VbaComEventTable *table = source->registration->table;
        if (column <= table->count) delivery->sender = table->events[column - 1].sender;
        delivery->pending_column = 0;
    }
    if (!delivery->sender) {
        connection_release(connection);
        return 5;
    }
    /* The compiler supplies a sender for every native exported event. The
       loop owns connection lifetime and isolates each sink's error state. */
    int32_t foreign_error[4] = {0};
    void *invocation = vbv_invocation_error_push(foreign_error);
    if (error) memset(error, 0, sizeof(int32_t));
    VbaErrState caller = vbvrt_err_save();
    int32_t status = delivery->sender(
        foreign_error, connection->sink, arguments, conversion_locale
    );

    /* Disconnect during Invoke can make this the final foreign Release. */
    int32_t cleanup_error[4] = {0};
    void *previous = vbv_invocation_error_push(cleanup_error);
    int32_t dll_error = vbvrt_declare_last_error();
    connection_release(connection);
    vbvrt_declare_error_restore(dll_error);
    vbv_invocation_error_pop(previous);
    vbv_invocation_error_pop(invocation);
    vbvrt_err_restore(caller);
    if (status) vbvrt_invocation_error_status(status);
    return status;
}
#endif
