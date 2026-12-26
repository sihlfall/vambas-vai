#include "com_marshal.h"
#include "../layer_02/errors_internal.h"

static int32_t prepare_call_value(
    VbaBorrowedVariantHeader *out, VbaVariant *owner, const VbaVariant *source
) {
#ifdef _WIN32
    if (source->vt == V_RECORD && vbvrt_record_variant_foreign(source)) {
        out->value = *source;
        out->value.reserved1 = 0;
        out->value.reserved2 = 0;
        out->value.reserved3 = 0;
        return 0;
    }
#endif
    int32_t error = vbv_variant_load(owner, source);
    if (error) return error;
    out->value = *owner;
    return 0;
}

int32_t vbv_marshal_com_variant_value(
    VbaBorrowedVariantHeader *out, VbaVariant *owner, const VbaVariant *source
) {
    VbaVariant value = {0};
    VbaBorrowedVariantHeader header = {0};
#ifdef _WIN32
    VbaErrorGuard guard;
    vbvrt_error_enter(&guard);
#endif
    int32_t error = prepare_call_value(&header, &value, source);
#ifdef _WIN32
    vbvrt_error_leave(&guard);
#endif
    if (error) return error;
    *owner = value;
    *out = header;
    return 0;
}

int32_t vbv_marshal_com_variant_default(
    VbaBorrowedVariantHeader *out, VbaVariant *owner, const VbaVariant *source,
    void *error, const VbaLocale *conversion_locale
) {
    VbaVariant value = {0};
    int32_t status = vbvrt_borrow(&value, source);
    if (status) return status;
    if (value.vt != V_DISPATCH) return vbv_marshal_com_variant_value(out, owner, source);

    status = vbv_object_value_at(owner, source, 1, error, conversion_locale);
    if (status) return status;
    out->value = *owner;
    return 0;
}
