#include "ui_standard.h"
#include "vb_textbox_native.h"
#include "vb_checkbox_native.h"
#include "vb_optionbutton_native.h"
#include "vb_combobox_native.h"
#include "vb_listbox_native.h"
#include "vb_hscrollbar_native.h"
#include "vb_vscrollbar_native.h"
#include "vb_drivelistbox_native.h"
#include "vb_dirlistbox_native.h"
#include "vb_filelistbox_native.h"
#include "vb_data_native.h"
#include "vb_ole_native.h"
#include "../layer_00/floating.h"
#include "../layer_02/internal.h"
#include <stdlib.h>
#include <string.h>

static const VbaUiStandardHost *host_for(const UiControl *control) {
    return control->handle ? ui_default_host()->standard : NULL;
}

static enum VbaUiStandardKind native_kind(UiControlKind kind) {
    switch (kind) {
    case UI_TEXT: return VBA_UI_TEXT;
    case UI_CHECK: return VBA_UI_CHECK;
    case UI_OPTION: return VBA_UI_OPTION;
    case UI_COMBO: case UI_DRIVES: return VBA_UI_COMBO;
    case UI_LIST: case UI_DIRECTORIES: case UI_FILES: return VBA_UI_LIST;
    case UI_DATA: return VBA_UI_DATA;
    case UI_OLE: return VBA_UI_BOX;
    default: return VBA_UI_SCROLL_BAR;
    }
}

int32_t ui_standard_initialize(UiControl *control) {
    UiStandard *standard = malloc(sizeof(*standard));
    if (!standard) return 7;
    *standard = (UiStandard){
        .look = {
            .kind = native_kind(control->kind), .border = 1, .appearance = 1,
            .vertical = control->kind == UI_VSCROLL, .style = control->kind == UI_DRIVES ? 2 : 0,
            .directories = control->kind == UI_DIRECTORIES,
        },
        .maximum = 32767, .small_change = 1, .large_change = 1, .integral = 1, .line_height = 14,
    };
    ui_items_initialize(&standard->items, 0, 0);
    /* The host draws these two itself. */
    if (control->kind == UI_DATA || control->kind == UI_OLE) control->colored = 1;
    control->standard = standard;
    return ui_files_initialize(control);
}

void ui_standard_dispose(UiControl *control) {
    UiStandard *standard = control->standard;
    if (!standard) return;
    control->standard = NULL;
    ui_items_clear(&standard->items);
    ui_files_dispose(&standard->files);
    vbvrt_string_drop(standard->text);
    free(standard);
}

int32_t ui_standard_copy(UiControl *control, const UiControl *source) {
    UiStandard *standard = control->standard;
    const UiStandard *from = source->standard;
    VbaString text = {0};
    int32_t error = vbvrt_string_copy_construct(&text, &from->text);
    if (error) return error;
    vbvrt_string_drop(standard->text);
    ui_items_clear(&standard->items);
    UiFiles files = standard->files;
    *standard = *from;
    standard->files = files;
    standard->text = text;
    standard->selection_start = 0;
    standard->selection_length = 0;
    /* VB6 copies the text of a combo box, but not the items of either list. */
    ui_items_initialize(&standard->items, from->items.sorted, from->items.several);
    return ui_files_copy(control, source);
}

/* Also for a control that this file does not implement. */
static int is_combo(const UiControl *control) {
    return control->standard && control->standard->look.kind == VBA_UI_COMBO;
}

static int is_list(const UiControl *control) {
    return control->standard->look.kind == VBA_UI_LIST;
}

static int32_t show_items(const VbaUiStandardHost *host, UiControl *control) {
    const UiItems *items = &control->standard->items;
    if (control->kind == UI_DIRECTORIES) {
        int32_t error = host->set_option(control->handle, VBA_UI_CURRENT, control->standard->files.current);
        if (error) return error;
    }
    for (int32_t i = 0; i < items->count; i++) {
        int32_t error = host->insert_item(control->handle, i, &items->items[i].text);
        if (error) return error;
        if (items->items[i].selected) host->select_item(control->handle, i, 1);
    }
    host->set_index(control->handle, items->index);
    return 0;
}

int32_t ui_standard_show_items(UiControl *control) {
    const VbaUiStandardHost *host = host_for(control);
    if (!host) return 0;
    host->remove_item(control->handle, -1);
    return show_items(host, control);
}

void ui_standard_show_index(UiControl *control) {
    const VbaUiStandardHost *host = host_for(control);
    if (host) host->set_index(control->handle, control->standard->items.index);
}

int32_t ui_standard_realize(UiControl *control, void *container) {
    const VbaUiStandardHost *host = ui_default_host()->standard;
    UiStandard *standard = control->standard;
    if (!host) return 453;
    int32_t error = ui_files_update(control);
    if (!error) error = host->create(&control->handle, container, &standard->look);
    if (error) return error;
    if (ui_is_files(control)) {
        standard->files.placed = 0;
        return show_items(host, control);
    }
    switch (control->kind) {
    case UI_TEXT: case UI_COMBO: case UI_LIST:
        if (control->kind != UI_TEXT) error = show_items(host, control);
        if (error || control->kind == UI_LIST) return error;
        if (control->kind == UI_COMBO && standard->look.style == 2) return 0;
        error = host->set_option(control->handle, VBA_UI_MAX_LENGTH, standard->max_length);
        if (!error) error = host->set_option(control->handle, VBA_UI_PASSWORD, standard->password);
        if (!error) error = host->set_option(control->handle, VBA_UI_LOCKED, standard->locked);
        if (!error) error = host->set_text(control->handle, &standard->text);
        if (error) return error;
        host->set_selection(control->handle, standard->selection_start, standard->selection_length);
        return 0;
    case UI_HSCROLL: case UI_VSCROLL:
        host->set_range(
            control->handle, standard->minimum, standard->maximum, standard->small_change, standard->large_change
        );
        return host->set_option(control->handle, VBA_UI_VALUE, standard->value);
    case UI_DATA: return 0;
    case UI_OLE: return host->set_option(control->handle, VBA_UI_TRANSPARENT, standard->transparent);
    default:
        return host->set_option(control->handle, VBA_UI_VALUE, standard->value);
    }
}

