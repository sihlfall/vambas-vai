#include "text_search.h"
#include "case_map.h"
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

enum { LCID_INVARIANT = 127 };

static int known_lcid(int32_t lcid) {
    if (
        lcid == LCID_INVARIANT || lcid == VBA_LCID_USER_DEFAULT ||
        lcid == VBA_LCID_SYSTEM_DEFAULT
    ) return 1;
#ifdef _WIN32
    return lcid > 2 && IsValidLocale((LCID)lcid, LCID_SUPPORTED);
#else
    if (lcid <= 2) return 0;
    for (uint32_t i = 0; i < vbvrt_locale_builtin_count; i++) {
        if (vbvrt_locale_builtins[i]->lcid == (uint32_t)lcid) return 1;
    }
    return 0;
#endif
}

int32_t vbvrt_search_mode(
    VbaSearchMode *out, int32_t compare, const VbaLocale *locale
) {
    if (compare == 0) {
        *out = VBA_SEARCH_BINARY;
    } else if (compare == 1) {
        *out = locale && locale->iso ? VBA_SEARCH_FOLD : VBA_SEARCH_TEXT;
    } else if (!known_lcid(compare)) {
        return 5;
    } else if (compare == LCID_INVARIANT || compare == VBA_LCID_SYSTEM_DEFAULT) {
        /* Measured: these two find no expansions. */
        *out = VBA_SEARCH_CASE;
    } else {
        *out = VBA_SEARCH_TEXT;
    }
    return 0;
}

static uint16_t text_unit(const VbaStringView *text, uint32_t at) {
    uint16_t unit;
    memcpy(&unit, (const unsigned char *)text->data + (size_t)at * 2, 2);
    return unit;
}

int vbvrt_search_done(const VbaSearchCursor *cursor) {
    return cursor->at >= cursor->text->length;
}

/* Maps one unit in place. A surrogate is mapped as part of its pair. */
static uint16_t map_unit(const VbaStringView *text, uint32_t at, VbaSearchMode mode) {
    uint16_t unit = text_unit(text, at);
    if (mode == VBA_SEARCH_BINARY) return unit;
    if (unit < 0x80) return unit >= 'A' && unit <= 'Z' ? unit + 32 : unit;
    uint32_t code = unit;
    int low = unit >= 0xDC00 && unit <= 0xDFFF;
    if (low || (unit >= 0xD800 && unit <= 0xDBFF)) {
        if (low ? !at : at + 1 >= text->length) return unit;
        uint32_t first = low ? text_unit(text, at - 1) : unit;
        uint32_t second = low ? unit : text_unit(text, at + 1);
        if (first < 0xD800 || first > 0xDBFF || second < 0xDC00 || second > 0xDFFF) return unit;
        code = 0x10000 + ((first - 0xD800) << 10) + (second - 0xDC00);
    }
    code = mode == VBA_SEARCH_FOLD ? vbvrt_case_fold(code) : vbvrt_case_lower(code);
    if (code < 0x10000) return (uint16_t)code;
    code -= 0x10000;
    return (uint16_t)(low ? 0xDC00 + (code & 0x3FF) : 0xD800 + (code >> 10));
}

uint16_t vbvrt_search_next(VbaSearchCursor *cursor, VbaSearchMode mode) {
    uint16_t unit = map_unit(cursor->text, cursor->at, mode);
    const char *letters = NULL;
    if (mode == VBA_SEARCH_TEXT) {
        /* The only expansions among the 26 measured candidates. */
        letters = unit == 0x00DF ?
            "ss"
        : unit == 0x00E6 ?
            "ae"
        : unit == 0x0153 ?
            "oe"
        : unit == 0x00FE ?
            "th"
        : NULL;
    }
    if (letters) {
        unit = (unsigned char)letters[cursor->second];
        cursor->second = !cursor->second;
        if (cursor->second) return unit;
    }
    cursor->at++;
    return unit;
}

/* Advances the cursor over needle, or returns 0. */
static int match(VbaSearchCursor *cursor, const VbaStringView *needle, VbaSearchMode mode) {
    VbaSearchCursor other = {needle, 0, 0};
    while (!vbvrt_search_done(&other)) {
        if (vbvrt_search_done(cursor)) return 0;
        if (vbvrt_search_next(cursor, mode) != vbvrt_search_next(&other, mode)) return 0;
    }
    return 1;
}

/* Finds a match in the character at a position. Unless whole is set, it may begin
   or end inside an expansion. */
static int match_at(
    const VbaStringView *text, uint32_t at, const VbaStringView *needle,
    VbaSearchMode mode, int whole, uint32_t *end
) {
    VbaSearchCursor cursor = {text, at, 0};
    if (match(&cursor, needle, mode) && !(whole && cursor.second)) {
        *end = cursor.at + cursor.second;
        return 1;
    }
    if (whole) return 0;
    cursor = (VbaSearchCursor){text, at, 0};
    vbvrt_search_next(&cursor, mode);
    if (!cursor.second || !match(&cursor, needle, mode)) return 0;
    *end = cursor.at + cursor.second;
    return 1;
}

int32_t vbvrt_search_find(
    const VbaStringView *text, const VbaStringView *needle, uint32_t start,
    VbaSearchMode mode, uint32_t *length
) {
    if (mode == VBA_SEARCH_BINARY || !needle->length) {
        if (length) *length = needle->length;
        return vbvrt_view_find(text, needle, start);
    }
    for (uint32_t at = start; at < text->length; at++) {
        uint32_t end;
        if (match_at(text, at, needle, mode, length != NULL, &end)) {
            if (length) *length = end - at;
            return (int32_t)at;
        }
    }
    return -1;
}

int32_t vbvrt_search_find_last(
    const VbaStringView *text, const VbaStringView *needle, uint32_t end,
    VbaSearchMode mode
) {
    if (!needle->length) return (int32_t)end;
    for (uint32_t at = end; at-- > 0;) {
        uint32_t match_end;
        if (match_at(text, at, needle, mode, 0, &match_end) && match_end <= end) {
            return (int32_t)at;
        }
    }
    return -1;
}
