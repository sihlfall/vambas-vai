#include "internal.h"
#include "ui_control.h"
#include "ui_ole.h"
#include "ui_picture.h"
#include "ui_shapes.h"
#include "ui_standard.h"
#include "vb_vambasolesite_native.h"
#include "vb_commandbutton_native.h"
#include "vb_label_native.h"
#include "vb_menu_native.h"
#include "vb_form_native.h"
#include "vb_frame_native.h"
#include "vb_textbox_native.h"
#include "vb_checkbox_native.h"
#include "vb_optionbutton_native.h"
#include "vb_combobox_native.h"
#include "vb_listbox_native.h"
#include "vb_drivelistbox_native.h"
#include "vb_dirlistbox_native.h"
#include "vb_filelistbox_native.h"
#include "vb_data_native.h"
#include "vb_ole_native.h"
#include "vb_line_native.h"
#include "vb_shape_native.h"
#include "vb_hscrollbar_native.h"
#include "vb_vscrollbar_native.h"
#include "vb_image_native.h"
#include "vb_picturebox_native.h"
#include "vb_dataobject_native.h"
#include "vb_stdfont_native.h"
#include "vb_timer_native.h"
#include "vb_stdpicture_native.h"
#include "vb_screen_native.h"
#include "vb_vbcontrolextender_native.h"
#include "vb_vambaseventforwarder_native.h"
#include "vb_vambaseventscope_native.h"
#include "vbrun_parentcontrols_native.h"
#include "vbrun_containedcontrols_native.h"
#include "../layer_00/floating.h"
#include "../layer_02/internal.h"
#include "../layer_03/com_call.h"
#include "../layer_03/events.h"
#include "../layer_03/ocx.h"
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#ifdef _WIN32
#include <ole2.h>
#endif

static UiForm *forms;
/* The active VB form survives application focus changes and Hide. */
static UiForm *active_form;
static uint64_t activation_generation;
static int16_t screen_pointer;
static const VbaUiFont default_font = {.size = 82500, .charset = 0, .weight = 400};
static void picture_store(VbaObject **slot, VbaObject *value);

#ifdef _WIN32
static void destroy_handles(UiForm *form);

static void close_page_surface(void *context) {
    UiForm *form = context;
    form->closed = 1;
    form->site_owner = NULL;
    destroy_handles(form);
}
#endif

int32_t vbv_native_vb_form_vambasusepagewindow_method(
    void *error, VbaObject *self, intptr_t window, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->handle || form->controls || form->closed) return 5;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_borrow) return 453;
    return host->window_borrow(&form->handle, window);
}

int32_t vbv_native_vb_form_vambasattachpropertypage_method(
    void *error, VbaObject *self, intptr_t context, VbaObject *owner, const VbaLocale *locale
) {
#ifdef _WIN32
    VbaOcxPage *page = (VbaOcxPage *)context;
    intptr_t window = (intptr_t)vbvrt_ocx_page_window(page);
    int32_t status = vbv_native_vb_form_vambasusepagewindow_method(error, self, window, locale);
    if (status) return status;
    UiForm *form = vbvrt_native_state(self);
    vbvrt_ocx_page_retain(page);
    form->page = page;
    form->site_owner = vbvrt_object_owner(owner);
    vbvrt_ocx_page_surface(page, close_page_surface, form);
    return 0;
#else
    (void)error;
    (void)locale;
    (void)self;
    (void)context;
    (void)owner;
    return 453;
#endif
}

static const VbaUiPicture *picture_data(VbaObject *picture) {
    if (!picture || !vbvrt_object_native(picture) || picture->type->native != &vbv_native_vb_stdpicture_state) {
        return NULL;
    }
    return vbvrt_native_state(picture);
}

/* What OLE has to draw: a picture of its own or a metafile. */
static VbaObject *foreign_picture(VbaObject *value) {
    const VbaUiPicture *picture = picture_data(value);
    if (!picture) return value;
    return picture->metafile ? picture->dispatch : NULL;
}

/* The size in pixels, or 0 by 0 for an empty picture. */
static void picture_pixels(const VbaUiPicture *picture, int32_t *width, int32_t *height) {
    *width = picture->bitmap_width;
    *height = abs(picture->bitmap_height);
    if (picture->bitmap_width || !picture->data) return;
    const uint8_t *entry = ui_picture_entry(picture->data);
    *width = entry[0] ? entry[0] : 256;
    *height = entry[1] ? entry[1] : 256;
}

static int32_t fit_picture(ControlState *state) {
    const VbaUiPicture *picture = picture_data(state->picture);
    if (!state->picture) return 0;
    VbaObject *foreign = foreign_picture(state->picture);
    if (foreign) {
        const VbaUiHost *host = ui_default_host();
        if (!host->foreign_picture_size) return 13;
        int32_t width, height;
        int32_t status = host->foreign_picture_size(foreign, &width, &height);
        if (status) return status;
        if (!state->stretch && width > 0 && height > 0) {
            if (width > 15000000 || height > 15000000) return 380;
            state->bounds.width = width;
            state->bounds.height = height;
        }
        return 0;
    }
    if (state->stretch || (!picture->data && !picture->bitmap)) return 0;
    int32_t width, height;
    picture_pixels(picture, &width, &height);
    if (width > 1000000 || height > 1000000) return 380;
    state->bounds.width = 15 * width;
    state->bounds.height = 15 * height;
    return 0;
}

static int has_picture(const ControlState *state) {
    const VbaUiPicture *picture = picture_data(state->picture);
    return state->picture && (!picture || picture->data || picture->bitmap || picture->metafile);
}

/* What the border of a picture box takes from its width and height, in pixels. */
static int picturebox_frame(const ControlState *state) {
    return !state->border ? 0 : state->appearance ? 4 : 2;
}

/* Gives a picture box with AutoSize the size of its picture and border. An empty
   picture leaves the size. A width or height that is right to the pixel keeps its twips. */
static int32_t fit_picturebox(ControlState *state) {
    if (!state->autosize || !has_picture(state)) return 0;
    VbaObject *foreign = foreign_picture(state->picture);
    int32_t width, height;
    if (foreign) {
        const VbaUiHost *host = ui_default_host();
        if (!host->foreign_picture_size) return 13;
        int32_t status = host->foreign_picture_size(foreign, &width, &height);
        if (status) return status;
        if (width <= 0 || height <= 0) return 0;
        width = ui_pixels(width);
        height = ui_pixels(height);
    } else {
        picture_pixels(picture_data(state->picture), &width, &height);
    }
    int frame = picturebox_frame(state);
    width = width < INT16_MAX - frame ? width + frame : INT16_MAX;
    height = height < INT16_MAX - frame ? height + frame : INT16_MAX;
    if (ui_pixels(state->bounds.width) != width) state->bounds.width = 15 * width;
    if (ui_pixels(state->bounds.height) != height) state->bounds.height = 15 * height;
    return 0;
}

static int32_t check(VbaObject *object, const VbaNativeState *state) {
    if (!object) return 91;
    if (!vbvrt_object_native(object) || object->type->native != state) return 13;
    return object->flags & 4 ? 91 : 0;
}

/* VB6 returns a reference for an array element that is not loaded, and raises
   this error when the reference is used. */
static int32_t missing_element(int16_t index) {
    static const char format[] = "Control array element '%d' doesn't exist";
    char text[sizeof(format) + 6];
    uint16_t wide[sizeof(text)];
    int length = snprintf(text, sizeof(text), format, index);
    for (int i = 0; i < length; i++) wide[i] = (uint8_t)text[i];
    return vbvrt_err_describe(340, wide, (uint32_t)length);
}

static int32_t not_an_array(void) {
    static const uint16_t message[] = u"Object not an array";
    return vbvrt_err_describe(343, message, sizeof(message) / sizeof(*message) - 1);
}

int32_t ui_control_state(VbaObject *self, UiControl **out) {
    if (!self) return 91;
    if (!vbvrt_object_native(self)) return 13;
    const VbaNativeState *native = self->type->native;
    static const VbaNativeState *const states[] = {
        &vbv_native_vb_commandbutton_state, &vbv_native_vb_label_state, &vbv_native_vb_image_state,
        &vbv_native_vb_menu_state, &vbv_native_vb_picturebox_state, &vbv_native_vb_frame_state,
        &vbv_native_vb_timer_state, &vbv_native_vb_textbox_state, &vbv_native_vb_checkbox_state,
        &vbv_native_vb_optionbutton_state, &vbv_native_vb_combobox_state, &vbv_native_vb_listbox_state,
        &vbv_native_vb_hscrollbar_state, &vbv_native_vb_vscrollbar_state, &vbv_native_vb_drivelistbox_state,
        &vbv_native_vb_dirlistbox_state, &vbv_native_vb_filelistbox_state,
        &vbv_native_vb_data_state, &vbv_native_vb_ole_state, &vbv_native_vb_line_state,
        &vbv_native_vb_shape_state,
    };
    size_t known = 0;
    while (known < sizeof(states) / sizeof(*states) && states[known] != native) known++;
    if (known == sizeof(states) / sizeof(*states)) return 13;
    if (self->flags & 4) return 91;
    UiControl *control = vbvrt_native_state(self);
    if (control->missing) return missing_element(control->index);
    *out = control;
    return 0;
}

const char *ui_backend(void) {
    return ui_default_host()->name;
}

static uint32_t caption_length(const VbaVariant *caption) {
    return vbvrt_bstr_len(caption->value.pointer);
}

static int32_t validate_caption(const VbaVariant *caption) {
    const uint16_t *text = caption->value.pointer;
    for (uint32_t i = 0; i < caption_length(caption); i++) {
        if (!text[i]) return 5;
    }
    return 0;
}

static int menu_separator(const VbaString *caption) {
    return vbvrt_bstr_len(caption->data) == 1 && caption->data[0] == '-';
}

static int form_enabled(const UiForm *form) {
    if (!form) return 1;
    const VbaUiHost *host = ui_default_host();
    return form->enabled &&
        (!form->handle || !host->window_is_enabled || host->window_is_enabled(form->handle));
}

static int32_t show_colors(UiControl *control, int32_t back, int32_t fore) {
    const VbaUiHost *host = ui_default_host();
    if (!host->control_colors) return 453;
    return host->control_colors(control->handle, back, fore);
}

static int32_t update_control_with_font(
    UiControl *control, ControlState *state, const VbaUiFont *font
) {
    if (control->form && control->form->closed) return 91;
    if (control->shape) ui_shapes_changed(control);
    /* Validate a new COM picture even before the control has a window. */
    if (
        !control->handle &&
        (control->kind != UI_PICTUREBOX || !state->picture ||
         state->picture == control->state.picture || picture_data(state->picture))
    ) {
        return 0;
    }
    VbaUiRect bounds = {
        ui_pixels(state->bounds.left), ui_pixels(state->bounds.top),
        ui_pixels(state->bounds.width), ui_pixels(state->bounds.height)
    };
    const VbaUiHost *host = ui_default_host();
    if (control->kind == UI_MENU) {
        return host->menu_update(control->handle, state->caption.value.pointer,
            caption_length(&state->caption), state->enabled, state->visible, state->checked);
    }
    if (control->kind == UI_IMAGE) {
        VbaObject *foreign = foreign_picture(state->picture);
        return host->image_update(control->handle, foreign ? NULL : picture_data(state->picture), foreign, bounds,
            state->enabled, state->visible, state->stretch, state->border, state->appearance);
    }
    if (control->kind == UI_PICTUREBOX) {
        if (!host->picturebox_update) return 13;
        /* An image never shrinks, so it waits for the size in the designer file. */
        int loading = control->form && control->form->building_layout;
        const VbaUiPicture *picture = picture_data(state->picture);
        return host->picturebox_update(
            control->handle, picture, picture ? NULL : state->picture, bounds,
            state->enabled, state->visible && !control->invisible_at_runtime,
            state->border, state->appearance, state->autoredraw && !loading
        );
    }
    if (control->kind == UI_FRAME) {
        if (!host->frame_update) return 453;
        if (host->button_font) {
            int32_t error = host->button_font(control->handle, font);
            if (error) return error;
        }
        return host->frame_update(control->handle, state->caption.value.pointer,
            caption_length(&state->caption), bounds, state->enabled, state->visible,
            state->border, state->appearance);
    }
    if (control->standard) {
        int32_t error = 0;
        if (host->button_font) error = host->button_font(control->handle, font); /* It decides the size. */
        if (!error) error = ui_standard_show(control, state);
        return error;
    }
    if (control->kind == UI_LABEL && host->label_render) {
        int32_t error = host->label_render(control->handle, state->caption.value.pointer,
            caption_length(&state->caption), &bounds, state->enabled, state->visible,
            &state->label, font);
        if (!error && state->label.autosize) {
            if (!state->label.wordwrap) state->bounds.width = bounds.width * 15;
            state->bounds.height = bounds.height * 15;
        }
        if (!error && control->colored) error = show_colors(control, control->back_color, control->fore_color);
        return error;
    }
    if (control->kind == UI_BUTTON && host->button_font) {
        int32_t error = host->button_font(control->handle, font);
        if (error) return error;
    }
    return (control->kind == UI_LABEL ? host->label_update : host->button_update)(
        control->handle, state->caption.value.pointer,
        caption_length(&state->caption), bounds, state->enabled, state->visible
    );
}

static void release_foreign_font(UiFont *font) {
    ui_default_host()->font_unwatch(font->link);
    vbvrt_string_drop(font->style.name);
    free(font);
}

static void detach_font(UiControl *control) {
    UiFont *font = control->font;
    if (!font) return;
    UiControl **link = &font->controls;
    while (*link != control) link = &(*link)->font_next;
    *link = control->font_next;
    control->font = NULL;
    control->font_next = NULL;
    if (font->link) release_foreign_font(font);
}

static int32_t update_control(UiControl *control, ControlState *state) {
    return update_control_with_font(control, state, control->font ? &control->font->style : &default_font);
}

static int apply_local_pointer(const VbaUiHost *host, void *handle, const UiPointer *pointer) {
    if (!pointer->value) return 0;
    const VbaUiPicture *picture = NULL;
    if (pointer->value == 99) {
        picture = picture_data(pointer->icon);
        if (!pointer->foreign && (!picture || !picture->data)) return 0;
    }
    host->pointer(handle, pointer->value, picture, pointer->foreign);
    return 1;
}

static void apply_pointer(void *handle, const UiForm *form, const UiControl *control) {
    const VbaUiHost *host = ui_default_host();
    if (!handle || !host->pointer) return;
    /* VB6 first tries Screen, then the control and its containers. Screen has
       no MouseIcon, so vbCustom alone cannot supply a cursor. */
    if (screen_pointer && screen_pointer != 99) {
        host->pointer(handle, screen_pointer, NULL, 0);
        return;
    }
    for (; control; control = control->parent) {
        if (apply_local_pointer(host, handle, &control->pointer)) return;
    }
    if (form && apply_local_pointer(host, handle, &form->pointer)) return;
    host->pointer(handle, 0, NULL, 0);
}

static void apply_control_pointer(const UiControl *control) {
    if (control->kind == UI_MENU || control->kind == UI_TIMER) return;
    apply_pointer(control->handle, control->form, control);
}

static void apply_child_pointers(const UiControl *container) {
    if (!container->form) return;
    for (const UiControl *child = container->form->controls; child; child = child->next) {
        for (const UiControl *parent = child->parent; parent; parent = parent->parent) {
            if (parent == container) {
                apply_control_pointer(child);
                break;
            }
        }
    }
}

static void apply_form_pointer(const UiForm *form) {
    apply_pointer(form->handle, form, NULL);
    for (const UiControl *control = form->controls; control; control = control->next) {
        apply_control_pointer(control);
    }
}

int32_t ui_take_error(void *error, UiForm *form) {
    int32_t status = form->pending;
    form->pending = 0;
    if (status && error) memcpy(error, form->frame, sizeof(form->frame));
    return status;
}

static void save_error(UiForm *form, int32_t status, const int32_t *frame) {
#ifdef _WIN32
    if (form->page && !form->synchronous_events) {
        vbvrt_ocx_page_event_error(form->page, status);
        return;
    }
#endif
    if (status && !form->pending) {
        form->pending = status;
        memcpy(form->frame, frame, sizeof(form->frame));
    }
}

enum { ALIGN_NONE, ALIGN_TOP, ALIGN_BOTTOM, ALIGN_LEFT, ALIGN_RIGHT };

static int32_t commit_geometry(UiControl *control, ControlState *state) {
    int resized = state->bounds.width != control->state.bounds.width ||
        state->bounds.height != control->state.bounds.height;
    int32_t status = update_control(control, state);
    if (status) return status;
    control->state = *state;
    if (resized && control->site_control) {
        control->resize_pending = 1;
        if (!control->form->building_layout) control->state.site_extent_known = 1;
    }
    if (resized && control->kind == UI_DATA && !control->form->building_layout) control->resize_pending = 1;
    return 0;
}

typedef struct {
    UiControl *control;
    ControlState state;
    int64_t position;
    size_t order;
} UiAlignedControl;

static int aligned_order(const void *a, const void *b) {
    const UiAlignedControl *left = a;
    const UiAlignedControl *right = b;
    if (left->state.align != right->state.align) return left->state.align - right->state.align;
    if (left->position != right->position) return left->position < right->position ? -1 : 1;
    if (left->order == right->order) return 0;
    return left->order < right->order ? -1 : 1;
}

static int64_t aligned_position(const ControlState *state) {
    VbaUiRect b = state->bounds;
    switch (state->align) {
    case ALIGN_TOP: return b.top;
    case ALIGN_BOTTOM: return -(int64_t)b.top - b.height;
    case ALIGN_LEFT: return b.left;
    default: return -(int64_t)b.left - b.width;
    }
}

static int32_t layout_coordinate(int64_t value) {
    if (value < INT32_MIN) return INT32_MIN;
    if (value > INT32_MAX) return INT32_MAX;
    return (int32_t)value;
}

static int participates_in_layout(const UiControl *control, const ControlState *state) {
    return !control->parent && state->visible && state->align != ALIGN_NONE;
}

static int32_t layout_form(
    UiForm *form, int32_t width, int32_t height, UiControl *changed, ControlState *state
) {
    if (form->building_layout) return changed ? commit_geometry(changed, state) : 0;
    form->layout_sized = 1;
    form->layout_width = width;
    form->layout_height = height;
    size_t count = 0;
    for (UiControl *control = form->controls; control; control = control->next) {
        const ControlState *next = control == changed ? state : &control->state;
        if (participates_in_layout(control, next)) count++;
    }
    if (!count) return changed ? commit_geometry(changed, state) : 0;
    if (count > SIZE_MAX / sizeof(UiAlignedControl)) return 7;
    UiAlignedControl *items = malloc(count * sizeof(*items));
    if (!items) return 7;
    size_t i = 0;
    for (UiControl *control = form->controls; control; control = control->next) {
        const ControlState *next = control == changed ? state : &control->state;
        if (!participates_in_layout(control, next)) continue;
        items[i] = (UiAlignedControl){control, *next, aligned_position(next), i};
        i++;
    }
    qsort(items, count, sizeof(*items), aligned_order);

    /* Reserve horizontal strips before stretching the vertical strips. */
    int32_t status = 0;
    if (changed && !participates_in_layout(changed, state)) status = commit_geometry(changed, state);
    int64_t left = 0, top = 0, right = width, bottom = height;
    for (i = 0; i < count && !status; i++) {
        UiAlignedControl *item = &items[i];
        VbaUiRect *b = &item->state.bounds;
        switch (item->state.align) {
        case ALIGN_TOP:
            b->left = 0;
            b->top = layout_coordinate(top);
            b->width = width;
            top += b->height;
            break;
        case ALIGN_BOTTOM:
            bottom -= b->height;
            b->left = 0;
            b->top = layout_coordinate(bottom);
            b->width = width;
            break;
        case ALIGN_LEFT:
            b->left = layout_coordinate(left);
            left += b->width;
            break;
        case ALIGN_RIGHT:
            right -= b->width;
            b->left = layout_coordinate(right);
            break;
        }
        if (item->state.align >= ALIGN_LEFT) {
            b->top = layout_coordinate(top);
            b->height = bottom > top ? (int32_t)(bottom - top) : 0;
        }
        const ControlState *previous = &item->control->state;
        if (
            item->control == changed || previous->bounds.left != b->left ||
            previous->bounds.top != b->top || previous->bounds.width != b->width ||
            previous->bounds.height != b->height
        ) {
            status = commit_geometry(item->control, &item->state);
        }
    }
    free(items);
    return status;
}

static void notify_resizes(UiForm *form, const VbaLocale *locale) {
    if (form->notifying_resize) return;
    VbaObject *owner = form->self;
    vbv_object_retain(owner);
    form->notifying_resize = 1;
    while (!form->closed && !form->pending && form->site_owner) {
        UiControl *control = form->controls;
        while (control && !control->resize_pending) control = control->next;
        if (!control) {
            if (!form->resize_pending) break;
            form->resize_pending = 0;
            int32_t frame[4] = {0};
            int32_t status = vbv_raise_event(frame, owner, VBN_VB_FORM_RESIZE, NULL, locale);
            save_error(form, status, frame);
            continue;
        }
        control->resize_pending = 0;
        VbaUiRect bounds = control->state.bounds;
        VbaObject *self = control->self;
        vbv_object_retain(self);
        int32_t frame[4] = {0};
        uint32_t column = control->kind == UI_DATA ? VBN_VB_DATA_RESIZE : VBN_VB_PICTUREBOX_VAMBASRESIZE;
        int32_t status = vbv_raise_event(frame, self, column, NULL, locale);
        /* Changes made by the handler can settle back at the delivered size. */
        if (control->state.bounds.width == bounds.width && control->state.bounds.height == bounds.height) {
            control->resize_pending = 0;
        }
        save_error(form, status, frame);
        vbv_object_clear(&self);
    }
    form->notifying_resize = 0;
    vbv_object_clear(&owner);
}

/* VB6 raises UserControl_Show with the next events, whether the form is visible
   or not. Several calls before them count once, at the place of the first. */
static void post_show(UiControl *control) {
    static uint64_t posted;
    if (!control->show_posted) control->show_posted = ++posted;
}

static UiControl *next_posted_show(void) {
    UiControl *next = NULL;
    for (UiForm *form = forms; form; form = form->next) {
        if (form->closed || form->pending || !form->site_owner) continue;
        for (UiControl *control = form->controls; control; control = control->next) {
            if (!control->show_posted) continue;
            if (!next || control->show_posted < next->show_posted) next = control;
        }
    }
    return next;
}

/* Returns whether an event was raised, which can have closed any form. */
static int notify_shows(void) {
    int raised = 0;
    UiControl *control;
    while ((control = next_posted_show())) {
        control->show_posted = 0;
        if (!control->state.visible || control->invisible_at_runtime) continue;
        VbaObject *owner = control->form->self;
        VbaObject *self = control->self;
        vbv_object_retain(owner);
        vbv_object_retain(self);
        int32_t frame[4] = {0};
        int32_t status = vbv_raise_event(
            frame, self, VBN_VB_PICTUREBOX_VAMBASSHOW, NULL, vbvrt_com_call_locale()
        );
        save_error(vbvrt_native_state(owner), status, frame);
        vbv_object_clear(&self);
        vbv_object_clear(&owner);
        raised = 1;
    }
    return raised;
}

static int32_t layout_current(UiForm *form, UiControl *changed, ControlState *state) {
    if (form->building_layout) return changed ? commit_geometry(changed, state) : 0;
    if (form->layout_sized) {
        return layout_form(form, form->layout_width, form->layout_height, changed, state);
    }
    VbaUiRect client = {0, 0, ui_pixels(form->bounds.width), ui_pixels(form->bounds.height)};
    if (form->handle) {
        VbaUiRect outer;
        int32_t status = ui_default_host()->window_geometry(form->handle, &outer, &client);
        if (status) return status;
    }
    return layout_form(form, client.width * 15, client.height * 15, changed, state);
}

static void resize_notify(void *context, int32_t width, int32_t height) {
    UiForm *form = context;
    if (form->closed || !form->site_owner || form->building_layout) return;
    width = layout_coordinate((int64_t)width * 15);
    height = layout_coordinate((int64_t)height * 15);
    const VbaUiHost *host = ui_default_host();
    int16_t state = host->window_state ? host->window_state(form->handle) : 0;
    if (state == 1 && form->layout_sized) {
        width = form->layout_width;
        height = form->layout_height;
    }
    int changed = !form->layout_sized || width != form->layout_width || height != form->layout_height;
    int32_t frame[4] = {0};
    /* The window procedure can update bounds. VB callbacks drain after the
       native operation returns, where they may safely unload the form. */
    int32_t status = layout_form(form, width, height, NULL, NULL);
    if (!status && (changed || state != form->resize_state)) form->resize_pending = 1;
    form->resize_state = state;
    save_error(form, status, frame);
}

static int32_t finish_resize(void *error, UiForm *form, const VbaLocale *locale) {
    notify_resizes(form, locale);
    return ui_take_error(error, form);
}

static int32_t layout_client_size(
    void *error, UiForm *form, VbaUiRect bounds, const VbaLocale *locale
) {
    if (!form->site_owner || form->closed || form->building_layout) return 0;
    if (!form->handle || strcmp(ui_default_host()->name, "win32")) {
        int32_t width = ui_pixels(bounds.width) * 15;
        int32_t height = ui_pixels(bounds.height) * 15;
        int changed = !form->layout_sized || width != form->layout_width || height != form->layout_height;
        int32_t status = layout_form(form, width, height, NULL, NULL);
        if (status) return status;
        if (changed) form->resize_pending = 1;
    }
    return finish_resize(error, form, locale);
}

static int32_t change_site_geometry(
    void *error, UiControl *control, ControlState *state, const VbaLocale *locale
) {
    UiForm *form = control->form;
    int32_t status = 0;
    if (!control->parent && (control->state.align || state->align)) {
        status = layout_current(form, control, state);
    } else {
        status = commit_geometry(control, state);
    }
    if (status) return status;
    return finish_resize(error, form, locale);
}

static void form_notify(UiForm *form, uint32_t column, const VbaLocale *conversion_locale);
static int32_t realize(UiForm *form);

static void object_get(VbaObject **out, VbaObject *value) {
    vbv_object_retain(value);
    *out = value;
}

#define MOUSE_EVENTS(kind) \
    [EVENT_MOUSEDOWN] = VBN_VB_##kind##_MOUSEDOWN, [EVENT_MOUSEMOVE] = VBN_VB_##kind##_MOUSEMOVE, \
    [EVENT_MOUSEUP] = VBN_VB_##kind##_MOUSEUP
#define FOCUS_EVENTS(kind) \
    [EVENT_KEYDOWN] = VBN_VB_##kind##_KEYDOWN, [EVENT_KEYPRESS] = VBN_VB_##kind##_KEYPRESS, \
    [EVENT_KEYUP] = VBN_VB_##kind##_KEYUP, [EVENT_GOTFOCUS] = VBN_VB_##kind##_GOTFOCUS, \
    [EVENT_LOSTFOCUS] = VBN_VB_##kind##_LOSTFOCUS

/* The event numbers of each class. Zero means that VB6 has no such event. */
static const uint32_t event_columns[][EVENT_COUNT] = {
    [UI_BUTTON] = {[EVENT_CLICK] = VBN_VB_COMMANDBUTTON_CLICK, MOUSE_EVENTS(COMMANDBUTTON), FOCUS_EVENTS(COMMANDBUTTON)},
    [UI_LABEL] = {
        [EVENT_CLICK] = VBN_VB_LABEL_CLICK, [EVENT_DBLCLICK] = VBN_VB_LABEL_DBLCLICK,
        [EVENT_CHANGE] = VBN_VB_LABEL_CHANGE, MOUSE_EVENTS(LABEL)
    },
    [UI_MENU] = {[EVENT_CLICK] = VBN_VB_MENU_CLICK},
    [UI_IMAGE] = {[EVENT_CLICK] = VBN_VB_IMAGE_CLICK, [EVENT_DBLCLICK] = VBN_VB_IMAGE_DBLCLICK, MOUSE_EVENTS(IMAGE)},
    [UI_PICTUREBOX] = {
        [EVENT_CLICK] = VBN_VB_PICTUREBOX_CLICK, [EVENT_DBLCLICK] = VBN_VB_PICTUREBOX_DBLCLICK,
        [EVENT_VALIDATE] = VBN_VB_PICTUREBOX_VALIDATE, [EVENT_CHANGE] = VBN_VB_PICTUREBOX_CHANGE,
        [EVENT_RESIZE] = VBN_VB_PICTUREBOX_RESIZE, [EVENT_PAINT] = VBN_VB_PICTUREBOX_PAINT,
        MOUSE_EVENTS(PICTUREBOX), FOCUS_EVENTS(PICTUREBOX)
    },
    [UI_FRAME] = {[EVENT_CLICK] = VBN_VB_FRAME_CLICK, [EVENT_DBLCLICK] = VBN_VB_FRAME_DBLCLICK, MOUSE_EVENTS(FRAME)},
    [UI_TIMER] = {0},
    [UI_LINE] = {0},
    [UI_SHAPE] = {0},
    [UI_TEXT] = {
        [EVENT_CLICK] = VBN_VB_TEXTBOX_CLICK, [EVENT_DBLCLICK] = VBN_VB_TEXTBOX_DBLCLICK,
        [EVENT_CHANGE] = VBN_VB_TEXTBOX_CHANGE, [EVENT_VALIDATE] = VBN_VB_TEXTBOX_VALIDATE,
        MOUSE_EVENTS(TEXTBOX), FOCUS_EVENTS(TEXTBOX)
    },
    [UI_CHECK] = {
        [EVENT_CLICK] = VBN_VB_CHECKBOX_CLICK, [EVENT_VALIDATE] = VBN_VB_CHECKBOX_VALIDATE,
        MOUSE_EVENTS(CHECKBOX), FOCUS_EVENTS(CHECKBOX)
    },
    [UI_OPTION] = {
        [EVENT_CLICK] = VBN_VB_OPTIONBUTTON_CLICK, [EVENT_DBLCLICK] = VBN_VB_OPTIONBUTTON_DBLCLICK,
        [EVENT_VALIDATE] = VBN_VB_OPTIONBUTTON_VALIDATE, MOUSE_EVENTS(OPTIONBUTTON), FOCUS_EVENTS(OPTIONBUTTON)
    },
    [UI_COMBO] = {
        [EVENT_CLICK] = VBN_VB_COMBOBOX_CLICK, [EVENT_DBLCLICK] = VBN_VB_COMBOBOX_DBLCLICK,
        [EVENT_CHANGE] = VBN_VB_COMBOBOX_CHANGE, [EVENT_SCROLL] = VBN_VB_COMBOBOX_SCROLL,
        [EVENT_DROPDOWN] = VBN_VB_COMBOBOX_DROPDOWN, [EVENT_VALIDATE] = VBN_VB_COMBOBOX_VALIDATE,
        FOCUS_EVENTS(COMBOBOX)
    },
    [UI_LIST] = {
        [EVENT_CLICK] = VBN_VB_LISTBOX_CLICK, [EVENT_DBLCLICK] = VBN_VB_LISTBOX_DBLCLICK,
        [EVENT_ITEMCHECK] = VBN_VB_LISTBOX_ITEMCHECK, [EVENT_SCROLL] = VBN_VB_LISTBOX_SCROLL,
        [EVENT_VALIDATE] = VBN_VB_LISTBOX_VALIDATE, MOUSE_EVENTS(LISTBOX), FOCUS_EVENTS(LISTBOX)
    },
    [UI_HSCROLL] = {
        [EVENT_CHANGE] = VBN_VB_HSCROLLBAR_CHANGE, [EVENT_SCROLL] = VBN_VB_HSCROLLBAR_SCROLL,
        [EVENT_VALIDATE] = VBN_VB_HSCROLLBAR_VALIDATE, FOCUS_EVENTS(HSCROLLBAR)
    },
    [UI_VSCROLL] = {
        [EVENT_CHANGE] = VBN_VB_VSCROLLBAR_CHANGE, [EVENT_SCROLL] = VBN_VB_VSCROLLBAR_SCROLL,
        [EVENT_VALIDATE] = VBN_VB_VSCROLLBAR_VALIDATE, FOCUS_EVENTS(VSCROLLBAR)
    },
    [UI_DRIVES] = {
        [EVENT_CHANGE] = VBN_VB_DRIVELISTBOX_CHANGE, [EVENT_SCROLL] = VBN_VB_DRIVELISTBOX_SCROLL,
        [EVENT_VALIDATE] = VBN_VB_DRIVELISTBOX_VALIDATE, FOCUS_EVENTS(DRIVELISTBOX)
    },
    [UI_DIRECTORIES] = {
        [EVENT_CLICK] = VBN_VB_DIRLISTBOX_CLICK, [EVENT_CHANGE] = VBN_VB_DIRLISTBOX_CHANGE,
        [EVENT_SCROLL] = VBN_VB_DIRLISTBOX_SCROLL, [EVENT_VALIDATE] = VBN_VB_DIRLISTBOX_VALIDATE,
        MOUSE_EVENTS(DIRLISTBOX), FOCUS_EVENTS(DIRLISTBOX)
    },
    [UI_FILES] = {
        [EVENT_CLICK] = VBN_VB_FILELISTBOX_CLICK, [EVENT_DBLCLICK] = VBN_VB_FILELISTBOX_DBLCLICK,
        [EVENT_PATH_CHANGE] = VBN_VB_FILELISTBOX_PATHCHANGE, [EVENT_SCROLL] = VBN_VB_FILELISTBOX_SCROLL,
        [EVENT_PATTERN_CHANGE] = VBN_VB_FILELISTBOX_PATTERNCHANGE,
        [EVENT_VALIDATE] = VBN_VB_FILELISTBOX_VALIDATE, MOUSE_EVENTS(FILELISTBOX), FOCUS_EVENTS(FILELISTBOX)
    },
    [UI_DATA] = {[EVENT_RESIZE] = VBN_VB_DATA_RESIZE, MOUSE_EVENTS(DATA)},
    [UI_OLE] = {
        [EVENT_CLICK] = VBN_VB_OLE_CLICK, [EVENT_DBLCLICK] = VBN_VB_OLE_DBLCLICK,
        [EVENT_VALIDATE] = VBN_VB_OLE_VALIDATE, MOUSE_EVENTS(OLE), FOCUS_EVENTS(OLE)
    },
};

