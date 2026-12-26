#include "ui_raster.h"

#include <math.h>
#include <stdlib.h>

/* The pixels are those of llvm/audits/vb6-graphics/2026-12-24-vb6-wine. */

enum { MASK_FILL = 1, MASK_PEN = 2 };

/* Which pixels a drawing changes. Each is combined with the canvas only once,
   however often the outline passes over it. */
typedef struct {
    int32_t left, top, width, height;
    uint8_t *marks;
} UiMask;

typedef struct {
    UiMask *mask;
    int width, style;
    unsigned step; /* The position in the dash pattern. */
} UiPen;

static int32_t least(int32_t a, int32_t b) {
    return a < b ? a : b;
}

static int32_t most(int32_t a, int32_t b) {
    return a > b ? a : b;
}

static void mark_row(UiMask *mask, int64_t left, int64_t right, int64_t y, uint8_t mark) {
    if (y < mask->top || y >= (int64_t)mask->top + mask->height) return;
    if (left < mask->left) left = mask->left;
    if (right >= (int64_t)mask->left + mask->width) right = (int64_t)mask->left + mask->width - 1;
    uint8_t *row = mask->marks + (size_t)(y - mask->top) * (size_t)mask->width;
    for (int64_t x = left; x <= right; x++) row[x - mask->left] |= mark;
}

/* Whether the pen is down at this step of a dash pattern. */
static int pen_down(int style, unsigned step) {
    static const uint8_t patterns[][6] = {
        [1] = {18, 6, 18, 6, 18, 6}, [2] = {3, 3, 3, 3, 3, 3}, [3] = {9, 6, 3, 6, 9, 6}, [4] = {9, 3, 3, 3, 3, 3},
    };
    static const uint8_t lengths[] = {[1] = 24, [2] = 6, [3] = 24, [4] = 24};
    if (style < 1 || style > 4) return 1;
    step %= lengths[style];
    for (int i = 0;; i++) {
        if (step < patterns[style][i]) return i % 2 == 0;
        step -= patterns[style][i];
    }
}

/* A wide pen is a disc, and its lines have no dashes. */
static void touch(UiPen *pen, int64_t x, int64_t y) {
    int width = pen->width;
    if (width == 1) {
        if (pen_down(pen->style, pen->step++)) mark_row(pen->mask, x, x, y, MASK_PEN);
        return;
    }
    const UiMask *mask = pen->mask;
    int64_t top = y - width / 2;
    int64_t from = top < mask->top ? mask->top - top : 0;
    int64_t end = (int64_t)mask->top + mask->height - top;
    if (end > width) end = width;
    for (int64_t row = from; row < end; row++) {
        /* In half pixels from the middle of the disc. */
        double dy = (double)(2 * row - width + 1);
        double reach = sqrt((double)width * width - 1 - dy * dy);
        int64_t inset = (int64_t)floor((width - 1 - reach) / 2) + 1;
        if (inset < 0) inset = 0;
        int64_t left = x - width / 2;
        mark_row(pen->mask, left + inset, left + width - 1 - inset, top + row, MASK_PEN);
    }
}

/* The steps from which to which a line passes the mask in its main direction. */
static void visible_steps(int64_t *first, int64_t *last, int64_t start, int direction, int64_t low, int64_t high) {
    int64_t from = direction > 0 ? low - start : start - high;
    int64_t to = direction > 0 ? high - start : start - low;
    if (*first < from) *first = from;
    if (*last > to) *last = to;
}

/* A thin line leaves out its last pixel. Halves are rounded to the left and up. */
static void draw_line(UiPen *pen, int64_t x1, int64_t y1, int64_t x2, int64_t y2) {
    int64_t dx = x2 - x1, dy = y2 - y1;
    int64_t steps = llabs(dx) > llabs(dy) ? llabs(dx) : llabs(dy);
    int64_t first = 0, last = pen->width == 1 ? steps - 1 : steps;
    const UiMask *mask = pen->mask;
    if (llabs(dx) == steps) {
        visible_steps(
            &first, &last, x1, dx < 0 ? -1 : 1,
            (int64_t)mask->left - pen->width, (int64_t)mask->left + mask->width + pen->width
        );
    } else {
        visible_steps(
            &first, &last, y1, dy < 0 ? -1 : 1,
            (int64_t)mask->top - pen->width, (int64_t)mask->top + mask->height + pen->width
        );
    }
    unsigned phase = pen->step;
    for (int64_t i = first; i <= last; i++) {
        double along = steps ? (double)i / (double)steps : 0;
        int64_t x = llabs(dx) == steps ? x1 + (dx < 0 ? -i : i) : x1 + (int64_t)ceil(along * (double)dx - 0.5);
        int64_t y = llabs(dy) == steps ? y1 + (dy < 0 ? -i : i) : y1 + (int64_t)ceil(along * (double)dy - 0.5);
        pen->step = phase + (unsigned)i;
        touch(pen, x, y);
    }
    pen->step = phase + (unsigned)steps;
}

