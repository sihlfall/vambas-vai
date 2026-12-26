#ifndef VBA_LAYER_00_LOCALE_H
#define VBA_LAYER_00_LOCALE_H
#include "basic.h"
#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__
#include <assert.h>
#endif

/* An immutable conversion locale. Every locale-dependent conversion receives
   one explicitly; no numeric/Boolean conversion reads host locale state.
   The layout is
   part of the runtime ABI: compiler and runtime are rebuilt together. See
   docs/planning/LOCALE_SUPPORT_PLAN.md. */
typedef struct VbaLocale {
    const char *name;
    uint32_t lcid; /* Zero when the locale has no Windows LCID. */
    const uint16_t *decimal_separator;
    const uint16_t *negative_sign;
    const uint16_t *true_text;
    const uint16_t *false_text;
    uint8_t single_digits;
    uint8_t double_digits;
    const uint16_t *group_separator;
    const uint16_t *currency_symbol;
    const uint16_t *currency_decimal_separator;
    const uint16_t *currency_group_separator;
    const char *grouping;
    const char *currency_grouping;
    uint8_t negative_format;
    uint8_t leading_zero;
    uint8_t digits;
    uint8_t currency_positive_format;
    uint8_t currency_negative_format;
    uint8_t currency_digits;
    uint8_t iso;
    const uint16_t *short_date;
    const uint16_t *long_date;
    const uint16_t *time_format;
    const uint16_t *am;
    const uint16_t *pm;
    const uint16_t *months[12];
    const uint16_t *abbreviated_months[12];
    const uint16_t *genitive_months[12];
    const uint16_t *abbreviated_genitive_months[12];
    const uint16_t *days[7];
    const uint16_t *abbreviated_days[7];
    uint8_t first_day_of_week;
    uint8_t first_week_of_year;
    uint16_t two_digit_year_max;
    /* Schema v3 effective Format-family defaults. Collation is compiler data;
       retaining its identity here keeps compile-in/export snapshots complete. */
    const char *collation_locale;
    uint8_t group_digits;
    uint8_t currency_group_digits;
    uint8_t currency_leading_zero;
    uint8_t emulate_vba_week_number_bug;
    const uint16_t *percent_symbol;
    const uint16_t *percent_decimal_separator;
    const uint16_t *percent_group_separator;
    const char *percent_grouping;
    uint8_t percent_group_digits;
    uint8_t percent_leading_zero;
    uint8_t percent_negative_format; /* INEGNUMBER on numeric portion, then symbol. */
    uint8_t percent_digits;
    const uint16_t *medium_date;
    const uint16_t *medium_time;
    const uint16_t *short_time;
    const uint16_t *date_separator;
    const uint16_t *time_separator;
} VbaLocale;

/* The project's own universal locale. */
extern const VbaLocale vbv_locale_iso;
VBA_INTERNAL extern const VbaLocale *const vbvrt_locale_builtins[];
VBA_INTERNAL extern const uint32_t vbvrt_locale_builtin_count;
typedef struct {
    const VbaLocale *fixed;
    const VbaLocale *const *custom;
    uint32_t count;
} VbaLocaleProgram;
/* The compiler supplies a strong definition; standalone runtime users inherit
   the weak empty configuration. No startup call is needed at host entries. */
extern VbaLocaleProgram vbv_locale_program;
/* Embedding hosts may replace the compile-in configuration before execution.
   NULL fixed selects the system slot at host entries. Tables remain borrowed. */
int32_t vbv_locale_configure(
    const VbaLocale *fixed, const VbaLocale *const *custom, uint32_t count
);
const VbaLocale *vbvrt_locale_host(void);

static inline int vbvrt_locale_grouping_valid(const char *grouping, const uint16_t *separator) {
    if (!grouping || !separator) return 0;
    if (grouping[0] == '0') return !grouping[1];
    if (!*separator) return 0;
    for (;;) {
        if (*grouping < '1' || *grouping > '9') return 0;
        grouping++;
        if (!*grouping) return 1;
        if (*grouping++ != ';') return 0;
        if (*grouping == '0') return !grouping[1];
    }
}

