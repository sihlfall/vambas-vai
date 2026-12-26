#ifndef VBA_LAYER_01_OBJECTS_H
#define VBA_LAYER_01_OBJECTS_H
#include "variant.h"
#include "../layer_00/locale.h"
/* Callback slots are shared ABI metadata. Layer 01 never calls them or
   references the native dispatch vtable supplied by the higher runtime. */

/* Object references are COM-compatible pointers. The first word is a vtable;
   the reference can address the concrete object or one of its embedded views. */
typedef struct VbaRecordType VbaRecordType;
typedef struct VbaArray VbaArray;
typedef struct VbaObject VbaObject;
typedef int32_t (*VbaLifecycle)(void *error,VbaObject *object);
typedef struct VbaInvokeArg VbaInvokeArg;
typedef int32_t (*VbaInvoke)(
    void *error, VbaVariant *out, VbaObject *object, const char *name,
    int32_t flags, int32_t count, const VbaInvokeArg *args,
    const VbaLocale *conversion_locale
);
typedef struct VbaInterface VbaInterface;
typedef struct VbaMember VbaMember;
typedef struct VbaDispatchSignature VbaDispatchSignature;
/* Compiler-owned name groups retain accessor table order. Public IDs may be
   explicit source attributes; the sorted ID index is separate from group order. */
/* Names are ASCII-folded UTF-16, sorted by unsigned code units. index is a
   class group index, or the first matching formal index within an accessor group. */
typedef struct {const uint16_t *name;uint32_t length,index;} VbaDispatchName;
typedef struct {
 const char *name;
 int32_t id;
 uint32_t count;
 const uint32_t *members;
 uint32_t parameter_count;
 const VbaDispatchName *parameters;
} VbaDispatchGroup;
typedef struct {int32_t id;uint32_t group;} VbaDispatchID;
typedef struct {
 uint64_t count;
 const VbaMember *members;
 const VbaDispatchSignature *signatures;
 uint32_t group_count;
 const VbaDispatchGroup *groups;
 const uint32_t *member_groups;
 const VbaDispatchID *ids;
 const VbaDispatchName *names;
} VbaDispatchContract;
_Static_assert(sizeof(VbaDispatchName)==VBA_ABI_LAYOUT(16,12,12) && offsetof(VbaDispatchName,index)==VBA_ABI_LAYOUT(12,8,8),"dispatch name layout");
_Static_assert(sizeof(VbaDispatchGroup)==VBA_ABI_LAYOUT(40,24,24) && offsetof(VbaDispatchGroup,members)==VBA_ABI_LAYOUT(16,12,12) && offsetof(VbaDispatchGroup,parameters)==VBA_ABI_LAYOUT(32,20,20),"dispatch group layout");
_Static_assert(sizeof(VbaDispatchID)==8 && sizeof(VbaDispatchContract)==VBA_ABI_LAYOUT(64,40,36) && offsetof(VbaDispatchContract,groups)==VBA_ABI_LAYOUT(32,20,20) && offsetof(VbaDispatchContract,names)==VBA_ABI_LAYOUT(56,32,32),"dispatch contract layout");
typedef int32_t (*VbaEventCall)(void *error,VbaObject *receiver,void **arguments);
/* WithEvents field metadata, including fields without handlers. A one-based
   event column indexes calls. A null entry means there is no handler. */
typedef struct {
    uint64_t offset;
    const struct VbaObjectType *source;
    uint32_t handler_count; /* Length of calls. */
    const VbaEventCall *calls;
} VbaEventField;
/* Fixed native allocation prefix: payload, aligned target pointers, then an
   optional subscriber head. Optional COM views follow this entire prefix. */
typedef struct {
    uint64_t native_size, targets_offset, subscribers_offset;
    const struct VbaObjectType *const *source_interfaces; /* Optional NULL-terminated list. */
} VbaEventLayout;
/* Constant initializer for runtime-owned native types; generated classes emit
   equivalent target-specific constants. Payload sizes must be representable. */
