#include "ui_gtk.h"
#if defined(__linux__)
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

/* GtkTreeIter and GtkTextIter are caller-allocated; both fit in this. */
typedef union {
    void *align;
    unsigned char bytes[128];
} GtkIter;

/* The host treats a control as a GtkButton, which is therefore the first member. */
typedef struct {
    GtkButton base;
    VbaUiStandard look;
    int quiet; /* The program is changing the control. */
    void *inner;  /* The widget that has the contents. */
    void *buffer; /* Of a multiline text box. */
    void *store;  /* The items of a list box. */
    void *unset;  /* The hidden option button that is on when this one is off. */
    int32_t max_length;
    int32_t minimum, maximum, small_change, large_change, value;
    int scrolling;
    int32_t scroll_start;
    int32_t current; /* The last item of the path in a list of directories. */
    void *label;     /* The caption of a data control. */
    int unselected;  /* No row was selected before the list took the focus. */
    int32_t top;     /* The first visible item when the user scrolled last. */
    int32_t wanted;  /* The one that the program chose since then, or -1. GTK scrolls later. */
} GtkStandard;

static struct {
    void *(*event_box_new)(void);
    void (*event_box_set_visible_window)(void *, int);
    void *(*label_new)(const char *);
    void (*label_set_text)(void *, const char *);
    void (*label_set_xalign)(void *, float);
    void (*label_set_ellipsize)(void *, int);
    void (*widget_set_margin_start)(void *, int);
    void (*widget_set_margin_end)(void *, int);
    int (*widget_get_allocated_width)(void *);
    int (*widget_get_allocated_height)(void *);
    void (*widget_queue_draw)(void *);
    void (*cairo_set_source_rgba)(void *, double, double, double, double);
    void (*cairo_set_line_width)(void *, double);
    void (*cairo_rectangle)(void *, double, double, double, double);
    void (*cairo_move_to)(void *, double, double);
    void (*cairo_line_to)(void *, double, double);
    void (*cairo_fill)(void *);
    void (*cairo_stroke)(void *);
    void *(*entry_new)(void);
    void (*entry_set_max_length)(void *, int);
    void (*entry_set_visibility)(void *, int);
    void (*entry_set_invisible_char)(void *, uint32_t);
    void (*entry_set_alignment)(void *, float);
    void (*entry_set_has_frame)(void *, int);
    void (*editable_set_editable)(void *, int);
    void (*editable_select_region)(void *, int, int);
    int (*editable_get_selection_bounds)(void *, int *, int *);
    int (*editable_get_position)(void *);
    char *(*editable_get_chars)(void *, int, int);
    void (*editable_delete_text)(void *, int, int);
    void (*editable_insert_text)(void *, const char *, int, int *);
    void *(*scrolled_window_new)(void *, void *);
    void (*scrolled_window_set_policy)(void *, int, int);
    void (*scrolled_window_set_shadow_type)(void *, int);
    void *(*text_view_new)(void);
    void *(*text_view_get_buffer)(void *);
    void (*text_view_set_editable)(void *, int);
    void (*text_view_set_wrap_mode)(void *, int);
    void (*text_view_set_justification)(void *, int);
    void (*text_buffer_set_text)(void *, const char *, int);
    void (*text_buffer_get_bounds)(void *, void *, void *);
    char *(*text_buffer_get_text)(void *, void *, void *, int);
    int (*text_buffer_get_char_count)(void *);
    int (*text_buffer_get_selection_bounds)(void *, void *, void *);
    void (*text_buffer_get_iter_at_offset)(void *, void *, int);
    void (*text_buffer_select_range)(void *, void *, void *);
    int (*text_buffer_delete_selection)(void *, int, int);
    void (*text_buffer_insert_at_cursor)(void *, const char *, int);
    int (*text_iter_get_offset)(void *);
    void *(*check_button_new)(void);
    void *(*radio_button_new)(void *);
    void *(*radio_button_new_from_widget)(void *);
    void (*toggle_button_set_active)(void *, int);
    void (*toggle_button_set_inconsistent)(void *, int);
    void (*toggle_button_set_mode)(void *, int);
    void (*button_set_label)(void *, const char *);
    void (*button_set_use_underline)(void *, int);
    void *(*combo_box_text_new)(void);
    void *(*combo_box_text_new_with_entry)(void);
    void (*combo_box_text_insert_text)(void *, int, const char *);
    void (*combo_box_text_remove)(void *, int);
    void (*combo_box_text_remove_all)(void *);
    void (*combo_box_set_active)(void *, int);
    int (*combo_box_get_active)(void *);
    void (*combo_box_popup)(void *);
    void (*combo_box_popdown)(void *);
    void *(*bin_get_child)(void *);
    void (*container_add)(void *, void *);
    void (*container_forall)(void *, void (*)(void *, void *), void *);
    void *(*list_store_newv)(int, uintptr_t *);
    void (*list_store_insert_with_values)(void *, void *, int, ...);
    void (*list_store_set)(void *, void *, ...);
    int (*list_store_remove)(void *, void *);
    void (*list_store_clear)(void *);
    int (*tree_model_iter_nth_child)(void *, void *, void *, int);
    void (*tree_model_get)(void *, void *, ...);
    void *(*tree_view_new_with_model)(void *);
    void (*tree_view_set_headers_visible)(void *, int);
    void (*tree_view_set_enable_search)(void *, int);
    int (*tree_view_insert_column_with_attributes)(void *, int, const char *, void *, ...);
    void *(*tree_view_get_selection)(void *);
    void (*tree_view_set_cursor)(void *, void *, void *, int);
    void (*tree_view_get_cursor)(void *, void **, void **);
    void (*tree_view_scroll_to_cell)(void *, void *, void *, int, float, float);
    int (*tree_view_get_visible_range)(void *, void **, void **);
    void (*tree_selection_set_mode)(void *, int);
    void (*tree_selection_select_path)(void *, void *);
    void (*tree_selection_unselect_path)(void *, void *);
    void (*tree_selection_unselect_all)(void *);
    int (*tree_selection_path_is_selected)(void *, void *);
    int (*tree_selection_get_selected)(void *, void *, void *);
    void *(*tree_model_get_path)(void *, void *);
    void *(*tree_path_new_from_indices)(int, ...);
    int *(*tree_path_get_indices)(void *);
    void (*tree_path_free)(void *);
    void *(*cell_renderer_text_new)(void);
    void *(*cell_renderer_toggle_new)(void);
    void *(*adjustment_new)(double, double, double, double, double, double);
    void (*adjustment_configure)(void *, double, double, double, double, double, double);
    void *(*scrollbar_new)(int, void *);
    void *(*range_get_adjustment)(void *);
    void (*range_set_inverted)(void *, int);
    void *(*widget_create_pango_layout)(void *, const char *);
    void (*pango_layout_get_pixel_size)(void *, int *, int *);
    void (*pango_layout_set_font_description)(void *, const void *);
    void (*widget_show)(void *);
    void (*widget_hide)(void *);
    void (*widget_destroy)(void *);
    void (*widget_set_sensitive)(void *, int);
    void (*widget_set_size_request)(void *, int, int);
    int (*widget_is_visible)(void *);
    void (*widget_set_can_focus)(void *, int);
    void (*fixed_put)(void *, void *, int, int);
    void (*fixed_move)(void *, void *, int, int);
    int (*event_get_event_type)(void *);
    void *(*get_current_event)(void);
    void (*event_free)(void *);
    int (*event_get_keyval)(void *, uint32_t *);
    void *(*scrolled_window_get_vadjustment)(void *);
    void *(*object_ref)(void *);
    void *(*object_ref_sink)(void *);
    void (*object_unref)(void *);
    void (*object_set_data)(void *, const char *, void *);
    void *(*object_get_data)(void *, const char *);
    unsigned long (*signal_connect_data)(
        void *, const char *, void (*)(void), void *, void (*)(void *, void *), int
    );
    void (*signal_stop_emission_by_name)(void *, const char *);
    const char *(*type_name_from_instance)(void *);
    uint16_t *(*utf8_to_utf16)(const char *, long, long *, long *, void **);
    void (*gfree)(void *);
} gtk;

