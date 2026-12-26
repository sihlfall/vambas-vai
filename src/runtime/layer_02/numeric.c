#include "numeric.h"
#include "internal.h"
#include "wide.h"
#include "../layer_01/scalar_internal.h"
#include "../layer_00/numeric_text.h"
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <limits.h>
#include <float.h>

int32_t vbv_numeric_unary(
    VbaVariant *out, const VbaVariant *source, int32_t operation, const VbaLocale *conversion_locale
) {
    if (operation < VBA_NUMERIC_ABS || operation > VBA_NUMERIC_FIX) return 5;
    VbaVariant owner = {0};
    int error = vbvrt_object_operand(&owner, &source, conversion_locale);
    if (!error) {
        struct ExpectedVbaVariant result = vbvrt_scalar_unary(source, operation, conversion_locale);
        error = result.err_code;
        if (!error) *out = result.value;
    }
    vbv_variant_clear(&owner);
    return error;
}

int32_t vbv_round(
    VbaVariant *out, const VbaVariant *source, const VbaVariant *digits,
    const VbaLocale *conversion_locale
) {
    int32_t places = 0;
    int error = vbv_variant_to(&places, digits, V_I4, conversion_locale);
    if (error) return error;
    if (places < 0 || places > 28) return 5;
    VbaVariant owner = {0};
    error = vbvrt_object_operand(&owner, &source, conversion_locale);
    if (!error) {
        struct ExpectedVbaVariant result = vbvrt_scalar_round(source, places, conversion_locale);
        error = result.err_code;
        if (!error) *out = result.value;
    }
    vbv_variant_clear(&owner);
    return error;
}

/* Only Str's fixed-point formatting needs this adapter. Numeric operations
   use their own typed paths; String and floating operands are handled below. */
static int str_fixed_format(char *out, const VbaVariant *v) {
    NumericDecimal d = {0};
    int64_t n = 0;
    switch (v->vt) {
    case V_DECIMAL:
        d.magnitude = vbvrt_nb_u64(v->decimal.lo);
        d.magnitude.w[2] = v->decimal.hi;
        d.scale = v->decimal.scale;
        d.negative = v->decimal.sign != 0;
        break;
    case V_CY:
        n = v->value.i8;
        d.scale = 4;
        break;
    case V_EMPTY:
        break;
    case V_UI1:
        n = v->value.byte;
        break;
    case V_BOOL:
        n = v->value.boolean ? -1 : 0;
        break;
    case V_I2:
        n = v->value.i2;
        break;
    case V_I4:
        n = v->value.i4;
        break;
    case V_I8:
        n = v->value.i8;
        break;
    default:
        return 13;
    }
    if (v->vt != V_DECIMAL) {
        d.negative = n < 0;
        d.magnitude = vbvrt_nb_u64(n < 0 ? UINT64_C(0) - (uint64_t)n : (uint64_t)n);
    }
    vbvrt_numeric_format(out, d);
    return 0;
}

/* Numeric text functions share fixed-point formatting with coercion, while
   keeping their own sign, radix, Null and explicit Error/Date contracts.
   `typed` is set when the argument is a typed scalar instead of a Variant. */
static int str_format(
    VbaVariant *out, const VbaVariant *source, int typed,
    const VbaLocale *conversion_locale
) {
    VbaVariant value = *source;
    /* Str(True) is "True" in every region, the text of CStr (2026-12-18). */
    if (value.vt == V_BOOL) return vbvrt_convert(out, &value, V_BSTR, conversion_locale);
    char text[160], body[128];
    if (value.vt == V_ERROR) {
        snprintf(text, sizeof(text), "Error %ld", (long)vbvrt_error_code(value.value.error));
    } else if (value.vt == V_DATE) {
        if (!vbvrt_date_valid(value.value.r8)) return 6;
        /* A typed Date gets the sign space of a positive number, a Variant
           Date does not (2026-12-18). UNSURE: negative typed Dates are
           assumed to get no space; they have not been measured. */
        size_t prefix = typed && value.value.r8 >= 0;
        int length = vbvrt_date_format(NULL, value.value.r8, conversion_locale);
        uint16_t *units = vbvrt_bstr_alloc(NULL, (uint32_t)(length + prefix));
        if (!units) return 14;
        if (prefix) units[0] = ' ';
        vbvrt_date_format(units + prefix, value.value.r8, conversion_locale);
        *out = (VbaVariant) { .vt = V_BSTR, .value.pointer = units };
        return 0;
    } else {
        if (value.vt == V_BSTR) {
            VbaVariant converted = {0};
            int error = vbvrt_convert(&converted, &value, V_R8, conversion_locale);
            if (error) return error;
            value = converted;
        }
        int negative;
        if (value.vt == V_R4 || value.vt == V_R8) {
            double number = value.vt == V_R4 ? value.value.r4 : value.value.r8;
            if (!isfinite(number)) return 6;
            if (number == 0) number = 0;
            negative = number < 0;
            vbvrt_float_text(body, number, value.vt == V_R4 ? 7 : 15);
            for (char *p = body; *p; p++) {
                if (*p == 'e') *p = 'E';
            }
        } else {
            int error = str_fixed_format(body, &value);
            if (error) return error;
            negative = body[0] == '-';
        }
        char *digits = body;
        if (!negative && digits[0] == '0' && digits[1] == '.') {
            digits++;
        } else if (negative && digits[0] == '-' && digits[1] == '0' && digits[2] == '.') {
            memmove(digits + 1, digits + 2, strlen(digits + 2) + 1);
        }
        size_t length = strlen(digits), prefix = negative ? 0 : 1;
        if (prefix) text[0] = ' ';
        memcpy(text + prefix, digits, length + 1);
    }
    struct ExpectedVbaVariant result = vbvrt_scalar_numeric_bstr(text);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}
