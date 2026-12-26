#ifndef VBA_LAYER_02_INTERNAL_H
#define VBA_LAYER_02_INTERNAL_H
/* Shared execution implementation interface, outside the compiler ABI.
   It imports only layer 02 and lower interfaces; stdlib/host policy stays above. */
#include "variant.h"
#include "objects.h"
#include "arrays.h"
#include "control.h"
#include "records.h"
#include "conversion.h"
#include "currency_compatibility.h"
#include "errors.h"
#include "../layer_00/currency.h"

/* Restore captured Declare state after COM bridge cleanup reenters a DLL. */
VBA_INTERNAL void vbvrt_declare_error_restore(int32_t error);
VBA_INTERNAL int vbvrt_borrow(VbaVariant *out, const VbaVariant *v);
VBA_INTERNAL int vbvrt_variant_replaceable(const VbaVariant *value);
VBA_INTERNAL int vbvrt_convert(
    VbaVariant *out, const VbaVariant *source, uint16_t tag, const VbaLocale *locale
);
VBA_INTERNAL int vbvrt_object_operand(
    VbaVariant *owned, const VbaVariant **source, const VbaLocale *conversion_locale
);
/* Set an array Variant without V_BYREF to Empty before destroying its array.
   Leave the Variant unchanged if its array is locked. */
VBA_INTERNAL void array_clear_variant(VbaVariant *value);
/* Typed array assignment through a resolved ByRef Variant binding. */
VBA_INTERNAL int array_prepare_variant_assignment(VbaVariant *out,VbaVariant *binding,const VbaVariant *source);
VBA_INTERNAL int array_store_variant(VbaVariant *binding,const VbaVariant *source);
VBA_INTERNAL int32_t vbvrt_record_name(VbaString *out, const VbaVariant *value);
/* Copy into fresh zeroed cells. On error, the caller must clear copied cells. */
VBA_INTERNAL int managed_array_data_copy(
    VbaArray *out, VbaArray *source, uint16_t tag, size_t count
);
/* Release owned descriptor and data storage using the allocation prefix. */
VBA_INTERNAL int vbvrt_array_release_storage(VbaArray *array, size_t prefix);
/* Release owned VARTYPE/IID descriptor and data allocations. Clear elements
   first, except SDK-managed scalar/BSTR cleanup on Windows. */
VBA_INTERNAL int vbvrt_array_release_automation_layout_storage(VbaArray *array);

VBA_INTERNAL int object_array_check(const VbaVariant *source,const VbaObjectArrayType *type);

/* Borrowed description; valid until the next mutation of intrinsic Err state. */
VBA_INTERNAL VbaString vbvrt_err_description(int32_t code);

/* Saving retains an immutable Err snapshot group, without allocating or copying
   BSTRs. Restoring consumes it. Ordinary String buffers have no reference count. */
typedef struct {int32_t number,help_context,last_raised;VbaString source,description,help_file;void *strings;} VbaErrState;
VBA_INTERNAL VbaErrState vbvrt_err_save(void);
VBA_INTERNAL void vbvrt_err_restore(VbaErrState saved);
/* Commit a fresh snapshot of independently owned Strings (strings == NULL).
   Success consumes/zeros next; allocation failure returns 7 with next and
   intrinsic Err untouched. Unlike Err.Raise, success returns zero. */
VBA_INTERNAL int32_t vbvrt_err_commit(VbaErrState *next);
/* For a native member that fails with a description of its own: sets Err and
   returns code. The caller returns that status at once, and the raise site then
   adds its source instead of the default text. Returns 7 without memory. */
VBA_INTERNAL int32_t vbvrt_err_describe(int32_t code, const uint16_t *text, uint32_t length);

#endif