static int32_t load(void) {
    static int loaded;
    if (loaded) return 0;
    void *library;
    int32_t error = ui_gtk_library(&library);
    if (error) return error;
#define LOAD(field, name) \
    do { \
        *(void **)&gtk.field = dlsym(library, name); \
        if (!gtk.field) return 429; \
    } while (0)
#define GTK(field) LOAD(field, "gtk_" #field)
    GTK(event_box_new); GTK(event_box_set_visible_window); GTK(label_new);
    GTK(label_set_text); GTK(label_set_xalign); GTK(label_set_ellipsize);
    GTK(widget_set_margin_start); GTK(widget_set_margin_end); GTK(widget_get_allocated_width);
    GTK(widget_get_allocated_height); GTK(widget_queue_draw);
    LOAD(cairo_set_source_rgba, "cairo_set_source_rgba");
    LOAD(cairo_set_line_width, "cairo_set_line_width");
    LOAD(cairo_rectangle, "cairo_rectangle");
    LOAD(cairo_move_to, "cairo_move_to");
    LOAD(cairo_line_to, "cairo_line_to");
    LOAD(cairo_fill, "cairo_fill");
    LOAD(cairo_stroke, "cairo_stroke");
    GTK(entry_new); GTK(entry_set_max_length); GTK(entry_set_visibility); GTK(entry_set_invisible_char);
    GTK(entry_set_alignment); GTK(entry_set_has_frame);
    GTK(editable_set_editable); GTK(editable_select_region); GTK(editable_get_selection_bounds);
    GTK(editable_get_position); GTK(editable_get_chars); GTK(editable_delete_text); GTK(editable_insert_text);
    GTK(scrolled_window_new); GTK(scrolled_window_set_policy); GTK(scrolled_window_set_shadow_type);
    GTK(text_view_new); GTK(text_view_get_buffer); GTK(text_view_set_editable); GTK(text_view_set_wrap_mode);
    GTK(text_view_set_justification); GTK(text_buffer_set_text); GTK(text_buffer_get_bounds);
    GTK(text_buffer_get_text); GTK(text_buffer_get_char_count); GTK(text_buffer_get_selection_bounds);
    GTK(text_buffer_get_iter_at_offset); GTK(text_buffer_select_range); GTK(text_buffer_delete_selection);
    GTK(text_buffer_insert_at_cursor); GTK(text_iter_get_offset);
    GTK(check_button_new); GTK(radio_button_new); GTK(radio_button_new_from_widget);
    GTK(toggle_button_set_active); GTK(toggle_button_set_inconsistent); GTK(toggle_button_set_mode);
    GTK(button_set_label); GTK(button_set_use_underline);
    GTK(combo_box_text_new); GTK(combo_box_text_new_with_entry); GTK(combo_box_text_insert_text);
    GTK(combo_box_text_remove); GTK(combo_box_text_remove_all); GTK(combo_box_set_active);
    GTK(combo_box_get_active); GTK(combo_box_popup); GTK(combo_box_popdown);
    GTK(bin_get_child); GTK(container_add); GTK(container_forall);
    GTK(list_store_newv); GTK(list_store_insert_with_values); GTK(list_store_set); GTK(list_store_remove);
    GTK(list_store_clear); GTK(tree_model_iter_nth_child); GTK(tree_model_get); GTK(tree_model_get_path);
    GTK(tree_view_new_with_model); GTK(tree_view_set_headers_visible); GTK(tree_view_set_enable_search);
    GTK(tree_view_insert_column_with_attributes); GTK(tree_view_get_selection); GTK(tree_view_set_cursor);
    GTK(tree_view_get_cursor); GTK(tree_view_scroll_to_cell); GTK(tree_view_get_visible_range);
    GTK(tree_selection_set_mode); GTK(tree_selection_select_path); GTK(tree_selection_unselect_path);
    GTK(tree_selection_unselect_all); GTK(tree_selection_path_is_selected); GTK(tree_selection_get_selected);
    GTK(tree_path_new_from_indices); GTK(tree_path_get_indices); GTK(tree_path_free);
    GTK(cell_renderer_text_new); GTK(cell_renderer_toggle_new);
    GTK(adjustment_new); GTK(adjustment_configure); GTK(scrollbar_new); GTK(range_get_adjustment);
    GTK(range_set_inverted); GTK(widget_create_pango_layout);
    GTK(widget_show); GTK(widget_hide); GTK(widget_destroy); GTK(widget_set_sensitive);
    GTK(widget_set_size_request); GTK(widget_is_visible); GTK(widget_set_can_focus);
    GTK(fixed_put); GTK(fixed_move);
    LOAD(event_get_event_type, "gdk_event_get_event_type");
    LOAD(event_free, "gdk_event_free");
    LOAD(event_get_keyval, "gdk_event_get_keyval");
    GTK(get_current_event); GTK(scrolled_window_get_vadjustment);
    LOAD(pango_layout_get_pixel_size, "pango_layout_get_pixel_size");
    LOAD(pango_layout_set_font_description, "pango_layout_set_font_description");
    LOAD(object_ref, "g_object_ref");
    LOAD(object_ref_sink, "g_object_ref_sink");
    LOAD(object_unref, "g_object_unref");
    LOAD(object_set_data, "g_object_set_data");
    LOAD(object_get_data, "g_object_get_data");
    LOAD(signal_connect_data, "g_signal_connect_data");
    LOAD(signal_stop_emission_by_name, "g_signal_stop_emission_by_name");
    LOAD(type_name_from_instance, "g_type_name_from_instance");
    LOAD(utf8_to_utf16, "g_utf8_to_utf16");
    LOAD(gfree, "g_free");
#undef GTK
#undef LOAD
    loaded = 1;
    return 0;
}

