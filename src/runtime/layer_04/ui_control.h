#ifndef VBA_UI_CONTROL_H
#define VBA_UI_CONTROL_H
#include "../layer_03/events.h"
#include "ui.h"
#include "ui_host.h"
#include "ui_drawing.h"
#include "../layer_00/floating.h"
#ifdef _WIN32
#include "../layer_03/ocx.h"
#endif

/* Private to the UI model: forms, the controls on them and their events. */

/* VB6 rounds positions and sizes to the nearest pixel. */
static inline int32_t ui_pixels(double twips) {
    return (int32_t)vbvrt_round_to_even(twips / 15);
}

typedef struct UiControl UiControl;
typedef struct UiForm UiForm;
typedef struct UiStandard UiStandard;
typedef struct UiShape UiShape;
typedef enum { UI_BUTTON, UI_LABEL, UI_MENU, UI_IMAGE, UI_PICTUREBOX, UI_FRAME, UI_TIMER,
    UI_TEXT, UI_CHECK, UI_OPTION, UI_COMBO, UI_LIST, UI_HSCROLL, UI_VSCROLL,
    UI_DRIVES, UI_DIRECTORIES, UI_FILES, UI_DATA, UI_OLE, UI_LINE, UI_SHAPE } UiControlKind;
typedef struct {
    VbaUiFont style;
    UiControl *controls; /* That show it, linked by font_next. */
    void *link; /* Of the host, if this stands for an OLE font. One control owns it then. */
} UiFont;

typedef struct {
    VbaVariant caption;
    VbaUiRect bounds;
    int enabled, visible, checked;
    int site_extent_known;
    int placed; /* Code has set the bounds, and the size fits the native control. */
    int stretch;
    int16_t align;
    int16_t border, appearance, autoredraw;
    int16_t autosize; /* Of a picture box. */
    VbaUiLabel label;
    VbaObject *picture;
} ControlState;

typedef struct {
    int16_t value;
    VbaObject *icon;
    intptr_t foreign;
} UiPointer;

struct UiForm {
    VbaObject *self;
    VbaObject *site_owner; /* Borrowed from the designer form or property page. */
    UiForm *show_owner; /* The owner set by modeless Show, cleared when it closes. */
    VbaVariant caption;
    void *handle;
    UiControl *controls;
    UiControl *default_control, *cancel_control;
    /* The control with the focus, and the last one told that it has it. */
    UiControl *focused, *focus_reported;
    UiControl *unvalidated; /* Was left for a control without CausesValidation. */
    int focus_posted;
    int32_t back_color, fore_color;
    UiDrawing drawing;
    int enabled, visible, closed;
    int unloading; /* The designer form has ended; its controls follow. */
    int shown;
    int has_focus, focus_notified;
    int32_t pending, frame[4];
    UiForm *next, **previous;
    VbaUiRect bounds;
    VbaUiRect moved_twips;
    unsigned moved_fields;
    int positioned;
    int autoredraw, border, maxbutton, keypreview, startup;
    int16_t appearance, has_dc;
    VbaEventCleanup dc_cleanup;
    void *paint_dc;
    int minbutton, vb6_window_class;
    int show_in_taskbar, moveable, control_box, clip_controls;
    int16_t ole_drop_mode;
    int mdi_frame;
    int building_layout, notifying_resize;
    int layout_sized;
    int has_shapes;
    int32_t front_layer, back_layer;
    int32_t layout_width, layout_height;
    int16_t window_state;
    int window_state_pending;
    int32_t resize_state;
    int resize_pending;
    VbaObject *icon;
    UiPointer pointer;
    VbaObject *picture;
    VbaObject *font; /* Of Print, and the ambient font of the controls. */
    void *font_link; /* Of the host, if that is an OLE font. */
#ifdef _WIN32
    VbaOcxPage *page;
    int synchronous_events;
#endif
};

