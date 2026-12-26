#ifdef _WIN32
#define COBJMACROS
#endif
#include "foreign_records.h"
#include "external.h"
#include "marshal.h"
#include "marshal_new.h"
#include "declare.h"
#include "internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
typedef struct {VbaErrState state;int32_t error[4],dll_error;void *previous;DWORD system_error;} Guard;
static void guard_enter(Guard *guard){
 guard->system_error=GetLastError();guard->dll_error=vbvrt_declare_last_error();
 guard->state=vbvrt_err_save();memset(guard->error,0,sizeof(guard->error));
 guard->previous=vbv_invocation_error_push(guard->error);
}
static void guard_leave(Guard *guard){
 vbvrt_err_restore(guard->state);vbv_invocation_error_pop(guard->previous);
 vbvrt_declare_error_restore(guard->dll_error);SetLastError(guard->system_error);
}
static int32_t status_of(HRESULT hr){return SUCCEEDED(hr)?0:hr==E_OUTOFMEMORY?7:hr==DISP_E_ARRAYISLOCKED?10:13;}
static int32_t ansi_fixed(void *out,const void *source,size_t width,UINT codepage,int importing){
 if(importing){
  int length=MultiByteToWideChar(codepage,0,source,(int)width,NULL,0);
  /* Inline native Strings need not be WCHAR-aligned. */
  BSTR text=SysAllocStringLen(NULL,(UINT)length);if(!text)return 7;
  if(length) (void)MultiByteToWideChar(codepage,0,source,(int)width,text,length);
  if ((size_t)length > width) length = (int)width;
  memcpy(out,text,(size_t)length*2);SysFreeString(text);
  uint16_t space=' ';for(size_t i=(size_t)length;i<width;i++)memcpy((char*)out+i*2,&space,2);
  return 0;
 }
 /* Copy potentially unaligned UTF-16 before calling the Windows converter. */
 BSTR text=SysAllocStringLen(NULL,(UINT)width);if(!text)return 7;memcpy(text,source,width*2);
    void *encoded = NULL;
    VbaStringView view = {.length = (uint32_t)width, .data = (uint16_t *)text};
    int32_t status = vbv_marshal_encode_ansi(&encoded, &view, codepage);
    SysFreeString(text);
 if(!status){size_t bytes=SysStringByteLen(encoded);if(bytes>width)bytes=width;memcpy(out,encoded,bytes);memset((char*)out+bytes,' ',width-bytes);}
 SysFreeString(encoded);return status;
}
int32_t vbv_ansi_record_string_unicode(void *out,const void *source,uint32_t codepage,int32_t importing,uint32_t parameter){
 (void)codepage;(void)importing;(void)parameter;BSTR text=NULL,next=NULL;memcpy(&text,source,sizeof(text));
 if(text){UINT bytes=SysStringByteLen(text);if(bytes&1)return 13;next=SysAllocStringByteLen((const char*)text,bytes);if(!next)return 7;}
 memcpy(out,&next,sizeof(next));return 0;
}
static int32_t copy_foreign_array(
    SAFEARRAY **out, SAFEARRAY *array, uint32_t tag, int32_t importing
) {
    if (importing && array && tag != V_VARIANT && tag != V_DISPATCH) {
        if (array->cLocks) return 10;
        if (!array->cDims) return 7;
    }
    HRESULT hr = array ? SafeArrayCopy(array, out) : S_OK;
    return status_of(hr);
}
int32_t vbv_ansi_record_array_unicode(
    void *out, const void *source, uint32_t codepage, int32_t importing, uint32_t tag
) {
    (void)codepage;
    SAFEARRAY *array = NULL, *next = NULL;
    memcpy(&array, source, sizeof(array));
    int32_t error = copy_foreign_array(&next, array, tag, importing);
    if (error) {
        if (next) (void)SafeArrayDestroy(next);
        return error;
    }
    memcpy(out, &next, sizeof(next));
    return 0;
}
int32_t vbv_ansi_record_fixed(void *out,const void *source,uint32_t codepage,int32_t importing,uint32_t width){
 return ansi_fixed(out,source,width,codepage,importing);
}
int32_t vbv_ansi_record_variant(
    void *out, const void *source, uint32_t codepage, int32_t importing,
    uint32_t inline_element
) {
    (void)codepage;
    (void)inline_element;
    VbaVariant input = {0}, output = {0};
    memcpy(&input, source, sizeof(input));
    int32_t status = importing ?
        status_of(vbv_marshal_variant_import(&output, &input)) :
        status_of(marshal_variant_export(&output, &input));
    if (!status) {
        memcpy(out, &output, sizeof(output));
    } else if (importing) {
        vbv_variant_clear(&output);
    } else {
        (void)VariantClear((VARIANT *)&output);
    }
    return status == 14 ? 7 : status;
}
int32_t vbv_ansi_record_object(void *out,const void *source,uint32_t codepage,int32_t importing,uint32_t parameter){
 (void)codepage;(void)parameter;void *object=NULL,*next=NULL;memcpy(&object,source,sizeof(object));
 int32_t status=object?status_of(importing?vbv_com_dispatch_import((VbaObject**)&next,object):vbv_com_dispatch_export((IDispatch**)&next,object)):0;
 if(!status)memcpy(out,&next,sizeof(next));return status;
}
void vbv_ansi_record_string_clear(void *cell){void *p=NULL;memcpy(&p,cell,sizeof(p));memset(cell,0,sizeof(p));SysFreeString(p);}
void vbv_ansi_record_array_clear(void *cell){void *p=NULL;memcpy(&p,cell,sizeof(p));memset(cell,0,sizeof(p));if(p)(void)SafeArrayDestroy(p);}
void vbv_ansi_record_object_clear(void *cell){IUnknown *p=NULL;memcpy(&p,cell,sizeof(p));memset(cell,0,sizeof(p));if(p)IUnknown_Release(p);}
void vbv_ansi_record_variant_clear(void *cell){VARIANT value;memcpy(&value,cell,sizeof(value));memset(cell,0,sizeof(value));(void)VariantClear(&value);}