static void connect(void *widget, const char *signal, void (*handler)(void), void *data) {
    gtk.signal_connect_data(widget, signal, handler, data, NULL, 0);
}

static void report(GtkStandard *control, enum VbaUiChange change, int32_t item) {
    const GtkInput *input = &control->base.input;
    if (input->events && !control->quiet) input->events->change(input->events_context, change, item);
}

static void text_changed(void *widget, void *data) {
    (void)widget;
    report(data, VBA_UI_CHANGED, 0);
}

static void button_clicked(void *widget, void *data) {
    (void)widget;
    report(data, VBA_UI_CLICKED, 0);
}

static int option_pressed(void *widget, void *event, void *data) {
    (void)widget;
    /* GDK_2BUTTON_PRESS */
    if (gtk.event_get_event_type(event) == 5) report(data, VBA_UI_DOUBLE_CLICKED, 0);
    return 0;
}

/* GTK has one signal for a selected item and for typed text. */
static void combo_changed(void *widget, void *data) {
    report(data, gtk.combo_box_get_active(widget) >= 0 ? VBA_UI_CLICKED : VBA_UI_CHANGED, 0);
}

static int combo_popup(void *widget, void *data) {
    (void)widget;
    report(data, VBA_UI_DROPPED_DOWN, 0);
    return 0;
}

static void combo_pressed(void *widget, void *data) {
    (void)widget;
    report(data, VBA_UI_DROPPED_DOWN, 0);
}

static void list_changed(void *selection, void *data) {
    (void)selection;
    report(data, VBA_UI_CLICKED, 0);
}

/* The type of the event that GTK handles now, or -1 if the program acts. */
static int current_event(void) {
    void *event = gtk.get_current_event();
    if (!event) return -1;
    int type = gtk.event_get_event_type(event);
    gtk.event_free(event);
    return type;
}

static void list_activated(void *view, void *path, void *column, void *data) {
    (void)view;
    (void)path;
    (void)column;
    if (current_event() == 8) return; /* GDK_KEY_PRESS: the Enter key does not open an item. */
    report(data, VBA_UI_DOUBLE_CLICKED, 0);
}

static int32_t get_option(void *handle, enum VbaUiStandardOption option);
static int32_t get_index(void *handle);

/* The wheel scrolls a list without an event, as in VB6. */
static void list_scrolled(void *adjustment, void *data) {
    (void)adjustment;
    GtkStandard *control = data;
    int event = current_event();
    if (event >= 0) control->wanted = -1;
    int32_t top = get_option(control, VBA_UI_TOP);
    int moved = top >= 0 && top != control->top;
    control->top = top;
    if (moved && event >= 0 && event != 31) report(control, VBA_UI_SCROLLED, 0); /* GDK_SCROLL */
}

/* GTK selects the first row of a list that takes the focus. VB6 does not. */
static void list_focusing(void *view, void *data) {
    (void)view;
    GtkStandard *control = data;
    control->quiet++;
    control->unselected = get_index(control) < 0;
}

static void list_focused(void *view, void *data) {
    GtkStandard *control = data;
    if (control->unselected) gtk.tree_selection_unselect_all(gtk.tree_view_get_selection(view));
    control->quiet--;
}

/* The first arrow key selects the first row then. */
static int list_key(void *view, void *event, void *data) {
    GtkStandard *control = data;
    uint32_t key = 0;
    if (control->look.multi_select || get_index(control) >= 0) return 0;
    if (!gtk.event_get_keyval(event, &key) || (key != 0xff52 && key != 0xff54)) return 0; /* Up, Down */
    void *path = gtk.tree_path_new_from_indices(0, -1);
    gtk.tree_view_set_cursor(view, path, NULL, 0);
    gtk.tree_path_free(path);
    return 1;
}

