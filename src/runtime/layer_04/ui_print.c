#include "ui_drawing.h"
#include "../layer_00/floating.h"

#include <math.h>

/* Print, TextWidth and TextHeight. The rules are those of
   llvm/audits/vb6-graphics/2026-12-24-print. Everything here is in pixels. */

enum { ZONE = 14, TAB_STOP = 8 };

typedef struct {
    const UiSurface *surface;
    int32_t left; /* Where the coordinate 0 is. Lines and columns start there. */
    int32_t x, y;
    int32_t height, average; /* Of a line and of a character. */
    int measuring;
    double pixel_twips[2];
} Printer;

static int32_t host_text(
    VbaUiTextSize *size, const Printer *printer, const uint16_t *text, uint32_t length, int draw
) {
    const UiSurface *surface = printer->surface;
    VbaUiText what = {
        .text = text, .length = length, .x = printer->x, .y = printer->y,
        .color = surface->fore_color, .back_color = surface->back_color,
        .opaque = !surface->drawing->font_transparent, .draw = draw,
        .font = surface->font, .foreign_font = surface->foreign_font,
    };
    if (surface->text) return surface->text(surface->handle, &what, size);
    const VbaUiHost *host = ui_default_host();
    if (!host->window_text) return 453;
    return host->window_text(surface->handle, surface->dc, surface->autoredraw, &what, size);
}

static int32_t printer_new(Printer *out, const UiSurface *surface, int measuring) {
    const UiDrawing *drawing = surface->drawing;
    *out = (Printer){.surface = surface, .measuring = measuring};
    for (int axis = 0; axis < 2; axis++) {
        out->pixel_twips[axis] = ui_pixel_twips(&drawing->scale, axis);
    }
    if (!measuring) {
        out->left = ui_device_pixel(&drawing->scale, ui_scale_twips(&drawing->scale, 0, 0), 0);
        out->x = ui_device_pixel(&drawing->scale, drawing->at[0], 0);
        out->y = ui_device_pixel(&drawing->scale, drawing->at[1], 1);
    }
    VbaUiTextSize size;
    int32_t error = host_text(&size, out, NULL, 0, 0);
    if (error) return error;
    out->height = size.height;
    out->average = size.average > 0 ? size.average : 1;
    return 0;
}

static void next_line(Printer *printer) {
    printer->x = printer->left;
    printer->y += printer->height;
}

/* Text without control characters that have a meaning here. */
static int32_t print_run(Printer *printer, const uint16_t *text, uint32_t length) {
    if (!length) return 0;
    VbaUiTextSize size;
    int32_t error = host_text(&size, printer, text, length, !printer->measuring);
    if (error) return error;
    printer->x += size.width;
    return 0;
}

/* Returns the greatest width of a line in *widest. */
static int32_t print_text_lines(Printer *printer, const uint16_t *text, uint32_t length, int32_t *widest) {
    uint32_t start = 0;
    *widest = 0;
    for (uint32_t i = 0; i < length; i++) {
        uint16_t c = text[i];
        if (c != '\r' && c != '\n' && c != '\t') continue;
        int32_t error = print_run(printer, text + start, i - start);
        if (error) return error;
        if (c == '\t') {
            int32_t stop = TAB_STOP * printer->average;
            printer->x = printer->left + ((printer->x - printer->left) / stop + 1) * stop;
        } else {
            if (printer->x > *widest) *widest = printer->x;
            next_line(printer);
            if (c == '\r' && i + 1 < length && text[i + 1] == '\n') i++;
        }
        start = i + 1;
    }
    int32_t error = print_run(printer, text + start, length - start);
    if (printer->x > *widest) *widest = printer->x;
    return error;
}

/* The columns in use to the left of the current position. */
static int32_t column(const Printer *printer) {
    int32_t used = printer->x - printer->left;
    return used > 0 ? (used + printer->average - 1) / printer->average : 0;
}

int32_t ui_print(const UiSurface *surface, int16_t kind, int32_t amount, const VbaString *text) {
    uint32_t length = kind == PRINT_TEXT ? vbvrt_bstr_len(text->data) : 0;
    if (kind == PRINT_TEXT && !length) return 0;
    Printer printer;
    int32_t error = printer_new(&printer, surface, 0);
    if (error) return error;
    int32_t *at = surface->drawing->at, y = printer.y, widest;
    int64_t target = 0;
    switch (kind) {
    case PRINT_TEXT:
        error = print_text_lines(&printer, text->data, length, &widest);
        if (error) return error;
        at[1] = (int32_t)vbvrt_round_to_even(printer.y * printer.pixel_twips[1]);
        break;
    case PRINT_LINE:
        next_line(&printer);
        at[1] = (int32_t)vbvrt_round_to_even(printer.y * printer.pixel_twips[1]);
        break;
    case PRINT_ZONE:
        target = (int64_t)(column(&printer) / ZONE + 1) * ZONE;
        break;
    case PRINT_SPACES:
        target = (int64_t)column(&printer) + (amount > 0 ? amount : 0);
        break;
    case PRINT_TAB:
        target = amount > 1 ? amount - 1 : 0;
        if (target * printer.average < printer.x - printer.left) next_line(&printer);
        break;
    default:
        return 5;
    }
    if (kind == PRINT_ZONE || kind == PRINT_SPACES || kind == PRINT_TAB) {
        printer.x = printer.left + (int32_t)(target * printer.average);
        if (printer.y != y) at[1] = (int32_t)vbvrt_round_to_even(printer.y * printer.pixel_twips[1]);
    }
    at[0] = (int32_t)vbvrt_round_to_even(printer.x * printer.pixel_twips[0]);
    return 0;
}

int32_t ui_print_size(float *out, const UiSurface *surface, const VbaString *text, int vertical) {
    Printer printer;
    int32_t error = printer_new(&printer, surface, 1), widest;
    if (!error) error = print_text_lines(&printer, text->data, vbvrt_bstr_len(text->data), &widest);
    if (error) return error;
    double twips = printer.pixel_twips[vertical] * (vertical ? printer.y + printer.height : widest);
    *out = (float)(twips / surface->drawing->scale.units[vertical]);
    return 0;
}