/* The outline goes counterclockwise from the top right corner. */
static void draw_box(UiPen *pen, int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    if (x1 == x2 && y1 == y2) {
        touch(pen, x1, y1);
        return;
    }
    draw_line(pen, x2, y1, x1, y1);
    draw_line(pen, x1, y1, x1, y2);
    draw_line(pen, x1, y2, x2, y2);
    draw_line(pen, x2, y2, x2, y1);
}

/* An ellipse, and the part of its outline that is drawn. */
typedef struct {
    int32_t left, right; /* The middle, which is two pixels wide for an even width. */
    int32_t top, bottom;
    double a, b;
    int whole;
    double start, sweep; /* Counterclockwise from the right. */
} UiEllipse;

static double direction(const UiEllipse *ellipse, double x, double y) {
    double dx = x - (ellipse->left + ellipse->right) / 2.0;
    double dy = (ellipse->top + ellipse->bottom) / 2.0 - y;
    double angle = atan2(dy * (ellipse->a > 0 ? ellipse->a : 1), dx * (ellipse->b > 0 ? ellipse->b : 1));
    return angle < 0 ? angle + 2 * 3.14159265358979323846 : angle;
}

static UiEllipse ellipse_new(const VbaUiDrawing *drawing, int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    int32_t a = (x2 - x1) / 2, b = (y2 - y1) / 2;
    UiEllipse out = {
        .left = x1 + a, .right = x2 - a, .top = y1 + b, .bottom = y2 - b, .a = a, .b = b,
        .whole = drawing->kind == VBA_UI_DRAW_ELLIPSE,
    };
    if (out.whole) return out;
    out.start = direction(&out, drawing->start_x, drawing->start_y);
    out.sweep = direction(&out, drawing->end_x, drawing->end_y) - out.start;
    if (out.sweep <= 0) out.sweep += 2 * 3.14159265358979323846;
    return out;
}

static int in_sweep(const UiEllipse *ellipse, double x, double y) {
    if (ellipse->whole) return 1;
    double angle = direction(ellipse, x, y) - ellipse->start;
    if (angle < 0) angle += 2 * 3.14159265358979323846;
    return angle < ellipse->sweep;
}

static double ellipse_error(const UiEllipse *ellipse, double x, double y) {
    double a = ellipse->a * ellipse->a, b = ellipse->b * ellipse->b;
    return fabs(b * x * x + a * y * y - a * b);
}

/* From the right end of a quarter to its top, the outline takes the neighbour
   that is closest to the ellipse. Returns 0 at the top. */
static int ellipse_step(const UiEllipse *ellipse, int32_t *x, int32_t *y) {
    if (*x <= 0) return 0;
    double both = ellipse_error(ellipse, *x - 1, *y + 1);
    double across = ellipse_error(ellipse, *x - 1, *y);
    double up = ellipse_error(ellipse, *x, *y + 1);
    if (both <= across && both <= up) {
        --*x;
        ++*y;
    } else if (across <= up) {
        --*x;
    } else {
        ++*y;
    }
    return 1;
}

typedef struct {
    int32_t x, y;
} UiPoint;

static int32_t ellipse_quarter(UiPoint **out, size_t *count, const UiEllipse *ellipse) {
    size_t capacity = (size_t)ellipse->a + (size_t)ellipse->b + 2;
    UiPoint *points = malloc(capacity * sizeof(*points));
    if (!points) return 7;
    int32_t x = (int32_t)ellipse->a, y = 0;
    size_t n = 0;
    do {
        points[n++] = (UiPoint){x, y};
    } while (n < capacity && ellipse_step(ellipse, &x, &y));
    *out = points;
    *count = n;
    return 0;
}

