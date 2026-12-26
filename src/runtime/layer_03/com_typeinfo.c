#ifdef _WIN32
#define COBJMACROS
#include "com_typeinfo.h"
#include "com_event_sources.h"
#include "com_public.h"
#include "com_dispatch.h"
#include "../layer_02/internal.h"
#include "../layer_02/declare.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

VBA_INTERNAL VbaComLibraryState *vba_com_libraries;

VbaComTypeBinding *com_type_binding(const VbaObjectType *type){
 for(VbaComLibraryState *l=vba_com_libraries;l;l=l->next)for(uint32_t i=0;i<l->contract->count;i++)if(l->bindings[i].contract->native_type==type)return l->bindings+i;
 return NULL;
}
HRESULT com_type_thread(VbaComTypeBinding *b){return !b || b->library->thread==GetCurrentThreadId()?S_OK:RPC_E_WRONG_THREAD;}
void com_type_retain(VbaComTypeBinding *b){if(b)b->library->live++;}
void com_type_release(VbaComTypeBinding *b){if(b)b->library->live--;}
const IID *com_type_iid(VbaComTypeBinding *b){return &b->contract->iid;}
const VbaDispatchContract *com_type_contract(VbaComTypeBinding *b){return b->contract->native_type->dispatch;}
HRESULT com_type_info(VbaComTypeBinding *b,ITypeInfo **out){
 if(!out)return E_POINTER;*out=NULL;if(!b)return DISP_E_BADINDEX;
 HRESULT hr=com_type_thread(b);if(FAILED(hr))return hr;
 ITypeInfo_AddRef(b->info);*out=b->info;return S_OK;
}
static DISPID com_member_id(const VbaDispatchContract *c,VbaComTypeBinding *b,size_t index){
 return com_group_id(c,b,c->member_groups[index]);
}
DISPID com_group_id(const VbaDispatchContract *c,VbaComTypeBinding *b,uint32_t group){
 return b && b->group_ids?b->group_ids[group]:c->groups[group].id;
}
const VbaDispatchGroup *com_dispatch_group(const VbaDispatchContract *c,VbaComTypeBinding *b,DISPID id){
 /* The usual automatic ID is its group index plus one. Explicit and reserved
    IDs use the compiler's sorted table, or the binding's prepared override. */
 if((!b || !b->ids) && id>0 && (uint32_t)id<=c->group_count && c->groups[id-1].id==id)return c->groups+id-1;
 const VbaDispatchID *ids=b && b->ids?b->ids:c->ids;
 size_t low=0,high=c->group_count;
 while(low<high){size_t mid=low+(high-low)/2;if(ids[mid].id<id)low=mid+1;else high=mid;}
 return low<c->group_count && ids[low].id==id?c->groups+ids[low].group:NULL;
}

static void *zeroed(size_t count,size_t size){
 if(size && count>SIZE_MAX/size)return NULL;
 size_t bytes=count*size;void *out=malloc(bytes);if(out)memset(out,0,bytes);return out;
}

