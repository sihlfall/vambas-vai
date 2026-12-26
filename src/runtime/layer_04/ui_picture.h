#ifndef VBA_UI_PICTURE_H
#define VBA_UI_PICTURE_H
#include "ui_host.h"

/* Picture files. The rules of LoadPicture are those of
   llvm/audits/vb6-graphics/2026-12-24-pictures. */

/* The arguments of LoadPicture that choose an image of an icon file. */
typedef struct {
    int32_t size; /* vbLPSmall to vbLPCustom */
    int32_t width, height; /* Only for vbLPCustom; 0 if missing. */
} UiPictureChoice;

/* Reads the content of a BMP, GIF, JPEG, icon or cursor file, and on Windows of a
   metafile, into an empty picture. An icon file keeps only the chosen image, or all without a choice.
   Returns 481 for anything else. */
VBA_INTERNAL int32_t ui_picture_read(
    VbaUiPicture *out, const uint8_t *data, size_t size, const UiPictureChoice *choice
);
/* The same for the content of a file. Describes the errors 53, 75 and 76 as VB6 does. */
VBA_INTERNAL int32_t ui_picture_load(VbaUiPicture *out, const VbaString *path, const UiPictureChoice *choice);
/* The pixels of a picture with bitmap data. The caller frees them. */
VBA_INTERNAL int32_t ui_picture_pixels(VbaUiCanvas *out, const VbaUiPicture *picture);
#endif
