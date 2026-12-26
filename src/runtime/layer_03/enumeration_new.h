#ifndef VBA_ENUMERATION_NEW_H
#define VBA_ENUMERATION_NEW_H

#include "com_call.h"
#include "../layer_02/arrays.h"

/* ENUM leaves for the compiler-selected enumeration paths.
   State is zero initialized, private to one loop scope, and cleared on exit.
   Acquisitions borrow their source and replace state only on success. */
enum {
    VBA_EACH_INACTIVE, VBA_EACH_ARRAY, VBA_EACH_NATIVE, VBA_EACH_FOREIGN
};
typedef struct {
    void *owner;
    uint64_t index;
    uint32_t kind;
    uint16_t element;
    uint16_t fetched;
} VbaEachState;

/* A compiler-built direct enumeration-member call, with fresh owned result
   storage even on failure. No Invoke/binding/COM result conversion occurs.
   Dynamic acquisition receives the project's immutable type-to-entry map,
   or uses DISPID_NEWENUM from a native library's compiled dispatch contract.
   Typed acquisition simply calls its member and uses each_adopt. This keeps
   the existing VbaObjectType ABI unchanged. The acquisition's conversion
   locale is forwarded as the final argument; compiled VBA members ignore it,
   while native members receive it as their uniform final locale argument. */
typedef int32_t (*VbaEachMember)(
    void *error, VbaVariant *out, VbaObject *object,
    const VbaLocale *conversion_locale
);
typedef struct {
    const VbaObjectType *type;
    VbaEachMember call;
} VbaEachClass;
typedef struct {
    uint32_t count;
    const VbaEachClass *classes;
} VbaEachClasses;

/* Array views never clone or own the descriptor. Locking also protects an
   array held in a Variant from replacement. Unallocated is 92. Typed loops
   compose clear, index/count, typed access/Let, advance and state cleanup in
   IR; element supplies the storage tag for dynamically acquired arrays. */
int32_t vbv_each_array(VbaEachState *state, VbaArray *array, uint16_t element);
int32_t vbv_each_adopt(VbaEachState *state, const VbaVariant *result);
int32_t vbv_each_acquire(
    VbaEachState *state, const VbaVariant *source, const VbaEachClasses *classes,
    void *error, const VbaLocale *conversion_locale
);
int32_t vbv_each_acquire_object(
    VbaEachState *state, const VbaVariant *source, const VbaEachClasses *classes,
    void *error, const VbaLocale *conversion_locale
);
void vbv_each_clear(VbaEachState *state);

/* counter is the resolved true Variant slot, never a typed view. A raw BYREF
   value left by a foreign Next is 13 before another fetch. A locked owned
   array is 10 and stays in the counter. */
int32_t vbv_each_clear_variant(VbaVariant *counter);

/* Both forms clear the counter before fetching, including the final fetch.
   Native values use ordinary stores. Foreign Variant results are written
   straight into counter, without importing/normalizing/dereferencing them.
   Object counters accept only DISPATCH; type/builtin carry the declaration's
   constraint. A store/clear error keeps state for procedure-exit cleanup.
   End and foreign Next failure release state immediately. Next errors publish Err;
   native callback failures retain their native status. Uninitialized is
   92. out is published only on success. origin supplies source/help binding. */
int32_t vbv_each_next(
    int16_t *out, VbaEachState *state, VbaVariant *counter,
    const VbaComCallOrigin *origin, const VbaLocale *conversion_locale
);
int32_t vbv_each_object_next(
    int16_t *out, VbaEachState *state, VbaObject **counter,
    const VbaObjectType *type, int32_t builtin, const VbaComCallOrigin *origin,
    const VbaLocale *conversion_locale
);

/* Failed Next publication: first fetch is 92, later fetches use CALL status
   mapping. Only a successful ISupportErrorInfo query and a non-failing
   InterfaceSupportsErrorInfo(IID_IEnumVARIANT) permit consuming IErrorInfo.
   S_FALSE permits it too. Missing help fields retain native defaults. No
   GetTypeInfo or EXCEPINFO/deferred fill-in is used. Success has no effects. */
int32_t marshal_enum_failure(
    void *enumerator, int32_t hresult, int32_t first,
    const VbaComCallOrigin *origin
);

/* Native callback shared with the outgoing IEnumVARIANT view. */
int32_t enumerator_next(
    int16_t *out, VbaObject *object, VbaVariant *counter, const VbaLocale *conversion_locale
);
/* Raw IUnknown result binding: no enumerator query, wrapper or import. */
int32_t vbv_unknown_reference(VbaObject **out, const VbaVariant *source);

#endif