static int tag_valid(int32_t tag,int result){
 if(tag&V_ARRAY){tag&=~V_ARRAY;if(tag==V_DISPATCH)return 0;result=0;}
 switch(tag){case V_I2:case V_I4:case V_R4:case V_R8:case V_CY:case V_DATE:case V_BSTR:case V_BOOL:case V_VARIANT:case V_UI1:case V_DISPATCH:return 1;case VT_VOID:return result;default:return 0;}
}
static int reserved_iid(REFIID iid){
 return IsEqualIID(iid,&IID_NULL) || IsEqualIID(iid,&IID_IUnknown) || IsEqualIID(iid,&IID_IDispatch) || IsEqualIID(iid,&IID_IConnectionPointContainer) || IsEqualIID(iid,&IID_IConnectionPoint) || IsEqualIID(iid,&IID_ITypeInfo) || IsEqualIID(iid,&IID_ITypeLib);
}
static HRESULT validate(const VbaComLibrary *c){
 if(!c || (c->version!=1 && c->version!=2) || IsEqualGUID(&c->libid,&GUID_NULL) || !c->name || !*c->name || !c->count || c->count>UINT16_MAX || !c->interfaces)return E_INVALIDARG;
 for(VbaComLibraryState *l=vba_com_libraries;l;l=l->next)if(IsEqualGUID(&l->contract->libid,&c->libid))return TYPE_E_DUPLICATEID;
 for(uint32_t i=0;i<c->count;i++){
  const VbaComInterface *f=c->interfaces+i;
  if(!f->native_type || f->native_type->reference || !f->native_type->dispatch || !f->name || !*f->name || reserved_iid(&f->iid) || (f->count && !f->members))return E_INVALIDARG;
  for(VbaComLibraryState *l=vba_com_libraries;l;l=l->next)for(uint32_t j=0;j<l->contract->count;j++){
   const VbaComInterface *old=l->bindings[j].contract;if(old->native_type==f->native_type || IsEqualIID(&old->iid,&f->iid))return TYPE_E_DUPLICATEID;
  }
  for(uint32_t j=0;j<i;j++)if(c->interfaces[j].native_type==f->native_type || IsEqualIID(&c->interfaces[j].iid,&f->iid) || CompareStringOrdinal(c->interfaces[j].name,-1,f->name,-1,TRUE)==CSTR_EQUAL)return TYPE_E_DUPLICATEID;
  const VbaDispatchContract *d=f->native_type->dispatch;
  if(d->count>UINT16_MAX || d->group_count>d->count || (d->count && (!d->members || !d->signatures || !d->group_count || !d->groups || !d->member_groups || !d->ids || !d->names)))return E_INVALIDARG;
  for(size_t j=0;j<d->count;j++){
   const VbaMember *m=d->members+j;const VbaDispatchSignature *s=d->signatures+j;
   if(!m->name || !s->declared_name || !tag_valid(s->tag,1) || s->count<0 || s->count>INT16_MAX || (s->count && !s->parameters))return TYPE_E_UNSUPFORMAT;
   for(int32_t k=0;k<s->count;k++){
    const VbaInvokeParameter *p=s->parameters+k;
    if(!p->name || !tag_valid(p->tag,0) || (p->flags&P_PARAMARRAY && (k!=s->count-1 || p->tag!=(V_ARRAY|V_VARIANT))))return TYPE_E_UNSUPFORMAT;
   }
  }
  if(f->count && f->count!=d->group_count)return E_INVALIDARG;
  for(uint32_t j=0;j<d->group_count;j++){
   const VbaDispatchGroup *group=d->groups+j;
   if(!f->count)continue; /* No override: publish the compiler-assigned IDs. */
   const VbaComMemberID *mapping=NULL;
   for(uint32_t k=0;k<f->count;k++)if(f->members[k].name && !strcmp(group->name,f->members[k].name)){if(mapping)return TYPE_E_DUPLICATEID;mapping=f->members+k;}
   if (!mapping || (group->id <= 0 ? mapping->id != group->id : mapping->id <= 0)) return E_INVALIDARG;
  }
  for(uint32_t j=0;j<f->count;j++)for(uint32_t k=0;k<j;k++)if(f->members[j].id==f->members[k].id)return TYPE_E_DUPLICATEID;
 }
 if(c->version==2){
  if(c->class_count>UINT16_MAX-c->count || (c->class_count && !c->classes))return E_INVALIDARG;
  for(uint32_t i=0;i<c->class_count;i++){
   const VbaComCoclass *entry=c->classes+i;const VbaComClass *factory=entry->contract;
   if(!entry->name || !*entry->name || !factory || factory->version!=1 || !factory->native_type || factory->native_type->reference || IsEqualGUID(&factory->clsid,&GUID_NULL))return E_INVALIDARG;
   int found=0;
   for(uint32_t j=0;j<c->count;j++){
    if(c->interfaces[j].native_type==factory->native_type)found=1;
    if(IsEqualGUID(&c->interfaces[j].iid,&factory->clsid) || CompareStringOrdinal(entry->name,-1,c->interfaces[j].name,-1,TRUE)==CSTR_EQUAL)return TYPE_E_DUPLICATEID;
   }
   if(!found)return E_INVALIDARG;
   for(uint32_t j=0;j<i;j++)if(IsEqualGUID(&c->classes[j].contract->clsid,&factory->clsid) || CompareStringOrdinal(entry->name,-1,c->classes[j].name,-1,TRUE)==CSTR_EQUAL)return TYPE_E_DUPLICATEID;
  }
 }
 return S_OK;
}
static WCHAR *wide(const char *name){
 int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,NULL,0);if(!n)return NULL;
 WCHAR *out=malloc((size_t)n*sizeof(*out));if(out && !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,out,n)){free(out);return NULL;}return out;
}
/* Three nodes suffice for ByRef SAFEARRAY(element), with SDK pointer-based
   TYPEDESCs instead of exposing any private runtime tag or native layout. */
