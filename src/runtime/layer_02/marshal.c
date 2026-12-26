#ifdef _WIN32
#define COBJMACROS
#endif
#include "marshal.h"
#include "declare.h"
#include "errors_internal.h"
#include "marshal_internal.h"
#include <string.h>

#ifdef _WIN32
typedef struct {
    VbaErrorGuard invocation;
    int32_t dll_error;
    DWORD system_error;
} RecordGuard;

static void record_guard_enter(RecordGuard *guard) {
    guard->system_error = GetLastError();
    guard->dll_error = vbvrt_declare_last_error();
    vbvrt_error_enter(&guard->invocation);
}

static void record_guard_leave(const RecordGuard *guard) {
    vbvrt_error_leave(&guard->invocation);
    vbvrt_declare_error_restore(guard->dll_error);
    SetLastError(guard->system_error);
}
#endif

int32_t vbv_record_transform(
    void *out, VbaRecordBuffer *source, const VbaAnsiRecordAdapter *adapter
) {
#ifdef _WIN32
    if (
        !out || !source || !source->value || source->active ||
        out == source->value || !ansi_record_adapter_valid(adapter)
    ) return MARSHAL_INVALID_ARGUMENT;

    RecordGuard guard;
    record_guard_enter(&guard);
    source->active = 1;
    int32_t error = adapter->import_value(out, source->value, 0);
    if (error) {
        adapter->ownership->clear(out);
        memset(out, 0, (size_t)adapter->type->size);
    }
    source->active = 0;
    record_guard_leave(&guard);
    return marshal_status(error);
#else
    (void)out;
    (void)source;
    (void)adapter;
    return 453;
#endif
}

void vbv_record_buffer_clear(
    VbaRecordBuffer *buffer, const VbaAnsiRecordAdapter *adapter
) {
    if (!buffer || buffer->active) return;
    void *value = buffer->value;
    *buffer = (VbaRecordBuffer){0};
#ifdef _WIN32
    if (!value) return;
    RecordGuard guard;
    record_guard_enter(&guard);
    adapter->clear_value(value);
    record_guard_leave(&guard);
#else
    (void)value;
    (void)adapter;
#endif
}