static int numeric_text_format(
    VbaVariant *out, const VbaVariant *source, int operation, int compatible,
    int typed, const VbaLocale *conversion_locale
) {
    if (operation == VBA_TEXT_STR) return str_format(out, source, typed, conversion_locale);
    if(source->vt==V_ERROR)return 13;
    if(source->vt==V_DATE && !vbvrt_date_valid(source->value.r8))return 6;
    if ((source->vt == V_R4 && !isfinite(source->value.r4)) ||
        (source->vt == V_R8 && !isfinite(source->value.r8))
    ) {
        return 6;
    }
    uint64_t bits;
    if (source->vt == V_CY && operation == VBA_TEXT_HEX) {
        int64_t n = vbv_currency_to_longlong(source->value.i8);
        if (compatible && (n < INT32_MIN || n > INT32_MAX)) {
            n = vbvrt_currency_to_longlong_oleaut32(source->value.i8);
        }
        bits = (uint64_t)n;
    } else if (source->vt == V_I8) {
        bits = (uint64_t)source->value.i8;
    } else {
        int32_t value = 0;
        int error = vbv_variant_to(&value, source, V_I4, conversion_locale);
        if (error) return error;
        int narrow = source->vt == V_I2 || source->vt == V_BOOL;
        bits = narrow ? (uint16_t)value : (uint32_t)value;
    }
    unsigned shift = operation == VBA_TEXT_HEX ? 4 : 3;
    unsigned mask = (1u << shift) - 1;
    char text[23];
    unsigned at = sizeof(text) - 1;
    text[at] = 0;
    do {
        unsigned digit = (unsigned)(bits & mask);
        text[--at] = (char)(digit < 10 ? '0' + digit : 'A' + digit - 10);
        bits >>= shift;
    } while (bits);
    struct ExpectedVbaVariant result = vbvrt_scalar_numeric_bstr(text + at);
    if (result.err_code) return result.err_code;
    *out = result.value;
    return 0;
}
static int32_t numeric_text(
    void *out, const VbaVariant *source, int32_t operation, int32_t dollar,
    int compatible, const VbaLocale *conversion_locale
) {
    if(operation<VBA_TEXT_HEX || operation>VBA_TEXT_STR || (dollar!=0 && dollar!=1))return 5;
    VbaVariant owner={0},value={0},result={0};int error=vbvrt_object_operand(&owner,&source, conversion_locale);
    if(!error)error=vbvrt_borrow(&value,source);
    if(!error && value.vt==V_NULL){if(dollar)error=94;else result.vt=V_NULL;}
    else if (!error) error = numeric_text_format(&result, &value, operation, compatible, 0, conversion_locale);
    vbv_variant_clear(&owner);
    if(!error) {
        if(dollar)error=vbv_variant_to(out,&result,V_BSTR, conversion_locale);
        else {*(VbaVariant*)out=result;result=(VbaVariant){0};}
    }
    vbv_variant_clear(&result);return error;
}
static int32_t numeric_text_value(
    VbaString *out, int64_t integral, double floating, int32_t tag,
    int32_t operation, int compatible, const VbaLocale *conversion_locale
) {
    if(operation<VBA_TEXT_HEX || operation>VBA_TEXT_STR)return 5;
    VbaVariant value={.vt=(uint16_t)tag},result={0};
    switch(tag) {
    case V_BOOL:value.value.boolean=(int16_t)integral;break;
    case V_UI1:value.value.byte=(uint8_t)integral;break;
    case V_I2:value.value.i2=(int16_t)integral;break;
    case V_I4:value.value.i4=(int32_t)integral;break;
    case V_CY:case V_I8:value.value.i8=integral;break;
    case V_R4:value.value.r4=(float)floating;break;
    case V_R8:case V_DATE:value.value.r8=floating;break;
    default:return 13;
    }
    int error = numeric_text_format(&result, &value, operation, compatible, 1, conversion_locale);
    if(!error)error=vbv_variant_to(out,&result,V_BSTR, conversion_locale);
    vbv_variant_clear(&result);return error;
}

