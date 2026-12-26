#include "scalar_internal.h"
#include "../layer_00/floating.h"
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <float.h>
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif

#ifndef _WIN32
static int number(const VbaVariant *v, double *n) {
    switch (v->vt) {
    case V_EMPTY:
        *n = 0;
        return 0;
    case V_BOOL: case V_I2:
        *n = v->value.i2;
        return 0;
    case V_I4:
        *n = v->value.i4;
        return 0;
    case V_UI1:
        *n = v->value.byte;
        return 0;
    case V_R4:
        *n = v->value.r4;
        return 0;
    case V_R8:
        *n = v->value.r8;
        return 0;
    default:
        return 13;
    }
}
#endif
#ifdef _WIN32
static int hresult(HRESULT hr) {
    if (SUCCEEDED(hr)) return 0;
    if (hr==DISP_E_OVERFLOW) return 6;
    if (hr==E_OUTOFMEMORY) return 14;
    if (hr==DISP_E_DIVBYZERO) return 11;
    return 13;
}
#endif

static int integer_result(VbaVariant *out, int64_t n, uint16_t tag) {
    VbaVariant result = { .vt = tag };
    if (tag == V_UI1) {
        if (n < 0 || n > UINT8_MAX) return 6;
        result.value.byte = (uint8_t)n;
    } else if (tag == V_I2) {
        if (n < INT16_MIN || n > INT16_MAX) return 6;
        result.value.i2 = (int16_t)n;
    } else if (tag == V_I4) {
        if (n < INT32_MIN || n > INT32_MAX) return 6;
        result.value.i4 = (int32_t)n;
    } else {
        return 13;
    }
    *out = result;
    return 0;
}

int32_t vbvrt_scalar_to_longlong(
    int64_t *out, const VbaVariant *source, const VbaLocale *locale
) {
    struct ExpectedVbaVariant read = vbvrt_scalar_borrow_resolve_ref(source);
    if (read.err_code) return read.err_code;
    VbaVariant v = read.value;
    int64_t n;
    switch (v.vt) {
    case V_EMPTY:
        n = 0;
        break;
    case V_BOOL:
        n = v.value.boolean ? -1 : 0;
        break;
    case V_UI1:
        n = v.value.byte;
        break;
    case V_I2:
        n = v.value.i2;
        break;
    case V_I4:
        n = v.value.i4;
        break;
    case V_I8:
        n = v.value.i8;
        break;
    case V_CY:
        n = vbv_currency_to_longlong(v.value.i8);
        break;
    case V_DECIMAL: {
        struct ExpectedInt64 result = vbvrt_decimal_to_longlong(&v.decimal);
        if (result.err_code) return result.err_code;
        n = result.value;
        break;
    }
    case V_R4: case V_R8: case V_DATE: {
        double value = v.vt == V_R4 ? v.value.r4 : v.value.r8;
        if (!isfinite(value)) return 6;
        double rounded = vbvrt_round_to_even(value);
        if (rounded < -0x1p63 || rounded >= 0x1p63) return 6;
        n = (int64_t)rounded;
        break;
    }
    case V_BSTR: {
        VbaString text = { .data = v.value.pointer };
        return vbv_string_to_longlong(out, &text, locale);
    }
    case V_NULL:
        return 94;
    default:
        return 13;
    }
    *out = n;
    return 0;
}

