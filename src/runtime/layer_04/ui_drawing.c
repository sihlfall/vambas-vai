#include "ui_drawing.h"
#include "../layer_00/floating.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>

static double twips_per_unit(int mode, int vertical) {
    static const double twips[] = {0, 1, 20, 15, 120, 1440, 56.69286, 566.9286, 0.5669292};
    if (mode == 4 && vertical) return 240;
    if (mode != 3) return twips[mode];
    const VbaUiHost *host = ui_default_host();
    return host->dpi ? 1440.0 / host->dpi(vertical) : 15;
}

UiScale ui_scale_new(int16_t mode) {
    return (UiScale){.mode = mode, .units = {twips_per_unit(mode, 0), twips_per_unit(mode, 1)}};
}

float ui_scale_position(const UiScale *scale, double twips, int vertical) {
    return (float)(twips / scale->units[vertical] + scale->origin[vertical]);
}

double ui_scale_twips(const UiScale *scale, double position, int vertical) {
    return (position - scale->origin[vertical]) * scale->units[vertical];
}

/* 0 stands for a custom scale, if there is one. */
static int scale_unit(double *out, const UiScale *scale, int32_t mode, int vertical) {
    if (mode == 3 && scale->pixel_twips[vertical]) {
        *out = scale->pixel_twips[vertical];
        return 1;
    }
    if (mode >= 1 && mode <= 8) {
        *out = twips_per_unit(mode, vertical);
        return 1;
    }
    *out = fabs(scale->units[vertical]);
    return mode == UI_SCALE_CURRENT || (!mode && !scale->mode);
}

int32_t ui_scale_distance(
    float *out, const UiScale *scale, float distance, int32_t from, int32_t to, int vertical
) {
    double source, target;
    if (!scale_unit(&source, scale, from, vertical) || !scale_unit(&target, scale, to, vertical)) return 5;
    double result = distance * (source / target);
    if (!isfinite(result) || fabs(result) > FLT_MAX) return 6;
    *out = (float)result;
    return 0;
}

UiDrawing ui_drawing_new(void) {
    return (UiDrawing){.scale = ui_scale_new(1), .width = 1, .mode = 13, .fill_style = 1, .font_transparent = -1};
}

static void set_scale_mode(UiScale *scale, int16_t mode) {
    UiScale next = ui_scale_new(mode);
    for (int axis = 0; axis < 2; axis++) {
        next.pixel_twips[axis] = scale->pixel_twips[axis];
        if (mode == 3 && next.pixel_twips[axis]) next.units[axis] = next.pixel_twips[axis];
    }
    *scale = next;
}

/* VB6 keeps the current position in whole twips. */
static int32_t whole_twips(int32_t *out, double twips) {
    double value = vbvrt_round_to_even(twips);
    if (!(value > INT32_MIN && value < INT32_MAX)) return 6;
    *out = (int32_t)value;
    return 0;
}

/* Cls moves to the coordinates 0, wherever a custom scale has them. */
int32_t ui_drawing_home(UiDrawing *drawing) {
    int32_t error = whole_twips(&drawing->at[0], ui_scale_twips(&drawing->scale, 0, 0));
    return error ? error : whole_twips(&drawing->at[1], ui_scale_twips(&drawing->scale, 0, 1));
}

int32_t ui_drawing_get(double *out, const UiSurface *surface, int16_t field) {
    const UiDrawing *drawing = surface->drawing;
    const UiScale *scale = &drawing->scale;
    int vertical = field == DRAWING_CURRENT_Y || field == DRAWING_SCALE_HEIGHT;
    switch (field) {
    case DRAWING_CURRENT_X:
    case DRAWING_CURRENT_Y:
        *out = ui_scale_position(scale, drawing->at[vertical], vertical);
        return 0;
    case DRAWING_WIDTH: *out = drawing->width; return 0;
    case DRAWING_STYLE: *out = drawing->style; return 0;
    case DRAWING_MODE: *out = drawing->mode; return 0;
    case DRAWING_FILL_STYLE: *out = drawing->fill_style; return 0;
    case DRAWING_FILL_COLOR: *out = drawing->fill_color; return 0;
    case DRAWING_FONT_TRANSPARENT: *out = drawing->font_transparent; return 0;
    case DRAWING_SCALE_MODE: *out = scale->mode; return 0;
    case DRAWING_SCALE_LEFT: *out = scale->origin[0]; return 0;
    case DRAWING_SCALE_TOP: *out = scale->origin[1]; return 0;
    case DRAWING_SCALE_WIDTH:
    case DRAWING_SCALE_HEIGHT:
        *out = (float)(surface->client[vertical] / scale->units[vertical]);
        return 0;
    }
    return 5;
}