void ui_standard_retire(UiControl *control) {
    const VbaUiStandardHost *host = host_for(control);
    if (!host || (control->kind != UI_TEXT && control->kind != UI_COMBO)) return;
    host->get_selection(control->handle, &control->standard->selection_start, &control->standard->selection_length);
}

/* Text boxes hold text up to a NUL. */
static int32_t limited_text(VbaString *out, const UiStandard *standard, const VbaString *value, uint32_t used) {
    uint32_t length = vbvrt_bstr_len(value->data), n = 0;
    uint32_t limit = standard->max_length ? (uint32_t)standard->max_length : UINT32_MAX;
    if (!standard->max_length && !standard->look.multi_line && standard->look.kind == VBA_UI_TEXT) limit = 65535;
    limit = limit > used ? limit - used : 0;
    while (n < length && n < limit && value->data[n]) n++;
    VbaStringView view = vbvrt_string_view(value);
    view.length = n;
    return vbvrt_string_from_view(out, &view);
}

static int32_t adopt_text(void *error, UiControl *control, VbaString text) {
    UiStandard *standard = control->standard;
    int changed = vbvrt_compare_bstr(standard->text.data, text.data) != 0;
    vbvrt_string_drop(standard->text);
    standard->text = text;
    return changed ? ui_raise_now(error, control, EVENT_CHANGE, NULL) : 0;
}

int32_t ui_standard_set_text(void *error, UiControl *control, const VbaString *value) {
    UiStandard *standard = control->standard;
    VbaString text = {0};
    int32_t status = limited_text(&text, standard, value, 0);
    if (status) return status;
    if (!vbvrt_compare_bstr(standard->text.data, text.data)) {
        vbvrt_string_drop(text);
        return 0;
    }
    const VbaUiStandardHost *host = host_for(control);
    if (host) status = host->set_text(control->handle, &text);
    if (status) {
        vbvrt_string_drop(text);
        return status;
    }
    standard->selection_start = 0;
    standard->selection_length = 0;
    return adopt_text(error, control, text);
}

int32_t ui_standard_set_max_length(UiControl *control, int32_t value) {
    if (value < 0 || value > 65535) return 380;
    const VbaUiStandardHost *host = host_for(control);
    int32_t error = host ? host->set_option(control->handle, VBA_UI_MAX_LENGTH, value) : 0;
    if (error) return error;
    control->standard->max_length = value;
    return 0;
}

int32_t ui_standard_selection(UiControl *control, int32_t *start, int32_t *length) {
    UiStandard *standard = control->standard;
    if (control->kind == UI_COMBO && standard->look.style == 2) return 380;
    const VbaUiStandardHost *host = host_for(control);
    if (host) host->get_selection(control->handle, &standard->selection_start, &standard->selection_length);
    *start = standard->selection_start;
    *length = standard->selection_length;
    return 0;
}

int32_t ui_standard_select_text(UiControl *control, int32_t start, int32_t length) {
    UiStandard *standard = control->standard;
    if (control->kind == UI_COMBO && standard->look.style == 2) return 380;
    if (start < 0 || length < 0) return 380;
    int32_t size = (int32_t)vbvrt_bstr_len(standard->text.data);
    if (start > size) start = size;
    if (length > size - start) length = size - start;
    standard->selection_start = start;
    standard->selection_length = length;
    const VbaUiStandardHost *host = host_for(control);
    if (host) host->set_selection(control->handle, start, length);
    return 0;
}

int32_t ui_standard_replace_selection(void *error, UiControl *control, const VbaString *value) {
    UiStandard *standard = control->standard;
    int32_t start, length;
    int32_t status = ui_standard_selection(control, &start, &length);
    if (status) return status;
    uint32_t size = vbvrt_bstr_len(standard->text.data);
    VbaString inserted = {0};
    status = limited_text(&inserted, standard, value, size - (uint32_t)length);
    if (status) return status;
    uint32_t added = vbvrt_bstr_len(inserted.data);
    /* Text that MaxLength shortens to nothing still raises Change. */
    if (!length && !vbvrt_bstr_len(value->data)) {
        vbvrt_string_drop(inserted);
        return 0;
    }
    uint32_t tail = size - (uint32_t)(start + length);
    VbaString text = {.data = vbvrt_bstr_alloc(NULL, (uint32_t)start + added + tail)};
    if (!text.data) {
        vbvrt_string_drop(inserted);
        return 7;
    }
    if (start) memcpy(text.data, standard->text.data, (size_t)start * sizeof(*text.data));
    if (added) memcpy(text.data + start, inserted.data, added * sizeof(*text.data));
    if (tail) memcpy(text.data + start + added, standard->text.data + start + length, tail * sizeof(*text.data));
    const VbaUiStandardHost *host = host_for(control);
    if (host) status = host->replace_selection(control->handle, &inserted);
    vbvrt_string_drop(inserted);
    if (status) {
        vbvrt_string_drop(text);
        return status;
    }
    standard->selection_start = start + (int32_t)added;
    standard->selection_length = 0;
    vbvrt_string_drop(standard->text);
    standard->text = text;
    return ui_raise_now(error, control, EVENT_CHANGE, NULL);
}

static int32_t show_value(UiControl *control, int32_t value) {
    const VbaUiStandardHost *host = host_for(control);
    int32_t error = host ? host->set_option(control->handle, VBA_UI_VALUE, value) : 0;
    if (error) return error;
    control->standard->value = value;
    return 0;
}

/* One option button in a container is set at most. The others raise no event. */
static int32_t release_options(UiControl *chosen) {
    if (!chosen->form) return 0;
    for (UiControl *other = chosen->form->controls; other; other = other->next) {
        if (other == chosen || other->kind != UI_OPTION || other->parent != chosen->parent) continue;
        if (!other->standard->value) continue;
        int32_t error = show_value(other, 0);
        if (error) return error;
    }
    return 0;
}

