#ifndef VBA_LAYER_03_COM_SEND_H
#define VBA_LAYER_03_COM_SEND_H

#include "../layer_02/marshal_new.h"
#include "../layer_02/objects.h"

/* SEND operations for the synthesized event sender (see
   doc/planning/COM_SEND_SEMANTIC_IR_PLAN.md). The connection loop calls the
   compiler-emitted sender. Slots and cells are compiler-established storage,
   not values to validate at this boundary. Error state around the sink call belongs to the
   connection loop that calls the sender. */

/* OpArrayCell: the slot itself for a dynamic array; for a fixed or borrowed
   descriptor, the cell after naming the same descriptor in it. A replacement
   written into the cell is neither adopted nor destroyed. */
VbaArray **vbv_marshal_array_cell(VbaArray **cell, VbaArray **slot);

/* OpObjectSlotCheck selects the typed view in an owned copyback cell, or checks
   the built-in kind when type is NULL. Nothing passes. On failure the slot is
   cleared and the conversion error is returned. */
int32_t vbv_marshal_object_check(
    VbaObject **slot, const VbaObjectType *type, int32_t builtin
);

/* OpArrayCheck: an unallocated slot passes; otherwise the descriptor must have
   the element type (the storage tag the compiler allocates the formal's arrays
   with), read from its header in constant time, and its element size. A descriptor
   that names no type passes on its size alone. Rank and bounds are not checked
   and no element is read. On failure the descriptor is
   destroyed, the slot left unallocated, and 13 returned. */
int32_t vbv_marshal_array_check(VbaArray **slot, uint16_t element);

/* OpVariantSlotRef: what a ByRef Variant formal passes to a sink. argument is
   the VT_BYREF|VT_VARIANT header to pass, so the result must stay in stable
   storage until release.
   - A true Variant: argument names the slot itself.
   - A typed view: argument names header, a separate VT_BYREF|T header
     without the view's metadata bytes. A scalar, String or Object view's
     header names the variable; a fixed array view's names the descriptor in
     cell.
   Forwarding Variant bindings are followed first. A malformed chain or a NULL
   view returns 13 and leaves out untouched. */
enum {
    VBA_SLOT_VARIANT,
    VBA_SLOT_HEADER,
    VBA_SLOT_ARRAY,
    VBA_SLOT_ARRAY_CELL
};
typedef struct {
    VbaVariant argument;
    VbaVariant header;
    VbaVariant *view;
    union {
        VbaArray *array;
    } cell;
    uint32_t form;
} VbaVariantSlotRef;

int32_t vbv_marshal_variant_slot_ref(VbaVariantSlotRef *out, VbaVariant *slot);
int32_t vbv_marshal_vtable_variant_out(VbaVariant **out, VbaVariant *slot);

/* OpVariantSlotPublish, after the call: a dynamic array view applies
   vbv_marshal_array_check with the view's element type. Every other form has
   nothing to publish: a replaced header is not coerced back, and an Object
   view was written in place, unchecked as in VBA. */
int32_t vbv_marshal_variant_slot_publish(
    VbaVariantSlotRef *ref, const VbaLocale *conversion_locale
);

/* OpVariantSlotRelease, on every path after a successful ref: clears the
   separate header, including a value the sink stored in place of it. Never
   touches the variable. */
void vbv_marshal_variant_slot_release(VbaVariantSlotRef *ref);

/* OpDispatchInvoke: IDispatch::Invoke with DISPATCH_METHOD, no result and a
   zeroed EXCEPINFO whose strings are freed afterwards. Arguments are already
   in rgvarg order (last parameter first) and stay borrowed. The deferred
   fill-in is not called and IErrorInfo is left as the sink left it. Returns
   the HRESULT; raises nothing. Other platforms return E_NOTIMPL. */
int32_t vbv_marshal_dispatch_invoke(
    void *sink, int32_t member, VbaBorrowedVariantHeader *arguments, uint32_t count,
    const VbaLocale *conversion_locale
);

#endif
