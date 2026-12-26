#ifdef _WIN32
#define COBJMACROS
#endif
#include "com_dispatch.h"
#include "com_call.h"
#include "../layer_02/declare.h"
#include "../layer_02/errors_internal.h"
#include "../layer_02/internal.h"
#include "../layer_02/marshal_new.h"
#include "events.h"
#include "com_event_sources.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#ifdef _WIN32
#include <objbase.h>
#include <oleauto.h>
#include <oaidl.h>
#include <ocidl.h>

/* A foreign object is held as its own IDispatch pointer. The slot owns one
   reference and retain/clear go through its IUnknown slots. */

/* Native objects forward Automation calls on their shared vtable only to their
   embedded event-source view. */
int32_t com_object_delegate(VbaObject *object,void **out){
 *out=NULL;
 IDispatch *view=com_source_dispatch(object);
 if(view){*out=view;return S_OK;}
 return E_NOTIMPL;
}

HRESULT vbv_com_dispatch_import(VbaObject **out,IUnknown *source){
 if(!out || !source)return E_POINTER;
 int32_t dll_error=vbvrt_declare_last_error();VbaErrState saved=vbvrt_err_save();int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
 IDispatch *dispatch=NULL;IUnknown *identity=NULL;
 HRESULT hr=IUnknown_QueryInterface(source,&IID_IDispatch,(void**)&dispatch);
 if(SUCCEEDED(hr))hr=IUnknown_QueryInterface(source,&IID_IUnknown,(void**)&identity);
 if(SUCCEEDED(hr)){
  /* Recover local storage, preserving an implemented interface on round trips. */
  VbaObject *local=com_source_recover(identity,NULL);
  IUnknown_Release(identity);
  if(local){
   IDispatch_Release(dispatch);
   const VbaObjectView *view = vbvrt_object_view((VbaObject *)source);
   *out = view && view->contract->type ? (VbaObject *)source : local;
  }else{
   *out=(VbaObject*)dispatch;
  }
 }else if(dispatch){
  IDispatch_Release(dispatch);
 }
 vbv_invocation_error_pop(previous);vbvrt_err_restore(saved);vbvrt_declare_error_restore(dll_error);
 return hr;
}
HRESULT vbv_com_dispatch_export(IDispatch **out,VbaObject *source){
 if(!out)return E_POINTER;
 if(!source){*out=NULL;return S_OK;}
 int32_t dll_error=vbvrt_declare_last_error();VbaErrState saved=vbvrt_err_save();int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
 HRESULT hr;
 IDispatch *dispatch=NULL;
 const VbaObjectView *view=vbvrt_object_view(source);
 if(view && view->contract->type){
  hr=com_source_view_status(view->owner);
  if (SUCCEEDED(hr)) {
   vbv_object_retain(source);
   dispatch = (IDispatch *)source;
  }
 }else if(!vbvrt_object_native(source)){
  /* A foreign object is exported as itself. */
  hr=IUnknown_QueryInterface((IUnknown*)source,&IID_IDispatch,(void**)&dispatch);
 }else{
  vbv_object_retain(source);
  const VbaNativeState *native = source->type->native;
  if (native && native->export_dispatch) {
   hr = native->export_dispatch((void **)&dispatch, source);
  } else {
   IUnknown *identity = (IUnknown *)com_event_identity(source);
   hr = source->type->dispatch ?
    com_public_export(source, &dispatch)
   : identity ? IUnknown_QueryInterface(identity, &IID_IDispatch, (void **)&dispatch)
   : E_NOINTERFACE;
  }
  vbv_object_clear(&source);
 }
 vbv_invocation_error_pop(previous);vbvrt_err_restore(saved);vbvrt_declare_error_restore(dll_error);
 if(FAILED(hr))return hr;
 *out=dispatch;
 return hr;
}
static int32_t com_object(VbaObject **out,const VbaString *name,int active){
 int length=vbvrt_slen(name);if(length<=0)return 429;
 if((size_t)length>SIZE_MAX/sizeof(WCHAR)-1)return 7;
 WCHAR *progid=malloc(((size_t)length+1)*sizeof(WCHAR));if(!progid)return 7;
 for(int i=0;i<length;i++){progid[i]=vbvrt_unit(name,i);if(!progid[i]){free(progid);return 429;}}
 progid[length]=0;
 VbaErrState saved=vbvrt_err_save();int32_t dll_error=vbvrt_declare_last_error();int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
 CLSID clsid;IUnknown *instance=NULL;
 HRESULT hr=CLSIDFromProgID(progid,&clsid);
 if(SUCCEEDED(hr))hr=active?GetActiveObject(&clsid,NULL,&instance):CoCreateInstance(&clsid,NULL,CLSCTX_INPROC_SERVER|CLSCTX_LOCAL_SERVER,&IID_IDispatch,(void**)&instance);
 if(SUCCEEDED(hr))hr=vbv_com_dispatch_import(out,instance);
 if(instance)IUnknown_Release(instance);
 free(progid);vbv_invocation_error_pop(previous);vbvrt_err_restore(saved);vbvrt_declare_error_restore(dll_error);
 return SUCCEEDED(hr)?0:hr==E_OUTOFMEMORY?7:429;
}
int32_t vbvrt_com_create_object(VbaObject **out,const VbaString *name){return com_object(out,name,0);}
const void *object_foreign_identity(VbaObject *foreign){
 int32_t dll_error=vbvrt_declare_last_error();VbaErrState saved=vbvrt_err_save();int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
 IUnknown *identity=NULL;HRESULT hr=IUnknown_QueryInterface((IUnknown*)foreign,&IID_IUnknown,(void**)&identity);
 /* Only the address is compared; the caller's reference keeps it alive. */
 if(SUCCEEDED(hr) && identity)IUnknown_Release(identity);else identity=(IUnknown*)foreign;
 vbv_invocation_error_pop(previous);vbvrt_err_restore(saved);vbvrt_declare_error_restore(dll_error);
 return identity;
}

