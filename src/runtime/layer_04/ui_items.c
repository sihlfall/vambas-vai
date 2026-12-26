#include "ui_items.h"
#include "../layer_00/text_compare.h"
#include <stdlib.h>
#include <string.h>

void ui_items_initialize(UiItems *list, int sorted, int several) {
    *list = (UiItems){.index = -1, .new_index = -1, .sorted = sorted, .several = several};
}

void ui_items_clear(UiItems *list) {
    for (int32_t i = 0; i < list->count; i++) vbvrt_string_drop(list->items[i].text);
    free(list->items);
    ui_items_initialize(list, list->sorted, list->several);
}

static int32_t reserve(UiItems *list) {
    if (list->count < list->capacity) return 0;
    if (list->capacity > INT32_MAX / 2) return 7;
    int32_t capacity = list->capacity ? list->capacity * 2 : 16;
    if ((size_t)capacity > SIZE_MAX / sizeof(UiItem)) return 7;
    UiItem *items = malloc((size_t)capacity * sizeof(*items));
    if (!items) return 7;
    if (list->count) memcpy(items, list->items, (size_t)list->count * sizeof(*items));
    free(list->items);
    list->items = items;
    list->capacity = capacity;
    return 0;
}

static int32_t compare(int *out, const VbaString *left, const VbaString *right, const VbaLocale *locale) {
    VbaTextRule rule;
    int32_t error = vbvrt_text_rule(&rule, 1, locale);
    if (error) return error;
    VbaStringView a = vbvrt_string_view(left);
    VbaStringView b = vbvrt_string_view(right);
    return vbvrt_text_order(out, &a, &b, &rule);
}

/* VB6 searches in halves even if explicit positions have broken the order. An
   item goes before those equal to it. */
static int32_t sorted_position(
    int32_t *out, const UiItems *list, const VbaString *text, const VbaLocale *locale
) {
    int32_t first = 0, last = list->count;
    while (first < last) {
        int32_t middle = first + (last - first) / 2;
        int order;
        int32_t error = compare(&order, &list->items[middle].text, text, locale);
        if (error) return error;
        if (order < 0) {
            first = middle + 1;
        } else {
            last = middle;
        }
    }
    *out = first;
    return 0;
}

int32_t ui_items_insert(
    UiItems *list, const VbaString *text, int32_t position, const VbaLocale *locale
) {
    if (position < UI_ITEM_AUTOMATIC || position > list->count) return 5;
    int32_t error;
    if (position == UI_ITEM_AUTOMATIC) {
        position = list->count;
        if (list->sorted) {
            error = sorted_position(&position, list, text, locale);
            if (error) return error;
        }
    }
    error = reserve(list);
    if (error) return error;
    VbaString copy = {0};
    error = vbvrt_string_copy_construct(&copy, text);
    if (error) return error;

    UiItem *item = list->items + position;
    memmove(item + 1, item, (size_t)(list->count - position) * sizeof(*item));
    *item = (UiItem){.text = copy};
    list->count++;
    list->new_index = position;
    if (list->several) {
        if (list->index < 0) list->index = 0;
    } else if (list->index >= position) {
        list->index++;
    }
    return 0;
}

int32_t ui_items_remove(UiItems *list, int32_t position) {
    if (position < 0 || position >= list->count) return 5;
    UiItem *item = list->items + position;
    vbvrt_string_drop(item->text);
    list->count--;
    memmove(item, item + 1, (size_t)(list->count - position) * sizeof(*item));
    list->new_index = -1;
    if (list->several) {
        if (list->index >= list->count) list->index = list->count - 1;
    } else if (list->index == position) {
        list->index = -1;
    } else if (list->index > position) {
        list->index--;
    }
    return 0;
}

int32_t ui_items_rename(UiItems *list, int32_t position, const VbaString *text) {
    if (position < 0 || position >= list->count) return 381;
    VbaString copy = {0};
    int32_t error = vbvrt_string_copy_construct(&copy, text);
    if (error) return error;
    vbvrt_string_drop(list->items[position].text);
    list->items[position].text = copy;
    return 0;
}

int32_t ui_items_find(
    int32_t *out, const UiItems *list, const VbaString *text, const VbaLocale *locale
) {
    int32_t found = -1;
    for (int32_t i = 0; i < list->count && found < 0; i++) {
        int order;
        int32_t error = compare(&order, &list->items[i].text, text, locale);
        if (error) return error;
        if (!order) found = i;
    }
    *out = found;
    return 0;
}

int32_t ui_items_selected(const UiItems *list) {
    int32_t n = 0;
    for (int32_t i = 0; i < list->count; i++) n += list->items[i].selected != 0;
    return n;
}
