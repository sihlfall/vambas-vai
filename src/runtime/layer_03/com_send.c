#ifdef _WIN32
#define COBJMACROS
#endif
#include "com_send.h"
#include "../layer_02/declare.h"
#include "../layer_02/errors_internal.h"
#include "../layer_02/external.h"
#include "../layer_02/foreign_records.h"
#include <string.h>

_Static_assert(
    sizeof(VbaVariantSlotRef) == VBA_ABI_LAYOUT(72, 48, 44) &&
    offsetof(VbaVariantSlotRef, header) == VBA_ABI_LAYOUT(24, 16, 16),
    "Variant slot reference layout"
);

#ifdef _WIN32
/* Clearing a sink-written value or releasing an object can enter foreign
   code. Its error frame and LastDllError must not replace the sender's. */
typedef struct {
    VbaErrorGuard invocation;
    int32_t dll_error;
} CleanupGuard;

static void cleanup_enter(CleanupGuard *guard) {
    guard->dll_error = vbvrt_declare_last_error();
    vbvrt_error_enter(&guard->invocation);
}

static void cleanup_leave(const CleanupGuard *guard) {
    vbvrt_declare_error_restore(guard->dll_error);
    vbvrt_error_leave(&guard->invocation);
}
#else
typedef struct {
    VbaErrState saved;
    int32_t error[4];
    void *previous;
    int32_t dll_error;
} CleanupGuard;

static void cleanup_enter(CleanupGuard *guard) {
    *guard = (CleanupGuard){0};
    guard->dll_error = vbvrt_declare_last_error();
    guard->saved = vbvrt_err_save();
    guard->previous = vbv_invocation_error_push(guard->error);
}

static void cleanup_leave(const CleanupGuard *guard) {
    vbvrt_err_restore(guard->saved);
    vbv_invocation_error_pop(guard->previous);
    vbvrt_declare_error_restore(guard->dll_error);
}
#endif

/* Fixed and borrowed descriptors cannot be replaced in their variable. */
static int array_fixed(const VbaArray *array) {
    return array && (array->features & (A_FIXED | A_BORROWED_STORAGE));
}

VbaArray **vbv_marshal_array_cell(VbaArray **cell, VbaArray **slot) {
    if (array_fixed(*slot)) {
        *cell = *slot;
        return cell;
    }
    return slot;
}

int32_t vbv_marshal_object_check(
    VbaObject **slot, const VbaObjectType *type, int32_t builtin
) {
    int32_t error = type ?
        vbv_class_rebind(slot, type)
    :
        vbv_object_check(*slot, builtin);
    if (!error) return 0;
    VbaObject *object = *slot;
    *slot = NULL;
    CleanupGuard guard;
    cleanup_enter(&guard);
    vbv_object_clear(&object);
    cleanup_leave(&guard);
    return error;
}

/* The element type a descriptor states, as SafeArrayGetVartype reads it:
   record and interface flags first, then the stored vartype in the four bytes
   before the descriptor, then the managed-element flags. 0: none stated. */
static uint16_t array_element_tag(const VbaArray *array) {
    uint16_t features = array->features;
    if (features & A_RECORD) return 36;
    if (features & A_HAVEIID) return features & A_DISPATCH ? V_DISPATCH : 13;
    if (features & A_VARTYPE) {
        uint32_t vartype;
        memcpy(&vartype, (const unsigned char *)array - 4, sizeof(vartype));
        return (uint16_t)vartype;
    }
    if (features & A_BSTR) return V_BSTR;
    if (features & A_VARIANT) return V_VARIANT;
    if (features & A_DISPATCH) return V_DISPATCH;
    if (features & A_UNKNOWN) return 13;
    return 0;
}

int32_t vbv_marshal_array_check(VbaArray **slot, uint16_t element) {
    VbaArray *array = *slot;
    if (!array) return 0;
    uint16_t actual = array_element_tag(array);
    if (
        (!actual || actual == element) &&
        array->element_size == vbvrt_array_element_size(element)
    ) return 0;
    *slot = NULL;
    CleanupGuard guard;
    cleanup_enter(&guard);
    vbvrt_array_destroy_automation_retire_variant(array, actual);
    cleanup_leave(&guard);
    return 13;
}

/* Forwarded ByRef Variant bindings add VT_BYREF|VT_VARIANT envelopes. Bound
   the walk so a malformed cycle fails before anything is passed. */
