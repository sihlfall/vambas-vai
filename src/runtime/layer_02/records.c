#include "records.h"
#include "internal.h"
#include "../layer_01/arrays_internal.h"
#include <string.h>

/* These leaves inspect current owners only. Field selection, inline bounds,
   and nested traversal come from generated code. */
void vbv_record_variant_dispose(void *cell) {
    VbaVariant *slot=cell,old=*slot;*slot=(VbaVariant){0};vbv_variant_clear(&old);
}
int32_t vbv_record_variant_check(const void *cell,int32_t inline_element) {
    const VbaVariant *value=cell;
    if(!inline_element && (value->vt&V_BYREF))return 13;
    return vbvrt_variant_replaceable(value);
}
/* Preserve keeps the owners of retained rows: they move to the new storage
   without a copy, a retirement or a lock check. Only the discarded rows are
   retired, in place and while the old array stays published. On an error the
   old array keeps its bounds and its partially retired tail. */
static int record_array_transfer(
    VbaArray *next, VbaArray *old, const VbaArrayOperations *operations
) {
    size_t before = vbvrt_array_count(old);
    size_t count = vbvrt_array_count(next);
    size_t kept = before < count ? before : count;
    /* A borrowed descriptor does not own its rows. */
    if (vbvrt_array_borrowed_storage(old)) return operations->copy(next, old, kept);
    if (before > kept) {
        VbaArray tail = {
            .dimensions = 1, .features = old->features,
            .element_size = old->element_size,
            .data = (unsigned char *)old->data + kept * old->element_size
        };
        old->locks++;
        int32_t error = operations->reset_data(&tail, before - kept);
        if (--old->locks) return 10;
        if (error) return error;
    }
    if (kept) {
        size_t bytes = kept * old->element_size;
        memcpy(next->data, old->data, bytes);
        memset(old->data, 0, bytes);
    }
    /* Every old cell is now zero, so releasing the storage retires nothing.
       The moved owners belong to next whatever the release reports. */
    (void)vbvrt_array_release_storage(old, operations->storage->prefix);
    return 0;
}
int32_t vbv_record_array_redim_prepared(
    VbaArray **slot, const VbaArrayOperations *operations, int32_t flags,
    int32_t rank, const VbaArrayAllocation *allocation, int32_t shape_error
) {
    VbaArray *old = *slot;
    if (old && (old->locks || (old->features & A_FIXED))) return 10;
    if (!(flags & 1)) {
        int error = vbv_array_destroy_compiled(
            old, operations, vbvrt_array_count(old)
        );
        if (error) return error;
        *slot = NULL;
        old = NULL;
    }
    if (shape_error) return shape_error;
    if (old) {
        if (old->dimensions != rank) return 9;
        for (int32_t i = 0; i < rank; i++) {
            VbaArrayBound bound = old->bounds[rank - i - 1];
            if (
                bound.lower != allocation->bounds[i].lower ||
                (i != rank - 1 && bound.count != allocation->bounds[i].count)
            ) return 9;
        }
    }
    VbaArray *next = NULL;
    int error = vbv_callback_allocate_array_by_element_size(
        &next, rank, allocation
    );
    if (error) return error;
    if (old) {
        error = record_array_transfer(next, old, operations);
        if (error) {
            vbv_array_destroy_compiled(next, operations, allocation->count);
            return error;
        }
    }
    if (flags & 2) next->features |= A_FIXED;
    *slot = next;
    return 0;
}
int32_t vbv_record_array_exit_compiled(
    VbaArray **slot, const VbaArrayOperations *operations,
    int32_t (*walk)(VbaArray *, size_t)
) {
    VbaArray *old = *slot;
    if (!old) return 0;
    if (vbvrt_array_borrowed_storage(old)) {
        if (!old->locks) *slot = NULL;
        return 0;
    }
    *slot = NULL;
    old->locks++;
    int32_t error = walk(old, vbvrt_array_count(old));
    if (--old->locks) return error;
    if (error) return error;
    return vbvrt_array_release_storage(old, operations->storage->prefix);
}
int32_t vbv_record_array_erase_compiled(
    VbaArray **slot, const VbaArrayOperations *operations
) {
    VbaArray *old = *slot;
    if (!old) return 0;
    size_t count = vbvrt_array_count(old);
    if (old->features & A_FIXED) {
        return operations->reset_fixed(old, operations, count);
    }
    int error = vbv_array_destroy_compiled(old, operations, count);
    if (error) return error;
    *slot = NULL;
    return 0;
}
