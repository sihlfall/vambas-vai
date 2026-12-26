#ifndef VBA_UI_ITEMS_H
#define VBA_UI_ITEMS_H
#include "../layer_00/locale.h"
#include "../layer_00/strings.h"

/* The items of a list or combo box. They exist without a window; the native
   control only shows them. */
typedef struct {
    VbaString text;
    int32_t data;
    int selected;
} UiItem;

typedef struct {
    UiItem *items;
    int32_t count, capacity;
    int32_t index;     /* ListIndex, or -1. */
    int32_t new_index; /* The item added last, or -1. */
    int sorted;
    /* The user can select several items. ListIndex is then a caret, which is on
       the first item as soon as there is one and keeps its position. */
    int several;
} UiItems;

enum { UI_ITEM_AUTOMATIC = -1 };

VBA_INTERNAL void ui_items_initialize(UiItems *list, int sorted, int several);
/* Removes all items. */
VBA_INTERNAL void ui_items_clear(UiItems *list);
/* Adds a copy of text at position, or where the order of the list puts it for
   UI_ITEM_AUTOMATIC. new_index is the result. */
VBA_INTERNAL int32_t ui_items_insert(
    UiItems *list, const VbaString *text, int32_t position, const VbaLocale *locale
);
VBA_INTERNAL int32_t ui_items_remove(UiItems *list, int32_t position);
VBA_INTERNAL int32_t ui_items_rename(UiItems *list, int32_t position, const VbaString *text);
/* Finds an item with this text regardless of case, or -1. */
VBA_INTERNAL int32_t ui_items_find(
    int32_t *out, const UiItems *list, const VbaString *text, const VbaLocale *locale
);
VBA_INTERNAL int32_t ui_items_selected(const UiItems *list);
#endif
