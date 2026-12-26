#include "records.h"

/* Used by the generated vba_project_record accessor: an embedding host looks
   up a source UDT by its module-qualified name, such as "Main.Row".

   Not good enough yet:
   - Only ASCII letters compare case-insensitively. VBA identifiers can also
     contain other letters, which this comparison treats as case-sensitive.
     vbv_class_find has the same limitation.
   - The compiler emits vba_project_record only for projects that contain
     records, and vba_project_class_type only for projects that contain
     classes. Both accessors should exist in every project and return NULL when
     no type matches, so a host can link against any project. */
const VbaRecordExport *vbv_record_find(
    const VbaRecordExport *records, uint64_t count,
    const uint16_t *name, uint32_t length
) {
    if (!name && length) return NULL;
    for (uint64_t i = 0; i < count; i++) {
        const VbaRecordExport *record = records + i;
        if (record->length != length) continue;
        uint32_t j = 0;
        for (; j < length; j++) {
            uint16_t a = record->name[j];
            uint16_t b = name[j];
            if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
            if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
            if (a != b) break;
        }
        if (j == length) return record;
    }
    return NULL;
}
