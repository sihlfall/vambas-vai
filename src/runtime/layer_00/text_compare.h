#ifndef VBA_LAYER_00_TEXT_COMPARE_H
#define VBA_LAYER_00_TEXT_COMPARE_H
#include "locale.h"
#include "strings.h"

/* Text-mode comparison on immutable tables, independent of the host. As in VBA,
   case, width, kana type and compatibility variants are ignored and accents
   decide only between otherwise equal texts. The Go reference implementation is
   internal/vbalocale/collation; both use the same CLDR 49 subset with the same
   reviewed deviations. */
typedef struct VbaCollation VbaCollation;

/* Simple case folding and UTF-16 code-unit order, without normalization. */
VBA_INTERNAL extern const VbaCollation vbvrt_collation_iso;

/* The collation a locale declares, or NULL when this build has no data for it.
   There is no fallback to another language or to the host. */
VBA_INTERNAL const VbaCollation *vbvrt_locale_collation(const VbaLocale *locale);

/* Returns -1, 0 or 1. Neither allocates nor fails; text may contain NULs and
   unpaired surrogates. Characters outside the imported data sort after it. */
VBA_INTERNAL int vbvrt_text_compare(
    const VbaStringView *left, const VbaStringView *right,
    const VbaCollation *collation
);

typedef struct {
    uint32_t lcid; /* Compare with NLS, on Windows only. */
    const VbaCollation *collation; /* Without an LCID. */
} VbaTextRule;

/* Resolves a Compare argument other than binary; 1 is the locale's Text mode.
   Named locales use the bundled tables on every host. On Windows, the user's own
   locale and explicit LCIDs use NLS; elsewhere an LCID selects the built-in
   locale. Returns 5 when there is no such comparison. */
VBA_INTERNAL int32_t vbvrt_text_rule(
    VbaTextRule *out, int32_t compare, const VbaLocale *locale
);
/* Stores -1, 0 or 1. */
VBA_INTERNAL int32_t vbvrt_text_order(
    int *out, const VbaStringView *left, const VbaStringView *right,
    const VbaTextRule *rule
);

/* String operators under Option Compare Text. op is =, <>, <, <=, >, >=,
   numbered 1..6. Failure leaves the Boolean destination untouched. */
int32_t vbv_string_compare_text(
    int16_t *out, const VbaStringView *left, const VbaStringView *right,
    int32_t op, const VbaLocale *locale
);
#endif