static ITypeInfo *object_type_info(IUnknown *object) {
    ITypeInfo *info = NULL;
    IProvideClassInfo *provider = NULL;
    HRESULT hr = IUnknown_QueryInterface(object, &IID_IProvideClassInfo, (void **)&provider);
    if (SUCCEEDED(hr) && provider) {
        /* A failed GetClassInfo does not lead to a dispatch lookup in VB6. */
        hr = IProvideClassInfo_GetClassInfo(provider, &info);
        IProvideClassInfo_Release(provider);
    } else {
        IDispatch *dispatch = NULL;
        hr = IUnknown_QueryInterface(object, &IID_IDispatch, (void **)&dispatch);
        if (SUCCEEDED(hr) && dispatch) {
            hr = IDispatch_GetTypeInfo(dispatch, 0, 1033, &info);
            IDispatch_Release(dispatch);
        }
    }
    if (FAILED(hr)) {
        if (info) ITypeInfo_Release(info);
        return NULL;
    }
    return info;
}

int32_t vbvrt_com_type_name(VbaString *out, VbaObject *object) {
    /* Use the measured VB6 lookup and failure paths, not a COM invocation.
       See llvm/audits/typename/2026-12-25-vb6-wine. */
    VbaErrorGuard guard;
    vbvrt_error_enter(&guard);
    int32_t dll_error = vbvrt_declare_last_error();
    ITypeInfo *info = object_type_info((IUnknown *)object);
    VbaString name = {0};
    int32_t error = 0;
    if (info) {
        BSTR text = NULL;
        HRESULT hr = ITypeInfo_GetDocumentation(info, MEMBERID_NIL, &text, NULL, NULL, NULL);
        ITypeInfo_Release(info);
        if (FAILED(hr)) {
            SysFreeString(text);
            error = 14;
        } else {
            name.data = (uint16_t *)text;
        }
    } else {
        const VbaString fallback = VBA_STATIC_STRING("Object");
        error = vbvrt_string_copy_construct(&name, &fallback);
    }
    vbvrt_error_leave(&guard);
    vbvrt_declare_error_restore(dll_error);
    if (error) return error;
    *out = name;
    return 0;
}

