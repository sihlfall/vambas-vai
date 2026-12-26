#ifndef VBA_UI_STANDARD_H
#define VBA_UI_STANDARD_H
#include "ui_control.h"
#include "ui_items.h"
#include "ui_files.h"

/* The text, check, option, combo, list and file boxes and the scroll bars. This model
   owns their values, which exist without a window. The native control shows them
   and reports what the user does. */
struct UiStandard {
    VbaUiStandard look;
    VbaString text;
    int32_t selection_start, selection_length; /* Without a window. */
    int32_t max_length;
    uint16_t password;
    int locked;
    int32_t value, minimum, maximum, small_change, large_change;
    int integral;    /* A list box shows only whole items. */
    int32_t top;     /* The first visible item, unless the native control knows better. */
    int line_height; /* Of its font in pixels, once known. */
    int transparent;
    UiItems items;
    UiFiles files; /* Of the drive, directory and file list boxes. */
};

VBA_INTERNAL int32_t ui_standard_initialize(UiControl *control);
VBA_INTERNAL void ui_standard_dispose(UiControl *control);
/* Takes over the values that Load copies from another array element. */
VBA_INTERNAL int32_t ui_standard_copy(UiControl *control, const UiControl *source);
/* Creates the native control and shows the current values in it. */
VBA_INTERNAL int32_t ui_standard_realize(UiControl *control, void *container);
/* Reads what only the native control knows, before it is destroyed. */
VBA_INTERNAL void ui_standard_retire(UiControl *control);
VBA_INTERNAL void ui_standard_change(UiControl *control, enum VbaUiChange change, int32_t item);

/* Shows all items, or only which one is selected, in the native control. */
VBA_INTERNAL int32_t ui_standard_show_items(UiControl *control);
VBA_INTERNAL void ui_standard_show_index(UiControl *control);
/* The first visible item. */
VBA_INTERNAL int32_t ui_standard_top(const UiControl *control);
/* Makes this item the first, or the last one that can be. */
VBA_INTERNAL int32_t ui_standard_scroll(UiControl *control, int32_t top);

/* Shows caption, bounds and state, and fits the size to the font as VB6 does. */
VBA_INTERNAL int32_t ui_standard_show(UiControl *control, ControlState *state);
/* Adopts the size of the native control, unless the size is still that of the designer. */
VBA_INTERNAL void ui_standard_fit(UiControl *control, ControlState *state);
/* The smallest size in pixels. */
VBA_INTERNAL int ui_standard_minimum(const UiControl *control, int vertical);
/* A combo box with a list that drops down chooses its height itself. */
VBA_INTERNAL int ui_standard_fixed_height(const UiControl *control);
/* Follows ui_standard_copy, once the control is in its container. */
VBA_INTERNAL int32_t ui_standard_loaded(UiControl *control);

VBA_INTERNAL int32_t ui_standard_set_text(void *error, UiControl *control, const VbaString *value);
VBA_INTERNAL int32_t ui_standard_set_max_length(UiControl *control, int32_t value);
VBA_INTERNAL int32_t ui_standard_select_text(UiControl *control, int32_t start, int32_t length);
VBA_INTERNAL int32_t ui_standard_selection(UiControl *control, int32_t *start, int32_t *length);
VBA_INTERNAL int32_t ui_standard_replace_selection(void *error, UiControl *control, const VbaString *value);
VBA_INTERNAL int32_t ui_standard_set_value(void *error, UiControl *control, int32_t value);
VBA_INTERNAL int32_t ui_standard_set_range(void *error, UiControl *control, int32_t minimum, int32_t maximum);
VBA_INTERNAL int32_t ui_standard_set_steps(UiControl *control, int32_t small_change, int32_t large_change);
#endif
