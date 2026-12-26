#include "arrays.h"
#include "../layer_01/arrays_internal.h"
#include "variant_opaque_new.h"
#include "internal.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif

static void managed_array_data_reset(VbaArray *a, uint16_t tag, size_t n);

/* release_storage: release an owned array's data allocation and descriptor.
   These helpers do not run a runtime element walk or update the owning binding.
   The caller arranges element cleanup; on Windows, SafeArrayDestroy also
   performs SDK-managed element cleanup. */

/* Share platform storage release and SDK error mapping between cleanup paths. */
int vbvrt_array_release_storage(VbaArray *a, size_t prefix) {
#ifdef _WIN32
    (void)prefix;
    if(a->features&(A_DISPATCH|A_HAVEIID))return FAILED(SafeArrayDestroy((SAFEARRAY*)a))?13:0;
    HRESULT hr=SafeArrayDestroy((SAFEARRAY*)a);
    return hr==DISP_E_ARRAYISLOCKED ? 10 : FAILED(hr) ? 13 : 0;
#else
    /* As SafeArrayDestroy does, keep storage a lock holder still uses. */
    if (a->locks) return 10;
    if(a->data)free(a->data);
    free((char*)a-prefix);
    return 0;
#endif
}
int vbvrt_array_release_automation_layout_storage(VbaArray *array) {
    size_t prefix = array->features & A_HAVEIID ? 16 : 8;
    return vbvrt_array_release_storage(array, prefix);
}

/* destroy: clean up element owners, then release the array's owned storage.
   The descriptor is passed by value; the caller must update its owning slot
   or Variant. Locks and element errors can prevent destruction. The Variant
   retirement path below discards errors instead of reporting them. */

/* An element error keeps the descriptor and its partially reset contents;
   the caller still owns it. */
int32_t vbv_array_destroy_compiled(
    VbaArray *a, const VbaArrayOperations *operations, size_t count
) {
    if (!a) return 0;
    if (vbvrt_array_borrowed_storage(a)) return a->locks ? 10 : 0;
    if (a->locks) return 10;
    /* Some owners keep this descriptor visible during element termination.
       Prevent reentrant ReDim/Erase/assignment from freeing it mid-walk. */
    a->locks++;
    int32_t error = operations->reset_data(a, count);
    if (--a->locks) return 10;
    if (error) return error;
    return vbvrt_array_release_storage(a, operations->storage->prefix);
}
int32_t vbvrt_fixed_string_array_destroy(VbaArray *array) {
    if (!array) return 0;
    if (array->locks) return 10;
    if (vbvrt_array_borrowed_storage(array)) return 0;
    return vbvrt_array_release_storage(array, 0);
}
/* retire: release old owned values in place, in field/element order, before
   their slots are reused. A later failure does not undo earlier releases.
   This need not reset plain bytes or free the containing allocation;
   reset, destroy and clear can use retirement to release their contents.
   Each retirement function specifies when it empties slots and which locks
   or errors stop it. */

/* Destroy an array for Variant retirement. The caller checks the array's lock
   before calling. Ignore destruction errors; a lock acquired during cleanup
   keeps the allocation alive. The element walk holds a lock, so callbacks
   cannot destroy the array a second time while it is still visible. On
   Windows, SafeArrayDestroy releases the remaining SDK-owned contents. */
