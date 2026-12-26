#ifndef VBA_ERRORS_INTERNAL_H
#define VBA_ERRORS_INTERNAL_H

#include "internal.h"
#include <string.h>

/* Keep the invocation error payload in the caller's stack frame throughout
   callbacks. Restore ambient Err before popping that private frame. */
typedef struct {
    VbaErrState saved;
    int32_t error[4];
    void *previous;
} VbaErrorGuard;

static inline void vbvrt_error_enter(VbaErrorGuard *guard) {
    guard->saved = vbvrt_err_save();
    memset(guard->error, 0, sizeof(guard->error));
    guard->previous = vbv_invocation_error_push(guard->error);
}

static inline void vbvrt_error_leave(const VbaErrorGuard *guard) {
    vbvrt_err_restore(guard->saved);
    vbv_invocation_error_pop(guard->previous);
}

#endif
