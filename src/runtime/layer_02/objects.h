#ifndef VBA_OBJECTS_H
#define VBA_OBJECTS_H
#include "variant.h"
#include "../layer_01/objects.h"
extern const VbaComVtbl vba_object_vtable;
extern const VbaComVtbl vba_object_view_vtable;
/* Nonzero for a native object; zero for NULL and foreign COM pointers. */
static inline const VbaComVtbl *vbvrt_object_vtable(const VbaObject *reference) {
    return *(const VbaComVtbl *const *)reference;
}
static inline int vbvrt_object_native(const VbaObject *object) {
    return object && vbvrt_object_vtable(object) == &vba_object_vtable;
}
static inline const VbaObjectView *vbvrt_object_view(const VbaObject *reference) {
    return reference && vbvrt_object_vtable(reference) == &vba_object_view_vtable ?
        (const VbaObjectView *)reference :
        NULL;
}
/* Recover our owner while leaving a foreign reference available to its caller. */
static inline VbaObject *vbvrt_object_owner(VbaObject *reference) {
    const VbaObjectView *view = vbvrt_object_view(reference);
    return view ? view->owner : reference;
}
/* Byte count before the Windows Automation and event storage. */
uint64_t vbvrt_object_view_end(const VbaObjectType *type);
VbaObject *vbvrt_object_unknown(VbaObject *owner);
VbaObjectView *vbvrt_object_interface(VbaObject *owner, uint64_t index);

int32_t vbv_object_check(VbaObject *object,int32_t kind);
int32_t vbvrt_object_allocate(VbaObject **out,const VbaObjectType *type,int32_t kind);
static inline void *vbvrt_native_state(VbaObject *self) {
    return (char *)self + vbvrt_native_offset(self->type);
}
const VbaObjectType *vbvrt_object_projected_type(VbaObject *owner);
VbaObject *vbvrt_object_projected_target(VbaObject *owner);
/* The error for the default member of an owner without a target, or 0. */
int32_t vbvrt_object_projected_error(VbaObject *owner);
int32_t class_new(VbaObject **out,const VbaObjectType *type);
/* Embedding-host lookup. The generated project accessor exposes only local
   native class descriptors, with the compiler's ASCII name-folding policy. */
const VbaObjectType *vba_project_class_type(const uint16_t *name,uint32_t length);
int32_t vbv_class_construct(VbaObject **out,const VbaObjectType *type,void *error);
int32_t vbv_class_load(VbaObject **out,VbaObject **slot,const VbaObjectType *type,void *error);
int32_t vbv_class_check(VbaObject *object,const VbaObjectType *type,int32_t nullable);
int32_t vbv_class_check_exact(VbaObject *object,const VbaObjectType *type);
int32_t vbv_class_owner(VbaObject **out, VbaObject *reference, const VbaObjectType *type);
/* Select a borrowed view of the object or its projected target, or canonical
   IUnknown when type is NULL. For imported types, only check conformance and
   return the original pointer. */
int32_t vbv_class_select(VbaObject **out, VbaObject *reference, const VbaObjectType *type);
int32_t vbv_class_cast(VbaObject **out, VbaObject *reference, const VbaObjectType *type);
/* Select an owned view, consuming the input reference only on success. */
int32_t vbv_class_select_move(VbaObject **out, VbaObject *reference, const VbaObjectType *type);
/* Select a view in an owned cell, or canonical IUnknown when type is NULL.
   The cell keeps its reference on success and stays intact on failure. */
int32_t vbv_class_rebind(VbaObject **slot, const VbaObjectType *type);
/* Select from an owned raw cell. On success clear it and replace the output. */
int32_t vbv_class_select_slot(VbaObject **out, VbaObject **slot, const VbaObjectType *type);
int32_t vbv_typeof(int16_t *out,const VbaVariant *source,const VbaObjectType *type,int32_t builtin);
int32_t vbv_interface_resolve_slot(
    VbaInterfaceTarget *out, VbaObject *reference, const VbaObjectType *type,
    uint32_t slot, VbaInterfaceMethod fallback
);
int16_t vbv_object_equal(VbaObject *a,VbaObject *b);
void vbv_object_retain(VbaObject *object);
/* Empty the slot, then release its owner. */
void vbv_object_clear(VbaObject **slot);

/* A teardown context collects the first error that a released object's field
   cleanup reports, and selects its mode: while unwinding, the cleanup skips
   what would stop it. Contexts nest; Class_Terminate runs outside of them, so
   its own statements report their own errors. A release outside any context
   stops like a normal teardown and drops the error. */
typedef struct VbaTeardown {
    struct VbaTeardown *outer;
    int32_t error;
    int32_t unwinding;
} VbaTeardown;
void vbv_teardown_enter(VbaTeardown *teardown, int32_t unwinding);
int32_t vbv_teardown_leave(VbaTeardown *teardown);
/* vbv_object_clear in a normal teardown context: returns the first field
   cleanup error of the objects it releases, as Set x = Nothing reports it. */
int32_t vbv_object_release(VbaObject **slot);

