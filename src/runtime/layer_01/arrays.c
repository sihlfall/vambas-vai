#include "arrays.h"
#include "arrays_internal.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif

extern inline int vbvrt_object_array_borrow(VbaVariant *out,const VbaVariant *source);

extern inline int vbvrt_array_lock(VbaArray *a);
extern inline void vbvrt_array_unlock(VbaArray *a);
const uint8_t vba_internal_dispatch_iid[16]={0,4,2,0,0,0,0,0,0xc0,0,0,0,0,0,0,0x46};
/* Runtime constructor from an interface IID and source-order bounds. Validate
   allocation sizes, then prepare the IID-bearing object allocation plan. */
int vbvrt_object_array_create(
    VbaArray **out, const uint8_t *iid, int rank, const VbaArrayBound *bounds
) {
    if (!iid || rank < 1 || rank > UINT16_MAX) return 13;
    size_t count = 1;
    for (int i = 0; i < rank; i++) {
        if (bounds[i].count && count > SIZE_MAX / bounds[i].count) return 7;
        count *= bounds[i].count;
    }
    if (count > SIZE_MAX / sizeof(void *)) return 7;

    VbaArrayBound descriptor_bounds[rank];
    for (int i = 0; i < rank; i++) descriptor_bounds[rank - i - 1] = bounds[i];
    size_t bounds_bytes = (size_t)rank * sizeof(VbaArrayBound);
    const VbaArrayAllocation allocation = {
        .bounds = bounds,
        .descriptor_bounds = descriptor_bounds,
        .iid = iid,
        .count = count,
        .bytes = count * sizeof(void *),
        .header_bytes = 16 + offsetof(VbaArray, bounds) + bounds_bytes,
        .bounds_bytes = bounds_bytes,
        .element_size = sizeof(void *),
        .element_tag = V_DISPATCH,
        .features = A_DISPATCH | A_HAVEIID,
        .prefix = 16
    };
    return vbv_callback_allocate_object_array_with_iid(out, rank, &allocation);
}
/* Create a fresh, zero-element descriptor carrying the declared object IID.
   Generated LLVM checks for a valid, unallocated slot before calling. */
int32_t vbv_create_empty_object_array(
    VbaArray **out, const VbaObjectArrayType *type
) {
    const uint8_t *required = vbvrt_object_array_type_iid(type);
    if (!required) return 13;
    const VbaArrayBound empty = {0};
    const VbaArrayAllocation allocation = {
        .bounds = &empty,
        .descriptor_bounds = &empty,
        .iid = required,
        .count = 0,
        .bytes = 0,
        .header_bytes = 16 + offsetof(VbaArray, bounds) + sizeof(empty),
        .bounds_bytes = sizeof(empty),
        .element_size = sizeof(void *),
        .element_tag = V_DISPATCH,
        .features = A_DISPATCH | A_HAVEIID,
        .prefix = 16
    };
    return vbv_callback_allocate_object_array_with_iid(out, 1, &allocation);
}

extern inline uint32_t vbvrt_array_element_size(uint16_t tag);
extern inline size_t vbvrt_array_count(VbaArray *a);

/* Runtime constructor for inline fixed-length String cells. The length is
   measured in UTF-16 code units; it determines cell width, not array resizing.
   Prepare a checked plan with no metadata prefix or ownership feature flags. */
int vbvrt_fixed_string_array_create(
    VbaArray **out, uint32_t length, int rank, const VbaArrayBound *bounds
) {
    if (!length || length > 65535 || rank < 1 || rank > UINT16_MAX) return 13;
    uint32_t size = length * 2;
    size_t count = 1;
    for (int i = 0; i < rank; i++) {
        if (bounds[i].count && count > SIZE_MAX / bounds[i].count) return 7;
        count *= bounds[i].count;
    }
    if (count > SIZE_MAX / size) return 7;

    VbaArrayBound descriptor_bounds[rank];
    for (int i = 0; i < rank; i++) descriptor_bounds[rank - i - 1] = bounds[i];
    size_t bounds_bytes = (size_t)rank * sizeof(VbaArrayBound);
    const VbaArrayAllocation allocation = {
        .bounds = bounds,
        .descriptor_bounds = descriptor_bounds,
        .count = count,
        .bytes = count * size,
        .header_bytes = offsetof(VbaArray, bounds) + bounds_bytes,
        .bounds_bytes = bounds_bytes,
        .element_size = size,
        .element_tag = V_BSTR,
        .features = 0,
        .prefix = 0
    };
    return vbv_callback_allocate_array_by_element_size(out, rank, &allocation);
}
/* Runtime constructor from an element VARTYPE and source-order bounds.
   Validate rank and allocation sizes, then prepare a plan for the standard
   VARTYPE allocator. Object arrays use the generic IDispatch IID instead.
   Descriptor bounds are reversed; the first source subscript varies fastest. */