/* The caller keeps the control alive. An error in the handler stays with the form. */
void ui_raise_control(UiControl *control, enum UiEvent event, void **arguments) {
    uint32_t column = event_columns[control->kind][event];
    UiForm *form = control->form;
    if (!column || !form || form->closed || form->pending) return;
    VbaObject *owner = form->self;
    vbv_object_retain(owner);
    int32_t frame[4] = {0};
    int32_t status = vbv_raise_event(frame, control->self, column, arguments, vbvrt_com_call_locale());
    save_error(form, status, frame);
    vbv_object_clear(&owner);
}

/* VB6 raises no events for the values of a designer file. */
int32_t ui_raise_now(void *error, UiControl *control, enum UiEvent event, void **arguments) {
    UiForm *form = control->form;
    if (!form || form->closed || form->building_layout) return 0;
    VbaObject *owner = form->self;
    VbaObject *self = control->self;
    vbv_object_retain(owner);
    vbv_object_retain(self);
    ui_raise_control(control, event, arguments);
    int32_t status = ui_take_error(error, form);
    vbv_object_clear(&self);
    vbv_object_clear(&owner);
    return status;
}

int ui_control_available(const UiControl *control) {
    for (; control; control = control->parent) {
        if (!control->state.enabled || !control->state.visible || control->invisible_at_runtime) return 0;
    }
    return 1;
}

static void click_notify(void *context) {
    UiControl *control = context;
    if (!ui_control_available(control)) return;
    VbaObject *self = control->self;
    vbv_object_retain(self);
    ui_raise_control(control, EVENT_CLICK, NULL);
    vbv_object_clear(&self);
}

static void raise_mouse_event(
    UiForm *form, VbaObject *source, uint32_t column,
    int16_t button, int16_t shift, int32_t x, int32_t y, const UiScale *scale
) {
    if (form->closed || form->pending) return;
    VbaObject *owner = form->self;
    vbv_object_retain(owner);
    vbv_object_retain(source);
    float sx = ui_scale_position(scale, x * 15.0, 0), sy = ui_scale_position(scale, y * 15.0, 1);
    void *arguments[] = {&button, &shift, &sx, &sy};
    int32_t frame[4] = {0};
    int32_t status = vbv_raise_event(frame, source, column, arguments, vbvrt_com_call_locale());
    save_error(form, status, frame);
    vbv_object_clear(&source);
    vbv_object_clear(&owner);
}

/* Whether the kind of control can have the focus. */
static int takes_focus(const UiControl *control) {
    if (control->site_control) return control->site_can_focus;
    return control->kind == UI_BUTTON || control->kind == UI_PICTUREBOX ||
        (control->standard && control->kind != UI_DATA);
}

/* Asks the control with the focus whether the user may leave it for target. */
static int may_leave(UiForm *form, const UiControl *target) {
    UiControl *focused = form->unvalidated ? form->unvalidated : form->focused;
    if (!focused || focused->site_control) return 1;
    /* VB6 also validates a check box when the user clicks it again. */
    if (focused == target && target->kind != UI_CHECK) return 1;
    if (target->skips_validation) {
        form->unvalidated = focused; /* Until the user goes on to another control. */
        return 1;
    }
    VbaObject *self = focused->self;
    vbv_object_retain(self);
    int16_t cancel = 0;
    void *arguments[] = {&cancel};
    ui_raise_control(focused, EVENT_VALIDATE, arguments);
    vbv_object_clear(&self);
    return !cancel;
}

/* VB6 raises the focus events after the code that moved the focus. */
static void report_focus(void *context) {
    UiForm *form = context;
    form->focus_posted = 0;
    UiControl *before = form->focus_reported, *now = form->focused;
    if (form->closed || before == now) return;
    form->focus_reported = now;
    VbaObject *left = before ? before->self : NULL;
    VbaObject *entered = now ? now->self : NULL;
    vbv_object_retain(left);
    vbv_object_retain(entered);
    /* A UserControl's extender has events of its own. */
    if (before && !before->site_control) ui_raise_control(before, EVENT_LOSTFOCUS, NULL);
    if (now && !now->site_control) ui_raise_control(now, EVENT_GOTFOCUS, NULL);
    vbv_object_clear(&entered);
    vbv_object_clear(&left);
}

static void focus_entered(void *context) {
    UiControl *control = context;
    UiForm *form = control->form;
    if (!form || form->closed) return;
    form->focused = control;
    if (!control->skips_validation) form->unvalidated = NULL;
#ifdef _WIN32
    if (form->page) { /* Its window belongs to the host and takes no posted calls. */
        report_focus(form);
        return;
    }
#endif
    const VbaUiHost *host = ui_default_host();
    if (form->focus_posted || form->focus_reported == control || !host->window_post) return;
    form->focus_posted = 1;
    host->window_post(form->handle, report_focus);
}

/* PropertyPage.ValidateControls returns what the handler of the focused control says. */
static int32_t control_validate(void *context) {
    UiControl *control = context;
    uint32_t column = event_columns[control->kind][EVENT_VALIDATE];
    if (!column || !control->form || control->form->closed) return 0;
    VbaObject *owner = control->form->self;
    VbaObject *self = control->self;
    vbv_object_retain(owner);
    vbv_object_retain(self);
    int16_t cancel = 0;
    void *arguments[] = {&cancel};
    int32_t frame[4] = {0};
    int32_t error = vbv_raise_event(frame, self, column, arguments, vbvrt_com_call_locale());
    vbv_object_clear(&self);
    vbv_object_clear(&owner);
    if (error) return error;
    return cancel ? 380 : 0;
}

/* Whether a press at a point starts an automatic drag. Text and pictures are dragged
   at once, items when the pointer moves. Text and items leave the focus where it is:
   llvm/audits/data-object/2026-12-25-vb6-wine. */
static int ole_drag_begins(UiControl *control, int32_t x, int32_t y) {
    const VbaUiHost *host = ui_default_host();
    if (control->kind == UI_PICTUREBOX || control->kind == UI_IMAGE) return 1;
    if (!host->standard || !host->standard->position) return 0;
    if (control->kind == UI_LIST || control->kind == UI_FILES) {
        int32_t item = host->standard->position(control->handle, x, y);
        return item >= 0 && host->standard->item_selected(control->handle, item) &&
            host->window_drag_gesture(control->handle, x, y);
    }
    if (control->kind != UI_TEXT && control->kind != UI_COMBO) return 0;
    int32_t start, length;
    if (ui_standard_selection(control, &start, &length) || !length) return 0;
    int32_t position = host->standard->position(control->handle, x, y);
    return position >= start && position < start + length;
}

static int start_ole_drag(UiControl *control, int32_t x, int32_t y) {
    UiForm *form = control->form;
    if (!control->ole_drag_mode || !control->ole_site || control->ole_dragging || form->closed) return 0;
    if (!ole_drag_begins(control, x, y)) return 0;
    control->ole_pressed = control->kind != UI_COMBO;
    VbaObject *owner = form->self;
    VbaObject *site = control->ole_site;
    vbv_object_retain(owner);
    vbv_object_retain(site);
    int32_t frame[4] = {0};
    int32_t status = vbv_raise_event(frame, site, VBN_VB_VAMBASOLESITE_START, NULL, vbvrt_com_call_locale());
    save_error(form, status, frame);
    vbv_object_clear(&site);
    vbv_object_clear(&owner);
    return 1;
}

static int control_press(void *context, int32_t x, int32_t y) {
    UiControl *control = context;
    UiForm *form = control->form;
    if (!form || form->closed || form->pending || !ui_control_available(control)) return 0;
    VbaObject *self = control->self;
    vbv_object_retain(self);
    int started = start_ole_drag(control, x, y);
    vbv_object_clear(&self);
    return started;
}

static int control_mouse(
    void *context, enum VbaUiMouseAction action, int16_t button, int16_t shift, int32_t x, int32_t y
) {
    UiControl *control = context;
    UiForm *form = control->form;
    if (!form || form->closed || form->pending || !ui_control_available(control)) return 0;
    int pressed = action == VBA_UI_MOUSE_DOWN || action == VBA_UI_MOUSE_DOUBLE_CLICK;
    if (control->ole_pressed && button == 1 && action != VBA_UI_MOUSE_MOVE) {
        control->ole_pressed = 0;
        if (!pressed) return 0;
    }
    VbaObject *self = control->self;
    vbv_object_retain(self);
    int refused = 0;
    if (pressed) {
        refused = control->kind != UI_DATA && !may_leave(form, control);
        if (!refused && control->kind == UI_PICTUREBOX && control->form && !form->closed) {
            const VbaUiHost *host = ui_default_host();
            if (host->window_set_focus) host->window_set_focus(control->handle);
        }
    }
    if (!refused && action == VBA_UI_MOUSE_DOWN && button == 1) refused = start_ole_drag(control, x, y);
    /* A control that has no scale of its own uses twips. */
    UiScale scale = control->kind == UI_PICTUREBOX ? control->drawing.scale : ui_scale_new(1);
    float sx = ui_scale_position(&scale, x * 15.0, 0), sy = ui_scale_position(&scale, y * 15.0, 1);
    void *arguments[] = {&button, &shift, &sx, &sy};
    if (!refused) {
        switch (action) {
        case VBA_UI_MOUSE_MOVE: ui_raise_control(control, EVENT_MOUSEMOVE, arguments); break;
        case VBA_UI_MOUSE_DOWN: ui_raise_control(control, EVENT_MOUSEDOWN, arguments); break;
        case VBA_UI_MOUSE_DOUBLE_CLICK:
            /* A list reports its double clicks. */
            if (control->kind == UI_DIRECTORIES) {
                control->standard->files.opening = (UiMouse){button, shift, sx, sy};
            } else if (control->kind != UI_LIST && control->kind != UI_FILES) {
                ui_raise_control(control, EVENT_DBLCLICK, NULL);
            }
            break;
        default: ui_raise_control(control, EVENT_MOUSEUP, arguments); break;
        }
        if (action == VBA_UI_MOUSE_CLICK) ui_raise_control(control, EVENT_CLICK, NULL);
        /* An OLE control takes the focus when the button is released. */
        const VbaUiHost *host = ui_default_host();
        if (control->kind == UI_OLE && (action == VBA_UI_MOUSE_CLICK || action == VBA_UI_MOUSE_UP) &&
            control->handle && !form->closed && host->window_set_focus
        ) {
            host->window_set_focus(control->handle);
        }
    }
    vbv_object_clear(&self);
    return refused;
}

static int form_shortcut(void *context, uint16_t value, int mnemonic, int query_only);