struct UiControl {
    VbaObject *self;
    UiControlKind kind;
    UiForm *form;
    UiControl *parent;
    UiControl *next, **previous;
    void *handle;
    ControlState state;
    UiFont *font;
    UiControl *font_next;
    UiPointer pointer;
    int16_t index, tab_index;
    int tab_stop;
    int skips_validation; /* Taking the focus does not validate the control that has it. */
    int32_t back_color;
    int32_t fore_color;
    int colored; /* The program or designer file has set a colour. */
    int16_t back_style;
    UiDrawing drawing;
    int16_t button_style;
    VbaString name;
    VbaObject *site_font;
    void *site_font_link; /* Of the host, if that is an OLE font. */
    VbaString access_keys;
    /* The designer form owns these for as long as its site is active. */
    VbaObject *site_control, *site_extender;
    int alignable, resize_pending;
    uint64_t show_posted; /* The place in the order of posted Show events, or 0. */
    int site_can_focus, site_has_dc, site_handles_paint, site_container;
    int site_default_cancel, events_frozen;
    int site_forward_focus;
    int site_unclipped, site_hit_test, site_hit_behavior, site_windowless;
    int site_key_preview, site_palette_mode;
    VbaObject *site_palette;
    int site_clip_behavior;
    int32_t site_mask_color;
    VbaObject *site_mask_picture;
    int invisible_at_runtime;
    /* The UserControl whose designer file declares this control, or NULL for a
       form's or page's own control. Borrowed; designer_gone replaces it once
       that UserControl ends. The container is independent of this. */
    VbaObject *designer;
    int designer_gone;
    int designing; /* Controls attached now belong to this surface's UserControl. */
    void *paint_dc;
    VbaString site_tooltip;
    int32_t site_help_context;
    int16_t ole_drop_mode;
    VbaObject *ole_site; /* Raises the OLE events of a standard control. */
    int ole_dragging;
    int16_t ole_drag_mode;
    int ole_pressed; /* A press has started an automatic drag; its release is no click. */
    int16_t drag_mode;
    VbaObject *drag_icon;
    int missing; /* An array element that is not loaded keeps its name and index. */
    void *timer; /* A Timer has this instead of a window. */
    int32_t interval;
    UiStandard *standard; /* Of the kinds that ui_standard.c implements. */
    UiShape *shape; /* Of a Line or Shape. */
    int32_t layer; /* Controls with a smaller one are in front. */
};

enum UiEvent {
    EVENT_CLICK, EVENT_DBLCLICK, EVENT_MOUSEDOWN, EVENT_MOUSEMOVE, EVENT_MOUSEUP,
    EVENT_KEYDOWN, EVENT_KEYPRESS, EVENT_KEYUP, EVENT_GOTFOCUS, EVENT_LOSTFOCUS, EVENT_VALIDATE,
    EVENT_CHANGE, EVENT_SCROLL, EVENT_DROPDOWN, EVENT_ITEMCHECK, EVENT_RESIZE, EVENT_PAINT,
    EVENT_PATH_CHANGE, EVENT_PATTERN_CHANGE,
    EVENT_COUNT
};

/* Raises 91 for an ended control and 340 for an element that is not loaded. */
VBA_INTERNAL int32_t ui_control_state(VbaObject *self, UiControl **out);
/* The caller keeps the control alive. An error in the handler stays with the form. */
VBA_INTERNAL void ui_raise_control(UiControl *control, enum UiEvent event, void **arguments);
/* Raises the event of a change that code makes, except while a designer file loads. */
VBA_INTERNAL int32_t ui_raise_now(void *error, UiControl *control, enum UiEvent event, void **arguments);
/* Whether the control and everything around it is enabled and visible. */
VBA_INTERNAL int ui_control_available(const UiControl *control);
/* Takes the error that a handler left with the form. */
VBA_INTERNAL int32_t ui_take_error(void *error, UiForm *form);
VBA_INTERNAL int32_t ui_set_back_color(UiControl *control, int32_t value);
/* Between twips and the units of the container. The fields are Left, Top, Width and Height. */
VBA_INTERNAL float ui_container_value(const UiControl *control, double twips, int field);
VBA_INTERNAL float ui_container_twips(const UiControl *control, float value, int field);
#endif
