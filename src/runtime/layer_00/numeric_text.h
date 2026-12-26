#ifndef VBA_LAYER_00_NUMERIC_TEXT_H
#define VBA_LAYER_00_NUMERIC_TEXT_H
#include "decimal_type.h"
#include "locale.h"

/* Portable fixed-point coercions, rounding and comparisons. Decimal
   coefficients never pass through Double. Binary Decimal arithmetic uses
   decimal_type.c; eight 32-bit limbs remain for parsing and scale alignment. */
typedef struct { uint32_t w[8]; } NumericBig;
typedef struct { NumericBig magnitude; int scale, negative; } NumericDecimal;
static inline int nb_compare(NumericBig a,NumericBig b) {
    for(int i=7;i>=0;i--) if(a.w[i]!=b.w[i]) return a.w[i]<b.w[i]?-1:1;
    return 0;
}
static inline int vbvrt_nb_zero(NumericBig a) { NumericBig zero={0};return !nb_compare(a,zero); }
static inline NumericBig vbvrt_nb_u64(uint64_t n) { NumericBig a={{(uint32_t)n,(uint32_t)(n>>32)}};return a; }
static inline int vbvrt_nb_mul_small(NumericBig *a,uint32_t n) {
    uint64_t carry=0;
    for(int i=0;i<8;i++){uint64_t v=(uint64_t)a->w[i]*n+carry;a->w[i]=(uint32_t)v;carry=v>>32;}
    return carry!=0;
}
static inline uint32_t vbvrt_nb_div_small(NumericBig *a, uint32_t n) {
    uint64_t rem = 0;
    for (int i = 7; i >= 0; i--) {
        uint64_t v = (rem << 32) | a->w[i];
        a->w[i] = (uint32_t)(v / n);
        rem = v % n;
    }
    return (uint32_t)rem;
}
static inline NumericBig vbvrt_nb_add(NumericBig a,NumericBig b) {
    uint64_t carry=0;
    for(int i=0;i<8;i++){uint64_t v=(uint64_t)a.w[i]+b.w[i]+carry;a.w[i]=(uint32_t)v;carry=v>>32;}
    return a;
}
static inline int nb_fits96(NumericBig a) {return !(a.w[3]|a.w[4]|a.w[5]|a.w[6]|a.w[7]);}
static inline int vbvrt_nb_fits64(NumericBig a) {return nb_fits96(a) && !a.w[2];}
static inline uint64_t vbvrt_nb_low64(NumericBig a) {return ((uint64_t)a.w[1]<<32)|a.w[0];}
static inline NumericBig vbvrt_nb_round_scale(NumericBig n,int *scale,int target,int *digit,int *sticky) {
    while(*scale>target){*sticky|=*digit!=0;*digit=(int)vbvrt_nb_div_small(&n,10);--*scale;}
    return n;
}
/* Fixed-point intermediate: magnitude * 10^-scale, with a separate sign.
   Used for parsing and scale alignment before narrowing to Currency/Decimal.
   These are runtime implementation interfaces, outside the compiler ABI.
   Parse and finish leave output untouched on error. vbvrt_numeric_format requires
   a sufficiently sized buffer (existing callers use 100 bytes, scale <= 28).
   vbvrt_date_format requires a validated Date. Pass NULL to count UTF-16
   units first; an output buffer requires that count plus one terminator. */
/* Whitespace around conversion text: ASCII whitespace, NBSP and narrow NBSP.
   OleAut32 accepts all of them at every captured LCID (2026-12-18). Val and
   the file protocols keep their own ASCII rules. */
static inline int vbvrt_conversion_space(uint16_t c) {
    return c == ' ' || (c >= 9 && c <= 13) || c == 0xA0 || c == 0x202F;
}
/* A prepared conversion mantissa, with outer sign/currency affixes removed.
   The source and locale remain borrowed. No allocation or truncation occurs. */