/* An access key reaches neither the form nor the control as a KeyDown. */
static int is_access_key(UiForm *form, enum VbaUiKeyAction action, int16_t key, int16_t shift) {
    if (action != VBA_UI_KEY_DOWN || !(shift & 4) || !form) return 0;
    int letter = (key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z');
    return letter && form_shortcut(form, (uint16_t)key, 1, 1);
}

static void control_key(void *context, enum VbaUiKeyAction action, int16_t *key, int16_t shift) {
    UiControl *control = context;
    static const enum UiEvent events[] = {
        [VBA_UI_KEY_DOWN] = EVENT_KEYDOWN, [VBA_UI_KEY_PRESS] = EVENT_KEYPRESS, [VBA_UI_KEY_UP] = EVENT_KEYUP,
    };
    if (is_access_key(control->form, action, *key, shift)) return;
    VbaObject *self = control->self;
    vbv_object_retain(self);
    void *arguments[] = {key, &shift};
    ui_raise_control(control, events[action], arguments);
    vbv_object_clear(&self);
}

static void control_change(void *context, enum VbaUiChange change, int32_t item) {
    UiControl *control = context;
    if (!control->standard) {
        if (change == VBA_UI_CLICKED) click_notify(control);
        return;
    }
    UiForm *form = control->form;
    if (!form || form->closed) return;
    VbaObject *self = control->self;
    vbv_object_retain(self);
    ui_standard_change(control, change, item);
    vbv_object_clear(&self);
}

static const VbaUiInput control_input = {
    control_mouse, control_key, focus_entered, control_change, control_validate, control_press,
};

static enum VbaUiClicks control_clicks(const UiControl *control) {
    switch (control->kind) {
    case UI_BUTTON: case UI_CHECK: case UI_OPTION: return VBA_UI_CLICKS_BUTTON;
    case UI_TEXT: return VBA_UI_CLICKS_TEXT;
    case UI_COMBO: case UI_LIST: case UI_HSCROLL: case UI_VSCROLL:
    case UI_DRIVES: case UI_DIRECTORIES: case UI_FILES: return VBA_UI_CLICKS_LIST;
    default: return VBA_UI_CLICKS_INSIDE;
    }
}

static int form_mouse(
    void *context, enum VbaUiMouseAction action, int16_t button, int16_t shift, int32_t x, int32_t y
) {
    UiForm *form = context;
    static const uint32_t columns[] = {
        [VBA_UI_MOUSE_MOVE] = VBN_VB_FORM_MOUSEMOVE, [VBA_UI_MOUSE_DOWN] = VBN_VB_FORM_MOUSEDOWN,
        [VBA_UI_MOUSE_UP] = VBN_VB_FORM_MOUSEUP, [VBA_UI_MOUSE_CLICK] = VBN_VB_FORM_MOUSEUP,
    };
    VbaObject *owner = form->self;
    vbv_object_retain(owner);
    if (action != VBA_UI_MOUSE_DOUBLE_CLICK) {
        raise_mouse_event(form, owner, columns[action], button, shift, x, y, &form->drawing.scale);
    }
    if (action == VBA_UI_MOUSE_CLICK) form_notify(form, VBN_VB_FORM_CLICK, vbvrt_com_call_locale());
    if (action == VBA_UI_MOUSE_DOUBLE_CLICK) form_notify(form, VBN_VB_FORM_DBLCLICK, vbvrt_com_call_locale());
    vbv_object_clear(&owner);
    return 0;
}

static const VbaUiInput form_input = {.mouse = form_mouse};

static int form_key(void *context, enum VbaUiKeyAction action, int16_t *key, int16_t shift, int child) {
    UiForm *form = context;
    if (form->closed || form->pending || (child && !form->keypreview)) return 0;
    if (is_access_key(form, action, *key, shift)) return 0;
    static const uint32_t columns[] = {
        [VBA_UI_KEY_DOWN] = VBN_VB_FORM_KEYDOWN, [VBA_UI_KEY_PRESS] = VBN_VB_FORM_KEYPRESS,
        [VBA_UI_KEY_UP] = VBN_VB_FORM_KEYUP,
    };
    VbaObject *owner = form->self;
    vbv_object_retain(owner);
    void *arguments[] = {key, &shift};
    int32_t frame[4] = {0};
    int32_t status = vbv_raise_event(frame, owner, columns[action], arguments, vbvrt_com_call_locale());
    save_error(form, status, frame);
    int consumed = status || !*key || form->closed;
    vbv_object_clear(&owner);
    return consumed;
}

static void site_mouse(
    void *context, enum VbaUiMouseAction action, int16_t button, int16_t shift, int32_t x, int32_t y
) {
    UiControl *site = context;
    UiForm *form = site->form;
    if (form->closed || form->pending || site->events_frozen || !site->state.enabled || !site->state.visible) return;
    static const uint32_t columns[] = {
        [VBA_UI_MOUSE_MOVE] = VBN_VB_PICTUREBOX_VAMBASMOUSEMOVE,
        [VBA_UI_MOUSE_DOWN] = VBN_VB_PICTUREBOX_VAMBASMOUSEDOWN,
        [VBA_UI_MOUSE_UP] = VBN_VB_PICTUREBOX_VAMBASMOUSEUP,
        [VBA_UI_MOUSE_CLICK] = VBN_VB_PICTUREBOX_VAMBASMOUSEUP,
        [VBA_UI_MOUSE_DOUBLE_CLICK] = VBN_VB_PICTUREBOX_VAMBASDBLCLICK,
    };
    VbaObject *source = site->self;
    VbaObject *owner = form->self;
    vbv_object_retain(source);
    vbv_object_retain(owner);
    if (action != VBA_UI_MOUSE_DOUBLE_CLICK) {
        raise_mouse_event(form, source, columns[action], button, shift, x, y, &site->drawing.scale);
    }
    if (!form->closed && !form->pending && (action == VBA_UI_MOUSE_CLICK || action == VBA_UI_MOUSE_DOUBLE_CLICK)) {
        uint32_t column = action == VBA_UI_MOUSE_CLICK ? VBN_VB_PICTUREBOX_VAMBASCLICK : columns[action];
        int32_t frame[4] = {0};
        int32_t status = vbv_raise_event(frame, source, column, NULL, vbvrt_com_call_locale());
        save_error(form, status, frame);
    }
    vbv_object_clear(&source);
    vbv_object_clear(&owner);
}

static void raise_ole_target(
    UiForm *form, VbaObject *source, uint32_t column, const UiScale *scale,
    void *data, VbaObject **object, int32_t *effect, int16_t button, int16_t shift,
    int32_t x, int32_t y, int16_t state, int drop
) {
    VbaObject *form_owner = form->self;
    vbv_object_retain(form_owner);
    vbv_object_retain(source);
    intptr_t handle = (intptr_t)data;
    float sx = ui_scale_position(scale, x * 15.0, 0);
    float sy = ui_scale_position(scale, y * 15.0, 1);
    int16_t dropped = drop ? -1 : 0;
    void *arguments[] = {&handle, object, effect, &button, &shift, &sx, &sy, &state, &dropped};
    int32_t error[4] = {0};
    int32_t status = vbv_raise_event(error, source, column, arguments, vbvrt_com_call_locale());
    if (status) *effect = 0;
    save_error(form, status, error);
    vbv_object_clear(&source);
    vbv_object_clear(&form_owner);
}

static void ole_target_event(
    void *context, void *data, VbaObject **object, int32_t *effect, int16_t button, int16_t shift,
    int32_t x, int32_t y, int16_t state, int drop
) {
    UiControl *control = context;
    UiForm *form = control->form;
    if (form->closed || form->pending || !control->state.enabled || !control->state.visible) {
        *effect = 0;
        return;
    }
    /* A control that has no scale of its own uses twips. */
    UiScale scale = control->kind == UI_PICTUREBOX ? control->drawing.scale : ui_scale_new(1);
    VbaObject *site = control->ole_site;
    uint32_t column = site ? VBN_VB_VAMBASOLESITE_TARGET : VBN_VB_PICTUREBOX_VAMBASOLETARGET;
    raise_ole_target(
        form, site ? site : control->self, column, &scale,
        data, object, effect, button, shift, x, y, state, drop
    );
}

static void form_ole_target_event(
    void *context, void *data, VbaObject **object, int32_t *effect, int16_t button, int16_t shift,
    int32_t x, int32_t y, int16_t state, int drop
) {
    UiForm *form = context;
    if (form->closed || form->pending || !form->enabled || !form->visible) {
        *effect = 0;
        return;
    }
    raise_ole_target(
        form, form->self, VBN_VB_FORM_VAMBASOLETARGET, &form->drawing.scale,
        data, object, effect, button, shift, x, y, state, drop
    );
}

static int ole_feedback_event(void *context, int32_t effect) {
    UiControl *control = context;
    UiForm *form = control->form;
    if (form->closed || form->pending) return 1;
    int16_t use_default = -1;
    void *arguments[] = {&effect, &use_default};
    int32_t error[4] = {0};
    VbaObject *site = control->ole_site;
    uint32_t column = site ? VBN_VB_VAMBASOLESITE_FEEDBACK : VBN_VB_PICTUREBOX_VAMBASOLEFEEDBACK;
    int32_t status = vbv_raise_event(
        error, site ? site : control->self, column, arguments, vbvrt_com_call_locale()
    );
    save_error(form, status, error);
    return use_default != 0;
}

static void classic_target_event(void *context, void *sender, int32_t x, int32_t y, int16_t state, int drop) {
    UiControl *control = context;
    UiControl *from = sender;
    UiForm *form = control->form;
    if (form->closed || form->pending || !control->state.enabled || !control->state.visible) return;
    VbaObject *owner = form->self;
    VbaObject *target = control->self;
    VbaObject *source = from->site_extender;
    if (!source) return;
    vbv_object_retain(owner);
    vbv_object_retain(target);
    vbv_object_retain(source);
    const UiScale *scale = &control->drawing.scale;
    float sx = ui_scale_position(scale, x * 15.0, 0), sy = ui_scale_position(scale, y * 15.0, 1);
    int16_t dropped = drop ? -1 : 0;
    void *arguments[] = {&source, &sx, &sy, &state, &dropped};
    int32_t error[4] = {0};
    int32_t status = vbv_raise_event(
        error, target, VBN_VB_PICTUREBOX_VAMBASCLASSICTARGET, arguments, vbvrt_com_call_locale()
    );
    save_error(form, status, error);
    vbv_object_clear(&source);
    vbv_object_clear(&target);
    vbv_object_clear(&owner);
}

static int32_t apply_font(void *window, void *paint_dc, VbaObject *font) {
    const VbaUiHost *host = ui_default_host();
    font = vbvrt_object_owner(font);
    UiFont *local = check(font, &vbv_native_vb_stdfont_state) == 0 ? vbvrt_native_state(font) : NULL;
    if (!host->window_drawing_font) return font && !local ? 453 : 0;
    return host->window_drawing_font(window, paint_dc, local ? &local->style : NULL, local ? NULL : font);
}

static int32_t apply_drawing_font(UiControl *control, void *paint_dc, VbaObject *font) {
    return apply_font(control->handle, paint_dc, font);
}

static void site_paint(void *context, void *dc) {
    UiControl *control = context;
    UiForm *form = control->form;
    if (!form || form->closed || form->pending) return;
    VbaObject *owner = form->self;
    VbaObject *target = control->self;
    vbv_object_retain(owner);
    vbv_object_retain(target);
    void *previous = control->paint_dc;
    control->paint_dc = dc;
    int32_t error[4] = {0};
    int32_t status = 0;
    if (control->site_font) status = apply_drawing_font(control, dc, control->site_font);
    if (!status) status = vbv_raise_event(error, target, VBN_VB_PICTUREBOX_VAMBASPAINT, NULL, vbvrt_com_call_locale());
    control->paint_dc = previous;
    save_error(form, status, error);
    vbv_object_clear(&target);
    vbv_object_clear(&owner);
}

static void picture_paint(void *context, void *dc) {
    UiControl *control = context;
    if (control->state.autoredraw) return;
    VbaObject *self = control->self;
    vbv_object_retain(self);
    void *previous = control->paint_dc;
    control->paint_dc = dc;
    ui_raise_control(control, EVENT_PAINT, NULL);
    control->paint_dc = previous;
    vbv_object_clear(&self);
}

static void form_paint(void *context, void *dc) {
    UiForm *form = context;
    if (form->autoredraw) return;
    VbaObject *self = form->self;
    vbv_object_retain(self);
    void *previous = form->paint_dc;
    form->paint_dc = dc;
    form_notify(form, VBN_VB_FORM_PAINT, vbvrt_com_call_locale());
    form->paint_dc = previous;
    vbv_object_clear(&self);
}

static void site_focus_transition(void *context, int entering) {
    UiControl *control = context;
    UiForm *form = control->form;
    if (entering && !form->closed) focus_entered(control);
    if (form->closed || form->pending || control->events_frozen) return;
    VbaObject *owner = form->self;
    VbaObject *target = control->site_extender;
    vbv_object_retain(owner);
    vbv_object_retain(target);
    uint32_t column = entering ? VBN_VB_VBCONTROLEXTENDER_GOTFOCUS : VBN_VB_VBCONTROLEXTENDER_LOSTFOCUS;
    int32_t frame[4] = {0};
    int32_t status = vbv_raise_event(frame, target, column, NULL, vbvrt_com_call_locale());
    save_error(form, status, frame);
    vbv_object_clear(&target);
    vbv_object_clear(&owner);
}

static int site_key(void *context, enum VbaUiKeyAction action, int16_t *key, int16_t shift, int child) {
    UiControl *site = context;
    UiForm *form = site->form;
    if (form->closed || form->pending || site->events_frozen || (child && !site->site_key_preview)) return 0;
    if (is_access_key(form, action, *key, shift)) return 0;
    static const uint32_t columns[] = {
        [VBA_UI_KEY_DOWN] = VBN_VB_PICTUREBOX_VAMBASKEYDOWN,
        [VBA_UI_KEY_PRESS] = VBN_VB_PICTUREBOX_VAMBASKEYPRESS,
        [VBA_UI_KEY_UP] = VBN_VB_PICTUREBOX_VAMBASKEYUP,
    };
    VbaObject *source = site->self;
    VbaObject *owner = form->self;
    vbv_object_retain(source);
    vbv_object_retain(owner);
    void *arguments[] = {key, &shift};
    int32_t frame[4] = {0};
    int32_t status = vbv_raise_event(frame, source, columns[action], arguments, vbvrt_com_call_locale());
    save_error(form, status, frame);
    int consumed = status || !*key || form->closed;
    vbv_object_clear(&source);
    vbv_object_clear(&owner);
    return consumed;
}

static int site_hit_test(void *context, int32_t x, int32_t y, int child, int painted) {
    UiControl *control = context;
    UiForm *form = control->form;
    if (form->closed || form->pending || control->events_frozen) return 1;
    VbaObject *owner = form->self;
    VbaObject *target = control->self;
    vbv_object_retain(owner);
    vbv_object_retain(target);
    const UiScale *scale = &control->drawing.scale;
    float sx = ui_scale_position(scale, x * 15.0, 0);
    float sy = ui_scale_position(scale, y * 15.0, 1);
    int16_t result = 3;
    if (control->site_windowless && control->back_style != 1) {
        int mode = control->site_hit_behavior;
        result = mode && (child || (mode == 2 && painted)) ? 3 : 0;
    }
    void *arguments[] = {&sx, &sy, &result};
    int32_t frame[4] = {0};
    int32_t status = vbv_raise_event(frame, target, VBN_VB_PICTUREBOX_VAMBASHITTEST, arguments, vbvrt_com_call_locale());
    save_error(form, status, frame);
    vbv_object_clear(&target);
    vbv_object_clear(&owner);
    return result >= 2;
}

static void apply_site_palette(const VbaUiHost *host, UiControl *control) {
    if (!control->handle || !host->window_palette) return;
    VbaObject *palette = control->site_palette;
    host->window_palette(control->handle, control->site_palette_mode, picture_data(palette), foreign_picture(palette));
}

static int32_t apply_site_mask(UiControl *control, int clip, int32_t color, VbaObject *mask) {
    const VbaUiHost *host = ui_default_host();
    if (!control->handle || !host->window_hit_mask) return 0;
    return host->window_hit_mask(control->handle, clip, color, picture_data(mask), foreign_picture(mask));
}

static int32_t configure_site_window(const VbaUiHost *host, UiControl *control) {
    if (host->window_mouse_events) {
        host->window_mouse_events(control->handle, site_mouse, control);
    }
    if (host->window_paint_events && control->site_handles_paint && !strcmp(host->name, "win32")) {
        host->window_paint_events(control->handle, site_paint, control);
    }
    if (host->window_tab_stop) {
        host->window_tab_stop(control->handle, control->site_can_focus && control->tab_stop);
    }
    if (host->window_focus_transitions) {
        host->window_focus_transitions(control->handle, site_focus_transition, control);
    }
    if (host->window_key_events) {
        host->window_key_events(control->handle, site_key, control);
    }
    if (control->site_unclipped && host->window_clip_children) {
        host->window_clip_children(control->handle, 0);
    }
    apply_site_palette(host, control);
    if (control->site_hit_test && host->window_hit_test) {
        host->window_hit_test(control->handle, site_hit_test, control, control->site_windowless);
    }
    return apply_site_mask(control, control->site_clip_behavior, control->site_mask_color, control->site_mask_picture);
}

static int accepts_shortcut(UiControl *control) {
    return control && control->site_control && !control->events_frozen && ui_control_available(control);
}

#ifdef _WIN32
static int form_mnemonic(void *context, void *message, int32_t shift) {
    UiForm *form = context;
    MSG *msg = message;
    VbaObject *owner = form->self;
    vbv_object_retain(owner);
    const VbaUiHost *host = ui_default_host();
    const VbaLocale *locale = vbvrt_com_call_locale();
    int16_t handled = 0;
    for (UiControl *control = form->controls; control && !handled && !form->closed && !form->pending;) {
        if (!accepts_shortcut(control)) {
            control = control->next;
            continue;
        }
        VbaObject *target = control->self;
        vbv_object_retain(target);
        int16_t supplied = 0, count = 0;
        intptr_t table = 0;
        int32_t flags = 0;
        void *info[] = {&supplied, &count, &table, &flags};
        int32_t error[4] = {0};
        int32_t status = vbv_raise_event(error, target, VBN_VB_PICTUREBOX_VAMBASCONTROLINFO, info, locale);
        if (
            !status && supplied && count > 0 && table && IsAccelerator((HACCEL)table, count, msg, NULL) &&
            !form->closed && accepts_shortcut(control)
        ) {
            if (control->site_can_focus && control->handle && !host->window_contains_focus(control->handle)) {
                host->window_set_focus(control->handle);
            }
            if (!form->closed && !form->pending) {
                intptr_t hwnd = (intptr_t)msg->hwnd, key = (intptr_t)msg->wParam, data = msg->lParam;
                int32_t kind = msg->message;
                void *arguments[] = {&handled, &hwnd, &kind, &key, &data, &shift};
                status = vbv_raise_event(error, target, VBN_VB_PICTUREBOX_VAMBASMNEMONIC, arguments, locale);
            }
        }
        save_error(form, status, error);
        control = control->next;
        vbv_object_clear(&target);
    }
    vbv_object_clear(&owner);
    return handled != 0;
}
#endif

/* The surface of the UserControl that declares control, or NULL. */
static UiControl *designer_surface(const UiControl *control) {
    if (!control->designer) return NULL;
    UiControl *surface = control->parent;
    while (surface && surface->site_control != control->designer) surface = surface->parent;
    return surface;
}

/* Whether another option button beside this one is set, which Tab reaches instead. */
static int yields_tab(const UiControl *option) {
    if (option->kind != UI_OPTION || option->standard->value) return 0;
    for (const UiControl *other = option->form->controls; other; other = other->next) {
        if (other->kind == UI_OPTION && other->parent == option->parent && other->standard->value) return 1;
    }
    return 0;
}

static int accepts_focus(UiControl *control) {
    if (!control->handle || !control->tab_stop || !ui_control_available(control)) return 0;
    if (!takes_focus(control)) return 0;
    if (!control->site_control) return 1;
    if (!control->site_can_focus) return 0;
    /* A UserControl passes the focus on to its own controls. */
    for (UiControl *inner = control->form->controls; inner; inner = inner->next) {
        if (designer_surface(inner) == control && accepts_focus(inner)) return 0;
    }
    return 1;
}

static int designer_depth(const UiControl *control) {
    int depth = 0;
    for (control = designer_surface(control); control; control = designer_surface(control)) depth++;
    return depth;
}

/* Orders controls by TabIndex within each designer. The controls of a
   UserControl take its place in the order of the designer around it. */
static int tab_before(const UiControl *left, const UiControl *right) {
    int left_depth = designer_depth(left);
    int right_depth = designer_depth(right);
    int outer_first = left_depth < right_depth;
    for (; left_depth > right_depth; left_depth--) left = designer_surface(left);
    for (; right_depth > left_depth; right_depth--) right = designer_surface(right);
    if (left == right) return outer_first;
    while (designer_surface(left) != designer_surface(right)) {
        left = designer_surface(left);
        right = designer_surface(right);
    }
    if (left->tab_index != right->tab_index) return left->tab_index < right->tab_index;
    while (left && left != right) left = left->next;
    return left != NULL;
}

/* The control that follows current in the tab order, or the first one. */
static UiControl *tab_neighbour(UiForm *form, const UiControl *current, int direction) {
    int reverse = direction & VBA_UI_TAB_BACK;
    UiControl *next = NULL, *wrap = NULL;
    for (UiControl *control = form->controls; control; control = control->next) {
        if (!accepts_focus(control) || (!(direction & VBA_UI_TAB_ARROW) && yields_tab(control))) continue;
        if (!wrap || (reverse ? tab_before(wrap, control) : tab_before(control, wrap))) wrap = control;
        if (current && (
            control == current ||
            (reverse ? !tab_before(control, current) : !tab_before(current, control))
        )) continue;
        if (!next || (reverse ? tab_before(next, control) : tab_before(control, next))) next = control;
    }
    return next ? next : wrap;
}

/* Moves the focus for the user, who may have to stay where they are. */
static void user_focus(UiForm *form, UiControl *target) {
    const VbaUiHost *host = ui_default_host();
    if (!host->window_set_focus) return;
    VbaObject *self = target->self;
    vbv_object_retain(self);
    if (may_leave(form, target) && !form->closed && target->handle) host->window_set_focus(target->handle);
    vbv_object_clear(&self);
}

static int form_focus_tab(void *context, int direction) {
    UiForm *form = context;
    if (form->closed || form->pending) return 0;
    const VbaUiHost *host = ui_default_host();
    UiControl *current = NULL;
    for (UiControl *control = form->controls; control; control = control->next) {
        if (control->handle && host->window_contains_focus(control->handle)) current = control;
    }
    UiControl *next = tab_neighbour(form, current, direction);
    if (!next) return 0;
    if (!host->window_contains_focus(next->handle)) user_focus(form, next);
    return 1;
}

/* The focus cannot stay in a control that is about to be disabled or hidden. */
static int focus_inside(const UiControl *control) {
    if (!control->form) return 0;
#ifdef _WIN32
    if (control->form->page) return 0;
#endif
    const UiControl *focused = control->form->focused;
    while (focused && focused != control) focused = focused->parent;
    return focused != NULL;
}

static void validate_focused(UiForm *form) {
    UiControl *focused = form->focused;
    if (focused->site_control) return;
    VbaObject *self = focused->self;
    vbv_object_retain(self);
    int16_t cancel = 0;
    void *arguments[] = {&cancel};
    ui_raise_control(focused, EVENT_VALIDATE, arguments);
    vbv_object_clear(&self);
}

static void leave_unavailable(UiForm *form) {
    UiControl *focused = form->focused;
    if (!focused || form->closed || ui_control_available(focused)) return;
    const VbaUiHost *host = ui_default_host();
    UiControl *next = tab_neighbour(form, focused, 0);
    if (next && host->window_set_focus && !host->window_set_focus(next->handle)) return;
    form->focused = NULL;
    form->unvalidated = NULL;
}

static UiControl *effective_default(UiForm *form) {
    const VbaUiHost *host = ui_default_host();
    if (host->window_contains_focus) {
        for (UiControl *control = form->controls; control; control = control->next) {
            if (control->site_default_cancel && control->handle && accepts_shortcut(control) &&
                host->window_contains_focus(control->handle)) return control;
        }
    }
    return form->default_control;
}

static int matches_shortcut(VbaString keys, uint16_t value) {
    uint32_t length = vbvrt_bstr_len(keys.data);
    for (uint32_t i = 0; i < length; i++) {
#ifdef _WIN32
        if (CompareStringOrdinal((const WCHAR *)&value, 1, (const WCHAR *)&keys.data[i], 1, TRUE) == CSTR_EQUAL) return 1;
#else
        if (keys.data[i] == value) return 1;
#endif
    }
    return 0;
}

/* Whether a caption has value as its access key. */
/* Buttons react to their access key themselves. Others pass it to the next control. */
static int is_button(const UiControl *control) {
    return control->kind == UI_BUTTON || control->kind == UI_CHECK || control->kind == UI_OPTION;
}

static int caption_mnemonic(const UiControl *control, uint16_t value) {
    if (!is_button(control) && control->kind != UI_LABEL && control->kind != UI_FRAME) return 0;
    if (control->kind == UI_LABEL && !control->state.label.mnemonic) return 0;
    const uint16_t *text = control->state.caption.value.pointer;
    uint32_t length = vbvrt_bstr_len(text);
    for (uint32_t i = 0; i + 1 < length; i++) {
        if (text[i] != '&') continue;
        i++;
        if (text[i] == '&') continue;
        uint16_t key = text[i];
        if (key >= 'A' && key <= 'Z') key += 'a' - 'A';
        if (value >= 'A' && value <= 'Z') value += 'a' - 'A';
        return key == value;
    }
    return 0;
}

static int native_shortcut(UiForm *form, UiControl *control, int mnemonic) {
    VbaObject *owner = form->self;
    VbaObject *target = control->self;
    vbv_object_retain(owner);
    vbv_object_retain(target);
    if (mnemonic) {
        UiControl *entered = is_button(control) ? control : tab_neighbour(form, control, 0);
        if (entered && entered != form->focused) user_focus(form, entered);
        if (is_button(control) && form->focused == control) control_change(control, VBA_UI_CLICKED, 0);
    } else {
        click_notify(control);
    }
    vbv_object_clear(&target);
    vbv_object_clear(&owner);
    return 1;
}

static int form_shortcut(void *context, uint16_t value, int mnemonic, int query_only) {
    UiForm *form = context;
    if (form->closed || form->pending) return 0;
    UiControl *control = NULL;
    if (mnemonic) {
        for (control = form->controls; control; control = control->next) {
            if (matches_shortcut(control->access_keys, value) && accepts_shortcut(control)) break;
            if (control->handle && caption_mnemonic(control, value) && ui_control_available(control)) break;
        }
    } else if (value == 13 && form->focused && form->focused->kind == UI_BUTTON) {
        control = form->focused;
    } else {
        control = value == 13 ? effective_default(form) : form->cancel_control;
    }
    if (!control) return 0;
    if (!control->site_control) {
        if (!control->handle || !ui_control_available(control)) return 0;
        return query_only || native_shortcut(form, control, mnemonic);
    }
    if (!accepts_shortcut(control)) return 0;
    if (query_only) return 1;
    if (mnemonic && control->site_forward_focus) {
        const VbaUiHost *host = ui_default_host();
        if (control->handle && host->window_focus_next) host->window_focus_next(control->handle);
        return 1;
    }
    VbaObject *target = control->self;
    VbaObject *owner = form->self;
    vbv_object_retain(target);
    vbv_object_retain(owner);
    const VbaUiHost *host = ui_default_host();
    if (
        mnemonic && control->site_can_focus && control->handle && host->window_set_focus &&
        (!host->window_contains_focus || !host->window_contains_focus(control->handle))
    ) {
        host->window_set_focus(control->handle);
    }
    if (!form->closed && !form->pending) {
        int16_t key = (int16_t)value;
        void *arguments[] = {&key};
        int32_t error[4] = {0};
        int32_t status = vbv_raise_event(
            error, target, VBN_VB_PICTUREBOX_VAMBASACCESSKEYPRESS, arguments, vbvrt_com_call_locale()
        );
        save_error(form, status, error);
    }
    vbv_object_clear(&target);
    vbv_object_clear(&owner);
    return 1;
}

static void form_notify(UiForm *form, uint32_t column, const VbaLocale *conversion_locale) {
    if (form->closed || form->pending) return;
    VbaObject *self = form->self;
    vbv_object_retain(self);
    int32_t frame[4] = {0};
    int32_t status = vbv_raise_event(frame, self, column, NULL, conversion_locale);
    save_error(form, status, frame);
    vbv_object_clear(&self);
}

static void notify_form_focus(UiForm *form) {
    if (!form->visible || form->unloading || form->focus_notified || form != active_form) return;
    for (UiControl *control = form->controls; control; control = control->next) {
        if (accepts_focus(control)) return;
    }
    form->focus_notified = 1;
    form_notify(form, VBN_VB_FORM_GOTFOCUS, vbvrt_com_call_locale());
}

static void form_focus(void *context, int entering) {
    UiForm *form = context;
    form->has_focus = entering;
    if (entering) {
        notify_form_focus(form);
    } else if (form->focus_notified) {
        form->focus_notified = 0;
        if (!form->unloading) form_notify(form, VBN_VB_FORM_LOSTFOCUS, vbvrt_com_call_locale());
    }
}

static void hide_notify(void *context) {
    const VbaLocale *callback_locale = vbvrt_com_call_locale();
    UiForm *form = context;
    form->visible = 0;
    form_notify(form, VBN_VB_FORM_CLOSEREQUESTED, callback_locale);
}

static void activate_notify(void *context) {
    const VbaLocale *callback_locale = vbvrt_com_call_locale();
    UiForm *form = context;
    if (form == active_form || form->closed || !form->visible) return;

    UiForm *previous = active_form;
    VbaObject *self = form->self;
    VbaObject *owner = previous ? previous->self : NULL;
    vbv_object_retain(self);
    vbv_object_retain(owner);

    /* A Deactivate handler can unload either form or activate a third one. */
    active_form = NULL;
    uint64_t generation = ++activation_generation;
    if (previous) form_notify(previous, VBN_VB_FORM_DEACTIVATE, callback_locale);
    if (
        activation_generation == generation &&
        !form->closed && form->visible
    ) {
        active_form = form;
        if (form->resize_pending) notify_resizes(form, callback_locale);
        form_notify(form, VBN_VB_FORM_ACTIVATE, callback_locale);
        if (form->has_focus) notify_form_focus(form);
    }

    vbv_object_clear(&owner);
    vbv_object_clear(&self);
}

static int32_t update_form(UiForm *form, VbaUiRect bounds, int positioned) {
    if (form->closed) return 91;
    if (!form->handle) return 0;
    VbaUiRect pixels = {
        ui_pixels(bounds.left), ui_pixels(bounds.top),
        ui_pixels(bounds.width), ui_pixels(bounds.height)
    };
    return ui_default_host()->window_bounds(form->handle, pixels, positioned);
}

static void destroy_control_handle(UiControl *control) {
    const VbaUiHost *host = ui_default_host();
    if (control->kind == UI_MENU) {
        host->menu_destroy(control->handle);
    } else if (control->kind == UI_FRAME) {
        host->frame_destroy(control->handle);
    } else if (control->kind == UI_PICTUREBOX) {
        host->window_destroy(control->handle);
    } else if (control->standard) {
        ui_standard_retire(control);
        host->standard->destroy(control->handle);
    } else {
        host->button_destroy(control->handle);
    }
    control->handle = NULL;
}

static void destroy_control_tree(UiControl *parent) {
    for (UiControl *child = parent->form->controls; child; child = child->next) {
        if (child->parent == parent && child->handle) destroy_control_tree(child);
    }
    destroy_control_handle(parent);
}

static int32_t realize_control(UiControl *control) {
    if (control->handle || control->kind == UI_TIMER) return 0;
    const VbaUiHost *host = ui_default_host();
    int32_t status = 0;
    if (control->parent) status = realize_control(control->parent);
    if (status) return status;
    if (control->shape) {
        if (!host->draw_shape) return 453;
        ui_shapes_changed(control);
        return 0;
    }
    void *container = control->parent ? control->parent->handle : control->form->handle;
    if (control->kind == UI_MENU) {
        VbaString caption = {.data = control->state.caption.value.pointer};
        int separator = menu_separator(&caption);
        status = host->menu_new(&control->handle, control->form->handle,
            control->parent ? control->parent->handle : NULL, click_notify, control, separator);
    } else if (control->kind == UI_IMAGE) {
        status = host->image_new(&control->handle, container, click_notify, control);
    } else if (control->kind == UI_PICTUREBOX) {
        if (!host->picturebox_new) return 429;
        status = host->picturebox_new(&control->handle, container);
    } else if (control->kind == UI_FRAME) {
        if (!host->frame_new) return 453;
        status = host->frame_new(&control->handle, container);
    } else if (control->standard) {
        status = ui_standard_realize(control, container);
    } else {
        status = (control->kind == UI_LABEL ? host->label_new : host->button_new)(
            &control->handle, container, click_notify, control);
    }
    if (!status && control->kind == UI_PICTUREBOX && host->picturebox_back_color &&
        control->back_color != (int32_t)UINT32_C(0x8000000f)
    ) {
        status = host->picturebox_back_color(control->handle, control->back_color);
    }
    if (!status) status = update_control(control, &control->state);
    if (!status && control->colored && (control->kind == UI_FRAME || control->standard)) {
        status = show_colors(control, control->back_color, control->fore_color);
    }
    if (!status && control->kind == UI_BUTTON && host->button_style && control->button_style) {
        status = host->button_style(control->handle, control->button_style, control->back_color);
    }
    if (!status && control->kind == UI_BUTTON && host->button_appearance && !control->state.appearance) {
        host->button_appearance(control->handle, 1);
    }
    if (!status && control->kind == UI_PICTUREBOX && host->window_fore_color) {
        status = host->window_fore_color(control->handle, control->fore_color);
    }
    if (!status && control->site_help_context && host->window_help_context) {
        status = host->window_help_context(control->handle, control->site_help_context);
    }
    if (!status && control->site_tooltip.data && host->window_tooltip) {
        if ((control->kind == UI_BUTTON || control->standard) && host->button_tooltip) {
            status = host->button_tooltip(control->handle, &control->site_tooltip);
        } else {
            status = host->window_tooltip(control->handle, &control->site_tooltip);
        }
    }
    if (!status && control->ole_drop_mode && host->window_ole_target) {
        status = host->window_ole_target(control->handle, ole_target_event, control);
    }
    if (!status && control->site_control && host->window_classic_site) {
        status = host->window_classic_site(control->handle, control->drag_mode, classic_target_event, control);
    }
    if (!status && control->site_control) status = configure_site_window(host, control);
    if (!status && (control->kind == UI_BUTTON || control->standard) && host->window_tab_stop) {
        host->window_tab_stop(control->handle, control->tab_stop);
    }
    if (!status && control->kind == UI_PICTUREBOX) {
        if (host->window_transparent) host->window_transparent(control->handle, control->back_style != 1);
        if (host->window_fore_color) status = host->window_fore_color(control->handle, control->fore_color);
    }
    if (!status && control->kind == UI_PICTUREBOX && !control->site_control && host->window_paint_events) {
        host->window_paint_events(control->handle, picture_paint, control);
    }
    if (!status && control->kind != UI_MENU) {
        apply_control_pointer(control);
        if (host->control_input && !control->site_control) {
            host->control_input(control->handle, &control_input, control, control_clicks(control));
        }
    }
    if (status && control->handle) destroy_control_handle(control);
    if (!status) ui_shapes_cover(control);
    return status;
}

static void timer_stop(UiControl *control) {
    if (!control->timer) return;
    ui_default_host()->timer_stop(control->timer);
    control->timer = NULL;
}

/* Unloading disables a Timer that the program may still hold. */
static void timer_end(UiControl *control) {
    if (control->kind != UI_TIMER) return;
    timer_stop(control);
    control->state.enabled = 0;
}

static void destroy_handles(UiForm *form) {
    for (UiControl *control = form->controls; control; control = control->next) timer_end(control);
    /* Unload does not raise Deactivate, and must not leave a borrowed pointer. */
    if (active_form == form) {
        active_form = NULL;
        activation_generation++;
    }
    const VbaUiHost *host = ui_default_host();
    /* Reparenting can put an earlier control inside a later container. */
    for (;;) {
        UiControl *last = NULL;
        for (UiControl *control = form->controls; control; control = control->next) {
            if (control->handle) last = control;
        }
        if (!last) break;
        destroy_control_tree(last);
    }
    if (form->handle) {
        for (UiForm *child = forms; child; child = child->next) {
            if (child->show_owner == form) child->show_owner = NULL;
        }
        host->window_destroy(form->handle);
        form->handle = NULL;
    }
    form->show_owner = NULL;
    form->focused = NULL;
    form->unvalidated = NULL;
    form->focus_reported = NULL;
    form->focus_posted = 0;
    form->focus_notified = 0;
    form->has_focus = 0;
    form->visible = 0;
    form->shown = 0;
}

static int32_t apply_form_style(UiForm *form) {
    const VbaUiHost *host = ui_default_host();
    int32_t error = host->window_style(
        form->handle, form->border, form->maxbutton, form->startup,
        form->control_box, form->moveable, form->show_in_taskbar
    );
    if (error) return error;
    if (host->window_min_button) host->window_min_button(form->handle, form->minbutton);
    return 0;
}

static int32_t realize(UiForm *form) {
    if (form->closed) return 91;
    if (form->handle) return 0;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_new) return 429;
    int32_t status;
    if (form->mdi_frame) {
        if (!host->mdi_frame_new) return 453;
        status = host->mdi_frame_new(&form->handle, hide_notify, form, form->has_dc);
    } else {
        status = host->window_new(
            &form->handle, hide_notify, form, form->vb6_window_class, form->has_dc
        );
    }
    if (!status && !form->enabled && host->window_enable) host->window_enable(form->handle, 0);
    /* Native focus-out also occurs on application switches. VB Deactivate is
       raised only when another form becomes active, in activate_notify. */
    if (!status) host->window_events(form->handle, activate_notify, NULL);
    if (!status && form->site_owner && host->window_form_focus) {
        host->window_form_focus(form->handle, form_focus);
    }
    if (!status && host->window_shortcuts) host->window_shortcuts(form->handle, form_shortcut, form);
    if (!status && host->window_key_events) host->window_key_events(form->handle, form_key, form);
    if (!status && host->window_tab_events) host->window_tab_events(form->handle, form_focus_tab);
#ifdef _WIN32
    if (!status && host->window_mnemonic_events) host->window_mnemonic_events(form->handle, form_mnemonic);
#endif
    if (!status && host->control_input) {
        host->control_input(form->handle, &form_input, form, VBA_UI_CLICKS_INSIDE);
    }
    if (!status && form->site_owner && host->window_paint_events) {
        host->window_paint_events(form->handle, form_paint, form);
    }
    if (!status) status = apply_form_style(form);
    if (!status && !form->clip_controls && host->window_clip_children) {
        host->window_clip_children(form->handle, 0);
    }
    if (!status) apply_pointer(form->handle, form, NULL);
    if (!status) status = host->window_title(form->handle, form->caption.value.pointer, caption_length(&form->caption));
    if (!status && host->picturebox_back_color && form->back_color != (int32_t)UINT32_C(0x8000000f)) {
        status = host->picturebox_back_color(form->handle, form->back_color);
    }
    if (!status) status = update_form(form, form->bounds, form->positioned);
    if (!status) status = host->window_autoredraw(form->handle, form->autoredraw);
    for (UiControl *control = form->controls; !status && control; control = control->next) {
        status = realize_control(control);
    }
    if (!status && form->icon) {
        const VbaUiPicture *icon = picture_data(form->icon);
        status = host->window_icon(form->handle, icon->data, icon->size);
    }
    if (!status && form->picture && host->window_picture) {
        status = host->window_picture(form->handle, picture_data(form->picture));
    }
    if (!status && form->site_owner && host->window_resize_events) {
        host->window_resize_events(form->handle, resize_notify);
    }
    if (!status && form->ole_drop_mode) {
        status = host->window_ole_target(form->handle, form_ole_target_event, form);
    }
    if (status) destroy_handles(form);
    return status;
}

int32_t ui_form_show(VbaObject *self) {
    int32_t status = check(self, &vbv_native_vb_form_state);
    if (status) return status;
    UiForm *form = vbvrt_native_state(self);
    status = realize(form);
    if (status) return status;
    const VbaUiHost *host = ui_default_host();
    int initial_focus = !form->shown && form->site_owner && host->window_tab_events;
    if (!form->shown && form->site_owner) form->resize_pending = 1; /* VB6 raises Resize at the first Show. */
    form->shown = 1;
    form->visible = 1;
    vbv_object_retain(self);
    if (form->window_state_pending) {
        form->window_state_pending = 0;
        host->window_set_state(form->handle, form->window_state);
    } else {
        host->window_visible(form->handle, 1);
    }
    if (initial_focus && form->visible && host->window_contains_focus(form->handle)) {
        UiControl *control = form->controls;
        while (control && (!control->handle || !host->window_contains_focus(control->handle))) {
            control = control->next;
        }
        if (!control) form_focus_tab(form, 0);
    }
    vbv_object_clear(&self);
    return 0;
}

int32_t ui_form_close(VbaObject *self) {
    int32_t status = check(self, &vbv_native_vb_form_state);
    if (status) return status;
    UiForm *form = vbvrt_native_state(self);
    form->closed = 1;
    form->site_owner = NULL;
    destroy_handles(form);
    return 0;
}

int32_t ui_form_pump(void *error, VbaObject *self) {
    int32_t status = check(self, &vbv_native_vb_form_state);
    if (status) return status;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    vbv_object_retain(self);
    notify_shows();
    if (form->handle) ui_default_host()->pump();
    notify_shows();
    status = finish_resize(error, form, vbvrt_com_call_locale());
    vbv_object_clear(&self);
    return status;
}

static int32_t wait_for_ui_event(void *error, int *quit) {
    void *scope = NULL;
    int32_t status = ui_begin(&scope);
    if (status) return status;
    /* The events can hide or close the last form, so the caller looks again. */
    int32_t host = notify_shows() ? 0 : ui_default_host()->wait();
    status = ui_end(error, scope);
    if (status) return status;
    *quit = host == -1;
    return *quit ? 0 : host;
}

static int32_t form_run(void *error, VbaObject *self, int modal, UiForm *owner) {
    int32_t status = check(self, &vbv_native_vb_form_state);
    if (status) return status;
    vbv_object_retain(self);
    UiForm *form = vbvrt_native_state(self);
    const VbaUiHost *host = ui_default_host();
    void *modal_scope = NULL;
    int restore_owner = 0;
    if (modal && host->window_modal_begin) {
        status = realize(form);
        if (!status) {
            status = host->window_modal_begin(
                form->handle, owner ? owner->handle : NULL, &modal_scope
            );
        }
    } else if (owner && host->window_owner) {
        status = realize(form);
        if (!status) status = host->window_owner(form->handle, owner->handle);
        if (!status) restore_owner = 1;
    }
    if (!status) status = ui_form_show(self);
    if (!status) status = finish_resize(error, form, vbvrt_com_call_locale());
    int quit = 0;
    while (!status && !quit && form->visible && !form->closed) {
        status = wait_for_ui_event(error, &quit);
    }
    if (modal_scope) host->window_modal_end(modal_scope);
    if (restore_owner && form->handle) {
        UiForm *previous = form->show_owner;
        int32_t restore_error = host->window_owner(form->handle, previous ? previous->handle : NULL);
        if (!status) status = restore_error;
    }
    vbv_object_clear(&self);
    return status;
}

int32_t ui_form_run(void *error, VbaObject *self) {
    return form_run(error, self, 0, NULL);
}

int32_t ui_button_click(void *error, VbaObject *self) {
    int32_t status = check(self, &vbv_native_vb_commandbutton_state);
    if (status) return status;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form = control->form;
    if (!form || form->closed) return 91;
    if (!control->state.enabled || !control->state.visible) return 0;
    VbaObject *owner = form->self;
    vbv_object_retain(self);
    vbv_object_retain(owner);
    status = realize(form);
    if (!status) {
#ifdef _WIN32
        form->synchronous_events++;
#endif
        click_notify(control);
#ifdef _WIN32
        form->synchronous_events--;
#endif
        status = ui_take_error(error, form);
    }
    vbv_object_clear(&self);
    vbv_object_clear(&owner);
    return status;
}

void *ui_native_handle(VbaObject *self) {
    void *handle = NULL;
    UiControl *control;
    if (!check(self, &vbv_native_vb_form_state)) {
        handle = ((UiForm *)vbvrt_native_state(self))->handle;
    } else if (!ui_control_state(self, &control) && control->kind != UI_MENU) {
        handle = control->handle;
    }
    return handle ? ui_default_host()->native_handle(handle) : NULL;
}

static int32_t form_initialize(VbaObject *self) {
    UiForm *form = vbvrt_native_state(self);
    form->self = self;
    form->enabled = 1;
    form->back_color = (int32_t)UINT32_C(0x8000000f);
    form->bounds = (VbaUiRect){0, 0, 6000, 3600};
    form->drawing = ui_drawing_new();
    form->fore_color = (int32_t)UINT32_C(0x80000012);
    form->border = 2;
    form->appearance = 1;
    form->has_dc = -1;
    form->maxbutton = 1;
    form->minbutton = 1;
    form->show_in_taskbar = 1;
    form->moveable = 1;
    form->control_box = 1;
    form->clip_controls = 1;
    form->startup = 3;
    form->next = forms;
    form->previous = &forms;
    if (forms) forms->previous = &form->next;
    forms = form;
    return 0;
}

static void form_dispose(VbaObject *self) {
    UiForm *form = vbvrt_native_state(self);
    if (form->previous) {
        *form->previous = form->next;
        if (form->next) form->next->previous = form->previous;
    }
    form->closed = 1;
    form->site_owner = NULL;
    destroy_handles(form);
    vbv_variant_clear(&form->caption);
    vbv_object_clear(&form->icon);
    vbv_object_clear(&form->pointer.icon);
    vbv_object_clear(&form->picture);
    if (form->font_link) ui_default_host()->font_unwatch(form->font_link);
    form->font_link = NULL;
    vbv_object_clear(&form->font);
#ifdef _WIN32
    if (form->page) {
        vbvrt_ocx_page_surface(form->page, NULL, NULL);
        vbvrt_ocx_page_release(form->page);
    }
#endif
}

static int32_t control_initialize(VbaObject *self, UiControlKind kind) {
    UiControl *control = vbvrt_native_state(self);
    control->self = self;
    control->kind = kind;
    control->index = -1;
    control->tab_stop = kind == UI_BUTTON || (kind >= UI_TEXT && kind < UI_LINE);
    control->state = (ControlState){
        .bounds = {120, 120, 1440, 450}, .enabled = 1, .visible = 1
    };
    return 0;
}

/* Removes a control from its form and destroys its window. Controls inside it
   are removed first, because their windows cannot outlive their container. */
static void control_unload(UiControl *control) {
    timer_end(control);
    UiForm *form = control->form;
    if (!form) return;
    for (;;) {
        UiControl *child = form->controls;
        while (child && child->parent != control) child = child->next;
        if (!child) break;
        VbaObject *contained = child->self;
        vbv_object_retain(contained);
        control_unload(child);
        vbv_object_clear(&contained);
    }
    if (form->default_control == control) form->default_control = NULL;
    if (form->cancel_control == control) form->cancel_control = NULL;
    if (form->focused == control) form->focused = NULL;
    if (form->unvalidated == control) form->unvalidated = NULL;
    if (form->focus_reported == control) form->focus_reported = NULL;
    if (control->handle) destroy_control_handle(control);
    if (control->shape) ui_shapes_changed(control);
    if (control->previous) {
        *control->previous = control->next;
        if (control->next) control->next->previous = control->previous;
    }
    control->next = NULL;
    control->previous = NULL;
    control->site_control = NULL;
    control->site_extender = NULL;
    control->designer = NULL;
    VbaObject *parent = control->parent ? control->parent->self : NULL;
    control->parent = NULL;
    control->form = NULL;
    VbaObject *owner = form->self;
    vbv_object_clear(&parent);
    vbv_object_clear(&owner);
}

static void control_dispose(VbaObject *self) {
    UiControl *control = vbvrt_native_state(self);
    control_unload(control);
    ui_standard_dispose(control);
    free(control->shape);
    vbv_variant_clear(&control->state.caption);
    vbvrt_string_drop(control->name);
    detach_font(control);
    vbv_object_clear(&control->state.picture);
    vbv_object_clear(&control->pointer.icon);
    if (control->site_font_link) ui_default_host()->font_unwatch(control->site_font_link);
    vbv_object_clear(&control->site_font);
    vbv_object_clear(&control->site_palette);
    vbv_object_clear(&control->site_mask_picture);
    vbv_object_clear(&control->drag_icon);
    vbv_object_clear(&control->ole_site);
    vbvrt_string_drop(control->state.label.tooltip);
    vbvrt_string_drop(control->site_tooltip);
    vbvrt_string_drop(control->access_keys);
}

static int32_t control_attach(void *error, VbaObject *self, VbaObject *parent) {
    (void)error;
    UiControl *control, *container = NULL;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    UiForm *form;
    const VbaNativeState *parent_type = control->kind == UI_MENU ?
        &vbv_native_vb_menu_state : &vbv_native_vb_picturebox_state;
    if (
        !check(parent, parent_type) ||
        (control->kind != UI_MENU && !check(parent, &vbv_native_vb_frame_state))
    ) {
        container = vbvrt_native_state(parent);
        form = container->form;
        if (!form) return 91;
    } else {
        status = check(parent, &vbv_native_vb_form_state);
        if (status) return status;
        form = vbvrt_native_state(parent);
    }
    if (form->closed) return 91;
    if (control->form) return control->form == form && control->parent == container ? 0 : 5;
    if (container && container->kind == UI_MENU && container->state.checked) return 387;
    control->form = form;
    control->parent = container;
    control->layer = ++form->back_layer;
    if (container && !control->designer) {
        control->designer = container->designing ? container->site_control : container->designer;
        control->designer_gone = container->designer_gone;
    }
    vbv_object_retain(form->self);
    if (container) vbv_object_retain(container->self);
    UiControl **tail = &form->controls;
    while (*tail) tail = &(*tail)->next;
    control->previous = tail;
    *tail = control;
    if (form->handle) {
        status = realize_control(control);
        if (status) {
            *control->previous = NULL;
            control->previous = NULL;
            control->parent = NULL;
            control->form = NULL;
            VbaObject *owned_form = form->self;
            VbaObject *owned_parent = container ? container->self : NULL;
            vbv_object_clear(&owned_parent);
            vbv_object_clear(&owned_form);
            return status;
        }
    }
    return control->standard ? ui_standard_loaded(control) : 0;
}