static int to_currency(VbaVariant *out, const VbaVariant *v, const VbaLocale *locale) {
    int64_t n;
    if (v->vt == V_DECIMAL) {
        struct ExpectedInt64 result = vbvrt_decimal_to_currency(&v->decimal);
        if (result.err_code) return result.err_code;
        n = result.value;
    } else if (v->vt == V_R4 || v->vt == V_R8 || v->vt == V_DATE) {
        double value = v->vt == V_R4 ? v->value.r4 : v->value.r8;
        if (!(value >= -922337203685477.5 && value <= 922337203685477.5)) return 6;
        n = vbv_double_to_currency_unchecked(value);
    } else if (v->vt == V_BSTR) {
        VbaString text = { .data = v->value.pointer };
        int error = vbv_string_to_currency(&n, &text, locale);
        if (error) return error;
    } else {
        int64_t value;
        int error = vbvrt_scalar_to_longlong(&value, v, locale);
        if (error) return error;
        struct ExpectedInt64 result = vbvrt_longlong_to_currency(value);
        if (result.err_code) return result.err_code;
        n = result.value;
    }
    *out = (VbaVariant) { .vt = V_CY, .value.i8 = n };
    return 0;
}

static int to_decimal(VbaVariant *out, const VbaVariant *v, const VbaLocale *locale) {
    VbaDecimal decimal;
    switch (v->vt) {
    case V_EMPTY:
        decimal = vbvrt_decimal_from_integer(0);
        break;
    case V_BOOL:
        decimal = vbvrt_decimal_from_integer(v->value.boolean ? -1 : 0);
        break;
    case V_UI1:
        decimal = vbvrt_decimal_from_byte(v->value.byte);
        break;
    case V_I2:
        decimal = vbvrt_decimal_from_integer(v->value.i2);
        break;
    case V_I4:
        decimal = vbvrt_decimal_from_long(v->value.i4);
        break;
    case V_I8:
        decimal = vbvrt_decimal_from_int64(v->value.i8);
        break;
    case V_CY:
        decimal = vbvrt_decimal_from_currency(v->value.i8);
        break;
    case V_R4: case V_R8: case V_DATE: {
        ExpectedVbaDecimal result = v->vt == V_R4 ?
            vbvrt_decimal_from_single(v->value.r4)
        :
            vbvrt_decimal_from_double(v->value.r8);
        if (result.err_code) return result.err_code;
        decimal = result.decimal;
        break;
    }
    case V_BSTR: {
        ExpectedVbaDecimal result = vbvrt_decimal_from_text(
            v->value.pointer, vbvrt_bstr_len(v->value.pointer),
            locale
        );
        if (result.err_code) return result.err_code;
        decimal = result.decimal;
        break;
    }
    default:
        return 13;
    }
    VbaVariant result = { .decimal = decimal };
    result.vt = V_DECIMAL;
    *out = result;
    return 0;
}

static int to_string(VbaVariant *out, const VbaVariant *v, const VbaLocale *locale) {
    VbaString text = {0};
    int error;
    switch (v->vt) {
    case V_EMPTY: {
        VbaStringView view = {0};
        error = vbvrt_string_from_view(&text, &view);
        break;
    }
    case V_BOOL:
        error = vbv_boolean_to_string(
            &text, v->value.boolean, locale
        );
        break;
    case V_UI1:
        error = vbv_byte_to_string(
            &text, v->value.byte, locale
        );
        break;
    case V_I2:
        error = vbv_integer_to_string(
            &text, v->value.i2, locale
        );
        break;
    case V_I4:
        error = vbv_long_to_string(&text, v->value.i4, locale);
        break;
    case V_I8:
        error = vbv_wide_to_string(&text, v->value.i8, locale);
        break;
    case V_R4:
        error = vbv_single_to_string(
            &text, v->value.r4, locale
        );
        break;
    case V_R8:
        error = vbv_double_to_string(
            &text, v->value.r8, locale
        );
        break;
    case V_CY:
        error = vbv_currency_to_string(
            &text, v->value.i8, locale
        );
        break;
    case V_DATE:
        error = vbv_date_to_string(&text, v->value.r8, locale);
        break;
    case V_DECIMAL:
        error = vbv_decimal_to_string(
            &text, &v->decimal, locale
        );
        break;
    default:
        return 13;
    }
    if (error) return error;
    *out = (VbaVariant) { .vt = V_BSTR, .value.pointer = text.data };
    return 0;
}