void vbvrt_array_destroy_automation_retire_variant(VbaArray *a, uint16_t tag) {
    if(!a)return;
#ifdef _WIN32
    if (!vbvrt_array_borrowed_storage(a) && (tag == V_DISPATCH || tag == V_VARIANT)) {
        if (a->locks) return;
        a->locks++;
        managed_array_data_reset(a, tag, vbvrt_array_count(a));
        if (--a->locks) return; /* A late lock cannot become a language error here. */
    }
    (void)SafeArrayDestroy((SAFEARRAY*)a);
#else
    if(vbvrt_array_borrowed_storage(a) || a->locks)return;
    a->locks++;
    managed_array_data_reset(a, tag, vbvrt_array_count(a));
    if(--a->locks)return; /* A late lock cannot become a language error here. */
    (void)vbvrt_array_release_automation_layout_storage(a);
#endif
}
int32_t vbvrt_array_destroy_automation(VbaArray *a,uint16_t tag) {
    if(!a)return 0;
    if(vbvrt_array_borrowed_storage(a))return a->locks?10:0;
    if (a->locks) return 10;
    if ((a->features & A_RECORD) || !vbvrt_array_element_size(tag)) return 13;
#ifdef _WIN32
    /* The SDK owns ordinary scalar/BSTR cleanup. Native Variant extensions
       and object termination require the runtime's element operations. */
    if(tag==V_DISPATCH || tag==V_VARIANT)
#endif
    {
        a->locks++;
        managed_array_data_reset(a, tag, vbvrt_array_count(a));
        if (--a->locks) return 10;
    }
    return vbvrt_array_release_automation_layout_storage(a);
}

/* reset: clear element values while retaining the array's descriptor, buffer
   and bounds. reset_data walks the elements; reset_fixed applies the
   fixed-array Erase policy around it. */

/* Automation element contents are selected by the resolved Variant tag. Cells
   are released in place and in index order, each emptied after its release,
   so no cell keeps a released owner while later elements terminate. The
   final zeroing abandons values callbacks wrote into cells already visited. */
static void managed_array_data_reset(VbaArray *a, uint16_t tag, size_t n) {
    if (tag == V_BSTR) {
        void **p = a->data;
        for (size_t i = 0; i < n; i++) vbv_bstr_free(p[i]);
    } else if (tag == V_DISPATCH) {
        VbaObject **p = a->data;
        for (size_t i = 0; i < n; i++) vbv_object_release_cell(p + i);
    } else if (tag == V_VARIANT) {
        VbaVariant *p = a->data;
        for (size_t i = 0; i < n; i++) vbv_variant_clear_cell(&p[i]);
    }
    if (n) memset(a->data, 0, n * a->element_size);
}

/* Fixed-array Erase checks only the entry lock. Its storage is never freed,
   so a lock taken by a callback is ignored, as VBA does. */
int32_t vbv_callback_fixed_array_reset(
    VbaArray *array, const VbaArrayOperations *operations, size_t count
) {
    if (array->locks) return 10;
    return operations->reset_data(array, count);
}

/* clear: empty an owning slot or Variant and destroy its former owned array.
   Each helper's lock, error, and callback-visibility rules determine whether
   and when the binding is emptied. Borrowed data is kept. */

/* A binding keeps showing its old array while the elements are released, and
   is emptied afterwards. The walk holds a lock, so a callback cannot replace
   or destroy the visible array; a lock a callback keeps leaves the storage to
   its holder. */

/* The caller supplies the element type in tag.
   Unlike vbv_array_clear_field, keep locked arrays in *slot.
   For borrowed arrays, set only *slot to NULL; leave the array itself alone. */
void array_clear_automation(VbaArray **slot,uint16_t tag) {
    VbaArray *old=*slot;
    if (vbvrt_array_borrowed_storage(old)) {
        if (!old->locks) *slot = NULL;
        return;
    }
    if (
        !vbvrt_array_element_size(tag) ||
        (old && (old->locks || (old->features & A_RECORD)))
    ) return;
    (void)vbvrt_array_destroy_automation(old, tag);
    *slot = NULL;
}

void vbv_array_clear_compiled(VbaArray **slot,const VbaArrayOperations *operations) {
    VbaArray *old=*slot;
    if (vbvrt_array_borrowed_storage(old)) {
        if (!old->locks) *slot = NULL;
        return;
    }
    if (old && old->locks) return;
    /* Scope cleanup has no error channel yet. A walk stopped by an element
       error leaves the rest of the array unreachable. */
    (void)vbv_array_destroy_compiled(old, operations, vbvrt_array_count(old));
    *slot = NULL;
}

/* value contains the array pointer directly (V_ARRAY without V_BYREF). This
   is the owning binding's clear; vbv_variant_clear_cell empties an array
   element before destroying its array. */
