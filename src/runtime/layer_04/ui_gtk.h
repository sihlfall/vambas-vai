#ifndef VBA_UI_GTK_H
#define VBA_UI_GTK_H
#include "ui_host.h"
#if defined(__linux__)

/* Private to the GTK host. */
typedef struct {
    const VbaUiInput *events;
    void *events_context;
    enum VbaUiClicks clicks;
    unsigned pressed, twice, last_button;
    uint32_t last_time;
    void *bar; /* The menu bar above the client area of a form. */
    void *context;
    void *cursor;
    int minbutton, fixed_position, no_control_box;
} GtkInput;
typedef struct {void *widget,*fixed;VbaUiNotify notify;void *context;void *box,*bar;int menus;
 VbaUiNotify activate,deactivate;GtkInput input;
 void (*form_focus)(void *context, int entering);
 VbaUiResize resize;
 void *parent_fixed, *picture_widget;
 void *shape_widget; /* Lies between the picture and the controls of a picture box. */
 const VbaUiPicture *picture;
 VbaUiShortcut shortcut;
 void *shortcut_context;
 int (*tab)(void *context, int direction);
 int (*key_events)(void *context, enum VbaUiKeyAction action, int16_t *key, int16_t shift, int child);
 void *key_context;
 int keys_connected;
 unsigned consumed_key;
 unsigned post;
 VbaUiNotify posted;
 void (*paint)(void *context, void *dc);
 void *paint_context;
 int painted; /* Refresh has raised Paint for the next drawing. */
 int inset, inner_width, inner_height; /* Of a picture box, without its border. */
} GtkWindow;
typedef struct {void *widget,*fixed;VbaUiNotify notify;void *context;void *label;GtkInput input;int label_border;} GtkButton;

/* Loads GTK if necessary. The library is for dlsym. */
VBA_INTERNAL int32_t ui_gtk_library(void **out);
/* The caller frees the result. */
VBA_INTERNAL int32_t ui_gtk_utf8(char **out, const uint16_t *text, uint32_t length);
/* Lets the host find the input of a widget. */
VBA_INTERNAL void ui_gtk_input(void *widget, GtkInput *input);
VBA_INTERNAL void ui_gtk_end_input(void *widget);
/* Destroys and frees a GtkButton. */
VBA_INTERNAL void ui_gtk_destroy(void *control);
VBA_INTERNAL extern const VbaUiStandardHost ui_gtk_standard;

/* The RGB value of an OLE_COLOR. */
VBA_INTERNAL int32_t ui_gtk_color(uint32_t *out, int32_t value);
/* The caller owns the pixbuf. */
VBA_INTERNAL int32_t ui_gtk_decode_picture(void **out, const VbaUiPicture *picture);
/* The size of the area that a program can draw on. */
VBA_INTERNAL void ui_gtk_client(GtkWindow *window, int *width, int *height);

/* What the graphics methods draw, in ui_drawing_gtk.c. The drawing belongs to
   the widget of the window. */
VBA_INTERNAL int32_t ui_gtk_drawing_new(GtkWindow *window);
VBA_INTERNAL void ui_gtk_drawing_autoredraw(GtkWindow *window, int enabled);
VBA_INTERNAL int32_t ui_gtk_drawing_background(GtkWindow *window, int32_t color);
/* Leaves only the background and the picture. */
VBA_INTERNAL int32_t ui_gtk_drawing_reset(GtkWindow *window);
/* The same in a new image, after another picture has been assigned. */
VBA_INTERNAL int32_t ui_gtk_drawing_picture(GtkWindow *window);
VBA_INTERNAL int32_t ui_gtk_image(void *handle, VbaUiPicture *picture, int16_t *matches);
VBA_INTERNAL int32_t ui_gtk_store_image(void *handle, const VbaUiPicture *image, VbaUiPicture *out);
VBA_INTERNAL void ui_gtk_bitmap_release(VbaUiBitmap *bitmap);
VBA_INTERNAL int32_t ui_gtk_bitmap_pixbuf(void **out, const VbaUiBitmap *bitmap);
/* The caller frees the pixels of the canvas, and the pixbuf has its own. */
VBA_INTERNAL int32_t ui_gtk_canvas_pixbuf(void **out, const VbaUiCanvas *canvas);
VBA_INTERNAL int32_t ui_gtk_pixbuf_canvas(VbaUiCanvas *out, void *pixbuf);
VBA_INTERNAL int32_t ui_gtk_paint_picture(
    void *window, void *dc, int autoredraw, VbaUiPicture *picture, VbaObject *foreign, const VbaUiPainting *painting
);
/* Removes what was drawn without AutoRedraw. */
VBA_INTERNAL void ui_gtk_drawing_refresh(GtkWindow *window);
/* Whether a redraw calls for Paint, and not only for what is drawn already. */
VBA_INTERNAL int ui_gtk_drawing_needs_paint(GtkWindow *window);
VBA_INTERNAL int32_t ui_gtk_clear(void *window, void *dc);
VBA_INTERNAL int32_t ui_gtk_draw(void *window, void *dc, int autoredraw, const VbaUiDrawing *drawing);
VBA_INTERNAL int32_t ui_gtk_text(
    void *window, void *dc, int autoredraw, const VbaUiText *text, VbaUiTextSize *size
);
VBA_INTERNAL int32_t ui_gtk_point(int32_t *out, void *window, void *dc, int autoredraw, int32_t x, int32_t y);
#endif
#endif
