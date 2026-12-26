#ifndef VBA_LAYER_02_EXTERNAL_H
#define VBA_LAYER_02_EXTERNAL_H

#include "objects.h"

/* Services implemented by layer 03 and called by the object/invocation core.
   The isolated layer 02 test supplies these through liblayer3_com_mock.a.
   Keeping this ABI here lets layer 02 compile without higher-layer headers. */
typedef struct VbaEventTarget VbaEventTarget;
typedef struct VbaComCallException VbaComCallException;
typedef struct VbaComPublicParameters VbaComPublicParameters;

/* The SDK Invoke ABI cannot carry our immutable locale pointer. An outgoing
   call exposes it only for the duration of that call, including reentrant
   native PUBLIC/RECEIVE entries. Those entries immediately pass it explicitly
   to their private adapters. A host entry without a call scope snapshots the
   installed system locale. This metadata never changes the system slot or the
   LCID sent to COM; converting an LCID to locale data is separate work. */
typedef struct VbaComLocaleScope {
    const struct VbaComLocaleScope *previous;
    const VbaLocale *locale;
} VbaComLocaleScope;
void vbvrt_com_locale_enter(VbaComLocaleScope *scope, const VbaLocale *locale);
void vbvrt_com_locale_leave(const VbaComLocaleScope *scope);
const VbaLocale *vbvrt_com_call_locale(void);

typedef struct {
    const VbaObjectType *(*type)(VbaObject *object);
    const void *(*identity)(VbaObject *object);
    int (*same_contract)(VbaObject *a, VbaObject *b);
    int32_t (*connect)(VbaEventTarget *target, VbaObject *source, uint64_t generation);
    void (*invalidate)(void *connection);
    int32_t (*disconnect)(void *connection);
} VbaEventBridge;

const VbaEventBridge *event_bridge(void);
int32_t events_initialize(VbaObject *owner);
void events_dispose(VbaObject *owner);

int32_t com_source_allocation(const VbaObjectType *type, uint64_t *extra);
void com_source_initialize(VbaObject *owner);
void com_source_dispose(VbaObject *owner);
int32_t com_source_view_status(VbaObject *owner);
int32_t com_source_query(VbaObject *owner, const void *iid, void **out);
int32_t com_event_query(VbaObject *object, const void *iid, void **out);
int32_t com_enum_query(VbaObject *object, const void *iid, void **out);
int32_t com_object_delegate(VbaObject *object, void **out);

int32_t com_reference_construct(VbaObject **out, const VbaObjectType *type);
int32_t com_reference_check(VbaObject *object, const VbaObjectType *type);
int32_t com_reference_select(VbaObject **out, VbaObject *object, const VbaObjectType *type);
const void *object_foreign_identity(VbaObject *foreign);

int32_t com_builtin_names(
    VbaObject *object, const void *iid, uint16_t **names, uint32_t count,
    uint32_t locale, int32_t *ids
);
int32_t com_builtin_invoke(
    VbaObject *object, int32_t member, const void *iid, uint32_t locale,
    uint16_t flags, void *params, void *result, void *exception, uint32_t *bad,
    const VbaLocale *conversion_locale
);
int32_t com_view_names(
    VbaObject *view, const void *iid, uint16_t **names, uint32_t count,
    uint32_t locale, int32_t *ids
);
int32_t com_view_invoke(
    VbaObject *view, int32_t member, const void *iid, uint32_t locale,
    uint16_t flags, void *params, void *result, void *exception, uint32_t *bad
);
int32_t com_call_dynamic(
    VbaVariant *out, VbaObject *object, const char *member, int32_t flags,
    int32_t count, const VbaInvokeArg *actual, int32_t argument_error,
    const VbaLocale *conversion_locale
);
int32_t com_default_value(
    VbaVariant *out, VbaObject *object, int32_t *found, const VbaLocale *conversion_locale
);

#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
HRESULT vbv_com_dispatch_import(VbaObject **out, IUnknown *source);
HRESULT vbv_com_dispatch_export(IDispatch **out, VbaObject *source);
#else
int32_t com_public_names(
    VbaObject *owner, void *binding, const uint8_t *iid,
    uint16_t **names, uint32_t count, uint32_t locale, int32_t *out
);
int32_t com_public_invoke(
    VbaObject *owner, void *binding, int32_t member, const uint8_t *iid,
    uint32_t locale, uint16_t flags, VbaComPublicParameters *params,
    VbaVariant *result, VbaComCallException *exception, uint32_t *bad,
    const VbaLocale *conversion_locale
);
#endif

#endif