static void item_toggled(void *renderer, const char *path, void *data) {
    (void)renderer;
    GtkStandard *control = data;
    void *widget = control->base.widget;
    gtk.object_ref(widget);
    report(control, VBA_UI_ITEM_CHECKED, (int32_t)strtol(path, NULL, 10));
    gtk.object_unref(widget);
}

static void limit_insertion(void *buffer, void *position, const char *text, int bytes, void *data) {
    (void)position;
    const GtkStandard *control = data;
    if (control->quiet || !control->max_length) return;
    int count = gtk.text_buffer_get_char_count(buffer);
    for (int i = 0; i < bytes; i++) count += (text[i] & 0xc0) != 0x80;
    if (count > control->max_length) gtk.signal_stop_emission_by_name(buffer, "insert-text");
}

static void show_position(GtkStandard *control) {
    int32_t low = control->minimum < control->maximum ? control->minimum : control->maximum;
    int32_t high = control->minimum < control->maximum ? control->maximum : control->minimum;
    control->quiet++;
    gtk.range_set_inverted(control->inner, control->minimum > control->maximum);
    gtk.adjustment_configure(
        gtk.range_get_adjustment(control->inner), control->value, low, high,
        control->small_change, control->large_change, 0
    );
    control->quiet--;
}

/* Dragging raises Scroll, and Change once at its end. */
static int scroll(void *widget, int action, double value, void *data) {
    (void)widget;
    GtkStandard *control = data;
    int direction = control->minimum > control->maximum ? -1 : 1;
    int32_t low = direction > 0 ? control->minimum : control->maximum;
    int32_t high = direction > 0 ? control->maximum : control->minimum;
    int32_t position = control->value;
    /* A GtkScrollType. Forward means a larger value, right and down the maximum. */
    switch (action) {
    case 1: position = (int32_t)(value < 0 ? value - 0.5 : value + 0.5); break;
    case 2: position -= control->small_change; break;
    case 3: position += control->small_change; break;
    case 4: position -= control->large_change; break;
    case 5: position += control->large_change; break;
    case 6: case 10: position -= direction * control->small_change; break;
    case 7: case 11: position += direction * control->small_change; break;
    case 8: case 12: position -= direction * control->large_change; break;
    case 9: case 13: position += direction * control->large_change; break;
    case 14: position = control->minimum; break;
    case 15: position = control->maximum; break;
    default: return 1;
    }
    position = position < low ? low : position > high ? high : position;
    int32_t previous = control->value;
    if (action == 1 && !control->scrolling) {
        control->scrolling = 1;
        control->scroll_start = previous;
    }
    if (position == previous) return 1;
    control->value = position;
    show_position(control);
    report(control, action == 1 ? VBA_UI_SCROLLED : VBA_UI_CHANGED, position);
    return 1;
}

static int scroll_released(void *widget, void *event, void *data) {
    (void)widget;
    (void)event;
    GtkStandard *control = data;
    if (!control->scrolling) return 0;
    control->scrolling = 0;
    if (control->value != control->scroll_start) report(control, VBA_UI_CHANGED, control->value);
    return 0;
}

static int combo_focus(void *widget, void *event, void *data) {
    (void)widget;
    (void)event;
    const GtkInput *input = &((GtkStandard *)data)->base.input;
    if (input->events) input->events->focus(input->events_context);
    return 0;
}

/* Without an entry, the button inside a combo box takes the focus. */
static void connect_combo_button(void *widget, void *data) {
    GtkStandard *control = data;
    if (!strcmp(gtk.type_name_from_instance(widget), "GtkToggleButton")) {
        if (control->look.style == 2) connect(widget, "focus-in-event", (void (*)(void))combo_focus, control);
        connect(widget, "pressed", (void (*)(void))combo_pressed, control);
    } else if (!strcmp(gtk.type_name_from_instance(widget), "GtkBox")) {
        gtk.container_forall(widget, connect_combo_button, data);
    }
}

static void new_text(GtkStandard *control) {
    static const float alignment[] = {0, 1, 0.5};
    const VbaUiStandard *look = &control->look;
    if (!look->multi_line) {
        control->base.widget = control->inner = gtk.entry_new();
        gtk.entry_set_alignment(control->inner, alignment[look->alignment]);
        gtk.entry_set_has_frame(control->inner, look->border);
        connect(control->inner, "changed", (void (*)(void))text_changed, control);
        return;
    }
    control->base.widget = gtk.scrolled_window_new(NULL, NULL);
    control->inner = gtk.text_view_new();
    control->buffer = gtk.text_view_get_buffer(control->inner);
    /* GTK_POLICY_ALWAYS 0, GTK_POLICY_NEVER 2 */
    gtk.scrolled_window_set_policy(
        control->base.widget, look->scroll_bars & 1 ? 0 : 2, look->scroll_bars & 2 ? 0 : 3
    );
    gtk.scrolled_window_set_shadow_type(control->base.widget, look->border ? 1 : 0);
    /* Without a horizontal scroll bar, lines wrap at words. */
    gtk.text_view_set_wrap_mode(control->inner, look->scroll_bars & 1 ? 0 : 3);
    gtk.text_view_set_justification(control->inner, look->alignment);
    connect(control->buffer, "changed", (void (*)(void))text_changed, control);
    connect(control->buffer, "insert-text", (void (*)(void))limit_insertion, control);
}

static void new_button(GtkStandard *control) {
    if (control->look.kind == VBA_UI_CHECK) {
        control->inner = gtk.check_button_new();
    } else {
        control->unset = gtk.object_ref_sink(gtk.radio_button_new(NULL));
        control->inner = gtk.radio_button_new_from_widget(control->unset);
        connect(control->inner, "button-press-event", (void (*)(void))option_pressed, control);
    }
    control->base.widget = control->inner;
    if (control->look.style) gtk.toggle_button_set_mode(control->inner, 0);
    connect(control->inner, "clicked", (void (*)(void))button_clicked, control);
}