int32_t vbvrt_com_get_active_object(VbaObject **out,const VbaString *name){return com_object(out,name,1);}
static int32_t status_from(HRESULT hr){
 if(SUCCEEDED(hr))return 0;
 if(HRESULT_FACILITY(hr)==FACILITY_CONTROL)return HRESULT_CODE(hr);
 switch(hr){
 case E_OUTOFMEMORY:return 7;
 case DISP_E_UNKNOWNNAME:case DISP_E_MEMBERNOTFOUND:return 438;
 case DISP_E_TYPEMISMATCH:case TYPE_E_TYPEMISMATCH:case DISP_E_BADVARTYPE:case E_NOINTERFACE:return 13;
 case DISP_E_OVERFLOW:return 6;
 case DISP_E_PARAMNOTFOUND:return 448;
 case DISP_E_PARAMNOTOPTIONAL:return 449;
 case DISP_E_BADPARAMCOUNT:return 450;
 case DISP_E_NONAMEDARGS:return 446;
 case DISP_E_ARRAYISLOCKED:return 10;
 default:return (int32_t)hr;
 }
}

static HRESULT reference_dispatch(
    VbaObject *object, const VbaObjectType *type, IDispatch **out
) {
    if (!type || !type->reference) return E_INVALIDARG;
    IID iid;
    memcpy(&iid, type->reference->iid, sizeof(iid));
    VbaObject *owner = vbvrt_object_owner(object);
    if (!vbvrt_object_native(owner)) {
        return IUnknown_QueryInterface((IUnknown *)object, &iid, (void **)out);
    }
    if (owner->kind == O_ENUMERATOR) {
        return vbv_marshal_call_query((void **)out, owner, type->reference->iid);
    }
    IDispatch *base = NULL;
    HRESULT hr = vbv_com_dispatch_export(&base, object);
    if (SUCCEEDED(hr)) {
        hr = base ?
            IDispatch_QueryInterface(base, &iid, (void **)out)
        :
            E_NOINTERFACE;
    }
    if (base) IDispatch_Release(base);
    return hr;
}
int32_t com_reference_check(VbaObject *object,const VbaObjectType *type){
 if(!object)return 91;
 VbaErrState saved=vbvrt_err_save();int32_t dll_error=vbvrt_declare_last_error();IDispatch *dispatch=NULL;
 int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
 HRESULT hr=reference_dispatch(object,type,&dispatch);if(dispatch)IDispatch_Release(dispatch);
 vbv_invocation_error_pop(previous);vbvrt_err_restore(saved);vbvrt_declare_error_restore(dll_error);return SUCCEEDED(hr)?0:status_from(hr);
}
int32_t com_reference_select(
    VbaObject **out, VbaObject *object, const VbaObjectType *type
) {
    if (!object) {
        *out = NULL;
        return 0;
    }
    int32_t dll_error = vbvrt_declare_last_error();
    VbaErrState saved = vbvrt_err_save();
    int32_t error[4] = {0};
    void *previous = vbv_invocation_error_push(error);
    IDispatch *dispatch = NULL;
    HRESULT hr = reference_dispatch(object, type, &dispatch);
    if (FAILED(hr) && dispatch) IDispatch_Release(dispatch);
    vbv_invocation_error_pop(previous);
    vbvrt_err_restore(saved);
    vbvrt_declare_error_restore(dll_error);
    if (FAILED(hr)) {
        int32_t status = status_from(hr);
        if (status == 430 && !vbvrt_object_native(vbvrt_object_owner(object))) return 13;
        return status;
    }
    *out = (VbaObject *)dispatch;
    return 0;
}
int32_t com_reference_construct(VbaObject **out, const VbaObjectType *type) {
    if (!type || !type->reference) return 429;
    CLSID clsid;
    IID iid;
    memcpy(&clsid, type->reference->clsid, sizeof(clsid));
    memcpy(&iid, type->reference->iid, sizeof(iid));
    if (IsEqualGUID(&clsid, &GUID_NULL)) return 429;
    VbaErrState saved = vbvrt_err_save();
    int32_t dll_error = vbvrt_declare_last_error();
    int32_t error[4] = {0};
    void *previous = vbv_invocation_error_push(error);
    IDispatch *dispatch = NULL;
    HRESULT hr = CoCreateInstance(
        &clsid, NULL, CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER, &iid, (void **)&dispatch
    );
    if (FAILED(hr) && dispatch) IDispatch_Release(dispatch);
    vbv_invocation_error_pop(previous);
    vbvrt_err_restore(saved);
    vbvrt_declare_error_restore(dll_error);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 429;
    *out = (VbaObject *)dispatch;
    return 0;
}

