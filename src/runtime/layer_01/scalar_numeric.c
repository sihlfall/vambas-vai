#include "scalar_internal.h"
#include <string.h>
#include <limits.h>

struct ExpectedVbaVariant vbvrt_scalar_numeric_bstr(const char *text) {
    size_t n = strlen(text);
    uint16_t *b = vbvrt_bstr_alloc(NULL, (uint32_t)n);
    if (!b) return vbrt_variant_failure(14);
    for (size_t i = 0; i < n; i++) b[i] = (unsigned char)text[i];
    return vbrt_variant_expected((VbaVariant) { .vt = V_BSTR, .value.pointer = b });
}

static struct ExpectedVbaVariant decimal_unary(
    const VbaDecimal *v, int operation
) {
    VbaVariant result;
    if (operation == VBA_NUMERIC_SGN) {
        result = (VbaVariant) {
            .vt = V_I2, .value.i2 = (int16_t)vbvrt_decimal_sgn(v)
        };
    } else if (operation == VBA_NUMERIC_ABS) {
        result = (VbaVariant) { .decimal = vbvrt_decimal_abs(v) };
        result.vt = V_DECIMAL;
    } else {
        ExpectedVbaDecimal decimal = operation == VBA_NUMERIC_INT ?
            vbvrt_decimal_int(v)
        :
            vbvrt_decimal_fix(v);
        if (decimal.err_code) return vbrt_variant_failure(decimal.err_code);
        result = (VbaVariant) { .decimal = decimal.decimal };
        result.vt = V_DECIMAL;
    }
    return vbrt_variant_expected(result);
}

/* Scalar dispatch retains the existing result subtype rules. Fixed-point
   operands do not pass through Double or subtype-promoting arithmetic. */
struct ExpectedVbaVariant vbvrt_scalar_unary(
    const VbaVariant *source, int operation, const VbaLocale *conversion_locale
) {
    if (operation < VBA_NUMERIC_ABS || operation > VBA_NUMERIC_FIX) {
        return vbrt_variant_failure(5);
    }
    struct ExpectedVbaVariant read = vbvrt_scalar_borrow_resolve_ref(source);
    if (read.err_code) return read;
    VbaVariant value = read.value;
    if (value.vt == V_NULL) {
        if (operation == VBA_NUMERIC_SGN) return vbrt_variant_failure(94);
        return vbrt_variant_expected((VbaVariant) { .vt = V_NULL });
    }
    if (value.vt == V_DECIMAL) return decimal_unary(&value.decimal, operation);
    if (value.vt == V_EMPTY || value.vt == V_BOOL) {
        int16_t n = value.vt == V_EMPTY ? 0 : value.value.boolean ? -1 : 0;
        value = (VbaVariant) { .vt = V_I2, .value.i2 = n };
    } else if (value.vt == V_BSTR) {
        VbaVariant converted = {0};
        int error = scalar_convert_default(&converted, &value, V_R8, conversion_locale);
        if (error) return vbrt_variant_failure(error);
        value = converted;
    }
    VbaVariant result = { .vt = value.vt };
    int sign = 0;
    switch (value.vt) {
    case V_UI1:
        result.value.byte = value.value.byte;
        sign = value.value.byte != 0;
        break;
    case V_I2: {
        int16_t n = value.value.i2;
        sign = (n > 0) - (n < 0);
        if (operation == VBA_NUMERIC_ABS) {
            if (n == INT16_MIN) return vbrt_variant_failure(6);
            if (n < 0) n = (int16_t)-n;
        }
        result.value.i2 = n;
        break;
    }
    case V_I4: {
        int32_t n = value.value.i4;
        sign = (n > 0) - (n < 0);
        if (operation == VBA_NUMERIC_ABS) {
            if (n == INT32_MIN) return vbrt_variant_failure(6);
            if (n < 0) n = -n;
        }
        result.value.i4 = n;
        break;
    }
    case V_I8: case V_CY: {
        int64_t n = value.value.i8;
        sign = (n > 0) - (n < 0);
        if (operation == VBA_NUMERIC_ABS) {
            if (n == INT64_MIN) return vbrt_variant_failure(6);
            if (n < 0) n = -n;
        } else if (value.vt == V_CY && operation != VBA_NUMERIC_SGN) {
            int64_t whole = n / 10000;
            if (operation == VBA_NUMERIC_INT && n % 10000 < 0) whole--;
            if (__builtin_mul_overflow(whole, INT64_C(10000), &n)) {
                return vbrt_variant_failure(6);
            }
        }
        result.value.i8 = n;
        break;
    }
    case V_R4: {
        float n = value.value.r4;
        if (!isfinite(n)) return vbrt_variant_failure(6);
        sign = (n > 0) - (n < 0);
        result.value.r4 = operation == VBA_NUMERIC_ABS ?
            fabsf(n)
        : operation == VBA_NUMERIC_INT ?
            floorf(n)
        : operation == VBA_NUMERIC_FIX ?
            truncf(n)
        :
            n;
        break;
    }
    case V_R8: case V_DATE: {
        double n = value.value.r8;
        if (!isfinite(n) || (value.vt == V_DATE && !vbvrt_date_valid(n))) {
            return vbrt_variant_failure(6);
        }
        sign = (n > 0) - (n < 0);
        result.value.r8 = operation == VBA_NUMERIC_ABS ?
            fabs(n)
        : operation == VBA_NUMERIC_INT ?
            floor(n)
        : operation == VBA_NUMERIC_FIX ?
            trunc(n)
        :
            n;
        if (value.vt == V_DATE) {
            if (operation == VBA_NUMERIC_ABS) {
                result.vt = V_R8;
            } else if (operation != VBA_NUMERIC_SGN && !vbvrt_date_valid(result.value.r8)) {
                return vbrt_variant_failure(6);
            }
        }
        break;
    }
    default:
        return vbrt_variant_failure(13);
    }
    if (operation == VBA_NUMERIC_SGN) {
        result = (VbaVariant) { .vt = V_I2, .value.i2 = (int16_t)sign };
    }
    return vbrt_variant_expected(result);
}