int32_t ui_standard_set_value(void *error, UiControl *control, int32_t value) {
    UiStandard *standard = control->standard;
    int scroll = control->kind == UI_HSCROLL || control->kind == UI_VSCROLL;
    if (scroll) {
        int32_t low = standard->minimum, high = standard->maximum;
        if (low > high) {
            low = standard->maximum;
            high = standard->minimum;
        }
        if (value < low || value > high) return 380;
    } else if (control->kind == UI_OPTION) {
        value = value != 0;
    } else if (value < 0 || value > 2) {
        return 380;
    }
    if (value == standard->value) return 0;
    int32_t status = show_value(control, value);
    if (!status && control->kind == UI_OPTION && value) status = release_options(control);
    if (status) return status;
    if (scroll) return ui_raise_now(error, control, EVENT_CHANGE, NULL);
    if (control->kind == UI_OPTION && !value) return 0;
    return ui_raise_now(error, control, EVENT_CLICK, NULL);
}

int32_t ui_standard_set_range(void *error, UiControl *control, int32_t minimum, int32_t maximum) {
    UiStandard *standard = control->standard;
    int32_t low = minimum < maximum ? minimum : maximum;
    int32_t high = minimum < maximum ? maximum : minimum;
    int32_t value = standard->value < low ? low : standard->value > high ? high : standard->value;
    standard->minimum = minimum;
    standard->maximum = maximum;
    const VbaUiStandardHost *host = host_for(control);
    if (host) host->set_range(control->handle, minimum, maximum, standard->small_change, standard->large_change);
    int changed = value != standard->value;
    int32_t status = show_value(control, value);
    if (status || !changed) return status;
    return ui_raise_now(error, control, EVENT_CHANGE, NULL);
}

int32_t ui_standard_set_steps(UiControl *control, int32_t small_change, int32_t large_change) {
    if (small_change < 1 || large_change < 1) return 380;
    UiStandard *standard = control->standard;
    standard->small_change = small_change;
    standard->large_change = large_change;
    const VbaUiStandardHost *host = host_for(control);
    if (host) host->set_range(control->handle, standard->minimum, standard->maximum, small_change, large_change);
    return 0;
}

/* The text of a combo box follows its selected item. */
static int32_t show_item_text(UiControl *control) {
    UiStandard *standard = control->standard;
    VbaString text = {0};
    int32_t index = standard->items.index;
    if (index >= 0) {
        int32_t error = vbvrt_string_copy_construct(&text, &standard->items.items[index].text);
        if (error) return error;
    }
    vbvrt_string_drop(standard->text);
    standard->text = text;
    return 0;
}

static void text_edited(UiControl *control) {
    VbaString text = {0};
    if (host_for(control)->get_text(control->handle, &text)) return;
    vbvrt_string_drop(control->standard->text);
    control->standard->text = text;
    control->standard->items.index = -1;
    ui_raise_control(control, EVENT_CHANGE, NULL);
}

static void list_clicked(UiControl *control) {
    const VbaUiStandardHost *host = host_for(control);
    UiItems *items = &control->standard->items;
    items->index = host->get_index(control->handle);
    if (control->kind == UI_DRIVES) {
        ui_files_selected(control);
        return;
    }
    if (control->kind == UI_COMBO && show_item_text(control)) return;
    for (int32_t i = 0; i < items->count; i++) items->items[i].selected = host->item_selected(control->handle, i);
    ui_raise_control(control, EVENT_CLICK, NULL);
}

/* The caller holds the control. Values are current before the event starts. */
void ui_standard_change(UiControl *control, enum VbaUiChange change, int32_t item) {
    UiStandard *standard = control->standard;
    if (!host_for(control)) return;
    switch (change) {
    case VBA_UI_CLICKED:
        if (is_list(control) || is_combo(control)) {
            list_clicked(control);
        } else if (control->kind == UI_OPTION) {
            if (standard->value) return;
            if (show_value(control, 1) || release_options(control)) return;
            ui_raise_control(control, EVENT_CLICK, NULL);
        } else {
            /* A click on a grayed check box clears it. */
            if (show_value(control, !standard->value)) return;
            ui_raise_control(control, EVENT_CLICK, NULL);
        }
        return;
    case VBA_UI_DOUBLE_CLICKED:
        if (control->kind == UI_DIRECTORIES) ui_files_opened(control);
        else ui_raise_control(control, EVENT_DBLCLICK, NULL);
        return;
    case VBA_UI_CHANGED: case VBA_UI_SCROLLED:
        if (change == VBA_UI_CHANGED && (control->kind == UI_TEXT || control->kind == UI_COMBO)) {
            text_edited(control);
            return;
        }
        if (is_list(control) || is_combo(control)) {
            standard->top = ui_standard_top(control);
            ui_raise_control(control, EVENT_SCROLL, NULL);
            return;
        }
        standard->value = item;
        ui_raise_control(control, change == VBA_UI_CHANGED ? EVENT_CHANGE : EVENT_SCROLL, NULL);
        return;
    case VBA_UI_DROPPED_DOWN:
        ui_raise_control(control, EVENT_DROPDOWN, NULL);
        return;
    case VBA_UI_ITEM_CHECKED: {
        if (item < 0 || item >= standard->items.count) return;
        UiItem *checked = standard->items.items + item;
        checked->selected = !checked->selected;
        host_for(control)->select_item(control->handle, item, checked->selected);
        int16_t position = (int16_t)item;
        void *arguments[] = {&position};
        ui_raise_control(control, EVENT_ITEMCHECK, arguments);
        return;
    }
    }
}

int ui_standard_fixed_height(const UiControl *control) {
    return is_combo(control) && control->standard->look.style != 1;
}

static int is_simple_combo(const UiControl *control) {
    return control->kind == UI_COMBO && control->standard->look.style == 1;
}

