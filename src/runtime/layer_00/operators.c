#include "operators.h"
#include "floating.h"
#include <math.h>

enum { LIKE_CHAR, LIKE_EMPTY, LIKE_STAR };

static uint16_t like_unit(uint16_t unit, VbaSearchMode mode) {
    /* Range bounds are not expanded. */
    if (mode == VBA_SEARCH_TEXT) mode = VBA_SEARCH_CASE;
    VbaStringView text = {1, &unit};
    VbaSearchCursor cursor = {&text, 0, 0};
    return vbvrt_search_next(&cursor, mode);
}

/* Matches one pattern unit and advances the text over it: `ß` consumes `ss`. */
static int like_literal(
    VbaSearchCursor *text, const VbaStringView *pattern, uint32_t at, VbaSearchMode mode
) {
    VbaSearchCursor a = *text, b = {pattern, at, 0};
    do {
        if (vbvrt_search_done(&a)) return 0;
        if (vbvrt_search_next(&a, mode) != vbvrt_search_next(&b, mode)) return 0;
    } while (b.second);
    *text = a;
    return 1;
}

/* Decode only the next pattern element and advance text over a match. Descending
   ranges and interior hyphens outside a range are invalid. At the end of the text
   only the element itself is decoded. In Text mode `?` consumes a whole `ß`,
   while a range consumes one of its two letters. */
static int like_element(
    VbaSearchCursor *text, const VbaStringView *pattern, uint32_t at,
    VbaSearchMode mode, uint32_t *next, int *kind, int *matched
) {
    const uint16_t *p = pattern->data;
    uint32_t count = pattern->length;
    int done = vbvrt_search_done(text);
    VbaSearchCursor after = {text->text, text->at + 1, 0};
    uint16_t c = p[at++];
    *kind = LIKE_CHAR;
    *matched = 0;
    *next = at;
    if (c == '*') {
        *kind = LIKE_STAR;
        return 0;
    }
    if (c == '?' || c == '#') {
        if (done) return 0;
        uint16_t ch = text->text->data[text->at];
        /* Fullwidth digits match in both modes; other digits do not. */
        *matched = c == '?' || (ch >= '0' && ch <= '9') || (ch >= 0xFF10 && ch <= 0xFF19);
        if (*matched) *text = after;
        return 0;
    }
    if (c != '[') {
        *matched = like_literal(text, pattern, at - 1, mode);
        return 0;
    }
    int negated = at < count && p[at] == '!';
    if (negated) at++;
    uint32_t first = at;
    if (at < count && p[at] == ']') {
        if (negated) {
            *matched = !done;
            if (*matched) *text = after;
        } else {
            *kind = LIKE_EMPTY;
        }
        *next = at + 1;
        return 0;
    }
    VbaSearchCursor found = *text, one = *text;
    uint16_t unit = done ? 0 : vbvrt_search_next(&one, mode);
    while (at < count && p[at] != ']') {
        uint32_t lo = at++, hi = lo;
        if (p[lo] == '-') {
            if (lo != first && !(at < count && p[at] == ']')) return 93;
        } else if (at + 1 < count && p[at] == '-' && p[at + 1] != ']') {
            hi = at + 1;
            at += 2;
            if (p[hi] == '-' || like_unit(p[lo], mode) > like_unit(p[hi], mode)) return 93;
        }
        /* The first matching entry decides how much text is consumed. */
        if (done || *matched) continue;
        if (like_literal(&found, pattern, lo, mode) || like_literal(&found, pattern, hi, mode)) {
            *matched = 1;
        } else if (unit >= like_unit(p[lo], mode) && unit <= like_unit(p[hi], mode)) {
            *matched = 1;
            found = one;
        }
    }
    if (at == count) return 93;
    if (negated && !done) {
        *matched = !*matched;
        found = after;
    }
    if (*matched) *text = found;
    *next = at + 1;
    return 0;
}

int vbvrt_like_pattern(
    const uint16_t *s, uint32_t length, const uint16_t *p, uint32_t count,
    VbaSearchMode mode, int *result
) {
    VbaStringView text = {length, s}, pattern = {count, p};
    VbaSearchCursor at = {&text, 0, 0}, retry = at;
    uint32_t j = 0, star = 0;
    int have_star = 0, validated = 0;
    for (;;) {
        int done = vbvrt_search_done(&at);
        if (j == count) {
            if (done) {
                *result = 1;
                return 0;
            }
        } else {
            /* Empty lists consume no input. A reached * validates its entire
               suffix even when the source is exhausted (MS-VBAL 5.6.9.6). */
            if (p[j] == '[' && j + 1 < count && p[j + 1] == ']') {
                j += 2;
                continue;
            }
            uint32_t next;
            int kind, matched;
            if (p[j] == '*') {
                if (!validated) {
                    VbaSearchCursor end = {&text, length, 0};
                    for (uint32_t k = j; k < count; k = next) {
                        int error = like_element(
                            &end, &pattern, k, mode, &next, &kind, &matched
                        );
                        if (error) return error;
                    }
                    validated = 1;
                }
                have_star = 1;
                star = ++j;
                retry = at;
                continue;
            }
            if (!done) {
                int error = like_element(&at, &pattern, j, mode, &next, &kind, &matched);
                if (error) return error;
                if (matched) {
                    j = next;
                    continue;
                }
            }
        }
        if (!have_star || vbvrt_search_done(&retry)) {
            *result = 0;
            return 0;
        }
        vbvrt_search_next(&retry, mode);
        at = retry;
        j = star;
    }
}

int32_t vbv_power(double *out, double base, double exponent) {
    if (!isfinite(base) || !isfinite(exponent)) return 6;
    if (
        (base == 0 && exponent < 0) ||
        (base < 0 && trunc(exponent) != exponent)
    ) return 5;
    double result = pow(base, exponent);
    /* Classify the binary64 encoding after the x87 return has rounded to
       Double; its extended register can still hold a finite 2^1024. */
    if (
        (vbvrt_double_bits(result) & UINT64_C(0x7ff0000000000000)) ==
        UINT64_C(0x7ff0000000000000)
    ) return 6;
    *out = result;
    return 0;
}

static int32_t string_like(
    int16_t *out, const VbaString *text, const VbaString *pattern,
    VbaSearchMode mode
) {
    int matched = 0;
    int32_t error = vbvrt_like_pattern(
        text->data, vbvrt_bstr_len(text->data),
        pattern->data, vbvrt_bstr_len(pattern->data),
        mode, &matched
    );
    if (error) return error;
    *out = matched ? -1 : 0;
    return 0;
}

int32_t vbv_string_like(
    int16_t *out, const VbaString *text, const VbaString *pattern
) {
    return string_like(out, text, pattern, VBA_SEARCH_BINARY);
}

int32_t vbv_string_like_text(
    int16_t *out, const VbaString *text, const VbaString *pattern,
    const VbaLocale *locale
) {
    VbaSearchMode mode;
    int32_t error = vbvrt_search_mode(&mode, 1, locale);
    if (error) return error;
    return string_like(out, text, pattern, mode);
}