#define VBA_EVENT_LAYOUT(payload_bytes,field_count,emits) { \
 .native_size=(payload_bytes)+(sizeof(void*)-(payload_bytes)%sizeof(void*))%sizeof(void*)+((field_count)+!!(emits))*sizeof(void*), \
 .targets_offset=(field_count)?(payload_bytes)+(sizeof(void*)-(payload_bytes)%sizeof(void*))%sizeof(void*):0, \
 .subscribers_offset=(emits)?(payload_bytes)+(sizeof(void*)-(payload_bytes)%sizeof(void*))%sizeof(void*)+(field_count)*sizeof(void*):0 }
typedef struct {
    uint8_t iid[16], clsid[16];
    const void *implementation; /* Compiler-owned native COM table, when implemented. */
} VbaComReference;
/* A wrapper may expose its own interfaces and identity alongside these views
   of a wrapped native object. The type is stable and the target is borrowed. */
typedef struct {
    const struct VbaObjectType *(*type)(VbaObject *self);
    VbaObject *(*target)(VbaObject *self);
    /* Optional. The error for the default member while there is no target. */
    int32_t (*error)(VbaObject *self);
} VbaObjectProjection;
/* State precedes VB initialization and survives VB field cleanup. dispose
   also accepts a partially initialized state after initialization fails. */
typedef struct {
    uint64_t size, align;
    int32_t (*initialize)(VbaObject *self);
    void (*dispose)(VbaObject *self);
    const VbaObjectProjection *projection;
    /* Optional native Automation view. Returns an HRESULT and an owned reference. */
    int32_t (*export_dispatch)(void **out, VbaObject *self);
    /* Optional VB6 TypeName override for a runtime-supplied class. */
    VbaStringView vb6_type_name;
} VbaNativeState;
typedef struct VbaObjectType {
 uint64_t size;
 const VbaRecordType *fields; /* Payload immediately follows the private header. */
 void (*dispose)(VbaObject *object); /* Releases custom payload; allocator frees header. */
 VbaLifecycle initialize,terminate;
 VbaInvoke invoke;
 uint64_t interface_count;
 const VbaInterface *interfaces;
 const uint16_t *name; /* Compiler-owned UTF-16 class name; no trailing NUL needed. */
 uint32_t name_length;
 uint64_t event_field_count;
 const VbaEventField *event_fields;
 const VbaEventLayout *event_layout; /* NULL for types without event storage. */
 const VbaDispatchContract *dispatch; /* Explicit public IDispatch member contract. */
 const VbaComReference *reference; /* Imported interface/coclass, not native storage. */
 const uint8_t *iid; /* Compiler-owned native interface identity (16 GUID bytes). */
 const struct VbaComEventTable *com_events; /* Optional compiler-owned event ABI. */
 /* Payloads have zero defaults. Required when fields is non-NULL. Releases the
    field owners in declaration order after events and custom disposal; the
    payload is freed afterwards, so the walk need not empty it. A normal
    teardown stops at the first field that reports an error and returns that
    error; later fields stay unreleased. While an error unwinds (unwinding
    nonzero) nothing stops: such a field is skipped and 0 is returned. */
 int32_t (*clear_fields)(void *fields,int32_t unwinding);
 const VbaNativeState *native;
} VbaObjectType;
static inline uint64_t vbvrt_object_prefix_size(const VbaObjectType *type) {
    return type->event_layout ? type->event_layout->native_size : type->size;
}
static inline uint64_t vbvrt_native_offset(const VbaObjectType *type) {
    uint64_t size = vbvrt_object_prefix_size(type);
    uint64_t align = type->native->align;
    return size + (align - size % align) % align;
}
static inline uint64_t vbvrt_object_native_size(const VbaObjectType *type) {
    return type->native ? vbvrt_native_offset(type) + type->native->size :
        vbvrt_object_prefix_size(type);
}
typedef void (*VbaInterfaceMethod)(void); /* Erased native entry point; caller uses its checked signature. */
struct VbaInterface {const VbaObjectType *type;uint64_t count;const VbaInterfaceMethod *methods;};
_Static_assert(sizeof(VbaInterface)==VBA_ABI_LAYOUT(24,24,16),"interface descriptor layout");
#if defined(_WIN32)
#define VBA_COM_CALL __stdcall
#else
#define VBA_COM_CALL
#endif
/* IDispatch vtable layout (IUnknown slots first). Parameter types are the
   Automation ones by size: HRESULT/DISPID int32, ULONG/UINT/LCID uint32, WORD
   uint16, REFIID a 16-byte GUID pointer, LPOLESTR UTF-16 pointers. */