/* Empty separators are valid when the grouping definition is disabled. */
static inline int vbvrt_locale_valid(const VbaLocale *locale) {
    int valid = locale && locale->name && *locale->name &&
        locale->single_digits && locale->single_digits <= 17 &&
        locale->double_digits && locale->double_digits <= 17 &&
        locale->decimal_separator && *locale->decimal_separator &&
        locale->negative_sign && *locale->negative_sign &&
        locale->true_text && *locale->true_text &&
        locale->false_text && *locale->false_text &&
        locale->group_separator && locale->currency_symbol && *locale->currency_symbol &&
        locale->currency_decimal_separator && *locale->currency_decimal_separator &&
        vbvrt_locale_grouping_valid(locale->grouping, locale->group_separator) &&
        vbvrt_locale_grouping_valid(locale->currency_grouping, locale->currency_group_separator) &&
        locale->negative_format <= 4 && locale->leading_zero <= 1 && locale->digits <= 9 &&
        locale->currency_positive_format <= 3 && locale->currency_negative_format <= 15 &&
        locale->currency_digits <= 9 && locale->iso <= 1 &&
        locale->short_date && *locale->short_date &&
        locale->long_date && *locale->long_date &&
        locale->time_format && *locale->time_format && locale->am && locale->pm &&
        locale->first_day_of_week <= 6 && locale->first_week_of_year <= 2 &&
        locale->two_digit_year_max >= 99 && locale->two_digit_year_max <= 9999 &&
        locale->collation_locale && *locale->collation_locale &&
        locale->group_digits <= 1 && locale->currency_group_digits <= 1 &&
        locale->currency_leading_zero <= 1 && locale->emulate_vba_week_number_bug <= 1 &&
        locale->percent_symbol && *locale->percent_symbol &&
        locale->percent_decimal_separator && *locale->percent_decimal_separator &&
        vbvrt_locale_grouping_valid(locale->percent_grouping, locale->percent_group_separator) &&
        locale->percent_group_digits <= 1 && locale->percent_leading_zero <= 1 &&
        locale->percent_negative_format <= 4 && locale->percent_digits <= 9 &&
        locale->medium_date && *locale->medium_date &&
        locale->medium_time && *locale->medium_time &&
        locale->short_time && *locale->short_time &&
        locale->date_separator && locale->time_separator;
    if (!valid) return 0;
    for (int i = 0; i < 12; i++) {
        if (!locale->months[i] || !*locale->months[i] ||
            !locale->abbreviated_months[i] || !*locale->abbreviated_months[i] ||
            !locale->genitive_months[i] || !*locale->genitive_months[i] ||
            !locale->abbreviated_genitive_months[i] || !*locale->abbreviated_genitive_months[i]
        ) return 0;
    }
    for (int i = 0; i < 7; i++) {
        if (!locale->days[i] || !*locale->days[i] ||
            !locale->abbreviated_days[i] || !*locale->abbreviated_days[i]
        ) return 0;
    }
    return 1;
}

/* A missing explicit locale is a programming error, including in host adapters. */
static inline const VbaLocale *vbvrt_locale_data(const VbaLocale *locale) {
#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__
    assert(vbvrt_locale_valid(locale));
#elif !defined(NDEBUG)
    /* Freestanding ABI probes have no hosted assertion header. */
    if (!vbvrt_locale_valid(locale)) __builtin_trap();
#endif
    return locale;
}

/* The locale of operations compiled under -locale=system. Compiled code
   loads this pointer at each call site; every VbaLocale it points to is
   immutable. It initially points to vbv_locale_iso. */
extern const VbaLocale *vbv_locale_system;

/* Installs the system locale; incomplete tables return 5. Process-wide and
   unsynchronized: install before running VBA code. */
int32_t vbvrt_locale_install(const VbaLocale *locale);
/* Compiled test-worker entry for the explicit installation API. */
int32_t vbv_locale_install(const VbaLocale *locale);

/* A built-in or compile-in locale by name, ignoring ASCII case. */
const VbaLocale *vbvrt_locale_find(const char *name);

/* Generated executable startup: env reads VAMBAS_LOCALE; Windows os snapshots
   the user region and overrides; the chain ends in a known fixed locale.
   Unknown names report to stderr and
   return 5 before user code. Failure preserves the installed locale/source. */
int32_t vbv_locale_startup(const char *sources);
const char *vbvrt_locale_source(void);
int32_t vbvrt_locale_os_available(void);
/* Whether a locale is startup's snapshot of the Windows user settings. */
VBA_INTERNAL int vbvrt_locale_is_os(const VbaLocale *locale);
#endif