int ui_standard_minimum(const UiControl *control, int vertical) {
    int line = control->standard->line_height;
    switch (control->kind) {
    case UI_TEXT: return vertical ? line + (line < 16 ? line : 16) / 2 : 10;
    case UI_CHECK: case UI_OPTION: return vertical ? line : 5;
    case UI_COMBO:
        if (!vertical) return 26;
        return is_simple_combo(control) ? line + (line < 16 ? line : 16) / 2 : line + 8;
    case UI_LIST: return vertical ? line + 4 : 9;
    case UI_DRIVES: return vertical ? line + 8 : 18;
    case UI_DIRECTORIES: return vertical ? line + 8 : 9;
    case UI_FILES: return vertical ? line + 2 : 7;
    case UI_DATA: return vertical ? line + 7 : 7;
    default: return 2;
    }
}

/* Check boxes and the symbols of directories need more than a line of text. */
static int row_height(const UiControl *control) {
    const UiStandard *standard = control->standard;
    int more = control->kind == UI_DIRECTORIES ? 2 : control->kind == UI_LIST && standard->look.style ? 4 : 0;
    return standard->line_height + more;
}

/* The size of the native control in pixels. */
static void native_size(const UiControl *control, const VbaUiRect *bounds, int *wide, int *high) {
    int line = control->standard->line_height;
    int width = ui_pixels(bounds->width), height = ui_pixels(bounds->height);
    *wide = ui_standard_minimum(control, 0);
    *high = ui_standard_minimum(control, 1);
    if (*wide < width) *wide = width;
    if (is_simple_combo(control)) {
        int items = (height - *high - 4) / line; /* Below the text. */
        if (items > 0) *high += items * line + 4;
        return;
    }
    if (control->kind == UI_DIRECTORIES || control->kind == UI_FILES) {
        int directories = control->kind == UI_DIRECTORIES;
        int row = row_height(control);
        int items = (height - (directories ? 4 : 6)) / row;
        if (items > 0) *high = items * row + 6;
        return;
    }
    if (*high < height && !ui_standard_fixed_height(control)) *high = height;
    if (control->kind == UI_LIST && control->standard->integral) *high = (*high - 4) / line * line + 4;
}

/* An unchanged number of pixels keeps the twips. */
static void adopt(int32_t *twips, int extent) {
    if (ui_pixels(*twips) != extent) *twips = extent * 15;
}

void ui_standard_fit(UiControl *control, ControlState *state) {
    int whole_items = is_simple_combo(control) || (is_list(control) && control->standard->integral);
    if (!state->placed && !whole_items) return;
    int wide, high;
    native_size(control, &state->bounds, &wide, &high);
    adopt(&state->bounds.width, wide);
    adopt(&state->bounds.height, high);
}

int32_t ui_standard_show(UiControl *control, ControlState *state) {
    const VbaUiStandardHost *host = host_for(control);
    if (!host) return 0;
    int line = host->text_height(control->handle);
    if (line > 0) control->standard->line_height = line;
    int wide, high;
    native_size(control, &state->bounds, &wide, &high);
    ui_standard_fit(control, state);

    if (control->kind == UI_CHECK || control->kind == UI_OPTION || control->kind == UI_DATA) {
        VbaString caption = {.data = state->caption.value.pointer};
        int32_t error = host->set_text(control->handle, &caption);
        if (error) return error;
    }
    VbaUiRect bounds = {ui_pixels(state->bounds.left), ui_pixels(state->bounds.top), wide, high};
    int32_t error = host->place(control->handle, bounds, state->enabled, state->visible);
    if (error || control->kind != UI_DIRECTORIES || control->standard->files.placed) return error;
    /* The list was too small when it selected its path. */
    control->standard->files.placed = 1;
    host->set_index(control->handle, -1);
    error = host->set_option(control->handle, VBA_UI_TOP, 0);
    ui_standard_show_index(control);
    return error;
}

int32_t ui_standard_loaded(UiControl *control) {
    return control->kind == UI_OPTION && control->standard->value ? release_options(control) : 0;
}

static int32_t set_index(void *error, UiControl *control, int32_t index) {
    if (ui_is_files(control)) return ui_files_set_index(error, control, index);
    UiStandard *standard = control->standard;
    UiItems *items = &standard->items;
    if (index < -1 || index >= items->count) return 380;
    /* The caret of a multiple selection cannot leave the list. */
    int kept = items->several && index < 0;
    if (kept) index = items->index;
    if (index == items->index && !kept) return 0;
    items->index = index;
    if (control->kind == UI_COMBO) {
        int32_t status = show_item_text(control);
        if (status) return status;
    }
    const VbaUiStandardHost *host = host_for(control);
    if (host) host->set_index(control->handle, index);
    return ui_raise_now(error, control, EVENT_CLICK, NULL);
}

static int32_t item_range(const UiControl *control, int32_t position) {
    return position < 0 || position >= control->standard->items.count ? 381 : 0;
}

static int is_selected(const UiControl *control, int32_t position) {
    const UiItems *items = &control->standard->items;
    return items->several ? items->items[position].selected : items->index == position;
}

static int32_t select_item(void *error, UiControl *control, int32_t position, int selected) {
    UiItems *items = &control->standard->items;
    int32_t status = item_range(control, position);
    if (status) return status;
    if (is_selected(control, position) == selected) return 0;
    if (!items->several) return set_index(error, control, selected ? position : -1);
    items->items[position].selected = selected;
    if (selected) items->index = position;
    const VbaUiStandardHost *host = host_for(control);
    if (host) {
        host->select_item(control->handle, position, selected);
        if (selected) host->set_index(control->handle, position);
    }
    if (control->standard->look.style) {
        int16_t item = (int16_t)position;
        void *arguments[] = {&item};
        status = ui_raise_now(error, control, EVENT_ITEMCHECK, arguments);
        if (status) return status;
    }
    return ui_raise_now(error, control, EVENT_CLICK, NULL);
}