void array_clear_variant(VbaVariant *value) {
    VbaArray * old = value->value.pointer;
    uint16_t tag = value->vt&~V_ARRAY;
    if (
        old && (
            old->locks || (old->features & A_RECORD) ||
            !vbvrt_array_element_size(tag)
        )
    ) return;
    (void)vbvrt_array_destroy_automation(old, tag);
    *value = (VbaVariant){0};
}

/* Keep the field's old pointer visible while destroying its owned array.
   Clear the field afterward even when locks or element errors prevent
   destruction. Borrowed storage is only detached, without visiting elements. */
void vbv_array_clear_field(VbaArray **slot, const VbaArrayOperations *operations) {
    VbaArray *old=*slot;
    if (!vbvrt_array_borrowed_storage(old)) {
        (void)vbv_array_destroy_compiled(old, operations, vbvrt_array_count(old));
    }
    *slot=NULL;
}

/* retire means release old owned values in field/element order before reusing their 
   slots. A later failure does not undo earlier releases. */

/* Keep the old array in *slot while retiring its elements.
   For a borrowed or already locked array, set *slot to NULL without visiting
   elements. A lock acquired during the walk keeps the allocation alive, but
   *slot is still set to NULL. An element or storage-release error is returned
   without clearing *slot. */
int32_t vbv_array_retire_field(VbaArray **slot,const VbaArrayOperations *operations,int32_t (*retire)(VbaArray*,size_t)) {
    VbaArray *old=*slot;
    if(!old)return 0;
    if (vbvrt_array_borrowed_storage(old) || old->locks) {
        *slot = NULL;
        return 0;
    }
    size_t count=vbvrt_array_count(old);
    old->locks++;
    int32_t error=retire(old,count);
    old->locks--;
    if(error)return error; /* Explicit record/element errors stop this walk. */
    if(!old->locks) {
        /* The element walk has already retired the owners. SDK storage release
           must not retire callback-installed values in earlier cells again. */
        if(count)memset(old->data,0,count*old->element_size);
        error = vbvrt_array_release_storage(old, operations->storage->prefix);
        if(error)return error;
    }
    *slot=NULL;return 0;
}

/* Keep the old array in *slot while destroying it, then set *slot to NULL.
   A locked or fixed array stays in *slot and is reported through status.
   A destruction error is returned without clearing *slot. */
int32_t vbv_array_retire_compiled(int32_t *status,VbaArray **slot,const VbaArrayOperations *operations) {
    *status=0;
    VbaArray *old=*slot;
    if (old && (old->locks || (old->features & A_FIXED))) {
        *status = 1;
        return 0;
    }
    int error=vbv_array_destroy_compiled(old,operations,vbvrt_array_count(old));
    if(error)return error;
    *slot=NULL;return 0;
}

/* Cleans up a temporary VbaElement used to access an indexed value.
   Does not clear the selected array cell.
   The temporary can hold either:
   * An array-cell address, protected by an array lock
   * A Variant result returned by an object’s default member
*/
void vbv_element_clear(VbaElement *element) {
    if (!element->array) {
        vbv_variant_clear(&element->reference);
    } else {
        vbvrt_array_unlock(element->array);
    }
    memset(element, 0, sizeof(*element));
}

int managed_array_data_copy(
    VbaArray *out, VbaArray *source, uint16_t tag, size_t count
) {
    if (tag == V_BSTR) {
        VbaString *src = source->data, *dst = out->data;
        for (size_t i = 0; i < count; i++) {
            int error = vbvrt_string_copy_construct(&dst[i], &src[i]);
            if (error) return error;
        }
        return 0;
    } else if(tag == V_DISPATCH) {
        VbaObject ** src = source->data, ** dst = out->data;
        for(size_t i = 0; i < count; i++) {
            VbaObject * o = src[i];
            vbv_object_retain(o);
            dst[i] = o;
        }
        return 0;
    } else if(tag == V_VARIANT) {
        VbaVariant * src = source->data, * dst = out->data;
        for(size_t i = 0;i < count; i++) {
            int error=vbv_record_variant_copy(&dst[i], &src[i]);
            if(error) return error;
        }
        return 0;
    } else if(count) {
        memcpy(out->data, source->data, count * source->element_size);
        return 0;
    } else {
        return 0;
    }
    /* unreachable */
}
/* Ordinary Automation ownership takes an explicit tag and object IID. Native
   records and fixed Strings stay in their declaration-driven ownership paths. */
