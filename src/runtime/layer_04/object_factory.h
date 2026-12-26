#ifndef VBA_LAYER_04_OBJECT_FACTORY_H
#define VBA_LAYER_04_OBJECT_FACTORY_H
#include "../layer_02/objects.h"

/* Builtin selection, automatic creation and CreateObject/GetObject policy.
   The object core supplies allocation and lifetime without naming providers. */
extern const VbaObjectType vba_assert_type;
extern const VbaObjectType vba_permissive_assert_type;
extern const VbaObjectType vba_fakes_type;
int32_t vbv_object_new(VbaObject **out, int32_t kind);
int32_t vbv_object_load(VbaObject **out, VbaObject **slot, int32_t auto_kind);

int32_t create_object(VbaObject **out,const VbaString *name);
/* Empty server selects local activation; nonempty servers raise 429.
   GetObject retains Missing versus empty PathName. Nonempty paths raise 432.
   Fresh outputs commit only on success. */
int32_t vbv_create_object_server(VbaObject **out,const VbaString *name,const VbaString *server);
int32_t vbv_get_object(
    VbaObject **out, const VbaVariant *path, const VbaVariant *class_name,
    const VbaLocale *conversion_locale
);
/* Immutable per-project mappings. Factory callbacks use the checked native
   parameterless Object-result ABI; the output is fresh and commits on success. */
typedef int32_t (*VbaObjectFixtureCall)(void *error,VbaObject **out);
typedef struct {const uint16_t *name;uint32_t length;VbaObjectFixtureCall call;} VbaObjectFixture;
typedef struct {int32_t count;const VbaObjectFixture *entries;} VbaObjectFixtures;
_Static_assert(sizeof(VbaObjectFixture)==VBA_ABI_LAYOUT(24,12,12) && offsetof(VbaObjectFixture,call)==VBA_ABI_LAYOUT(16,8,8),"object fixture layout");
_Static_assert(sizeof(VbaObjectFixtures)==VBA_ABI_LAYOUT(16,8,8) && offsetof(VbaObjectFixtures,entries)==VBA_ABI_LAYOUT(8,4,4),"object fixture context layout");
int32_t create_object_fixtures(VbaObject **out,const VbaString *name,const VbaObjectFixtures *fixtures,void *error);
int32_t vbv_create_object_server_fixtures(VbaObject **out,const VbaString *name,const VbaString *server,const VbaObjectFixtures *fixtures,void *error);
int32_t vbv_get_object_fixtures(
    VbaObject **out, const VbaVariant *path, const VbaVariant *class_name,
    const VbaObjectFixtures *fixtures, void *error, const VbaLocale *conversion_locale
);

#endif
