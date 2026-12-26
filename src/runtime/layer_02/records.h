#ifndef VBA_RECORDS_H
#define VBA_RECORDS_H
#include "arrays.h"
#include "../layer_01/records.h"

/* Project records are never boxed: VBA admits only type-library records in a
   Variant (declare-record-info audit, 2026-11-26). A VT_RECORD value therefore
   always carries its provider's own IRecordInfo and representation, which
   exist only with Automation. */
static inline int vbvrt_record_variant_foreign(const VbaVariant *value) {
#ifdef _WIN32
    return value->vt == V_RECORD && value->value.record.record &&
        value->value.record.info;
#else
    (void)value;
    return 0;
#endif
}
/* Embedding hosts select a project record by its module-qualified name.
   The generated accessor exists in projects containing records. */
const VbaRecordExport *vba_project_record(const uint16_t *name, uint32_t length);
/* Leaves for a Variant field of a native record. */
void vbv_record_variant_dispose(void *cell);
int32_t vbv_record_variant_check(const void *cell,int32_t inline_element);
#endif
