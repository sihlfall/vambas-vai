#ifndef VBA_VARIANT_H
#define VBA_VARIANT_H
#include "../layer_01/variant.h"
#include "../layer_01/scalar.h"

/* String coercions in assignment, conversion and extraction use the final
   explicit locale, also through typed ByRef views and default results. */
/* Floating Let assignment, including measured destination writes on overflow. */
int32_t vbv_assign_float(
    void *out, const VbaVariant *source, int32_t tag, void *error,
    const VbaLocale *locale
);
int32_t vbv_variant_box_object(VbaVariant *out,void *object);
int32_t vbv_variant_object(void *out,const VbaVariant *value);
/* Prepare a Variant Set source before destination evaluation. UNKNOWN stays
   UNKNOWN; this is a value copy, not extraction into an Object or a QI. */
int32_t vbv_variant_prepare_set(VbaVariant *out, const VbaVariant *source);

/* Producing helpers require fresh/empty output storage. On failure output is
   untouched. Use store to replace a live value: it acquires before releasing,
   dereferences typed views, and commits only after successful coercion. */
/* Empty an owning Variant and release its payload. A directly owned array
   stays visible while its elements are released and is kept when locked;
   other payloads are released after the Variant is emptied. */
void vbv_variant_clear(VbaVariant *value);
/* Empty a Variant array element, as VBA does in every element walk: the tag
   becomes Empty before the payload is released, also for a nested array,
   whose own elements follow in turn. A cell holding a locked array is kept.
   A value a callback installs in the cell meanwhile is released as well. */
void vbv_variant_clear_cell(VbaVariant *cell);
/* Release the old payload before replacing this Variant.
   A directly owned array locked on entry leaves the Variant unchanged and
   reports VBA_RETIRE_LOCKED. Ignore array/record-provider destruction errors.
   For Object, record and supported array values, keep the old Variant visible
   during release, then set its tag to V_EMPTY and report VBA_RETIRE_DONE.
   A callback that rewrites the Variant meanwhile releases nothing of the old
   value, whose release continues; the value it installed is retired in turn.
   Opaque values use opaque_clear, which empties the Variant before release. */
enum { VBA_RETIRE_DONE=0, VBA_RETIRE_LOCKED=1 };
int32_t vbv_variant_retire(int32_t *status,VbaVariant *value);
/* Normal-exit cleanup of a Variant local. A directly owned locked array is
   error 10 and stays untouched; anything else is released as by
   vbv_variant_clear (scope-cleanup-errors audit). */
int32_t vbv_variant_exit(VbaVariant *value);
/* Preserve an Object owner for exchange. Otherwise retire the old payload;
   Done establishes Object Nothing, while Locked retains the original owner. */
int32_t vbv_variant_prepare_object_exchange(int32_t *status,VbaVariant *value);
/* A record replacement copies Variant fields after retiring its destination.
   SDK-owned record/array payloads use their provider's copy operation. */
int32_t vbv_record_variant_copy(VbaVariant *out,const VbaVariant *source);
int32_t vbv_variant_load(VbaVariant *out, const VbaVariant *source);
/* Like vbv_variant_load, but a reference to an array remains a reference. */
int32_t vbv_variant_load_field(VbaVariant *out, const VbaVariant *source);
int32_t vbv_variant_store(
    VbaVariant *destination, const VbaVariant *source, const VbaLocale *locale
);
/* Consuming conversion of an independently owned temporary, not assignment to
   language storage. destination_value must be Empty and distinct from
   source_value; source_value must own its payload (no BYREF/borrowed envelope).
   Success publishes destination_tag in destination_value and empties
   source_value. An equal-tag conversion transfers the payload without a copy
   or retain; arrays/records can also be transferred this way. Other tags use
   the scalar coercions supported by vbvrt_convert, including default
   members. A returned default-member temporary is reused when compatible.
   Reported failure leaves both input cells unchanged, so caller IR retains
   source cleanup. Conversion-local temporaries have internal cleanup. Success
   can release the previous source owner and invoke termination; no recoverable
   failure is reported after that commit. Cells must not be exposed to callbacks.
   This function does not perform a destination's storage/nominal checks. */
int32_t variant_move_convert(
    VbaVariant *destination_value, VbaVariant *source_value,
    uint16_t destination_tag, const VbaLocale *locale
);
/* Dynamic language replacement through a Variant binding. Scalar/pointer RHS
   arguments are passed by value, without an implicit retain. Variant RHS is an
   independently prepared owning snapshot, borrowed by address. *consumed starts
   at zero; failure never consumes the original RHS. Success sets it when the
   original owner is moved or consumed by conversion; copying can leave it
   owned. Caller IR accounts for consumption before testing the error and owns all remaining RHS
   cleanup. No failure is reported after consumption. Conversion-local owners
   remain internal to the helper. Set uses the measured VB6 P-code ordering. */
int32_t vbv_let_byref_variant_from_boolean(
    VbaVariant *destination, int16_t source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_byte(
    VbaVariant *destination, uint8_t source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_integer(
    VbaVariant *destination, int16_t source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_long(
    VbaVariant *destination, int32_t source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_longlong(
    VbaVariant *destination, int64_t source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_single(
    VbaVariant *destination, float source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_double(
    VbaVariant *destination, double source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_currency(
    VbaVariant *destination, int64_t source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_date(
    VbaVariant *destination, double source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_string(
    VbaVariant *destination, uint16_t *source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_let_byref_variant_from_variant(
    VbaVariant *destination, const VbaVariant *source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_set_byref_variant_from_object(
    VbaVariant *destination, void *source, int32_t *consumed,
    const VbaLocale *locale
);
int32_t vbv_set_byref_variant_from_variant(
    VbaVariant *destination, const VbaVariant *source, int32_t *consumed,
    const VbaLocale *locale
);
/* Requires a BSTR String. Convert raw fixed storage with an explicit view. */
int32_t vbv_variant_to(
    void *out, const VbaVariant *source, int32_t tag, const VbaLocale *locale
);
/* Operations: 1 VarType, 2 IsEmpty, 3 IsNull, 4 IsMissing, 5 IsArray, 6 IsError.
   The checked forms look at the value of an object's default member instead of
   the object, and vbv_variant_query_at supplies the invocation error frame:
   llvm/audits/object-values/2026-12-24-vb6-wine-rules. */
int32_t vbv_variant_query(const VbaVariant *source, int32_t operation);
int32_t vbvrt_variant_query_content(
    int16_t *out, const VbaVariant *source, int32_t operation,
    const VbaLocale *conversion_locale
);
int32_t vbv_variant_query_at(
    int16_t *out, const VbaVariant *source, int32_t operation, void *error,
    const VbaLocale *conversion_locale
);
int32_t vbv_variant_len(
    VbaVariant *out, const VbaVariant *source, int32_t bytes, const VbaLocale *conversion_locale
);
/* Observe an existing BSTR without copying. Non-String Variant coercions own
   their result in temporary, which must outlive the consuming call. */
int32_t vbv_string_pointer(
    intptr_t *out, const VbaVariant *source, VbaString *temporary, void *error,
    const VbaLocale *locale
);
/* Observe a typed BSTR slot directly without allocation. Raw fixed buffers
   are addressed by the compiler, without this helper. */
/* Alignment observes a BSTR destination width without coercing a Variant.
   The result helper produces a fresh String; replacement uses ordinary stores. */
int32_t vbv_string_align_width(int32_t *out,const void *storage,int32_t variant);

#endif
