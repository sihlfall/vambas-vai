#ifndef VBA_UI_H
#define VBA_UI_H
#include "../layer_02/objects.h"

/* Experimental Forms runtime. Objects can be created without a display; Show
   realizes native resources and returns 429 if the UI backend is unavailable.
   Use only on one UI thread. Compiled native classes back the supported
   .frm subset; these are not registered VB6 COM controls. Fresh outputs commit
   on success. */
int32_t ui_doevents(void *error);
int32_t ui_form_show(VbaObject *form);
int32_t ui_form_close(VbaObject *form);
int32_t ui_form_pump(void *error,VbaObject *form);
/* Show and dispatch native events until Hide/Close, host quit or a handler
   error. Blocks in the toolkit when idle, holding the Form alive. */
int32_t ui_form_run(void *error,VbaObject *form);
int32_t ui_button_click(void *error,VbaObject *button);
/* Borrowed GTK widget/HWND; NULL before realization or after Close. */
void *ui_native_handle(VbaObject *object);
const char *ui_backend(void);
int32_t ui_container_get(VbaObject **out, VbaObject *form, VbaObject *surface);
int32_t ui_container_resolve(VbaObject **out, VbaObject *form, VbaObject *value);

/* Pin existing Forms across a host event loop; consume pending event errors
   before releasing them. Scope is opaque to dialog and DoEvents wrappers. */
VBA_INTERNAL int32_t ui_begin(void **scope);
VBA_INTERNAL int32_t ui_end(void *error,void *scope);

#endif
