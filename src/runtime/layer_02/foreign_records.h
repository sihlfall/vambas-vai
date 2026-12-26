#ifndef VBA_FOREIGN_RECORDS_H
#define VBA_FOREIGN_RECORDS_H
#include "records.h"

/* Executable compiler-owned converter for Unicode SDK aggregate results.
   ANSI arguments use generated ordinary semantic procedures. Offsets and field
   operations are compiled into these functions, not interpreted at runtime.
   Generated adapters and their native metadata live for the linked program. */
typedef struct VbaAnsiRecordAdapter {
 const VbaRecordType *type;
 uint64_t size,alignment;
 uint32_t snapshot;
 int32_t (*check_value)(const void *record);
 int32_t (*export_value)(void *out,const void *source,uint32_t codepage);
 int32_t (*import_value)(void *out,const void *source,uint32_t codepage);
 void (*clear_value)(void *record);
 /* Required native snapshot/copyback/rollback operations. POD publication
    uses the native size directly; managed records also require publish. */
 const VbaRecordOwnership *ownership;
} VbaAnsiRecordAdapter;
_Static_assert(sizeof(VbaAnsiRecordAdapter)==VBA_ABI_LAYOUT(72,48,44),"compiled ANSI record adapter layout");
static inline int ansi_record_adapter_valid(const VbaAnsiRecordAdapter *adapter) {
    return adapter && adapter->type && adapter->type->size &&
        adapter->type->size <= SIZE_MAX && adapter->size && adapter->size <= SIZE_MAX &&
        adapter->alignment && adapter->check_value && adapter->export_value &&
        adapter->import_value && adapter->clear_value && adapter->ownership &&
        adapter->ownership->size == adapter->type->size && adapter->ownership->load &&
        adapter->ownership->check && adapter->ownership->clear &&
        (adapter->ownership->pod || adapter->ownership->publish);
}
/* Leaf operations selected by generated code; buffers are native/foreign
   storage cells. parameter is fixed width, array element tag, or inline flag. */
int32_t vbv_ansi_record_fixed(void*,const void*,uint32_t,int32_t,uint32_t);
int32_t vbv_ansi_record_variant(void*,const void*,uint32_t,int32_t,uint32_t);
int32_t vbv_ansi_record_object(void*,const void*,uint32_t,int32_t,uint32_t);
int32_t vbv_ansi_record_string_unicode(void*,const void*,uint32_t,int32_t,uint32_t);
int32_t vbv_ansi_record_array_unicode(void*,const void*,uint32_t,int32_t,uint32_t);
void vbv_ansi_record_string_clear(void*);
void vbv_ansi_record_array_clear(void*);
void vbv_ansi_record_variant_clear(void*);
void vbv_ansi_record_object_clear(void*);

#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
/* Fresh outputs remain untouched on failure. Foreign COM records retain their
   own IRecordInfo and representation; native boxed records cannot cross this
   boundary until type-library record import is supported. */
HRESULT vbvrt_com_record_value_export(VARIANT *out, const VbaVariant *source);
HRESULT com_record_value_import(VbaVariant *out, const VARIANT *source);
/* Consume an owned SDK value, detaching its header before provider reentry.
   Records use RecordDestroy and Release; other payloads use VariantClear. */
HRESULT vbvrt_com_variant_clear(VARIANT *value);
#endif
#endif