static int32_t insert_item(
    UiControl *control, const VbaString *text, int32_t position, const VbaLocale *locale
) {
    UiItems *items = &control->standard->items;
    int32_t error = ui_items_insert(items, text, position, locale);
    if (error) return error;
    const VbaUiStandardHost *host = host_for(control);
    if (!host) return 0;
    position = items->new_index;
    error = host->insert_item(control->handle, position, &items->items[position].text);
    if (error) ui_items_remove(items, position);
    return error;
}

static int32_t read_number(const uint16_t *list, int32_t count, int32_t *at) {
    int64_t n = 0;
    int negative = *at < count && list[*at] == '-';
    if (negative) ++*at;
    while (*at < count && list[*at] >= '0' && list[*at] <= '9' && n <= INT32_MAX) {
        n = n * 10 + (list[(*at)++] - '0');
    }
    if (*at < count) ++*at; /* The colon. */
    return (int32_t)(negative ? -n : n);
}

/* Adds the items of the designer file, written by itemList in
   compiler/form_resources.go. In a sorted list box each number stays with its
   text. In a sorted combo box the numbers keep their positions, as in VB6. */
static int32_t fill_items(UiControl *control, const VbaString *text, const VbaLocale *locale) {
    UiItems *items = &control->standard->items;
    VbaStringView view = vbvrt_string_view(text);
    const uint16_t *list = view.data;
    int32_t count = (int32_t)view.length;
    int by_position = control->kind == UI_COMBO;
    for (int32_t at = 0; at < count;) {
        int32_t data = read_number(list, count, &at);
        int32_t length = read_number(list, count, &at);
        if (length < 0 || length > count - at) return 5;
        VbaStringView part = {.data = list + at, .length = (uint32_t)length};
        VbaString item = {0};
        int32_t error = vbvrt_string_from_view(&item, &part);
        if (error) return error;
        error = insert_item(control, &item, UI_ITEM_AUTOMATIC, locale);
        vbvrt_string_drop(item);
        if (error) return error;
        if (!by_position) items->items[items->new_index].data = data;
        at += length;
    }
    if (by_position) {
        for (int32_t at = 0, n = 0; at < count; n++) {
            items->items[n].data = read_number(list, count, &at);
            int32_t length = read_number(list, count, &at);
            at += length;
        }
    }
    items->new_index = -1;
    return 0;
}

/* The first item can be the last that leaves no empty lines below. */
static int32_t last_top(const UiControl *control) {
    const UiStandard *standard = control->standard;
    int lines = (ui_pixels(control->state.bounds.height) - 4) / row_height(control);
    if (ui_standard_fixed_height(control)) lines = 8; /* What VB6 shows in a list that drops down. */
    return standard->items.count > lines ? standard->items.count - lines : 0;
}

static int32_t remove_item(UiControl *control, int32_t position) {
    UiItems *items = &control->standard->items;
    int current = position == items->index;
    int32_t error = ui_items_remove(items, position);
    if (error) return error;
    const VbaUiStandardHost *host = host_for(control);
    if (host) host->remove_item(control->handle, position);
    if (is_list(control) && ui_standard_top(control) > last_top(control)) {
        error = ui_standard_scroll(control, last_top(control));
        if (error) return error;
    }
    if (!current || control->kind != UI_COMBO) return 0;
    error = show_item_text(control);
    return error || !host ? error : host->set_text(control->handle, &control->standard->text);
}

static int32_t clear_items(UiControl *control) {
    UiStandard *standard = control->standard;
    ui_items_clear(&standard->items);
    if (standard->look.multi_select) standard->items.index = 0;
    const VbaUiStandardHost *host = host_for(control);
    if (host) host->remove_item(control->handle, -1);
    if (control->kind != UI_COMBO) return 0;
    vbvrt_string_drop(standard->text);
    standard->text = (VbaString){0};
    return host ? host->set_text(control->handle, &standard->text) : 0;
}

static int32_t rename_item(UiControl *control, int32_t position, const VbaString *text, const VbaLocale *locale) {
    UiItems *items = &control->standard->items;
    if (position == items->count) return insert_item(control, text, position, locale);
    int32_t error = ui_items_rename(items, position, text);
    if (error) return error;
    int current = position == items->index;
    if (current && control->kind == UI_COMBO) error = show_item_text(control);
    const VbaUiStandardHost *host = host_for(control);
    if (error || !host) return error;
    host->remove_item(control->handle, position);
    error = host->insert_item(control->handle, position, &items->items[position].text);
    if (error) return error;
    if (items->items[position].selected) host->select_item(control->handle, position, 1);
    if (current) host->set_index(control->handle, position);
    return 0;
}

static int32_t get_text(VbaString *out, UiControl *control, int16_t which) {
    UiStandard *standard = control->standard;
    if (which == 2) {
        int32_t start, length;
        int32_t error = ui_standard_selection(control, &start, &length);
        if (error) return error;
        VbaStringView view = vbvrt_string_view(&standard->text);
        view.data += start;
        view.length = (uint32_t)length;
        return vbvrt_string_from_view(out, &view);
    }
    if (which > 2) return ui_files_get_text(out, control, which);
    if (control->kind != UI_LIST) return vbvrt_string_copy_construct(out, &standard->text);
    const UiItems *items = &standard->items;
    static const VbaString empty;
    int shown = items->index >= 0 && items->index < items->count;
    return vbvrt_string_copy_construct(out, shown ? &items->items[items->index].text : &empty);
}

/* Assigning Text to a list selects the item with this text. */
static int32_t select_text_item(void *error, UiControl *control, const VbaString *text, const VbaLocale *locale) {
    UiItems *items = &control->standard->items;
    int32_t found;
    int32_t status = ui_items_find(&found, items, text, locale);
    if (status) return status;
    if (found < 0 && control->kind == UI_COMBO) {
        if (!control->form || control->form->building_layout) return 0; /* The file's text without its items. */
        static const uint16_t message[] = u"'Text' property is read-only";
        return vbvrt_err_describe(383, message, sizeof(message) / sizeof(*message) - 1);
    }
    if (!items->several) {
        items->index = found;
        if (control->kind == UI_COMBO) status = show_item_text(control);
        if (status) return status;
        const VbaUiStandardHost *host = host_for(control);
        if (host) host->set_index(control->handle, found);
    }
    return ui_raise_now(error, control, EVENT_CLICK, NULL);
}