/* A COM record stays in its provider's representation. Copying it never needs
   native type metadata, a host registration or a field-layout conversion. */
static HRESULT record_value_copy(VARIANT *out, const VARIANT *source) {
    if (!out || !source) return E_POINTER;
    if (V_VT(source) != VT_RECORD) return DISP_E_BADVARTYPE;
    if (!vbvrt_record_variant_foreign((const VbaVariant *)source)) return DISP_E_TYPEMISMATCH;
    Guard guard;
    guard_enter(&guard);
    VARIANT copy = {0};
    HRESULT hr = VariantCopy(&copy, (VARIANT *)source);
    if (FAILED(hr)) {
        (void)vbvrt_com_variant_clear(&copy);
    } else {
        copy.wReserved1 = copy.wReserved2 = copy.wReserved3 = 0;
        *out = copy;
    }
    guard_leave(&guard);
    return hr;
}
HRESULT vbvrt_com_record_value_export(VARIANT *out, const VbaVariant *source) {
    return record_value_copy(out, (const VARIANT *)source);
}
HRESULT com_record_value_import(VbaVariant *out, const VARIANT *source) {
    return record_value_copy((VARIANT *)out, source);
}
int32_t vbvrt_record_name(VbaString *out, const VbaVariant *value) {
    if (!vbvrt_record_variant_foreign(value)) return 13;
    Guard guard;
    guard_enter(&guard);
    IRecordInfo *info = value->value.record.info;
    IRecordInfo_AddRef(info);
    BSTR name = NULL;
    HRESULT hr = IRecordInfo_GetName(info, &name);
    IRecordInfo_Release(info);
    if (FAILED(hr)) {
        SysFreeString(name);
    } else {
        *out = (VbaString){.data = (uint16_t *)name};
    }
    guard_leave(&guard);
    return status_of(hr);
}
HRESULT vbvrt_com_variant_clear(VARIANT *value) {
    if (V_VT(value) != VT_RECORD) return VariantClear(value);
    Guard guard;
    guard_enter(&guard);
    VARIANT owned = *value;
    VariantInit(value);
    IRecordInfo *info = V_RECORDINFO(&owned);
    HRESULT hr = info ? S_OK : DISP_E_TYPEMISMATCH;
    if (info) {
        if (V_RECORD(&owned)) hr = IRecordInfo_RecordDestroy(info, V_RECORD(&owned));
        IRecordInfo_Release(info);
    }
    guard_leave(&guard);
    return hr;
}
#else
int32_t vbvrt_record_name(VbaString *out, const VbaVariant *value) {
    (void)out;
    (void)value;
    return 13;
}
#define ANSI_LEAF_STUB(name) \
int32_t name( \
    void *out, const void *source, uint32_t codepage, \
    int32_t importing, uint32_t parameter \
) { \
    (void)out; \
    (void)source; \
    (void)codepage; \
    (void)importing; \
    (void)parameter; \
    return 453; \
}
ANSI_LEAF_STUB(vbv_ansi_record_fixed)
ANSI_LEAF_STUB(vbv_ansi_record_variant)
ANSI_LEAF_STUB(vbv_ansi_record_object)
ANSI_LEAF_STUB(vbv_ansi_record_string_unicode)
ANSI_LEAF_STUB(vbv_ansi_record_array_unicode)
#undef ANSI_LEAF_STUB
void vbv_ansi_record_string_clear(void *p){(void)p;}
void vbv_ansi_record_array_clear(void *p){(void)p;}
void vbv_ansi_record_variant_clear(void *p){(void)p;}
void vbv_ansi_record_object_clear(void *p){(void)p;}
#endif