/* Numeric helpers own value conversions; layer 00 owns text conversions.
   Remaining primitive coercions use Automation on Windows and the portable
   rounding/range rules elsewhere. */
int vbvrt_scalar_convert(
    VbaVariant *out, const VbaVariant *source, uint16_t tag, int compatible,
    const VbaLocale *locale
) {
    struct ExpectedVbaVariant read = vbvrt_scalar_borrow_resolve_ref(source);
    if (read.err_code) return read.err_code;
    VbaVariant v = read.value;
    int error;
    uint16_t source_tag = v.vt;

    if (source_tag == V_NULL) return 94;
    if (source_tag == V_ERROR) return 13;
    if (
        (tag & (V_BYREF | V_ARRAY)) || tag == V_RECORD ||
        tag == V_DISPATCH || tag == 13 /* VT_UNKNOWN */ ||
        tag == V_VARIANT
    ) return 13;
    if (
        source_tag == V_DATE && tag == V_DATE &&
        !vbvrt_date_valid(v.value.r8)
    ) return 6;
    if (source_tag == V_R4 || source_tag == V_R8) {
        int signaling = source_tag == V_R4 ?
            vbvrt_single_signaling(v.value.r4)
        :
            vbvrt_double_signaling(v.value.r8);
        double n;
        if (source_tag == V_R4 && signaling) {
            uint32_t bits = vbvrt_single_bits(v.value.r4) | UINT32_C(0x00400000);
            float quiet;
            memcpy(&quiet, &bits, sizeof(quiet));
            n = quiet;
        } else {
            n = source_tag == V_R4 ? v.value.r4 : v.value.r8;
        }
        if (tag == V_BOOL) {
            *out = (VbaVariant){.vt = V_BOOL, .value.boolean = n != 0 ? -1 : 0};
            return 0;
        }
        if (tag == V_BSTR && n == 0 && signbit(n)) {
            struct ExpectedVbaVariant result = vbvrt_scalar_numeric_bstr("-0");
            if (result.err_code) return result.err_code;
            *out = result.value;
            return 0;
        }
        if (tag == V_BSTR && !isfinite(n)) {
            struct ExpectedVbaVariant result = vbvrt_scalar_numeric_bstr(
                vbvrt_nonfinite_text(vbvrt_double_bits(n))
            );
            if (result.err_code) return result.err_code;
            *out = result.value;
            return 0;
        }
        if (tag == V_R4 || tag == V_R8) {
            if (signaling) return 6;
            if (tag == V_R4 && isfinite(n) && fabs(n) > FLT_MAX) return 6;
            VbaVariant result = {.vt = tag};
            if (tag == V_R4) {
                result.value.r4 = (float)n;
            } else {
                result.value.r8 = n;
            }
            *out = result;
            return 0;
        }
        if (tag == V_DATE) {
            if (signaling && source_tag == V_R8) return 6;
            if (!isnan(n) && !vbvrt_date_valid(n)) return 13;
            *out = (VbaVariant){.vt = V_DATE, .value.r8 = n};
            return 0;
        }
        if (!isfinite(n)) return 6;
    }
    if (source_tag == tag) return scalar_copy(out, &v);

    /* Boolean-to-Byte is the exception to True's numeric -1 representation
       (MS-VBAL 5.5.1.2.2). Apply it to explicit, Let and ByRef coercions alike. */
    if (source_tag == V_BOOL && tag == V_UI1) {
        *out = (VbaVariant) {
            .vt = V_UI1,
            .value.byte = v.value.boolean ? 255 : 0
        };
        return 0;
    }
    if (compatible && source_tag == V_I8 && tag == V_CY) {
        int64_t n = vbv_longlong_to_currency_unchecked(v.value.i8);
        *out = (VbaVariant) { .vt = V_CY, .value.i8 = n };
        return 0;
    }
    if (tag == V_I8) {
        int64_t n = 0;
        error = vbvrt_scalar_to_longlong(&n, &v, locale);
        if (error) return error;
        *out = (VbaVariant) { .vt = V_I8, .value.i8 = n };
        return 0;
    }
    if (tag == V_BSTR) return to_string(out, &v, locale);
    if (tag == V_CY) return to_currency(out, &v, locale);
    if (tag == V_DECIMAL) return to_decimal(out, &v, locale);
    if (tag == V_DATE) {
        double n;
        if (v.vt == V_BSTR) {
            VbaString text = { .data = v.value.pointer };
            error = vbv_string_to_date(&n, &text, locale);
            if (error) return error;
        } else {
            VbaVariant number_value;
            error = vbvrt_scalar_convert(&number_value, &v, V_R8, compatible, locale);
            if (error) return error;
            n = number_value.value.r8;
            if (!vbvrt_date_valid(n)) return 6;
        }
        *out = (VbaVariant) { .vt = V_DATE, .value.r8 = n };
        return 0;
    }
    if (v.vt == V_DATE) {
        v.vt = V_R8;
        return vbvrt_scalar_convert(out, &v, tag, compatible, locale);
    }
    if (v.vt == V_DECIMAL) {
        if (tag == V_BOOL) {
            int nonzero = (v.decimal.lo | v.decimal.hi) != 0;
            *out = (VbaVariant) { .vt = V_BOOL, .value.boolean = nonzero ? -1 : 0 };
            return 0;
        }
        if (tag == V_R4) {
            struct ExpectedSingle result = vbvrt_decimal_to_single(&v.decimal);
            if (result.err_code) return result.err_code;
            *out = (VbaVariant) { .vt = V_R4, .value.r4 = result.value };
            return 0;
        }
        if (tag == V_R8) {
            struct ExpectedDouble result = vbvrt_decimal_to_double(&v.decimal);
            if (result.err_code) return result.err_code;
            *out = (VbaVariant) { .vt = V_R8, .value.r8 = result.value };
            return 0;
        }
        struct ExpectedInt64 result;
        if (tag == V_UI1) {
            result = vbvrt_decimal_to_byte(&v.decimal);
        } else if (tag == V_I2) {
            result = vbvrt_decimal_to_integer(&v.decimal);
        } else if (tag == V_I4) {
            result = vbvrt_decimal_to_long(&v.decimal);
        } else {
            return 13;
        }
        if (result.err_code) return result.err_code;
        return integer_result(out, result.value, tag);
    }
    if (v.vt == V_I8 || v.vt == V_CY) {
        VbaVariant result = { .vt = tag };
        if (tag == V_BOOL) {
            result.value.boolean = v.value.i8 != 0 ? -1 : 0;
        } else if (tag == V_R4) {
            result.value.r4 = v.vt == V_CY ?
                vbv_currency_to_single(v.value.i8)
            :
                (float)v.value.i8;
        } else if (tag == V_R8) {
            result.value.r8 = v.vt == V_CY ?
                vbv_currency_to_double(v.value.i8)
            :
                (double)v.value.i8;
        } else {
            int64_t n = v.vt == V_CY ?
                vbv_currency_to_longlong(v.value.i8)
            :
                v.value.i8;
            return integer_result(out, n, tag);
        }
        *out = result;
        return 0;
    }
    if (v.vt == V_BSTR) {
        VbaString text = { .data = v.value.pointer };
        VbaVariant result = { .vt = tag };
        switch (tag) {
        case V_UI1:
            error = vbv_string_to_byte(
                &result.value.byte, &text, locale
            );
            break;
        case V_I2:
            error = vbv_string_to_integer(
                &result.value.i2, &text, locale
            );
            break;
        case V_I4:
            error = vbv_string_to_long(
                &result.value.i4, &text, locale
            );
            break;
        case V_R4:
            error = vbv_string_to_single(
                &result.value.r4, &text, locale
            );
            break;
        case V_R8:
            error = vbv_string_to_double(
                &result.value.r8, &text, locale
            );
            break;
        case V_BOOL:
            error = vbv_string_to_boolean(
                &result.value.boolean, &text, locale
            );
            break;
        default:
            return 13;
        }
        if (error) return error;
        *out = result;
        return 0;
    }
#ifdef _WIN32
    /* Every String source/destination has already used our layer 00 workers.
       Keep the remaining Automation fallback strictly numeric. */
    if (v.vt == V_BSTR || tag == V_BSTR) return 13;
    VbaVariant result = {0};
    error = hresult(
        VariantChangeType(
            (VARIANT*)&result, (VARIANT*)&v, VARIANT_ALPHABOOL, tag
        )
    );
    if (error) return error;
    *out = result;
    return 0;
#else
    double n;
    error = number(&v, &n);
    if (error) return error;
    if (tag != V_BOOL && !isfinite(n)) return 6;
    VbaVariant result = { .vt = tag };
    if (tag == V_BOOL) {
        result.value.boolean = n != 0 ? -1 : 0;
    } else if (tag == V_R8) {
        result.value.r8 = n;
    } else if (tag == V_R4) {
        if (fabs(n) > FLT_MAX) return 6;
        result.value.r4 = (float)n;
    } else {
        double rounded = vbvrt_round_to_even(n);
        if (rounded < INT32_MIN || rounded > INT32_MAX) return 6;
        return integer_result(out, (int64_t)rounded, tag);
    }
    *out = result;
    return 0;
#endif
}

