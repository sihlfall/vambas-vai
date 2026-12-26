#ifndef VBA_LAYER_03_COM_RECEIVE_H
#define VBA_LAYER_03_COM_RECEIVE_H

#include "../layer_02/marshal_new.h"
#include "../layer_02/objects.h"

/* Operations for the synthesized receiver called by the COM event sink.
   No operation takes parameter/profile metadata or an adapter table. The compiler selects borrowing, copies, class checks,
   publication order and cleanup. Only foreign headers and payloads are dynamic.

   VBA checks no Variant contents at this boundary, neither before nor after the
   handler (llvm/audits/com-receive-validation/2026-12-10). Foreign references
   are bound directly; the handler's writes reach the source immediately.
   Fallible operations return an HRESULT as int32_t. The receiver owns dispatch
   errors and argument indexes. Fresh copy/acquisition outputs remain untouched
   on failure. Native payload operations and the shared IDispatch envelope are portable;
   foreign records and SDK-only representations retain their platform guards. Calls which can enter
   foreign code preserve Err, invocation error provenance and LastDllError. */

/* A shallow, borrowed value header, dereferencing one level as VBA does:
   BYREF|VARIANT yields its target's header unchanged (which can itself be a
   reference), BYREF|T a T value read from the pointee without copying or
   retaining its payload. A NULL pointee is a type mismatch (VBA faults); an
   unsupported indirect tag is a bad vartype. DECIMAL keeps its whole-header
   layout. This does not admit a value to a declaration; keep the pointee and
   payload owner live and never owning-clear this header. */
int32_t vbv_marshal_variant_indirect(
    VbaBorrowedVariantHeader *out, const VbaVariant *source
);

/* Prepare a dereferenced header as the source of a scalar conversion, in
   place. A remaining reference (a nested BYREF|VARIANT chain) and an invalid
   DECIMAL are E_INVALIDARG, a missing argument (VT_ERROR PARAMNOTFOUND) is
   PARAMNOTOPTIONAL. The non-VBA integer types become VBA values of the same
   number: I1 an Integer, UI2 and INT a Long, UI4, UINT and UI8 a Decimal, so
   that the ordinary conversion reports an out-of-range value as overflow
   (VBA reinterprets UI4 as a Long instead). Other values are unchanged. */
int32_t vbv_marshal_variant_scalar_source(VbaBorrowedVariantHeader *value);

/* Explicit selected-interface acquisition. NULL maps to NULL without QI. The
   IID is compiler-selected. A refused interface (E_NOINTERFACE) is a type
   mismatch. A successful fresh out owns one COM reference.
   Import and native view selection are separate operations. */
int32_t vbv_marshal_interface_query(void **out, void *source, const uint8_t *iid);
int32_t vbv_marshal_dispatch_import(VbaObject **out, void *source);

/* Consume an independently owned interface cell, publish it into the actual,
   then release the displaced interface. Both cells must be distinct. A callback
   sees the new actual and an empty owner. This also publishes retained native
   IDispatch pointers for native-class event outputs. Foreign/reference outputs
   use an explicit export/QI before this operation. */
void vbv_marshal_interface_publish(void **actual, void **owned);

#endif
