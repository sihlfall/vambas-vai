#include "scalar_internal.h"
#include "../layer_00/text_compare.h"
#include <limits.h>

static int integral(uint16_t tag) {
    return tag == V_EMPTY || tag == V_BOOL || tag == V_UI1 ||
        tag == V_I2 || tag == V_I4 || tag == V_I8;
}

static int floating(uint16_t tag) {
    return tag == V_R4 || tag == V_R8 || tag == V_DATE;
}

/* Comparison keeps a Variant Boolean's raw payload. Typed Boolean boxing
   normalizes it before entering this worker. */
static int64_t integer(const VbaVariant *v) {
    switch (v->vt) {
    case V_BOOL:
        return v->value.boolean;
    case V_UI1:
        return v->value.byte;
    case V_I2:
        return v->value.i2;
    case V_I4:
        return v->value.i4;
    case V_I8:
        return v->value.i8;
    default:
        return 0;
    }
}

static double number(const VbaVariant *v) {
    if (v->vt == V_R4) return v->value.r4;
    if (v->vt == V_R8 || v->vt == V_DATE) return v->value.r8;
    return (double)integer(v);
}

static int numeric_order(int *out, const VbaVariant *a, const VbaVariant *b) {
    if (a->vt == V_DECIMAL || b->vt == V_DECIMAL) {
        const VbaVariant *decimal = a->vt == V_DECIMAL ? a : b;
        const VbaVariant *other = a->vt == V_DECIMAL ? b : a;
        int order;
        if (floating(other->vt)) {
            order = vbvrt_decimal_cmp_double(&decimal->decimal, number(other));
        } else {
            VbaDecimal n;
            if (other->vt == V_DECIMAL) {
                n = other->decimal;
            } else if (other->vt == V_CY) {
                n = vbvrt_decimal_from_currency(other->value.i8);
            } else if (integral(other->vt)) {
                n = vbvrt_decimal_from_int64(integer(other));
            } else {
                return 13;
            }
            order = (int)vbvrt_decimal_cmp(&decimal->decimal, &n) - VBA_CMP_EQ;
        }
        *out = a->vt == V_DECIMAL ? order : -order;
        return 0;
    }
    if (a->vt == V_CY || b->vt == V_CY) {
        const VbaVariant *currency = a->vt == V_CY ? a : b;
        const VbaVariant *other = a->vt == V_CY ? b : a;
        int order;
        if (floating(other->vt)) {
            order = vbv_currency_cmp_double(currency->value.i8, number(other));
        } else {
            int64_t n;
            if (other->vt == V_CY) {
                n = other->value.i8;
            } else if (other->vt == V_I8) {
                struct ExpectedInt64 result = vbvrt_longlong_to_currency_oleaut32(other->value.i8);
                if (result.err_code) return result.err_code;
                n = result.value;
            } else if (integral(other->vt)) {
                n = integer(other) * 10000;
            } else {
                return 13;
            }
            order = (currency->value.i8 > n) - (currency->value.i8 < n);
        }
        *out = a->vt == V_CY ? order : -order;
        return 0;
    }
    if (floating(a->vt) || floating(b->vt)) {
        double x = number(a), y = number(b);
        int single = (a->vt == V_R4 || b->vt == V_R4) &&
            a->vt != V_R8 && b->vt != V_R8 &&
            a->vt != V_I8 && b->vt != V_I8 &&
            a->vt != V_I4 && b->vt != V_I4;
        if (single) {
            x = (float)x;
            y = (float)y;
        }
        /* VarCmp reports equality for a Variant NaN. */
        *out = (x > y) - (x < y);
        return 0;
    }
    if (!integral(a->vt) || !integral(b->vt)) return 13;
    int64_t x = integer(a), y = integer(b);
    if (a->vt == V_BOOL && b->vt == V_UI1) x = (uint8_t)x;
    if (b->vt == V_BOOL && a->vt == V_UI1) y = (uint8_t)y;
    *out = (x > y) - (x < y);
    return 0;
}

static int reverse_op(int op) {
    static const int reversed[] = {0, 1, 2, 5, 6, 3, 4};
    return reversed[op];
}

/* A Variant String against a typed numeric operand tries that comparison's
   parsing rule. Both type mismatch and overflow fall back to String > number. */
