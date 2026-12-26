#include "builtins.h"
#include "internal.h"
#include "../layer_00/text_search.h"
#include <limits.h>
#include <string.h>

/* These consumers never coerce operands or invoke user code. */

int32_t vbv_strcomp_view(VbaVariant *out,const VbaStringView *left,const VbaStringView *right,int32_t compare) {
    if(compare!=0)return 5;
    *out=(VbaVariant){.vt=V_I2,.value.i2=(int16_t)vbv_string_view_compare(left,right,0)};
    return 0;
}

int32_t vbv_instr_view(
    VbaVariant *out, int32_t start, const VbaStringView *text, const VbaStringView *needle,
    int32_t compare, const VbaLocale *conversion_locale
) {
    if (start < 1) return 5;
    VbaSearchMode mode;
    int32_t error = vbvrt_search_mode(&mode, compare, conversion_locale);
    if (error) return error;
    if (compare == VBA_LCID_USER_DEFAULT) mode = VBA_SEARCH_CASE;
    int32_t position = 0;
    if (text->length) {
        if (!needle->length) {
            position = start;
        } else {
            position = vbvrt_search_find(text, needle, (uint32_t)start - 1, mode, NULL) + 1;
        }
    }
    *out = (VbaVariant){.vt = V_I4, .value.i4 = position};
    return 0;
}

/* Copies units and returns the next output position. */
static uint32_t append(
    unsigned char *out, uint32_t used, const VbaStringView *text, uint32_t at, uint32_t n
) {
    if (n) {
        memcpy(
            out + (size_t)used * 2,
            (const unsigned char *)text->data + (size_t)at * 2, (size_t)n * 2
        );
    }
    return used + n;
}

int32_t vbv_replace_view(
    VbaString *out, const VbaStringView *text, const VbaStringView *find,
    const VbaStringView *replacement, int32_t start, int32_t count, int32_t compare,
    const VbaLocale *conversion_locale
) {
    if (start < 1 || count < -1) return 5;
    VbaSearchMode mode;
    int32_t error = vbvrt_search_mode(&mode, compare, conversion_locale);
    if (error) return error;
    uint32_t n = text->length, r = replacement->length;
    uint32_t begin = (uint32_t)start > n ? n : (uint32_t)start - 1;
    uint32_t at = begin, matches = 0, length;
    uint64_t size = n - begin;
    if (find->length && count != 0) {
        while (count < 0 || matches < (uint32_t)count) {
            int32_t next = vbvrt_search_find(text, find, at, mode, &length);
            if (next < 0) break;
            size = size - length + r;
            if (size > INT32_MAX) return 14;
            matches++;
            at = (uint32_t)next + length;
        }
    }
    VbaVariant result = {.vt = V_BSTR, .value.pointer = vbvrt_bstr_alloc(NULL, (uint32_t)size)};
    if (!result.value.pointer) return 14;
    unsigned char *destination = result.value.pointer;
    uint32_t used = 0;
    at = begin;
    for (uint32_t i = 0; i < matches; i++) {
        uint32_t next = (uint32_t)vbvrt_search_find(text, find, at, mode, &length);
        used = append(destination, used, text, at, next - at);
        used = append(destination, used, replacement, 0, r);
        at = next + length;
    }
    append(destination, used, text, at, n - at);
    error = vbv_variant_to(out, &result, V_BSTR, conversion_locale);
    vbv_variant_clear(&result);
    return error;
}

int32_t vbv_split_view(
    VbaArray **out, const VbaStringView *text, const VbaStringView *delimiter,
    int32_t limit, int32_t compare, const VbaLocale *conversion_locale
) {
    if (limit < -1) return 5;
    VbaSearchMode mode;
    int32_t error = vbvrt_search_mode(&mode, compare, conversion_locale);
    if (error) return error;
    uint32_t n = text->length, count = n && limit != 0 ? 1 : 0;
    uint32_t cap = limit < 0 ? INT32_MAX : (uint32_t)limit, at = 0, length = 0;
    if (count && delimiter->length) {
        while (count < cap) {
            int32_t match = vbvrt_search_find(text, delimiter, at, mode, &length);
            if (match < 0) break;
            count++;
            at = (uint32_t)match + length;
        }
    }
    VbaArray *result = NULL;
    VbaArrayBound bound = {count, 0};
    error = vbvrt_array_create(&result, V_BSTR, 1, &bound);
    if (!error) {
        uint16_t **elements = result->data;
        at = 0;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t end = n;
            if (i + 1 < count) {
                end = (uint32_t)vbvrt_search_find(text, delimiter, at, mode, &length);
            }
            elements[i] = vbvrt_bstr_alloc(
                (const uint16_t *)((const unsigned char *)text->data + (size_t)at * 2), end - at
            );
            if (!elements[i]) {
                error = 14;
                break;
            }
            at = end + length;
        }
    }
    if (error) {
        if (result) {
#ifndef _WIN32
            void **p = result->data;
            for (uint32_t i = 0; i < count; i++) vbv_bstr_free(p[i]);
#endif
            (void)vbvrt_array_release_automation_layout_storage(result);
        }
        return error;
    }
    *out=result;return 0;
}
