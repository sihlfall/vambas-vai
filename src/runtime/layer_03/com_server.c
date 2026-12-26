#ifdef _WIN32
#define COBJMACROS
#include "com_server.h"
#include "../layer_03/com_event_sources.h"
#include "../layer_03/com_public.h"
#include "../layer_03/com_errors.h"
#include "com_dispatch.h"
#include "ocx.h"
#include "../layer_02/internal.h"
#include "../layer_02/declare.h"
#include <stdlib.h>

typedef struct {
 IClassFactory iface;
 ULONG references;
 DWORD thread;
 const VbaComClass *contract;
 const VbaOcxClass *ocx;
 VbaComTypeBinding *bindings[];
} Factory;
static LONG factories,locks;
static HRESULT sta(void){APTTYPE t;APTTYPEQUALIFIER q;HRESULT hr=CoGetApartmentType(&t,&q);return FAILED(hr)?hr:t==APTTYPE_STA || t==APTTYPE_MAINSTA?S_OK:RPC_E_WRONG_THREAD;}
static ULONG STDMETHODCALLTYPE retain(IClassFactory *iface){Factory *f=(Factory*)iface;if(f->thread!=GetCurrentThreadId())return 0;return ++f->references;}
static ULONG STDMETHODCALLTYPE release(IClassFactory *iface){
 Factory *f=(Factory*)iface;if(f->thread!=GetCurrentThreadId())return 0;ULONG n=--f->references;
 if(!n){for(uint64_t i=0;i<=f->contract->native_type->interface_count;i++)com_type_release(f->bindings[i]);InterlockedDecrement(&factories);free(f);}return n;
}
static HRESULT STDMETHODCALLTYPE query(IClassFactory *iface,REFIID iid,void **out){
 if(!out)return E_POINTER;*out=NULL;Factory *f=(Factory*)iface;if(f->thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
 if(!IsEqualIID(iid,&IID_IUnknown) && !IsEqualIID(iid,&IID_IClassFactory))return E_NOINTERFACE;
 retain(iface);*out=iface;return S_OK;
}
static HRESULT STDMETHODCALLTYPE create(IClassFactory *iface,IUnknown *outer,REFIID iid,void **out){
 if(!out)return E_POINTER;*out=NULL;Factory *f=(Factory*)iface;if(f->thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
 if(outer)return CLASS_E_NOAGGREGATION;
 HRESULT hr=sta();if(FAILED(hr))return hr;
 retain(iface);VbaErrState saved=vbvrt_err_save();int32_t dll_error=vbvrt_declare_last_error();int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
 VbaObject *owner=NULL;IDispatch *dispatch=NULL;int32_t status=vbv_class_construct(&owner,f->contract->native_type,error);
 IErrorInfo *published=NULL;
 if(status){
  hr=status==7?E_OUTOFMEMORY:com_exception_snapshot(NULL,&published,status,iid);
 }else{
  hr = f->ocx ? com_ocx_attach(owner, f->ocx) : S_OK;
  if(SUCCEEDED(hr))hr=com_public_export(owner,&dispatch);
  if(SUCCEEDED(hr))hr=IDispatch_QueryInterface(dispatch,iid,out);
 }
 if(dispatch)IDispatch_Release(dispatch);vbv_object_clear(&owner);release(iface);
 (void)SetErrorInfo(0,published);if(published)IErrorInfo_Release(published);
 vbvrt_err_restore(saved);vbv_invocation_error_pop(previous);vbvrt_declare_error_restore(dll_error);return hr;
}
static HRESULT STDMETHODCALLTYPE lock(IClassFactory *iface,BOOL value){
 Factory *f=(Factory*)iface;if(f->thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
 if(value){InterlockedIncrement(&locks);return S_OK;}
 LONG current=InterlockedCompareExchange(&locks,0,0);
 while(current>0){LONG actual=InterlockedCompareExchange(&locks,current-1,current);if(actual==current)return S_OK;current=actual;}
 return E_UNEXPECTED;
}
static IClassFactoryVtbl vtable={query,retain,release,create,lock};
static HRESULT factory(const VbaComClass *c,const VbaOcxClass *ocx,IClassFactory **out){
 if(!c || c->version!=1 || IsEqualGUID(&c->clsid,&GUID_NULL) || !c->native_type || !c->native_type->dispatch || c->native_type->reference)return E_INVALIDARG;
 HRESULT hr=sta();if(FAILED(hr))return hr;
 const VbaObjectType *type=c->native_type;
 if(type->interface_count>(SIZE_MAX-sizeof(Factory))/sizeof(VbaComTypeBinding*)-1)return E_OUTOFMEMORY;
 Factory *f=malloc(sizeof(*f)+(size_t)(type->interface_count+1)*sizeof(*f->bindings));if(!f)return E_OUTOFMEMORY;
 *f=(Factory){.iface={&vtable},.references=1,.thread=GetCurrentThreadId(),.contract=c,.ocx=ocx};
 for(uint64_t i=0;i<=type->interface_count;i++){
  f->bindings[i]=com_type_binding(i?type->interfaces[i-1].type:type);
  hr=com_type_thread(f->bindings[i]);if(FAILED(hr)){for(uint64_t j=0;j<i;j++)com_type_release(f->bindings[j]);free(f);return hr;}
  com_type_retain(f->bindings[i]);
 }
 InterlockedIncrement(&factories);*out=&f->iface;return S_OK;
}
HRESULT com_server_get_class_object(const VbaComClass *classes,size_t count,REFCLSID clsid,REFIID iid,void **out){
 if(!out)return E_POINTER;*out=NULL;if(count && !classes)return E_INVALIDARG;
 for(size_t i=0;i<count;i++)if(IsEqualGUID(clsid,&classes[i].clsid)){
  IClassFactory *f=NULL;HRESULT hr=factory(classes+i,NULL,&f);if(FAILED(hr))return hr;
  hr=IClassFactory_QueryInterface(f,iid,out);IClassFactory_Release(f);return hr;
 }
 return CLASS_E_CLASSNOTAVAILABLE;
}
HRESULT com_server_can_unload(void){return !InterlockedCompareExchange(&factories,0,0) && !InterlockedCompareExchange(&locks,0,0) && !com_source_live()?S_OK:S_FALSE;}
HRESULT com_server_register(const VbaComClass *contract,DWORD *cookie){
 if(!cookie)return E_POINTER;*cookie=0;IClassFactory *f=NULL;HRESULT hr=factory(contract,NULL,&f);if(FAILED(hr))return hr;
 hr=CoRegisterClassObject(&contract->clsid,(IUnknown*)f,CLSCTX_LOCAL_SERVER,REGCLS_MULTIPLEUSE,cookie);IClassFactory_Release(f);return hr;
}
HRESULT com_server_revoke(DWORD cookie){HRESULT hr=sta();return FAILED(hr)?hr:cookie?CoRevokeClassObject(cookie):E_INVALIDARG;}

/* A generated VB6 project uses one STA for its module globals and OLE sites. */
static LONG ocx_thread;
static int ocx_ready;
static int ocx_transition;

HRESULT vbv_ocx_get_class_object_v3(
    const VbaOcxClass *classes, size_t count, REFCLSID clsid, REFIID iid,
    void **out, const char *locale, const VbaComLibrary *library
) {
    if (!out) return E_POINTER;
    *out = NULL;
    if (!clsid || !iid) return E_INVALIDARG;
    const VbaOcxClass *end = classes + count;
    while (classes != end && !IsEqualGUID(clsid, &classes->factory.clsid)) classes++;
    if (classes == end) return CLASS_E_CLASSNOTAVAILABLE;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IClassFactory)) return E_NOINTERFACE;
    HRESULT hr = sta();
    if (FAILED(hr)) return hr;
    LONG thread = (LONG)GetCurrentThreadId();
    LONG current = InterlockedCompareExchange(&ocx_thread, thread, 0);
    if (current && current != thread) return RPC_E_WRONG_THREAD;
    if (ocx_transition) return CO_E_OBJNOTCONNECTED;
    if (!ocx_ready) {
        ocx_transition = 1;
        if (vbv_locale_startup(locale)) {
            ocx_transition = 0;
            InterlockedExchange(&ocx_thread, 0);
            return E_FAIL;
        }
        ITypeLib *info = NULL;
        hr = com_library_register(library, NULL, &info);
        if (FAILED(hr)) {
            ocx_transition = 0;
            InterlockedExchange(&ocx_thread, 0);
            return hr;
        }
        ITypeLib_Release(info);
        ocx_ready = 1;
        ocx_transition = 0;
    }
    if (classes->factory.native_type->com_events) {
        hr = com_event_register_compiled(classes->factory.native_type);
        if (FAILED(hr)) return hr;
    }
    IClassFactory *f = NULL;
    hr = factory(&classes->factory, classes, &f);
    if (FAILED(hr)) return hr;
    hr = IClassFactory_QueryInterface(f, iid, out);
    IClassFactory_Release(f);
    return hr;
}

HRESULT vbv_ocx_can_unload(
    const VbaOcxClass *classes, size_t count, const VbaComLibrary *library,
    void (*clear)(void)
) {
    LONG thread = InterlockedCompareExchange(&ocx_thread, 0, 0);
    if (!thread) return S_OK;
    if (thread != (LONG)GetCurrentThreadId() || ocx_transition || com_server_can_unload() != S_OK) return S_FALSE;
    ocx_transition = 1;
    if (clear) clear();
    for (size_t i = 0; i < count; i++) {
        com_event_unregister_source(classes[i].factory.native_type);
    }
    HRESULT hr = com_library_unregister(&library->libid);
    if (FAILED(hr)) {
        ocx_transition = 0;
        return S_FALSE;
    }
    ocx_ready = 0;
    ocx_transition = 0;
    InterlockedExchange(&ocx_thread, 0);
    return S_OK;
}
#endif
