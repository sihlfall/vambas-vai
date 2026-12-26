#include "ui_shapes.h"
#include "../layer_02/internal.h"
#include "vb_line_native.h"
#include "vb_shape_native.h"

#include <stdlib.h>

/* The rules are those of llvm/audits/vb6-standard-controls/2026-12-24-shapes. */

int32_t ui_shapes_initialize(UiControl *control) {
    UiShape *shape = malloc(sizeof(*shape));
    if (!shape) return 7;
    *shape = (UiShape){.options = {
        [SHAPE_BORDER_STYLE] = 1, [SHAPE_BORDER_WIDTH] = 1, [SHAPE_DRAW_MODE] = 13, [SHAPE_FILL_STYLE] = 1,
        [SHAPE_BORDER_COLOR] = (int32_t)UINT32_C(0x80000008), [SHAPE_BACK_COLOR] = (int32_t)UINT32_C(0x80000005),
    }};
    control->shape = shape;
    return 0;
}

static VbaUiShape visible_shape(const UiControl *control, int32_t left, int32_t top) {
    const UiShape *shape = control->shape;
    const int32_t *options = shape->options;
    VbaUiShape out = {
        .line = control->kind == UI_LINE, .shape = options[SHAPE_SHAPE],
        .border_style = options[SHAPE_BORDER_STYLE], .border_width = options[SHAPE_BORDER_WIDTH],
        .border_color = options[SHAPE_BORDER_COLOR], .draw_mode = options[SHAPE_DRAW_MODE],
        .opaque = options[SHAPE_BACK_STYLE], .back_color = options[SHAPE_BACK_COLOR],
        .fill_style = options[SHAPE_FILL_STYLE], .fill_color = options[SHAPE_FILL_COLOR],
    };
    if (out.line) {
        out.left = ui_pixels(shape->ends[0]) - left;
        out.top = ui_pixels(shape->ends[1]) - top;
        out.right = ui_pixels(shape->ends[2]) - left;
        out.bottom = ui_pixels(shape->ends[3]) - top;
        return out;
    }
    int width = ui_pixels(control->state.bounds.width);
    int height = ui_pixels(control->state.bounds.height);
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    int side = width < height ? width : height;
    out.left = ui_pixels(control->state.bounds.left) - left;
    out.top = ui_pixels(control->state.bounds.top) - top;
    if (out.shape % 2) { /* A square, circle or rounded square in the middle. */
        out.left += (width - side) / 2;
        out.top += (height - side) / 2;
        width = height = side;
    }
    out.right = out.left + width;
    out.bottom = out.top + height;
    out.corner = out.shape >= 4 ? side / 4 : 0;
    return out;
}

static int farther_first(const void *a, const void *b) {
    const UiControl *left = *(UiControl *const *)a;
    const UiControl *right = *(UiControl *const *)b;
    return (left->layer < right->layer) - (left->layer > right->layer);
}

/* Draws the shapes in one container that are in front of a layer. */
static void draw(
    const UiForm *form,
    const UiControl *container,
    int32_t before,
    int32_t left,
    int32_t top,
    void *canvas
) {
    size_t count = 0;
    for (UiControl *control = form->controls; control; control = control->next) {
        count += control->shape && control->parent == container;
    }
    if (!count) return;
    UiControl **shapes = malloc(count * sizeof(*shapes));
    if (!shapes) return;
    count = 0;
    for (UiControl *control = form->controls; control; control = control->next) {
        if (
            control->shape && control->parent == container &&
            control->state.visible && control->layer < before
        ) {
            shapes[count++] = control;
        }
    }
    qsort(shapes, count, sizeof(*shapes), farther_first);
    for (size_t i = 0; i < count; i++) {
        VbaUiShape shape = visible_shape(shapes[i], left, top);
        ui_default_host()->draw_shape(canvas, &shape);
    }
    free(shapes);
}

static void draw_on_form(void *context, void *canvas) {
    draw(context, NULL, INT32_MAX, 0, 0, canvas);
}

static void draw_on_control(void *context, void *canvas) {
    const UiControl *container = context;
    if (container->form) draw(container->form, container, INT32_MAX, 0, 0, canvas);
}