static int32_t event_scope_initialize(VbaObject *self) {
    (void)self;
    event_scope_enter();
    return 0;
}

static void event_scope_dispose(VbaObject *self) {
    (void)self;
    event_scope_leave();
}

const VbaNativeState vbv_native_vb_vambaseventscope_state = {
    .size = 1, .align = 1,
    .initialize = event_scope_initialize, .dispose = event_scope_dispose,
};

const VbaNativeState vbv_native_vb_form_state = {
    .size = sizeof(UiForm), .align = _Alignof(UiForm),
    .initialize = form_initialize, .dispose = form_dispose,
};


static int32_t commandbutton_initialize(VbaObject *self) {
    int32_t error = control_initialize(self, UI_BUTTON);
    if (error) return error;
    UiControl *control = vbvrt_native_state(self);
    control->back_color = (int32_t)UINT32_C(0x8000000f);
    control->state.appearance = 1;
    return 0;
}

const VbaNativeState vbv_native_vb_commandbutton_state = {
    .size = sizeof(UiControl), .align = _Alignof(UiControl),
    .initialize = commandbutton_initialize, .dispose = control_dispose,
};

static int32_t label_initialize(VbaObject *self) {
    int32_t error = control_initialize(self, UI_LABEL);
    if (error) return error;
    UiControl *control = vbvrt_native_state(self);
    control->state.label = (VbaUiLabel){.backstyle = 1, .mnemonic = -1};
    control->back_color = (int32_t)UINT32_C(0x8000000f);
    control->fore_color = (int32_t)UINT32_C(0x80000012);
    return 0;
}

const VbaNativeState vbv_native_vb_label_state = {
    .size = sizeof(UiControl), .align = _Alignof(UiControl),
    .initialize = label_initialize, .dispose = control_dispose,
};

static int32_t image_initialize(VbaObject *self) {
    int32_t error = control_initialize(self, UI_IMAGE);
    if (error) return error;
    UiControl *control = vbvrt_native_state(self);
    control->state.appearance = 1;
    return 0;
}

const VbaNativeState vbv_native_vb_image_state = {
    .size = sizeof(UiControl), .align = _Alignof(UiControl),
    .initialize = image_initialize, .dispose = control_dispose,
};

static int32_t line_initialize(VbaObject *self) {
    int32_t error = control_initialize(self, UI_LINE);
    return error ? error : ui_shapes_initialize(vbvrt_native_state(self));
}

const VbaNativeState vbv_native_vb_line_state = {
    .size = sizeof(UiControl), .align = _Alignof(UiControl),
    .initialize = line_initialize, .dispose = control_dispose,
};

static int32_t shape_initialize(VbaObject *self) {
    int32_t error = control_initialize(self, UI_SHAPE);
    return error ? error : ui_shapes_initialize(vbvrt_native_state(self));
}

const VbaNativeState vbv_native_vb_shape_state = {
    .size = sizeof(UiControl), .align = _Alignof(UiControl),
    .initialize = shape_initialize, .dispose = control_dispose,
};

static int32_t timer_initialize(VbaObject *self) {
    return control_initialize(self, UI_TIMER);
}

const VbaNativeState vbv_native_vb_timer_state = {
    .size = sizeof(UiControl), .align = _Alignof(UiControl),
    .initialize = timer_initialize, .dispose = control_dispose,
};

static int32_t picturebox_initialize(VbaObject *self) {
    int32_t status = control_initialize(self, UI_PICTUREBOX);
    if (status) return status;
    UiControl *control = vbvrt_native_state(self);
    control->state.border = 1;
    control->state.appearance = 1;
    control->drawing = ui_drawing_new();
    control->back_color = (int32_t)UINT32_C(0x8000000f);
    control->fore_color = (int32_t)UINT32_C(0x80000012);
    control->back_style = 1;
    return 0;
}

const VbaNativeState vbv_native_vb_picturebox_state = {
    .size = sizeof(UiControl), .align = _Alignof(UiControl),
    .initialize = picturebox_initialize, .dispose = control_dispose,
};

static int32_t frame_initialize(VbaObject *self) {
    int32_t error = control_initialize(self, UI_FRAME);
    if (error) return error;
    UiControl *control = vbvrt_native_state(self);
    control->back_color = (int32_t)UINT32_C(0x8000000f);
    control->fore_color = (int32_t)UINT32_C(0x80000012);
    control->state.border = 1;
    control->state.appearance = 1;
    control->drawing = ui_drawing_new();
    return 0;
}

const VbaNativeState vbv_native_vb_frame_state = {
    .size = sizeof(UiControl), .align = _Alignof(UiControl),
    .initialize = frame_initialize, .dispose = control_dispose,
};

static int32_t standard_initialize(VbaObject *self, UiControlKind kind) {
    int32_t error = control_initialize(self, kind);
    if (error) return error;
    UiControl *control = vbvrt_native_state(self);
    int window = kind == UI_TEXT || kind == UI_COMBO || kind == UI_LIST || kind >= UI_DRIVES;
    control->back_color = (int32_t)(window ? UINT32_C(0x80000005) : UINT32_C(0x8000000f));
    control->fore_color = (int32_t)(window ? UINT32_C(0x80000008) : UINT32_C(0x80000012));
    return ui_standard_initialize(control);
}

#define STANDARD_STATE(name, kind) \
static int32_t name##_initialize(VbaObject *self) { \
    return standard_initialize(self, kind); \
} \
const VbaNativeState vbv_native_vb_##name##_state = { \
    .size = sizeof(UiControl), .align = _Alignof(UiControl), \
    .initialize = name##_initialize, .dispose = control_dispose, \
};
STANDARD_STATE(textbox, UI_TEXT)
STANDARD_STATE(checkbox, UI_CHECK)
STANDARD_STATE(optionbutton, UI_OPTION)
STANDARD_STATE(combobox, UI_COMBO)
STANDARD_STATE(listbox, UI_LIST)
STANDARD_STATE(hscrollbar, UI_HSCROLL)
STANDARD_STATE(vscrollbar, UI_VSCROLL)
STANDARD_STATE(drivelistbox, UI_DRIVES)
STANDARD_STATE(dirlistbox, UI_DIRECTORIES)
STANDARD_STATE(filelistbox, UI_FILES)
STANDARD_STATE(data, UI_DATA)
STANDARD_STATE(ole, UI_OLE)
#undef STANDARD_STATE

static int32_t control_hwnd(intptr_t *out, VbaObject *self) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (strcmp(ui_backend(), "win32")) return 453;
    if (!control->form) return 91;
    status = realize(control->form);
    if (status) return status;
    *out = (intptr_t)ui_native_handle(self);
    return 0;
}

static int32_t control_causesvalidation_get(int16_t *out, VbaObject *self) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->skips_validation ? 0 : -1;
    return 0;
}

static int32_t control_causesvalidation_let(VbaObject *self, int16_t value) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    control->skips_validation = !value;
    return 0;
}

#define CONTROL_IDENTITY(kind) \
int32_t vbv_native_vb_##kind##_name_get( \
    void *error, VbaString *out, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiControl *control; \
    int32_t status = ui_control_state(self, &control); \
    if (status) return status; \
    return vbvrt_string_copy_construct(out, &control->name); \
} \
int32_t vbv_native_vb_##kind##_index_get( \
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiControl *control; \
    int32_t status = ui_control_state(self, &control); \
    if (status) return status; \
    if (control->index < 0) return not_an_array(); \
    *out = control->index; \
    return 0; \
} \
int32_t vbv_native_vb_##kind##_vambasidentify_method( \
    void *error, VbaObject *self, const VbaString *name, int16_t index, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiControl *control = vbvrt_native_state(self); \
    VbaString copy = {0}; \
    int32_t status = vbvrt_string_copy_construct(&copy, name); \
    if (status) return status; \
    vbvrt_string_drop(control->name); \
    control->name = copy; \
    control->index = index; \
    return 0; \
}
CONTROL_IDENTITY(commandbutton)
CONTROL_IDENTITY(label)
CONTROL_IDENTITY(menu)
CONTROL_IDENTITY(timer)
CONTROL_IDENTITY(frame)
CONTROL_IDENTITY(image)
CONTROL_IDENTITY(picturebox)
CONTROL_IDENTITY(textbox)
CONTROL_IDENTITY(checkbox)
CONTROL_IDENTITY(optionbutton)
CONTROL_IDENTITY(combobox)
CONTROL_IDENTITY(listbox)
CONTROL_IDENTITY(hscrollbar)
CONTROL_IDENTITY(vscrollbar)
CONTROL_IDENTITY(drivelistbox)
CONTROL_IDENTITY(dirlistbox)
CONTROL_IDENTITY(filelistbox)
CONTROL_IDENTITY(data)
CONTROL_IDENTITY(ole)
CONTROL_IDENTITY(line)
CONTROL_IDENTITY(shape)
#undef CONTROL_IDENTITY

static int32_t menu_initialize(VbaObject *self) {
    return control_initialize(self, UI_MENU);
}

const VbaNativeState vbv_native_vb_menu_state = {
    .size = sizeof(UiControl), .align = _Alignof(UiControl),
    .initialize = menu_initialize, .dispose = control_dispose,
};

static int32_t control_caption_get(
    void *error,
    VbaString *out,
    VbaObject *self
) {
    (void)error;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    VbaString value = {.data = control->state.caption.value.pointer};
    return vbvrt_string_copy_construct(out, &value);
}

static int32_t control_caption_let(
    void *error,
    VbaObject *self,
    const VbaString *value
) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    ControlState state = control->state;
    if (control->kind == UI_MENU && state.checked && menu_separator(value)) return 395;
    state.caption = (VbaVariant){0};
    status = vbv_variant_copy_from_string(&state.caption, value);
    if (status) return status;
    status = validate_caption(&state.caption);
    if (!status) status = update_control(control, &state);
    if (status) {
        vbv_variant_clear(&state.caption);
        return status;
    }
    uint32_t length = caption_length(&state.caption);
    int changed = control->kind == UI_LABEL && (
        length != caption_length(&control->state.caption) ||
        (length && memcmp(state.caption.value.pointer, control->state.caption.value.pointer, length * 2) != 0)
    );
    vbv_variant_clear(&control->state.caption);
    control->state = state;
    return changed ? ui_raise_now(error, control, EVENT_CHANGE, NULL) : 0;
}

static int32_t control_enabled_get(
    void *error,
    int16_t *out,
    VbaObject *self
) {
    (void)error;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (control->kind == UI_MENU || control->kind == UI_TIMER) {
        *out = control->state.enabled ? -1 : 0;
        return 0;
    }
    *out = 0;
    if (!form_enabled(control->form)) return 0;
    for (UiControl *current = control; current; current = current->parent) {
        if (!current->state.enabled) return 0;
    }
    *out = -1;
    return 0;
}

static int32_t control_enabled_let(
    void *error,
    VbaObject *self,
    int16_t value
) {
    (void)error;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (!value && focus_inside(control)) validate_focused(control->form);
    ControlState state = control->state;
    state.enabled = value != 0;
    status = update_control(control, &state);
    if (status) return status;
    control->state = state;
    if (!value && focus_inside(control)) leave_unavailable(control->form);
    return 0;
}

static int form_on_screen(const UiForm *form) {
#ifdef _WIN32
    if (form && form->page) return 1; /* The host shows the page. */
#endif
    if (!form || form->unloading) return 0;
    /* The rule is VB6's, for designer forms. */
    return !form->site_owner || form->visible;
}

static int32_t control_visible_get(
    void *error,
    int16_t *out,
    VbaObject *self
) {
    (void)error;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    /* A control with a window is visible if its container and form are. One
       without a window has only its own property, as do all of them while the
       form creates its controls. */
    if (
        control->kind == UI_LABEL || control->kind == UI_IMAGE || control->kind == UI_MENU || control->shape ||
        (control->form && control->form->building_layout)
    ) {
        *out = control->state.visible && !control->invisible_at_runtime ? -1 : 0;
        return 0;
    }
    *out = 0;
    if (!control->state.visible || control->invisible_at_runtime) return 0;
    if (!form_on_screen(control->form)) return 0;
    for (UiControl *parent = control->parent; parent; parent = parent->parent) {
        if (parent->kind != UI_PICTUREBOX && parent->kind != UI_FRAME) break;
        if (!parent->state.visible || parent->invisible_at_runtime) return 0;
    }
    *out = -1;
    return 0;
}

static int32_t control_visible_let(
    void *error,
    VbaObject *self,
    int16_t value
) {
    (void)error;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (!value && focus_inside(control)) validate_focused(control->form);
    ControlState state = control->state;
    if (value && !state.visible && ui_standard_fixed_height(control)) {
        state.bounds.height = ui_standard_minimum(control, 1) * 15; /* As VB6 reports it from now on. */
    }
    state.visible = value != 0;
    status = update_control(control, &state);
    if (status) return status;
    control->state = state;
    if (!value && focus_inside(control)) leave_unavailable(control->form);
    return 0;
}

/* Whether the UserControl on this control's container declares the control. */
static int is_constituent(const UiControl *control) {
    return control->designer && control->parent && control->parent->site_control == control->designer;
}

static UiScale control_container_scale(const UiControl *control) {
    if (control->parent) {
        /* A UserControl's drawing scale sets the units of its own controls, but
           not of those that a form places in it. */
        if (control->parent->site_control && !is_constituent(control)) return ui_scale_new(1);
        /* Only picture boxes have a scale of their own. */
        if (control->parent->kind != UI_PICTUREBOX) return ui_scale_new(1);
        return control->parent->drawing.scale;
    }
    const UiForm *form = control->form;
    if (!form) return ui_scale_new(1);
#ifdef _WIN32
    if (form->page) return ui_scale_new((int16_t)vbvrt_ocx_page_scale_mode(form->page));
#endif
    return form->drawing.scale;
}

/* Bounds are whole twips. A program uses the units of the container. */
float ui_container_value(const UiControl *control, double twips, int field) {
    UiScale scale = control_container_scale(control);
    if (field >= 2) return (float)(twips / fabs(scale.units[field % 2]));
    return ui_scale_position(&scale, twips, field);
}

float ui_container_twips(const UiControl *control, float value, int field) {
    UiScale scale = control_container_scale(control);
    if (field >= 2) return (float)(value * fabs(scale.units[field % 2]));
    return (float)ui_scale_twips(&scale, value, field);
}

static int32_t *bound_field(VbaUiRect *bounds, int16_t field) {
    int32_t *fields[] = {&bounds->left, &bounds->top, &bounds->width, &bounds->height};
    return fields[field];
}

/* The smallest size of a control, in pixels. */
static int minimum_extent(const UiControl *control, int vertical) {
    if (control->site_control) return 2;
    if (control->kind == UI_BUTTON) {
        const VbaUiStandardHost *host = control->handle ? ui_default_host()->standard : NULL;
        int line = host ? host->text_height(control->handle) : 0;
        return !vertical ? 5 : line ? line : 14;
    }
    if (control->standard) return ui_standard_minimum(control, vertical);
    return 1;
}

/* VB6 keeps bounds within the range of a 16-bit pixel coordinate. */
static int32_t place_bound(int32_t *out, int16_t field, float twips) {
    if (field >= 2 && !(twips >= 0)) return 380;
    if (!(twips >= -245760)) twips = -245760;
    if (twips > 245745) twips = 245745;
    *out = (int32_t)vbvrt_round_to_even(twips);
    return 0;
}

static void enforce_minimum(const UiControl *control, VbaUiRect *bounds) {
    int width = minimum_extent(control, 0);
    int height = minimum_extent(control, 1);
    if (ui_pixels(bounds->width) < width) bounds->width = width * 15;
    if (ui_pixels(bounds->height) < height) bounds->height = height * 15;
}

static int32_t control_bound_get(float *out, VbaObject *self, int16_t field) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (field >= 2 && control->state.label.autosize && control->form && !control->form->closed) {
        status = realize(control->form);
        if (status) return status;
    }
    ControlState state = control->state;
    if (control->standard) ui_standard_fit(control, &state);
    *out = ui_container_value(control, *bound_field(&state.bounds, field), field);
    return 0;
}

/* Whether the inside of a picture box or data control has a new size. */
static int32_t report_size(void *error, UiControl *control, const ControlState *before) {
    if ((control->kind != UI_PICTUREBOX && control->kind != UI_DATA) || control->site_control) return 0;
    const ControlState *now = &control->state;
    int same = ui_pixels(before->bounds.width) == ui_pixels(now->bounds.width) &&
        ui_pixels(before->bounds.height) == ui_pixels(now->bounds.height) &&
        before->border == now->border && (!now->border || before->appearance == now->appearance);
    return same ? 0 : ui_raise_now(error, control, EVENT_RESIZE, NULL);
}

/* Gives a picture box a state with the size that AutoSize asks for, and reports it.
   With renew, an image kept from AutoRedraw gets the new size, too. */
static int32_t refit_picturebox(void *error, UiControl *control, const ControlState *wanted, int renew) {
    ControlState state = *wanted;
    int32_t status = fit_picturebox(&state);
    if (!status) status = update_control(control, &state);
    if (status) return status;
    ControlState before = control->state;
    control->state = state;
    const VbaUiHost *host = ui_default_host();
    int resized = state.bounds.width != before.bounds.width || state.bounds.height != before.bounds.height;
    if (resized && control->handle && host->picturebox_repaint) {
        status = host->picturebox_repaint(control->handle, renew);
        if (status) return status;
    }
    return report_size(error, control, &before);
}

/* A designer file has twips and can have sizes that the control never shows. */
static int32_t control_place(
    void *error, VbaObject *self, const float *values, int first, int end, int loading
) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    ControlState state = control->state;
    for (int field = first; field < end; field++) {
        float twips = loading ? *values : ui_container_twips(control, *values, field);
        values++;
        status = place_bound(bound_field(&state.bounds, field), field, twips);
        if (status) return status;
    }
    if (!loading) {
        state.placed = 1;
        enforce_minimum(control, &state.bounds);
        if (control->standard) ui_standard_fit(control, &state);
    }
    status = update_control(control, &state);
    if (status) return status;
    ControlState before = control->state;
    control->state = state;
    return loading ? 0 : report_size(error, control, &before);
}

static int32_t control_bound_let(void *error, VbaObject *self, int16_t field, float value) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (field == 3 && ui_standard_fixed_height(control)) return 383;
    return control_place(error, self, &value, field, field + 1, 0);
}

static int32_t control_load_bound(VbaObject *self, int16_t field, float twips) {
    return control_place(NULL, self, &twips, field, field + 1, 1);
}

/* Move reports a negative size differently from the properties. */
static int move_invalid(const float *values, int16_t count) {
    return count < 1 || count > 4 || (count >= 3 && !(values[2] >= 0)) || (count == 4 && !(values[3] >= 0));
}

static int32_t control_move(void *error, VbaObject *self, const float *values, int16_t count) {
    if (move_invalid(values, count)) return 5;
    return control_place(error, self, values, 0, count, 0);
}

static int32_t control_tabindex_get(int16_t *out, VbaObject *self) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->tab_index;
    return 0;
}

static int has_tab_index(const UiControl *control) {
    return control->kind != UI_MENU && control->kind != UI_IMAGE && control->kind != UI_TIMER &&
        control->kind != UI_DATA && !control->shape;
}

/* Gives the controls of a designer file the indices 0, 1, 2 ... without
   changing their order, except that moved takes the place value. */
static int32_t renumber_tabs(UiControl *moved, int16_t value) {
    size_t count = 0;
    for (UiControl *control = moved->form->controls; control; control = control->next) count++;
    int32_t *ranks = malloc(count * sizeof(*ranks));
    if (!ranks) return 7;
    int32_t others = 0;
    size_t slot = 0;
    for (UiControl *control = moved->form->controls; control; control = control->next, slot++) {
        ranks[slot] = -1;
        if (control == moved || control->designer != moved->designer || !has_tab_index(control)) continue;
        others++;
        ranks[slot] = 0;
        int seen = 0;
        for (UiControl *other = moved->form->controls; other; other = other->next) {
            if (other == control) seen = 1;
            if (other == control || other == moved) continue;
            if (other->designer != moved->designer || !has_tab_index(other)) continue;
            int before = other->tab_index < control->tab_index ||
                (other->tab_index == control->tab_index && !seen);
            ranks[slot] += before;
        }
    }
    int32_t place = value < others ? value : others;
    slot = 0;
    for (UiControl *control = moved->form->controls; control; control = control->next, slot++) {
        if (ranks[slot] >= 0) control->tab_index = (int16_t)(ranks[slot] + (ranks[slot] >= place));
    }
    moved->tab_index = (int16_t)place;
    free(ranks);
    return 0;
}

static int32_t control_tabindex_let(VbaObject *self, int16_t value) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (value < 0) return 380;
    if (!control->form || control->form->building_layout) {
        control->tab_index = value;
        return 0;
    }
    return renumber_tabs(control, value);
}

static int32_t control_tooltip_get(VbaString *out, VbaObject *self) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    return vbvrt_string_copy_construct(
        out, control->kind == UI_LABEL ? &control->state.label.tooltip : &control->site_tooltip
    );
}

static int32_t show_tooltip(UiControl *control, const VbaString *text) {
    const VbaUiHost *host = ui_default_host();
    if (!control->handle) return 0;
    if ((control->kind == UI_BUTTON || control->standard) && host->button_tooltip) return host->button_tooltip(control->handle, text);
    return host->window_tooltip ? host->window_tooltip(control->handle, text) : 0;
}

static int32_t control_tooltip_let(VbaObject *self, const VbaString *value) {
    for (uint32_t i = 0; i < vbvrt_bstr_len(value->data); i++) {
        if (!value->data[i]) return 5;
    }
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    VbaString text = {0};
    status = vbvrt_string_copy_construct(&text, value);
    if (status) return status;
    /* A label draws its tooltip together with its text. */
    VbaString *slot = &control->site_tooltip;
    if (control->kind == UI_LABEL) {
        slot = &control->state.label.tooltip;
        ControlState state = control->state;
        state.label.tooltip = text;
        status = update_control(control, &state);
    } else {
        status = show_tooltip(control, &text);
    }
    if (status) {
        vbvrt_string_drop(text);
        return status;
    }
    vbvrt_string_drop(*slot);
    *slot = text;
    return 0;
}

int32_t vbv_native_vb_commandbutton_value_get(
    void *error,
    int16_t *out,
    VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = 0;
    return 0;
}

int32_t vbv_native_vb_commandbutton_value_let(
    void *error,
    VbaObject *self,
    int16_t value, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (!control->form || control->form->closed) return 91;
    return value ? ui_button_click(error, self) : 0;
}

int32_t vbv_native_vb_commandbutton_appearance_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *button;
    int32_t status = ui_control_state(self, &button);
    if (status) return status;
    *out = button->state.appearance;
    return 0;
}

int32_t vbv_native_vb_commandbutton_appearance_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *button;
    int32_t status = ui_control_state(self, &button);
    if (status) return status;
    if (value != 0 && value != 1) return 380;
    const VbaUiHost *host = ui_default_host();
    if (button->handle && host->button_appearance) {
        host->button_appearance(button->handle, value == 0);
    }
    button->state.appearance = value;
    return 0;
}

int32_t vbv_native_vb_commandbutton_style_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *button;
    int32_t status = ui_control_state(self, &button);
    if (status) return status;
    *out = button->button_style;
    return 0;
}

int32_t vbv_native_vb_commandbutton_style_let(
    void *error, VbaObject *self, int16_t style, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *button;
    int32_t status = ui_control_state(self, &button);
    if (status) return status;
    if (style != 0 && style != 1) return 380;
    const VbaUiHost *host = ui_default_host();
    if (host->button_style) {
        status = host->button_style(button->handle, style, button->back_color);
        if (status) return status;
    } else if (style) {
        return 453;
    }
    button->button_style = style;
    return 0;
}

int32_t vbv_native_vb_commandbutton_backcolor_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *button;
    int32_t status = ui_control_state(self, &button);
    if (status) return status;
    *out = button->back_color;
    return 0;
}

int32_t vbv_native_vb_commandbutton_backcolor_let(
    void *error, VbaObject *self, int32_t color, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *button;
    int32_t status = ui_control_state(self, &button);
    if (status) return status;
    const VbaUiHost *host = ui_default_host();
    if (!host->button_style) return 453;
    status = host->button_style(button->handle, button->button_style, color);
    if (status) return status;
    button->back_color = color;
    return 0;
}

int32_t vbv_native_vb_menu_caption_get(
    void *error, VbaString *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    return control_caption_get(error, out, self);
}

int32_t vbv_native_vb_menu_caption_let(
    void *error,
    VbaObject *self,
    const VbaString *value, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    return control_caption_let(error, self, value);
}

int32_t vbv_native_vb_menu_enabled_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    return control_enabled_get(error, out, self);
}

int32_t vbv_native_vb_menu_enabled_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    return control_enabled_let(error, self, value);
}

int32_t vbv_native_vb_menu_checked_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *menu;
    int32_t status = ui_control_state(self, &menu);
    if (status) return status;
    *out = menu->state.checked ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_menu_checked_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *menu;
    int32_t status = ui_control_state(self, &menu);
    if (status) return status;
    if (value) {
        VbaString caption = {.data = menu->state.caption.value.pointer};
        if (!menu->parent || menu_separator(&caption)) return 387;
        for (UiControl *item = menu->form->controls; item; item = item->next) {
            if (item->parent == menu) return 387;
        }
    }
    ControlState state = menu->state;
    state.checked = value != 0;
    status = update_control(menu, &state);
    if (status) return status;
    menu->state = state;
    return 0;
}

int32_t vbv_native_vb_menu_visible_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    return control_visible_get(error, out, self);
}

int32_t vbv_native_vb_menu_visible_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    return control_visible_let(error, self, value);
}

static void control_insert(UiControl **slot, UiControl *control) {
    control->next = *slot;
    control->previous = slot;
    if (control->next) control->next->previous = &control->next;
    *slot = control;
}

/* Places a new menu next to the element that precedes or follows its index. */
static int32_t menu_place(UiControl *menu, UiControl *neighbor, int before) {
    *menu->previous = menu->next;
    if (menu->next) menu->next->previous = menu->previous;
    control_insert(before ? neighbor->previous : &neighbor->next, menu);
    const VbaUiHost *host = ui_default_host();
    if (!menu->handle || !neighbor->handle || !host->menu_place) return 0;
    return host->menu_place(menu->handle, neighbor->handle, before);
}

static int32_t element_missing(VbaObject *self, VbaObject *sibling, int16_t index) {
    UiControl *from;
    int32_t status = ui_control_state(sibling, &from);
    if (status) return status;
    UiControl *control = vbvrt_native_state(self);
    if (control->form || control->name.data) return 5;
    status = vbvrt_string_copy_construct(&control->name, &from->name);
    if (status) return status;
    control->index = index;
    control->missing = 1;
    return 0;
}

static void timer_tick(void *context) {
    VbaObject *self = context;
    int32_t frame[4] = {0};
    vbv_object_retain(self);
    int32_t status = vbv_raise_event(frame, self, VBN_VB_TIMER_TIMER, NULL, vbvrt_com_call_locale());
    vbv_object_clear(&self);
    if (status) event_unhandled_error(status);
}

static int32_t timer_configure(UiControl *control, int32_t interval, int enabled) {
    const VbaUiHost *host = ui_default_host();
    void *handle = NULL;
    if (enabled && interval && !(control->form && control->form->closed)) {
        if (!host->timer_start) return 453;
        int32_t status = host->timer_start(&handle, (uint32_t)interval, timer_tick, control->self);
        if (status) return status;
    }
    timer_stop(control);
    control->timer = handle;
    control->interval = interval;
    control->state.enabled = enabled;
    return 0;
}

/* Turns the reference to a missing element into a control that has the current
   properties and the container of source. */
static int32_t element_load(void *error, VbaObject *self, VbaObject *source) {
    UiControl *from;
    int32_t status = ui_control_state(source, &from);
    if (status) return status;
    UiControl *control = vbvrt_native_state(self);
    if (!control->missing || control->kind != from->kind) return 5;
    if (!from->form || from->form->closed) return 91;

    ControlState state = from->state;
    VbaString tooltip = {0};
    state.caption = (VbaVariant){0};
    state.label.tooltip = (VbaString){0};
    state.picture = control->state.picture;
    if (control->kind != UI_MENU) state.visible = 0;
    VbaString caption = {.data = from->state.caption.value.pointer};
    status = vbv_variant_copy_from_string(&state.caption, &caption);
    if (!status) status = vbvrt_string_copy_construct(&state.label.tooltip, &from->state.label.tooltip);
    if (!status) status = vbvrt_string_copy_construct(&tooltip, &from->site_tooltip);
    if (!status && control->standard) status = ui_standard_copy(control, from);
    if (status) {
        vbv_variant_clear(&state.caption);
        vbvrt_string_drop(state.label.tooltip);
        return status;
    }
    vbv_variant_clear(&control->state.caption);
    vbvrt_string_drop(control->state.label.tooltip);
    vbvrt_string_drop(control->site_tooltip);
    control->state = state;
    control->site_tooltip = tooltip;
    control->pointer.value = from->pointer.value;
    control->pointer.foreign = from->pointer.foreign;
    control->tab_stop = from->tab_stop;
    control->back_color = from->back_color;
    control->fore_color = from->fore_color;
    control->colored = from->colored;
    control->site_help_context = from->site_help_context;
    control->back_style = from->back_style;
    control->button_style = from->button_style;
    control->drawing = from->drawing;
    control->drawing.at[0] = control->drawing.at[1] = 0;
    if (control->shape) *control->shape = *from->shape;
    picture_store(&control->state.picture, from->state.picture);
    picture_store(&control->pointer.icon, from->pointer.icon);
    control->missing = 0;
    control->designer = from->designer;
    status = fit_picturebox(&control->state);
    if (!status) status = control_attach(error, self, from->parent ? from->parent->self : from->form->self);
    if (!status && control->kind == UI_TIMER) status = timer_configure(control, from->interval, from->state.enabled);
    if (status) control->missing = 1;
    return status;
}

static int32_t element_unload(VbaObject *self) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    control_unload(control);
    detach_font(control);
    picture_store(&control->state.picture, NULL);
    vbv_object_clear(&control->pointer.icon);
    control->pointer.foreign = 0;
    control->missing = 1;
    return 0;
}

#define CONTROL_ELEMENT(kind) \
int32_t vbv_native_vb_##kind##_vambasusemissing_method( \
    void *error, VbaObject *self, VbaObject *sibling, int16_t index, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return element_missing(self, sibling, index); \
} \
int32_t vbv_native_vb_##kind##_vambasindex_get( \
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiControl *control = vbvrt_native_state(self); \
    *out = control->index; \
    return 0; \
} \
int32_t vbv_native_vb_##kind##_vambasclone_method( \
    void *error, VbaObject *self, VbaObject *source, const VbaLocale *locale \
) { \
    (void)locale; \
    return element_load(error, self, source); \
} \
int32_t vbv_native_vb_##kind##_vambasremove_method( \
    void *error, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return element_unload(self); \
}
CONTROL_ELEMENT(commandbutton)
CONTROL_ELEMENT(label)
CONTROL_ELEMENT(menu)
CONTROL_ELEMENT(image)
CONTROL_ELEMENT(picturebox)
CONTROL_ELEMENT(timer)
CONTROL_ELEMENT(frame)
CONTROL_ELEMENT(textbox)
CONTROL_ELEMENT(checkbox)
CONTROL_ELEMENT(optionbutton)
CONTROL_ELEMENT(combobox)
CONTROL_ELEMENT(listbox)
CONTROL_ELEMENT(hscrollbar)
CONTROL_ELEMENT(vscrollbar)
CONTROL_ELEMENT(drivelistbox)
CONTROL_ELEMENT(dirlistbox)
CONTROL_ELEMENT(filelistbox)
CONTROL_ELEMENT(data)
CONTROL_ELEMENT(ole)
CONTROL_ELEMENT(line)
CONTROL_ELEMENT(shape)
#undef CONTROL_ELEMENT