struct ExpectedVbaVariant vbvrt_scalar_round(
    const VbaVariant *source, int places, const VbaLocale *conversion_locale
) {
    if (places < 0 || places > 28) return vbrt_variant_failure(5);
    struct ExpectedVbaVariant read = vbvrt_scalar_borrow_resolve_ref(source);
    if (read.err_code) return read;
    VbaVariant v = read.value;
    if (v.vt == V_NULL) {
        return vbrt_variant_expected((VbaVariant) { .vt = V_NULL });
    }
    if (v.vt == V_DECIMAL) {
        ExpectedVbaDecimal decimal = vbvrt_decimal_round(&v.decimal, places);
        if (decimal.err_code) {
            return vbrt_variant_failure(decimal.err_code);
        }
        VbaVariant result = { .decimal = decimal.decimal };
        result.vt = V_DECIMAL;
        return vbrt_variant_expected(result);
    }
    if (v.vt == V_CY) {
        struct ExpectedInt64 n = vbvrt_currency_round(v.value.i8, places);
        if (n.err_code) return vbrt_variant_failure(n.err_code);
        return vbrt_variant_expected(box_currency(n.value));
    }
    if (v.vt == V_EMPTY || v.vt == V_BOOL) {
        int16_t n = v.vt == V_EMPTY ? 0 : v.value.boolean ? -1 : 0;
        v = (VbaVariant) { .vt = V_I2, .value.i2 = n };
    }
    if (v.vt == V_UI1 || v.vt == V_I2 || v.vt == V_I4 || v.vt == V_I8) {
        return vbrt_variant_expected(v);
    }
    if (v.vt == V_BSTR) {
        VbaVariant number = {0};
        int error = scalar_convert_default(&number, &v, V_R8, conversion_locale);
        if (error) return vbrt_variant_failure(error);
        v = number;
    }
    if (v.vt != V_R4 && v.vt != V_R8 && v.vt != V_DATE) {
        return vbrt_variant_failure(13);
    }
    double n = v.vt == V_R4 ? v.value.r4 : v.value.r8;
    if (v.vt == V_DATE && !vbvrt_date_valid(n)) {
        return vbrt_variant_failure(6);
    }
    struct ExpectedDouble result = vbvrt_double_round(n, places);
    if (result.err_code) {
        return vbrt_variant_failure(result.err_code);
    }
    VbaVariant value = { .vt = v.vt == V_R4 ? V_R4 : V_R8 };
    if (value.vt == V_R4) {
        value.value.r4 = (float)result.value;
    } else {
        value.value.r8 = result.value;
    }
    return vbrt_variant_expected(value);
}
