#ifndef VBA_BUILTINS_H
#define VBA_BUILTINS_H
#include "arrays.h"
#include "control.h"

/* Content-only consumers. Coercion/default-member evaluation finishes before
   borrowing views. Lengths are UTF-16 code units, not bytes. */
int32_t vbv_strcomp_view(VbaVariant*,const VbaStringView*,const VbaStringView*,int32_t);
int32_t vbv_instr_view(
    VbaVariant*, int32_t, const VbaStringView*, const VbaStringView*, int32_t,
    const VbaLocale *conversion_locale
);
int32_t vbv_replace_view(
    VbaString*, const VbaStringView*, const VbaStringView*, const VbaStringView*, int32_t, int32_t,
    int32_t, const VbaLocale *conversion_locale
);
int32_t vbv_split_view(
    VbaArray**, const VbaStringView*, const VbaStringView*, int32_t, int32_t,
    const VbaLocale *conversion_locale
);
/* Input-view overloads retain Variant(String) versus String ($) output selection. */
int32_t vbv_case_view(
    void*, const VbaStringView*, int32_t, int32_t, const VbaLocale *conversion_locale
);
int32_t vbv_asc_view(int16_t*,const VbaStringView*);
int32_t vbv_ascw_view(int16_t*,const VbaStringView*);
int32_t vbv_strreverse_view(VbaString *out, const VbaStringView *source);

/* Fresh output required; failure leaves output untouched. Library arguments
   are value snapshots, never writable aliases. dollar selects String output;
   otherwise string helpers produce an Automation Variant (String or Null). */
int32_t vbv_ascw(int16_t *out,const VbaVariant *source, const VbaLocale *conversion_locale);
/* ANSI character codes: Windows ACP (including DBCS), portable Windows-1252. */
int32_t vbv_asc(int16_t *out,const VbaVariant *source, const VbaLocale *conversion_locale);
int32_t vbv_chr(void *out,const VbaVariant *code,int32_t dollar, const VbaLocale *conversion_locale);
int32_t vbv_strcomp(
    VbaVariant *out, const VbaVariant *left, const VbaVariant *right, const VbaVariant *compare,
    const VbaLocale *conversion_locale
);
int32_t vbv_instr(
    VbaVariant *out, const VbaVariant *start, const VbaVariant *text, const VbaVariant *needle,
    const VbaVariant *compare, const VbaLocale *conversion_locale
);
/* Typed library ABI: borrowed immutable String snapshots and direct Longs.
   Compare values follow vbvrt_search_mode; outputs commit only on success. */
int32_t vbv_instrrev(
    int32_t *out, const VbaString *text, const VbaString *needle, int32_t start,
    int32_t compare, const VbaLocale *conversion_locale
);
int32_t vbv_replace(
    VbaString *out, const VbaString *text, const VbaString *find, const VbaString *replacement,
    int32_t start, int32_t count, int32_t compare, const VbaLocale *conversion_locale
);
int32_t vbv_left(
    void *out, const VbaVariant *source, const VbaVariant *length, int32_t dollar,
    const VbaLocale *conversion_locale
);
/* Mid/Mid$: one-based UTF-16 positions, optional Missing Length, checked Long
   bounds. Mid propagates source Null; Mid$ raises 94. Outputs commit on success. */
int32_t vbv_mid(
    void *out, const VbaVariant *source, const VbaVariant *start, const VbaVariant *length,
    int32_t dollar, const VbaLocale *conversion_locale
);
int32_t vbv_right(
    void *out, const VbaVariant *source, const VbaVariant *length, int32_t dollar,
    const VbaLocale *conversion_locale
);
/* sides: 1 = leading, 2 = trailing, 3 = both; only U+0020 is trimmed. */
int32_t vbv_trim(
    void *out, const VbaVariant *source, int32_t sides, int32_t dollar,
    const VbaLocale *conversion_locale
);
/* VBA's reversible case pairs on all hosts and in every locale.
   upper: 0 = LCase, 1 = UCase. No process locale is read or changed. */
int32_t vbv_case(
    void *out, const VbaVariant *source, int32_t upper, int32_t dollar,
    const VbaLocale *conversion_locale
);
int32_t vbv_space(
    void *out, const VbaVariant *number_value, int32_t dollar, const VbaLocale *conversion_locale
);
int32_t vbv_strreverse(VbaString *out,const VbaVariant *source, const VbaLocale *conversion_locale);
int32_t vbv_string_repeat(
    void *out, const VbaVariant *number_value, const VbaVariant *character, int32_t dollar,
    const VbaLocale *conversion_locale
);
int32_t vbv_split(
    VbaArray **out, const VbaVariant *expression, const VbaVariant *delimiter,
    const VbaVariant *limit, const VbaVariant *compare, const VbaLocale *conversion_locale
);
int32_t vbv_iif(
    VbaVariant *out, const VbaVariant *expression, const VbaVariant *truepart,
    const VbaVariant *falsepart, const VbaLocale *conversion_locale
);
int32_t vbv_partition(
    VbaVariant *out, const VbaVariant *number, const VbaVariant *start, const VbaVariant *stop,
    const VbaVariant *interval, const VbaLocale *conversion_locale
);
int32_t vbv_partition_long(VbaString *out,int32_t number,int32_t start,int32_t stop,int32_t interval);
/* Borrowed pointer lists of eager value snapshots; outputs commit on success. */
int32_t vbv_choose(VbaVariant *out,float index,int32_t count,const VbaVariant *const *choices);
int32_t vbv_switch(
    VbaVariant *out, int32_t count, const VbaVariant *const *expressions,
    const VbaLocale *conversion_locale
);
/* Raw little-endian UTF-16 byte operations, including odd-length byte BSTRs.
   InStrB uses the same binary comparison profile as InStr. */
int32_t vbv_chrb(
    void *out, const VbaVariant *code, int32_t dollar, const VbaLocale *conversion_locale
);
int32_t vbv_ascb(int16_t *out,const VbaVariant *source, const VbaLocale *conversion_locale);
int32_t vbv_instrb(
    VbaVariant *out, const VbaVariant *start, const VbaVariant *text, const VbaVariant *needle,
    const VbaVariant *compare, const VbaLocale *conversion_locale
);
int32_t vbv_midb(
    VbaString *out, const VbaVariant *source, const VbaVariant *start, const VbaVariant *length,
    const VbaLocale *conversion_locale
);
int32_t vbv_strconv(
    VbaVariant *out, const VbaVariant *source, const VbaVariant *conversion, const VbaVariant *lcid,
    const VbaLocale *conversion_locale
);
#endif