int32_t vbv_native_vb_timer_enabled_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)locale;
    return control_enabled_get(error, out, self);
}

int32_t vbv_native_vb_timer_enabled_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    return timer_configure(control, control->interval, value != 0);
}

int32_t vbv_native_vb_timer_interval_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->interval;
    return 0;
}

int32_t vbv_native_vb_timer_interval_let(
    void *error, VbaObject *self, int32_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (value < 0 || value > 65535) return 380;
    return timer_configure(control, value, control->state.enabled);
}

int32_t vbv_native_vb_timer_vambascheck_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    return ui_control_state(self, &control);
}

/* For members whose values the VB class keeps itself. */
#define CONTROL_CHECK(kind) \
int32_t vbv_native_vb_##kind##_vambascheck_method( \
    void *error, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiControl *control; \
    return ui_control_state(self, &control); \
}
CONTROL_CHECK(commandbutton)
CONTROL_CHECK(label)
CONTROL_CHECK(image)
CONTROL_CHECK(line)
CONTROL_CHECK(shape)
CONTROL_CHECK(picturebox)
CONTROL_CHECK(frame)
CONTROL_CHECK(textbox)
CONTROL_CHECK(checkbox)
CONTROL_CHECK(optionbutton)
CONTROL_CHECK(combobox)
CONTROL_CHECK(listbox)
CONTROL_CHECK(hscrollbar)
CONTROL_CHECK(vscrollbar)
CONTROL_CHECK(drivelistbox)
CONTROL_CHECK(dirlistbox)
CONTROL_CHECK(filelistbox)
CONTROL_CHECK(data)
CONTROL_CHECK(ole)
#undef CONTROL_CHECK

static int32_t holds_controls(int16_t *out, VbaObject *self) {
    UiControl *container;
    int32_t status = ui_control_state(self, &container);
    if (status) return status;
    UiControl *child = container->form ? container->form->controls : NULL;
    while (child && (child->parent != container || is_constituent(child))) child = child->next;
    *out = child ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasholdscontrols_method(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return holds_controls(out, self);
}

int32_t vbv_native_vb_frame_vambasholdscontrols_method(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return holds_controls(out, self);
}

int32_t vbv_native_vb_picturebox_vambasdesigning_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *surface = vbvrt_native_state(self);
    surface->designing = value != 0;
    return 0;
}

/* The UserControl on this surface is about to be destroyed. */
int32_t vbv_native_vb_picturebox_vambasforgetdesigner_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *surface = vbvrt_native_state(self);
    if (!surface->form || !surface->site_control) return 0;
    for (UiControl *control = surface->form->controls; control; control = control->next) {
        if (control->designer != surface->site_control) continue;
        control->designer = NULL;
        control->designer_gone = 1;
    }
    return 0;
}

int32_t vbv_native_vb_menu_vambasplace_method(
    void *error, VbaObject *self, VbaObject *neighbor, int16_t before, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *menu, *peer;
    int32_t status = ui_control_state(self, &menu);
    if (status) return status;
    status = ui_control_state(neighbor, &peer);
    if (status) return status;
    if (menu == peer || !menu->form || menu->form != peer->form || menu->parent != peer->parent) return 5;
    return menu_place(menu, peer, before);
}

int32_t vbv_native_vb_picturebox_vambasattachbeside_method(
    void *error, VbaObject *self, VbaObject *source, const VbaLocale *locale
) {
    (void)locale;
    UiControl *from;
    int32_t status = ui_control_state(source, &from);
    if (status) return status;
    if (!from->form) return 91;
    UiControl *control = vbvrt_native_state(self);
    control->state.bounds = from->state.bounds;
    control->state.align = from->state.align;
    control->state.enabled = from->state.enabled;
    control->state.visible = 0;
    control->state.site_extent_known = from->state.site_extent_known;
    control->designer = from->designer;
    return control_attach(error, self, from->parent ? from->parent->self : from->form->self);
}

int32_t vbv_native_vb_picturebox_vambasremovesurface_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    UiForm *form = control->form;
    if (!form) return 0;
    int aligned = participates_in_layout(control, &control->state);
    VbaObject *owner = form->self;
    vbv_object_retain(owner);
    control_unload(control);
    if (aligned && !form->closed) {
        status = layout_current(form, NULL, NULL);
        if (!status) status = finish_resize(error, form, locale);
    }
    vbv_object_clear(&owner);
    return status;
}

/* A host callback can release the last application reference to any Form.
   Pin the original set across the native loop so event failures survive. */
typedef struct {
    size_t count;
    VbaObject *objects[];
} UiEventScope;

int32_t ui_begin(void **out) {
    size_t count = 0;
    for (UiForm *form = forms; form; form = form->next) count++;
    if (!count) {
        *out = NULL;
        return 0;
    }
    if (count > (SIZE_MAX - sizeof(UiEventScope)) / sizeof(VbaObject *)) return 7;
    UiEventScope *scope = malloc(sizeof(*scope) + count * sizeof(VbaObject *));
    if (!scope) return 7;
    scope->count = count;
    size_t at = 0;
    for (UiForm *form = forms; form; form = form->next) {
        scope->objects[at++] = form->self;
        vbv_object_retain(form->self);
    }
    *out = scope;
    return 0;
}

int32_t ui_end(void *error, void *capture) {
    UiEventScope *scope = capture;
    if (scope) {
        for (size_t i = 0; i < scope->count; i++) {
            notify_resizes(vbvrt_native_state(scope->objects[i]), vbvrt_com_call_locale());
        }
    }
    int32_t status = 0;
    for (UiForm *form = forms; form; form = form->next) {
        int32_t next = ui_take_error(status ? NULL : error, form);
        if (!status) status = next;
    }
    if (scope) {
        for (size_t i = 0; i < scope->count; i++) vbv_object_clear(&scope->objects[i]);
        free(scope);
    }
    return status;
}

int32_t ui_doevents(void *error) {
    void *scope = NULL;
    int32_t status = ui_begin(&scope);
    if (status) return status;
    const VbaUiHost *host = ui_default_host();
    notify_shows();
    if (host->pump) host->pump();
    notify_shows();
    return ui_end(error, scope);
}

int32_t vbv_forms_wait(void *error) {
    int32_t pending = ui_end(error, NULL);
    if (pending) return pending;
    for (;;) {
        UiForm *visible = forms;
        while (visible && !visible->visible) visible = visible->next;
        if (!visible) return 0;
        int quit = 0;
        int32_t status = wait_for_ui_event(error, &quit);
        if (status || quit) return status;
    }
}

static int32_t geometry(UiForm *form, VbaUiRect *outer, VbaUiRect *client, int force) {
    if (force) {
        int32_t status = realize(form);
        if (status) return status;
    }
    if (form->handle) return ui_default_host()->window_geometry(form->handle, outer, client);
    *outer = *client = (VbaUiRect){
        ui_pixels(form->bounds.left), ui_pixels(form->bounds.top),
        ui_pixels(form->bounds.width), ui_pixels(form->bounds.height)
    };
    return 0;
}

enum { MOVED_LEFT = 1, MOVED_TOP = 2, MOVED_WIDTH = 4, MOVED_HEIGHT = 8 };

static int32_t moved_twips(UiForm *form, int32_t pixels, int32_t twips, unsigned field) {
    if ((form->moved_fields & field) && ui_pixels(twips) == pixels) return twips;
    form->moved_fields &= ~field;
    return pixels * 15;
}

#define FORM_BOUND(name, field, dimension, position, moved) \
int32_t vbv_native_vb_form_##name##_get(void *error, int32_t *out, VbaObject *self, const VbaLocale *conversion_locale) { \
    (void)conversion_locale; \
    (void)error; \
    UiForm *form = vbvrt_native_state(self); \
    VbaUiRect outer, client; \
    int32_t status = geometry(form, &outer, &client, 0); \
    if (status) return status; \
    *out = position ? moved_twips(form, client.field, form->moved_twips.field, moved) : client.field * 15; \
    return 0; \
} \
int32_t vbv_native_vb_form_##name##_let(void *error, VbaObject *self, int32_t value, const VbaLocale *conversion_locale) { \
    UiForm *form = vbvrt_native_state(self); \
    VbaUiRect bounds = form->bounds; \
    if (value < -15000000 || value > 15000000 || (dimension && value < 0)) return 380; \
    if (form->handle && form->layout_sized && strcmp(ui_backend(), "win32")) { \
        bounds.width = form->layout_width; \
        bounds.height = form->layout_height; \
    } else if (form->handle) { \
        VbaUiRect outer, client; \
        int32_t status = geometry(form, &outer, &client, 0); \
        if (status) return status; \
        bounds.width = client.width * 15; \
        bounds.height = client.height * 15; \
    } \
    bounds.field = value; \
    int positioned = form->positioned || position; \
    int32_t status = update_form(form, bounds, positioned); \
    if (status) return status; \
    form->bounds = bounds; \
    form->positioned = positioned; \
    form->moved_fields &= ~moved; \
    return layout_client_size(error, form, bounds, conversion_locale); \
}
FORM_BOUND(left, left, 0, 1, MOVED_LEFT)
FORM_BOUND(top, top, 0, 1, MOVED_TOP)
FORM_BOUND(clientwidth, width, 1, 0, MOVED_WIDTH)
FORM_BOUND(clientheight, height, 1, 0, MOVED_HEIGHT)
#undef FORM_BOUND

#define OUTER_BOUND(name, field, moved) \
int32_t vbv_native_vb_form_##name##_get(void *error, int32_t *out, VbaObject *self, const VbaLocale *conversion_locale) { \
    (void)conversion_locale; \
    (void)error; \
    UiForm *form = vbvrt_native_state(self); \
    VbaUiRect outer, client; \
    int32_t status = geometry(form, &outer, &client, 1); \
    if (status) return status; \
    *out = moved_twips(form, outer.field, form->moved_twips.field, moved); \
    return 0; \
} \
int32_t vbv_native_vb_form_##name##_let(void *error, VbaObject *self, int32_t value, const VbaLocale *conversion_locale) { \
    (void)conversion_locale; \
    (void)error; \
    if (value < 0 || value > 15000000) return 380; \
    UiForm *form = vbvrt_native_state(self); \
    VbaUiRect outer, client; \
    int32_t status = geometry(form, &outer, &client, 1); \
    if (status) return status; \
    outer.field = ui_pixels(value); \
    status = ui_default_host()->window_outer(form->handle, outer, 0); \
    if (status) return status; \
    form->moved_twips.field = value; \
    form->moved_fields |= moved; \
    return form->site_owner ? finish_resize(error, form, conversion_locale) : 0; \
}
OUTER_BOUND(width, width, MOVED_WIDTH)
OUTER_BOUND(height, height, MOVED_HEIGHT)
#undef OUTER_BOUND

int32_t vbv_native_vb_form_vambasmove_method(
    void *error, VbaObject *self, float left, float top, float width, float height,
    int16_t count, const VbaLocale *conversion_locale
) {
    (void)error;
    (void)conversion_locale;
    if (
        !(left >= -15000000 && left <= 15000000) ||
        !(top >= -15000000 && top <= 15000000) ||
        !(width >= 0 && width <= 15000000) ||
        !(height >= 0 && height <= 15000000) || count < 1 || count > 4
    ) return 5;

    UiForm *form = vbvrt_native_state(self);
    VbaUiRect outer, client;
    int32_t status = geometry(form, &outer, &client, 1);
    if (status) return status;

    VbaUiRect twips = form->moved_twips;
    twips.left = (int32_t)vbvrt_round_to_even(left);
    outer.left = ui_pixels(twips.left);
    if (count >= 2) {
        twips.top = (int32_t)vbvrt_round_to_even(top);
        outer.top = ui_pixels(twips.top);
    }
    if (count >= 3) {
        twips.width = (int32_t)vbvrt_round_to_even(width);
        outer.width = ui_pixels(twips.width);
    }
    if (count >= 4) {
        twips.height = (int32_t)vbvrt_round_to_even(height);
        outer.height = ui_pixels(twips.height);
    }

    status = ui_default_host()->window_outer(form->handle, outer, 1);
    if (status) return status;
    form->moved_twips = twips;
    form->moved_fields |= (1u << count) - 1;
    form->positioned = 1;
    form->startup = 0;
    return form->site_owner ? finish_resize(error, form, conversion_locale) : 0;
}

int32_t vbv_native_vb_form_vambasusevb6windowclass_method(
    void *error, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)error;
    (void)conversion_locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    if (form->handle) return 5;
    form->vb6_window_class = 1;
    return 0;
}

int32_t vbv_native_vb_form_vambasusemdiframe_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    if (form->handle) return 5;
    form->mdi_frame = 1;
    return 0;
}

int32_t vbv_native_vb_form_hwnd_get(
    void *error, intptr_t *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (strcmp(ui_backend(), "win32")) return 453;
    UiForm *form = vbvrt_native_state(self);
    int32_t status = realize(form);
    if (status) return status;
    *out = (intptr_t)ui_native_handle(self);
    return 0;
}

int32_t vbv_native_vb_form_windowstate_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    const VbaUiHost *host = ui_default_host();
    *out = form->handle && host->window_state ? host->window_state(form->handle) : 0;
    return 0;
}

int32_t vbv_native_vb_form_windowstate_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    if (value < 0 || value > 2) return 380;

    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_set_state) return 453;

    /* A hidden form keeps its current native state until Show. */
    if (!form->visible) {
        form->window_state = value;
        form->window_state_pending = 1;
        return 0;
    }
    if (value == host->window_state(form->handle)) return 0;

    VbaComLocaleScope scope;
    vbvrt_com_locale_enter(&scope, locale);
    host->window_set_state(form->handle, value);
    vbvrt_com_locale_leave(&scope);
    return finish_resize(error, form, locale);
}

int32_t vbv_native_vb_form_oledropmode_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    *out = form->ole_drop_mode;
    return 0;
}

int32_t vbv_native_vb_form_oledropmode_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    if (value != 0 && value != 1) return 380;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    if (value == form->ole_drop_mode) return 0;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_ole_target) return 453;
    if (form->handle) {
        int32_t status = host->window_ole_target(form->handle, value ? form_ole_target_event : NULL, form);
        if (status) return status;
    }
    form->ole_drop_mode = value;
    return 0;
}

static void release_form_dc(void *context) {
    UiForm *form = context;
    if (form->handle) ui_default_host()->window_release_dc(form->handle);
    VbaObject *self = form->self;
    vbv_object_clear(&self);
}

int32_t vbv_native_vb_form_hdc_get(
    void *error, intptr_t *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    UiForm *form = vbvrt_native_state(self);
    int temporary = !form->has_dc && !form->autoredraw;
    if (temporary && !event_scope_active()) return 390;
    int32_t status = realize(form);
    if (status) return status;
    const VbaUiHost *host = ui_default_host();
    void *paint_dc = form->autoredraw ? NULL : form->paint_dc;
    void *dc = paint_dc;
    if (!dc) {
        status = host->window_dc(form->handle, form->autoredraw, &dc);
        if (status) return status;
        if (temporary && host->window_release_dc && !form->dc_cleanup.release) {
            vbv_object_retain(self);
            event_scope_add_cleanup(&form->dc_cleanup, release_form_dc, form);
        }
    }
    if (form->font) {
        status = apply_font(form->handle, paint_dc, form->font);
        if (status) return status;
    }
    *out = (intptr_t)dc;
    return 0;
}

int32_t vbv_native_vb_form_vambasactivecontrol_method(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    UiControl *control = form->focused;
    /* The controls of a UserControl are not the form's. */
    while (control && control->designer) control = designer_surface(control);
    VbaObject *active = !control ? NULL : control->site_extender ? control->site_extender : control->self;
    object_get(out, active);
    return 0;
}

int32_t vbv_native_vb_form_refresh_method(
    void *error, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    UiForm *form = vbvrt_native_state(self);
    int32_t status = realize(form);
    if (status) return status;
    status = ui_default_host()->window_refresh(form->handle);
    if (status) return status;
    return ui_take_error(error, form);
}

int32_t vbv_native_vb_form_appearance_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    const UiForm *form = vbvrt_native_state(self);
    *out = form->appearance;
    return 0;
}

int32_t vbv_native_vb_form_vambasloadappearance_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    if (value != 0 && value != 1) return 380;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    form->appearance = value;
    return 0;
}

int32_t vbv_native_vb_form_hasdc_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    const UiForm *form = vbvrt_native_state(self);
    *out = form->has_dc;
    return 0;
}

int32_t vbv_native_vb_form_vambasloadhasdc_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    form->has_dc = value ? -1 : 0;
    return 0;
}

#define FORM_OPTION(name, field, boolean, min, max, styled) \
int32_t vbv_native_vb_form_##name##_get(void *error, int16_t *out, VbaObject *self, const VbaLocale *conversion_locale) { \
    (void)conversion_locale; \
    (void)error; \
    UiForm *form = vbvrt_native_state(self); \
    *out = (int16_t)form->field; \
    return 0; \
} \
int32_t vbv_native_vb_form_##name##_let(void *error, VbaObject *self, int16_t value, const VbaLocale *conversion_locale) { \
    (void)conversion_locale; \
    (void)error; \
    UiForm *form = vbvrt_native_state(self); \
    if (form->closed) return 91; \
    if (value < min || value > max) return 380; \
    if (boolean) value = value ? -1 : 0; \
    int old = form->field; \
    form->field = value; \
    int32_t status = 0; \
    if (styled == 2 && form->handle) { \
        status = ui_default_host()->window_autoredraw(form->handle, value); \
    } \
    if (styled == 1 && form->handle) { \
        status = apply_form_style(form); \
    } \
    if (status) { \
        form->field = old; \
        return status; \
    } \
    if (styled == 2 && old && !value && form->handle) { \
        return vbv_native_vb_form_refresh_method(error, self, conversion_locale); \
    } \
    return styled == 1 && form->site_owner ? finish_resize(error, form, conversion_locale) : 0; \
}
FORM_OPTION(autoredraw, autoredraw, 1, -32768, 32767, 2)
FORM_OPTION(borderstyle, border, 0, 0, 5, 1)
FORM_OPTION(maxbutton, maxbutton, 1, -32768, 32767, 1)
FORM_OPTION(keypreview, keypreview, 1, -32768, 32767, 0)
FORM_OPTION(clipcontrols, clip_controls, 1, -32768, 32767, 0)
FORM_OPTION(startupposition, startup, 0, 0, 3, 1)
#undef FORM_OPTION

int32_t vbv_native_vb_form_showintaskbar_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    *out = form->show_in_taskbar ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_form_vambasloadshowintaskbar_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->handle || form->closed) return 5;
    form->show_in_taskbar = value != 0;
    return 0;
}

int32_t vbv_native_vb_form_moveable_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    *out = form->moveable ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_form_vambasloadmoveable_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->handle || form->closed) return 5;
    form->moveable = value != 0;
    return 0;
}

int32_t vbv_native_vb_form_controlbox_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    *out = form->control_box ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_form_vambasloadcontrolbox_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->handle || form->closed) return 5;
    form->control_box = value != 0;
    return 0;
}

static int32_t raise_ambient_changed(void *error, UiControl *control, VbaString name, const VbaLocale *locale) {
    VbaString property = {0};
    int32_t status = vbvrt_string_copy_construct(&property, &name);
    if (status) return status;
    void *arguments[] = {&property};
    status = vbv_raise_event(error, control->self, VBN_VB_PICTUREBOX_VAMBASAMBIENTCHANGED, arguments, locale);
    vbvrt_string_drop(property);
    return status;
}

/* The ambient values of a UserControl are those of the form or UserControl whose
   designer file has it, whatever contains it. Returns NULL for a form. */
static UiControl *ambient_source(const UiControl *control) {
    if (!control->designer) return NULL;
    for (UiControl *surface = control->form->controls; surface; surface = surface->next) {
        if (surface->site_control == control->designer) return surface;
    }
    return NULL;
}

static int has_ambient(const UiControl *control, const VbaObject *designer) {
    return control->site_control && control->designer == designer && !control->events_frozen;
}

/* Tells the controls of a form, or of the UserControl with this designer. */
static int32_t notify_ambient(
    void *error, UiForm *form, const VbaObject *designer, VbaString name, const VbaLocale *locale
) {
    size_t count = 0;
    if (form->closed || form->unloading) return 0;
    for (UiControl *control = form->controls; control; control = control->next) {
        count += has_ambient(control, designer);
    }
    if (!count) return 0;
    /* A handler can load and unload controls. */
    VbaObject **controls = malloc(count * sizeof(*controls));
    if (!controls) return 7;
    size_t n = 0;
    for (UiControl *control = form->controls; control; control = control->next) {
        if (!has_ambient(control, designer)) continue;
        controls[n++] = control->self;
        vbv_object_retain(control->self);
    }
    VbaObject *owner = form->self;
    vbv_object_retain(owner);
    int32_t status = 0;
    for (size_t i = 0; i < count; i++) {
        UiControl *control = vbvrt_native_state(controls[i]);
        if (!status && control->form == form && !form->closed && has_ambient(control, designer)) {
            status = raise_ambient_changed(error, control, name, locale);
        }
        vbv_object_clear(&controls[i]);
    }
    free(controls);
    vbv_object_clear(&owner);
    return status;
}

/* Tells the controls inside a UserControl, but not those in an ordinary picture box. */
static int32_t notify_constituents(void *error, UiControl *surface, VbaString name, const VbaLocale *locale) {
    if (!surface->site_control || !surface->form) return 0;
    return notify_ambient(error, surface->form, surface->site_control, name, locale);
}

/* Tells the controls of every form and UserControl that has this font. */
static int32_t notify_font(void *error, const VbaObject *font, const VbaLocale *locale) {
    size_t count = 0;
    for (UiForm *form = forms; form; form = form->next) {
        count += form->font == font;
        for (UiControl *control = form->controls; control; control = control->next) {
            count += control->site_control && control->site_font == font;
        }
    }
    if (!count) return 0;
    VbaObject **owners = malloc(count * sizeof(*owners));
    if (!owners) return 7;
    size_t n = 0;
    for (UiForm *form = forms; form; form = form->next) {
        if (form->font == font) owners[n++] = form->self;
        for (UiControl *control = form->controls; control; control = control->next) {
            if (control->site_control && control->site_font == font) owners[n++] = control->self;
        }
    }
    for (size_t i = 0; i < count; i++) vbv_object_retain(owners[i]);
    int32_t status = 0;
    for (size_t i = 0; i < count; i++) {
        if (!status && owners[i]->type->native == &vbv_native_vb_form_state) {
            status = notify_ambient(error, vbvrt_native_state(owners[i]), NULL, VBA_STATIC_STRING("Font"), locale);
        } else if (!status) {
            status = notify_constituents(error, vbvrt_native_state(owners[i]), VBA_STATIC_STRING("Font"), locale);
        }
        vbv_object_clear(&owners[i]);
    }
    free(owners);
    return status;
}

static void form_font_changed(void *context) {
    UiForm *form = context;
    int32_t error[4] = {0};
    int32_t status = notify_ambient(error, form, NULL, VBA_STATIC_STRING("Font"), vbvrt_com_call_locale());
    save_error(form, status, error);
}

static void site_font_changed(void *context) {
    UiControl *surface = context;
    UiForm *form = surface->form;
    int32_t error[4] = {0};
    int32_t status = notify_constituents(error, surface, VBA_STATIC_STRING("Font"), vbvrt_com_call_locale());
    if (form) save_error(form, status, error);
}

/* The changes of a font of the runtime arrive through font_update. */
static int32_t watch_font(void **link, VbaObject *font, void (*changed)(void *context), void *context) {
    const VbaUiHost *host = ui_default_host();
    void *next = NULL;
    font = vbvrt_object_owner(font);
    if (font && host->font_watch && check(font, &vbv_native_vb_stdfont_state)) {
        VbaUiFont style = {0};
        int32_t status = host->font_watch(&next, &style, font, changed, context);
        if (status) return status;
        vbvrt_string_drop(style.name);
    }
    if (*link) host->font_unwatch(*link);
    *link = next;
    return 0;
}

int32_t vbv_native_vb_form_backcolor_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    *out = form->back_color;
    return 0;
}

int32_t vbv_native_vb_form_backcolor_let(
    void *error, VbaObject *self, int32_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    const VbaUiHost *host = ui_default_host();
    if (!host->picturebox_back_color) return 453;
    int32_t status = host->picturebox_back_color(form->handle, value);
    if (status) return status;
    if (form->back_color == value) return 0;
    form->back_color = value;
    return notify_ambient(error, form, NULL, VBA_STATIC_STRING("BackColor"), locale);
}

int32_t vbv_native_vb_form_forecolor_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    *out = form->fore_color;
    return 0;
}

int32_t vbv_native_vb_form_forecolor_let(
    void *error, VbaObject *self, int32_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    const VbaUiHost *host = ui_default_host();
    int32_t status = host->control_colors ? host->control_colors(NULL, value, value) : 0;
    if (status) return status;
    if (form->fore_color == value) return 0;
    form->fore_color = value;
    return notify_ambient(error, form, NULL, VBA_STATIC_STRING("ForeColor"), locale);
}

static void surface_font(UiSurface *surface, VbaObject *object) {
    VbaObject *font = vbvrt_object_owner(object);
    surface->font = &default_font;
    if (!font) return;
    if (check(font, &vbv_native_vb_stdfont_state)) {
        surface->foreign_font = font;
        return;
    }
    const UiFont *local = vbvrt_native_state(font);
    surface->font = &local->style;
}

static int32_t form_surface(UiSurface *out, UiForm *form) {
    if (form->closed) return 91;
    VbaUiRect outer, client;
    int32_t status = geometry(form, &outer, &client, 0);
    if (status) return status;
    *out = (UiSurface){
        .drawing = &form->drawing, .handle = form->handle, .dc = form->paint_dc, .autoredraw = form->autoredraw,
        .fore_color = form->fore_color, .back_color = form->back_color,
        .client = {client.width * 15, client.height * 15},
    };
    surface_font(out, form->font);
    return 0;
}

/* A surface with a window, so that something can be drawn. */
static int32_t form_canvas(UiSurface *out, UiForm *form) {
    int32_t status = realize(form);
    if (status) return status;
    return form_surface(out, form);
}

int32_t vbv_native_vb_form_cls_method(void *error, VbaObject *self, const VbaLocale *locale) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    int32_t status = realize(form);
    if (status) return status;
    const VbaUiHost *host = ui_default_host();
    if (!host->picturebox_clear) return 453;
    status = host->picturebox_clear(form->handle, form->paint_dc);
    if (status) return status;
    return ui_drawing_home(&form->drawing);
}

static int unhex(uint16_t c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

int32_t vbv_native_vb_form_caption_get(
    void *error, VbaString *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    UiForm *form = vbvrt_native_state(self);
    VbaString value = {.data = form->caption.value.pointer};
    return vbvrt_string_copy_construct(out, &value);
}

int32_t vbv_native_vb_form_caption_let(
    void *error,
    VbaObject *self,
    const VbaString *value, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    VbaVariant caption = {0};
    int32_t status = vbv_variant_copy_from_string(&caption, value);
    if (status) return status;
    status = validate_caption(&caption);
    if (!status && form->handle) {
        status = ui_default_host()->window_title(form->handle, caption.value.pointer, caption_length(&caption));
    }
    if (status) {
        vbv_variant_clear(&caption);
        return status;
    }
    vbv_variant_clear(&form->caption);
    form->caption = caption;
    return 0;
}

int32_t vbv_native_vb_form_enabled_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    *out = form_enabled(vbvrt_native_state(self)) ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_form_enabled_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    const VbaUiHost *host = ui_default_host();
    form->enabled = value != 0;
    if (form->handle && host->window_enable) {
        VbaComLocaleScope scope;
        vbvrt_com_locale_enter(&scope, locale);
        host->window_enable(form->handle, form->enabled);
        vbvrt_com_locale_leave(&scope);
    }
    return 0;
}

int32_t vbv_native_vb_form_visible_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    UiForm *form = vbvrt_native_state(self);
    *out = form->visible ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_form_visible_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *conversion_locale
) {
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    VbaComLocaleScope scope;
    vbvrt_com_locale_enter(&scope, conversion_locale);
    int32_t status = 0;
    if (value) {
        status = ui_form_show(self);
    } else {
        form->visible = 0;
        if (form->handle) ui_default_host()->window_visible(form->handle, 0);
    }
    vbvrt_com_locale_leave(&scope);
    if (status) return status;
    return finish_resize(error, form, conversion_locale);
}

int32_t vbv_native_vb_form_show_method(
    void *error, VbaObject *self, const VbaLocale *conversion_locale
) {
    return vbv_native_vb_form_visible_let(error, self, -1, conversion_locale);
}

int32_t vbv_native_vb_form_hide_method(
    void *error, VbaObject *self, const VbaLocale *conversion_locale
) {
    return vbv_native_vb_form_visible_let(error, self, 0, conversion_locale);
}

int32_t vbv_native_vb_form_close_method(
    void *error, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)error;
    VbaComLocaleScope scope;
    vbvrt_com_locale_enter(&scope, conversion_locale);
    int32_t status = ui_form_close(self);
    vbvrt_com_locale_leave(&scope);
    return status;
}

int32_t vbv_native_vb_form_pumpevents_method(
    void *error, VbaObject *self, const VbaLocale *conversion_locale
) {
    VbaComLocaleScope scope;
    vbvrt_com_locale_enter(&scope, conversion_locale);
    int32_t status = ui_form_pump(error, self);
    vbvrt_com_locale_leave(&scope);
    return status;
}

int32_t vbv_native_vb_form_run_method(
    void *error, VbaObject *self, const VbaLocale *conversion_locale
) {
    VbaComLocaleScope scope;
    vbvrt_com_locale_enter(&scope, conversion_locale);
    int32_t status = ui_form_run(error, self);
    vbvrt_com_locale_leave(&scope);
    return status;
}

int32_t vbv_native_vb_form_vambasshowform_method(
    void *error, VbaObject *self, int16_t modal, VbaObject *owner,
    const VbaLocale *conversion_locale
) {
    UiForm *owner_form = owner ? vbvrt_native_state(owner) : NULL;
    UiForm *form = vbvrt_native_state(self);
    /* Unload follows modeless ownership, which must remain acyclic. */
    for (UiForm *ancestor = owner_form; ancestor; ancestor = ancestor->show_owner) {
        if (ancestor == form) return 371;
    }
    VbaComLocaleScope scope;
    vbvrt_com_locale_enter(&scope, conversion_locale);
    int32_t status = owner_form ? realize(owner_form) : 0;
    if (!status && modal) {
        status = form_run(error, self, 1, owner_form);
    } else if (!status) {
        if (owner_form) {
            const VbaUiHost *host = ui_default_host();
            status = realize(form);
            if (!status && host->window_owner) {
                status = host->window_owner(form->handle, owner_form->handle);
            }
            if (!status) form->show_owner = owner_form;
        }
        if (!status) status = vbv_native_vb_form_show_method(error, self, conversion_locale);
    }
    vbvrt_com_locale_leave(&scope);
    return status;
}