static int32_t set_extent(const UiSurface *surface, int vertical, double value) {
    if (value == 0) return 380;
    UiScale *scale = &surface->drawing->scale;
    /* VB6 keeps the units as a Single. A box without an inside keeps those it has. */
    if (surface->client[vertical]) scale->units[vertical] = (float)(surface->client[vertical] / value);
    scale->mode = 0;
    return 0;
}

static int32_t set_option(int16_t *option, double value, int least, int most) {
    if (value < least || value > most) return 380;
    *option = (int16_t)value;
    return 0;
}

int32_t ui_drawing_set(const UiSurface *surface, int16_t field, double value) {
    UiDrawing *drawing = surface->drawing;
    UiScale *scale = &drawing->scale;
    int vertical = field == DRAWING_CURRENT_Y || field == DRAWING_SCALE_TOP || field == DRAWING_SCALE_HEIGHT;
    switch (field) {
    case DRAWING_CURRENT_X:
    case DRAWING_CURRENT_Y:
        return whole_twips(&drawing->at[vertical], ui_scale_twips(scale, value, vertical));
    case DRAWING_WIDTH: return set_option(&drawing->width, value, 1, 32767);
    case DRAWING_STYLE: return set_option(&drawing->style, value, 0, 6);
    case DRAWING_MODE: return set_option(&drawing->mode, value, 1, 16);
    case DRAWING_FILL_STYLE: return set_option(&drawing->fill_style, value, 0, 7);
    case DRAWING_FONT_TRANSPARENT: drawing->font_transparent = value ? -1 : 0; return 0;
    case DRAWING_FILL_COLOR: {
        const VbaUiHost *host = ui_default_host();
        int32_t error = host->control_colors ? host->control_colors(NULL, (int32_t)value, 0) : 0;
        if (error) return error;
        drawing->fill_color = (int32_t)value;
        return 0;
    }
    case DRAWING_SCALE_MODE:
        if (value < 0 || value > 7) {
            scale->mode = (int16_t)value; /* As in VB6, which keeps the units. */
            return 380;
        }
        if (value > 0) set_scale_mode(scale, (int16_t)value);
        else scale->mode = 0;
        return 0;
    case DRAWING_SCALE_LEFT:
    case DRAWING_SCALE_TOP:
        scale->origin[vertical] = value;
        scale->mode = 0;
        return 0;
    case DRAWING_SCALE_WIDTH:
    case DRAWING_SCALE_HEIGHT:
        return set_extent(surface, vertical, value);
    }
    return 5;
}

static int32_t set_scale(const UiSurface *surface, const UiGraphics *graphics) {
    UiScale *scale = &surface->drawing->scale;
    if (!(graphics->flags & GRAPHICS_START)) {
        set_scale_mode(scale, 1);
        return 0;
    }
    double width = (double)graphics->x2 - graphics->x1;
    double height = (double)graphics->y2 - graphics->y1;
    if (width == 0 || height == 0) return 11;
    set_extent(surface, 0, width);
    set_extent(surface, 1, height);
    scale->origin[0] = graphics->x1;
    scale->origin[1] = graphics->y1;
    return 0;
}

/* A point in twips. A step is a distance from another point. */
static int32_t locate(int32_t *out, const UiScale *scale, float x, float y, const int32_t *step_from) {
    double twips[] = {ui_scale_twips(scale, x, 0), ui_scale_twips(scale, y, 1)};
    if (step_from) {
        twips[0] = step_from[0] + x * scale->units[0];
        twips[1] = step_from[1] + y * scale->units[1];
    }
    int32_t error = whole_twips(&out[0], twips[0]);
    if (error) return error;
    return whole_twips(&out[1], twips[1]);
}

int32_t ui_drawing_pixel(double twips) {
    return (int32_t)vbvrt_round_to_even(twips / 15);
}