int vbvrt_scalar_convert_number(
    VbaVariant *out, const VbaVariant *source, uint16_t tag
) {
    if (!vbvrt_scalar_tag(source->vt) || source->vt == V_BSTR) return 13;
    switch (tag) {
    case V_EMPTY: case V_BOOL: case V_UI1: case V_I2: case V_I4: case V_I8:
    case V_R4: case V_R8: case V_CY: case V_DATE: case V_DECIMAL:
        break;
    default:
        return 13;
    }
    return vbvrt_scalar_convert(out, source, tag, 0, &vbv_locale_iso);
}

static int32_t scalar_to(
    void *out, const VbaVariant *source, int32_t tag, int compatible,
    const VbaLocale *locale
) {
    VbaVariant value = {0};
    int error = vbvrt_scalar_convert(
        &value, source, (uint16_t)tag, compatible, locale
    );
    if (error) return error;
    if (tag == V_BSTR) {
        VbaString result = {.data = value.value.pointer};
        *(VbaString *)out = result;
        return 0;
    }
    if (tag==V_UI1) memcpy(out,&value.value.byte,1);
    else if (tag==V_BOOL || tag==V_I2) memcpy(out,&value.value.i2,2);
    else if (tag==V_I4) memcpy(out,&value.value.i4,4);
    else if (tag==V_R4) memcpy(out,&value.value.r4,4);
    else if (tag==V_I8 || tag==V_R8 || tag==V_DATE || tag==V_CY) memcpy(out,&value.value.r8,8);
    else if (tag==V_DECIMAL) {memcpy(out,&value.decimal,16);memset(out,0,2);}
    else error=13;
    scalar_clear(&value);
    return error;
}