int32_t vbv_native_vb_form_vambasownedby_method(
    void *error, int16_t *out, VbaObject *self, VbaObject *owner, const VbaLocale *conversion_locale
) {
    (void)error;
    (void)conversion_locale;
    UiForm *form = vbvrt_native_state(self);
    *out = owner && form->show_owner == vbvrt_native_state(owner) ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_form_attachchild_method(
    void *error,
    VbaObject *self,
    VbaObject *child, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    int32_t status = check(self, &vbv_native_vb_form_state);
    if (status) return status;
    return control_attach(error, child, self);
}

int32_t vbv_native_vb_menu_attachchild_method(
    void *error,
    VbaObject *self,
    VbaObject *child, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    int32_t status = check(self, &vbv_native_vb_menu_state);
    if (status) return status;
    return control_attach(error, child, self);
}

int32_t vbv_native_vb_frame_attachchild_method(
    void *error, VbaObject *self, VbaObject *child, const VbaLocale *locale
) {
    (void)locale;
    int32_t status = check(self, &vbv_native_vb_frame_state);
    if (status) return status;
    return control_attach(error, child, self);
}

#define CONTROL_OPTION(kind, name, field, valid) \
int32_t vbv_native_vb_##kind##_##name##_get( \
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiControl *control; \
    int32_t status = ui_control_state(self, &control); \
    if (status) return status; \
    *out = control->state.field; \
    return 0; \
} \
int32_t vbv_native_vb_##kind##_##name##_let( \
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiControl *control; \
    int32_t status = ui_control_state(self, &control); \
    if (status) return status; \
    if (!(valid)) return 380; \
    ControlState state = control->state; \
    state.field = value; \
    status = update_control(control, &state); \
    if (status) return status; \
    ControlState before = control->state; \
    control->state = state; \
    status = report_size(error, control, &before); \
    if (status || state.border == before.border || !control->state.autosize) return status; \
    if (!control->form || control->form->closed) return 0; /* The handler has unloaded it. */ \
    /* AutoSize follows another border, with a Resize of its own, but not another Appearance. */ \
    return refit_picturebox(error, control, &control->state, 0); \
}
CONTROL_OPTION(picturebox, borderstyle, border, value == 0 || value == 1)
CONTROL_OPTION(image, borderstyle, border, value == 0 || value == 1)
CONTROL_OPTION(image, appearance, appearance, value == 0 || value == 1)
CONTROL_OPTION(frame, borderstyle, border, value == 0 || value == 1)
#undef CONTROL_OPTION

static int32_t control_refresh(void *error, VbaObject *self);

int32_t vbv_native_vb_picturebox_appearance_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->state.appearance;
    return 0;
}

/* Any assignment, except in a designer file, also sets the colours of the appearance.
   AutoSize keeps the outer size. */
int32_t vbv_native_vb_picturebox_appearance_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (value != 0 && value != 1) return 380;
    ControlState state = control->state;
    state.appearance = value;
    status = update_control(control, &state);
    if (status) return status;
    ControlState before = control->state;
    control->state = state;
    if (control->form && !control->form->building_layout && !control->site_control) {
        int32_t back = (int32_t)(value ? UINT32_C(0x8000000f) : UINT32_C(0x80000005));
        int32_t fore = (int32_t)(value ? UINT32_C(0x80000012) : UINT32_C(0x80000008));
        status = vbv_native_vb_picturebox_vambasbackcolor_let(error, self, back, locale);
        if (!status) status = vbv_native_vb_picturebox_forecolor_let(error, self, fore, locale);
        if (status) return status;
    }
    return report_size(error, control, &before);
}

int32_t vbv_native_vb_picturebox_autoredraw_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->state.autoredraw;
    return 0;
}

int32_t vbv_native_vb_picturebox_autoredraw_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    ControlState state = control->state;
    state.autoredraw = value;
    status = update_control(control, &state);
    if (status) return status;
    int ended = control->state.autoredraw && !value;
    control->state = state;
    /* The window is drawn at once, so that Paint can add to the image. */
    if (!ended || !control->handle || !ui_control_available(control)) return 0;
    return control_refresh(error, self);
}

int32_t vbv_native_vb_picturebox_autosize_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->state.autosize;
    return 0;
}

int32_t vbv_native_vb_picturebox_autosize_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    ControlState state = control->state;
    state.autosize = value;
    const VbaUiHost *host = ui_default_host();
    if (value && control->handle && has_picture(&state) && host->picturebox_repaint) {
        status = host->picturebox_repaint(control->handle, 0); /* Even if the size is right. */
        if (status) return status;
    }
    return refit_picturebox(error, control, &state, 0);
}

int32_t vbv_native_vb_picturebox_forecolor_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->fore_color;
    return 0;
}

int32_t vbv_native_vb_picturebox_forecolor_let(
    void *error, VbaObject *self, int32_t color, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    const VbaUiHost *host = ui_default_host();
    status = host->control_colors ? host->control_colors(NULL, color, color) : 0;
    if (status) return status;
    if (host->window_fore_color) {
        status = host->window_fore_color(control->handle, color);
        if (status) return status;
    }
    if (control->fore_color == color) return 0;
    control->fore_color = color;
    return notify_constituents(error, control, VBA_STATIC_STRING("ForeColor"), locale);
}

int32_t vbv_native_vb_picturebox_hdc_get(
    void *error, intptr_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (control->paint_dc) {
        *out = (intptr_t)control->paint_dc;
        return 0;
    }
    if (control->site_control && !control->site_has_dc) return 390;
    intptr_t hwnd;
    status = control_hwnd(&hwnd, self);
    if (status) return status;
    void *dc = NULL;
    status = ui_default_host()->window_dc(control->handle, control->state.autoredraw, &dc);
    if (status) return status;
    if (control->site_font) {
        status = apply_drawing_font(control, NULL, control->site_font);
        if (status) return status;
    }
    *out = (intptr_t)dc;
    return 0;
}

static int32_t picturebox_surface(UiSurface *out, UiControl *control) {
    const ControlState *state = &control->state;
    int frame = picturebox_frame(state);
    int32_t size[] = {ui_pixels(state->bounds.width) - frame, ui_pixels(state->bounds.height) - frame};
    if (control->handle && !strcmp(ui_backend(), "win32")) {
        VbaUiRect outer, client;
        int32_t status = ui_default_host()->window_geometry(control->handle, &outer, &client);
        if (status) return status;
        size[0] = client.width;
        size[1] = client.height;
    }
    *out = (UiSurface){
        .drawing = &control->drawing, .handle = control->handle, .dc = control->paint_dc,
        .autoredraw = state->autoredraw, .fore_color = control->fore_color, .back_color = control->back_color,
    };
    surface_font(out, control->site_font);
    for (int i = 0; i < 2; i++) out->client[i] = size[i] > 0 ? size[i] * 15 : 0;
    return 0;
}

static int32_t picturebox_canvas(UiSurface *out, UiControl *control) {
    if (control->site_control && !control->site_has_dc && !control->paint_dc) return 390;
    if (!control->form) return 91;
    int32_t status = realize(control->form);
    if (status) return status;
    return picturebox_surface(out, control);
}

static int32_t object_surface(UiSurface *out, VbaObject *self, int visible) {
    if (self && vbvrt_object_native(self) && self->type->native == &vbv_native_vb_form_state) {
        UiForm *form = vbvrt_native_state(self);
        return visible ? form_canvas(out, form) : form_surface(out, form);
    }
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    return visible ? picturebox_canvas(out, control) : picturebox_surface(out, control);
}

/* Another ScaleMode changes the units. A picture box is no source of ambient values. */
static int32_t notify_scale(
    void *error, VbaObject *self, const UiSurface *surface, int16_t mode, const VbaLocale *locale
) {
    if (surface->drawing->scale.mode == mode) return 0;
    VbaString name = VBA_STATIC_STRING("ScaleUnits");
    if (self->type->native == &vbv_native_vb_form_state) {
        return notify_ambient(error, vbvrt_native_state(self), NULL, name, locale);
    }
    return notify_constituents(error, vbvrt_native_state(self), name, locale);
}

static int32_t scale_distance(float *out, VbaObject *self, float distance, int32_t from, int32_t to, int vertical) {
    UiSurface surface;
    int32_t status = object_surface(&surface, self, 0);
    if (status) return status;
    UiScale scale = surface.drawing->scale;
    if (self->type->native == &vbv_native_vb_picturebox_state) {
        const UiControl *control = vbvrt_native_state(self);
        if (!control->form || control->form->closed) return 91;
        if (control->site_control && (from == 9 || from == 10 || to == 9 || to == 10)) {
            /* The position and the size in the container of a UserControl. */
            UiScale container = control_container_scale(control);
            double twips;
            if (from == 9 || from == 10) {
                twips = distance * fabs(container.units[vertical]);
                if (to == 9 || to == 10) *out = distance;
                else return ui_scale_distance(out, &scale, (float)twips, 1, to, vertical);
                return 0;
            }
            float value;
            status = ui_scale_distance(&value, &scale, distance, from, 1, vertical);
            if (status) return status;
            *out = (float)(value / fabs(container.units[vertical]));
            return 0;
        }
    }
    return ui_scale_distance(out, &scale, distance, from, to, vertical);
}

/* The members of runtime/layer_04/classes/shared/Drawing.vb. */
#define DRAWING(kind) \
int32_t vbv_native_vb_##kind##_vambasscaledistance_method( \
    void *error, float *out, VbaObject *self, float distance, \
    int32_t from, int32_t to, int16_t vertical, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return scale_distance(out, self, distance, from, to, vertical != 0); \
} \
int32_t vbv_native_vb_##kind##_vambasdrawing_method( \
    void *error, double *out, VbaObject *self, int16_t field, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiSurface surface; \
    int32_t status = object_surface(&surface, self, 0); \
    if (status) return status; \
    return ui_drawing_get(out, &surface, field); \
} \
int32_t vbv_native_vb_##kind##_vambassetdrawing_method( \
    void *error, VbaObject *self, int16_t field, double value, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiSurface surface; \
    int32_t status = object_surface(&surface, self, 0); \
    if (status) return status; \
    int16_t mode = surface.drawing->scale.mode; \
    status = ui_drawing_set(&surface, field, value); \
    return status ? status : notify_scale(error, self, &surface, mode, locale); \
} \
int32_t vbv_native_vb_##kind##_vambasdraw_method( \
    void *error, VbaObject *self, int16_t method, int16_t flags, float x1, float y1, float x2, float y2, \
    int32_t color, float start, float end, float aspect, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiSurface surface; \
    int32_t status = object_surface(&surface, self, method != GRAPHICS_SCALE); \
    if (status) return status; \
    UiGraphics graphics = {method, flags, x1, y1, x2, y2, color, start, end, aspect}; \
    int16_t mode = surface.drawing->scale.mode; \
    status = ui_drawing_draw(&surface, &graphics); \
    return status ? status : notify_scale(error, self, &surface, mode, locale); \
} \
int32_t vbv_native_vb_##kind##_point_method( \
    void *error, int32_t *out, VbaObject *self, float x, float y, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiSurface surface; \
    int32_t status = object_surface(&surface, self, 1); \
    if (status) return status; \
    return ui_drawing_point(out, &surface, x, y); \
}
DRAWING(form)
DRAWING(picturebox)
#undef DRAWING

static int32_t print_item(VbaObject *self, int16_t kind, const VbaVariant *value, const VbaLocale *locale) {
    UiSurface surface;
    int32_t status = object_surface(&surface, self, 1);
    if (status) return status;
    if (kind != PRINT_TEXT) {
        int32_t amount = 0;
        if (kind == PRINT_TAB || kind == PRINT_SPACES) status = vbv_variant_to(&amount, value, V_I4, locale);
        return status ? status : ui_print(&surface, kind, amount, NULL);
    }
    VbaString text = {0};
    status = print_text(&text, value, VBA_PRINT_DRAW, locale);
    if (!status) status = object_surface(&surface, self, 1); /* A default property can run code. */
    if (!status) status = ui_print(&surface, kind, 0, &text);
    vbvrt_string_drop(text);
    return status;
}

static int32_t text_size(float *out, VbaObject *self, const VbaString *text, int vertical) {
    UiSurface surface;
    int32_t status = object_surface(&surface, self, 1);
    return status ? status : ui_print_size(out, &surface, text, vertical);
}

#define PRINTING(kind) \
int32_t vbv_native_vb_##kind##_vambasprint_method( \
    void *error, VbaObject *self, int16_t item, VbaVariant *value, const VbaLocale *locale \
) { \
    (void)error; \
    return print_item(self, item, value, locale); \
} \
int32_t vbv_native_vb_##kind##_textwidth_method( \
    void *error, float *out, VbaObject *self, const VbaString *text, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return text_size(out, self, text, 0); \
} \
int32_t vbv_native_vb_##kind##_textheight_method( \
    void *error, float *out, VbaObject *self, const VbaString *text, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return text_size(out, self, text, 1); \
}
PRINTING(form)
PRINTING(picturebox)
#undef PRINTING

static int is_missing(const VbaVariant *value) {
    return value->vt == V_ERROR && value->value.error == (int32_t)0x80020004;
}

/* The optional arguments of PaintPicture: two sizes, the point and the size in
   the picture, and the operation. */
enum { PAINT_SIZES = 6, PAINT_OPERATION = 6, PAINT_OPTIONS };

int32_t ui_prepare_painting(
    UiPainting *out, VbaUiPicture **local_picture, VbaObject **foreign, VbaObject *picture, float x, float y,
    VbaVariant *const *options, const VbaLocale *locale
) {
    if (!picture) return 91;
    UiPainting painting = {.x = x, .y = y};
    for (int i = 0; i < PAINT_SIZES; i++) {
        if (is_missing(options[i])) continue;
        int32_t status = vbv_variant_to(&painting.sizes[i], options[i], V_R4, locale);
        if (status) return status == 94 ? 13 : status;
        painting.given |= 1 << i;
    }
    if (!is_missing(options[PAINT_OPERATION])) {
        int32_t status = vbv_variant_to(&painting.operation, options[PAINT_OPERATION], V_I4, locale);
        if (status) return status == 94 ? 13 : status;
        painting.has_operation = 1;
    }
    const VbaUiHost *host = ui_default_host();
    *foreign = foreign_picture(picture);
    VbaUiPicture *local = *foreign ? NULL : vbvrt_native_state(picture);
    if (local) {
        if (!local->data && !local->bitmap) return 481;
        picture_pixels(local, &painting.natural[0], &painting.natural[1]);
        if (painting.has_operation && !local->bitmap_width) return 5;
    } else {
        if (!host->foreign_picture_size) return 481;
        int32_t status = host->foreign_picture_size(*foreign, &painting.natural[0], &painting.natural[1]);
        if (status) return status == 7 ? 7 : 481;
        for (int i = 0; i < 2; i++) painting.natural[i] = ui_pixels(painting.natural[i]);
        if (painting.natural[0] <= 0 || painting.natural[1] <= 0) return 481;
    }
    *out = painting;
    *local_picture = local;
    return 0;
}

static int32_t paint_picture(
    VbaObject *self, VbaObject *picture, float x, float y, VbaVariant *const *options, const VbaLocale *locale
) {
    UiPainting painting;
    VbaUiPicture *local;
    VbaObject *foreign;
    int32_t status = ui_prepare_painting(&painting, &local, &foreign, picture, x, y, options, locale);
    if (status) return status;
    UiSurface surface;
    status = object_surface(&surface, self, 1);
    if (status) return status;
    return ui_drawing_paint(&surface, local, foreign, &painting);
}

#define PAINTING(kind) \
int32_t vbv_native_vb_##kind##_paintpicture_method( \
    void *error, VbaObject *self, VbaObject *picture, float x, float y, VbaVariant *width, VbaVariant *height, \
    VbaVariant *source_x, VbaVariant *source_y, VbaVariant *source_width, VbaVariant *source_height, \
    VbaVariant *operation, const VbaLocale *locale \
) { \
    (void)error; \
    VbaVariant *options[PAINT_OPTIONS] = { \
        width, height, source_x, source_y, source_width, source_height, operation, \
    }; \
    return paint_picture(self, picture, x, y, options, locale); \
}
PAINTING(form)
PAINTING(picturebox)
#undef PAINTING

int32_t vbv_native_vb_form_vambasbindfont_method(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    UiForm *form = vbvrt_native_state(self);
    int32_t status = watch_font(&form->font_link, value, form_font_changed, form);
    if (status) return status;
    int replaced = form->font != NULL; /* The first one is the default font. */
    picture_store(&form->font, value);
    return replaced ? notify_ambient(error, form, NULL, VBA_STATIC_STRING("Font"), locale) : 0;
}

int32_t vbv_native_vb_picturebox_vambasbindfont_method(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    return vbv_native_vb_picturebox_vambasdrawingfont_set(error, self, value, locale);
}

int32_t vbv_native_vb_picturebox_vambasbindimage_method(
    void *error, int16_t *out, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    status = check(value, &vbv_native_vb_stdpicture_state);
    if (status) return status;
    if (!control->form) return 91;
    const VbaUiHost *host = ui_default_host();
    if (!host->picturebox_image) return 453;
    status = realize(control->form);
    if (status) return status;
    return host->picturebox_image(control->handle, vbvrt_native_state(value), out);
}

int32_t vbv_native_vb_picturebox_attachchild_method(
    void *error, VbaObject *self, VbaObject *child, const VbaLocale *locale
) {
    (void)locale;
    int32_t status = check(self, &vbv_native_vb_picturebox_state);
    if (status) return status;
    return control_attach(error, child, self);
}

int32_t vbv_native_vb_image_stretch_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *image;
    int32_t status = ui_control_state(self, &image);
    if (status) return status;
    *out = image->state.stretch;
    return 0;
}

int32_t vbv_native_vb_image_stretch_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *image;
    int32_t status = ui_control_state(self, &image);
    if (status) return status;
    ControlState state = image->state;
    state.stretch = value;
    status = fit_picture(&state);
    if (status) return status;
    status = update_control(image, &state);
    if (status) return status;
    image->state = state;
    return 0;
}

static void picture_dispose(VbaObject *self) {
    VbaUiPicture *picture = vbvrt_native_state(self);
    if (picture->dispatch) {
        vbv_object_clear(&picture->dispatch);
    } else if (picture->handle) {
        ui_default_host()->picture_release_handle(picture);
    }
    if (picture->bitmap) ui_default_host()->bitmap_release(picture->bitmap);
#ifdef _WIN32
    ui_picture_drop_palette(picture);
#endif
    free((void *)picture->data);
}

#ifdef _WIN32
static int32_t picture_export_dispatch(void **out, VbaObject *self) {
    return ui_default_host()->picture_dispatch(out, vbvrt_native_state(self));
}
#endif

const VbaNativeState vbv_native_vb_stdpicture_state = {
    .size = sizeof(VbaUiPicture), .align = _Alignof(VbaUiPicture), .dispose = picture_dispose,
#ifdef _WIN32
    .export_dispatch = picture_export_dispatch,
#endif
    .vb6_type_name = {.length = 7, .data = u"Picture"},
};

int32_t vbv_native_vb_stdpicture_type_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    const VbaUiPicture *picture = picture_data(self);
    *out = picture->metafile ? picture->metafile : picture->bitmap_width ? 1 : picture->data ? 3 : 0;
    return 0;
}

int32_t vbv_native_vb_stdpicture_handle_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    VbaUiPicture *picture = vbvrt_native_state(self);
#ifdef _WIN32
    int32_t width, height;
    if (picture->metafile) return ui_metafile_values(picture, out, &width, &height);
#endif
    if (!picture->bitmap && !picture->data) {
        *out = 0;
        return 0;
    }
    const VbaUiHost *host = ui_default_host();
    if (!host->picture_handle) return 453;
    return host->picture_handle(picture, out);
}

/* Only bitmaps have a palette. The others raise the automation error E_FAIL. */
#define PICTURE_NO_PALETTE ((int32_t)UINT32_C(0x80004005))

int32_t vbv_native_vb_stdpicture_hpal_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    const VbaUiPicture *picture = vbvrt_native_state(self);
    if (!picture->bitmap_width) return PICTURE_NO_PALETTE;
    *out = (int32_t)(intptr_t)picture->palette;
    return 0;
}

int32_t vbv_native_vb_stdpicture_hpal_let(
    void *error, VbaObject *self, int32_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    VbaUiPicture *picture = vbvrt_native_state(self);
    if (!picture->bitmap_width) return PICTURE_NO_PALETTE;
    void *palette = (void *)(intptr_t)value;
    if (palette == picture->palette) return 0;
#ifdef _WIN32
    ui_picture_drop_palette(picture);
#endif
    picture->palette = palette; /* It still belongs to the program. */
    return 0;
}

/* In units of 0.01 mm at the 96 pixels per inch that VB6 assumes. */
static int32_t picture_himetric(int32_t pixels) {
    return (int32_t)(((int64_t)pixels * 2540 + 48) / 96);
}

int32_t vbv_native_vb_stdpicture_width_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    int32_t width, height;
#ifdef _WIN32
    const VbaUiPicture *picture = vbvrt_native_state(self);
    int32_t handle;
    if (picture->metafile) return ui_metafile_values(picture, &handle, out, &height);
#endif
    picture_pixels(vbvrt_native_state(self), &width, &height);
    *out = picture_himetric(width);
    return 0;
}

int32_t vbv_native_vb_stdpicture_height_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    int32_t width, height;
#ifdef _WIN32
    const VbaUiPicture *picture = vbvrt_native_state(self);
    int32_t handle;
    if (picture->metafile) return ui_metafile_values(picture, &handle, &width, out);
#endif
    picture_pixels(vbvrt_native_state(self), &width, &height);
    *out = picture_himetric(height);
    return 0;
}

int32_t vbv_native_vb_stdpicture_vambasloaddata_method(
    void *error, VbaObject *self, const VbaString *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    VbaUiPicture *picture = vbvrt_native_state(self);
    if (picture->data || picture->bitmap) return 5;
    uint32_t length = vbvrt_bstr_len(value->data);
    if (length < 12 || length % 2) return 380;
    uint8_t *bytes = malloc(length / 2);
    if (!bytes) return 7;
    for (uint32_t i = 0; i < length; i += 2) {
        int a = unhex(value->data[i]), b = unhex(value->data[i + 1]);
        if (a < 0 || b < 0) {
            free(bytes);
            return 380;
        }
        bytes[i / 2] = (uint8_t)(a * 16 + b);
    }
    VbaUiPicture candidate;
    int32_t status = ui_picture_read(&candidate, bytes, length / 2, NULL);
    free(bytes);
    if (status) return status == 481 ? 380 : status;
    vbv_object_clear(&picture->dispatch);
    *picture = candidate;
    return 0;
}

int32_t vbv_native_vb_stdpicture_vambasloadfile_method(
    void *error, VbaObject *self, const VbaString *path, int32_t size, int32_t depth,
    int32_t width, int32_t height, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    VbaUiPicture *picture = vbvrt_native_state(self);
    if (picture->data || picture->bitmap || size < 0 || size > 4 || depth < 0 || depth > 3) return 5;
    UiPictureChoice choice = {size, width, height};
    VbaUiPicture loaded;
    int32_t status = ui_picture_load(&loaded, path, &choice);
    if (status) return status;
    vbv_object_clear(&picture->dispatch);
    *picture = loaded;
    return 0;
}

int32_t vbv_native_vb_form_vambassiteowner_method(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    const VbaUiHost *host = ui_default_host();
    if (value && !form->site_owner && form->handle && host->window_resize_events) {
        host->window_resize_events(form->handle, resize_notify);
    }
    form->site_owner = vbvrt_object_owner(value);
    form->unloading = !form->site_owner;
    form->building_layout = value != NULL;
    return 0;
}

int32_t vbv_native_vb_form_vambasfinishlayout_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    UiForm *form = vbvrt_native_state(self);
    if (!form->site_owner) return 0;
    form->building_layout = 0;
    int32_t status = layout_current(form, NULL, NULL);
    for (UiControl *control = form->controls; control && !status; control = control->next) {
        if (control->kind != UI_PICTUREBOX || !control->state.autoredraw) continue;
        status = update_control(control, &control->state);
    }
    if (status) return status;
    return finish_resize(error, form, locale);
}

/* Resize is the first outgoing event of both designer form interfaces. */
int32_t vbv_native_vb_form_vambasraiseresize_method(
    void *error, VbaObject *self, VbaVariant *source, const VbaLocale *locale
) {
    UiForm *form = vbvrt_native_state(self);
    VbaVariant value;
    int32_t status = vbvrt_borrow(&value, source);
    if (status) return status;
    if (value.vt != V_DISPATCH) return 13;
    const VbaObjectView *view = vbvrt_object_view(value.value.pointer);
    if (!view || !view->contract->type || view->owner != form->site_owner) return 13;
    return vbv_raise_event(error, value.value.pointer, 1, NULL, locale);
}

/* The object with the designer file of a sited control. */
static VbaObject *control_owner(const UiControl *control) {
    return control->designer ? control->designer : control->form->site_owner;
}

static int32_t site_form(UiForm **out, UiControl *control) {
    UiForm *form = control->form;
    if (!form || form->closed || control->designer_gone) return 398;
    /* A UserControl can use its designer children during Terminate. */
    VbaObject *owner = control_owner(control);
    if (!owner || (owner->flags & 4)) return 398;
    *out = form;
    return 0;
}

/* The extender is also VB6's reference to an element of a UserControl array.
   It outlives the control: a missing extender has a type, but no surface. */
enum { EXTENDER_SITED, EXTENDER_MISSING, EXTENDER_DETACHED };

typedef struct {
    VbaObject *surface;
    const VbaObjectType *control_type;
    int status;
    int indexed;
    int16_t index;
} UiControlExtender;

static const VbaObjectType *extender_type(VbaObject *self) {
    UiControlExtender *state = vbvrt_native_state(self);
    return state->control_type;
}

static VbaObject *extender_target(VbaObject *self) {
    UiControlExtender *state = vbvrt_native_state(self);
    if (!state->surface) return NULL;
    UiControl *control = vbvrt_native_state(state->surface);
    UiForm *form;
    if (site_form(&form, control) || control->site_extender != self) return NULL;
    return control->site_control;
}

static int32_t extender_error(VbaObject *self) {
    UiControlExtender *state = vbvrt_native_state(self);
    if (state->status == EXTENDER_MISSING) return missing_element(state->index);
    return state->status == EXTENDER_DETACHED ? 438 : 0;
}

static void extender_dispose(VbaObject *self) {
    UiControlExtender *state = vbvrt_native_state(self);
    vbv_object_clear(&state->surface);
}

const VbaNativeState vbv_native_vb_vbcontrolextender_state = {
    .size = sizeof(UiControlExtender),
    .align = _Alignof(UiControlExtender),
    .dispose = extender_dispose,
    .projection = &(const VbaObjectProjection){
        .type = extender_type, .target = extender_target, .error = extender_error
    },
};

int32_t vbv_native_vb_vbcontrolextender_vambascheck_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return extender_error(self);
}

int32_t vbv_native_vb_vbcontrolextender_vambasindex_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControlExtender *state = vbvrt_native_state(self);
    *out = state->indexed ? state->index : -1;
    return 0;
}

int32_t vbv_native_vb_vbcontrolextender_vambasusemissing_method(
    void *error, VbaObject *self, VbaObject *sibling, int16_t index, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    int32_t status = check(sibling, &vbv_native_vb_vbcontrolextender_state);
    if (status) return status;
    UiControlExtender *from = vbvrt_native_state(sibling);
    UiControlExtender *state = vbvrt_native_state(self);
    if (state->surface) return 5;
    state->control_type = from->control_type;
    state->status = EXTENDER_MISSING;
    state->indexed = 1;
    state->index = index;
    return 0;
}

int32_t vbv_native_vb_vbcontrolextender_vambasunsite_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControlExtender *state = vbvrt_native_state(self);
    state->status = state->indexed ? EXTENDER_MISSING : EXTENDER_DETACHED;
    UiControl *control = state->surface ? vbvrt_native_state(state->surface) : NULL;
    if (control && control->site_extender == self) {
        control->site_control = NULL;
        control->site_extender = NULL;
    }
    vbv_object_clear(&state->surface);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambassitecontrol_method(
    void *error, VbaObject *self, VbaObject *instance, VbaObject *extender,
    int16_t alignable, int16_t can_focus, int16_t has_dc, int16_t handles_paint,
    int16_t default_cancel, int16_t container, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    instance = vbvrt_object_owner(instance);
    extender = vbvrt_object_owner(extender);
    status = check(extender, &vbv_native_vb_vbcontrolextender_state);
    if (status) return status;
    if (!vbvrt_object_native(instance)) return 13;
    const VbaUiHost *host = ui_default_host();
    if (control->handle && host->window_classic_site) {
        status = host->window_classic_site(control->handle, control->drag_mode, classic_target_event, control);
        if (status) return status;
    }
    UiControlExtender *state = vbvrt_native_state(extender);
    VbaObject *previous = state->surface;
    vbv_object_retain(self);
    state->surface = self;
    state->status = EXTENDER_SITED;
    state->indexed = control->index >= 0;
    state->index = control->index;
    state->control_type = instance->type;
    control->site_control = instance;
    control->site_extender = extender;
    control->site_container = container != 0;
    vbv_object_clear(&previous);
    control->alignable = alignable != 0;
    control->site_can_focus = can_focus != 0;
    control->site_has_dc = has_dc != 0;
    control->site_handles_paint = handles_paint != 0;
    control->site_default_cancel = default_cancel != 0;
    control->events_frozen = 1;
    if (control->handle) return configure_site_window(host, control);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasforwardfocus_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    control->site_forward_focus = 1;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasnoclipcontrols_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    const VbaUiHost *host = ui_default_host();
    control->site_unclipped = 1;
    if (control->handle && host->window_clip_children) host->window_clip_children(control->handle, 0);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambaskeypreview_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    control->site_key_preview = value != 0;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambashitbehavior_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    control->site_hit_behavior = value;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambaspalettemode_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    control->site_palette_mode = value;
    apply_site_palette(ui_default_host(), control);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambaspalette_set(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    VbaObject *picture = vbvrt_object_owner(value);
    if (picture && !picture_data(picture)) {
#ifdef _WIN32
        int32_t error = ui_picture_data(NULL, value, CF_PALETTE);
        if (error) return error == 461 ? 481 : error;
#else
        return 453;
#endif
    }
    VbaObject *previous = control->site_palette;
    vbv_object_retain(picture);
    control->site_palette = picture;
    apply_site_palette(ui_default_host(), control);
    vbv_object_clear(&previous);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasclipbehavior_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    int32_t status = apply_site_mask(control, value, control->site_mask_color, control->site_mask_picture);
    if (status) return status;
    control->site_clip_behavior = value;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasmaskcolor_let(
    void *error, VbaObject *self, int32_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    int32_t status = apply_site_mask(control, control->site_clip_behavior, value, control->site_mask_picture);
    if (status) return status;
    control->site_mask_color = value;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasmaskpicture_set(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    VbaObject *picture = vbvrt_object_owner(value);
    const VbaUiPicture *local = picture_data(picture);
    if (local && !local->bitmap_width && (local->data || local->metafile)) return 481;
    if (picture && !local) {
#ifdef _WIN32
        int32_t error = ui_picture_data(NULL, value, CF_BITMAP);
        if (error) return error == 461 ? 481 : error;
#else
        return 453;
#endif
    }
    int32_t status = apply_site_mask(control, control->site_clip_behavior, control->site_mask_color, picture);
    if (status) return status;
    picture_store(&control->site_mask_picture, picture);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasenablehittest_method(
    void *error, VbaObject *self, int16_t windowless, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    const VbaUiHost *host = ui_default_host();
    control->site_hit_test = 1;
    control->site_windowless = windowless != 0;
    if (control->handle && host->window_hit_test) {
        host->window_hit_test(control->handle, site_hit_test, control, control->site_windowless);
    }
    return 0;
}

int32_t vbv_native_vb_picturebox_vambassetfocus_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    if (!control->site_can_focus) return 438;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_set_focus) return 453;
    status = realize(form);
    if (status) return status;
    VbaObject *owner = form->self;
    vbv_object_retain(owner);
    status = host->window_set_focus(control->handle);
    int32_t event_status = ui_take_error(error, form);
    vbv_object_clear(&owner);
    return event_status ? event_status : status;
}

static int32_t control_set_focus(VbaObject *self) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (!control->form) return 91;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_set_focus) return 453;
    status = realize(control->form);
    if (status) return status;
    return host->window_set_focus(control->handle);
}

