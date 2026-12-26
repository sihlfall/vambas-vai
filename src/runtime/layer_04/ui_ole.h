#ifndef VBA_UI_OLE_H
#define VBA_UI_OLE_H

#include "ui_host.h"

/* Whether a drag of the DataObject would offer any format. */
int ui_ole_has_data(VbaObject *data);

#ifdef _WIN32
int32_t ui_ole_register(void **out, void *hwnd, VbaUiOleTarget target, void *context);
void ui_ole_revoke(void **registration);
int32_t ui_ole_drag(
    int32_t *out, void *hwnd, VbaObject *data, int32_t effects,
    VbaUiOleFeedback feedback, void *context
);
int32_t ui_ole_export_data(void **out, VbaObject *data);
/* Ends the drag of an incoming DataObject: releases the source and makes every
   later use of the object fail with 425, as in VB6. */
void ui_ole_end_data(VbaObject *data);
/* A picture as new clipboard data. A bitmap becomes a device-independent bitmap in
   global memory for CF_DIB, its palette handle or NULL for CF_PALETTE, and
   otherwise a bitmap handle. A metafile becomes a METAFILEPICT in global memory or
   an enhanced metafile handle, for the one format of its type. Without out, only
   checks the picture. Returns 461 for other pictures and formats. */
int32_t ui_picture_data(void **out, VbaObject *picture, int16_t format);
/* A copy of a palette handle, or NULL if it is none. */
void *ui_palette_copy(void *palette);
/* Takes ownership of the supplied palette (which may be NULL) and wraps it
   in a one-pixel bitmap. */
int32_t ui_palette_picture(VbaUiPicture *out, void *palette);
void ui_picture_drop_palette(VbaUiPicture *picture);
/* Makes a copy of clipboard data, a METAFILEPICT in global memory or an enhanced
   metafile handle, the content of an empty picture. */
int32_t ui_metafile_copy(VbaUiPicture *out, void *data, int16_t format);
/* The same for the content of a file: a placeable or an enhanced metafile. Returns
   481 for anything else. */
int32_t ui_metafile_read(VbaUiPicture *out, const uint8_t *data, size_t size);
/* The handle and the size in units of 0.01 mm. */
int32_t ui_metafile_values(const VbaUiPicture *picture, int32_t *handle, int32_t *width, int32_t *height);
#endif

#endif