double ui_pixel_twips(const UiScale *scale, int vertical) {
    double unit = scale->pixel_twips[vertical];
    return unit ? unit : 15;
}

int32_t ui_device_pixel(const UiScale *scale, double twips, int vertical) {
    return (int32_t)vbvrt_round_to_even(twips / ui_pixel_twips(scale, vertical));
}

static int32_t draw(const UiSurface *surface, const VbaUiDrawing *drawing) {
    if (surface->draw) return surface->draw(surface->handle, drawing);
    const VbaUiHost *host = ui_default_host();
    if (!host->window_draw) return 453;
    return host->window_draw(surface->handle, surface->dc, surface->autoredraw, drawing);
}

/* Negative angles also draw the radius to that end of the arc. */
static int32_t draw_circle(
    const UiSurface *surface, const UiGraphics *graphics, const int32_t *center, VbaUiDrawing *out
) {
    static const float turn = 6.2831855f;
    int has_start = (graphics->flags & GRAPHICS_START_ANGLE) != 0;
    int has_end = (graphics->flags & GRAPHICS_END_ANGLE) != 0;
    float start = has_start ? graphics->start : 0;
    float end = has_end ? graphics->end : 0;
    if (graphics->x2 < 0 || fabsf(start) > turn || fabsf(end) > turn) return 5;
    double across = graphics->x2 * fabs(surface->drawing->scale.units[0]);
    double down = across;
    double aspect = graphics->flags & GRAPHICS_ASPECT ? fabs(graphics->aspect) : 1;
    if (aspect < 1) down *= aspect;
    else across /= aspect;
    int32_t radius[2];
    int32_t error = whole_twips(&radius[0], across);
    if (!error) error = whole_twips(&radius[1], down);
    if (error) return error;
    const UiScale *scale = &surface->drawing->scale;
    int32_t x = ui_device_pixel(scale, center[0], 0), y = ui_device_pixel(scale, center[1], 1);
    int32_t a = ui_device_pixel(scale, radius[0], 0), b = ui_device_pixel(scale, radius[1], 1);
    if (!a && !b) return 0;
    out->kind = VBA_UI_DRAW_ELLIPSE;
    out->x1 = x - a;
    out->y1 = y - b;
    out->x2 = x + a;
    out->y2 = y + b;
    if (!has_start && !has_end) return draw(surface, out);
    out->start_x = x + (int32_t)floor(a * cos(fabsf(start)) + 0.5);
    out->start_y = y - (int32_t)floor(b * sin(fabsf(start)) + 0.5);
    out->end_x = x + (int32_t)floor(a * cos(fabsf(end)) + 0.5);
    out->end_y = y - (int32_t)floor(b * sin(fabsf(end)) + 0.5);
    out->kind = start < 0 && end < 0 ? VBA_UI_DRAW_PIE : VBA_UI_DRAW_ARC;
    error = draw(surface, out);
    if (error || out->kind == VBA_UI_DRAW_PIE || (start >= 0 && end >= 0)) return error;
    VbaUiDrawing line = *out;
    line.kind = VBA_UI_DRAW_LINE;
    line.x1 = x;
    line.y1 = y;
    line.x2 = start < 0 ? out->start_x : out->end_x;
    line.y2 = start < 0 ? out->start_y : out->end_y;
    return draw(surface, &line);
}

