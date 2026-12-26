#ifndef VBA_LAYER_01_ARRAYS_H
#define VBA_LAYER_01_ARRAYS_H
#include "variant.h"
#include "objects.h"
#include <string.h>

/* Shared operation tables describe higher-layer element lifecycle code.
   Layer 01 reads allocation metadata and never invokes their callbacks.
   Allocation results are fresh owners; general retirement is above this layer. */
typedef struct { uint32_t count; int32_t lower; } VbaArrayBound;

typedef struct VbaArray {
    uint16_t dimensions, features;
    uint32_t element_size, locks;
    void *data;
    VbaArrayBound bounds[1];
} VbaArray;

enum { A_AUTO=0x1, A_STATIC=0x2, A_EMBEDDED=0x4,
    A_FIXED=0x10, A_RECORD=0x20, A_HAVEIID=0x40, A_VARTYPE=0x80, A_BSTR=0x100,
    A_UNKNOWN=0x200, A_DISPATCH=0x400, A_VARIANT=0x800 };

/* Storage flags mark externally owned descriptor/data storage in this runtime.
   FIXED alone only prevents resizing: ordinary allocated fixed arrays still
   own their elements and descriptor. */
enum { A_BORROWED_STORAGE=A_AUTO|A_STATIC|A_EMBEDDED };

struct VbaArrayOperations;

/* FADF_CREATEVECTOR: SafeArrayCreateVector allocated descriptor and data as
   one block. It describes allocation layout only; SafeArrayRedim and
   SafeArrayDestroy handle it, and native code never frees such data itself.
   VB6/VBA publish such SDK replacements. MinGW headers do not define it. */
enum { A_CREATEVECTOR=0x2000 };

typedef struct VbaObjectType VbaObjectType;

/* Declaration contexts name a native type/builtin. Dynamic contexts borrow the
   standard SAFEARRAY IID; descriptors contain no native type pointers. */
typedef struct {const VbaObjectType *type;int32_t builtin;const uint8_t *iid;} VbaObjectArrayType;

_Static_assert(sizeof(VbaObjectArrayType)==VBA_ABI_LAYOUT(24,12,12) && offsetof(VbaObjectArrayType,iid)==VBA_ABI_LAYOUT(16,8,8),"object array constraint layout");

inline const uint8_t *vbvrt_object_array_type_iid(const VbaObjectArrayType *type) {
    if(!type || type->builtin<0 || type->builtin>3 || (type->type && type->builtin))return NULL;
    if(type->iid)return type->iid;
    if(type->type)return type->type->reference?type->type->reference->iid:type->type->iid;
    return vba_builtin_object_iids[type->builtin];
}

/* Create a fresh zero-element IID-bearing descriptor. The caller supplies a
   valid output slot; generated LLVM preserves existing arrays before calling. */
int32_t vbv_create_empty_object_array(
    VbaArray **out, const VbaObjectArrayType *type
);

/* Compiler-selected element walks and storage/reset strategies. The runtime
   shares allocation, live lock validation and transactional publication.
   Allocators supply zeroed fresh storage; native elements have zero defaults.
   A failed copy leaves its completed prefix owned by that destination.
   reset_data uses the supplied count; reset_fixed may pass a shallow
   descriptor whose payload contains detached old Object cells. The data
   reset visits elements in order and stops at the first error, which only
   record elements report: the visited prefix stays reset, and plain bytes
   are zeroed only after the whole walk succeeds. There is no preflight;
   contained arrays check their own locks when the walk reaches them.
   storage is a rank-zero allocation template: only geometry from live
   descriptors is filled at execution time. Callers select allocation separately.
   box_tag is zero for families without a Variant representation; copy_error
   maps BSTR allocation failure for owned copies on the selected platform. */
typedef struct VbaArrayAllocation VbaArrayAllocation;

