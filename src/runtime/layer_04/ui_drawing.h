#ifndef VBA_UI_DRAWING_H
#define VBA_UI_DRAWING_H
#include "ui_host.h"

/* The scale and the graphics methods of forms, picture boxes and UserControls.
   The rules are those of llvm/audits/vb6-graphics/2026-12-24-vb6-wine. */

/* The coordinates of a container. The array index is 1 for the vertical axis. */
typedef struct {
    int16_t mode; /* ScaleMode */
    double units[2]; /* The twips in a unit; negative if the axis is reversed. */
    double pixel_twips[2]; /* A device pixel, or zero for the UI host default. */
    double origin[2]; /* The coordinates of the top left corner. */
} UiScale;

typedef struct {
    UiScale scale;
    int32_t at[2]; /* CurrentX and CurrentY, in twips from the top left corner. */
    int16_t width, style, mode, fill_style;
    int32_t fill_color;
    int16_t font_transparent;
} UiDrawing;

/* What the methods draw on. */
typedef struct {
    UiDrawing *drawing;
    void *handle, *dc;
    int autoredraw;
    int32_t fore_color, back_color;
    const VbaUiFont *font;
    VbaObject *foreign_font; /* Takes the place of font. */
    int32_t client[2]; /* The size of the inside, in twips. */
    int32_t (*text)(void *device, const VbaUiText *text, VbaUiTextSize *out);
    int32_t (*draw)(void *device, const VbaUiDrawing *drawing);
    int32_t (*paint)(void *device, VbaUiPicture *picture, VbaObject *foreign, const VbaUiPainting *painting);
} UiSurface;

/* The numbers of runtime/layer_04/classes/shared/Drawing.vb. */
enum UiDrawingField {
    DRAWING_CURRENT_X, DRAWING_CURRENT_Y, DRAWING_WIDTH, DRAWING_STYLE, DRAWING_MODE,
    DRAWING_FILL_STYLE, DRAWING_FILL_COLOR, DRAWING_SCALE_MODE, DRAWING_SCALE_LEFT, DRAWING_SCALE_TOP,
    DRAWING_SCALE_WIDTH, DRAWING_SCALE_HEIGHT, DRAWING_FONT_TRANSPARENT
};

/* A graphics statement, as lowering/graphics.go passes it. */
enum UiGraphicsKind { GRAPHICS_LINE, GRAPHICS_PSET, GRAPHICS_CIRCLE, GRAPHICS_SCALE };
enum UiGraphicsFlags {
    GRAPHICS_START = 1, GRAPHICS_STEP_START = 2, GRAPHICS_STEP_END = 4, GRAPHICS_COLOR = 8,
    GRAPHICS_START_ANGLE = 16, GRAPHICS_END_ANGLE = 32, GRAPHICS_ASPECT = 64,
    GRAPHICS_BOX = 128, GRAPHICS_FILLED = 256
};
typedef struct {
    int16_t kind, flags;
    float x1, y1, x2, y2; /* x2 is the radius of a circle. */
    int32_t color;
    float start, end, aspect;
} UiGraphics;

/* What an item of a Print statement does. See lowering/print.go. The amount
   belongs to TAB and SPACES. */
enum UiPrintKind { PRINT_ZONE, PRINT_TAB, PRINT_SPACES, PRINT_TEXT, PRINT_LINE };
VBA_INTERNAL int32_t ui_print(const UiSurface *surface, int16_t kind, int32_t amount, const VbaString *text);
/* TextWidth and TextHeight. */
VBA_INTERNAL int32_t ui_print_size(float *out, const UiSurface *surface, const VbaString *text, int vertical);

/* PaintPicture. The sizes are width1, height1, x2, y2, width2 and height2, with
   a bit in given for each that the program passed. */
typedef struct {
    float x, y;
    float sizes[6];
    unsigned given;
    int32_t operation;
    int has_operation;
    int32_t natural[2]; /* The size of the picture in pixels. */
} UiPainting;
VBA_INTERNAL int32_t ui_prepare_painting(
    UiPainting *out, VbaUiPicture **local_picture, VbaObject **foreign, VbaObject *picture, float x, float y,
    VbaVariant *const *options, const VbaLocale *locale
);
VBA_INTERNAL int32_t ui_drawing_paint(
    const UiSurface *surface, VbaUiPicture *picture, VbaObject *foreign, const UiPainting *painting
);

VBA_INTERNAL UiDrawing ui_drawing_new(void);
VBA_INTERNAL int32_t ui_drawing_home(UiDrawing *drawing);
VBA_INTERNAL int32_t ui_drawing_get(double *out, const UiSurface *surface, int16_t field);
VBA_INTERNAL int32_t ui_drawing_set(const UiSurface *surface, int16_t field, double value);
VBA_INTERNAL int32_t ui_drawing_draw(const UiSurface *surface, const UiGraphics *graphics);
VBA_INTERNAL int32_t ui_drawing_point(int32_t *out, const UiSurface *surface, float x, float y);

/* For ui_scale_distance, whatever the mode is. */
#define UI_SCALE_CURRENT INT32_MIN

/* The scale of a mode from 1 to 7. */
VBA_INTERNAL UiScale ui_scale_new(int16_t mode);
/* Rounded half to even. */
VBA_INTERNAL int32_t ui_drawing_pixel(double twips);
VBA_INTERNAL double ui_pixel_twips(const UiScale *scale, int vertical);
VBA_INTERNAL int32_t ui_device_pixel(const UiScale *scale, double twips, int vertical);
VBA_INTERNAL float ui_scale_position(const UiScale *scale, double twips, int vertical);
VBA_INTERNAL double ui_scale_twips(const UiScale *scale, double position, int vertical);
/* ScaleX and ScaleY. Mode 0 stands for the scale of the container itself. */
VBA_INTERNAL int32_t ui_scale_distance(
    float *out, const UiScale *scale, float distance, int32_t from, int32_t to, int vertical
);
#endif