int32_t vbv_numeric_text(
    void *out, const VbaVariant *source, int32_t operation, int32_t dollar,
    const VbaLocale *conversion_locale
) {
    return numeric_text(out, source, operation, dollar, 0, conversion_locale);
}

int32_t vbv_numeric_text_compatible(
    void *out, const VbaVariant *source, int32_t operation, int32_t dollar,
    const VbaLocale *conversion_locale
) {
    return numeric_text(out, source, operation, dollar, 1, conversion_locale);
}

int32_t vbv_numeric_text_value(
    VbaString *out, int64_t integral, double floating, int32_t tag, int32_t operation,
    const VbaLocale *conversion_locale
) {
    return numeric_text_value(out, integral, floating, tag, operation, 0, conversion_locale);
}

int32_t vbv_numeric_text_value_compatible(
    VbaString *out, int64_t integral, double floating, int32_t tag, int32_t operation,
    const VbaLocale *conversion_locale
) {
    return numeric_text_value(out, integral, floating, tag, operation, 1, conversion_locale);
}

typedef struct {const VbaString *source;int length,at;} ValReader;
static uint16_t val_peek(ValReader *r) {
    while(r->at<r->length) {
        uint16_t c=vbvrt_unit(r->source,r->at);
        if(c!=' ' && c!='\t' && c!='\r' && c!='\n')return c;
        r->at++;
    }
    return 0;
}
static int val_digit(uint16_t c,int base) {
    int n=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;
    return n>=0 && n<base?n:-1;
}
static int val_suffix(double *out,double number,uint16_t suffix, const VbaLocale *conversion_locale) {
    if(suffix=='%' || suffix=='&') {
        if(trunc(number)!=number)return 13;
        double low=suffix=='%'?INT16_MIN:INT32_MIN,high=suffix=='%'?INT16_MAX:INT32_MAX;
        if(number<low || number>high)return 6;
    } else if(suffix=='!') {
        if(fabs(number)>FLT_MAX)return 6;number=(float)number;
    } else if(suffix=='@') {
        VbaVariant value={.vt=V_R8,.value.r8=number};int64_t currency=0;
        int error=vbv_variant_to(&currency,&value,V_CY, conversion_locale);if(error)return error;
        number=vbv_currency_to_double(currency);
    }
    *out=number;return 0;
}
int32_t vbv_val(double *out,const VbaString *source, const VbaLocale *conversion_locale) {
    ValReader r={source,vbvrt_slen(source),0};uint16_t c=val_peek(&r);
    char text[1025];int used=0;
    if(c=='+' || c=='-'){text[used++]=(char)c;r.at++;c=val_peek(&r);}
    /* A sign ends the number before a radix prefix: Val("-&H10") is 0
       (2026-12-18). UNSURE: "+&H10" is assumed to behave the same. */
    if (c == '&' && !used) {
        r.at++;c=val_peek(&r);int base=c=='h'||c=='H'?16:c=='o'||c=='O'?8:0;
        if(!base){*out=0;return 0;}r.at++;
        uint32_t bits=0;int digits=0,overflow=0,digit;
        while((digit=val_digit(val_peek(&r),base))>=0) {
            if(bits>(UINT32_MAX-(unsigned)digit)/(unsigned)base)overflow=1;
            bits=bits*(unsigned)base+(unsigned)digit;digits++;r.at++;
        }
        if(!digits){*out=0;return 0;}if(overflow)return 6;
        uint16_t suffix=val_peek(&r);int wide=suffix=='&' || bits>UINT16_MAX;
        if(suffix=='%' && bits>UINT16_MAX)return 6;
        double number=wide?(double)((int64_t)bits-(bits>INT32_MAX?INT64_C(4294967296):0)):
                           (double)((int64_t)bits-(bits>INT16_MAX?INT64_C(65536):0));
        return val_suffix(out,number,suffix, conversion_locale);
    }
    int digits=0,point=0;
    while(((c=val_peek(&r))>='0' && c<='9') || (c=='.' && !point)) {
        if(used==1024)return 6;
        text[used++]=(char)c;r.at++;if(c=='.')point=1;else digits++;
    }
    if(!digits){*out=0;return 0;}
    c=val_peek(&r);
    if(c=='e' || c=='E' || c=='d' || c=='D') {
        ValReader before=r;int saved=used;if(used==1024)return 6;text[used++]='e';r.at++;c=val_peek(&r);
        if(c=='+' || c=='-'){if(used==1024)return 6;text[used++]=(char)c;r.at++;}
        int exponent_digits=0;
        while((c=val_peek(&r))>='0' && c<='9') {if(used==1024)return 6;text[used++]=(char)c;r.at++;exponent_digits++;}
        if(!exponent_digits){r=before;used=saved;}
    }
    uint16_t units[1025];
    for (int i = 0; i < used; i++) units[i] = (unsigned char)text[i];
    double number;
    int error = vbvrt_parse_double_universal(&number, units, (size_t)used);
    if (error) return error;
    return val_suffix(out,number,val_peek(&r), conversion_locale);
}