int32_t array_copy_automation(
    VbaArray ** out, VbaArray * source, uint16_t tag, const uint8_t * iid
) {
    if(!source) { *out = NULL; return 0; }
    if(!vbvrt_array_element_size(tag)) return 13;
#ifdef _WIN32
    /* SDK copies preserve nested BYREF headers. Objects use native retain/release. */
    if(tag != V_DISPATCH) {
        VbaArray *copy = NULL;
        HRESULT hr = vbvrt_sdk_allocation_fails() ? 
            E_OUTOFMEMORY
        :
            SafeArrayCopy((SAFEARRAY*)source, (SAFEARRAY**)&copy);
        if(FAILED(hr)) return hr==E_OUTOFMEMORY ? 7 : 13;
        copy->features &= ~(A_FIXED | A_BORROWED_STORAGE);
        *out=copy;
        return 0;
    }
#endif
    VbaArrayBound bounds[source->dimensions ? source->dimensions : 1];
    for(unsigned i = 0; i < source->dimensions; i++) {
        bounds[i] = source->bounds[source->dimensions-i-1];
    }
    VbaArray * copy = NULL;
    int error = 0;
    if (tag == V_DISPATCH) {
        error = vbvrt_object_array_create(
            &copy,
            iid ? iid : vba_internal_dispatch_iid,
            source->dimensions,bounds
        );
        if(error) return error;
    } else {
        error = vbvrt_array_create(&copy, tag, source->dimensions, bounds);
        if(error) return error;
    }
    error = managed_array_data_copy(copy, source, tag, vbvrt_array_count(source));
    if(error) {
        vbvrt_array_destroy_automation(copy, tag);
#ifdef _WIN32
        if(tag == V_BSTR && error == 14) return 7;
#endif
        return error;
    }
    *out = copy;
    return 0;
}

/* Assignment through a typed ByRef array Variant retains its element tag and
   checks any existing descriptor IID. Erase can remove that nominal identity.
   Conversion may create an owner before destination checks. */
int array_prepare_variant_assignment(VbaVariant *out,VbaVariant *binding,const VbaVariant *source) {
    if((binding->vt&(V_BYREF|V_ARRAY))!=(V_BYREF|V_ARRAY) || !vbvrt_supported_tag(binding->vt) || !binding->value.pointer)return 13;
    uint16_t tag=binding->vt&~(V_BYREF|V_ARRAY);
    VbaArray **slot=binding->value.pointer;
    VbaVariant value={0};int error=vbvrt_borrow(&value,source);if(error)return error;
    VbaArray *copy=NULL;
    int converted=tag==V_UI1 && value.vt==V_BSTR;
    if(converted) {
        error=vbvrt_byte_array_from_bstr(&copy,value.value.pointer);if(error)return error;
    } else {
        if(value.vt!=(V_ARRAY|tag))return 13;
        if(tag==V_DISPATCH) {
            VbaVariant current={0};error=vbvrt_object_array_borrow(&current,binding);if(error)return error;
            VbaArray *old=current.value.pointer,*array=value.value.pointer;
            const uint8_t *required=old && (old->features&A_HAVEIID)?(const uint8_t*)old-16:vba_internal_dispatch_iid;
            const uint8_t *actual=array && (array->features&A_HAVEIID)?(const uint8_t*)array-16:vba_internal_dispatch_iid;
            if(array && (!(array->features&(A_DISPATCH|A_HAVEIID)) || (array->features&A_UNKNOWN) || array->element_size!=sizeof(void*)))return 13;
            if (old && memcmp(required, actual, 16)) return 13;
            /* Object unboxing, like String-to-Byte conversion, precedes the
               destination lock check. Its owned result is published once. */
            error=array_copy_automation(&copy,array,tag,actual);if(error)return error;
            converted=1;
        }
    }
    VbaArray *old=*slot;
    if (
        old && (
            old->locks || (old->features & (A_RECORD | A_FIXED)) ||
            !vbvrt_array_element_size(tag)
        )
    ) {
        if(converted)vbvrt_array_destroy_automation(copy,tag);
        return 10;
    }
    if(!converted) {
        error=array_copy_automation(&copy,value.value.pointer,tag,NULL);if(error)return error;
    }
    *out=(VbaVariant){.vt=V_ARRAY|tag,.value.pointer=copy};return 0;
}
/* The old array stays published while its elements are released; a lock a
   callback takes meanwhile fails the assignment with error 10 and keeps it. */