static void draw_over_control(void *context, void *canvas) {
    const UiControl *control = context;
    if (!control->form) return;
    draw(
        control->form, control->parent, control->layer,
        ui_pixels(control->state.bounds.left), ui_pixels(control->state.bounds.top), canvas
    );
}

void ui_shapes_cover(UiControl *control) {
    const VbaUiHost *host = ui_default_host();
    if ((control->kind != UI_LABEL && control->kind != UI_IMAGE) || !control->handle) return;
    if (!host->draw_shape || !control->form || !control->form->has_shapes) return;
    host->window_shapes(control->handle, draw_over_control, control, 1);
    host->window_invalidate(control->handle);
}

void ui_shapes_changed(UiControl *control) {
    UiForm *form = control->form;
    const VbaUiHost *host = ui_default_host();
    if (!form || form->closed || !host->draw_shape) return;
    UiControl *container = control->parent;
    void *handle = container ? container->handle : form->handle;
    form->has_shapes = 1;
    if (!handle) return;
    if (container) host->window_shapes(handle, draw_on_control, container, 0);
    else host->window_shapes(handle, draw_on_form, form, 0);
    host->window_invalidate(handle);
    for (UiControl *other = form->controls; other; other = other->next) {
        if (other->parent == container) ui_shapes_cover(other);
    }
}

static int valid_color(int32_t value) {
    uint32_t color = (uint32_t)value;
    if (color >> 24 == 0x80) return (color & 0xffffff) <= 0x1e;
    return color >> 24 <= 2;
}

static int valid_option(const UiControl *control, enum UiShapeOption which, int32_t value) {
    switch (which) {
    case SHAPE_BORDER_STYLE: return value >= 0 && value <= 6;
    case SHAPE_BORDER_WIDTH: return value >= 1 && (control->kind == UI_LINE || value <= 8192);
    case SHAPE_DRAW_MODE: return value >= 1 && value <= 16;
    case SHAPE_SHAPE: return value >= 0 && value <= 5;
    case SHAPE_BACK_STYLE: return value == 0 || value == 1;
    case SHAPE_FILL_STYLE: return value >= 0 && value <= 7;
    case SHAPE_BORDER_COLOR:
    case SHAPE_BACK_COLOR:
    case SHAPE_FILL_COLOR: return valid_color(value);
    case SHAPE_OPTIONS: break;
    }
    return 0;
}

static int32_t get_option(int32_t *out, VbaObject *self, int16_t which) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (which < 0 || which >= SHAPE_OPTIONS) return 5;
    *out = control->shape->options[which];
    return 0;
}

static int32_t set_option(VbaObject *self, int16_t which, int32_t value) {
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (!valid_option(control, which, value)) return 380;
    control->shape->options[which] = value;
    ui_shapes_changed(control);
    return 0;
}

#define SHAPE(kind) \
int32_t vbv_native_vb_##kind##_vambasget_method( \
    void *error, int32_t *out, VbaObject *self, int16_t which, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return get_option(out, self, which); \
} \
int32_t vbv_native_vb_##kind##_vambasset_method( \
    void *error, VbaObject *self, int16_t which, int32_t value, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return set_option(self, which, value); \
}
SHAPE(line)
SHAPE(shape)
#undef SHAPE

int32_t vbv_native_vb_line_vambasend_get(
    void *error, float *out, VbaObject *self, int16_t which, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (which < 0 || which > 3) return 5;
    *out = ui_container_value(control, control->shape->ends[which], which % 2);
    return 0;
}

int32_t vbv_native_vb_line_vambasend_let(
    void *error, VbaObject *self, int16_t which, float value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiControl *control;
    int32_t status = ui_control_state(self, &control);
    if (status) return status;
    if (which < 0 || which > 3) return 5;
    float twips = ui_container_twips(control, value, which % 2);
    if (!(twips >= -1e9f && twips <= 1e9f)) return 380;
    control->shape->ends[which] = (int32_t)vbvrt_round_to_even(twips);
    ui_shapes_changed(control);
    return 0;
}