int32_t ui_drawing_draw(const UiSurface *surface, const UiGraphics *graphics) {
    if (graphics->kind == GRAPHICS_SCALE) return set_scale(surface, graphics);
    UiDrawing *drawing = surface->drawing;
    int flags = graphics->flags;
    int32_t start[2] = {drawing->at[0], drawing->at[1]};
    int32_t error = 0;
    if (flags & GRAPHICS_START) {
        const int32_t *from = flags & GRAPHICS_STEP_START ? drawing->at : NULL;
        error = locate(start, &drawing->scale, graphics->x1, graphics->y1, from);
        if (error) return error;
    }
    int32_t end[2] = {start[0], start[1]};
    if (graphics->kind == GRAPHICS_LINE) {
        error = locate(end, &drawing->scale, graphics->x2, graphics->y2, flags & GRAPHICS_STEP_END ? start : NULL);
        if (error) return error;
    }
    VbaUiDrawing out = {
        .kind = flags & GRAPHICS_BOX ? VBA_UI_DRAW_BOX : VBA_UI_DRAW_LINE,
        .x1 = ui_device_pixel(&drawing->scale, start[0], 0),
        .y1 = ui_device_pixel(&drawing->scale, start[1], 1),
        .x2 = ui_device_pixel(&drawing->scale, end[0], 0),
        .y2 = ui_device_pixel(&drawing->scale, end[1], 1),
        .width = drawing->width, .style = drawing->style, .mode = drawing->mode,
        .fill_style = drawing->fill_style, .fill_color = drawing->fill_color,
        .color = flags & GRAPHICS_COLOR ? graphics->color : surface->fore_color,
    };
    if (graphics->kind == GRAPHICS_CIRCLE) {
        error = draw_circle(surface, graphics, start, &out);
    } else {
        /* A point is a line to the pixel below it. */
        if (graphics->kind == GRAPHICS_PSET) out.y2++;
        if (flags & GRAPHICS_FILLED) {
            out.fill_style = 0;
            out.fill_color = out.color;
        }
        error = draw(surface, &out);
    }
    if (error) return error;
    drawing->at[0] = end[0];
    drawing->at[1] = end[1];
    return 0;
}

int32_t ui_drawing_point(int32_t *out, const UiSurface *surface, float x, float y) {
    const VbaUiHost *host = ui_default_host();
    if (!host->window_point) return 453;
    int32_t at[2];
    int32_t error = locate(at, &surface->drawing->scale, x, y, NULL);
    if (error) return error;
    return host->window_point(
        out, surface->handle, surface->dc, surface->autoredraw, ui_drawing_pixel(at[0]), ui_drawing_pixel(at[1])
    );
}

/* In the scale of pixels, VB6 rounds a position once. In the others it first
   rounds to whole twips, from a Single. */
static int32_t scaled_pixels(int32_t *out, const UiScale *scale, double value, int vertical, int is_size) {
    double twips = is_size ? value * scale->units[vertical] : ui_scale_twips(scale, value, vertical);
    if (scale->mode != 3) {
        int32_t whole;
        int32_t error = whole_twips(&whole, (float)twips);
        *out = error ? 0 : ui_device_pixel(scale, whole, vertical);
        return error;
    }
    double pixels = vbvrt_round_to_even(value);
    if (!(pixels > INT32_MIN / 15 && pixels < INT32_MAX / 15)) return 6;
    *out = (int32_t)pixels;
    return 0;
}

int32_t ui_drawing_paint(
    const UiSurface *surface, VbaUiPicture *picture, VbaObject *foreign, const UiPainting *painting
) {
    static const int32_t source_copy = 0xcc0020;
    const UiDrawing *drawing = surface->drawing;
    const UiScale *scale = &drawing->scale;
    int32_t at[2], sizes[6] = {0};
    int32_t error = scaled_pixels(&at[0], scale, painting->x, 0, 0);
    if (!error) error = scaled_pixels(&at[1], scale, painting->y, 1, 0);
    for (int i = 0; !error && i < 6; i++) {
        int is_size = i != 2 && i != 3;
        if (painting->given >> i & 1) error = scaled_pixels(&sizes[i], scale, painting->sizes[i], i & 1, is_size);
    }
    if (error) return error;
    for (int i = 0; i < 2; i++) {
        if (!(painting->given >> (4 + i) & 1)) sizes[4 + i] = painting->natural[i] - sizes[2 + i];
        if (!(painting->given >> i & 1)) sizes[i] = sizes[4 + i];
        if (!sizes[i] || !sizes[4 + i]) return 5;
    }
    const VbaUiHost *host = ui_default_host();
    VbaUiPainting out = {
        .x = at[0], .y = at[1], .width = sizes[0], .height = sizes[1],
        .source_x = sizes[2], .source_y = sizes[3], .source_width = sizes[4], .source_height = sizes[5],
        .operation = (uint32_t)(painting->has_operation ? painting->operation : source_copy),
        .has_operation = painting->has_operation,
        .fill_style = drawing->fill_style, .fill_color = drawing->fill_color,
    };
    if (surface->paint) return surface->paint(surface->handle, picture, foreign, &out);
    if (!host->window_paint_picture) return 453;
    return host->window_paint_picture(surface->handle, surface->dc, surface->autoredraw, picture, foreign, &out);
}
