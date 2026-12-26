#ifndef VBA_CALLBACKS_H
#define VBA_CALLBACKS_H
#include <stdint.h>
#include <stdatomic.h>

/* Generated code owns one zero-initialized, pointer-aligned atomic registration
   per callback entry. Binding publishes the entry for calls on any thread.
   No closure allocation or per-Declare lifetime. */
int32_t vbv_callback_bind(intptr_t *out,void *entry,_Atomic(uintptr_t) *owner);
typedef int32_t (*VbaCallbackCall)(void *error,void *out,void **arguments);
/* Called by the foreign callback entry via a private native ABI bridge. Unbound
   entries return 5. Errors cannot escape through
   the foreign ABI: the generated entry returns zero on any unhandled error.
   Successful and failing calls preserve outer Err, provenance, LastDllError
   and Windows GetLastError. Completed ByRef writes remain visible. */
int32_t vbv_callback_invoke(const _Atomic(uintptr_t) *owner,VbaCallbackCall call,void *out,void **arguments);
#endif
