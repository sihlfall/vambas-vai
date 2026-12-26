#ifndef VBA_MARSHAL_NEW_H
#define VBA_MARSHAL_NEW_H

#include "arrays.h"
#include "control.h"
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif

/* Stack-local ambient error scope, independent of conversion policy. It keeps
   callback Err/provenance and LastDllError changes inside generated helpers. */
typedef struct { uint64_t opaque[12]; } VbaMarshalScope;
void vbv_marshal_scope_enter(VbaMarshalScope *scope);
void vbv_marshal_scope_leave(VbaMarshalScope *scope);

/* Semantic-operation entry points for foreign representation and ownership.
   Output cells and borrowed inputs are compiler-established storage, not values
   to validate at this boundary. No operation below retires its destination. */

/* OpBorrowVariantHeader: an exact, nonowning header snapshot. It neither
   dereferences BYREF nor copies/retains a payload. The caller must keep every
   referenced payload live until the snapshot's last use. Do not clear this
   header as an owning Variant. */
typedef struct {
    VbaVariant value;
} VbaBorrowedVariantHeader;
_Static_assert(
    sizeof(VbaBorrowedVariantHeader) == sizeof(VbaVariant),
    "borrowed Variant header layout"
);

void vbv_marshal_borrow_variant_header(
    VbaBorrowedVariantHeader *out, const VbaVariant *source
);

/* Narrowed OpAnsiEncode: encode a counted Unicode view into a fresh owned
   byte BSTR. A view with NULL data produces NULL; non-NULL empty data produces an
   allocated empty BSTR. The output cell is the mutable foreign ByRef slot;
   ByVal uses its pointer value. Free the final owned pointer with vbv_bstr_free.
   Fixed width is already represented by the view. */
int32_t vbv_marshal_encode_ansi(
    void **out, const VbaStringView *source, uint32_t codepage
);

/* Narrowed OpAnsiDecode: borrow a counted byte BSTR, producing a fresh owned
   native String. Accepts odd byte lengths and argument/result aliases without
   a content or ownership scan. The source remains its original owner's
   responsibility; ordinary String cleanup releases the result. */
int32_t vbv_marshal_decode_ansi(
    VbaString *out, const void *source, uint32_t codepage
);

/* Both conversions return 7 on allocation failure, leaving out untouched.
   A zero Windows converter return is not promoted to a language error.
   They preserve Err, private invocation error state and captured LastDllError.
   The code page and counted source are supplied by their established binding.
   These Windows representations return 453 on other platforms. */

/* Array-reference form of OpRequireUnlocked. An unallocated array succeeds;
   a nonzero root lock count returns 10. No retirement, child scan, descriptor
   validation or extra lock. Use only where reference semantics require this
   condition, including the measured converted-record source-copy step. */
int32_t vbv_marshal_require_unlocked(VbaArray *const *source);

/* A mutable SDK descriptor slot. Dynamic storage transfers directly into value.
   A fixed binding gets an independent STATIC reader over the transferred owner.
   This resource owns descriptors and backing storage only; it has no destination,
   conversion, code-page or publication policy. source is consumed on success.
   The backing slot is the fixed binding's content source even if the callee
   destroys or replaces its reader. Release also clears the final mutable slot. */
typedef struct {
    VbaArray *value, *owner, *reader;
} VbaArrayReader;
_Static_assert(sizeof(VbaArrayReader) == 3 * sizeof(void *), "array reader layout");
int32_t vbv_marshal_array_reader(
    VbaArrayReader *out, VbaArray **source, VbaArray *const *binding, uint16_t tag
);
void vbv_marshal_array_reader_clear(VbaArrayReader *value);

/* Copy a foreign Variant into fresh native ownership without a payload profile,
   descriptor preflight or interface query. Tags, invalid DECIMAL contents and
   UNKNOWN are preserved. A BYREF header remains borrowed after the receiver's
   separate one-level dereference. BSTRs and arrays acquire independent copies;
   DISPATCH/UNKNOWN retain their exact pointers and records use their provider.
   Return an HRESULT, preserve Err/provenance/LastDllError, leave out untouched
   on failure. Cleanup uses ordinary native Variant ownership. */
int32_t vbv_marshal_variant_import(VbaVariant *out, const VbaVariant *source);

/* Copy a native Variant into fresh SDK record-field ownership, dereferencing
   BYREF as required by the exported field. Return an HRESULT and preserve the
   same error channels and untouched-output contract as import. */
#ifdef _WIN32
int32_t marshal_variant_export(VbaVariant *out, const VbaVariant *source);
#endif

/* Bind a declared array by its SDK element type, allowing NULL, fixed and locked
   descriptors. No payload walk, rank cap, feature whitelist or geometry check.
   This operation is separate from Variant payload copying. Return an HRESULT. */
int32_t vbv_marshal_array_input_check(VbaArray *array, uint16_t element);

#ifdef _WIN32
/* Existing type-library default-value export profile. Its checked SDK array
   copies are independent of unchecked Variant imports and array binding. */
int vbvrt_marshal_automation_scalar(uint16_t tag);
int vbvrt_marshal_automation_array(uint16_t tag);
HRESULT vbvrt_marshal_automation_array_copy(
    SAFEARRAY **out, SAFEARRAY *source, uint16_t tag
);
#endif

#endif