static void touch_ellipse(UiPen *pen, const UiEllipse *ellipse, int64_t x, int64_t y) {
    if (in_sweep(ellipse, (double)x, (double)y)) touch(pen, x, y);
}

static void draw_ellipse(UiPen *pen, const UiEllipse *ellipse, const UiPoint *points, size_t count) {
    for (size_t i = 0; i < count; i++) {
        touch_ellipse(pen, ellipse, (int64_t)ellipse->right + points[i].x, (int64_t)ellipse->top - points[i].y);
    }
    for (size_t i = count - 1; i-- > 0;) {
        touch_ellipse(pen, ellipse, (int64_t)ellipse->left - points[i].x, (int64_t)ellipse->top - points[i].y);
    }
    for (size_t i = 1; i < count; i++) {
        touch_ellipse(pen, ellipse, (int64_t)ellipse->left - points[i].x, (int64_t)ellipse->bottom + points[i].y);
    }
    for (size_t i = count - 1; i-- > 1;) {
        touch_ellipse(pen, ellipse, (int64_t)ellipse->right + points[i].x, (int64_t)ellipse->bottom + points[i].y);
    }
}

static void fill_ellipse_row(UiMask *mask, const UiEllipse *ellipse, int64_t x, int64_t y) {
    int64_t left = ellipse->left - x, right = ellipse->right + x;
    if (ellipse->whole) {
        mark_row(mask, left, right, y, MASK_FILL);
        return;
    }
    if (y < mask->top || y >= (int64_t)mask->top + mask->height) return;
    if (left < mask->left) left = mask->left;
    if (right >= (int64_t)mask->left + mask->width) right = (int64_t)mask->left + mask->width - 1;
    for (int64_t at = left; at <= right; at++) {
        if (in_sweep(ellipse, (double)at, (double)y)) mark_row(mask, at, at, y, MASK_FILL);
    }
}

static void fill_ellipse(UiMask *mask, const UiEllipse *ellipse, const UiPoint *points, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (i && points[i].y == points[i - 1].y) continue;
        fill_ellipse_row(mask, ellipse, points[i].x, (int64_t)ellipse->top - points[i].y);
        if (points[i].y || ellipse->top != ellipse->bottom) {
            fill_ellipse_row(mask, ellipse, points[i].x, (int64_t)ellipse->bottom + points[i].y);
        }
    }
}

static int32_t draw_round(UiPen *pen, const VbaUiDrawing *drawing, int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    UiEllipse ellipse = ellipse_new(drawing, x1, y1, x2, y2);
    UiPoint *points;
    size_t count;
    int32_t error = ellipse_quarter(&points, &count, &ellipse);
    if (error) return error;
    if (drawing->fill_style != 1 && drawing->kind != VBA_UI_DRAW_ARC) {
        fill_ellipse(pen->mask, &ellipse, points, count);
    }
    if (drawing->style != 5) draw_ellipse(pen, &ellipse, points, count);
    if (drawing->style != 5 && drawing->kind == VBA_UI_DRAW_PIE) {
        int32_t x = ellipse.left, y = ellipse.top;
        draw_line(pen, x, y, drawing->start_x, drawing->start_y);
        draw_line(pen, x, y, drawing->end_x, drawing->end_y);
    }
    free(points);
    return 0;
}

/* Whether a fill style colours this pixel. The hatches start at the corner of the canvas. */
static int hatched(int style, int32_t x, int32_t y) {
    int across = y % 8 == 3, down = x % 8 == 4;
    int falling = x % 8 == y % 8, rising = (x + y) % 8 == 7;
    switch (style) {
    case 2: return across;
    case 3: return down;
    case 4: return falling;
    case 5: return rising;
    case 6: return across || down;
    case 7: return falling || rising;
    }
    return 1;
}

/* Paints a pixel whose top byte is its opacity. */
static void blend(uint32_t *screen, uint32_t source) {
    unsigned opacity = source >> 24;
    if (!opacity) return;
    uint32_t color = UI_CANVAS_OPAQUE;
    for (int shift = 0; shift < 24; shift += 8) {
        unsigned over = (source >> shift) & 255, under = (*screen >> shift) & 255;
        color |= (uint32_t)((over * opacity + under * (255 - opacity) + 127) / 255) << shift;
    }
    *screen = color;
}