typedef struct VbaArrayOperations {
    int32_t (*copy)(VbaArray *out,const VbaArray *source,size_t count);
    /* Reset element values, retaining the descriptor, buffer and bounds.
       The caller supplies the lock and owning-binding policy. */
    int32_t (*reset_data)(VbaArray *array, size_t count);
    const VbaArrayAllocation *storage;
    /* Apply fixed-array Erase policy around reset_data. */
    int32_t (*reset_fixed)(
        VbaArray *array, const struct VbaArrayOperations *operations, size_t count
    );
    uint32_t box_tag;
    int32_t copy_error;
} VbaArrayOperations;

_Static_assert(sizeof(VbaArrayOperations) == 4 * sizeof(void *) + 8,
    "compiled array operations layout");

/* Compiler-checked allocation geometry. Bounds have both source order (SDK
   input/Preserve) and descriptor order. error defers total-size overflow (7)
   until after live lock and Preserve checks; shape_error separately denotes
   invalid bounds (9). No owner or callback is stored in an Automation value. */
struct VbaArrayAllocation {
    const VbaArrayBound *bounds, *descriptor_bounds;
    const uint8_t *iid;
    size_t count, bytes, header_bytes, bounds_bytes;
    uint32_t element_size;
    uint16_t element_tag, features;
    uint32_t prefix;
    int32_t error;
};

_Static_assert(sizeof(VbaArrayAllocation)==VBA_ABI_LAYOUT(72,44,44) &&
    offsetof(VbaArrayAllocation,element_size)==VBA_ABI_LAYOUT(56,28,28),"compiled allocation geometry layout");

/* Prepare geometry from a non-NULL source without allocating. The caller
   supplies source->dimensions bounds and retains them and the source through
   allocation. Overflow returns 7 and leaves out unchanged. */
int32_t vbv_array_prepare_like(
    VbaArrayAllocation *out, const VbaArray *source,
    const VbaArrayAllocation *storage, VbaArrayBound *bounds
);

/* Ordinary plans select IID-bearing, VARTYPE or raw element-size storage.
   DLL marshalling retains its separate allocator and SDK metadata contract. */
int32_t vbvrt_array_allocate_ordinary(
    VbaArray **out, int32_t rank, const VbaArrayAllocation *allocation
);

/* Standard VARTYPE cells; also called directly for ParamArray storage. */
int32_t vbv_array_allocate_by_vartype(
    VbaArray **out, int32_t rank, const VbaArrayAllocation *allocation
);

/* Dispatch-interface pointer cells with a required IID, even for empty arrays. */
int32_t vbv_callback_allocate_object_array_with_iid(
    VbaArray **out, int32_t rank, const VbaArrayAllocation *allocation
);

/* Native records and inline fixed Strings, sized without SDK VARTYPE metadata. */
int32_t vbv_callback_allocate_array_by_element_size(
    VbaArray **out, int32_t rank, const VbaArrayAllocation *allocation
);

VBA_INTERNAL inline size_t vbvrt_array_count(VbaArray *a) {
    if(!a)return 0;
    size_t n=1;
    for(unsigned i=0;i<a->dimensions;i++) n*=a->bounds[i].count;
    return n;
}

inline uint64_t vbv_array_length(VbaArray *array) {
    return vbvrt_array_count(array);
}

inline int32_t vbv_array_is_fixed(VbaArray *const *slot) {
    const VbaArray *array = *slot;
    return array && (array->features & (A_FIXED | A_BORROWED_STORAGE));
}

/* SDK-owned array storage used in DLL marshalling. */
int32_t vbv_callback_allocate_marshalling_safearray(
    VbaArray **out, int32_t rank, const VbaArrayAllocation *allocation
);

_Static_assert(offsetof(VbaArray,data)==VBA_ABI_LAYOUT(16,12,12) && offsetof(VbaArray,bounds)==VBA_ABI_LAYOUT(24,16,16), "target SAFEARRAY offsets");

_Static_assert(sizeof(VbaArray)==VBA_ABI_LAYOUT(32,24,24) && sizeof(VbaArrayBound)==8, "SAFEARRAY size");