int vbvrt_array_create(
    VbaArray **out, uint16_t tag, int rank, const VbaArrayBound *bounds
) {
    if (tag == V_DISPATCH) {
        return vbvrt_object_array_create(out, vba_internal_dispatch_iid, rank, bounds);
    }
    uint32_t size = vbvrt_array_element_size(tag);
    if (!size || rank < 1 || rank > UINT16_MAX) return 13;
    size_t count = 1;
    for (int i = 0; i < rank; i++) {
        if (bounds[i].count && count > SIZE_MAX / bounds[i].count) return 7;
        count *= bounds[i].count;
    }
    if (count > SIZE_MAX / size) return 7;

    uint16_t features = A_VARTYPE;
    if (tag == V_BSTR) {
        features |= A_BSTR;
    } else if (tag == V_VARIANT) {
        features |= A_VARIANT;
    }
    size_t bounds_bytes = (size_t)rank * sizeof(VbaArrayBound);
    VbaArrayAllocation allocation = {
        .bounds = bounds,
        .count = count,
        .bytes = count * size,
        .header_bytes = 8 + offsetof(VbaArray, bounds) + bounds_bytes,
        .bounds_bytes = bounds_bytes,
        .element_size = size,
        .element_tag = tag,
        .features = features,
        .prefix = 8
    };
#ifndef _WIN32
    /* Only the malloc backend consumes descriptor-order bounds. OleAut32
       constructs its descriptor directly from the source-order bounds. */
    VbaArrayBound descriptor_bounds[rank];
    for (int i = 0; i < rank; i++) descriptor_bounds[rank - i - 1] = bounds[i];
    allocation.descriptor_bounds = descriptor_bounds;
#endif
    return vbv_array_allocate_by_vartype(out, rank, &allocation);
}
#ifndef _WIN32
/* Allocate zeroed descriptor/prefix and cell storage with malloc. The calling
   strategy supplies any VARTYPE or IID bytes in the reserved prefix. */
static int array_allocate_storage_with_malloc(
    VbaArray **out, int rank, const VbaArrayAllocation *p
) {
    unsigned char *storage = malloc(p->header_bytes);
    if (!storage) return 7;
    memset(storage, 0, p->header_bytes);
    VbaArray *a = (VbaArray *)(storage + p->prefix);
    a->dimensions = (uint16_t)rank;
    a->features = p->features;
    a->element_size = p->element_size;
    memcpy(a->bounds, p->descriptor_bounds, p->bounds_bytes);
    if (p->count) {
        a->data = malloc(p->bytes);
        if (!a->data) {
            free(storage);
            return 7;
        }
        memset(a->data, 0, p->bytes);
    }
    *out = a;
    return 0;
}
#endif

int32_t vbv_array_prepare_like(
    VbaArrayAllocation *out, const VbaArray *source,
    const VbaArrayAllocation *storage, VbaArrayBound *bounds
) {
    unsigned rank = source->dimensions;
    VbaArrayAllocation plan = *storage;
    size_t count = 1;
    for (unsigned i = 0; i < rank; i++) {
        bounds[i] = source->bounds[rank - i - 1];
        size_t n = source->bounds[i].count;
        if (n && count > SIZE_MAX / n) return 7;
        count *= n;
    }
    plan.bounds = bounds;
    plan.descriptor_bounds = source->bounds;
    plan.bounds_bytes = (size_t)rank * sizeof(VbaArrayBound);
    plan.header_bytes += plan.bounds_bytes;
    plan.count = count;
    if (count > SIZE_MAX / plan.element_size) return 7;
    plan.bytes = count * plan.element_size;
    *out = plan;
    return 0;
}

int32_t vbvrt_array_allocate_ordinary(
    VbaArray **out, int32_t rank, const VbaArrayAllocation *allocation
) {
    if (allocation->features & A_HAVEIID) {
        return vbv_callback_allocate_object_array_with_iid(out, rank, allocation);
    }
    if (allocation->features & A_VARTYPE) {
        return vbv_array_allocate_by_vartype(out, rank, allocation);
    }
    return vbv_callback_allocate_array_by_element_size(out, rank, allocation);
}

/* Allocate standard VARTYPE cells, including BSTR and Variant. Also called
   directly by generated ParamArray construction. */