static int32_t set_text(
    void *error, UiControl *control, int16_t which, const VbaString *value, const VbaLocale *locale
) {
    UiStandard *standard = control->standard;
    if (which > 2) return ui_files_set_text(error, control, which, value);
    if (which == 2) return ui_standard_replace_selection(error, control, value);
    if (control->kind == UI_LIST || (control->kind == UI_COMBO && standard->look.style == 2)) {
        return select_text_item(error, control, value, locale);
    }
    if (vbvrt_compare_bstr(standard->text.data, value->data)) standard->items.index = -1;
    return ui_standard_set_text(error, control, value);
}

/* The numbers of runtime/layer_04/classes/shared/Options.vb. */
enum UiOption {
    OPTION_VALUE = 1, OPTION_MIN, OPTION_MAX, OPTION_SMALL_CHANGE, OPTION_LARGE_CHANGE,
    OPTION_MAX_LENGTH, OPTION_SEL_START, OPTION_SEL_LENGTH, OPTION_LOCKED, OPTION_PASSWORD,
    OPTION_ALIGNMENT, OPTION_BORDER, OPTION_APPEARANCE, OPTION_MULTI_LINE, OPTION_SCROLL_BARS,
    OPTION_HIDE_SELECTION, OPTION_STYLE, OPTION_MULTI_SELECT, OPTION_COLUMNS, OPTION_SORTED,
    OPTION_LIST_INDEX, OPTION_LIST_COUNT, OPTION_NEW_INDEX, OPTION_TOP_INDEX,
    OPTION_SEL_COUNT, OPTION_INTEGRAL_HEIGHT, OPTION_DROPPED,
    OPTION_NORMAL, OPTION_ARCHIVE, OPTION_READ_ONLY, OPTION_HIDDEN, OPTION_SYSTEM,
    OPTION_TRANSPARENT
};

static int32_t selected_count(const UiControl *control) {
    const UiItems *items = &control->standard->items;
    return items->several ? ui_items_selected(items) : items->index >= 0;
}

/* Which files a file list box shows, or 0 for another option. */
static int file_filter(int16_t which) {
    switch (which) {
    case OPTION_NORMAL: return UI_FILES_NORMAL;
    case OPTION_ARCHIVE: return UI_FILES_ARCHIVE;
    case OPTION_READ_ONLY: return UI_FILES_READ_ONLY;
    case OPTION_HIDDEN: return UI_FILES_HIDDEN;
    case OPTION_SYSTEM: return UI_FILES_SYSTEM;
    }
    return 0;
}

int32_t ui_standard_top(const UiControl *control) {
    const VbaUiStandardHost *host = host_for(control);
    int32_t top = host ? host->get_option(control->handle, VBA_UI_TOP) : -1;
    return top < 0 ? control->standard->top : top;
}

static int32_t get_option(int32_t *out, UiControl *control, int16_t which) {
    const UiStandard *standard = control->standard;
    int32_t start = 0, length = 0;
    int32_t error = ui_files_update(control);
    if (error) return error;
    int before = control->kind == UI_DIRECTORIES ? standard->files.current + 1 : 0;
    switch (which) {
    case OPTION_VALUE: *out = standard->value; return 0;
    case OPTION_MIN: *out = standard->minimum; return 0;
    case OPTION_MAX: *out = standard->maximum; return 0;
    case OPTION_SMALL_CHANGE: *out = standard->small_change; return 0;
    case OPTION_LARGE_CHANGE: *out = standard->large_change; return 0;
    case OPTION_MAX_LENGTH: *out = standard->max_length; return 0;
    case OPTION_SEL_START: case OPTION_SEL_LENGTH: {
        error = ui_standard_selection(control, &start, &length);
        if (error) return error;
        *out = which == OPTION_SEL_START ? start : length;
        return 0;
    }
    case OPTION_LOCKED: *out = standard->locked; return 0;
    case OPTION_PASSWORD: *out = standard->password; return 0;
    case OPTION_ALIGNMENT: *out = standard->look.alignment; return 0;
    case OPTION_BORDER: *out = standard->look.border; return 0;
    case OPTION_APPEARANCE: *out = standard->look.appearance; return 0;
    case OPTION_MULTI_LINE: *out = standard->look.multi_line; return 0;
    case OPTION_SCROLL_BARS: *out = standard->look.scroll_bars; return 0;
    case OPTION_HIDE_SELECTION: *out = !standard->look.keeps_selection; return 0;
    case OPTION_STYLE: *out = standard->look.style; return 0;
    case OPTION_MULTI_SELECT: *out = standard->look.multi_select; return 0;
    case OPTION_COLUMNS: *out = standard->look.columns; return 0;
    case OPTION_SORTED: *out = standard->items.sorted; return 0;
    case OPTION_LIST_INDEX: *out = standard->items.index - before; return 0;
    case OPTION_LIST_COUNT: *out = standard->items.count - before; return 0;
    case OPTION_NEW_INDEX: *out = standard->items.new_index; return 0;
    case OPTION_TOP_INDEX: *out = ui_standard_top(control); return 0;
    case OPTION_NORMAL: case OPTION_ARCHIVE: case OPTION_READ_ONLY: case OPTION_HIDDEN: case OPTION_SYSTEM:
        *out = (standard->files.filter & file_filter(which)) != 0;
        return 0;
    case OPTION_SEL_COUNT: *out = selected_count(control); return 0;
    case OPTION_INTEGRAL_HEIGHT: *out = standard->integral; return 0;
    }
    return 5;
}

/* Changes a value that the native control can show at any time. */
static int32_t set_look(
    UiControl *control, enum VbaUiStandardOption option, int16_t *slot, int32_t value, int32_t last
) {
    if (value < 0 || value > last) return 380;
    const VbaUiStandardHost *host = host_for(control);
    int32_t error = host ? host->set_option(control->handle, option, value) : 0;
    if (error) return error;
    *slot = (int16_t)value;
    return 0;
}

