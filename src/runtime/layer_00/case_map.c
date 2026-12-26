#include "case_map.h"

/* Every step-th code point of an inclusive range changes by delta. */
typedef struct {
    uint32_t low, high, step;
    int32_t delta;
} CaseRange;

#include "case_map_data.h"

#define COUNT(array) ((uint32_t)(sizeof(array) / sizeof((array)[0])))

static uint32_t map(const CaseRange *ranges, uint32_t count, uint32_t code) {
    uint32_t low = 0, high = count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        const CaseRange *range = &ranges[middle];
        if (code < range->low) {
            high = middle;
        } else if (code > range->high) {
            low = middle + 1;
        } else {
            if ((code - range->low) % range->step) return code;
            return (uint32_t)((int32_t)code + range->delta);
        }
    }
    return code;
}

uint32_t vbvrt_case_fold(uint32_t code) {
    return map(case_folds, COUNT(case_folds), code);
}

uint32_t vbvrt_case_lower(uint32_t code) {
    return map(case_lowers, COUNT(case_lowers), code);
}

uint32_t vbvrt_case_upper(uint32_t code) {
    return map(case_uppers, COUNT(case_uppers), code);
}

void vbvrt_case_text(uint16_t *text, uint32_t length, int upper) {
    for (uint32_t i = 0; i < length; i++) {
        uint32_t code = text[i];
        if (code < 0x80) {
            if (upper && code >= 'a' && code <= 'z') text[i] = (uint16_t)(code - 32);
            if (!upper && code >= 'A' && code <= 'Z') text[i] = (uint16_t)(code + 32);
            continue;
        }
        int pair = code >= 0xD800 && code <= 0xDBFF && i + 1 < length &&
            text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF;
        if (pair) code = 0x10000 + ((code - 0xD800) << 10) + (text[i + 1] - 0xDC00);
        code = upper ? vbvrt_case_upper(code) : vbvrt_case_lower(code);
        if (pair) {
            text[i++] = (uint16_t)(0xD800 + ((code - 0x10000) >> 10));
            text[i] = (uint16_t)(0xDC00 + ((code - 0x10000) & 0x3FF));
        } else {
            text[i] = (uint16_t)code;
        }
    }
}
