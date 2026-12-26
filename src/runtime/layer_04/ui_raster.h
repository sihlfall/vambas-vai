#ifndef VBA_UI_RASTER_H
#define VBA_UI_RASTER_H
#include "ui_host.h"

/* Draws the graphics methods where the system has no GDI. */

#define UI_CANVAS_OPAQUE UINT32_C(0xff000000)

/* The colours of the drawing are RGB values here. */
VBA_INTERNAL int32_t ui_raster_draw(const VbaUiCanvas *canvas, const VbaUiDrawing *drawing);

/* What pixel of source shows at position of target pixels. The sizes are positive. */
VBA_INTERNAL int32_t ui_raster_sample(int32_t position, int32_t target, int32_t source);
/* PaintPicture. Honours the opacity of the picture if transparent, and paints
   its colours otherwise. The colour of the painting is an RGB value here. */
VBA_INTERNAL void ui_raster_paint(
    const VbaUiCanvas *canvas, const VbaUiCanvas *picture, const VbaUiPainting *painting, int transparent
);
#endif