int32_t vbv_array_allocate_by_vartype(
    VbaArray **out, int32_t rank, const VbaArrayAllocation *p
) {
    if (p->error) return p->error;
    VbaArray *a = NULL;
#ifdef _WIN32
    if (vbvrt_sdk_allocation_fails()) return 7;
    a = (VbaArray *)SafeArrayCreate(
        p->element_tag, (UINT)rank, (SAFEARRAYBOUND *)p->bounds
    );
    if (!a) return 7;
#else
    int error = array_allocate_storage_with_malloc(&a, rank, p);
    if (error) return error;
    uint32_t tag = p->element_tag;
    memcpy((unsigned char *)a - 4, &tag, 4);
#endif
    *out = a;
    return 0;
}

/* Allocate dispatch-interface pointer cells and retain the required IID in
   descriptor metadata, including when no element storage is needed. */
int32_t vbv_callback_allocate_object_array_with_iid(
    VbaArray **out, int32_t rank, const VbaArrayAllocation *p
) {
    if (p->error) return p->error;
    VbaArray *a = NULL;
#ifdef _WIN32
    if (!p->count) {
        SAFEARRAY *descriptor = NULL;
        HRESULT hr = SafeArrayAllocDescriptorEx(VT_DISPATCH, (UINT)rank, &descriptor);
        if (FAILED(hr)) return 7;
        hr = SafeArraySetIID(descriptor, (const GUID *)p->iid);
        if (FAILED(hr)) {
            SafeArrayDestroyDescriptor(descriptor);
            return 13;
        }
        a = (VbaArray *)descriptor;
        a->features = p->features;
        a->element_size = p->element_size;
        memcpy(a->bounds, p->descriptor_bounds, p->bounds_bytes);
    } else {
        if (vbvrt_sdk_allocation_fails()) return 7;
        a = (VbaArray *)SafeArrayCreateEx(
            VT_DISPATCH, (UINT)rank, (SAFEARRAYBOUND *)p->bounds, (void *)p->iid
        );
        if (!a) return 7;
    }
#else
    int error = array_allocate_storage_with_malloc(&a, rank, p);
    if (error) return error;
    memcpy((unsigned char *)a - 16, p->iid, 16);
#endif
    *out = a;
    return 0;
}

/* Allocate cells by their declared byte width without SDK VARTYPE metadata.
   Native records and inline fixed Strings use separate element lifecycles. */
int32_t vbv_callback_allocate_array_by_element_size(
    VbaArray **out, int32_t rank, const VbaArrayAllocation *p
) {
    if (p->error) return p->error;
#ifdef _WIN32
    SAFEARRAY *descriptor = NULL;
    HRESULT hr = SafeArrayAllocDescriptor((UINT)rank, &descriptor);
    if (FAILED(hr)) return 7;
    VbaArray *a = (VbaArray *)descriptor;
    a->features = p->features;
    a->element_size = p->element_size;
    memcpy(a->bounds, p->descriptor_bounds, p->bounds_bytes);
    if (p->count) {
        hr = SafeArrayAllocData(descriptor);
        if (FAILED(hr)) {
            SafeArrayDestroyDescriptor(descriptor);
            return 7;
        }
        memset(a->data, 0, p->bytes);
    }
    *out = a;
    return 0;
#else
    return array_allocate_storage_with_malloc(out, rank, p);
#endif
}

/* Allocate SDK-owned array storage for DLL marshalling. The plan's SDK
   VARTYPE is independent of its cell width and ownership flags, as required
   by temporary arrays used for ANSI String-array conversion. */
int32_t vbv_callback_allocate_marshalling_safearray(
    VbaArray **out, int32_t rank, const VbaArrayAllocation *p
) {
    if (p->error) return p->error;
    if (!rank) return 5;
#ifdef _WIN32
    SAFEARRAY *array = NULL;
    HRESULT hr = SafeArrayAllocDescriptorEx(p->element_tag, (UINT)rank, &array);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
    array->fFeatures = p->features;
    array->cbElements = p->element_size;
    memcpy(array->rgsabound, p->descriptor_bounds, p->bounds_bytes);
    hr = SafeArrayAllocData(array);
    if (FAILED(hr)) {
        (void)SafeArrayDestroyDescriptor(array);
        return hr == E_OUTOFMEMORY ? 7 : 13;
    }
    *out = (VbaArray *)array;
    return 0;
#else
    (void)out;
    return 453;
#endif
}

/* Assignment uses UTF-16LE bytes without a length prefix or terminator.
   Source bounds/rank do not change the contiguous order of the byte payload.
   A final incomplete UTF-16 code unit is discarded (MS-VBAL 5.5.1.2.6). */
