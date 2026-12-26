#ifndef VBA_VARIANT_OPAQUE_NEW_H
#define VBA_VARIANT_OPAQUE_NEW_H

#include "../layer_01/variant.h"

/* Opaque Variant contents: valid Automation values that VBA keeps and the
   runtime holds and moves without interpreting them (see
   llvm/audits/variant-types/2026-12-09). A COM sink or provider can leave
   them in a Variant.
   - Scalars of the non-VBA integer types I1, UI2, UI4, UI8, INT and UINT, and
     VT_UNKNOWN; each also VT_BYREF.
   - Arrays of those element types and of DECIMAL, ERROR and UNKNOWN.
   Moving operations (copy, store, clear, retire, pass, store into a Variant
   array element) accept them. Interpreting operations raise
   vbvrt_opaque_error: 458 where a non-VBA integer type is involved,
   otherwise 13. The named concat, integer_divide, modulo, power and Like
   operator entries instead interpret the six integer scalars, as measured on
   2026-12-12. VT_BYREF|VT_ARRAY of these is not opaque: VBA cannot copy it
   either. */

/* A fresh, independently owned copy into empty storage; a VT_BYREF source
   is dereferenced. Arrays are copied with their elements, an UNKNOWN is
   retained. Returns 7 on allocation failure, leaving out untouched. */
int32_t opaque_copy(VbaVariant *out, const VbaVariant *source);

/* Release the payload and leave the Variant Empty. A locked owned array is
   left unchanged, as for native arrays. */
void opaque_clear(VbaVariant *value);

#endif