/* Release the owner of an array cell in place. The cell keeps showing its
   object while Class_Terminate runs and while the object is disposed, and is
   emptied afterwards. During termination the cell owns the protective
   reference, so a callback that rewrites the cell releases the object itself
   and nothing is released twice. A value a callback installs in the cell is
   released in turn. A foreign object is detached before its release. */
void vbv_object_release_cell(VbaObject **cell);

/* The two halves of that release for another visible owner, such as a Variant
   header. Run the object's pending Class_Terminate while the owner still shows
   it, then finish: owned states whether the owner still holds the object, in
   which case its reference is dropped; otherwise the callback that replaced
   the object has dropped it already, and only a pending disposal remains. */
void vbvrt_object_terminate_visible(VbaObject *object);
void vbvrt_object_release_visible(VbaObject *object, int owned);
/* Consume an owned object/interface cell, isolating Err/private provenance
   and preserving LastDllError across cleanup callbacks. */
void vbv_object_clear_guarded(void **value);
int32_t vbv_object_store(VbaObject **slot,VbaObject *object);
/* Both raise entry points take a one-based column in the source class. */
int32_t vbv_raise_event(
    void *error, VbaObject *source, uint32_t column,
    void **arguments, const VbaLocale *conversion_locale
);
/* Generated SEND thunk for a COM-exported event. */
typedef int32_t (*VbaComEventSender)(
    void *error, void *sink, void **arguments, const VbaLocale *conversion_locale
);
int32_t vbv_raise_event_with_sender(
    void *error, VbaObject *source, uint32_t column,
    VbaComEventSender sender, void **arguments, const VbaLocale *conversion_locale
);
/* I_ALLOW_SUB permits a native Sub to return Empty without discarding a
   Function/foreign method's value, as required by CallByName. */
enum { I_METHOD=1,I_GET=2,I_LET=4,I_SET=8,I_DISCARD=16,I_PARENTHESES=32,I_ALLOW_SUB=64,P_BYREF=1,P_OPTIONAL=2,P_PARAMARRAY=4 };
struct VbaInvokeArg {const char *name;VbaVariant value;};
typedef int32_t (*VbaDefault)(void *error,void *out);
/* Scalar object formals use type for both built-ins and user classes. The
   builtin field belongs to object-array element constraints only. */
typedef struct {const char *name;int32_t flags,tag;const VbaObjectType *type;int32_t builtin;VbaDefault fallback;} VbaInvokeParameter;
typedef struct {
 VbaVariant value;
 uint64_t native[3];
 void *address;
 const VbaInvokeArg *actual;
 int32_t owns,copyback;
} VbaBinding;
typedef int32_t (*VbaMemberCall)(void *error,VbaVariant *out,VbaObject *object,VbaBinding *bindings);
/* is_default is a selection bitset: 1 = DISPID_VALUE, 2 = DISPID_NEWENUM.
 */
struct VbaMember {const char *name;int32_t flags,is_default,count;const VbaInvokeParameter *parameters;VbaMemberCall call;};
_Static_assert(sizeof(VbaInvokeArg)==VBA_ABI_LAYOUT(32,24,20) && offsetof(VbaInvokeArg,value)==VBA_ABI_LAYOUT(8,8,4),"invocation argument layout");
_Static_assert(sizeof(VbaBinding)==VBA_ABI_LAYOUT(72,56,56) && offsetof(VbaBinding,address)==VBA_ABI_LAYOUT(48,40,40),"invocation binding layout");
_Static_assert(sizeof(VbaInvokeParameter)==VBA_ABI_LAYOUT(40,24,24) && offsetof(VbaInvokeParameter,fallback)==VBA_ABI_LAYOUT(32,20,20),"invocation parameter layout");
_Static_assert(sizeof(VbaMember)==VBA_ABI_LAYOUT(40,24,24) && offsetof(VbaMember,call)==VBA_ABI_LAYOUT(32,20,20),"invocation member layout");
/* Automation signatures are distinct from native binding helpers (notably
   public fields' synthetic index ParamArray). Results use VT_VOID for Subs. */
/* Declaration-ordered headers, with an unused ParamArray formal slot and its
   extras appended after all formals. count includes those slots and extras.
   A rejected extra names that appended index for the outer source map. */