int array_store_variant(VbaVariant *binding,const VbaVariant *source) {
    VbaVariant prepared={0};
    int error=array_prepare_variant_assignment(&prepared,binding,source);if(error)return error;
    VbaArray **slot = binding->value.pointer;
    uint16_t tag = (uint16_t)(prepared.vt & ~V_ARRAY);
    error = vbvrt_array_destroy_automation(*slot, tag);
    if (error) {
        (void)vbvrt_array_destroy_automation(prepared.value.pointer, tag);
        return error;
    }
    *slot = prepared.value.pointer;
    return 0;
}
int32_t array_box_automation(VbaVariant *out,VbaArray *source,uint16_t tag,const uint8_t *iid) {
    if(!vbvrt_array_element_size(tag))return 13;
    VbaVariant value={0}; value.vt=V_ARRAY|(uint16_t)tag;
    int error=array_copy_automation((VbaArray**)&value.value.pointer,source,tag,iid);
    if(!error) {
        *out=value;
    }
    return error;
}
int object_array_check(const VbaVariant *source,const VbaObjectArrayType *type) {
    VbaVariant value={0};int e=vbvrt_borrow(&value,source);if(e)return e;
    const uint8_t *required=vbvrt_object_array_type_iid(type);
    if(value.vt!=(V_ARRAY|V_DISPATCH) || !required)return 13;
    VbaArray *array=value.value.pointer;
    if(array && (!(array->features&(A_DISPATCH|A_HAVEIID)) || (array->features&A_UNKNOWN) || array->element_size!=sizeof(void*)))return 13;
    const uint8_t *actual=array && !(array->features&A_RECORD) && (array->features&A_HAVEIID)?(const uint8_t*)array-16:vba_internal_dispatch_iid;
    return memcmp(actual,required,16)?13:0;
}
int32_t vbv_object_array_unbox(VbaArray **out,const VbaVariant *source,const VbaObjectArrayType *type) {
    int e=object_array_check(source,type);if(e)return e;
    VbaVariant value={0};e=vbvrt_borrow(&value,source);if(e)return e;
    VbaArray *array=value.value.pointer;
    const uint8_t *iid=array && (array->features&A_HAVEIID)?(const uint8_t*)array-16:NULL;
    return array_copy_automation(out,array,(uint16_t)(value.vt&~V_ARRAY),iid);
}
int32_t vbv_array_unbox(VbaArray **out,const VbaVariant *source,int32_t tag) {
    VbaVariant value;
    int error=vbvrt_borrow(&value,source);
    if(error) return error;
    if(tag==V_UI1 && value.vt==V_BSTR) return vbvrt_byte_array_from_bstr(out,value.value.pointer);
    if(value.vt!=(V_ARRAY|tag)) return 13;
    VbaArray *array=value.value.pointer;
    const uint8_t *iid=array && (array->features&A_HAVEIID)?(const uint8_t*)array-16:NULL;
    return array_copy_automation(out,array,(uint16_t)(value.vt&~V_ARRAY),iid);
}

/* Return a descriptor slot without copying it. A typed array exposed through a
   Variant retains its element type constraint; a real Variant may be retagged. */
/* Preserve may change only the last dimension's upper bound. This geometry
   check is independent of element ownership and allocation strategy. */
