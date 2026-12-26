#include "text_compare.h"
#include "case_map.h"
#include "comparison.h"
#include "text_search.h"
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

/* Zero weights are ignorable at their level. */
typedef struct {
    uint16_t primary;
    uint8_t secondary;
} CollationElement;

typedef struct {
    uint16_t code, first;
    uint8_t count, combining_class;
} CollationChar;

typedef struct {
    uint16_t code, first;
    uint8_t count;
} CollationDecomposition;

typedef struct {
    uint16_t left, right, first;
    uint8_t count;
} CollationPair;

struct VbaCollation {
    const CollationChar *chars; /* Overrides of the shared table. */
    uint32_t char_count;
    const CollationPair *pairs; /* All contractions. */
    uint32_t pair_count;
    uint8_t backwards; /* Secondary weights compare from the end. */
};

#include "text_compare_data.h"

#define COUNT(array) ((uint32_t)(sizeof(array) / sizeof((array)[0])))

const VbaCollation vbvrt_collation_iso = {0};

const VbaCollation *vbvrt_locale_collation(const VbaLocale *locale) {
    if (locale->iso) return &vbvrt_collation_iso;
    for (uint32_t i = 0; i < COUNT(collation_locales); i++) {
        if (!strcmp(locale->collation_locale, collation_locales[i].locale)) {
            return collation_locales[i].collation;
        }
    }
    return NULL;
}

static uint16_t text_unit(const VbaStringView *text, uint32_t at) {
    uint16_t unit;
    memcpy(&unit, (const unsigned char *)text->data + (size_t)at * 2, 2);
    return unit;
}

/* Reads one code point and returns its length. Unpaired surrogates remain. */
static uint32_t decode(uint32_t *code, const VbaStringView *text, uint32_t at) {
    uint32_t unit = text_unit(text, at);
    *code = unit;
    if (unit < 0xD800 || unit > 0xDBFF || at + 1 >= text->length) return 1;
    uint32_t next = text_unit(text, at + 1);
    if (next < 0xDC00 || next > 0xDFFF) return 1;
    *code = 0x10000 + ((unit - 0xD800) << 10) + (next - 0xDC00);
    return 2;
}

static uint32_t first_unit(uint32_t code) {
    return code < 0x10000 ? code : 0xD800 + ((code - 0x10000) >> 10);
}

static int compare_folded(const VbaStringView *left, const VbaStringView *right) {
    uint32_t at = 0;
    while (at < left->length && at < right->length) {
        uint32_t a, b;
        uint32_t n = decode(&a, left, at);
        decode(&b, right, at);
        a = vbvrt_case_fold(a);
        b = vbvrt_case_fold(b);
        if (a != b) {
            /* Surrogate pairs sort below U+E000, as in Binary mode. */
            uint32_t x = first_unit(a), y = first_unit(b);
            if (x != y) return x < y ? -1 : 1;
            return a < b ? -1 : 1;
        }
        at += n;
    }
    if (left->length == right->length) return 0;
    return left->length < right->length ? -1 : 1;
}

/* One starter and its marks. Longer mark sequences continue in a new segment;
   the Go reference uses the same limit. */
enum { MAX_SEGMENT = 64, MAX_DECOMPOSITION = 4 };

typedef struct {
    uint32_t code;
    uint8_t combining_class;
} TextItem;

typedef struct {
    const VbaStringView *text;
    const VbaCollation *collation;
    uint32_t at;
    uint32_t start, end; /* Unread part of the segment. */
    uint32_t first, count; /* Unread elements. */
    uint32_t implicit; /* Nonzero for a pending character outside the table. */
    TextItem segment[MAX_SEGMENT];
} TextIterator;

static const CollationChar *find_char(
    const CollationChar *chars, uint32_t count, uint32_t code
) {
    uint32_t low = 0, high = count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (chars[middle].code == code) return &chars[middle];
        if (chars[middle].code < code) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return NULL;
}

static TextItem text_item(uint32_t code) {
    const CollationChar *found = find_char(collation_chars, COUNT(collation_chars), code);
    return (TextItem){code, found ? found->combining_class : 0};
}

/* Reads the canonical decomposition of the character at the current position.
   Returns its UTF-16 length without advancing. */