static int32_t set_alignment(void *error, UiControl *control, int32_t value) {
    int text = control->kind == UI_TEXT;
    int32_t status = set_look(control, VBA_UI_ALIGNMENT, &control->standard->look.alignment, value, text ? 2 : 1);
    /* VB6 raises Change here although the text is the same. */
    return status || !text ? status : ui_raise_now(error, control, EVENT_CHANGE, NULL);
}

static int32_t set_appearance(void *error, UiControl *control, int32_t value) {
    UiStandard *standard = control->standard;
    if (standard->look.appearance == value) return 0;
    int32_t status = set_look(control, VBA_UI_APPEARANCE, &standard->look.appearance, value, 1);
    if (status) return status;
    int button = control->kind == UI_CHECK || control->kind == UI_OPTION;
    status = ui_set_back_color(control, (int32_t)(value && button ? UINT32_C(0x8000000f) : UINT32_C(0x80000005)));
    if (status || control->kind != UI_DATA) return status;
    return ui_raise_now(error, control, EVENT_RESIZE, NULL);
}

int32_t ui_standard_scroll(UiControl *control, int32_t top) {
    int32_t last = last_top(control);
    if (top > last) top = last;
    control->standard->top = top;
    const VbaUiStandardHost *host = host_for(control);
    return host ? host->set_option(control->handle, VBA_UI_TOP, top) : 0;
}

static int32_t set_top(void *error, UiControl *control, int32_t value) {
    UiItems *items = &control->standard->items;
    if (value < 0 || (control->kind == UI_COMBO && value >= items->count)) return 380;
    if (control->kind == UI_DRIVES) {
        /* VB6 selects the item here, but Drive keeps its value. */
        if (value >= items->count) return 0;
        items->index = value;
        ui_standard_show_index(control);
        return 0;
    }
    int32_t previous = ui_standard_top(control);
    int32_t status = ui_standard_scroll(control, value);
    if (status || control->standard->top == previous) return status;
    return ui_raise_now(error, control, EVENT_SCROLL, NULL);
}

static int32_t set_option(void *error, UiControl *control, int16_t which, int32_t value) {
    UiStandard *standard = control->standard;
    const VbaUiStandardHost *host = host_for(control);
    int32_t start, length;
    int32_t status = file_filter(which) ? 0 : ui_files_update(control);
    if (status) return status;
    switch (which) {
    case OPTION_VALUE: return ui_standard_set_value(error, control, value);
    case OPTION_MIN: return ui_standard_set_range(error, control, value, standard->maximum);
    case OPTION_MAX: return ui_standard_set_range(error, control, standard->minimum, value);
    case OPTION_SMALL_CHANGE: return ui_standard_set_steps(control, value, standard->large_change);
    case OPTION_LARGE_CHANGE: return ui_standard_set_steps(control, standard->small_change, value);
    case OPTION_MAX_LENGTH: return ui_standard_set_max_length(control, value);
    case OPTION_SEL_START: return ui_standard_select_text(control, value, 0);
    case OPTION_SEL_LENGTH:
        status = ui_standard_selection(control, &start, &length);
        return status ? status : ui_standard_select_text(control, start, value);
    case OPTION_LOCKED:
        if (host) status = host->set_option(control->handle, VBA_UI_LOCKED, value != 0);
        if (!status) standard->locked = value != 0;
        return status;
    case OPTION_PASSWORD:
        if (host) status = host->set_option(control->handle, VBA_UI_PASSWORD, value);
        if (!status) standard->password = (uint16_t)value;
        return status;
    case OPTION_ALIGNMENT: return set_alignment(error, control, value);
    case OPTION_BORDER: return set_look(control, VBA_UI_BORDER, &standard->look.border, value, 1);
    case OPTION_APPEARANCE: return set_appearance(error, control, value);
    case OPTION_TRANSPARENT:
        if (value < 0 || value > 1) return 380;
        if (host) status = host->set_option(control->handle, VBA_UI_TRANSPARENT, value);
        if (status) return status;
        standard->transparent = value;
        return ui_set_back_color(control, control->back_color);
    case OPTION_COLUMNS:
        if (host && !value != !standard->look.columns) return 380;
        return set_look(control, VBA_UI_COLUMNS, &standard->look.columns, value, INT16_MAX);
    case OPTION_LIST_INDEX: return set_index(error, control, value);
    case OPTION_TOP_INDEX: return set_top(error, control, value);
    case OPTION_NORMAL: case OPTION_ARCHIVE: case OPTION_READ_ONLY: case OPTION_HIDDEN: case OPTION_SYSTEM:
        return ui_files_set_filter(control, file_filter(which), value);
    }
    return 5;
}

/* The designer file sets these before the native control exists. */
static int32_t design_option(UiControl *control, int16_t which, int32_t value) {
    UiStandard *standard = control->standard;
    VbaUiStandard *look = &standard->look;
    if (control->handle) return 382;
    switch (which) {
    case OPTION_MULTI_LINE:
        look->multi_line = value != 0;
        return 0;
    case OPTION_SCROLL_BARS:
        if (value < 0 || value > 3) return 380;
        look->scroll_bars = (int16_t)value;
        return 0;
    case OPTION_HIDE_SELECTION:
        look->keeps_selection = !value;
        return 0;
    case OPTION_STYLE:
        if (value < 0 || value > (control->kind == UI_COMBO ? 2 : 1)) return 380;
        look->style = (int16_t)value;
        break;
    case OPTION_MULTI_SELECT:
        if (value < 0 || value > 2) return 380;
        look->multi_select = (int16_t)value;
        break;
    case OPTION_SORTED:
        standard->items.sorted = value != 0;
        return 0;
    case OPTION_INTEGRAL_HEIGHT:
        standard->integral = value != 0;
        return 0;
    default:
        return 5;
    }
    standard->items.several = is_list(control) && (look->style || look->multi_select);
    return 0;
}