typedef struct VbaComVtbl {
 int32_t (VBA_COM_CALL *query_interface)(VbaObject *self,const void *iid,void **out);
 uint32_t (VBA_COM_CALL *add_ref)(VbaObject *self);
 uint32_t (VBA_COM_CALL *release)(VbaObject *self);
 int32_t (VBA_COM_CALL *type_info_count)(VbaObject *self,uint32_t *out);
 int32_t (VBA_COM_CALL *type_info)(VbaObject *self,uint32_t index,uint32_t locale,void **out);
 int32_t (VBA_COM_CALL *ids_of_names)(VbaObject *self,const void *iid,uint16_t **names,uint32_t count,uint32_t locale,int32_t *out);
 int32_t (VBA_COM_CALL *invoke)(VbaObject *self,int32_t member,const void *iid,uint32_t locale,uint16_t flags,void *params,void *result,void *exception,uint32_t *bad);
} VbaComVtbl;
_Static_assert(sizeof(VbaComVtbl)==7*sizeof(void*),"IDispatch vtable layout");
/* The header at the start of every native object. The 32-bit layout of Win32
   and Wasm orders the fields differently to keep offset 16 free for vb6_word. */
#if UINTPTR_MAX == UINT32_MAX && (defined(_WIN32) || defined(__wasm32__))
#define VBA_OBJECT_VB6_WORD 1
struct VbaObject {
    const VbaComVtbl *vtbl;
    const VbaObjectType *type;
    uint64_t references;
    /* NOT unused, although no code here ever reads it: VB6 programs read this
       word directly from memory, at ObjPtr(object) + 16. In a VB6 DataObject it
       holds the IDataObject of the current OLE drag, which programs call to get
       Unicode file names and file contents. It must stay at offset 16, and must
       be zero in every other object and outside a drag. Set it only through
       vbvrt_object_set_vb6_word. See
       llvm/audits/data-object/2026-12-25-vb6-wine/README.md. */
    void *vb6_word;
    uint32_t flags;
    int32_t kind;
};
_Static_assert(offsetof(VbaObject, vb6_word) == 16, "VB6 programs read ObjPtr(DataObject) + 16");
#else
struct VbaObject {
    const VbaComVtbl *vtbl;
    uint64_t references;
    int32_t kind;
    uint32_t flags;
    const VbaObjectType *type;
};
#endif
/* Publishes a borrowed pointer to VB6 code that reads the header. Only 32-bit
   programs do, so the other layouts have no such word. */
static inline void vbvrt_object_set_vb6_word(VbaObject *object, void *value) {
#ifdef VBA_OBJECT_VB6_WORD
    object->vb6_word = value;
#else
    (void)object;
    (void)value;
#endif
}
typedef struct {
    const VbaComVtbl *vtbl;
    VbaObject *owner;
    const VbaInterface *contract;
} VbaObjectView;
typedef struct {
    VbaInterfaceMethod method;
    VbaObject *owner;
} VbaInterfaceTarget;
_Static_assert(
    sizeof(VbaObjectView) == 3 * sizeof(void *) &&
    offsetof(VbaObjectView, vtbl) == 0 &&
    offsetof(VbaObjectView, owner) == sizeof(void *) &&
    offsetof(VbaObjectView, contract) == 2 * sizeof(void *),
    "object view layout"
);
_Static_assert(
    sizeof(VbaInterfaceTarget) == 2 * sizeof(void *) &&
    offsetof(VbaInterfaceTarget, owner) == sizeof(void *),
    "interface target layout"
);
/* Runtime-private flags: 1 constructing, 2 terminated once, 4 disposing,
   VBA_OBJECT_COM_SOURCE for initialized embedded COM views,
   VBA_OBJECT_COM_STORAGE when the allocation reserved their trailing space,
   and VBA_OBJECT_TERMINATING while Class_Terminate runs. */
