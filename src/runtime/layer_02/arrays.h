#ifndef VBA_ARRAYS_H
#define VBA_ARRAYS_H
#include "variant.h"
#include "../layer_01/arrays.h"

/* Array cleanup vocabulary:
   reset clears element values, retaining the descriptor, buffer and bounds;
   destroy cleans up elements and releases the array allocation, leaving the
   caller's binding untouched;
   clear empties an owning slot or Variant and destroys its former owned array.

   retire releases old owned values in place, in field/element order, before
   their slots are reused. A later failure does not undo earlier releases.
   It need not reset plain bytes or free the containing allocation, so reset,
   destroy and clear can use retirement to release the values they contain.
   Each retirement function states when it empties slots and which locks or
   errors stop it. */

/* Destroy an array for Variant retirement. The caller checks the array's lock
   before calling. Ignore destruction errors; a lock acquired during cleanup
   can keep the allocation alive. On Windows, delegate to SafeArrayDestroy. */
void vbvrt_array_destroy_automation_retire_variant(VbaArray *array, uint16_t tag);

/* Keep the old array in *slot while retiring its elements.
   For a borrowed or already locked array, set *slot to NULL without visiting
   elements. A lock acquired during the walk keeps the allocation alive, but
   *slot is still set to NULL. An element or storage-release error is returned
   without clearing *slot. */
int32_t vbv_array_retire_field(VbaArray **slot,const struct VbaArrayOperations *operations,int32_t (*retire)(VbaArray*,size_t));

/* Fixed-array Erase: check the entry lock, then reset the elements in place.
   A lock taken during the walk is ignored. */
int32_t vbv_callback_fixed_array_reset(
    VbaArray *array, const VbaArrayOperations *operations, size_t count
);

/* Destroy an owned descriptor using a supplied count. A borrowed descriptor
   only checks its own lock; it never clears its payload. An element error
   stops the walk and leaves the descriptor allocated and owned by the caller. */
int32_t vbv_array_destroy_compiled(VbaArray *array,const VbaArrayOperations *operations,size_t count);

int32_t vbv_array_copy_compiled(VbaArray **out,VbaArray *source,const VbaArrayOperations *operations);

int32_t vbv_array_store_compiled(VbaArray **slot,VbaArray *source,const VbaArrayOperations *operations);

/* Transfer a private, independently owned array snapshot. Destroy the old
   array while its descriptor is still visible, then consume the source. */
int32_t vbv_array_move_compiled(VbaArray **slot,VbaArray **source,const VbaArrayOperations *operations);

/* Keep the old array in *slot while destroying it, then set *slot to NULL.
   A locked or fixed array stays in *slot and is reported through status.
   A destruction error is returned without clearing *slot. */
int32_t vbv_array_retire_compiled(int32_t *status,VbaArray **slot,const VbaArrayOperations *operations);

void vbv_array_clear_compiled(VbaArray **slot,const VbaArrayOperations *operations);

/* Keep the field's old pointer visible while destroying its owned array.
   Clear the field afterward even when locks or element errors prevent
   destruction. Borrowed storage is only detached, without visiting elements. */
void vbv_array_clear_field(VbaArray **slot, const VbaArrayOperations *operations);

int32_t vbv_array_box_compiled(VbaVariant *out,VbaArray *source,const VbaArrayOperations *operations);

/* Rank is in 1..60. Invalid bounds may pass a NULL allocation and shape_error
   9. Bounds expression/type checks precede these calls; live locks precede
   shape_error and Preserve checks, as measured with VB6 native under Wine.
   Non-Preserve calls discard old storage before reporting shape/allocation
   errors; Preserve retains it on failure. */
int32_t vbv_array_redim_prepared(VbaArray **slot,const VbaArrayOperations *operations,int32_t flags,int32_t rank,const VbaArrayAllocation *allocation,int32_t shape_error);

/* Record ReDim publishes only after retirement succeeds. Preserve moves the
   retained rows without copying or retiring them, and retires only the rows
   it discards; an error there keeps the old array and its bounds. */
int32_t vbv_record_array_redim_prepared(VbaArray **slot,const VbaArrayOperations *operations,int32_t flags,int32_t rank,const VbaArrayAllocation *allocation,int32_t shape_error);

/* Dynamic Erase destroys the descriptor and publishes NULL after the element
   walk succeeds. Fixed Erase retains its descriptor and resets cells in place. */
int32_t vbv_array_erase_compiled(VbaArray **slot,const VbaArrayOperations *operations);

/* Record Erase retires the rows while the old binding stays published. An
   element error keeps that binding and its partially cleared rows. */
int32_t vbv_record_array_erase_compiled(VbaArray **slot,const VbaArrayOperations *operations);

/* Scope cleanup of a record-array local: the operations' stopping data reset at
   normal exit, or a walk that never stops when unwinding. A locked descriptor
   does not prevent the walk; it keeps its storage for the lock holder, as
   does a walk that stops with an error. */
int32_t vbv_record_array_exit_compiled(VbaArray **slot,const VbaArrayOperations *operations,int32_t (*walk)(VbaArray*,size_t));

/* One fresh BSTR cell, with a compiler-checked width in 1..65535. */
int32_t vbv_object_array_unbox(VbaArray **out,const VbaVariant *source,const VbaObjectArrayType *type);


/* On failure the caller still owns next; out remains unchanged. All argument
   packing completes before old-owner lock checks and publication. */
int32_t vbv_paramarray_publish(VbaArray **out,VbaArray *next,const VbaArrayOperations *operations);

/* Automation ownership: explicit element tag; NULL object_iid selects Object.
   Copies publish out only on success. Destruction never clears borrowed data. */
int32_t array_copy_automation(VbaArray **out,VbaArray *source,uint16_t tag,const uint8_t *object_iid);

int32_t vbvrt_array_destroy_automation(VbaArray *array,uint16_t tag);

/* Release raw inline fixed String storage. Typed ownership and copying use
   compiled element operations; ordinary BSTR arrays use Automation cleanup. */
int32_t vbvrt_fixed_string_array_destroy(VbaArray *array);

/* Drop an Automation slot using its known tag. Borrowed buffers are released
   without clearing their payload. */
void array_clear_automation(VbaArray **slot,uint16_t tag);

/* Automation boxing publishes an independent copy only on success. Callers
   validate source tags/constraints and reject whole fixed String arrays even
   when NULL. NULL object_iid selects Object and a NULL source stays NULL. */
int32_t array_box_automation(VbaVariant *out,VbaArray *source,uint16_t tag,const uint8_t *object_iid);

/* Variant unboxing obtains the actual source type from its value. */
int32_t vbv_array_unbox(VbaArray **out, const VbaVariant *source, int32_t tag);

/* Variant binding only. requested_tag=0 retains its array subtype (Variant
   for Empty), including its object IID. object_iid applies to requested DISPATCH;
   NULL with that request selects ordinary Object. flags: 1 Preserve, 2 fixed initialization.
   Bounds are source-order pairs. Typed owners use compiled prepared APIs. */
int32_t vbv_array_redim_variant(VbaVariant *binding,int32_t requested_tag,
    const uint8_t *object_iid,int32_t flags,int32_t rank,const int32_t *bounds);

/* Owned or forwarded Variant binding. Dynamic Erase removes the descriptor,
   including its IID, while retaining the Variant's array tag and any wrapper. */
int32_t vbv_array_erase_variant(VbaVariant *binding);

void vbv_element_clear(VbaElement *element);
#endif