#else
int32_t vbv_com_dispatch_import(VbaObject **out, void *source) {
    static const uint8_t iid[16] = {0, 4, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46};
    if (!source) { *out = NULL; return 0; }
    const VbaObjectView *view = vbvrt_object_view(source);
    if (view && view->contract->type) {
        vbv_object_retain(source);
        *out = source;
        return 0;
    }
    return vbv_marshal_call_query((void **)out, source, iid);
}
int32_t vbv_com_dispatch_export(void **out, VbaObject *source) {
    return vbv_com_dispatch_import((VbaObject **)out, source);
}

int32_t vbvrt_com_create_object(VbaObject **out,const VbaString *name){(void)out;(void)name;return 429;}
int32_t vbvrt_com_get_active_object(VbaObject **out,const VbaString *name){(void)out;(void)name;return 429;}
int32_t com_object_delegate(VbaObject *object,void **out){(void)object;*out=NULL;return (int32_t)0x80004001u;}
const void *object_foreign_identity(VbaObject *foreign){return foreign;}
int32_t com_reference_construct(VbaObject **out,const VbaObjectType *type){(void)out;(void)type;return 453;}
int32_t com_reference_check(VbaObject *object,const VbaObjectType *type){(void)object;(void)type;return 453;}
int32_t com_reference_select(
    VbaObject **out, VbaObject *object, const VbaObjectType *type
) {
    (void)out;
    (void)object;
    (void)type;
    return 453;
}

#endif

#ifdef _WIN32

/* As in VB, the runtime never enters or leaves COM itself: the host owns the
   thread's apartment. A compiled program that creates COM objects is its own
   host and enters a single-threaded apartment at startup, kept until the
   process ends, as a VB6 program's main thread does. On a thread outside COM,
   creation fails with COM's own error. */
void vbv_program_start(void){
    (void)CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
}

int32_t com_value_export(VARIANT *out,const VbaVariant *source){
 VbaVariant value={0};int32_t status=vbvrt_borrow(&value,source);if(status)return status;
 if(value.vt==V_RECORD)return status_from(vbvrt_com_record_value_export(out,&value));
 if(value.vt==V_DISPATCH){
  IDispatch *dispatch=NULL;HRESULT hr=vbv_com_dispatch_export(&dispatch,value.value.pointer);if(FAILED(hr))return status_from(hr);
  V_VT(out)=VT_DISPATCH;V_DISPATCH(out)=dispatch;return 0;
 }
 if(vbvrt_marshal_automation_array(value.vt)){
  SAFEARRAY *copy=NULL;HRESULT hr=vbvrt_marshal_automation_array_copy(&copy,value.value.pointer,value.vt);
  if(FAILED(hr))return status_from(hr);V_VT(out)=value.vt;V_ARRAY(out)=copy;return 0;
 }
 if(!vbvrt_marshal_automation_scalar(value.vt))return 13;
 return status_from(VariantCopy(out,(VARIANT*)&value));
}
#else
/* As in VB, the runtime never enters or leaves COM itself: the host owns the
   thread's apartment. A compiled program that creates COM objects is its own
   host and enters a single-threaded apartment at startup, kept until the
   process ends, as a VB6 program's main thread does. On a thread outside COM,
   creation fails with COM's own error. */
void vbv_program_start(void){}
#endif