static void typedesc(TYPEDESC *out,TYPEDESC child[2],int32_t tag,int byref){
 memset(out,0,sizeof(*out));memset(child,0,2*sizeof(*child));
 if(byref){out->vt=VT_PTR;out->lptdesc=child;out=child++;}
 if(tag&V_ARRAY){out->vt=VT_SAFEARRAY;out->lptdesc=child;out=child;tag&=~V_ARRAY;}
 out->vt=(VARTYPE)(tag==V_DISPATCH?VT_DISPATCH:tag);
}
static HRESULT default_value(const VbaInvokeParameter *p,VARIANT *out){
 uint64_t native[3]={0};int32_t error[4]={0};VbaVariant boxed={0};
 int32_t status=p->fallback(error,native);
 if(!status)status=vbvrt_native_box(&boxed,native,p->tag);
 if(!status)status=com_value_export(out,&boxed);
 vbv_variant_clear(&boxed);vbvrt_native_clear(native,p->tag);
 return status==7 || status==14?E_OUTOFMEMORY:status?TYPE_E_UNSUPFORMAT:S_OK;
}
static HRESULT functions(ICreateTypeInfo *create,VbaComTypeBinding *binding){
 const VbaDispatchContract *c=com_type_contract(binding);
 for(size_t i=0;i<c->count;i++){
  const VbaMember *m=c->members+i;const VbaDispatchSignature *s=c->signatures+i;
  size_t count=(size_t)s->count;
  ELEMDESC *args=count?zeroed(count,sizeof(*args)):NULL;
  TYPEDESC (*children)[2]=zeroed(count+1,sizeof(*children));
  PARAMDESCEX *defaults=count?zeroed(count,sizeof(*defaults)):NULL;
  WCHAR **names=zeroed(count+1,sizeof(*names));
  HRESULT hr=S_OK;
  if(!children || !names || (count && (!args || !defaults))){hr=E_OUTOFMEMORY;goto done;}
  names[0]=wide(s->declared_name);if(!names[0]){hr=E_OUTOFMEMORY;goto done;}
  FUNCDESC f={.memid=com_member_id(c,binding,i),.funckind=FUNC_DISPATCH,.invkind=(INVOKEKIND)(m->flags&15),.callconv=CC_STDCALL,.cParams=(SHORT)count,.lprgelemdescParam=args};
  if(m->is_default&1)f.wFuncFlags|=FUNCFLAG_FDEFAULTBIND;
  if(m->is_default&2)f.wFuncFlags|=FUNCFLAG_FRESTRICTED;
  typedesc(&f.elemdescFunc.tdesc,children[count],s->tag,0);
  for(size_t j=0;j<count;j++){
   const VbaInvokeParameter *p=s->parameters+j;
   names[j+1]=wide(p->name);if(!names[j+1]){hr=E_OUTOFMEMORY;goto done;}
   typedesc(&args[j].tdesc,children[j],p->tag,(p->flags&P_BYREF) && !(p->flags&P_PARAMARRAY));
   args[j].paramdesc.wParamFlags=PARAMFLAG_FIN;
   if(p->flags&P_BYREF && !(p->flags&P_PARAMARRAY))args[j].paramdesc.wParamFlags|=PARAMFLAG_FOUT;
   if(p->flags&P_OPTIONAL){args[j].paramdesc.wParamFlags|=PARAMFLAG_FOPT;f.cParamsOpt++;}
   if(p->flags&P_PARAMARRAY)f.cParamsOpt=-1;
   if(p->fallback){
    defaults[j].cBytes=sizeof(defaults[j]);hr=default_value(p,&defaults[j].varDefaultValue);if(FAILED(hr))goto done;
    args[j].paramdesc.wParamFlags|=PARAMFLAG_FHASDEFAULT;args[j].paramdesc.pparamdescex=defaults+j;
   }
  }
  hr=ICreateTypeInfo_AddFuncDesc(create,(UINT)i,&f);
  if(SUCCEEDED(hr)){
   /* The value of a property put is unnamed in Automation type information. */
   UINT named=(UINT)count+1;if(m->flags&(I_LET|I_SET))named--;
   hr=ICreateTypeInfo_SetFuncAndParamNames(create,(UINT)i,names,named);
  }
done:
  if(defaults)for(size_t j=0;j<count;j++)VariantClear(&defaults[j].varDefaultValue);
  if(names)for(size_t j=0;j<=count;j++)free(names[j]);
  free(names);free(defaults);free(children);free(args);
  if(FAILED(hr))return hr;
 }
 return ICreateTypeInfo_LayOut(create);
}
static void destroy(VbaComLibraryState *l){
 for(uint32_t i=0;i<l->contract->count;i++){
  VbaComTypeBinding *b=l->bindings+i;
  if(b->info)ITypeInfo_Release(b->info);
  free(b->group_ids);free(b->ids);
 }
 if(l->info)ITypeLib_Release(l->info);free(l);
}
static int compare_ids(const void *left,const void *right){
 int32_t a=((const VbaDispatchID*)left)->id,b=((const VbaDispatchID*)right)->id;return (a>b)-(a<b);
}
static HRESULT prepare_ids(VbaComTypeBinding *b){
 if(!b->contract->count)return S_OK;
 const VbaDispatchContract *c=com_type_contract(b);
 b->group_ids=zeroed(c->group_count,sizeof(*b->group_ids));
 b->ids=zeroed(c->group_count,sizeof(*b->ids));
 if(!b->group_ids || !b->ids)return E_OUTOFMEMORY;
 for(uint32_t i=0;i<c->group_count;i++)for(uint32_t j=0;j<b->contract->count;j++)if(!strcmp(c->groups[i].name,b->contract->members[j].name)){
  DISPID id=b->contract->members[j].id;b->group_ids[i]=id;b->ids[i]=(VbaDispatchID){id,i};break;
 }
 qsort(b->ids,c->group_count,sizeof(*b->ids),compare_ids);return S_OK;
}
static HRESULT coclasses(ICreateTypeLib2 *create,VbaComLibraryState *l){
 const VbaComLibrary *c=l->contract;if(c->version!=2)return S_OK;
 for(uint32_t i=0;i<c->class_count;i++){
  const VbaComCoclass *entry=c->classes+i;const VbaObjectType *native=entry->contract->native_type;ICreateTypeInfo *type=NULL;
  HRESULT hr=ICreateTypeLib2_CreateTypeInfo(create,(LPOLESTR)entry->name,TKIND_COCLASS,&type);
  if(SUCCEEDED(hr))hr=ICreateTypeInfo_SetGuid(type,&entry->contract->clsid);
  if(SUCCEEDED(hr))hr=ICreateTypeInfo_SetTypeFlags(type,TYPEFLAG_FCANCREATE);
  UINT index=0;
  for(uint32_t j=0;SUCCEEDED(hr) && j<c->count;j++){
   const VbaObjectType *candidate=c->interfaces[j].native_type;int matches=candidate==native;
   for(uint64_t k=0;!matches && k<native->interface_count;k++)if(native->interfaces[k].type==candidate)matches=1;
   if(!matches)continue;
   HREFTYPE ref=0;hr=ICreateTypeInfo_AddRefTypeInfo(type,l->bindings[j].info,&ref);
   if(SUCCEEDED(hr))hr=ICreateTypeInfo_AddImplType(type,index,ref);
   if(SUCCEEDED(hr) && candidate==native)hr=ICreateTypeInfo_SetImplTypeFlags(type,index,IMPLTYPEFLAG_FDEFAULT);
   index++;
  }
  if(SUCCEEDED(hr))hr=ICreateTypeInfo_LayOut(type);if(type)ICreateTypeInfo_Release(type);if(FAILED(hr))return hr;
 }
 return S_OK;
}
static HRESULT build(VbaComLibraryState *l,const WCHAR *path){
 const VbaComLibrary *c=l->contract;ICreateTypeLib2 *create=NULL;ITypeLib *standard=NULL;ITypeInfo *dispatch=NULL;
 HRESULT hr=CreateTypeLib2(sizeof(void*)==8?SYS_WIN64:SYS_WIN32,path?path:L"",&create);if(FAILED(hr))return hr;
 hr=ICreateTypeLib2_SetGuid(create,&c->libid);
 if(SUCCEEDED(hr))hr=ICreateTypeLib2_SetVersion(create,c->major,c->minor);
 if(SUCCEEDED(hr))hr=ICreateTypeLib2_SetName(create,(LPOLESTR)c->name);
 if(SUCCEEDED(hr))hr=ICreateTypeLib2_SetLcid(create,c->locale);
 if(SUCCEEDED(hr))hr=LoadRegTypeLib(&IID_StdOle,2,0,0,&standard);
 if(SUCCEEDED(hr))hr=ITypeLib_GetTypeInfoOfGuid(standard,&IID_IDispatch,&dispatch);
 for(uint32_t i=0;SUCCEEDED(hr) && i<c->count;i++){
  ICreateTypeInfo *type=NULL;VbaComTypeBinding *b=l->bindings+i;
  hr=ICreateTypeLib2_CreateTypeInfo(create,(LPOLESTR)b->contract->name,TKIND_DISPATCH,&type);
  if(SUCCEEDED(hr))hr=ICreateTypeInfo_SetGuid(type,&b->contract->iid);
  if(SUCCEEDED(hr))hr=ICreateTypeInfo_SetTypeFlags(type,TYPEFLAG_FDISPATCHABLE);
  HREFTYPE ref=0;if(SUCCEEDED(hr))hr=ICreateTypeInfo_AddRefTypeInfo(type,dispatch,&ref);
  if(SUCCEEDED(hr))hr=ICreateTypeInfo_AddImplType(type,0,ref);
  if(SUCCEEDED(hr))hr=functions(type,b);
  if(SUCCEEDED(hr))hr=ICreateTypeInfo_QueryInterface(type,&IID_ITypeInfo,(void**)&b->info);
  if(type)ICreateTypeInfo_Release(type);
 }
 if(SUCCEEDED(hr))hr=coclasses(create,l);
 if(SUCCEEDED(hr))hr=ICreateTypeLib2_QueryInterface(create,&IID_ITypeLib,(void**)&l->info);
 if(SUCCEEDED(hr) && path)hr=ICreateTypeLib2_SaveAllChanges(create);
 if(dispatch)ITypeInfo_Release(dispatch);if(standard)ITypeLib_Release(standard);ICreateTypeLib2_Release(create);return hr;
}
HRESULT com_library_register(const VbaComLibrary *contract,const WCHAR *path,ITypeLib **out){
 if(!out)return E_POINTER;*out=NULL;
 if(vba_com_libraries && vba_com_libraries->thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
 APTTYPE type;APTTYPEQUALIFIER qualifier;HRESULT hr=CoGetApartmentType(&type,&qualifier);
 if(FAILED(hr))return hr;if(type!=APTTYPE_STA && type!=APTTYPE_MAINSTA)return RPC_E_WRONG_THREAD;
 hr=validate(contract);if(FAILED(hr))return hr;
 VbaComLibraryState *l=zeroed(1,sizeof(*l)+(size_t)contract->count*sizeof(*l->bindings));if(!l)return E_OUTOFMEMORY;
 l->contract=contract;l->thread=GetCurrentThreadId();
 for(uint32_t i=0;i<contract->count;i++)l->bindings[i]=(VbaComTypeBinding){.library=l,.contract=contract->interfaces+i};
 VbaErrState saved=vbvrt_err_save();int32_t dll_error=vbvrt_declare_last_error();int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
 for(uint32_t i=0;SUCCEEDED(hr) && i<contract->count;i++)hr=prepare_ids(l->bindings+i);
 if(SUCCEEDED(hr))hr=build(l,path);
 if(FAILED(hr))destroy(l);
 else {l->next=vba_com_libraries;vba_com_libraries=l;ITypeLib_AddRef(l->info);*out=l->info;}
 vbvrt_err_restore(saved);vbv_invocation_error_pop(previous);vbvrt_declare_error_restore(dll_error);return hr;
}
HRESULT com_library_unregister(REFGUID libid){
 if(!libid)return E_POINTER;
 VbaComLibraryState **entry=&vba_com_libraries;while(*entry && !IsEqualGUID(&(*entry)->contract->libid,libid))entry=&(*entry)->next;
 if(!*entry)return S_FALSE;VbaComLibraryState *l=*entry;
 if(l->thread!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;if(l->live)return HRESULT_FROM_WIN32(ERROR_BUSY);
 *entry=l->next;destroy(l);return S_OK;
}
#endif