static int string_numeric(
    int16_t *out, const VbaVariant *a, const VbaVariant *b, int op,
    const VbaLocale *locale
) {
    const VbaVariant *text = a->vt == V_BSTR ? a : b;
    const VbaVariant *other = a->vt == V_BSTR ? b : a;
    VbaString string = { .data = text->value.pointer };
    int operation = a->vt == V_BSTR ? op : reverse_op(op);
    int error;
    if (other->vt == V_CY) {
        error = vbv_compare_string_currency(
            out, &string, other->value.i8, operation, locale
        );
    } else if (other->vt == V_BOOL) {
        error = vbv_compare_string_boolean(
            out, &string, other->value.boolean, operation,
            locale
        );
    } else if (other->vt == V_DATE) {
        int clock_failed;
        error = vbvrt_compare_string_date(
            out, &clock_failed, &string, other->value.r8, operation, locale
        );
        if (clock_failed) return error;
    } else {
        error = vbv_compare_string_double(
            out, &string, number(other), operation, locale
        );
    }
    if (error == 6 || error == 13) {
        *out = vbvrt_comparison_truth(a->vt == V_BSTR ? 1 : -1, op) ? -1 : 0;
        return 0;
    }
    return error;
}

static int bstr_order(
    int *out, const uint16_t *left, const uint16_t *right, int text,
    const VbaLocale *locale
) {
    if (!text) {
        *out = vbvrt_compare_bstr(left, right);
        return 0;
    }
    VbaTextRule rule;
    int error = vbvrt_text_rule(&rule, 1, locale);
    if (error) return error;
    VbaStringView a = {vbvrt_bstr_len(left), left};
    VbaStringView b = {vbvrt_bstr_len(right), right};
    return vbvrt_text_order(out, &a, &b, &rule);
}

int32_t vbvrt_scalar_compare(
    VbaVariant *out, const VbaVariant *left, const VbaVariant *right, int32_t op,
    int32_t mode, int compatible, const VbaLocale *locale
) {
    (void)compatible;
    int text = mode & VBA_COMPARE_TEXT;
    mode &= ~VBA_COMPARE_TEXT;
    if (mode < 0 || mode > 2 || op < 1 || op > 6) return 13;
    struct ExpectedVbaVariant read_a = vbvrt_scalar_borrow_resolve_ref(left);
    if (read_a.err_code) return read_a.err_code;
    struct ExpectedVbaVariant read_b = vbvrt_scalar_borrow_resolve_ref(right);
    if (read_b.err_code) return read_b.err_code;
    VbaVariant a = read_a.value;
    VbaVariant b = read_b.value;
    int error;
    int order;
    if (a.vt == V_ERROR || b.vt == V_ERROR) {
        if (a.vt != V_ERROR || b.vt != V_ERROR) return 13;
        int32_t x = vbvrt_error_code(a.value.error), y = vbvrt_error_code(b.value.error);
        if (x < 0 || x > 65535 || y < 0 || y > 65535) return 13;
        order = (x > y) - (x < y);
    } else if (a.vt == V_NULL || b.vt == V_NULL) {
        *out = (VbaVariant) { .vt = V_NULL };
        return 0;
    } else if (
        mode == 2 || ((a.vt == V_BSTR || a.vt == V_EMPTY) &&
        (b.vt == V_BSTR || b.vt == V_EMPTY))
    ) {
        VbaVariant x = {0}, y = {0};
        error = scalar_convert_default(&x, &a, V_BSTR, locale);
        if (!error) error = scalar_convert_default(&y, &b, V_BSTR, locale);
        if (!error) error = bstr_order(&order, x.value.pointer, y.value.pointer, text, locale);
        scalar_clear(&x);
        scalar_clear(&y);
        if (error) return error;
    } else if (a.vt == V_BSTR || b.vt == V_BSTR) {
        if (mode == 1) {
            int16_t truth;
            error = string_numeric(&truth, &a, &b, op, locale);
            if (error) return error;
            *out = (VbaVariant) { .vt = V_BOOL, .value.boolean = truth };
            return 0;
        }
        order = a.vt == V_BSTR ? 1 : -1;
    } else {
        error = numeric_order(&order, &a, &b);
        if (error) return error;
    }
    *out = (VbaVariant) {
        .vt = V_BOOL, .value.boolean = vbvrt_comparison_truth(order, op) ? -1 : 0
    };
    return 0;
}
