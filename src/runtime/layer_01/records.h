#ifndef VBA_LAYER_01_RECORDS_H
#define VBA_LAYER_01_RECORDS_H
#include "arrays.h"
/* Ownership callbacks describe the native layout; only higher layers execute
   them. */

/* Layout and declaration metadata for native UDT storage and class payloads.
   Native UDTs use BSTR slots, inline UTF-16/fixed arrays, and pointer-sized
   dynamic array/object slots. This metadata is not Automation IRecordInfo. */
typedef struct VbaRecordType VbaRecordType;
typedef struct VbaRecordOwnership VbaRecordOwnership;
typedef struct {
    uint32_t kind, tag;
    uint64_t offset, size;
    const VbaRecordType *nested;
    uint32_t rank; /* String capacity, or array rank (0 for dynamic). */
    const int32_t *bounds;
} VbaRecordField;
struct VbaRecordType {
    uint64_t size;
    uint32_t count;
    uint32_t flags;
    const VbaRecordField *fields;
};
/* Compiler/host guarantee, transitive through nested records and inline arrays:
   only scalar and inline fixed String storage, with no managed owners. */
enum { VBA_RECORD_POD=1 };
/* Value 6 was the retired BSTR-backed fixed String field layout. */
enum { R_SCALAR, R_STRING, R_VARIANT, R_ARRAY, R_RECORD, R_OBJECT,
    R_BSTR = 7, R_INLINE_STRING, R_INLINE_ARRAY };
_Static_assert(sizeof(VbaRecordField)==VBA_ABI_LAYOUT(48,40,36) && offsetof(VbaRecordField,bounds)==VBA_ABI_LAYOUT(40,32,32),"record field metadata layout");
_Static_assert(sizeof(VbaRecordType)==VBA_ABI_LAYOUT(24,24,20) && offsetof(VbaRecordType,flags)==12 && offsetof(VbaRecordType,fields)==16,"record type metadata layout");
/* Native ownership callbacks supplied by the compiler or handwritten C.
   Strict check/clear protect destruction. Publish consumes prepared storage. */
struct VbaRecordOwnership {
    uint64_t size;
    uint32_t pod;
    int32_t (*load)(void *out,const void *source);
    void (*clear)(void *record);
    int32_t (*check)(const void *record);
    void (*publish)(void *destination,void *prepared);
};
_Static_assert(sizeof(VbaRecordOwnership)==VBA_ABI_LAYOUT(48,32,28),"compiled native ownership layout");

/* A project record an embedding host can find by its module-qualified name.
   Project records are never boxed in a Variant: VBA admits only type-library
   records there (declare-record-info audit, 2026-11-26). */
typedef struct {
    const uint16_t *name;
    uint32_t length;
    const VbaRecordType *type;
    const VbaRecordOwnership *ownership;
} VbaRecordExport;
_Static_assert(
    sizeof(VbaRecordExport) == VBA_ABI_LAYOUT(32,16,16) &&
    offsetof(VbaRecordExport, type) == VBA_ABI_LAYOUT(16,8,8),
    "record export layout"
);
const VbaRecordExport *vbv_record_find(
    const VbaRecordExport *records, uint64_t count,
    const uint16_t *name, uint32_t length
);
#endif