static void new_combo(GtkStandard *control) {
    int entry = control->look.style != 2;
    control->base.widget = entry ? gtk.combo_box_text_new_with_entry() : gtk.combo_box_text_new();
    control->inner = entry ? gtk.bin_get_child(control->base.widget) : control->base.widget;
    connect(control->base.widget, "changed", (void (*)(void))combo_changed, control);
    connect(control->base.widget, "popup", (void (*)(void))combo_popup, control);
    gtk.container_forall(control->base.widget, connect_combo_button, control);
}

static void new_list(GtkStandard *control) {
    uintptr_t types[] = {16 << 2, 5 << 2}; /* G_TYPE_STRING, G_TYPE_BOOLEAN */
    control->store = gtk.list_store_newv(2, types);
    control->base.widget = gtk.scrolled_window_new(NULL, NULL);
    gtk.scrolled_window_set_policy(control->base.widget, 1, 1); /* GTK_POLICY_AUTOMATIC */
    gtk.scrolled_window_set_shadow_type(control->base.widget, 1);
    control->inner = gtk.tree_view_new_with_model(control->store);
    gtk.tree_view_set_headers_visible(control->inner, 0);
    gtk.tree_view_set_enable_search(control->inner, 0);
    if (control->look.style) {
        void *check = gtk.cell_renderer_toggle_new();
        connect(check, "toggled", (void (*)(void))item_toggled, control);
        gtk.tree_view_insert_column_with_attributes(control->inner, -1, "", check, "active", 1, (char *)NULL);
    }
    gtk.tree_view_insert_column_with_attributes(
        control->inner, -1, "", gtk.cell_renderer_text_new(), "text", 0, (char *)NULL
    );
    void *selection = gtk.tree_view_get_selection(control->inner);
    /* GTK_SELECTION_SINGLE 1, GTK_SELECTION_MULTIPLE 3 */
    gtk.tree_selection_set_mode(selection, control->look.multi_select ? 3 : 1);
    connect(selection, "changed", (void (*)(void))list_changed, control);
    connect(control->inner, "row-activated", (void (*)(void))list_activated, control);
    void *adjustment = gtk.scrolled_window_get_vadjustment(control->base.widget);
    connect(adjustment, "value-changed", (void (*)(void))list_scrolled, control);
}

static void new_scroll_bar(GtkStandard *control) {
    control->inner = gtk.scrollbar_new(control->look.vertical, gtk.adjustment_new(0, 0, 32767, 1, 1, 0));
    control->base.widget = control->inner;
    gtk.widget_set_can_focus(control->inner, 1);
    connect(control->inner, "change-value", (void (*)(void))scroll, control);
    connect(control->inner, "button-release-event", (void (*)(void))scroll_released, control);
}

/* An arrow that points to the left or right, with a bar at its tip for the first or
   last record. */
static void draw_record_button(void *cairo, double left, double width, double height, int right, int bar) {
    double size = (width < height ? width : height) / 4, middle = height / 2;
    double tip = left + width / 2 + (right ? size / 2 : -size / 2);
    double base = right ? tip - size : tip + size;
    gtk.cairo_rectangle(cairo, left + 0.5, 0.5, width - 1, height - 1);
    gtk.cairo_stroke(cairo);
    gtk.cairo_move_to(cairo, tip, middle);
    gtk.cairo_line_to(cairo, base, middle - size);
    gtk.cairo_line_to(cairo, base, middle + size);
    gtk.cairo_fill(cairo);
    if (!bar) return;
    gtk.cairo_rectangle(cairo, right ? tip + 1 : tip - 2, middle - size, 1, 2 * size);
    gtk.cairo_fill(cairo);
}

static int draw_area(void *widget, void *cairo, void *data) {
    const GtkStandard *control = data;
    double width = gtk.widget_get_allocated_width(widget);
    double height = gtk.widget_get_allocated_height(widget);
    gtk.cairo_set_line_width(cairo, 1);
    gtk.cairo_set_source_rgba(cairo, 0.4, 0.4, 0.4, 1);
    if (control->look.border) {
        gtk.cairo_rectangle(cairo, 0.5, 0.5, width - 1, height - 1);
        gtk.cairo_stroke(cairo);
    }
    if (control->look.kind != VBA_UI_DATA) return 0;
    double button = height < width / 4 ? height : width / 4;
    for (int i = 0; i < 4; i++) {
        double left = i < 2 ? i * button : width - (4 - i) * button;
        draw_record_button(cairo, left, button, height, i >= 2, i == 0 || i == 3);
    }
    return 0;
}

static void new_area(GtkStandard *control) {
    void *widget = gtk.event_box_new();
    control->base.widget = control->inner = widget;
    gtk.widget_set_can_focus(widget, control->look.kind == VBA_UI_BOX);
    gtk.signal_connect_data(widget, "draw", (void (*)(void))draw_area, control, NULL, 1);
    if (control->look.kind != VBA_UI_DATA) return;
    control->label = gtk.label_new("");
    gtk.label_set_xalign(control->label, 0);
    gtk.label_set_ellipsize(control->label, 3); /* PANGO_ELLIPSIZE_END */
    gtk.container_add(widget, control->label);
    gtk.object_set_data(widget, "vambas-text", control->label);
    gtk.widget_show(control->label);
}

