#ifndef VBA_MARSHAL_H
#define VBA_MARSHAL_H
#include "objects.h"
#include "records.h"
#include "foreign_records.h"

/* Borrowed storage supplied by the caller. Active transformation prevents
   reentrant disposal of the source fields. Allocation and freeing belong to
   the caller, independently of whether these fields need transformation. */
typedef struct {
    void *value;
    uint32_t active;
} VbaRecordBuffer;
_Static_assert(sizeof(VbaRecordBuffer) == VBA_ABI_LAYOUT(16, 8, 8), "record buffer layout");
/* Transform into fresh zeroed output. On failure, release partial native
   field owners and zero the output. Neither operation allocates backing
   storage; field conversions can allocate their own String/array owners. */
int32_t vbv_record_transform(
    void *out, VbaRecordBuffer *source, const VbaAnsiRecordAdapter *adapter
);
/* Detach the binding before clearing foreign fields. An active transformation
   leaves it untouched. The caller retains and eventually frees the storage. */
void vbv_record_buffer_clear(
    VbaRecordBuffer *buffer, const VbaAnsiRecordAdapter *adapter
);
#endif