int32_t vbvrt_scalar_convert_explicit(
    void *out, const VbaVariant *source, int32_t tag, int compatible,
    const VbaLocale *locale
) {
    switch(tag) {
    case V_UI1: case V_I2: case V_I4: case V_BOOL: case V_R4: case V_R8: case V_CY: case V_DATE: case V_BSTR: break;
    default: return 13;
    }
    struct ExpectedVbaVariant read = vbvrt_scalar_borrow_resolve_ref(source);
    if (read.err_code) return read.err_code;
    VbaVariant value = read.value;
    /* VBA CStr preserves floating negative zero; Wine's VariantChangeType
       drops the sign. Keep the measured text independent of that host quirk. */
    if (
        tag == V_BSTR &&
        ((value.vt == V_R4 && value.value.r4 == 0 && signbit(value.value.r4)) ||
         (value.vt == V_R8 && value.value.r8 == 0 && signbit(value.value.r8)))
    ) {
        VbaStringView view = { 2, (const uint16_t *)u"-0" };
        return vbvrt_string_from_view(out, &view);
    }
    if(value.vt==V_ERROR) {
        value.value.error = vbvrt_error_code(value.value.error);
        if(tag==V_DATE)return 13;
        if(tag==V_BSTR) {
            char text[32];
            int length=snprintf(text,sizeof(text),"Error %ld",(long)value.value.error);
            uint16_t units[32];
            for(int i=0;i<length;i++) units[i]=(unsigned char)text[i];
            VbaStringView view={(uint32_t)length,units};
            return vbvrt_string_from_view(out,&view);
        }
        value.vt=V_I4; // The signed Long error code is explicitly converted.
    }
    return scalar_to(out, &value, tag, compatible, locale);
}