typedef struct {
    const uint16_t *text;
    size_t length;
    const VbaLocale *locale;
    int negative;
} VbaNumericText;
VBA_INTERNAL int vbvrt_numeric_prepare(
    VbaNumericText *out, const uint16_t *text, size_t length,
    const VbaLocale *locale
);
enum { VBA_NUMERIC_GROUP = 0x10000, VBA_NUMERIC_INVALID = 0x10001 };
/* Returns a universal ASCII token, VBA_NUMERIC_GROUP, or the original unit.
   `used` is the number of UTF-16 units consumed. */
VBA_INTERNAL uint32_t vbvrt_numeric_token(
    const uint16_t *text, size_t length, const VbaLocale *locale, size_t *used
);
/* Shared radix syntax for conversion, arithmetic and comparison text. */
VBA_INTERNAL int vbvrt_numeric_is_radix(const uint16_t *text, uint32_t length);
/* Radix digits read at the width of the target type: 16 for Integer, 64 for
   LongLong and 32 for every other type. vbvrt_numeric_radix reads 32 bits. */
VBA_INTERNAL struct ExpectedInt64 vbvrt_numeric_radix_width(
    const uint16_t *text, uint32_t length, int width
);
VBA_INTERNAL struct ExpectedInt64 vbvrt_numeric_radix(
    const uint16_t *text, uint32_t length
);
VBA_INTERNAL int vbvrt_numeric_parse_width(
    NumericDecimal *out, const uint16_t *text, uint32_t length, int radix_bits,
    const VbaLocale *locale
);
VBA_INTERNAL int vbvrt_numeric_parse(
    NumericDecimal *out, const uint16_t *text, uint32_t length,
    const VbaLocale *locale
);
/* Fixed file-protocol syntax, independent of program locales. Keep this
   parser separate when conversion locales acquire their own grammars. */
VBA_INTERNAL int vbvrt_numeric_parse_universal(
    NumericDecimal *out, const uint16_t *text, uint32_t length
);
/* Finish a parsed value (scale >= 0) with ties-to-even integer rounding and
   separate positive/negative limits. Failure preserves the output. */
VBA_INTERNAL int vbvrt_numeric_integer_from_decimal(
    int64_t *out, NumericDecimal value,
    uint64_t positive_limit, uint64_t negative_limit
);
VBA_INTERNAL int vbvrt_numeric_format(char *out, NumericDecimal value);
VBA_INTERNAL int vbvrt_numeric_decimal_finish(
    VbaDecimal *out, NumericDecimal value, int digit, int sticky
);
VBA_INTERNAL int vbvrt_numeric_currency_from_decimal(
    int64_t *out, NumericDecimal value
);
VBA_INTERNAL int vbvrt_date_format(
    uint16_t *out, double value, const VbaLocale *locale
);
/* The first five selectors are the VBA VbDateTimeFormat values. Formatting
   pictures use rounded seconds and may carry into the following day. */
typedef enum {
    VBA_DATE_GENERAL, VBA_DATE_LONG, VBA_DATE_SHORT, VBA_TIME_LONG, VBA_TIME_SHORT,
    VBA_DATE_MEDIUM, VBA_TIME_MEDIUM
} VbaDatePicture;
VBA_INTERNAL int vbvrt_date_round_for_format(double *out, double value);
/* Count or write UTF-16 units without a terminator, using a rounded Date. */
VBA_INTERNAL int vbvrt_date_format_picture(
    uint16_t *out, double value, VbaDatePicture picture, const VbaLocale *locale
);
/* Format's MMM drops the trailing abbreviation period (P7 date pictures). */
VBA_INTERNAL uint32_t vbvrt_format_month_length(const uint16_t *name);
VBA_INTERNAL int vbvrt_date_parse_named(
    double *out, int *clock_failed, const uint16_t *text, uint32_t length,
    const VbaLocale *locale
);
VBA_INTERNAL int vbvrt_date_valid_day(int year, int month, int day);
/* Calendar fields of a validated Date, with the time of day in whole seconds.
   Independent of every locale: file protocols use these fields directly rather
   than parse the text of a conversion whose layout depends on the locale. */
typedef struct {
    int year;
    int month;
    int day;
    int hour;
    int minute;
    int second;
} VbaDateFields;
VBA_INTERNAL VbaDateFields vbvrt_date_fields(double value);
#endif
