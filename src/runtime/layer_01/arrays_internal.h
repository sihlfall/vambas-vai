#ifndef VBA_LAYER_01_ARRAYS_INTERNAL_H
#define VBA_LAYER_01_ARRAYS_INTERNAL_H
#include "arrays.h"

static inline int vbvrt_array_borrowed_storage(const VbaArray *a) {
    return a && (a->features&A_BORROWED_STORAGE);
}

VBA_INTERNAL extern const uint8_t vba_internal_dispatch_iid[16];
VBA_INTERNAL int vbvrt_object_array_create(
    VbaArray **out, const uint8_t *iid, int rank, const VbaArrayBound *bounds
);
#endif