static uint32_t read_items(const TextIterator *it, TextItem *items, uint32_t *count) {
    uint32_t code;
    uint32_t n = decode(&code, it->text, it->at);
    uint32_t low = 0, high = COUNT(collation_decompositions);
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        const CollationDecomposition *found = &collation_decompositions[middle];
        if (found->code == code) {
            for (uint32_t i = 0; i < found->count; i++) {
                items[i] = text_item(collation_units[found->first + i]);
            }
            *count = found->count;
            return n;
        }
        if (found->code < code) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    items[0] = text_item(code);
    *count = 1;
    return n;
}

static int fill_segment(TextIterator *it) {
    if (it->at >= it->text->length) return 0;
    TextItem items[MAX_DECOMPOSITION];
    uint32_t count;
    it->start = 0;
    it->end = 0;
    do {
        uint32_t n = read_items(it, items, &count);
        if (it->end && (!items[0].combining_class || it->end + count > MAX_SEGMENT)) break;
        memcpy(&it->segment[it->end], items, count * sizeof(*items));
        it->end += count;
        it->at += n;
    } while (it->at < it->text->length);

    /* Canonical order: a stable sort of each run of marks. */
    for (uint32_t i = 1; i < it->end; i++) {
        TextItem item = it->segment[i];
        uint32_t j = i;
        while (
            item.combining_class && j &&
            it->segment[j - 1].combining_class > item.combining_class
        ) {
            it->segment[j] = it->segment[j - 1];
            j--;
        }
        it->segment[j] = item;
    }
    return 1;
}

static int use_pair(TextIterator *it, uint32_t left, uint32_t right) {
    /* There are few contractions, so a linear scan is sufficient. */
    for (uint32_t i = 0; i < it->collation->pair_count; i++) {
        const CollationPair *pair = &it->collation->pairs[i];
        if (pair->left == left && pair->right == right) {
            it->first = pair->first;
            it->count = pair->count;
            return 1;
        }
    }
    return 0;
}

/* Maps the next character or contraction to its elements. */
static int load_elements(TextIterator *it) {
    if (it->start == it->end && !fill_segment(it)) return 0;
    uint32_t code = it->segment[it->start].code;
    if (it->end - it->start == 1 && it->at < it->text->length) {
        TextItem items[MAX_DECOMPOSITION];
        uint32_t count;
        uint32_t n = read_items(it, items, &count);
        if (count == 1 && !items[0].combining_class && use_pair(it, code, items[0].code)) {
            it->start = it->end;
            it->at += n;
            return 1;
        }
    }
    uint8_t blocked = 0;
    for (uint32_t i = it->start + 1; i < it->end; i++) {
        TextItem mark = it->segment[i];
        if (mark.combining_class > blocked && use_pair(it, code, mark.code)) {
            /* Close the gap left by the mark, then drop the first item. */
            memmove(
                &it->segment[it->start + 1], &it->segment[it->start],
                (i - it->start) * sizeof(mark)
            );
            it->start += 2;
            return 1;
        }
        blocked = mark.combining_class;
    }
    it->start++;
    const CollationChar *found = find_char(
        it->collation->chars, it->collation->char_count, code
    );
    if (!found) found = find_char(collation_chars, COUNT(collation_chars), code);
    if (found) {
        it->first = found->first;
        it->count = found->count;
    } else {
        /* VBA ignores case only in the BMP here. */
        it->implicit = code < 0x10000 ? vbvrt_case_lower(code) : code;
    }
    return 1;
}

/* Returns the next nonzero weight of a level, or zero at the end. */
static uint32_t next_weight(TextIterator *it, int level) {
    for (;;) {
        while (it->count) {
            const CollationElement *element = &collation_elements[it->first];
            uint32_t weight = level ? element->secondary : element->primary;
            it->first++;
            it->count--;
            if (weight) return weight;
        }
        if (it->implicit) {
            /* Characters without data follow the table in code-point order. */
            uint32_t weight = level ? 1 : 0x10000 + it->implicit;
            it->implicit = 0;
            return weight;
        }
        if (!load_elements(it)) return 0;
    }
}

static void start(
    TextIterator *it, const VbaStringView *text, const VbaCollation *collation
) {
    it->text = text;
    it->collation = collation;
    it->at = it->start = it->end = it->first = it->count = it->implicit = 0;
}

static int compare_level(
    const VbaStringView *left, const VbaStringView *right,
    const VbaCollation *collation, int level
) {
    TextIterator a, b;
    start(&a, left, collation);
    start(&b, right, collation);
    for (;;) {
        uint32_t x = next_weight(&a, level), y = next_weight(&b, level);
        if (x != y) return x < y ? -1 : 1;
        if (!x) return 0;
    }
}