static int array_check_preserve_shape(
    const VbaArray *old, int32_t rank, const VbaArrayBound *shape
) {
    if (old->dimensions != rank) return 9;
    for (int32_t i = 0; i < rank; i++) {
        VbaArrayBound previous = old->bounds[rank - i - 1];
        if (
            previous.lower != shape[i].lower ||
            (i != rank - 1 && previous.count != shape[i].count)
        ) return 9;
    }
    return 0;
}
/* Stage an Automation owner. The Variant boundary supplies its resolved tag
   and IID and publishes the subtype only after this operation succeeds. */
static int array_redim_automation(
    VbaArray **out, VbaArray *old, uint16_t tag, int32_t flags, int32_t rank,
    const VbaArrayBound *shape, const uint8_t *iid
) {
    if ((flags & 1) && old) {
        int error = array_check_preserve_shape(old, rank, shape);
        if (error) return error;
    }
    VbaArray *next = NULL;
    int error;
    if (tag == V_DISPATCH) {
        error = vbvrt_object_array_create(&next, iid, rank, shape);
    } else {
        error = vbvrt_array_create(&next, tag, rank, shape);
    }
    if (error) return error;
    if ((flags & 1) && old) {
        size_t before = vbvrt_array_count(old);
        size_t count = vbvrt_array_count(next);
        size_t copied = before < count ? before : count;
        error = managed_array_data_copy(next, old, tag, copied);
        if (error) {
            vbvrt_array_destroy_automation(next, tag);
            return error;
        }
    }
    if (flags & 2) next->features |= A_FIXED;
    *out = next;
    return 0;
}
int32_t vbv_array_redim_variant(VbaVariant *binding,int32_t requested,const uint8_t *requested_iid,int32_t flags,int32_t rank,const int32_t *bounds) {
    VbaArray **location=NULL;VbaVariant *variant=NULL;int constraint=0;
    int error = vbvrt_array_locate_descriptor_slot_variant(
        binding, &location, &variant, &constraint
    );
    if (error) return error;
    if (variant && vbvrt_opaque_tag(variant->vt)) return vbvrt_opaque_error(variant->vt);
    VbaArray *old=*location;
    uint16_t old_tag=constraint?constraint:variant->vt&V_ARRAY?variant->vt&~V_ARRAY:0;
    int tag=requested?requested:old_tag?old_tag:V_VARIANT;
    if(tag<0 || tag>UINT16_MAX || !vbvrt_array_element_size((uint16_t)tag) || (constraint && constraint!=tag))return 13;
    if(requested_iid && requested!=V_DISPATCH)return 13;
    if((flags&1) && old && old_tag!=tag)return 13;
    uint8_t saved_iid[16];const uint8_t *iid=NULL;
    if(tag==V_DISPATCH) {
        const uint8_t *current=old && old_tag==V_DISPATCH && (old->features&A_HAVEIID)?(const uint8_t*)old-16:vba_internal_dispatch_iid;
        iid=requested?(requested_iid?requested_iid:vba_internal_dispatch_iid):current;
        if (
            old && (constraint == V_DISPATCH || (flags & 1)) &&
            memcmp(current, iid, 16)
        ) return 13;
        /* The IID may borrow the descriptor discarded below. */
        memcpy(saved_iid,iid,16);iid=saved_iid;
    }
    if (
        old && (
            old->locks || (old->features & (A_RECORD | A_FIXED)) ||
            !vbvrt_array_element_size(old_tag)
        )
    ) return 10;
    if(!(flags&1)) {
        /* The old array stays visible while its elements are released. A
           lock a callback takes keeps it, and ReDim fails with error 10. */
        VbaVariant shown = variant ? *variant : (VbaVariant){0};
        error = vbvrt_array_destroy_automation(old, old_tag);
        if (error) return error;
        int replaced = variant ?
            memcmp(variant, &shown, sizeof(shown)) != 0
        :
            *location != old;
        if (!replaced) {
            *location = NULL;
            if (variant) *variant = (VbaVariant){.vt = V_ARRAY | (uint16_t)tag};
        } else if (variant) {
            /* Termination replaced the real Variant. Resolve its current
               binding before interpreting or releasing a reentrant value. */
            error = vbvrt_array_locate_descriptor_slot_variant(
                variant, &location, &variant, &constraint
            );
            if (error) return error;
            if(constraint && constraint!=tag)return 13;
            old_tag=constraint?constraint:variant->vt&V_ARRAY?variant->vt&~V_ARRAY:0;
        }
        old=*location;
    }
    if(rank<1 || rank>60)return 9;
    VbaArrayBound shape[60];
    for(int i=0;i<rank;i++) {
        int64_t count=(int64_t)bounds[2*i+1]-bounds[2*i]+1;
        if(count<=0 || count>UINT32_MAX)return 9;
        shape[i]=(VbaArrayBound){(uint32_t)count,bounds[2*i]};
    }
    VbaArray *next=NULL;
    error = array_redim_automation(&next, old, (uint16_t)tag, flags, rank, shape, iid);
    if (error) return error;
    *location=next;
    if(variant)*variant=(VbaVariant){.vt=V_ARRAY|(uint16_t)tag,.value.pointer=next};
    vbvrt_array_destroy_automation(old,old_tag);return 0;
}
int32_t vbv_array_erase_variant(VbaVariant *binding) {
    VbaArray **location = NULL;
    VbaVariant *variant = NULL;
    int constraint = 0;
    int error = vbvrt_array_locate_descriptor_slot_variant(
        binding, &location, &variant, &constraint
    );
    if (error) return error;
    if (variant && !(variant->vt & V_ARRAY)) return 13;
    uint16_t tag = variant ? variant->vt & ~V_ARRAY : (uint16_t)constraint;
    if (variant && vbvrt_opaque_tag(variant->vt)) {
        error = vbvrt_opaque_replaceable(variant);
        if (error) return error;
        VbaArray *old = *location;
        *location = NULL;
        vbvrt_array_destroy_automation_retire_variant(old, tag);
        return 0;
    }
    VbaArray *a = *location;
    if (!a) return 0;
    /* The binding supplies the element tag, including views without VARTYPE
       metadata. Reject layouts that cannot hold that Automation element. */
    if (
        (a->features & (A_RECORD | A_UNKNOWN)) ||
        a->element_size != vbvrt_array_element_size(tag)
    ) return 13;
    if (tag == V_DISPATCH && !(a->features & (A_DISPATCH | A_HAVEIID))) return 13;
    size_t count = vbvrt_array_count(a);
    if (a->locks) return 10;
    if (!vbvrt_array_element_size(tag)) return 13;
    if (!variant && (a->features & A_FIXED)) {
        managed_array_data_reset(a, tag, count);
        return 0;
    }
    /* The old array stays published while its elements are released. A lock
       a callback takes keeps the binding and the emptied storage, and Erase
       reports error 10. Erase retains the Variant subtype and any forwarding
       wrapper. */
    if (!vbvrt_array_borrowed_storage(a)) {
        error = vbvrt_array_destroy_automation(a, tag);
        if (error) return error;
    }
    *location = NULL;
    return 0;
}
/* Keep allocation/copy failure ahead of old-owner lock checks. Publication
   consumes the prepared owner only after the previous ParamArray is released. */
