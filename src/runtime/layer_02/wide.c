#include "wide.h"
#include "internal.h"

int32_t vbv_wide_from_variant(
    int64_t *out, const VbaVariant *source, const VbaLocale *locale
) {
    VbaVariant value = {0};
    int32_t status = vbvrt_borrow(&value, source);
    if (status) return status;
    if (value.vt == V_DISPATCH) {
        VbaVariant owned = {0};
        status = vbvrt_object_value(&owned, &value, locale);
        if (!status) status = vbv_wide_from_variant(out, &owned, locale);
        vbv_variant_clear(&owned);
        return status;
    }
    return vbvrt_scalar_to_longlong(out, &value, locale);
}