int32_t vbv_native_vb_picturebox_setfocus_method(void *error, VbaObject *self, const VbaLocale *locale) {
    (void)error;
    (void)locale;
    return control_set_focus(self);
}

static int32_t control_tabstop_get(int16_t *out, VbaObject *self) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->tab_stop ? -1 : 0;
    return 0;
}

static int32_t control_tabstop_let(VbaObject *self, int16_t value) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    control->tab_stop = value != 0;
    const VbaUiHost *host = ui_default_host();
    if (control->handle && host->window_tab_stop) host->window_tab_stop(control->handle, control->tab_stop);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambassettabstop_method(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    control->tab_stop = value != 0;
    const VbaUiHost *host = ui_default_host();
    if (control->site_control && control->handle && host->window_tab_stop) {
        host->window_tab_stop(control->handle, control->site_can_focus && control->tab_stop);
    }
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasalign_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    if (!control->alignable) return 438;
    *out = control->state.align;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasalign_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    if (!control->alignable) return 438;
    if (value < ALIGN_NONE || value > ALIGN_RIGHT) return 380;
    if (control->parent || control->state.align == value) return 0;
    ControlState state = control->state;
    state.align = value;
    return change_site_geometry(error, control, &state, locale);
}

int32_t vbv_native_vb_data_align_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->state.align;
    return 0;
}

int32_t vbv_native_vb_data_align_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (value < ALIGN_NONE || value > ALIGN_RIGHT) return 380;
    if (!control->form) return 91;
    if (control->parent || control->state.align == value) return 0;
    ControlState state = control->state;
    state.align = value;
    return change_site_geometry(error, control, &state, locale);
}

int32_t vbv_native_vb_picturebox_vambasmove_method(
    void *error, VbaObject *self, float left, float top, float width, float height,
    int16_t count, const VbaLocale *locale
) {
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    const float values[] = {left, top, width, height};
    if (move_invalid(values, count)) return 5;
    ControlState state = control->state;
    for (int16_t field = 0; field < count; field++) {
        float twips = ui_container_twips(control, values[field], field);
        status = place_bound(bound_field(&state.bounds, field), field, twips);
        if (status) return status;
    }
    enforce_minimum(control, &state.bounds);
    return change_site_geometry(error, control, &state, locale);
}

int32_t vbv_native_vb_picturebox_vambasgetbound_method(
    void *error, float *out, VbaObject *self, int16_t field, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    if (field < 0 || field > 3) return 380;
    return control_bound_get(out, self, field);
}

/* A UserControl's own Width and Height are twips, whatever the container uses. */
int32_t vbv_native_vb_picturebox_vambastwips_method(
    void *error, int32_t *out, VbaObject *self, int16_t field, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (field < 0 || field > 3) return 380;
    *out = *bound_field(&control->state.bounds, field);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambassetbound_method(
    void *error, VbaObject *self, int16_t field, float value, int16_t in_twips, const VbaLocale *locale
) {
    if (field < 0 || field > 3) return 380;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    if (!in_twips) value = ui_container_twips(control, value, field);
    ControlState state = control->state;
    status = place_bound(bound_field(&state.bounds, field), field, value);
    if (status) return status;
    enforce_minimum(control, &state.bounds);
    return change_site_geometry(error, control, &state, locale);
}

int32_t vbv_native_vb_picturebox_vambassetvisible_method(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    ControlState state = control->state;
    state.visible = value != 0;
    status = change_site_geometry(error, control, &state, locale);
    if (status) return status;
    if (value) post_show(control);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambashideruntime_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    control->invisible_at_runtime = 1;
    return update_control(control, &control->state);
}

int32_t vbv_native_vb_picturebox_vambassizesite_method(
    void *error, VbaObject *self, float width, float height, const VbaLocale *locale
) {
    if (!(width >= 0 && width <= 15000000) || !(height >= 0 && height <= 15000000)) return 5;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    ControlState state = control->state;
    state.bounds.width = (int32_t)vbvrt_round_to_even(width);
    state.bounds.height = (int32_t)vbvrt_round_to_even(height);
    state.site_extent_known = 1;
    return change_site_geometry(error, control, &state, locale);
}

int32_t vbv_native_vb_picturebox_vambasresizesiteaxis_method(
    void *error, VbaObject *self, int16_t vertical, float value, const VbaLocale *locale
) {
    if (!(value >= 0 && value <= 15000000)) return 380;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;

    ControlState state = control->state;
    int docked = participates_in_layout(control, &state) && !form->building_layout;
    if (!state.site_extent_known && !docked) {
        state.bounds.width = 0;
        state.bounds.height = 0;
    }
    state.site_extent_known = 1;

    // VB6 rounds the requested OLE extent in HIMETRIC before converting to
    // pixels. See llvm/audits/vbccr/2026-12-23-vb6-usercontrol-size.
    double himetric = floor(value * (2540.0 / 1440.0) + 0.5);
    int32_t twips = (int32_t)floor(himetric * (96.0 / 2540.0) + 0.5) * 15;
    if (vertical) state.bounds.height = twips;
    else state.bounds.width = twips;

    // The site reports the requested size before a docking constraint can
    // restore the container-controlled dimension.
    int cross_axis = vertical ? state.align >= ALIGN_LEFT : state.align <= ALIGN_BOTTOM;
    if (!docked || !cross_axis) return change_site_geometry(error, control, &state, locale);
    VbaObject *owner = form->self;
    vbv_object_retain(owner);
    status = commit_geometry(control, &state);
    if (!status) {
        status = finish_resize(error, form, locale);
        if (!form->closed) {
            int32_t layout = layout_current(form, NULL, NULL);
            if (!status) status = layout ? layout : finish_resize(error, form, locale);
        }
    }
    vbv_object_clear(&owner);
    return status;
}

int32_t vbv_native_vb_picturebox_vambasclearsite_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    if (!control->paint_dc && !control->site_has_dc) return 390;
    return vbv_native_vb_picturebox_cls_method(error, self, locale);
}

int32_t vbv_native_vb_picturebox_cls_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    UiForm *form = control->form;
    if (!form) return 91;
    const VbaUiHost *host = ui_default_host();
    if (!host->picturebox_clear) return vbv_native_vb_picturebox_refresh_method(error, self, locale);
    status = realize(form);
    if (status) return status;
    status = host->picturebox_clear(control->handle, control->paint_dc);
    if (status) return status;
    return ui_drawing_home(&control->drawing);
}

int32_t vbv_native_vb_picturebox_vambasemptysitepicture_method(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    const VbaUiHost *host = ui_default_host();
    if (host->picture_empty) return host->picture_empty(out);
    *out = NULL;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambastooltiptext_get(
    void *error, VbaString *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    return vbvrt_string_copy_construct(out, &control->site_tooltip);
}

int32_t vbv_native_vb_picturebox_vambastooltiptext_let(
    void *error, VbaObject *self, const VbaString *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    uint32_t length = vbvrt_bstr_len(value->data);
    for (uint32_t i = 0; i < length; i++) {
        if (!value->data[i]) return 5;
    }
    VbaString next = {0};
    status = vbvrt_string_copy_construct(&next, value);
    if (status) return status;
    const VbaUiHost *host = ui_default_host();
    if (control->handle && host->window_tooltip) {
        status = host->window_tooltip(control->handle, &next);
        if (status) {
            vbvrt_string_drop(next);
            return status;
        }
    }
    vbvrt_string_drop(control->site_tooltip);
    control->site_tooltip = next;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambashelpcontextid_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    *out = control->site_help_context;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambashelpcontextid_let(
    void *error, VbaObject *self, int32_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status || control->site_help_context == value) return status;
    const VbaUiHost *host = ui_default_host();
    if (control->handle && host->window_help_context) {
        status = host->window_help_context(control->handle, value);
        if (status) return status;
    }
    control->site_help_context = value;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambassupportsrighttoleft_method(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form;
    int32_t status = site_form(&form, vbvrt_native_state(self));
    if (status) return status;
    const VbaUiHost *host = ui_default_host();
    *out = host->right_to_left_enabled && host->right_to_left_enabled() ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasoledropmode_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    *out = control->ole_drop_mode;
    return 0;
}

static int32_t set_ole_drop_mode(UiControl *control, int16_t value) {
    if (value == control->ole_drop_mode) return 0;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_ole_target) return 453;
    if (control->handle) {
        int32_t status = host->window_ole_target(control->handle, value ? ole_target_event : NULL, control);
        if (status) return status;
    }
    control->ole_drop_mode = value;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasoledropmode_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    if (value != 0 && value != 1) return 380;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    return set_ole_drop_mode(control, value);
}

const VbaNativeState vbv_native_vb_vambasolesite_state = {.align = 1};

static int32_t attach_ole_site(UiControl *control, VbaObject *site) {
    return control->ole_site ? 0 : vbv_object_store(&control->ole_site, site);
}

int32_t vbv_native_vb_vambasolesite_vambasmode_method(
    void *error, int16_t *out, VbaObject *self, VbaObject *object, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(vbvrt_object_owner(object), &control);
    if (status) return status;
    *out = control->ole_drop_mode;
    return 0;
}

/* Which controls know the automatic mode: llvm/audits/data-object/2026-12-25-vb6-wine. */
int32_t vbv_native_vb_vambasolesite_vambassetmode_method(
    void *error, VbaObject *self, VbaObject *object, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(vbvrt_object_owner(object), &control);
    if (status) return status;
    int automatic = control->kind == UI_PICTUREBOX || control->kind == UI_TEXT || control->kind == UI_IMAGE;
    if (value < 0 || value > 1 + automatic) return 380;
    status = attach_ole_site(control, self);
    if (status) return status;
    return set_ole_drop_mode(control, value);
}

int32_t vbv_native_vb_vambasolesite_vambasdragmode_method(
    void *error, int16_t *out, VbaObject *self, VbaObject *object, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(vbvrt_object_owner(object), &control);
    if (status) return status;
    *out = control->ole_drag_mode;
    return 0;
}

int32_t vbv_native_vb_vambasolesite_vambassetdragmode_method(
    void *error, VbaObject *self, VbaObject *object, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(vbvrt_object_owner(object), &control);
    if (status) return status;
    if (value && !ui_default_host()->window_ole_drag) return 453;
    status = attach_ole_site(control, self);
    if (status) return status;
    control->ole_drag_mode = value;
    return 0;
}

int32_t vbv_native_vb_vambasolesite_vambasposition_method(
    void *error, int32_t *out, VbaObject *self, VbaObject *object, float x, float y,
    const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(vbvrt_object_owner(object), &control);
    if (status) return status;
    const VbaUiStandardHost *host = ui_default_host()->standard;
    if (!host || !host->position || !control->standard || !control->handle) return 453;
    int32_t position = host->position(control->handle, ui_pixels(x), ui_pixels(y));
    *out = position < 0 ? 0 : position;
    return 0;
}

static int32_t drag_data(void *error, int32_t *out, UiControl *control, VbaObject *data, int32_t allowed) {
    if (allowed & ~7) return 380;
    UiForm *form = control->form;
    if (!form || form->closed) return 91;
    if (control->ole_dragging) return 5;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_ole_drag) return 453;
    int32_t status = realize(form);
    if (status) return status;
    int32_t effect = 0;
    control->ole_dragging = 1;
    status = host->window_ole_drag(&effect, control->handle, data, allowed, ole_feedback_event, control);
    control->ole_dragging = 0;
    if (status) return status;
    status = ui_take_error(error, form);
    if (status) return status;
    *out = effect;
    return 0;
}

int32_t vbv_native_vb_vambasolesite_vambasdrag_method(
    void *error, int16_t *out, VbaObject *self, VbaObject *object, VbaObject *data,
    int32_t allowed, int32_t *effect, const VbaLocale *locale
) {
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(vbvrt_object_owner(object), &control);
    if (status) return status;
    data = vbvrt_object_owner(data);
    status = check(data, &vbv_native_vb_dataobject_state);
    if (status) return status;
    *out = 0;
    if (!allowed || !ui_ole_has_data(data)) return 0;
    status = attach_ole_site(control, self);
    if (!status) status = drag_data(error, effect, control, data, allowed);
    if (status) return status;
    *out = -1;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasoledrag_method(
    void *error, int32_t *out, VbaObject *self, VbaObject *data, int32_t allowed,
    const VbaLocale *locale
) {
    (void)locale;
    data = vbvrt_object_owner(data);
    int32_t status = check(data, &vbv_native_vb_dataobject_state);
    if (status) return status;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    status = site_form(&form, control);
    if (status) return status;
    return drag_data(error, out, control, data, allowed);
}

int32_t vbv_native_vb_picturebox_vambasdragmode_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    *out = control->drag_mode;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasdragmode_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    if (value != 0 && value != 1) return 380;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status || value == control->drag_mode) return status;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_classic_site) return 453;
    if (control->handle) {
        status = host->window_classic_site(control->handle, value, classic_target_event, control);
        if (status) return status;
    }
    control->drag_mode = value;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasdragicon_get(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    object_get(out, control->drag_icon);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasdragicon_set(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status || value == control->drag_icon) return status;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_classic_icon) return 453;
    status = realize(form);
    if (status) return status;
    VbaObject *owner = vbvrt_object_owner(value);
    int local = owner && !check(owner, &vbv_native_vb_stdpicture_state);
    status = host->window_classic_icon(control->handle, local ? picture_data(owner) : NULL, local ? NULL : value);
    if (status) return status;
    return vbv_object_store(&control->drag_icon, value);
}

int32_t vbv_native_vb_picturebox_vambasdrag_method(
    void *error, VbaObject *self, int16_t action, const VbaLocale *locale
) {
    (void)locale;
    if (action < 0 || action > 2) return 5;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_classic_drag) return 453;
    if (action != 1 && !control->handle) return 0;
    status = realize(form);
    if (status) return status;
    status = host->window_classic_drag(control->handle, action);
    if (status) return status;
    return ui_take_error(error, form);
}

int32_t vbv_native_vb_picturebox_vambasparent_get(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form;
    UiControl *control = vbvrt_native_state(self);
    int32_t status = site_form(&form, control);
    if (status) return status;
    object_get(out, control_owner(control));
    return 0;
}

int32_t vbv_native_vb_picturebox_vambascontainerscalemode_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    *out = control_container_scale(control).mode;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambascontainerhwnd_get(
    void *error, intptr_t *out, VbaObject *self, const VbaLocale *locale
) {
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    if (control->parent) return control_hwnd(out, control->parent->self);
    return vbv_native_vb_form_hwnd_get(error, out, form->self, locale);
}

int32_t vbv_native_vb_picturebox_vambasbackcolor_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->back_color;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasambientbackcolor_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    const UiControl *source = ambient_source(control);
    *out = source ? source->back_color : form->back_color;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambaslocaleid_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    *out = locale->lcid ? (int32_t)locale->lcid : 1033;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasambientforecolor_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    const UiControl *source = ambient_source(control);
    *out = source ? source->fore_color : form->fore_color;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasownerfont_get(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    const UiControl *source = ambient_source(control);
    object_get(out, source ? source->site_font : form->font);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasdisplayasdefault_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    *out = effective_default(form) == control ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasaccesskeys_get(
    void *error, VbaString *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    return vbvrt_string_copy_construct(out, &control->access_keys);
}

int32_t vbv_native_vb_picturebox_vambasaccesskeys_let(
    void *error, VbaObject *self, const VbaString *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    VbaString copy;
    int32_t status = vbvrt_string_copy_construct(&copy, value);
    if (status) return status;
    vbvrt_string_drop(control->access_keys);
    control->access_keys = copy;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambaseventsfrozen_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    *out = control->events_frozen ? -1 : 0;
    return 0;
}

static int32_t notify_default(void *error, UiControl *control, const VbaLocale *locale) {
    if (!control || !control->site_control || control->events_frozen) return 0;
    return raise_ambient_changed(error, control, VBA_STATIC_STRING("DisplayAsDefault"), locale);
}

int32_t vbv_native_vb_picturebox_vambascontrolloaded_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    control->events_frozen = 0;
    post_show(control);
    if (effective_default(form) == control) return notify_default(error, control, locale);
    return 0;
}

static int32_t site_command_button(UiForm **out, UiControl *control) {
    int32_t status = site_form(out, control);
    if (status) return status;
    return control->site_default_cancel ? 0 : 438;
}

int32_t vbv_native_vb_picturebox_vambasdefault_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_command_button(&form, control);
    if (status) return status;
    *out = form->default_control == control ? -1 : 0;
    return 0;
}

static int32_t set_default(
    void *error, UiForm *form, UiControl *control, int16_t value, const VbaLocale *locale
) {
    if ((form->default_control == control) == (value != 0)) return 0;
    UiControl *previous = effective_default(form);
    form->default_control = value ? control : NULL;
    UiControl *next = effective_default(form);
    if (next == previous) return 0;
    VbaObject *keep_next = next ? next->self : NULL;
    vbv_object_retain(keep_next);
    int32_t status = notify_default(error, previous, locale);
    if (!status && effective_default(form) == next) status = notify_default(error, next, locale);
    vbv_object_clear(&keep_next);
    return status;
}

int32_t vbv_native_vb_picturebox_vambasdefault_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_command_button(&form, control);
    if (status) return status;
    return set_default(error, form, control, value, locale);
}

static int32_t button_form(UiForm **out, UiControl **button, VbaObject *self) {
    int32_t status = ui_control_state(self, button);
    if (status) return status;
    *out = (*button)->form;
    return *out ? 0 : 91;
}

int32_t vbv_native_vb_commandbutton_default_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form;
    UiControl *button;
    int32_t status = button_form(&form, &button, self);
    if (status) return status;
    *out = form->default_control == button ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_commandbutton_default_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    UiForm *form;
    UiControl *button;
    int32_t status = button_form(&form, &button, self);
    if (status) return status;
    return set_default(error, form, button, value, locale);
}

int32_t vbv_native_vb_commandbutton_cancel_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form;
    UiControl *button;
    int32_t status = button_form(&form, &button, self);
    if (status) return status;
    *out = form->cancel_control == button ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_commandbutton_cancel_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form;
    UiControl *button;
    int32_t status = button_form(&form, &button, self);
    if (status) return status;
    if (value) form->cancel_control = button;
    else if (form->cancel_control == button) form->cancel_control = NULL;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambascancel_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_command_button(&form, control);
    if (status) return status;
    *out = form->cancel_control == control ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambascancel_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_command_button(&form, control);
    if (status) return status;
    if (value) form->cancel_control = control;
    else if (form->cancel_control == control) form->cancel_control = NULL;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasbackstyle_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    *out = control->back_style;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasbackstyle_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    if (value < 0 || value > 2) return 380;
    UiControl *control = vbvrt_native_state(self);
    const VbaUiHost *host = ui_default_host();
    if (!host->window_transparent) return 453;
    if (control->handle) host->window_transparent(control->handle, value != 1);
    control->back_style = value;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasdrawingfont_get(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    object_get(out, control->site_font);
    return 0;
}

int32_t vbv_native_vb_picturebox_vambasdrawingfont_set(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    UiControl *control = vbvrt_native_state(self);
    int32_t status = apply_drawing_font(control, control->paint_dc, value);
    if (status) return status;
    if (control->site_control) {
        status = watch_font(&control->site_font_link, value, site_font_changed, control);
        if (status) return status;
    }
    int replaced = control->site_font != NULL; /* The first one is the default font. */
    picture_store(&control->site_font, value);
    return replaced ? notify_constituents(error, control, VBA_STATIC_STRING("Font"), locale) : 0;
}

int32_t vbv_native_vb_picturebox_vambasbackcolor_let(
    void *error, VbaObject *self, int32_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (control->form && control->form->closed) return 91;
    const VbaUiHost *host = ui_default_host();
    if (!host->picturebox_back_color) return 453;
    status = host->picturebox_back_color(control->handle, value);
    if (status) return status;
    if (control->back_color == value) return 0;
    control->back_color = value;
    return notify_constituents(error, control, VBA_STATIC_STRING("BackColor"), locale);
}

static VbaObject *container_object(UiForm *form, UiControl *parent) {
    if (!parent) return form->site_owner ? form->site_owner : form->self;
    return parent->site_extender ? parent->site_extender : parent->self;
}

static VbaObject *control_container(const UiControl *control) {
    return is_constituent(control) ? control->designer : container_object(control->form, control->parent);
}

static int32_t container_resolve(UiControl **out, UiForm *form, VbaObject *designer, VbaObject *value) {
    value = vbvrt_object_owner(value);
    if (value && value == designer) {
        for (UiControl *surface = form->controls; surface; surface = surface->next) {
            if (surface->site_control != designer) continue;
            *out = surface;
            return 0;
        }
        return 425;
    }
    if (value && (value == form->site_owner || value == form->self)) {
        *out = NULL;
        return 0;
    }

    UiControl *parent;
    if (!check(value, &vbv_native_vb_vbcontrolextender_state)) {
        int32_t status = extender_error(value);
        if (status) return status;
        UiControlExtender *state = vbvrt_native_state(value);
        if (!state->surface) return 425;
        parent = vbvrt_native_state(state->surface);
        if (parent->site_extender != value || !parent->site_container) return 425;
        /* A UserControl's own controls name it by Me, not by its extender. */
        if (designer && parent->site_control == designer) return 425;
    } else {
        if (check(value, &vbv_native_vb_picturebox_state) && check(value, &vbv_native_vb_frame_state)) {
            return 425;
        }
        int32_t status = ui_control_state(value, &parent);
        if (status) return status;
        if (parent->site_control) return 425;
    }
    if (parent->form != form || !parent->self || (parent->self->flags & 4)) return 425;
    *out = parent;
    return 0;
}

int32_t ui_container_get(VbaObject **out, VbaObject *root, VbaObject *surface) {
    UiForm *form = vbvrt_native_state(root);
    if (form->closed) return 398;
    UiControl *parent = surface ? vbvrt_native_state(surface) : NULL;
    object_get(out, container_object(form, parent));
    return 0;
}

int32_t ui_container_resolve(VbaObject **out, VbaObject *root, VbaObject *value) {
    UiForm *form = vbvrt_native_state(root);
    if (form->closed) return 398;
    UiControl *parent;
    int32_t status = container_resolve(&parent, form, NULL, value);
    if (status) return status;
    *out = parent ? parent->self : NULL;
    return 0;
}

static int32_t control_container_set(
    void *error, UiControl *control, VbaObject *value, const VbaLocale *locale
) {
    UiForm *form = control->form;
    if (!form || form->closed) return 398;
    UiControl *parent;
    int32_t status = container_resolve(&parent, form, control->designer, value);
    if (status) return status;
    for (UiControl *ancestor = parent; ancestor; ancestor = ancestor->parent) {
        if (ancestor == control) return 425;
    }
    if (parent == control->parent) return 0;
    if (control->handle) {
        const VbaUiHost *host = ui_default_host();
        if (!host->control_reparent) return 453;
        if (parent) {
            status = realize_control(parent);
            if (status) return status;
        }
        status = host->control_reparent(
            control->handle, parent ? parent->handle : form->handle,
            ui_pixels(control->state.bounds.left), ui_pixels(control->state.bounds.top),
            control->kind == UI_PICTUREBOX || control->kind == UI_FRAME
        );
        if (status) return status;
    }
    VbaObject *previous = control->parent ? control->parent->self : NULL;
    if (parent) vbv_object_retain(parent->self);
    if (control->shape) ui_shapes_changed(control);
    control->parent = parent;
    apply_control_pointer(control);
    apply_child_pointers(control);
    control->layer = ++form->back_layer;
    if (control->shape) ui_shapes_changed(control);
    vbv_object_clear(&previous);
    if (!control->state.align) return 0;
    status = layout_current(form, NULL, NULL);
    if (status) return status;
    notify_resizes(form, locale);
    return ui_take_error(error, form);
}

static int32_t font_update(UiFont *font, VbaUiFont style) {
    for (UiControl *control = font->controls; control; control = control->font_next) {
        int32_t error = update_control_with_font(control, &control->state, &style);
        if (error) return error;
    }
    font->style = style;
    return 0;
}

static void foreign_font_changed(void *context) {
    UiFont *font = context;
    VbaUiFont style = {0};
    if (ui_default_host()->font_read(font->link, &style)) return;
    VbaString previous = font->style.name;
    int32_t error = font_update(font, style);
    vbvrt_string_drop(error ? style.name : previous);
}

/* An OLE font gets a new state for the control that shows it. */
static int32_t font_of_object(UiFont **out, VbaObject *object) {
    object = vbvrt_object_owner(object);
    if (check(object, &vbv_native_vb_stdfont_state) == 0) {
        *out = vbvrt_native_state(object);
        return 0;
    }
    const VbaUiHost *host = ui_default_host();
    if (!host->font_watch) return 13;
    UiFont *font = calloc(1, sizeof(*font));
    if (!font) return 7;
    int32_t status = host->font_watch(&font->link, &font->style, object, foreign_font_changed, font);
    if (status) {
        free(font);
        return status;
    }
    *out = font;
    return 0;
}

static int32_t bind_control_font(VbaObject *self, VbaObject *value) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    UiFont *font;
    status = font_of_object(&font, value);
    if (status) return status;
    status = update_control_with_font(control, &control->state, &font->style);
    if (status) {
        if (font->link) release_foreign_font(font);
        return status;
    }
    detach_font(control);
    control->font = font;
    control->font_next = font->controls;
    font->controls = control;
    return 0;
}

static int valid_pointer(int16_t value) {
    return (value >= 0 && value <= 15) || value == 99;
}

static int32_t control_color_let(VbaObject *self, int32_t value, int fore) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    int32_t colors[] = {control->back_color, control->fore_color};
    colors[fore] = value;
    status = show_colors(control, colors[0], colors[1]);
    if (status) return status;
    control->back_color = colors[0];
    control->fore_color = colors[1];
    control->colored = 1;
    return 0;
}

int32_t vbv_native_vb_frame_appearance_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->state.appearance;
    return 0;
}

/* VB6 also gives the frame the background of the new appearance. */
int32_t vbv_native_vb_frame_appearance_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    if (value != 0 && value != 1) return 380;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (control->state.appearance == value) return 0;
    ControlState state = control->state;
    state.appearance = value;
    status = update_control(control, &state);
    if (status) return status;
    control->state = state;
    return control_color_let(self, (int32_t)(value ? UINT32_C(0x8000000f) : UINT32_C(0x80000005)), 0);
}

int32_t ui_set_back_color(UiControl *control, int32_t value) {
    return control_color_let(control->self, value, 0);
}

static int32_t control_color_get(int32_t *out, VbaObject *self, int fore) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = fore ? control->fore_color : control->back_color;
    return 0;
}

static int32_t control_pointer_get(int16_t *out, VbaObject *self) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->pointer.value;
    return 0;
}

static int32_t control_pointer_let(VbaObject *self, int16_t value) {
    if (!valid_pointer(value)) return 380;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    control->pointer.value = value;
    apply_control_pointer(control);
    if (control->kind == UI_FRAME || control->kind == UI_PICTUREBOX) apply_child_pointers(control);
    return 0;
}

static int32_t control_mouse_icon(VbaObject **out, VbaObject *self) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    object_get(out, control->pointer.icon);
    return 0;
}

/* The caller keeps the previous icon alive until every affected window has
   switched away from its handle. */
static int32_t replace_mouse_icon(UiPointer *pointer, VbaObject *value, VbaObject **previous) {
    intptr_t foreign = 0;
    const VbaUiPicture *local = picture_data(value);
    if (local && local->bitmap_width) return 380;
    if (value && !local) {
        const VbaUiHost *host = ui_default_host();
        if (!host->cursor_handle) return 453;
        int32_t error = host->cursor_handle(&foreign, value);
        if (error) return error;
    }
    vbv_object_retain(value);
    *previous = pointer->icon;
    pointer->icon = value;
    pointer->foreign = foreign;
    return 0;
}

static int32_t control_mouse_icon_set(VbaObject *self, VbaObject *value) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    VbaObject *previous;
    status = replace_mouse_icon(&control->pointer, value, &previous);
    if (status) return status;
    apply_control_pointer(control);
    if (control->kind == UI_FRAME || control->kind == UI_PICTUREBOX) apply_child_pointers(control);
    vbv_object_clear(&previous);
    return 0;
}

int32_t vbv_native_vb_form_mousepointer_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    *out = form->pointer.value;
    return 0;
}

int32_t vbv_native_vb_form_mousepointer_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    if (!valid_pointer(value)) return 380;
    form->pointer.value = value;
    apply_form_pointer(form);
    return 0;
}

int32_t vbv_native_vb_form_vambasmouseicon_method(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    object_get(out, form->pointer.icon);
    return 0;
}

int32_t vbv_native_vb_form_mouseicon_set(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    VbaObject *previous;
    int32_t status = replace_mouse_icon(&form->pointer, value, &previous);
    if (status) return status;
    apply_form_pointer(form);
    vbv_object_clear(&previous);
    return 0;
}

static int32_t control_help_get(int32_t *out, VbaObject *self) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    *out = control->site_help_context;
    return 0;
}

static int32_t control_help_let(VbaObject *self, int32_t value) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status || control->site_help_context == value) return status;
    const VbaUiHost *host = ui_default_host();
    if (control->handle && host->window_help_context) {
        status = host->window_help_context(control->handle, value);
        if (status) return status;
    }
    control->site_help_context = value;
    return 0;
}

static int32_t control_zorder(VbaObject *self, int16_t position) {
    if (position != 0 && position != 1) return 5;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (!control->form) return 91;
    const VbaUiHost *host = ui_default_host();
    if (!host->window_zorder) return 453;
    status = realize(control->form);
    if (status) return status;
    UiForm *form = control->form;
    control->layer = position ? ++form->back_layer : --form->front_layer;
    if (control->shape) {
        ui_shapes_changed(control);
        return 0;
    }
    ui_shapes_cover(control);
    return host->window_zorder(control->handle, position == 0);
}

static int32_t control_refresh(void *error, VbaObject *self) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (!status) status = ui_files_refresh(error, control);
    if (status) return status;
    UiForm *form = control->form;
    if (!form) return 91;
    status = realize(form);
    if (status) return status;
    VbaObject *owner = form->self;
    vbv_object_retain(owner);
#ifdef _WIN32
    form->synchronous_events++;
#endif
    void *handle = control->handle;
    if (control->shape) handle = control->parent ? control->parent->handle : form->handle;
    status = ui_default_host()->window_refresh(handle);
#ifdef _WIN32
    form->synchronous_events--;
#endif
    int32_t event_status = ui_take_error(error, form);
    vbv_object_clear(&owner);
    return event_status ? event_status : status;
}

/* Class members that run the same code for each kind of control. */
#define CONTROL_GET(kind, name, type, read) \
int32_t vbv_native_vb_##kind##_##name##_get( \
    void *error, type *out, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return read; \
}
#define CONTROL_LET(kind, name, type, write) \
int32_t vbv_native_vb_##kind##_##name##_let( \
    void *error, VbaObject *self, type value, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return write; \
}
#define CONTROL_BOUND(kind, name, field) \
CONTROL_GET(kind, name, float, control_bound_get(out, self, field)) \
CONTROL_LET(kind, name, float, control_bound_let(error, self, field, value))

#define CONTROL_ENABLED(kind) \
CONTROL_GET(kind, enabled, int16_t, control_enabled_get(error, out, self)) \
CONTROL_LET(kind, enabled, int16_t, control_enabled_let(error, self, value))

#define CONTROL_VISIBLE(kind) \
CONTROL_GET(kind, visible, int16_t, control_visible_get(error, out, self)) \
CONTROL_LET(kind, visible, int16_t, control_visible_let(error, self, value))

#define CONTROL_CAPTION(kind) \
CONTROL_GET(kind, caption, VbaString, control_caption_get(error, out, self)) \
CONTROL_LET(kind, caption, const VbaString *, control_caption_let(error, self, value))