/* The modes are the 16 combinations of the pen and the screen, from 1. */
static uint32_t combine(int mode, uint32_t pen, uint32_t screen) {
    uint32_t out;
    switch (mode) {
    case 1: out = 0; break;
    case 2: out = ~(pen | screen); break;
    case 3: out = ~pen & screen; break;
    case 4: out = ~pen; break;
    case 5: out = pen & ~screen; break;
    case 6: out = ~screen; break;
    case 7: out = pen ^ screen; break;
    case 8: out = ~(pen & screen); break;
    case 9: out = pen & screen; break;
    case 10: out = ~(pen ^ screen); break;
    case 11: return screen;
    case 12: out = ~pen | screen; break;
    case 14: out = pen | ~screen; break;
    case 15: out = pen | screen; break;
    case 16: out = UINT32_MAX; break;
    default: out = pen; break;
    }
    return out | UI_CANVAS_OPAQUE;
}

static void apply(const VbaUiCanvas *canvas, const UiMask *mask, const VbaUiDrawing *drawing) {
    const uint8_t *mark = mask->marks;
    for (int32_t y = mask->top; y < mask->top + mask->height; y++) {
        uint32_t *row = canvas->pixels + (size_t)y * (size_t)canvas->width;
        for (int32_t x = mask->left; x < mask->left + mask->width; x++, mark++) {
            if (*mark & MASK_PEN) {
                row[x] = combine(drawing->mode, (uint32_t)drawing->color, row[x]);
            } else if (*mark && hatched(drawing->fill_style, x, y)) {
                row[x] = combine(drawing->mode, (uint32_t)drawing->fill_color, row[x]);
            }
        }
    }
}

/* The part of the canvas that a drawing can change. */
static UiMask reach(const VbaUiCanvas *canvas, const VbaUiDrawing *drawing) {
    int64_t margin = drawing->width > 1 ? drawing->width : 0;
    int64_t left = least(drawing->x1, drawing->x2) - margin;
    int64_t top = least(drawing->y1, drawing->y2) - margin;
    int64_t right = most(drawing->x1, drawing->x2) + margin;
    int64_t bottom = most(drawing->y1, drawing->y2) + margin;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right >= canvas->width) right = canvas->width - 1;
    if (bottom >= canvas->height) bottom = canvas->height - 1;
    if (left > right || top > bottom) return (UiMask){0};
    return (UiMask){
        .left = (int32_t)left, .top = (int32_t)top,
        .width = (int32_t)(right - left + 1), .height = (int32_t)(bottom - top + 1),
    };
}

int32_t ui_raster_draw(const VbaUiCanvas *canvas, const VbaUiDrawing *drawing) {
    UiMask mask = reach(canvas, drawing);
    if (!mask.width) return 0;
    mask.marks = calloc((size_t)mask.width, (size_t)mask.height);
    if (!mask.marks) return 7;
    UiPen pen = {.mask = &mask, .width = drawing->width, .style = drawing->style};
    int32_t error = 0;
    if (drawing->kind == VBA_UI_DRAW_LINE) {
        if (drawing->style != 5) draw_line(&pen, drawing->x1, drawing->y1, drawing->x2, drawing->y2);
    } else {
        int32_t x1 = least(drawing->x1, drawing->x2), x2 = most(drawing->x1, drawing->x2);
        int32_t y1 = least(drawing->y1, drawing->y2), y2 = most(drawing->y1, drawing->y2);
        if (drawing->style == 6 && drawing->width > 1) {
            /* The whole width of the pen is inside the shape. */
            int before = drawing->width / 2, after = drawing->width - 1 - before;
            x1 = least(x1 + before, x2);
            y1 = least(y1 + before, y2);
            x2 = most(x2 - after, x1);
            y2 = most(y2 - after, y1);
        }
        if (drawing->kind != VBA_UI_DRAW_BOX) {
            error = draw_round(&pen, drawing, x1, y1, x2, y2);
        } else {
            if (drawing->fill_style != 1) {
                for (int64_t y = (int64_t)y1 + 1; y < y2; y++) {
                    mark_row(&mask, (int64_t)x1 + 1, (int64_t)x2 - 1, y, MASK_FILL);
                }
            }
            if (drawing->style != 5) draw_box(&pen, x1, y1, x2, y2);
        }
    }
    if (!error) apply(canvas, &mask, drawing);
    free(mask.marks);
    return error;
}