static VbaVariant *variant_binding(VbaVariant *slot) {
    for (int depth = 0; depth < 64; depth++) {
        if (!slot || slot->vt != (V_BYREF | V_VARIANT)) return slot;
        slot = slot->value.pointer;
    }
    return NULL;
}

int32_t vbv_marshal_vtable_variant_out(VbaVariant **out, VbaVariant *slot) {
    VbaVariant *binding = variant_binding(slot);
    if (!binding || (binding->vt & V_BYREF)) return 13;

    int32_t status;
    int32_t error = vbv_variant_retire(&status, binding);
    if (error) return error;
    if (status == VBA_RETIRE_LOCKED) return 10;

    *out = binding;
    return 0;
}

static int array_view(const VbaVariant *view) {
    return (view->vt & V_ARRAY) != 0;
}

static void header_view(VbaVariantSlotRef *out, VbaVariant *view, uint32_t form) {
    out->header = (VbaVariant){.vt = view->vt, .value.pointer = view->value.pointer};
    out->form = form;
}

static void array_cell_view(VbaVariantSlotRef *out, VbaVariant *view) {
    VbaArray **slot = view->value.pointer;
    VbaArray **named = vbv_marshal_array_cell(&out->cell.array, slot);
    out->header = (VbaVariant){.vt = view->vt, .value.pointer = named};
    out->form = named == slot ? VBA_SLOT_ARRAY : VBA_SLOT_ARRAY_CELL;
}

/* The view's forms, decided by what the raise passed. */
static void view_ref(VbaVariantSlotRef *out, VbaVariant *view) {
    if (array_view(view)) {
        array_cell_view(out, view);
    } else {
        header_view(out, view, VBA_SLOT_HEADER);
    }
}

int32_t vbv_marshal_variant_slot_ref(VbaVariantSlotRef *out, VbaVariant *slot) {
    VbaVariant *binding = variant_binding(slot);
    if (!binding) return 13;
    if ((binding->vt & V_BYREF) && !binding->value.pointer) return 13;
    *out = (VbaVariantSlotRef){0};
    if (binding->vt & V_BYREF) {
        out->view = binding;
        view_ref(out, binding);
        out->argument = (VbaVariant){.vt = V_BYREF | V_VARIANT, .value.pointer = &out->header};
    } else {
        out->form = VBA_SLOT_VARIANT;
        out->argument = (VbaVariant){.vt = V_BYREF | V_VARIANT, .value.pointer = binding};
    }
    return 0;
}

int32_t vbv_marshal_variant_slot_publish(
    VbaVariantSlotRef *ref, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    if (ref->form == VBA_SLOT_ARRAY) {
        uint16_t element = ref->view->vt & ~(V_BYREF | V_ARRAY);
        return vbv_marshal_array_check(ref->view->value.pointer, element);
    }
    return 0;
}

void vbv_marshal_variant_slot_release(VbaVariantSlotRef *ref) {
    VbaVariantSlotRef owned = *ref;
    *ref = (VbaVariantSlotRef){0};
    CleanupGuard guard;
    cleanup_enter(&guard);
#ifdef _WIN32
    (void)vbvrt_com_variant_clear((VARIANT *)&owned.header);
#else
    vbv_variant_clear(&owned.header);
#endif
    cleanup_leave(&guard);
}

int32_t vbv_marshal_dispatch_invoke(
    void *sink, int32_t member, VbaBorrowedVariantHeader *arguments, uint32_t count,
    const VbaLocale *conversion_locale
) {
#ifdef _WIN32
    DISPPARAMS parameters = {
        .rgvarg = count ? (VARIANT *)arguments : NULL,
        .cArgs = count
    };
    EXCEPINFO exception = {0};
    UINT bad = 0;
    VbaComLocaleScope scope;
    vbvrt_com_locale_enter(&scope, conversion_locale);
    HRESULT hr = IDispatch_Invoke(
        (IDispatch *)sink, member, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD,
        &parameters, NULL, &exception, &bad
    );
    vbvrt_com_locale_leave(&scope);
    SysFreeString(exception.bstrSource);
    SysFreeString(exception.bstrDescription);
    SysFreeString(exception.bstrHelpFile);
    return hr;
#else
    (void)conversion_locale;
    (void)sink;
    (void)member;
    (void)arguments;
    (void)count;
    return (int32_t)0x80004001u;
#endif
}
