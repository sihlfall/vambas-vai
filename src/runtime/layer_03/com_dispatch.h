#ifndef VBA_LAYER_03_COM_DISPATCH_H
#define VBA_LAYER_03_COM_DISPATCH_H
#include "../layer_02/external.h"
#include "../layer_02/marshal.h"
/* A foreign object is held as its own COM pointer, as VBA holds it: imports
   store its IDispatch, and RtlMoveMemory or a Declare may store any interface.
   vbvrt_object_native tells native objects apart by their shared vtable.
   As in VB, the runtime never enters or leaves COM: the host owns the
   thread's apartment, and creation on a thread outside COM fails. */
int32_t vbvrt_com_create_object(VbaObject **out,const VbaString *progid);
int32_t vbvrt_com_get_active_object(VbaObject **out,const VbaString *progid);
/* Canonical identity of a foreign pointer: its IUnknown on Windows. */
const void *object_foreign_identity(VbaObject *foreign);
/* Canonical identity used by Is and object keys: the native object itself,
   or the IUnknown of a foreign object. */
const void *vbvrt_object_identity(VbaObject *object);
int32_t com_reference_construct(VbaObject **out,const VbaObjectType *type);
int32_t com_reference_check(VbaObject *object,const VbaObjectType *type);
int32_t com_reference_select(VbaObject **out, VbaObject *object, const VbaObjectType *type);
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
/* Borrows source; returns one owned reference on success: the native object
   for one of our own, otherwise the source's IDispatch itself. Outputs must be
   fresh and remain untouched on failure. */
HRESULT vbv_com_dispatch_import(VbaObject **out,IUnknown *source);
/* Borrows/pins native storage; returns one owned IDispatch reference: a
   foreign object as itself. Nothing maps to NULL. Unsupported native classes
   fail. */
HRESULT vbv_com_dispatch_export(IDispatch **out,VbaObject *source);
/* VB6 TypeName lookup on a borrowed foreign object. Returns an owned String
   and leaves the fresh output untouched on failure. */
VBA_INTERNAL int32_t vbvrt_com_type_name(VbaString *out, VbaObject *object);
#else
/* Native PUBLIC/RECEIVE calls share the COM-compatible interface ABI. */
int32_t vbv_com_dispatch_import(VbaObject **out, void *source);
int32_t vbv_com_dispatch_export(void **out, VbaObject *source);
#endif

#include "com_marshal.h"
/* Program entry for compiled programs that create COM objects: enters a
   single-threaded apartment kept until the process ends, as VB6 does. */
void vbv_program_start(void);
#ifdef _WIN32
/* Shared checked SDK/native value conversion. Fresh outputs; borrows input. */
int32_t com_value_export(VARIANT *out,const VbaVariant *source);
#endif

#endif