enum { VBA_OBJECT_COM_SOURCE=8,VBA_OBJECT_COM_STORAGE=16,VBA_OBJECT_TERMINATING=32 };
_Static_assert(sizeof(VbaObject)==VBA_ABI_LAYOUT(32,32,24) && offsetof(VbaObject,vtbl)==0 && offsetof(VbaObject,references)==VBA_ABI_LAYOUT(8,8,4) && offsetof(VbaObject,type)==VBA_ABI_LAYOUT(24,4,20),"object header layout");
_Static_assert(sizeof(VbaObjectType)==VBA_ABI_LAYOUT(152,96,88) && offsetof(VbaObjectType,invoke)==VBA_ABI_LAYOUT(40,24,24) && offsetof(VbaObjectType,interfaces)==VBA_ABI_LAYOUT(56,40,36) && offsetof(VbaObjectType,name)==VBA_ABI_LAYOUT(64,44,40) && offsetof(VbaObjectType,event_fields)==VBA_ABI_LAYOUT(88,64,56) && offsetof(VbaObjectType,event_layout)==VBA_ABI_LAYOUT(96,68,60) && offsetof(VbaObjectType,dispatch)==VBA_ABI_LAYOUT(104,72,64) && offsetof(VbaObjectType,reference)==VBA_ABI_LAYOUT(112,76,68) && offsetof(VbaObjectType,iid)==VBA_ABI_LAYOUT(120,80,72),"object descriptor layout");
_Static_assert(offsetof(VbaObjectType,com_events)==VBA_ABI_LAYOUT(128,84,76),"compiled COM events offset");
_Static_assert(offsetof(VbaObjectType,clear_fields)==VBA_ABI_LAYOUT(136,88,80),"compiled class field cleanup offset");
_Static_assert(offsetof(VbaObjectType,native)==VBA_ABI_LAYOUT(144,92,84),"native class state offset");
_Static_assert(
    offsetof(VbaEventLayout, targets_offset) == 8 &&
    offsetof(VbaEventLayout, subscribers_offset) == 16 &&
    offsetof(VbaEventLayout, source_interfaces) == 24,
    "event storage layout"
);
_Static_assert(
    sizeof(VbaEventField) == VBA_ABI_LAYOUT(32, 24, 20) &&
    offsetof(VbaEventField, source) == 8 &&
    offsetof(VbaEventField, handler_count) == VBA_ABI_LAYOUT(16, 12, 12) &&
    offsetof(VbaEventField, calls) == VBA_ABI_LAYOUT(24, 16, 16),
    "event field layout"
);
enum { O_ASSERT=1,O_PERMISSIVE_ASSERT=2,O_FAKES=3,O_ENUMERATOR=5 };
/* Stable dispatch-interface identities; index zero is IDispatch. These do not
   register coclasses or make unsupported built-ins exportable. */
extern const uint8_t vba_builtin_object_iids[4][16];
/* Every O_ENUMERATOR begins with this private header. Implementations own their
   cursor and disposal; no Collection layout or COM vtable is assumed by loops. */
typedef struct {
    VbaObject object;
    int32_t (*next)(
        int16_t *out, VbaObject *object, VbaVariant *counter,
        const VbaLocale *conversion_locale
    );
#ifdef _WIN32
    struct { const void *vtbl; } exported;
#endif
} VbaEnumerationObject;
typedef struct {const char *name;int32_t kind;const void *value;} VbaObjectArg;
_Static_assert(sizeof(VbaObjectArg)==VBA_ABI_LAYOUT(24,12,12) && offsetof(VbaObjectArg,value)==VBA_ABI_LAYOUT(16,8,8),"object argument layout");

const VbaObjectType *vbv_class_find(const VbaObjectType *const *types,uint64_t count,const uint16_t *name,uint32_t length);
#endif
