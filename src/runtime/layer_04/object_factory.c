#include "object_factory.h"
#include "../layer_03/com_dispatch.h"
#include "../layer_02/declare.h"
#include "../layer_02/internal.h"
#include <string.h>

const VbaObjectType vba_assert_type = {
    .size = sizeof(VbaObject), .invoke = vbvrt_builtin_invoke,
    .iid = vba_builtin_object_iids[O_ASSERT]
};
const VbaObjectType vba_permissive_assert_type = {
    .size = sizeof(VbaObject), .invoke = vbvrt_builtin_invoke,
    .iid = vba_builtin_object_iids[O_PERMISSIVE_ASSERT]
};
const VbaObjectType vba_fakes_type = {
    .size = sizeof(VbaObject), .invoke = vbvrt_builtin_invoke,
    .iid = vba_builtin_object_iids[O_FAKES]
};

int32_t vbv_object_new(VbaObject **out, int32_t kind) {
    const VbaObjectType *type;
    if (kind == O_ASSERT) {
        type = &vba_assert_type;
    } else if (kind == O_PERMISSIVE_ASSERT) {
        type = &vba_permissive_assert_type;
    } else if (kind == O_FAKES) {
        type = &vba_fakes_type;
    } else {
        return 429;
    }
    return vbvrt_object_allocate(out, type, kind);
}
int32_t vbv_object_load(VbaObject **out,VbaObject **slot,int32_t auto_kind){if(!*slot && auto_kind){int e=vbv_object_new(slot,auto_kind);if(e)return e;}vbv_object_retain(*slot);*out=*slot;return 0;}
static int test_progid(const VbaString *s,const char *name){int n=vbvrt_slen(s);if(n!=(int)strlen(name))return 0;for(int i=0;i<n;i++){uint16_t c=vbvrt_unit(s,i);if(c>='A'&&c<='Z')c+=32;char d=name[i];if(d>='A'&&d<='Z')d+=32;if(c!=(uint16_t)d)return 0;}return 1;}
int32_t create_object(VbaObject **out,const VbaString *name){
 int kind=test_progid(name,"Rubberduck.AssertClass")?1:test_progid(name,"Rubberduck.PermissiveAssertClass")?2:test_progid(name,"Rubberduck.FakesProvider")?3:0;
 return kind?vbv_object_new(out,kind):vbvrt_com_create_object(out,name);
}
int32_t vbv_create_object_server(VbaObject **out,const VbaString *name,const VbaString *server){
 if(vbvrt_slen(server))return 429;
 return create_object(out,name);
}
static int fixtures_valid(const VbaObjectFixtures *fixtures){
 return fixtures && fixtures->count>=0 && (!fixtures->count || fixtures->entries);
}
static const VbaObjectFixture *fixture_find(const VbaObjectFixtures *fixtures,const VbaString *name){
 if(!fixtures)return NULL;
 int length=vbvrt_slen(name);
 for(int32_t i=0;i<fixtures->count;i++){
  const VbaObjectFixture *entry=fixtures->entries+i;
  if(length<0 || (uint32_t)length!=entry->length || !entry->name)continue;
  uint32_t j=0;
  for(;j<entry->length;j++){
   uint16_t a=vbvrt_unit(name,(int)j),b=entry->name[j];
   if(a>='A' && a<='Z')a+='a'-'A';if(b>='A' && b<='Z')b+='a'-'A';if(a!=b)break;
  }
  if(j==entry->length)return entry;
 }
 return NULL;
}
static int32_t fixture_construct(VbaObject **out,const VbaObjectFixture *fixture,void *error){
 if(!fixture->call)return 5;
 VbaErrState saved=vbvrt_err_save();int32_t dll=vbvrt_declare_last_error(),local[4]={0};
 void *previous=vbv_invocation_error_push(error?error:local);
 VbaObject *object=NULL;int32_t status=fixture->call(error?error:local,&object);
 if(!status && !object)status=429;
 VbaErrState failure={0};if(status)failure=vbvrt_err_save();
 int32_t cleanup[4]={0};void *active=vbv_invocation_error_push(cleanup);
 if(status)vbv_object_clear(&object);
 vbv_invocation_error_pop(active);vbvrt_err_restore(saved);
 if(status)vbvrt_err_restore(failure);
 vbv_invocation_error_pop(previous);vbvrt_declare_error_restore(dll);
 if(!status)*out=object;return status;
}
int32_t create_object_fixtures(VbaObject **out,const VbaString *name,const VbaObjectFixtures *fixtures,void *error){
 if(!fixtures_valid(fixtures))return 5;
 const VbaObjectFixture *entry=fixture_find(fixtures,name);
 return entry?fixture_construct(out,entry,error):create_object(out,name);
}
int32_t vbv_create_object_server_fixtures(VbaObject **out,const VbaString *name,const VbaString *server,const VbaObjectFixtures *fixtures,void *error){
 if(vbvrt_slen(server))return 429;
 return create_object_fixtures(out,name,fixtures,error);
}
static int object_missing(const VbaVariant *value){return value->vt==V_ERROR && (uint32_t)value->value.error==UINT32_C(0x80020004);}
static int32_t get_object(
    VbaObject **out, const VbaVariant *path, const VbaVariant *class_name,
    const VbaObjectFixtures *fixtures, void *origin, const VbaLocale *conversion_locale
) {
 VbaVariant p={0},c={0};VbaString pathname={0},name={0};
 int error=vbvrt_borrow(&p,path);if(error)return error;
 error=vbvrt_borrow(&c,class_name);if(error)return error;
 int path_missing=object_missing(&p),class_missing=object_missing(&c);
 if(!path_missing)error=vbv_variant_to(&pathname,&p,V_BSTR, conversion_locale);
 if(!error && !class_missing)error=vbv_variant_to(&name,&c,V_BSTR, conversion_locale);
 if(!error){
  if(vbvrt_slen(&pathname) || class_missing)error=432;
  else if(path_missing)error=fixture_find(fixtures,&name)?429:vbvrt_com_get_active_object(out,&name);
  else error=fixtures?create_object_fixtures(out,&name,fixtures,origin):create_object(out,&name);
 }
 vbvrt_string_drop(pathname);vbvrt_string_drop(name);return error;
}
int32_t vbv_get_object_fixtures(
    VbaObject **out, const VbaVariant *path, const VbaVariant *class_name,
    const VbaObjectFixtures *fixtures, void *error, const VbaLocale *conversion_locale
) {
 if(!fixtures_valid(fixtures))return 5;
 return get_object(out,path,class_name,fixtures,error, conversion_locale);
}
int32_t vbv_get_object(
    VbaObject **out, const VbaVariant *path, const VbaVariant *class_name,
    const VbaLocale *conversion_locale
) {return get_object(out,path,class_name,NULL,NULL, conversion_locale);}