/* The members of the VB classes. */
#define STATE() \
    UiControl *control; \
    int32_t status = ui_control_state(self, &control); \
    if (status) return status;

#define STANDARD_VALUES(kind) \
int32_t vbv_native_vb_##kind##_vambasget_method( \
    void *error, int32_t *out, VbaObject *self, int16_t which, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    STATE() \
    return get_option(out, control, which); \
} \
int32_t vbv_native_vb_##kind##_vambasset_method( \
    void *error, VbaObject *self, int16_t which, int32_t value, const VbaLocale *locale \
) { \
    (void)locale; \
    STATE() \
    return set_option(error, control, which, value); \
}

#define STANDARD(kind) \
STANDARD_VALUES(kind) \
int32_t vbv_native_vb_##kind##_vambasdesign_method( \
    void *error, VbaObject *self, int16_t which, int32_t value, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    STATE() \
    return design_option(control, which, value); \
}

#define STANDARD_TEXT(kind) \
int32_t vbv_native_vb_##kind##_vambasgettext_method( \
    void *error, VbaString *out, VbaObject *self, int16_t which, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    STATE() \
    return get_text(out, control, which); \
} \
int32_t vbv_native_vb_##kind##_vambassettext_method( \
    void *error, VbaObject *self, int16_t which, const VbaString *value, const VbaLocale *locale \
) { \
    STATE() \
    return set_text(error, control, which, value, locale); \
}

#define STANDARD_ITEMS(kind) \
int32_t vbv_native_vb_##kind##_vambasinsert_method( \
    void *error, VbaObject *self, const VbaString *text, int32_t position, int16_t given, \
    const VbaLocale *locale \
) { \
    (void)error; \
    STATE() \
    if (given && position < 0) return 5; \
    return insert_item(control, text, given ? position : UI_ITEM_AUTOMATIC, locale); \
} \
int32_t vbv_native_vb_##kind##_vambasfill_method( \
    void *error, VbaObject *self, const VbaString *list, const VbaLocale *locale \
) { \
    (void)error; \
    STATE() \
    return fill_items(control, list, locale); \
} \
int32_t vbv_native_vb_##kind##_vambasdelete_method( \
    void *error, VbaObject *self, int32_t position, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    STATE() \
    return remove_item(control, position); \
} \
int32_t vbv_native_vb_##kind##_clear_method(void *error, VbaObject *self, const VbaLocale *locale) { \
    (void)error; \
    (void)locale; \
    STATE() \
    return clear_items(control); \
} \
int32_t vbv_native_vb_##kind##_list_get( \
    void *error, VbaString *out, VbaObject *self, int16_t position, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    STATE() \
    static const VbaString empty; \
    int missing = item_range(control, position) != 0; \
    return vbvrt_string_copy_construct(out, missing ? &empty : &control->standard->items.items[position].text); \
} \
int32_t vbv_native_vb_##kind##_list_let( \
    void *error, VbaObject *self, int16_t position, const VbaString *text, const VbaLocale *locale \
) { \
    (void)error; \
    STATE() \
    return rename_item(control, position, text, locale); \
} \
int32_t vbv_native_vb_##kind##_itemdata_get( \
    void *error, int32_t *out, VbaObject *self, int16_t position, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    STATE() \
    status = item_range(control, position); \
    if (!status) *out = control->standard->items.items[position].data; \
    return status; \
} \
int32_t vbv_native_vb_##kind##_itemdata_let( \
    void *error, VbaObject *self, int16_t position, int32_t value, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    STATE() \
    status = item_range(control, position); \
    if (!status) control->standard->items.items[position].data = value; \
    return status; \
}

STANDARD(textbox)
STANDARD(checkbox)
STANDARD(optionbutton)
STANDARD(combobox)
STANDARD(listbox)
STANDARD(hscrollbar)
STANDARD(vscrollbar)
STANDARD(drivelistbox)
STANDARD(dirlistbox)
STANDARD(filelistbox)
STANDARD_VALUES(data)
STANDARD(ole)
STANDARD_TEXT(textbox)
STANDARD_TEXT(combobox)
STANDARD_TEXT(listbox)
STANDARD_TEXT(drivelistbox)
STANDARD_TEXT(dirlistbox)
STANDARD_TEXT(filelistbox)
STANDARD_ITEMS(combobox)
STANDARD_ITEMS(listbox)

#define STANDARD_SELECTED(kind) \
int32_t vbv_native_vb_##kind##_selected_get( \
    void *error, int16_t *out, VbaObject *self, int16_t position, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    STATE() \
    status = ui_files_update(control); \
    if (!status) status = item_range(control, position); \
    if (!status) *out = is_selected(control, position) ? -1 : 0; \
    return status; \
} \
int32_t vbv_native_vb_##kind##_selected_let( \
    void *error, VbaObject *self, int16_t position, int16_t value, const VbaLocale *locale \
) { \
    (void)locale; \
    STATE() \
    status = ui_files_update(control); \
    if (status) return status; \
    return select_item(error, control, position, value != 0); \
}

STANDARD_SELECTED(listbox)
STANDARD_SELECTED(filelistbox)

/* The directory list box also has the directories down to its path, at -1 and before. */
static int32_t file_item(VbaString *out, UiControl *control, int16_t position) {
    static const VbaString empty;
    int32_t error = ui_files_update(control);
    if (error) return error;
    if (control->kind == UI_DIRECTORIES) {
        return ui_files_directory(out, control, position + control->standard->files.current + 1);
    }
    int missing = item_range(control, position) != 0;
    return vbvrt_string_copy_construct(out, missing ? &empty : &control->standard->items.items[position].text);
}

#define FILE_ITEMS(kind) \
int32_t vbv_native_vb_##kind##_list_get( \
    void *error, VbaString *out, VbaObject *self, int16_t position, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    STATE() \
    return file_item(out, control, position); \
}

FILE_ITEMS(drivelistbox)
FILE_ITEMS(dirlistbox)
FILE_ITEMS(filelistbox)