int32_t vbv_paramarray_publish(VbaArray **out,VbaArray *next,const VbaArrayOperations *operations) {
    VbaArray *old=*out;
    int error=vbv_array_destroy_compiled(old,operations,vbvrt_array_count(old));if(error)return error;
    *out=next;return 0;
}
/* Generated code supplies element operations separately from Automation data.
   No descriptor or Variant stores a compiler-private callback pointer. */
int32_t vbv_array_copy_compiled(
    VbaArray **out, VbaArray *source, const VbaArrayOperations *operations
) {
    if (!source) {
        *out = NULL;
        return 0;
    }
    unsigned rank = source->dimensions;
    VbaArrayBound bounds[rank ? rank : 1];
    VbaArrayAllocation plan;
    int error = vbv_array_prepare_like(&plan, source, operations->storage, bounds);
    if (error) return error;
    VbaArray *next = NULL;
    error = vbvrt_array_allocate_ordinary(&next, (int32_t)rank, &plan);
    if (error) return error;
    error = operations->copy(next, source, plan.count);
    if (error) {
        vbv_array_destroy_compiled(next, operations, plan.count);
        return error == 14 ? operations->copy_error : error;
    }
    *out = next;
    return 0;
}
static int array_replace_compiled(VbaArray **slot,VbaArray *next,const VbaArrayOperations *operations) {
    VbaArray *old=*slot;
    if(old && (old->features&A_FIXED))return 10;
    int error=vbv_array_destroy_compiled(old,operations,vbvrt_array_count(old));if(error)return error;
    *slot=next;return 0;
}
int32_t vbv_array_store_compiled(VbaArray **slot,VbaArray *source,const VbaArrayOperations *operations) {
    VbaArray *next = NULL;
    VbaArray *old = *slot;
    if (old && (old->locks || (old->features & A_FIXED))) return 10;
    int error=vbv_array_copy_compiled(&next,source,operations);if(error)return error;
    error=array_replace_compiled(slot,next,operations);
    if(error)vbv_array_destroy_compiled(next,operations,vbvrt_array_count(next));
    return error;
}
int32_t vbv_array_move_compiled(VbaArray **slot,VbaArray **source,const VbaArrayOperations *operations) {
    int error=array_replace_compiled(slot,*source,operations);
    if(!error)*source=NULL;
    return error;
}
int32_t vbv_array_box_compiled(
    VbaVariant *out, VbaArray *source, const VbaArrayOperations *operations
) {
    if (!operations->box_tag) return 13;
    VbaVariant value = {.vt = V_ARRAY | (uint16_t)operations->box_tag};
    if (source) {
        int error = vbv_array_copy_compiled(
            (VbaArray **)&value.value.pointer, source, operations
        );
        if (error) return error;
    } else if (operations->storage->features & A_HAVEIID) {
        const VbaArrayBound bound = {0};
        int error = vbvrt_object_array_create(
            (VbaArray **)&value.value.pointer, operations->storage->iid, 1, &bound
        );
        if (error) return error;
    }
    *out = value;
    return 0;
}
int32_t vbv_array_erase_compiled(
    VbaArray **slot, const VbaArrayOperations *operations
) {
    VbaArray *old = *slot;
    if (!old) return 0;
    size_t count = vbvrt_array_count(old);
    /* Fixed element aliases do not lock the descriptor. */
    if (old->features & A_FIXED) {
        return operations->reset_fixed(old, operations, count);
    }
    if (old->locks) return 10;
    /* Publish only after the walk. An element error or a lock a callback
       takes keeps the old binding and its partially reset contents. */
    int error = vbv_array_destroy_compiled(old, operations, count);
    if (error) return error;
    *slot = NULL;
    return 0;
}