#define CONTROL_TOOLTIP(kind) \
CONTROL_GET(kind, tooltiptext, VbaString, control_tooltip_get(out, self)) \
CONTROL_LET(kind, tooltiptext, const VbaString *, control_tooltip_let(self, value))

#define CONTROL_TABINDEX(kind) \
CONTROL_GET(kind, tabindex, int16_t, control_tabindex_get(out, self)) \
CONTROL_LET(kind, tabindex, int16_t, control_tabindex_let(self, value))
#define CONTROL_VALIDATION(kind) \
CONTROL_GET(kind, causesvalidation, int16_t, control_causesvalidation_get(out, self)) \
CONTROL_LET(kind, causesvalidation, int16_t, control_causesvalidation_let(self, value))

#define CONTROL_HWND(kind) CONTROL_GET(kind, hwnd, intptr_t, control_hwnd(out, self))

#define CONTROL_BACK_COLOR(kind) \
CONTROL_GET(kind, backcolor, int32_t, control_color_get(out, self, 0)) \
CONTROL_LET(kind, backcolor, int32_t, control_color_let(self, value, 0))
#define CONTROL_COLORS(kind) \
CONTROL_BACK_COLOR(kind) \
CONTROL_GET(kind, forecolor, int32_t, control_color_get(out, self, 1)) \
CONTROL_LET(kind, forecolor, int32_t, control_color_let(self, value, 1))

#define CONTROL_HELP(kind) \
CONTROL_GET(kind, helpcontextid, int32_t, control_help_get(out, self)) \
CONTROL_LET(kind, helpcontextid, int32_t, control_help_let(self, value))

#define CONTROL_POINTER(kind) \
CONTROL_GET(kind, mousepointer, int16_t, control_pointer_get(out, self)) \
CONTROL_LET(kind, mousepointer, int16_t, control_pointer_let(self, value)) \
int32_t vbv_native_vb_##kind##_vambasmouseicon_method( \
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return control_mouse_icon(out, self); \
} \
int32_t vbv_native_vb_##kind##_mouseicon_set( \
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return control_mouse_icon_set(self, value); \
}

#define CONTROL_FOCUS(kind) \
CONTROL_GET(kind, tabstop, int16_t, control_tabstop_get(out, self)) \
CONTROL_LET(kind, tabstop, int16_t, control_tabstop_let(self, value)) \
int32_t vbv_native_vb_##kind##_setfocus_method(void *error, VbaObject *self, const VbaLocale *locale) { \
    (void)error; \
    (void)locale; \
    return control_set_focus(self); \
}

#define CONTROL_REFRESH(kind) \
int32_t vbv_native_vb_##kind##_refresh_method( \
    void *error, VbaObject *self, const VbaLocale *locale \
) { \
    (void)locale; \
    return control_refresh(error, self); \
} \
CONTROL_ZORDER(kind)

#define CONTROL_ZORDER(kind) \
int32_t vbv_native_vb_##kind##_zorder_method( \
    void *error, VbaObject *self, int16_t position, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return control_zorder(self, position); \
}

#define CONTROL_FONT(kind) \
int32_t vbv_native_vb_##kind##_vambasbindfont_method( \
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return bind_control_font(self, value); \
}

#define CONTROL_BOUNDS(kind) \
CONTROL_BOUND(kind, left, 0) \
CONTROL_BOUND(kind, top, 1) \
CONTROL_BOUND(kind, width, 2) \
CONTROL_BOUND(kind, height, 3) \
int32_t vbv_native_vb_##kind##_vambasplace_method( \
    void *error, VbaObject *self, float left, float top, float width, float height, \
    int16_t count, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    float values[] = {left, top, width, height}; \
    return control_move(error, self, values, count); \
} \
int32_t vbv_native_vb_##kind##_vambasloadbound_method( \
    void *error, VbaObject *self, int16_t field, float twips, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return control_load_bound(self, field, twips); \
}

#define CONTROL_CONTAINER(kind) \
int32_t vbv_native_vb_##kind##_container_get( \
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiControl *control; \
    int32_t status = ui_control_state(self, &control); \
    if (status) return status; \
    UiForm *form = control->form; \
    if (!form || form->closed) return 398; \
    object_get(out, control_container(control)); \
    return 0; \
} \
int32_t vbv_native_vb_##kind##_container_set( \
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale \
) { \
    UiControl *control; \
    int32_t status = ui_control_state(self, &control); \
    if (status) return status; \
    return control_container_set(error, control, value, locale); \
}

#define CONTROL_PARENT(kind) \
int32_t vbv_native_vb_##kind##_parent_get( \
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiControl *control; \
    int32_t status = ui_control_state(self, &control); \
    if (status) return status; \
    UiForm *form; \
    status = site_form(&form, control); \
    if (status) return status; \
    object_get(out, control_owner(control)); \
    return 0; \
}

CONTROL_PARENT(commandbutton)
CONTROL_PARENT(label)
CONTROL_PARENT(image)
CONTROL_PARENT(picturebox)
CONTROL_PARENT(frame)
CONTROL_PARENT(timer)
CONTROL_PARENT(textbox)
CONTROL_PARENT(checkbox)
CONTROL_PARENT(optionbutton)
CONTROL_PARENT(combobox)
CONTROL_PARENT(listbox)
CONTROL_PARENT(hscrollbar)
CONTROL_PARENT(vscrollbar)
CONTROL_PARENT(drivelistbox)
CONTROL_PARENT(dirlistbox)
CONTROL_PARENT(filelistbox)
CONTROL_PARENT(data)
CONTROL_PARENT(ole)
CONTROL_PARENT(line)
CONTROL_PARENT(shape)
#undef CONTROL_PARENT

CONTROL_CONTAINER(commandbutton)
CONTROL_CONTAINER(label)
CONTROL_CONTAINER(image)
CONTROL_CONTAINER(picturebox)
CONTROL_CONTAINER(frame)
CONTROL_CONTAINER(textbox)
CONTROL_CONTAINER(checkbox)
CONTROL_CONTAINER(optionbutton)
CONTROL_CONTAINER(combobox)
CONTROL_CONTAINER(listbox)
CONTROL_CONTAINER(hscrollbar)
CONTROL_CONTAINER(vscrollbar)
CONTROL_CONTAINER(drivelistbox)
CONTROL_CONTAINER(dirlistbox)
CONTROL_CONTAINER(filelistbox)
CONTROL_CONTAINER(data)
CONTROL_CONTAINER(ole)
CONTROL_CONTAINER(line)
CONTROL_CONTAINER(shape)
#undef CONTROL_CONTAINER

/* Every standard control has the first set, and all but the scroll bars the second. */
#define STANDARD_MEMBERS(kind) \
CONTROL_VISIBLE(kind) CONTROL_ENABLED(kind) CONTROL_BOUNDS(kind) CONTROL_TABINDEX(kind) \
CONTROL_VALIDATION(kind) CONTROL_HWND(kind) CONTROL_POINTER(kind) CONTROL_REFRESH(kind) \
CONTROL_HELP(kind) CONTROL_FOCUS(kind)
#define STANDARD_TEXT_MEMBERS(kind) CONTROL_TOOLTIP(kind) CONTROL_FONT(kind) CONTROL_COLORS(kind)

CONTROL_VISIBLE(commandbutton)
CONTROL_VISIBLE(label)
CONTROL_VISIBLE(image)
CONTROL_VISIBLE(line)
CONTROL_VISIBLE(shape)
CONTROL_VISIBLE(picturebox)
CONTROL_VISIBLE(frame)
CONTROL_ENABLED(commandbutton)
CONTROL_ENABLED(label)
CONTROL_ENABLED(image)
CONTROL_ENABLED(picturebox)
CONTROL_ENABLED(frame)
CONTROL_BOUNDS(commandbutton)
CONTROL_BOUNDS(label)
CONTROL_BOUNDS(image)
CONTROL_BOUNDS(shape)
CONTROL_BOUNDS(picturebox)
CONTROL_BOUNDS(frame)
CONTROL_TOOLTIP(commandbutton)
CONTROL_TOOLTIP(label)
CONTROL_TOOLTIP(image)
CONTROL_TOOLTIP(picturebox)
CONTROL_TOOLTIP(frame)
CONTROL_TABINDEX(commandbutton)
CONTROL_TABINDEX(label)
CONTROL_TABINDEX(picturebox)
CONTROL_TABINDEX(frame)
CONTROL_VALIDATION(commandbutton)
CONTROL_VALIDATION(picturebox)
CONTROL_CAPTION(commandbutton)
CONTROL_CAPTION(label)
CONTROL_CAPTION(frame)
CONTROL_HWND(commandbutton)
CONTROL_HWND(picturebox)
CONTROL_HWND(frame)
CONTROL_FONT(commandbutton)
CONTROL_FONT(label)
CONTROL_FONT(frame)
CONTROL_COLORS(label)
CONTROL_COLORS(frame)
CONTROL_POINTER(commandbutton)
CONTROL_POINTER(label)
CONTROL_POINTER(frame)
CONTROL_REFRESH(commandbutton)
CONTROL_REFRESH(label)
CONTROL_REFRESH(image)
CONTROL_REFRESH(line)
CONTROL_REFRESH(shape)
CONTROL_REFRESH(picturebox)
CONTROL_REFRESH(frame)
CONTROL_HELP(commandbutton)
CONTROL_HELP(picturebox)
CONTROL_HELP(frame)
CONTROL_FOCUS(commandbutton)
STANDARD_MEMBERS(textbox)
STANDARD_MEMBERS(checkbox)
STANDARD_MEMBERS(optionbutton)
STANDARD_MEMBERS(combobox)
STANDARD_MEMBERS(listbox)
STANDARD_MEMBERS(hscrollbar)
STANDARD_MEMBERS(vscrollbar)
STANDARD_MEMBERS(drivelistbox)
STANDARD_MEMBERS(dirlistbox)
STANDARD_MEMBERS(filelistbox)
STANDARD_MEMBERS(ole)
CONTROL_BACK_COLOR(ole)
CONTROL_VISIBLE(data)
CONTROL_ENABLED(data)
CONTROL_BOUNDS(data)
CONTROL_POINTER(data)
CONTROL_ZORDER(data)
CONTROL_CAPTION(data)
STANDARD_TEXT_MEMBERS(textbox)
STANDARD_TEXT_MEMBERS(checkbox)
STANDARD_TEXT_MEMBERS(optionbutton)
STANDARD_TEXT_MEMBERS(combobox)
STANDARD_TEXT_MEMBERS(listbox)
STANDARD_TEXT_MEMBERS(drivelistbox)
STANDARD_TEXT_MEMBERS(dirlistbox)
STANDARD_TEXT_MEMBERS(filelistbox)
STANDARD_TEXT_MEMBERS(data)
CONTROL_CAPTION(checkbox)
CONTROL_CAPTION(optionbutton)
#undef CONTROL_BOUND

/* A UserControl's surface shows the pointer and the order of its site. */
int32_t vbv_native_vb_picturebox_vambasmousepointer_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return control_pointer_get(out, self);
}

int32_t vbv_native_vb_picturebox_vambasmousepointer_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return control_pointer_let(self, value);
}

int32_t vbv_native_vb_picturebox_vambasmouseicon_get(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return control_mouse_icon(out, self);
}

int32_t vbv_native_vb_picturebox_vambasmouseicon_set(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return control_mouse_icon_set(self, value);
}

int32_t vbv_native_vb_picturebox_vambaszorder_method(
    void *error, VbaObject *self, int16_t position, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form;
    int32_t status = site_form(&form, vbvrt_native_state(self));
    return status ? status : control_zorder(self, position);
}

int32_t vbv_native_vb_picturebox_vambasobject_get(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = site_form(&form, control);
    if (status) return status;
    object_get(out, control->site_control);
    return 0;
}

typedef struct {
    VbaObject *surface;
    int32_t mode;
    int contained;
} UiParentControls;

typedef struct {
    VbaEnumerationObject iterator;
    VbaObject *collection;
    int32_t position;
} UiParentControlsCursor;

static int32_t parent_controls_initialize(VbaObject *self) {
    UiParentControls *state = vbvrt_native_state(self);
    state->mode = 1;
    return 0;
}

static void parent_controls_dispose(VbaObject *self) {
    UiParentControls *state = vbvrt_native_state(self);
    vbv_object_clear(&state->surface);
}

const VbaNativeState vbv_native_vbrun_parentcontrols_state = {
    .size = sizeof(UiParentControls), .align = _Alignof(UiParentControls),
    .initialize = parent_controls_initialize, .dispose = parent_controls_dispose,
};

static int32_t contained_controls_initialize(VbaObject *self) {
    UiParentControls *state = vbvrt_native_state(self);
    state->mode = 1;
    state->contained = 1;
    return 0;
}

const VbaNativeState vbv_native_vbrun_containedcontrols_state = {
    .size = sizeof(UiParentControls), .align = _Alignof(UiParentControls),
    .initialize = contained_controls_initialize, .dispose = parent_controls_dispose,
};

static int32_t parent_controls_form(UiForm **out, UiParentControls *state) {
    if (!state->surface) return 398;
    return site_form(out, vbvrt_native_state(state->surface));
}

static int collection_contains(UiParentControls *state, UiControl *control) {
    UiControl *surface = vbvrt_native_state(state->surface);
    if (state->contained) return control->parent == surface && !is_constituent(control);
    return control->designer == surface->designer;
}

static VbaObject *collection_item(UiForm *form, UiParentControls *state, int32_t index) {
    if (index < 0) return NULL;
    if (!state->contained) {
        if (!index) return control_owner(vbvrt_native_state(state->surface));
        index--;
    }
    for (UiControl *control = form->controls; control; control = control->next) {
        if (!collection_contains(state, control) || index--) continue;
        if (!control->site_control) return control->self;
        return state->mode ? control->site_extender : control->site_control;
    }
    return NULL;
}

int32_t vbv_native_vbrun_parentcontrols_vambasattach_method(
    void *error, VbaObject *self, VbaObject *surface, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    int32_t status = check(surface, &vbv_native_vb_picturebox_state);
    if (status) return status;
    UiParentControls *state = vbvrt_native_state(self);
    if (state->surface) return 5;
    vbv_object_retain(surface);
    state->surface = surface;
    return 0;
}

int32_t vbv_native_vbrun_parentcontrols_vambascheck_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form;
    return parent_controls_form(&form, vbvrt_native_state(self));
}

int32_t vbv_native_vbrun_parentcontrols_count_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiParentControls *state = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = parent_controls_form(&form, state);
    if (status) return status;
    int32_t count = state->contained ? 0 : 1;
    for (UiControl *control = form->controls; control; control = control->next) {
        if (collection_contains(state, control)) count++;
    }
    *out = count;
    return 0;
}

int32_t vbv_native_vbrun_parentcontrols_item_get(
    void *error, VbaObject **out, VbaObject *self, int32_t index, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiParentControls *state = vbvrt_native_state(self);
    UiForm *form;
    int32_t status = parent_controls_form(&form, state);
    if (status) return status;
    VbaObject *item = collection_item(form, state, index);
    if (!item) return 381;
    object_get(out, item);
    return 0;
}

int32_t vbv_native_vbrun_parentcontrols_parentcontrolstype_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiParentControls *state = vbvrt_native_state(self);
    *out = state->mode;
    return 0;
}

int32_t vbv_native_vbrun_parentcontrols_parentcontrolstype_let(
    void *error, VbaObject *self, int32_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    if (value != 0 && value != 1) return 380;
    UiParentControls *state = vbvrt_native_state(self);
    state->mode = value;
    return 0;
}

static void parent_controls_cursor_dispose(VbaObject *self) {
    UiParentControlsCursor *cursor = (UiParentControlsCursor *)self;
    vbv_object_clear(&cursor->collection);
}

static int32_t parent_controls_next(
    int16_t *out, VbaObject *self, VbaVariant *counter, const VbaLocale *locale
) {
    UiParentControlsCursor *cursor = (UiParentControlsCursor *)self;
    UiParentControls *state = vbvrt_native_state(cursor->collection);
    UiForm *form;
    int32_t status = parent_controls_form(&form, state);
    if (status) return status;
    VbaObject *item = collection_item(form, state, cursor->position);
    if (!item) {
        *out = 0;
        return 0;
    }
    vbv_object_retain(item);
    VbaVariant value = {.vt = V_DISPATCH, .value.pointer = item};
    status = vbv_variant_store(counter, &value, locale);
    vbv_variant_clear(&value);
    if (status) return status;
    cursor->position++;
    *out = -1;
    return 0;
}

int32_t vbv_native_vbrun_containedcontrols_vambasattach_method(
    void *error, VbaObject *self, VbaObject *surface, const VbaLocale *locale
) {
    return vbv_native_vbrun_parentcontrols_vambasattach_method(error, self, surface, locale);
}

int32_t vbv_native_vbrun_containedcontrols_vambascheck_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    return vbv_native_vbrun_parentcontrols_vambascheck_method(error, self, locale);
}

int32_t vbv_native_vbrun_containedcontrols_count_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    return vbv_native_vbrun_parentcontrols_count_get(error, out, self, locale);
}

int32_t vbv_native_vbrun_containedcontrols_item_get(
    void *error, VbaObject **out, VbaObject *self, int32_t index, const VbaLocale *locale
) {
    return vbv_native_vbrun_parentcontrols_item_get(error, out, self, index, locale);
}

int32_t vbv_native_vbrun_containedcontrols_walk_get(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    return vbv_native_vbrun_parentcontrols_walk_get(error, out, self, locale);
}

int32_t vbv_native_vbrun_parentcontrols_walk_get(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form;
    int32_t status = parent_controls_form(&form, vbvrt_native_state(self));
    if (status) return status;
    static const VbaObjectType type = {
        .size = sizeof(UiParentControlsCursor), .dispose = parent_controls_cursor_dispose,
    };
    VbaObject *object;
    status = vbvrt_object_allocate(&object, &type, O_ENUMERATOR);
    if (status) return status;
    UiParentControlsCursor *cursor = (UiParentControlsCursor *)object;
    vbv_object_retain(self);
    cursor->collection = self;
    cursor->iterator.next = parent_controls_next;
    *out = object;
    return 0;
}

static void picture_store(VbaObject **slot, VbaObject *value) {
    vbv_object_retain(value);
    vbv_object_clear(slot);
    *slot = value;
}

int32_t vbv_native_vb_picturebox_vambassitepicture_get(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    object_get(out, control->state.picture);
    return 0;
}

static int32_t set_picturebox_picture(UiControl *control, VbaObject *value, int fit) {
    ControlState state = control->state;
    state.picture = value;
    int32_t status = fit ? fit_picturebox(&state) : 0;
    if (!status) status = update_control(control, &state);
    if (status) return status;
    picture_store(&control->state.picture, value);
    control->state.bounds = state.bounds;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambassitepicture_set(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control = vbvrt_native_state(self);
    if (control->state.picture == value) return 0;
    return set_picturebox_picture(control, value, 0);
}

int32_t vbv_native_vb_image_vambaspicture_method(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *image;
    int32_t status = ui_control_state(self, &image);
    if (status) return status;
    object_get(out, image->state.picture);
    return 0;
}

int32_t vbv_native_vb_image_vambasemptysitepicture_method(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    return vbv_native_vb_picturebox_vambasemptysitepicture_method(error, out, self, locale);
}

int32_t vbv_native_vb_image_picture_set(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *image;
    int32_t status = ui_control_state(self, &image);
    if (status) return status;
    ControlState state = image->state;
    state.picture = value;
    status = fit_picture(&state);
    if (status) return status;
    status = update_control(image, &state);
    if (status) return status;
    picture_store(&image->state.picture, value);
    image->state.bounds = state.bounds;
    return 0;
}

int32_t vbv_native_vb_picturebox_vambaspicture_method(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    object_get(out, control->state.picture);
    return 0;
}

/* The image of a form or box changes with the drawing. A picture made from it
   keeps what it shows now. The caller releases the result. */
static int32_t fixed_picture(void *error, VbaObject **out, VbaObject *value, void *handle) {
    const VbaUiPicture *picture = picture_data(value);
    *out = NULL;
    if (!picture || !picture->bitmap) {
        object_get(out, value);
        return 0;
    }
    int32_t status = vbv_class_construct(out, value->type, error);
    if (status) return status;
    status = ui_default_host()->picturebox_store_image(handle, picture, vbvrt_native_state(*out));
    if (status) vbv_object_clear(out);
    return status;
}

int32_t vbv_native_vb_picturebox_picture_set(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    VbaObject *assigned;
    status = fixed_picture(error, &assigned, value, control->handle);
    if (status) return status;
    /* Without AutoRedraw, the new picture shows in the old size before AutoSize
       applies. With it, the image has the new size from the start. */
    int shows = control->handle && !control->state.autoredraw && ui_control_available(control);
    ControlState before = control->state;
    status = set_picturebox_picture(control, assigned, !shows);
    vbv_object_clear(&assigned);
    if (status || control->site_control) return status;
    if (shows) {
        status = control_refresh(error, self);
        if (!status && control->form && !control->form->closed) {
            status = refit_picturebox(error, control, &control->state, 1);
        }
    } else {
        status = report_size(error, control, &before);
    }
    return status ? status : ui_raise_now(error, control, EVENT_CHANGE, NULL);
}

int32_t vbv_native_vb_form_vambasicon_method(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    object_get(out, form->icon);
    return 0;
}

int32_t vbv_native_vb_form_vambaspicture_method(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    object_get(out, form->picture);
    return 0;
}

int32_t vbv_native_vb_form_vambasbindimage_method(
    void *error, int16_t *out, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    int32_t status = check(value, &vbv_native_vb_stdpicture_state);
    if (status) return status;
    status = realize(form);
    if (status) return status;
    const VbaUiHost *host = ui_default_host();
    if (!host->picturebox_image) return 453;
    return host->picturebox_image(form->handle, vbvrt_native_state(value), out);
}

int32_t vbv_native_vb_form_picture_set(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    VbaObject *assigned;
    int32_t status = fixed_picture(error, &assigned, value, form->handle);
    if (status) return status;
    const VbaUiHost *host = ui_default_host();
    if (form->handle && host->window_picture) {
        status = host->window_picture(form->handle, picture_data(assigned));
    }
    if (!status) picture_store(&form->picture, assigned);
    vbv_object_clear(&assigned);
    if (status || !form->handle || form->autoredraw) return status;
    return vbv_native_vb_form_refresh_method(error, self, locale);
}

int32_t vbv_native_vb_form_icon_set(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    const VbaUiPicture *picture = picture_data(value);
    if (picture && (picture->cursor || picture->bitmap_width)) return 380;
    if (form->handle) {
        int32_t status = ui_default_host()->window_icon(form->handle,
            picture ? picture->data : NULL, picture ? picture->size : 0);
        if (status) return status;
    }
    picture_store(&form->icon, value);
    return 0;
}

int32_t vbv_native_vb_form_minbutton_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    *out = form->minbutton ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_form_minbutton_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiForm *form = vbvrt_native_state(self);
    if (form->closed) return 91;
    form->minbutton = value != 0;
    if (form->handle && ui_default_host()->window_min_button) {
        ui_default_host()->window_min_button(form->handle, form->minbutton);
    }
    return 0;
}

#define LABEL_PROPERTY(name, member, valid) \
int32_t vbv_native_vb_label_##name##_get( \
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiControl *label; \
    int32_t status = ui_control_state(self, &label); \
    if (status) return status; \
    *out = label->state.label.member; \
    return 0; \
} \
int32_t vbv_native_vb_label_##name##_let( \
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    if (!(valid)) return 380; \
    UiControl *label; \
    int32_t status = ui_control_state(self, &label); \
    if (status) return status; \
    ControlState state = label->state; \
    state.label.member = value; \
    status = update_control(label, &state); \
    if (status) return status; \
    label->state = state; \
    return 0; \
}

LABEL_PROPERTY(alignment, alignment, value >= 0 && value <= 2)
LABEL_PROPERTY(autosize, autosize, 1)
LABEL_PROPERTY(backstyle, backstyle, value >= 0 && value <= 1)
LABEL_PROPERTY(borderstyle, border, value >= 0 && value <= 1)
LABEL_PROPERTY(usemnemonic, mnemonic, 1)
LABEL_PROPERTY(wordwrap, wordwrap, 1)
#undef LABEL_PROPERTY

static void font_dispose(VbaObject *self) {
    UiFont *font = vbvrt_native_state(self);
    while (font->controls) detach_font(font->controls);
    vbvrt_string_drop(font->style.name);
}

static int32_t font_initialize(VbaObject *self) {
    UiFont *font = vbvrt_native_state(self);
    font->style = default_font;
    return 0;
}

const VbaNativeState vbv_native_vb_stdfont_state = {
    .size = sizeof(UiFont), .align = _Alignof(UiFont),
    .initialize = font_initialize, .dispose = font_dispose,
};

#define FONT_PROPERTY(name, type, read, member, assigned, valid) \
int32_t vbv_native_vb_stdfont_##name##_get( \
    void *error, type *out, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    UiFont *font = vbvrt_native_state(self); \
    *out = (read); \
    return 0; \
} \
int32_t vbv_native_vb_stdfont_##name##_let( \
    void *error, VbaObject *self, type value, const VbaLocale *locale \
) { \
    if (!(valid)) return 380; \
    UiFont *font = vbvrt_native_state(self); \
    VbaUiFont style = font->style; \
    style.member = (assigned); \
    if (style.member == font->style.member) return 0; \
    int32_t status = font_update(font, style); \
    return status ? status : notify_font(error, self, locale); \
}

FONT_PROPERTY(charset, int16_t, font->style.charset, charset, value, value >= 0 && value <= 255)
/* Only the weights 400 and 700 exist. */
FONT_PROPERTY(weight, int16_t, font->style.weight, weight, value > 550 ? 700 : 400, value >= 0 && value <= 1000)
FONT_PROPERTY(bold, int16_t, font->style.weight >= 700 ? -1 : 0, weight, value ? 700 : 400, 1)
FONT_PROPERTY(italic, int16_t, font->style.italic, italic, value, 1)
FONT_PROPERTY(underline, int16_t, font->style.underline, underline, value, 1)
FONT_PROPERTY(strikethrough, int16_t, font->style.strikethrough, strikethrough, value, 1)
#undef FONT_PROPERTY

int32_t vbv_native_vb_stdfont_size_get(
    void *error, int64_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    const UiFont *font = vbvrt_native_state(self);
    *out = font->style.size;
    return 0;
}

/* The size becomes that of a whole number of pixels: 8 points are 8.25. */
int32_t vbv_native_vb_stdfont_size_let(
    void *error, VbaObject *self, int64_t value, const VbaLocale *locale
) {
    if (value <= 0) return 380;
    if (value > 21600000) return 6;
    int64_t pixels = (value * 96 + 360000) / 720000;
    if (!pixels) pixels = 1;
    UiFont *font = vbvrt_native_state(self);
    VbaUiFont style = font->style;
    style.size = pixels * 7500;
    if (style.size == font->style.size) return 0;
    int32_t status = font_update(font, style);
    return status ? status : notify_font(error, self, locale);
}

/* Writes the name as an installed font does. Another name becomes that of the font that
   the host shows instead, unless it is required. An empty one selects the default font. */
static int32_t font_name_set(
    void *error, VbaObject *self, const VbaString *value, int required, const VbaLocale *locale
) {
    UiFont *font = vbvrt_native_state(self);
    const VbaUiHost *host = ui_default_host();
    uint32_t length = vbvrt_bstr_len(value->data);
    uint16_t family[32] = {0};
    VbaStringView view = {.data = value->data, .length = length};
    if (required && (!length || length > 31)) return 380;
    if (host->font_family && length && length < 32) {
        memcpy(family, value->data, length * sizeof(*family));
        int32_t status = host->font_family(family);
        if (status && required) return status;
        for (length = 0; length < 31 && family[length]; length++) continue;
        view = (VbaStringView){.data = family, .length = length};
    }
    for (uint32_t i = 0; i < view.length; i++) {
        if (!view.data[i]) return 380;
    }
    VbaString name = {0};
    int32_t status = view.length ? vbvrt_string_from_view(&name, &view) : 0;
    if (status) return status;
    VbaString previous = font->style.name;
    uint32_t size = vbvrt_bstr_len(name.data);
    if (size == vbvrt_bstr_len(previous.data) && (!size || !memcmp(name.data, previous.data, size * sizeof(uint16_t)))) {
        vbvrt_string_drop(name);
        return 0;
    }
    VbaUiFont style = font->style;
    style.name = name;
    status = font_update(font, style);
    vbvrt_string_drop(status ? name : previous);
    return status ? status : notify_font(error, self, locale);
}

/* FontName accepts only installed fonts. */
int32_t vbv_native_vb_stdfont_vambaschoosename_method(
    void *error, VbaObject *self, const VbaString *value, const VbaLocale *locale
) {
    return font_name_set(error, self, value, 1, locale);
}

int32_t vbv_native_vb_stdfont_name_get(
    void *error, VbaString *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiFont *font = vbvrt_native_state(self);
    VbaString name = font->style.name.data ? font->style.name : VBA_STATIC_STRING("Arial");
    return vbvrt_string_copy_construct(out, &name);
}

int32_t vbv_native_vb_stdfont_name_let(
    void *error, VbaObject *self, const VbaString *value, const VbaLocale *locale
) {
    return font_name_set(error, self, value, 0, locale);
}

const VbaNativeState vbv_native_vb_screen_state = {.size = 1, .align = 1};

static int32_t screen_twips_per_pixel(int vertical) {
    const VbaUiHost *host = ui_default_host();
    int dpi = host->dpi ? host->dpi(vertical) : 96;
    return (int32_t)vbvrt_round_to_even(1440.0 / dpi);
}

static int32_t screen_dimension(float *out, int vertical) {
    const VbaUiHost *host = ui_default_host();
    if (!host->screen_pixels) return 453;
    int32_t pixels;
    int32_t status = host->screen_pixels(&pixels, vertical);
    if (status) return status;
    *out = (float)pixels * screen_twips_per_pixel(vertical);
    return 0;
}

int32_t vbv_native_vb_screen_twipsperpixelx_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    *out = screen_twips_per_pixel(0);
    return 0;
}

int32_t vbv_native_vb_screen_twipsperpixely_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    *out = screen_twips_per_pixel(1);
    return 0;
}

int32_t vbv_native_vb_screen_width_get(
    void *error, float *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    return screen_dimension(out, 0);
}

int32_t vbv_native_vb_screen_height_get(
    void *error, float *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    return screen_dimension(out, 1);
}

int32_t vbv_native_vb_screen_mousepointer_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    *out = screen_pointer;
    return 0;
}

int32_t vbv_native_vb_screen_mousepointer_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    if (!valid_pointer(value)) return 380;
    screen_pointer = value;
    for (UiForm *form = forms; form; form = form->next) {
        apply_form_pointer(form);
    }
    return 0;
}

typedef struct {
    VbaEventTarget *target;
    VbaObject *source;
} UiEventForwarder;

static void event_forwarder_dispose(VbaObject *self) {
    UiEventForwarder *state = vbvrt_native_state(self);
    if (state->target) event_forward_disconnect(state->target);
    state->target = NULL;
    vbv_object_clear(&state->source);
}

const VbaNativeState vbv_native_vb_vambaseventforwarder_state = {
    .size = sizeof(UiEventForwarder), .align = _Alignof(UiEventForwarder),
    .dispose = event_forwarder_dispose,
};

int32_t vbv_native_vb_vambaseventforwarder_connect_method(
    void *error, VbaObject *self, VbaObject *owner, VbaObject *prototype,
    VbaObject *source, int16_t index, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiEventForwarder *state = vbvrt_native_state(self);
    if (state->target) return 5;
    source = vbvrt_object_owner(source);
    int32_t status = event_forward_connect(&state->target, owner, prototype, source, index);
    if (status || !state->target) return status;
    vbv_object_retain(source);
    state->source = source;
    return 0;
}