typedef int32_t (*VbaComPublicEntry)(
    void *context, VbaObject *owner, VbaVariant *const *arguments,
    uint32_t count, VbaVariant *result, uint32_t *bad,
    const VbaLocale *conversion_locale
);
enum {
    VBA_PUBLIC_NONE, VBA_PUBLIC_ARRAY, VBA_PUBLIC_SCALAR,
    VBA_PUBLIC_OBJECT, VBA_PUBLIC_VARIANT, VBA_PUBLIC_FIELD,
    VBA_PUBLIC_THROUGH_MASK = 255, VBA_PUBLIC_FIELD_ACCESSOR = 256
};
struct VbaDispatchSignature {
    int32_t tag, count;
    const VbaInvokeParameter *parameters;
    VbaComPublicEntry entry;
    const char *declared_name;
    int32_t through;
};
_Static_assert(
    sizeof(VbaDispatchSignature) == VBA_ABI_LAYOUT(40, 24, 24) &&
    offsetof(VbaDispatchSignature, entry) == VBA_ABI_LAYOUT(16, 12, 12) &&
    offsetof(VbaDispatchSignature, through) == VBA_ABI_LAYOUT(32, 20, 20),
    "dispatch signature layout"
);
void vbv_invoke_argument(VbaInvokeArg *out,const char *name,const VbaVariant *value,int32_t byref);
int32_t vbvrt_object_invoke(
    void *error, VbaVariant *out, const VbaVariant *receiver, const char *name,
    int32_t flags, int32_t count, const VbaInvokeArg *args,
    const VbaLocale *conversion_locale
);
/* Runtime member name and exact VbCallType selector. Arguments are borrowed
   Variant values/views; setters use the final argument as RHS. Fresh output
   commits on success, while completed ByRef/member effects survive errors. */
int32_t vbv_call_by_name(
    void *error, VbaVariant *out, VbaObject *receiver, const VbaString *name,
    int32_t call_type, int32_t count, const VbaInvokeArg *args,
    const VbaLocale *conversion_locale
);
/* Explicit native rtcCallByName profile. name is a borrowed UTF-16 BSTR data
   pointer; arguments is native Variant() storage, locked through invocation. */
int32_t vbv_rtc_call_by_name(
    void *error, VbaVariant *out, VbaObject *receiver, intptr_t name,
    int32_t call_type, VbaArray **arguments, int32_t lcid,
    const VbaLocale *conversion_locale
);
int32_t vbvrt_builtin_invoke(
    void *error, VbaVariant *out, VbaObject *object, const char *name, int32_t flags,
    int32_t count, const VbaInvokeArg *args, const VbaLocale *conversion_locale
);
int32_t vbvrt_native_box(VbaVariant *out,const void *native,int32_t tag);
void vbvrt_native_clear(void *native,int32_t tag);
/* Fresh output publishes the default-member result only on success, without
   copying/retaining it. Results own their payload or use an SDK ByRef envelope;
   outgoing borrowed call headers never enter this result channel.
   Failure leaves out untouched and releases any partial
   result while preserving Err, invocation provenance and LastDllError. */
int32_t object_default(
    VbaVariant *out, void *object, const VbaLocale *conversion_locale
);
int32_t vbvrt_object_value(
    VbaVariant *out, const VbaVariant *source, const VbaLocale *conversion_locale
);
/* Follows at most levels default members, or with 0 all of them. */
int32_t vbvrt_object_value_levels(
    VbaVariant *out, const VbaVariant *source, int32_t levels,
    const VbaLocale *conversion_locale
);
int32_t vbv_object_value_at(
    VbaVariant *out, const VbaVariant *source, int32_t levels, void *error,
    const VbaLocale *conversion_locale
);
int32_t vbv_variant_to_at(
    void *out, const VbaVariant *source, int32_t tag, void *error,
    const VbaLocale *locale
);
void *vbv_invocation_error_push(void *error);
void vbv_invocation_error_pop(void *previous);
void vbvrt_invocation_error_status(int32_t status);
/* An evaluated receiver, separate from language/Automation values. Array
   captures own only their descriptor guard; Value owns an ordinary Variant. */
enum { VBA_CAPTURE_EMPTY, VBA_CAPTURE_VALUE, VBA_CAPTURE_ARRAY };
typedef struct {
    uint32_t kind;
    uint32_t element_tag;
    VbaArray *array;
    VbaVariant value;
} VbaInvocationCapture;
int32_t vbv_element_value_at(
    VbaVariant *out, const VbaVariant *source, const VbaInvocationCapture *receiver,
    void *error, const VbaLocale *conversion_locale
);

_Static_assert(sizeof(VbaInvocationCapture) == VBA_ABI_LAYOUT(40, 32, 28) &&
    _Alignof(VbaInvocationCapture) == VBA_ABI_LAYOUT(8, 8, 4) &&
    offsetof(VbaInvocationCapture, kind) == 0 &&
    offsetof(VbaInvocationCapture, element_tag) == 4 &&
    offsetof(VbaInvocationCapture, array) == 8 &&
    offsetof(VbaInvocationCapture, value) == VBA_ABI_LAYOUT(16, 16, 12),
    "invocation capture layout");

/* Prepare an empty output; failure leaves it untouched. Clear detaches the
   resource before releasing, so empty and reentrant cleanup are harmless. */
int32_t vbv_invocation_capture(
    VbaInvocationCapture *out, const VbaVariant *source
);
void vbv_invocation_capture_clear(VbaInvocationCapture *capture);
/* An array converts its indices to Long. The default member of an object
   receives them with their own types. */
int32_t vbv_capture_index(
    void *out, const VbaInvocationCapture *capture, int32_t rank,
    const VbaVariant *indices,
    const VbaLocale *conversion_locale
);
#endif
