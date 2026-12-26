#ifndef VBA_UI_SHAPES_H
#define VBA_UI_SHAPES_H
#include "ui_control.h"

/* Line and Shape have no window. The container draws them on its background, and
   a label or image draws those that are in front of it once more. */

/* The numbers of runtime/layer_04/classes/shared/Graphic.vb. */
enum UiShapeOption {
    SHAPE_BORDER_STYLE, SHAPE_BORDER_WIDTH, SHAPE_BORDER_COLOR, SHAPE_DRAW_MODE,
    SHAPE_SHAPE, SHAPE_BACK_STYLE, SHAPE_BACK_COLOR, SHAPE_FILL_STYLE, SHAPE_FILL_COLOR,
    SHAPE_OPTIONS
};
struct UiShape {
    int32_t options[SHAPE_OPTIONS];
    int32_t ends[4]; /* x1, y1, x2 and y2 of a line, in twips. */
};

VBA_INTERNAL int32_t ui_shapes_initialize(UiControl *control);
/* Has the container of a shape, and what lies on it, drawn again. */
VBA_INTERNAL void ui_shapes_changed(UiControl *control);
/* Lets a new label or image draw the shapes in front of it. */
VBA_INTERNAL void ui_shapes_cover(UiControl *control);
#endif
