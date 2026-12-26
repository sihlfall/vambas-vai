#ifndef VBA_LAYER_04_DIALOG_H
#define VBA_LAYER_04_DIALOG_H
#include "../layer_00/strings.h"

/* Dialog strings are borrowed, counted UTF-16 without embedded NULs. Position
   values are twips, with has_x/has_y distinguishing omission from zero.
   Input callbacks produce a fresh owned String (empty on Cancel).
   Callbacks return VBA errors and may reenter compiled code on the UI thread. */
typedef struct {
    VbaString prompt,title,initial,helpfile;
    int32_t buttons,x,y,help_context;
    int has_x,has_y,has_help;
} VbaDialog;
#endif