int32_t vbv_array_redim_prepared(
    VbaArray **slot, const VbaArrayOperations *operations, int32_t flags,
    int32_t rank, const VbaArrayAllocation *allocation, int32_t shape_error
) {
    VbaArray *old = *slot;
    if (old && (old->locks || (old->features & A_FIXED))) return 10;
    if (!(flags & 1)) {
        /* As for Erase, the old array stays published during its walk. */
        int error = vbv_array_destroy_compiled(old, operations, vbvrt_array_count(old));
        if (error) return error;
        *slot = NULL;
    }
    if (shape_error) return shape_error;
    old = *slot;
    if ((flags & 1) && old) {
        int error = array_check_preserve_shape(old, rank, allocation->bounds);
        if (error) return error;
    }
    VbaArray *next = NULL;
    int error = vbvrt_array_allocate_ordinary(&next, rank, allocation);
    if (error) return error;
    size_t count = allocation->count;
    if ((flags & 1) && old) {
        size_t before = vbvrt_array_count(old);
        size_t copied = before < count ? before : count;
        error = operations->copy(next, old, copied);
    }
    if (error) {
        vbv_array_destroy_compiled(next, operations, count);
        return error;
    }
    if (flags & 2) next->features |= A_FIXED;
    *slot = next;
    vbv_array_destroy_compiled(old, operations, vbvrt_array_count(old));
    return 0;
}