static int32_t create(void **out, void *container, const VbaUiStandard *look) {
    int32_t error = load();
    if (error) return error;
    GtkStandard *control = malloc(sizeof(*control));
    if (!control) return 7;
    *control = (GtkStandard){.look = *look, .maximum = 32767, .small_change = 1, .large_change = 1, .wanted = -1};
    control->base.fixed = ((GtkWindow *)container)->fixed;
    switch (look->kind) {
    case VBA_UI_TEXT: new_text(control); break;
    case VBA_UI_CHECK: case VBA_UI_OPTION: new_button(control); break;
    case VBA_UI_COMBO: new_combo(control); break;
    case VBA_UI_LIST: new_list(control); break;
    case VBA_UI_SCROLL_BAR: new_scroll_bar(control); break;
    case VBA_UI_DATA: case VBA_UI_BOX: new_area(control); break;
    }
    void *widget = control->base.widget;
    gtk.object_ref_sink(widget);
    if (control->buffer || control->store) {
        gtk.container_add(widget, control->inner);
        gtk.widget_show(control->inner);
    }
    ui_gtk_input(control->inner, &control->base.input);
    if (control->store) {
        connect(control->inner, "grab-focus", (void (*)(void))list_focusing, control);
        gtk.signal_connect_data(control->inner, "grab-focus", (void (*)(void))list_focused, control, NULL, 1);
        connect(control->inner, "key-press-event", (void (*)(void))list_key, control);
    }
    if (control->inner != widget) {
        ui_gtk_input(widget, &control->base.input);
        gtk.object_set_data(widget, "vambas-focus", control->inner);
        gtk.object_set_data(widget, "vambas-text", control->inner);
    }
    gtk.fixed_put(control->base.fixed, widget, 0, 0);
    *out = control;
    return 0;
}

static void destroy(void *handle) {
    GtkStandard *control = handle;
    control->quiet++;
    ui_gtk_end_input(control->inner);
    void *store = control->store, *unset = control->unset;
    ui_gtk_destroy(control);
    if (store) gtk.object_unref(store);
    if (unset) {
        gtk.widget_destroy(unset);
        gtk.object_unref(unset);
    }
}

static int32_t place(void *handle, VbaUiRect rect, int enabled, int visible) {
    GtkStandard *control = handle;
    void *widget = control->base.widget;
    gtk.fixed_move(control->base.fixed, widget, rect.left, rect.top);
    gtk.widget_set_size_request(widget, rect.width, rect.height);
    if (control->label) {
        int button = rect.height < rect.width / 4 ? rect.height : rect.width / 4;
        gtk.widget_set_margin_start(control->label, 2 * button);
        gtk.widget_set_margin_end(control->label, 2 * button);
    }
    gtk.widget_set_sensitive(widget, enabled);
    if (visible) gtk.widget_show(widget);
    else gtk.widget_hide(widget);
    return 0;
}

/* Marks the access key of a caption as GTK does. */
static char *mnemonic(const char *text) {
    char *out = malloc(strlen(text) * 2 + 1);
    if (!out) return NULL;
    size_t n = 0;
    for (; *text; text++) {
        if (*text == '_') out[n++] = '_';
        if (*text == '&' && text[1] != '&') {
            if (text[1]) out[n++] = '_';
            continue;
        }
        if (*text == '&') text++;
        out[n++] = *text;
    }
    out[n] = 0;
    return out;
}

static void set_selection(void *handle, int32_t start, int32_t length);

static int32_t set_text(void *handle, const VbaString *text) {
    GtkStandard *control = handle;
    char *native;
    int32_t error = ui_gtk_utf8(&native, text->data, vbvrt_bstr_len(text->data));
    if (error) return error;
    control->quiet++;
    if (control->look.kind == VBA_UI_CHECK || control->look.kind == VBA_UI_OPTION) {
        char *label = mnemonic(native);
        if (label) {
            gtk.button_set_label(control->inner, label);
            gtk.button_set_use_underline(control->inner, 1);
        } else {
            error = 7;
        }
        free(label);
    } else if (control->label) {
        gtk.label_set_text(control->label, native);
    } else if (control->buffer) {
        gtk.text_buffer_set_text(control->buffer, native, -1);
        set_selection(control, 0, 0);
    } else if (control->look.kind != VBA_UI_COMBO || control->look.style != 2) {
        /* Not gtk_entry_set_text, which keeps an equal text's selection. */
        int position = 0;
        gtk.editable_delete_text(control->inner, 0, -1);
        gtk.editable_insert_text(control->inner, native, -1, &position);
        gtk.editable_select_region(control->inner, 0, 0);
    }
    control->quiet--;
    free(native);
    return error;
}

/* The caller frees the result with g_free. */
static char *native_text(GtkStandard *control) {
    if (!control->buffer) return gtk.editable_get_chars(control->inner, 0, -1);
    GtkIter first, last;
    gtk.text_buffer_get_bounds(control->buffer, &first, &last);
    return gtk.text_buffer_get_text(control->buffer, &first, &last, 1);
}

static int32_t get_text(void *handle, VbaString *out) {
    char *native = native_text(handle);
    long length = 0;
    uint16_t *wide = gtk.utf8_to_utf16(native, -1, NULL, &length, NULL);
    gtk.gfree(native);
    if (!wide) return 7;
    out->data = vbvrt_bstr_alloc(wide, (uint32_t)length);
    gtk.gfree(wide);
    return out->data || !length ? 0 : 7;
}

/* GTK counts characters and VB UTF-16 units. Converts a position between them. */
static int converted(const char *text, int position, int to_units) {
    int characters = 0, units = 0;
    for (; *text; text++) {
        unsigned char byte = (unsigned char)*text;
        if ((byte & 0xc0) == 0x80) continue;
        if ((to_units ? characters : units) >= position) break;
        characters++;
        units += byte >= 0xf0 ? 2 : 1;
    }
    return to_units ? units : characters;
}

static int has_text(const GtkStandard *control) {
    return control->look.kind == VBA_UI_TEXT || (control->look.kind == VBA_UI_COMBO && control->look.style != 2);
}

static void set_selection(void *handle, int32_t start, int32_t length) {
    GtkStandard *control = handle;
    if (!has_text(control)) return;
    char *text = native_text(control);
    int first = converted(text, start, 0);
    int last = converted(text, start + length, 0);
    gtk.gfree(text);
    if (!control->buffer) {
        gtk.editable_select_region(control->inner, first, last);
        return;
    }
    GtkIter from, to;
    gtk.text_buffer_get_iter_at_offset(control->buffer, &from, first);
    gtk.text_buffer_get_iter_at_offset(control->buffer, &to, last);
    gtk.text_buffer_select_range(control->buffer, &to, &from);
}