static uint32_t count_secondaries(const VbaStringView *text, const VbaCollation *collation) {
    TextIterator it;
    start(&it, text, collation);
    uint32_t n = 0;
    while (next_weight(&it, 1)) n++;
    return n;
}

/* The last difference decides. Aligning the ends and reading forwards needs no
   buffer. */
static int compare_accents_backwards(
    const VbaStringView *left, const VbaStringView *right,
    const VbaCollation *collation
) {
    uint32_t n = count_secondaries(left, collation);
    uint32_t m = count_secondaries(right, collation);
    int order = n == m ? 0 : n < m ? -1 : 1;
    TextIterator a, b;
    start(&a, left, collation);
    start(&b, right, collation);
    for (; n > m; n--) next_weight(&a, 1);
    for (; m > n; m--) next_weight(&b, 1);
    for (; n; n--) {
        uint32_t x = next_weight(&a, 1), y = next_weight(&b, 1);
        if (x != y) order = x < y ? -1 : 1;
    }
    return order;
}

int vbvrt_text_compare(
    const VbaStringView *left, const VbaStringView *right,
    const VbaCollation *collation
) {
    if (collation == &vbvrt_collation_iso) return compare_folded(left, right);
    if (left->length == right->length && (
        !left->length || !memcmp(left->data, right->data, (size_t)left->length * 2)
    )) return 0;
    /* Even ignorable text differs from no text. */
    if (!left->length || !right->length) return !!left->length - !!right->length;
    int order = compare_level(left, right, collation, 0);
    if (order) return order;
    if (collation->backwards) return compare_accents_backwards(left, right, collation);
    return compare_level(left, right, collation, 1);
}

int32_t vbvrt_text_rule(
    VbaTextRule *out, int32_t compare, const VbaLocale *locale
) {
    *out = (VbaTextRule){0};
#ifdef _WIN32
    if (compare == 1 && vbvrt_locale_is_os(locale)) {
        out->lcid = locale->lcid;
        return 0;
    }
    if (compare > 2 && IsValidLocale((LCID)compare, LCID_SUPPORTED)) {
        out->lcid = (uint32_t)compare;
        return 0;
    }
    if (compare != 1) return 5;
#else
    if (compare != 1 && compare != VBA_LCID_USER_DEFAULT && compare != VBA_LCID_SYSTEM_DEFAULT) {
        locale = NULL;
        for (uint32_t i = 0; compare > 2 && i < vbvrt_locale_builtin_count; i++) {
            const VbaLocale *builtin = vbvrt_locale_builtins[i];
            if (builtin->lcid == (uint32_t)compare) locale = builtin;
        }
    }
#endif
    if (locale) out->collation = vbvrt_locale_collation(locale);
    return out->collation ? 0 : 5;
}

int32_t vbvrt_text_order(
    int *out, const VbaStringView *left, const VbaStringView *right,
    const VbaTextRule *rule
) {
#ifdef _WIN32
    if (rule->lcid) {
        /* CompareStringW ignores NUL even against an empty text; VBA does not. */
        if (!left->length || !right->length) {
            *out = !!left->length - !!right->length;
            return 0;
        }
        /* Measured flags of vbTextCompare and of explicit LCIDs; see
           llvm/audits/text-comparison/2026-12-23-excel-x86-vb6. */
        int order = CompareStringW(
            rule->lcid, NORM_IGNORECASE | NORM_IGNOREKANATYPE | NORM_IGNOREWIDTH,
            left->data, (int)left->length, right->data, (int)right->length
        );
        if (!order) return 5;
        *out = order - CSTR_EQUAL;
        return 0;
    }
#endif
    *out = vbvrt_text_compare(left, right, rule->collation);
    return 0;
}

int32_t vbv_string_compare_text(
    int16_t *out, const VbaStringView *left, const VbaStringView *right,
    int32_t op, const VbaLocale *locale
) {
    VbaTextRule rule;
    int32_t error = vbvrt_text_rule(&rule, 1, locale);
    if (error) return error;
    int order;
    error = vbvrt_text_order(&order, left, right, &rule);
    if (error) return error;
    *out = vbvrt_comparison_truth(order, op) ? -1 : 0;
    return 0;
}