/* An owned array lock token with the captured cell address and a borrowed
   Variant view for dynamically typed indexing. The view never owns cell data. */
typedef struct {
    VbaArray *array;
    void *data;
    VbaVariant reference;
} VbaElement;

_Static_assert(sizeof(VbaElement)==VBA_ABI_LAYOUT(40,24,24), "element token layout");

/* Bind one reference into a fresh zeroed cell; flatten runtime Variant binding
   wrappers. Value arguments use vbv_variant_load directly. */
int32_t vbv_paramarray_bind(VbaVariant *out,const VbaVariant *source);

/* Attach the borrowed array IID to a successfully located object cell. */

/* Typed bounds read the descriptor directly; Variant bounds resolve its binding. */
int32_t vbv_array_bound(
    int32_t *out, const VbaArray *array, int32_t dimension, int32_t upper
);

int32_t vbv_array_bound_variant(
    int32_t *out, VbaVariant *slot, int32_t dimension, int32_t upper
);

/* Return the Variant cell itself, a typed ByRef view, or an invocation result.
   Raw inline String elements have no Variant alias and return NULL. */
VbaVariant *vbv_variant_element_address(VbaElement *element);

/* Borrow standard object-array views, including raw stdRefArray aliases.
   Spare Variant bytes are never interpreted as array type metadata. */
VBA_INTERNAL inline int vbvrt_object_array_borrow(
    VbaVariant *out,const VbaVariant *source
) {
    if(
        source->vt != (V_BYREF | V_ARRAY | V_DISPATCH) ||
        !source->value.pointer
    ) return 13;
    VbaArray *array = NULL;
    memcpy(&array, source->value.pointer, sizeof(array));
    if(
        array && (
            !(array->features & (A_DISPATCH | A_HAVEIID)) ||
            (array->features & A_UNKNOWN) ||
            array->element_size != sizeof(void*)
        )
    ) return 13;
    *out = (VbaVariant) {
        .vt = V_ARRAY | V_DISPATCH,
        .value.pointer=array
    };
    return 0;
}

/* Generated typed accesses emit these count operations directly: a 65535
   ceiling, no locking for fixed arrays, and no decrement below zero. */
VBA_INTERNAL inline int vbvrt_array_lock(VbaArray *a) {
    if (!a || (a->features & A_FIXED)) return 0;
    if (a->locks >= UINT16_MAX) return 10;
    a->locks++;
    return 0;
}
VBA_INTERNAL inline void vbvrt_array_unlock(VbaArray *a) {
    if (!a || (a->features & A_FIXED)) return;
    if (!a->locks) return;
    a->locks--;
}
VBA_INTERNAL inline uint32_t vbvrt_array_element_size(uint16_t tag) {
    switch(tag) {
    case V_UI1: return 1;
    case V_I2: case V_BOOL: return 2;
    case V_I4: case V_R4: return 4;
    case V_R8: case V_DATE: case V_CY: case V_I8: return 8;
    case V_BSTR: case V_DISPATCH: return sizeof(void*);
    case V_VARIANT: return sizeof(VbaVariant);
    default: return 0;
    }
}
/* Inline UTF-16 cells; length is in code units and does not imply A_FIXED. */
VBA_INTERNAL int vbvrt_fixed_string_array_create(
    VbaArray **out, uint32_t length, int rank, const VbaArrayBound *bounds
);
VBA_INTERNAL int vbvrt_array_create(VbaArray **out,uint16_t tag,int rank,const VbaArrayBound *bounds);
VBA_INTERNAL int vbvrt_byte_array_bstr(VbaVariant *out,VbaArray *source);
VBA_INTERNAL int vbvrt_byte_array_from_bstr(VbaArray **out,const uint16_t *text);
/* Resolve a Variant array binding to its descriptor slot, writable Variant
   header (if any), and fixed element-tag constraint (zero for real Variants). */
VBA_INTERNAL int vbvrt_array_locate_descriptor_slot_variant(
    VbaVariant *slot, VbaArray ***location, VbaVariant **variant, int *constraint
);
#endif