int32_t ui_raster_sample(int32_t position, int32_t target, int32_t source) {
    int64_t at = (int64_t)position, n = target, size = source;
    if (n >= size) return (int32_t)(((2 * at + 1) * size - 1) / (2 * n));
    return (int32_t)((2 * (at + 1) * size - n - 1) / (2 * n));
}

/* The operation has a bit for each combination of the pattern, the picture and
   the canvas. */
static uint32_t ternary(unsigned operation, uint32_t pattern, uint32_t source, uint32_t screen) {
    uint32_t out = 0;
    for (int i = 0; i < 8; i++) {
        if (!(operation >> i & 1)) continue;
        out |= (i & 4 ? pattern : ~pattern) & (i & 2 ? source : ~source) & (i & 1 ? screen : ~screen);
    }
    return out | UI_CANVAS_OPAQUE;
}

/* What VB6 does instead where the fill style leaves a pixel empty. The four
   named operations with a pattern lose it, and it is black in the others. */
static unsigned without_pattern(unsigned operation) {
    switch (operation) {
    case 0xf0: /* PatCopy */
    case 0x5a: return 0xaa; /* PatInvert: the screen */
    case 0xfb: return 0xee; /* PatPaint: picture or screen */
    case 0xc0: return 0xcc; /* MergeCopy: the picture */
    }
    return operation;
}

/* The steps along an axis whose pixels lie on the canvas. */
static void painted_steps(int64_t *first, int64_t *end, int32_t start, int32_t size, int32_t limit) {
    int64_t count = size < 0 ? -(int64_t)size : size;
    *first = size < 0 ? (int64_t)start - limit + 1 : -(int64_t)start;
    *end = size < 0 ? (int64_t)start + 1 : (int64_t)limit - start;
    if (*first < 0) *first = 0;
    if (*end > count) *end = count;
}

/* The position in the picture for a step, or -1 outside of it. */
static int32_t source_position(int64_t step, int32_t size, int32_t start, int32_t source, int32_t limit) {
    int32_t offset = ui_raster_sample((int32_t)step, abs(size), abs(source));
    int64_t at = source < 0 ? (int64_t)start - offset : (int64_t)start + offset;
    return at >= 0 && at < limit ? (int32_t)at : -1;
}

void ui_raster_paint(
    const VbaUiCanvas *canvas, const VbaUiCanvas *picture, const VbaUiPainting *painting, int transparent
) {
    unsigned operation = painting->operation >> 16 & 0xff, hollow = without_pattern(operation);
    uint32_t color = (uint32_t)painting->fill_color;
    int64_t left, right, top, bottom;
    painted_steps(&left, &right, painting->x, painting->width, canvas->width);
    painted_steps(&top, &bottom, painting->y, painting->height, canvas->height);
    for (int64_t row = top; row < bottom; row++) {
        int32_t from_y = source_position(
            row, painting->height, painting->source_y, painting->source_height, picture->height
        );
        if (from_y < 0) continue;
        int32_t y = (int32_t)(painting->height < 0 ? painting->y - row : painting->y + row);
        for (int64_t column = left; column < right; column++) {
            int32_t from_x = source_position(
                column, painting->width, painting->source_x, painting->source_width, picture->width
            );
            if (from_x < 0) continue;
            int32_t x = (int32_t)(painting->width < 0 ? painting->x - column : painting->x + column);
            uint32_t source = picture->pixels[(size_t)from_y * (size_t)picture->width + (size_t)from_x];
            uint32_t *screen = canvas->pixels + (size_t)y * (size_t)canvas->width + (size_t)x;
            if (transparent) {
                blend(screen, source);
                continue;
            }
            int filled = painting->fill_style != 1 && hatched(painting->fill_style, x, y);
            *screen = ternary(filled ? operation : hollow, filled ? color : 0, source, *screen);
        }
    }
}
