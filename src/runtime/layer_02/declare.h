#ifndef VBA_DECLARE_H
#define VBA_DECLARE_H
#include "marshal.h"
/* Private compiler ABI. One zero-initialized static site per Declare, shared by
   all its call sites. Resolution fields use the runtime's library lock; the
   process ANSI code page is cached independently. A generation mismatch
   invalidates pointers without touching retired entries. */
typedef struct {
 uint64_t generation;
 void *library,*function;
 _Atomic(uint32_t) codepage;
} VbaDeclareSite;
/* Caller-owned activation storage lives until finish, including across nested
   callbacks. A NULL site identifies the legacy heap-owned activation. */
typedef struct {
 void *library;
 VbaDeclareSite *site;
 uint32_t codepage;
 int32_t last_error;
} VbaDeclareCall;
/* The site must always be used with the same library and entry spelling.
   Capture the code page before argument conversion without resolving the DLL. */
int32_t vbv_declare_begin_cached(void **activation,VbaDeclareCall *storage,VbaDeclareSite *site);
/* Resolve after argument preparation, using the caller-owned cached activation.
   The function output remains untouched on failure. Finish on every path. */
int32_t vbv_declare_resolve(void *activation,void **function,const uint16_t *lib,const char *entry,uint64_t count);
uint32_t vbv_declare_codepage(void *activation);
/* Must be the first runtime call after the foreign call, before cleanup. */
void vbv_declare_capture_error(void *activation);
/* Clears the handle first; idempotent and preserves Err/private provenance and
   the completed call's LastDllError across DLL cleanup. */
void vbv_declare_finish(void **activation);
int32_t vbvrt_declare_last_error(void);
/* Detach the successful module/export cache after global/instance cleanup.
   Active activations hold internal entry references; retired entries release
   their OS module pin only after their final activation finishes. Reentrant
   clear cannot unload active code or republish an old resolution generation. */
void vbv_declare_clear(void);
#endif
