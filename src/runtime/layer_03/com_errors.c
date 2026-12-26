#ifdef _WIN32
#define COBJMACROS
#include "com_errors.h"
#include "../layer_02/internal.h"
#include <stdlib.h>

HRESULT com_exception_info(EXCEPINFO *out,int32_t status){
 out->scode=status<0?(HRESULT)status:status<=UINT16_MAX?MAKE_HRESULT(SEVERITY_ERROR,FACILITY_CONTROL,(uint16_t)status):E_FAIL;
 VbaErrState state=vbvrt_err_save();
 VbaVariant source={0},description={0},help={0};
 int error=vbv_variant_copy_from_string(&source,&state.source);
 if(!error)error=vbv_variant_copy_from_string(&description,&state.description);
 if(!error)error=vbv_variant_copy_from_string(&help,&state.help_file);
 vbvrt_err_restore(state);
 if(error){vbv_variant_clear(&source);vbv_variant_clear(&description);vbv_variant_clear(&help);return E_OUTOFMEMORY;}
 out->bstrSource=source.value.pointer;out->bstrDescription=description.value.pointer;out->bstrHelpFile=help.value.pointer;
 int32_t context=0;(void)vbv_err_get(&context,4);out->dwHelpContext=(DWORD)context;
 return DISP_E_EXCEPTION;
}
/* Immutable owned snapshot. Publishing is delayed until foreign cleanup has
   finished; neither cleanup nor restoration of native Err owns these strings. */
typedef struct {IErrorInfo iface;LONG references;IID guid;EXCEPINFO exception;} ComErrorInfo;
static HRESULT STDMETHODCALLTYPE error_query(IErrorInfo *iface,REFIID iid,void **out){
 if(!out)return E_POINTER;*out=NULL;
 if(!IsEqualIID(iid,&IID_IUnknown) && !IsEqualIID(iid,&IID_IErrorInfo))return E_NOINTERFACE;
 IErrorInfo_AddRef(iface);*out=iface;return S_OK;
}
static ULONG STDMETHODCALLTYPE error_addref(IErrorInfo *iface){return (ULONG)InterlockedIncrement(&((ComErrorInfo*)iface)->references);}
static ULONG STDMETHODCALLTYPE error_release(IErrorInfo *iface){
 ComErrorInfo *info=(ComErrorInfo*)iface;LONG count=InterlockedDecrement(&info->references);
 if(!count){SysFreeString(info->exception.bstrSource);SysFreeString(info->exception.bstrDescription);SysFreeString(info->exception.bstrHelpFile);free(info);}return (ULONG)count;
}
static HRESULT error_string(BSTR value,BSTR *out){if(!out)return E_POINTER;*out=value?SysAllocStringLen(value,SysStringLen(value)):NULL;return value && !*out?E_OUTOFMEMORY:S_OK;}
static HRESULT STDMETHODCALLTYPE error_guid(IErrorInfo *iface,GUID *out){if(!out)return E_POINTER;*out=((ComErrorInfo*)iface)->guid;return S_OK;}
static HRESULT STDMETHODCALLTYPE error_source(IErrorInfo *iface,BSTR *out){return error_string(((ComErrorInfo*)iface)->exception.bstrSource,out);}
static HRESULT STDMETHODCALLTYPE error_description(IErrorInfo *iface,BSTR *out){return error_string(((ComErrorInfo*)iface)->exception.bstrDescription,out);}
static HRESULT STDMETHODCALLTYPE error_help(IErrorInfo *iface,BSTR *out){return error_string(((ComErrorInfo*)iface)->exception.bstrHelpFile,out);}
static HRESULT STDMETHODCALLTYPE error_context(IErrorInfo *iface,DWORD *out){if(!out)return E_POINTER;*out=((ComErrorInfo*)iface)->exception.dwHelpContext;return S_OK;}
static IErrorInfoVtbl error_vtable={error_query,error_addref,error_release,error_guid,error_source,error_description,error_help,error_context};
HRESULT com_error_info_take(IErrorInfo **out,EXCEPINFO *exception,REFIID iid){
 *out=NULL;ComErrorInfo *info=malloc(sizeof(*info));
 if(!info)return E_OUTOFMEMORY;
 *info=(ComErrorInfo){.iface={.lpVtbl=&error_vtable},.references=1,.guid=*iid,.exception=*exception};
 *exception=(EXCEPINFO){0};*out=&info->iface;return S_OK;
}
HRESULT com_exception_snapshot(EXCEPINFO *out,IErrorInfo **info,int32_t status,REFIID iid){
 *info=NULL;EXCEPINFO local={0};HRESULT hr=com_exception_info(&local,status);
 if(hr!=DISP_E_EXCEPTION)return hr;
 IErrorInfo *published=NULL;hr=com_error_info_take(&published,&local,iid);
 if(FAILED(hr)){SysFreeString(local.bstrSource);SysFreeString(local.bstrDescription);SysFreeString(local.bstrHelpFile);return hr;}
 if(out){
  hr=com_exception_info(out,status);
  if(hr!=DISP_E_EXCEPTION){IErrorInfo_Release(published);return hr;}
 }
 *info=published;return DISP_E_EXCEPTION;
}
#endif