int32_t vbvrt_scalar_assign_float(
    void *out, const VbaVariant *source, uint16_t tag, const VbaLocale *locale
) {
    if (tag != V_R4 && tag != V_R8 && tag != V_DATE) return 13;
    struct ExpectedVbaVariant read = vbvrt_scalar_borrow_resolve_ref(source);
    if (read.err_code) return read.err_code;
    VbaVariant v = read.value;
    VbaVariant result = {0};
    int error = vbvrt_scalar_convert(&result, &v, tag, 0, locale);
    if (error) {
        if (error != 6 || (v.vt != V_R4 && v.vt != V_R8)) return error;
        int signaling = v.vt == V_R4 ?
            vbvrt_single_signaling(v.value.r4)
        :
            vbvrt_double_signaling(v.value.r8);
        if (!signaling || (v.vt == V_R8 && tag == V_R4)) return error;
        result.vt = tag;
        if (v.vt == V_R4) {
            uint32_t bits = vbvrt_single_bits(v.value.r4) | UINT32_C(0x00400000);
            float quiet;
            memcpy(&quiet, &bits, sizeof(quiet));
            if (tag == V_R4) {
                result.value.r4 = quiet;
            } else {
                result.value.r8 = quiet;
            }
        } else {
            uint64_t bits = vbvrt_double_bits(v.value.r8) | UINT64_C(0x0008000000000000);
            memcpy(&result.value.r8, &bits, sizeof(bits));
        }
    }
    if (tag == V_R4) {
        memcpy(out, &result.value.r4, sizeof(float));
    } else {
        memcpy(out, &result.value.r8, sizeof(double));
    }
    return error;
}

int vbvrt_scalar_assign_typed_float(
    void *out, const VbaVariant *source, uint16_t tag
) {
    int signaling;
    double n;
    if (source->vt == V_R4) {
        uint32_t bits = vbvrt_single_bits(source->value.r4);
        signaling = vbvrt_single_signaling(source->value.r4);
        if (signaling) bits |= UINT32_C(0x00400000);
        float v;
        memcpy(&v, &bits, sizeof(v));
        n = v;
    } else if (source->vt == V_R8) {
        uint64_t bits = vbvrt_double_bits(source->value.r8);
        signaling = vbvrt_double_signaling(source->value.r8);
        if (signaling) bits |= UINT64_C(0x0008000000000000);
        memcpy(&n, &bits, sizeof(n));
    } else {
        return 13;
    }
    if (tag == V_DATE) {
        if (!(n > -657435 && n < 2958466)) return 6;
        memcpy(out, &n, sizeof(n));
    } else if (tag == V_R4) {
        float v = (float)n;
        memcpy(out, &v, sizeof(v));
        if (isfinite(n) && fabs(n) > FLT_MAX) return 6;
    } else if (tag == V_R8) {
        memcpy(out, &n, sizeof(n));
    } else {
        return 13;
    }
    return signaling ? 6 : 0;
}