static void get_selection(void *handle, int32_t *start, int32_t *length) {
    GtkStandard *control = handle;
    *start = *length = 0;
    if (!has_text(control)) return;
    int first = 0, last = 0;
    if (control->buffer) {
        GtkIter from, to;
        gtk.text_buffer_get_selection_bounds(control->buffer, &from, &to);
        first = gtk.text_iter_get_offset(&from);
        last = gtk.text_iter_get_offset(&to);
    } else if (!gtk.editable_get_selection_bounds(control->inner, &first, &last)) {
        first = last = gtk.editable_get_position(control->inner);
    }
    char *text = native_text(control);
    *start = converted(text, first, 1);
    *length = converted(text, last, 1) - *start;
    gtk.gfree(text);
}

static int32_t replace_selection(void *handle, const VbaString *text) {
    GtkStandard *control = handle;
    if (!has_text(control)) return 380;
    char *native;
    int32_t error = ui_gtk_utf8(&native, text->data, vbvrt_bstr_len(text->data));
    if (error) return error;
    control->quiet++;
    if (control->buffer) {
        gtk.text_buffer_delete_selection(control->buffer, 0, 1);
        gtk.text_buffer_insert_at_cursor(control->buffer, native, -1);
    } else {
        int first, last;
        int position = gtk.editable_get_position(control->inner);
        if (gtk.editable_get_selection_bounds(control->inner, &first, &last)) {
            gtk.editable_delete_text(control->inner, first, last);
            position = first;
        }
        gtk.editable_insert_text(control->inner, native, -1, &position);
        gtk.editable_select_region(control->inner, position, position);
    }
    control->quiet--;
    free(native);
    return 0;
}

static void set_value(GtkStandard *control, int32_t value) {
    if (control->look.kind == VBA_UI_SCROLL_BAR) {
        control->value = value;
        control->scrolling = 0;
        show_position(control);
        return;
    }
    control->quiet++;
    if (control->look.kind == VBA_UI_OPTION) {
        gtk.toggle_button_set_active(value ? control->inner : control->unset, 1);
    } else {
        gtk.toggle_button_set_inconsistent(control->inner, value == 2);
        gtk.toggle_button_set_active(control->inner, value == 1);
    }
    control->quiet--;
}

static int32_t scroll_to(GtkStandard *control, int32_t value) {
    if (!control->store) return 0; /* GTK scrolls the list of a combo box itself. */
    control->wanted = value;
    void *path = gtk.tree_path_new_from_indices(value, -1);
    gtk.tree_view_scroll_to_cell(control->inner, path, NULL, 1, 0, 0);
    gtk.tree_path_free(path);
    return 0;
}

static void show_alignment(GtkStandard *control) {
    static const float positions[] = {0, 1, 0.5};
    if (control->buffer) gtk.text_view_set_justification(control->inner, control->look.alignment);
    if (control->buffer || control->look.kind != VBA_UI_TEXT) return;
    gtk.entry_set_alignment(control->inner, positions[control->look.alignment]);
}

static void show_border(GtkStandard *control) {
    if (control->buffer) gtk.scrolled_window_set_shadow_type(control->base.widget, control->look.border ? 1 : 0);
    else gtk.entry_set_has_frame(control->inner, control->look.border);
}

static int32_t set_option(void *handle, enum VbaUiStandardOption option, int32_t value) {
    GtkStandard *control = handle;
    switch (option) {
    case VBA_UI_MAX_LENGTH:
        control->max_length = value;
        if (has_text(control) && !control->buffer) gtk.entry_set_max_length(control->inner, value);
        return 0;
    case VBA_UI_PASSWORD:
        if (control->look.kind != VBA_UI_TEXT || control->buffer) return 0;
        if (value) gtk.entry_set_invisible_char(control->inner, (uint32_t)value);
        gtk.entry_set_visibility(control->inner, !value);
        return 0;
    case VBA_UI_LOCKED:
        if (control->buffer) gtk.text_view_set_editable(control->inner, !value);
        else if (has_text(control)) gtk.editable_set_editable(control->inner, !value);
        return 0;
    case VBA_UI_VALUE:
        set_value(control, value);
        return 0;
    case VBA_UI_DROPPED:
        if (!gtk.widget_is_visible(control->base.widget)) return 0;
        if (value) gtk.combo_box_popup(control->base.widget);
        else gtk.combo_box_popdown(control->base.widget);
        return 0;
    case VBA_UI_TOP:
        return scroll_to(control, value);
    case VBA_UI_ALIGNMENT:
        control->look.alignment = (int16_t)value;
        show_alignment(control);
        return 0;
    case VBA_UI_BORDER:
        control->look.border = (int16_t)value;
        if (control->look.kind == VBA_UI_TEXT) show_border(control);
        if (control->look.kind == VBA_UI_BOX) gtk.widget_queue_draw(control->inner);
        return 0;
    case VBA_UI_APPEARANCE:
        control->look.appearance = (int16_t)value;
        /* GTK has one appearance. */
        return 0;
    case VBA_UI_COLUMNS:
        control->look.columns = (int16_t)value;
        return 0;
    case VBA_UI_TRANSPARENT:
        /* An event box without a window of its own has no background. */
        gtk.event_box_set_visible_window(control->base.widget, !value);
        return 0;
    case VBA_UI_CURRENT:
        control->current = value;
        return 0;
    }
    return 5;
}

static int32_t path_index(void *path) {
    if (!path) return -1;
    int32_t index = gtk.tree_path_get_indices(path)[0];
    gtk.tree_path_free(path);
    return index;
}

static int32_t get_option(void *handle, enum VbaUiStandardOption option) {
    GtkStandard *control = handle;
    void *first = NULL, *last = NULL;
    if (option != VBA_UI_TOP || !control->store) return -1;
    if (control->wanted >= 0) return control->wanted;
    if (!gtk.tree_view_get_visible_range(control->inner, &first, &last)) return -1;
    path_index(last);
    return path_index(first);
}