int vbvrt_byte_array_bstr(VbaVariant *out,VbaArray *source) {
    size_t count=source ? vbvrt_array_count(source)/2 : 0;
    if(count>INT32_MAX) return 14;
    uint16_t *text=vbvrt_bstr_alloc(NULL,(uint32_t)count);
    if(!text) return 14;
    const unsigned char *bytes=source ? source->data : NULL;
    for(size_t i=0;i<count;i++) text[i]=(uint16_t)(bytes[2*i]|((uint16_t)bytes[2*i+1]<<8));
    *out=(VbaVariant){.vt=V_BSTR,.value.pointer=text};
    return 0;
}

int vbvrt_byte_array_from_bstr(VbaArray **out,const uint16_t *text) {
    uint32_t length=vbvrt_bstr_bytes(text);
    if(length>INT32_MAX) return 6;
    VbaArrayBound bound={.count=length,.lower=0};
    VbaArray *array=NULL;
    int error=vbvrt_array_create(&array,V_UI1,1,&bound);
    if(error) return error;
    if(length)memcpy(array->data,text,length);
    *out=array;
    return 0;
}

int vbvrt_array_locate_descriptor_slot_variant(
    VbaVariant *slot, VbaArray ***location, VbaVariant **variant, int *constraint
) {
    *variant = NULL;
    *constraint = 0;
    VbaVariant *v = slot;
    if (v->vt == (V_BYREF | V_VARIANT)) {
        v = v->value.pointer;
        if (!v || v->vt == (V_BYREF | V_VARIANT)) return 13;
    }
    if (v->vt & V_ARRAY) {
        if (!vbvrt_supported_tag(v->vt) && !vbvrt_opaque_tag(v->vt)) return 13;
        if (v->vt & V_BYREF) {
            if (!v->value.pointer) return 13;
            *location = v->value.pointer;
            *constraint = v->vt & ~(V_ARRAY | V_BYREF);
            if (v->vt == (V_BYREF | V_ARRAY | V_DISPATCH)) {
                VbaVariant native = {0};
                int error = vbvrt_object_array_borrow(&native, v);
                if (error) return error;
            }
        } else {
            *location = (VbaArray **)&v->value.pointer;
            *variant = v;
        }
        return 0;
    }
    if (v->vt != V_EMPTY) return 13;
    *location = (VbaArray **)&v->value.pointer;
    *variant = v;
    return 0;
}

int32_t vbv_array_bound(
    int32_t *out, const VbaArray *array, int32_t dimension, int32_t upper
) {
    if (!array || dimension < 1 || dimension > array->dimensions) return 9;
    VbaArrayBound bound = array->bounds[array->dimensions - dimension];
    int64_t value = (int64_t)bound.lower + (upper ? (int64_t)bound.count - 1 : 0);
    if (value < INT32_MIN || value > INT32_MAX) return 6;
    *out = (int32_t)value;
    return 0;
}

int32_t vbv_array_bound_variant(
    int32_t *out, VbaVariant *slot, int32_t dimension, int32_t upper
) {
    VbaArray **location = NULL;
    VbaVariant *variant = NULL;
    int constraint = 0;
    int error = vbvrt_array_locate_descriptor_slot_variant(
        slot, &location, &variant, &constraint
    );
    if (error) return error;
    return vbv_array_bound(out, *location, dimension, upper);
}

extern inline const uint8_t *vbvrt_object_array_type_iid(
    const VbaObjectArrayType *type
);

VbaVariant *vbv_variant_element_address(VbaElement *element) {
    /* Indexing captured the element tag in the typed reference, including for
       borrowed views whose descriptors carry no element type metadata. */
    if (element->array && !element->reference.vt) return NULL;
    if (element->array && element->reference.vt == (V_BYREF | V_VARIANT)) {
        return element->data;
    }
    return &element->reference;
}

/* References emitted by the compiler already have at most one wrapper.
   Forwarded bindings and foreign callers still require content inspection;
   reject malformed cycles without leaving a partially written destination. */
int32_t vbv_paramarray_bind(VbaVariant *out,const VbaVariant *value) {
    int depth=0;
    while(value && value->vt==(V_BYREF|V_VARIANT) && depth++<64)value=value->value.pointer;
    if (
        !value || value->vt == (V_BYREF | V_VARIANT) ||
        (!vbvrt_supported_tag(value->vt) && !vbvrt_opaque_tag(value->vt))
    ) return 13;
    if(value->vt&V_BYREF)*out=*value;
    else *out=(VbaVariant){.vt=V_BYREF|V_VARIANT,.value.pointer=(void*)value};
    return 0;
}

extern inline uint64_t vbv_array_length(VbaArray *array);
extern inline int32_t vbv_array_is_fixed(VbaArray *const *slot);