static void set_range(void *handle, int32_t minimum, int32_t maximum, int32_t small_change, int32_t large_change) {
    GtkStandard *control = handle;
    control->minimum = minimum;
    control->maximum = maximum;
    control->small_change = small_change;
    control->large_change = large_change;
    show_position(control);
}

/* Shows how deep a directory is. Frees the text if it fails. */
static int32_t indent(char **text, int32_t depth) {
    size_t length = strlen(*text), spaces = (size_t)depth * 3;
    char *copy = malloc(spaces + length + 1);
    if (copy) {
        memset(copy, ' ', spaces);
        memcpy(copy + spaces, *text, length + 1);
    }
    free(*text);
    *text = copy;
    return copy ? 0 : 7;
}

static int32_t insert_item(void *handle, int32_t position, const VbaString *text) {
    GtkStandard *control = handle;
    char *native;
    int32_t error = ui_gtk_utf8(&native, text->data, vbvrt_bstr_len(text->data));
    if (error) return error;
    if (control->look.directories) {
        error = indent(&native, position < control->current + 1 ? position : control->current + 1);
        if (error) return error;
    }
    control->quiet++;
    if (control->store) {
        GtkIter item;
        gtk.list_store_insert_with_values(control->store, &item, position, 0, native, 1, 0, -1);
    } else {
        gtk.combo_box_text_insert_text(control->base.widget, position, native);
    }
    control->quiet--;
    free(native);
    return 0;
}

static void remove_item(void *handle, int32_t position) {
    GtkStandard *control = handle;
    control->quiet++;
    if (!control->store) {
        if (position < 0) gtk.combo_box_text_remove_all(control->base.widget);
        else gtk.combo_box_text_remove(control->base.widget, position);
    } else if (position < 0) {
        gtk.list_store_clear(control->store);
    } else {
        GtkIter item;
        if (gtk.tree_model_iter_nth_child(control->store, &item, NULL, position)) {
            gtk.list_store_remove(control->store, &item);
        }
    }
    control->quiet--;
}

static void select_item(void *handle, int32_t position, int selected) {
    GtkStandard *control = handle;
    if (!control->store) return;
    control->quiet++;
    if (control->look.style) {
        GtkIter item;
        if (gtk.tree_model_iter_nth_child(control->store, &item, NULL, position)) {
            gtk.list_store_set(control->store, &item, 1, selected != 0, -1);
        }
    } else if (control->look.multi_select) {
        void *selection = gtk.tree_view_get_selection(control->inner);
        void *path = gtk.tree_path_new_from_indices(position, -1);
        if (selected) gtk.tree_selection_select_path(selection, path);
        else gtk.tree_selection_unselect_path(selection, path);
        gtk.tree_path_free(path);
    }
    control->quiet--;
}

static void set_index(void *handle, int32_t position) {
    GtkStandard *control = handle;
    control->wanted = -1;
    control->quiet++;
    if (!control->store) {
        gtk.combo_box_set_active(control->base.widget, position);
    } else if (position < 0) {
        gtk.tree_selection_unselect_all(gtk.tree_view_get_selection(control->inner));
    } else if (!control->look.multi_select) {
        /* Moving the cursor of a multiple selection would change the selection. */
        void *path = gtk.tree_path_new_from_indices(position, -1);
        gtk.tree_view_set_cursor(control->inner, path, NULL, 0);
        gtk.tree_path_free(path);
    }
    control->quiet--;
}

static int32_t get_index(void *handle) {
    GtkStandard *control = handle;
    if (!control->store) return gtk.combo_box_get_active(control->base.widget);
    if (control->look.multi_select) {
        void *path = NULL;
        gtk.tree_view_get_cursor(control->inner, &path, NULL);
        return path_index(path);
    }
    GtkIter item;
    void *selection = gtk.tree_view_get_selection(control->inner);
    if (!gtk.tree_selection_get_selected(selection, NULL, &item)) return -1;
    return path_index(gtk.tree_model_get_path(control->store, &item));
}

static int item_selected(void *handle, int32_t position) {
    GtkStandard *control = handle;
    if (!control->store) return get_index(control) == position;
    int selected = 0;
    if (control->look.style) {
        GtkIter item;
        if (gtk.tree_model_iter_nth_child(control->store, &item, NULL, position)) {
            gtk.tree_model_get(control->store, &item, 1, &selected, -1);
        }
        return selected;
    }
    void *path = gtk.tree_path_new_from_indices(position, -1);
    selected = gtk.tree_selection_path_is_selected(gtk.tree_view_get_selection(control->inner), path);
    gtk.tree_path_free(path);
    return selected;
}

static int32_t text_height(void *handle) {
    /* The handle can be that of a command button, without any of these controls. */
    if (load()) return 0;
    void *widget = ((GtkWindow *)handle)->widget;
    void *text = gtk.object_get_data(widget, "vambas-text");
    if (text) widget = text;
    int width = 0, height = 0;
    void *layout = gtk.widget_create_pango_layout(widget, "X");
    gtk.pango_layout_set_font_description(layout, gtk.object_get_data(widget, "vambas-font"));
    gtk.pango_layout_get_pixel_size(layout, &width, &height);
    gtk.object_unref(layout);
    return height;
}

const VbaUiStandardHost ui_gtk_standard = {
    .create = create, .destroy = destroy, .place = place,
    .set_text = set_text, .get_text = get_text,
    .set_selection = set_selection, .get_selection = get_selection, .replace_selection = replace_selection,
    .set_option = set_option, .get_option = get_option, .set_range = set_range,
    .insert_item = insert_item, .remove_item = remove_item, .select_item = select_item,
    .set_index = set_index, .get_index = get_index, .item_selected = item_selected,
    .text_height = text_height,
};
#endif
