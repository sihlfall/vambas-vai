#ifndef VBA_UI_HOST_H
#define VBA_UI_HOST_H
#include <stdint.h>
#include "dialog.h"
#include "../layer_00/locale.h"
#include "../layer_02/objects.h"

/* Private UI boundary. All calls belong to the interpreter/compiler host's UI
   thread. Text is counted UTF-16; geometry is in 96-DPI logical pixels.
   Handles and callback contexts are borrowed until destroy. No callback may
   escape through a toolkit frame: the object layer records event errors. */
typedef void (*VbaUiNotify)(void *context);
typedef int (*VbaUiShortcut)(void *context, uint16_t value, int mnemonic, int query_only);
enum VbaUiMouseAction {
    VBA_UI_MOUSE_MOVE, VBA_UI_MOUSE_DOWN, VBA_UI_MOUSE_UP, VBA_UI_MOUSE_CLICK, VBA_UI_MOUSE_DOUBLE_CLICK
};
typedef void (*VbaUiMouse)(
    void *context, enum VbaUiMouseAction action, int16_t button, int16_t shift, int32_t x, int32_t y
);
enum VbaUiKeyAction { VBA_UI_KEY_DOWN, VBA_UI_KEY_PRESS, VBA_UI_KEY_UP };
/* What the native control reports about itself, unlike raw input. */
enum VbaUiChange {
    VBA_UI_CLICKED, VBA_UI_DOUBLE_CLICKED, VBA_UI_CHANGED, VBA_UI_SCROLLED, VBA_UI_DROPPED_DOWN, VBA_UI_ITEM_CHECKED
};
/* How a control turns mouse buttons into clicks. */
enum VbaUiClicks {
    VBA_UI_CLICKS_INSIDE, /* A release inside is a click. The control does nothing itself. */
    VBA_UI_CLICKS_TEXT,   /* A release is a click. */
    VBA_UI_CLICKS_LIST,   /* The control reports its clicks. */
    VBA_UI_CLICKS_BUTTON  /* So does this one, and a second press is no double click. */
};
/* Input for a VB control. A nonzero result keeps the input from the native
   control. A key is a virtual key code or, for a press, an ANSI character. The
   callback can change it, and zero discards it. */
typedef struct {
    int (*mouse)(
        void *context, enum VbaUiMouseAction action, int16_t button, int16_t shift, int32_t x, int32_t y
    );
    void (*key)(void *context, enum VbaUiKeyAction action, int16_t *key, int16_t shift);
    void (*focus)(void *context);
    void (*change)(void *context, enum VbaUiChange change, int32_t item);
    int32_t (*validate)(void *context);
    /* A press of the left button that can start a drag. The mouse callback does this itself. */
    int (*press)(void *context, int32_t x, int32_t y);
} VbaUiInput;
typedef void (*VbaUiResize)(void *context, int32_t width, int32_t height);
/* object is the DataObject of the current drag. The first event that needs one
   stores a new reference there; the caller owns it and ends it with the drag. */
typedef void (*VbaUiOleTarget)(
    void *context, void *data, VbaObject **object, int32_t *effect, int16_t button, int16_t shift,
    int32_t x, int32_t y, int16_t state, int drop
);
typedef int (*VbaUiOleFeedback)(void *context, int32_t effect);
typedef void (*VbaUiClassicTarget)(void *context, void *source, int32_t x, int32_t y, int16_t state, int drop);
typedef struct { int32_t left,top,width,height; } VbaUiRect;
typedef struct VbaUiBitmap VbaUiBitmap;
typedef struct {
    int32_t width, height;
    uint32_t *pixels; /* 0xffBBGGRR, row by row from the top. */
} VbaUiCanvas;
/* The data is an icon, a cursor or an uncompressed BMP file of 24 or 32 bits a pixel. */
typedef struct {
    const uint8_t *data;
    size_t size;
    int cursor;
    int transparent; /* The fourth byte of a pixel of the BMP file is its opacity. */
    int32_t bitmap_width, bitmap_height;
    uint32_t bitmap_offset;
    VbaUiBitmap *bitmap;
    void *handle;
    void *palette; /* Of a bitmap on Windows, for programs that ask for hPal. */
    int owns_palette;
    int16_t metafile; /* The Type of a metafile, which only dispatch holds, or 0. */
    VbaObject *dispatch; /* The picture as an OLE object. */
} VbaUiPicture;

/* The directory has already been bounds checked by the picture loader. */
static inline const uint8_t *ui_picture_entry(const uint8_t *data) {
    const uint8_t *best = data + 6;
    unsigned best_area = 0;
    unsigned entries = data[4] | data[5] << 8;
    for (unsigned i = 0; i < entries; i++) {
        const uint8_t *entry = data + 6 + 16 * i;
        unsigned area = (entry[0] ? entry[0] : 256) * (entry[1] ? entry[1] : 256);
        if (area > best_area) {
            best = entry;
            best_area = area;
        }
    }
    return best;
}
typedef struct {
    VbaString name;
    int64_t size;
    int16_t charset, weight, italic, underline, strikethrough;
} VbaUiFont;

/* A piece of a line. With draw, x and y are the top left corner in pixels. */
typedef struct {
    const uint16_t *text;
    uint32_t length;
    int32_t x, y;
    int32_t color, back_color; /* OLE_COLOR values */
    int opaque, draw;
    const VbaUiFont *font;
    VbaObject *foreign_font; /* Takes the place of font. */
} VbaUiText;
typedef struct { int32_t width, height, average; } VbaUiTextSize;
typedef struct {
    VbaString tooltip;
    int16_t alignment, autosize, backstyle, mnemonic, wordwrap, border;
} VbaUiLabel;
enum VbaUiStandardKind {
    VBA_UI_TEXT, VBA_UI_CHECK, VBA_UI_OPTION, VBA_UI_COMBO, VBA_UI_LIST, VBA_UI_SCROLL_BAR,
    VBA_UI_DATA, /* Four buttons around a caption. */
    VBA_UI_BOX   /* An empty area that can have the focus. */
};
/* What a standard control is created with. The numbers are those of VB. */
typedef struct {
    enum VbaUiStandardKind kind;
    int16_t style, alignment, scroll_bars, multi_select, columns, border, appearance;
    int multi_line, keeps_selection, vertical;
    int directories; /* The items of a list box are a path and what is in it. */
} VbaUiStandard;
enum VbaUiStandardOption {
    VBA_UI_MAX_LENGTH, VBA_UI_PASSWORD, VBA_UI_LOCKED, VBA_UI_VALUE, VBA_UI_DROPPED, VBA_UI_TOP,
    VBA_UI_ALIGNMENT, VBA_UI_BORDER, VBA_UI_APPEARANCE, VBA_UI_COLUMNS,
    VBA_UI_TRANSPARENT,
    VBA_UI_CURRENT /* The last item of the path, before the items are added. */
};
/* Calls from the program never report a change. Selections count UTF-16 units. */
typedef struct {
    int32_t (*create)(void **out, void *container, const VbaUiStandard *look);
    void (*destroy)(void *control);
    int32_t (*place)(void *control, VbaUiRect rect, int enabled, int visible);
    int32_t (*set_text)(void *control, const VbaString *text);
    int32_t (*get_text)(void *control, VbaString *out);
    void (*set_selection)(void *control, int32_t start, int32_t length);
    void (*get_selection)(void *control, int32_t *start, int32_t *length);
    int32_t (*replace_selection)(void *control, const VbaString *text);
    int32_t (*set_option)(void *control, enum VbaUiStandardOption option, int32_t value);
    int32_t (*get_option)(void *control, enum VbaUiStandardOption option); /* -1 if unknown. */
    void (*set_range)(void *control, int32_t minimum, int32_t maximum, int32_t small_change, int32_t large_change);
    int32_t (*insert_item)(void *control, int32_t position, const VbaString *text);
    void (*remove_item)(void *control, int32_t position); /* -1 removes all. */
    void (*select_item)(void *control, int32_t position, int selected);
    void (*set_index)(void *control, int32_t position);
    int32_t (*get_index)(void *control);
    int (*item_selected)(void *control, int32_t position);
    int32_t (*text_height)(void *control); /* Of a line in the control's font. */
    /* The place in the text or the item at a point, or -1. */
    int32_t (*position)(void *control, int32_t x, int32_t y);
} VbaUiStandardHost;
/* A Line or Shape in pixels. The numbers and OLE_COLOR values are those of VB6. */
typedef struct {
    int line; /* From the left and top to the right and bottom. */
    int32_t left, top, right, bottom;
    int shape, corner; /* corner is the diameter of a rounded one. */
    int border_style, border_width, draw_mode, fill_style, opaque;
    int32_t border_color, fill_color, back_color;
} VbaUiShape;

/* What a graphics method draws, in pixels. The corners are inside the shape.
   Styles and modes have the numbers of DrawStyle, DrawMode and FillStyle. */
typedef enum { VBA_UI_DRAW_LINE, VBA_UI_DRAW_BOX, VBA_UI_DRAW_ELLIPSE, VBA_UI_DRAW_ARC, VBA_UI_DRAW_PIE } VbaUiDrawingKind;
typedef struct {
    VbaUiDrawingKind kind;
    int32_t x1, y1, x2, y2;
    /* An arc or pie goes counterclockwise from the direction of one point to that of the other. */
    int32_t start_x, start_y, end_x, end_y;
    int width, style, mode, fill_style;
    int32_t color, fill_color; /* OLE_COLOR values. */
} VbaUiDrawing;

/* What PaintPicture paints, in pixels. A negative size mirrors the picture: the
   rectangle then reaches to the left of x or above y. */
typedef struct {
    int32_t x, y, width, height;
    int32_t source_x, source_y, source_width, source_height;
    uint32_t operation; /* A ternary raster operation, in the high word. */
    int has_operation; /* The program passed it, which only a bitmap allows. */
    int fill_style;
    int32_t fill_color; /* An OLE_COLOR value. */
} VbaUiPainting;
/* Which way the user moves the focus. An arrow key also reaches an option button
   that Tab passes over. */
enum { VBA_UI_TAB_BACK = 1, VBA_UI_TAB_ARROW = 2 };
typedef struct {
    const char *name;
    int32_t (*window_new)(
        void **out, VbaUiNotify hide, void *context, int vb6_window_class, int has_dc
    );
    void (*window_destroy)(void *window);
    int32_t (*window_title)(void *window,const uint16_t *text,uint32_t length);
    void (*window_visible)(void *window,int visible);
    int32_t (*button_new)(void **out,void *window,VbaUiNotify click,void *context);
    void (*button_destroy)(void *button);
    int32_t (*button_update)(void *button,const uint16_t *text,uint32_t length,
                             VbaUiRect rect,int enabled,int visible);
    void *(*native_handle)(void *control);
    void (*pump)(void); /* A bounded, nonblocking batch of native events. */
    int32_t (*wait)(void); /* Dispatch while blocking for an event; -1 = host quit. */
    int32_t (*window_bounds)(void *window,VbaUiRect client,int position);
    /* Labels share control destruction/native-handle operations with buttons. */
    int32_t (*label_new)(void **out,void *window,VbaUiNotify click,void *context);
    int32_t (*label_update)(void *label,const uint16_t *text,uint32_t length,
                            VbaUiRect rect,int enabled,int visible);
    int32_t (*msgbox)(int16_t *out,const VbaDialog *dialog);
    int32_t (*inputbox)(
        VbaString *out, const VbaDialog *dialog, const VbaLocale *conversion_locale
    );
    /* Raw toolkit focus notifications, not VB form activation events.
       Either callback may be NULL. The shared form layer tracks the active
       VB form across application focus changes and orders its form events. */
    void (*window_events)(void *window,VbaUiNotify activate,VbaUiNotify deactivate);
    int32_t (*window_geometry)(void *window,VbaUiRect *outer,VbaUiRect *client);
    int32_t (*window_outer)(void *window,VbaUiRect outer,int position);
    int32_t (*window_style)(
        void *window, int border, int maxbutton, int startup, int control_box, int moveable, int show_in_taskbar
    );
    void (*window_form_focus)(void *window, void (*handler)(void *context, int entering));
    int32_t (*window_dc)(void *window,int autoredraw,void **out);
    void (*window_release_dc)(void *window);
    int32_t (*window_refresh)(void *window);
    /* The picture on the background of a form. It stays valid until it is replaced. */
    int32_t (*window_picture)(void *window, const VbaUiPicture *picture);
    int32_t (*window_icon)(void *window,const uint8_t *data,size_t size);
    int32_t (*menu_new)(void **out,void *window,void *parent,VbaUiNotify click,void *context,int separator);
    void (*menu_destroy)(void *menu);
    int32_t (*menu_update)(
        void *menu, const uint16_t *text, uint32_t length, int enabled, int visible, int checked
    );
    intptr_t (*instance)(void);
    int32_t (*window_autoredraw)(void *window,int enabled);
    int32_t (*image_new)(void **out, void *window, VbaUiNotify click, void *context);
    int32_t (*image_update)(void *image, const VbaUiPicture *picture, VbaObject *foreign, VbaUiRect rect,
                            int enabled, int visible, int stretch, int border, int appearance);
    int32_t (*label_render)(void *label, const uint16_t *text, uint32_t length,
                            VbaUiRect *rect, int enabled, int visible,
                            const VbaUiLabel *style, const VbaUiFont *font);
    void (*pointer)(void *handle, int value, const VbaUiPicture *picture, intptr_t foreign);
    void (*window_min_button)(void *window, int enabled);
    int (*dpi)(int vertical);
    int32_t (*picturebox_new)(void **out, void *container);
    /* A null handle validates a foreign picture before the control is realized. */
    int32_t (*picturebox_update)(
        void *picturebox, const VbaUiPicture *picture, VbaObject *foreign, VbaUiRect bounds,
        int enabled, int visible, int border, int appearance, int autoredraw
    );
    /* Paints all of a picture box again. With renew, an image that it keeps gets the
       size of the box and only its picture. */
    int32_t (*picturebox_repaint)(void *picturebox, int renew);
    /* Binds an empty picture to the current buffer, or checks an existing binding. */
    int32_t (*picturebox_image)(void *picturebox, VbaUiPicture *picture, int16_t *matches);
    int32_t (*picturebox_store_image)(void *picturebox, const VbaUiPicture *image, VbaUiPicture *out);
    void (*bitmap_release)(VbaUiBitmap *bitmap);
    int32_t (*control_reparent)(void *control, void *container, int32_t left, int32_t top, int hosts_children);
    void (*window_resize_events)(void *window, VbaUiResize resize);
    int32_t (*window_tooltip)(void *window, const VbaString *text);
    int32_t (*window_help_context)(void *window, int32_t id);
    int32_t (*window_zorder)(void *window, int front);
    int (*right_to_left_enabled)(void);
    int32_t (*mdi_frame_new)(void **out, VbaUiNotify hide, void *context, int has_dc);
    int32_t (*window_ole_target)(void *window, VbaUiOleTarget target, void *context);
    int32_t (*window_ole_drag)(
        int32_t *effect, void *window, VbaObject *data, int32_t allowed,
        VbaUiOleFeedback feedback, void *context
    );
    /* Whether the pointer moves before the button that was pressed at a point is released. */
    int (*window_drag_gesture)(void *window, int32_t x, int32_t y);
    int32_t (*window_classic_site)(void *window, int automatic, VbaUiClassicTarget target, void *context);
    int32_t (*window_classic_icon)(void *window, const VbaUiPicture *local, VbaObject *foreign);
    int32_t (*window_classic_drag)(void *window, int16_t action);
    void (*window_paint_events)(void *window, void (*paint)(void *context, void *dc), void *context);
    void (*window_tab_stop)(void *window, int enabled);
    int32_t (*window_set_focus)(void *window);
    int16_t (*window_state)(void *window);
    void (*window_set_state)(void *window, int16_t state);
    int32_t (*picturebox_back_color)(void *window, int32_t color);
    int32_t (*timer_start)(void **out, uint32_t interval, VbaUiNotify tick, void *context);
    void (*timer_stop)(void *timer);
    int32_t (*window_borrow)(void **out, intptr_t hwnd);
    int32_t (*picturebox_clear)(void *window, void *paint_dc);
    int32_t (*picture_empty)(VbaObject **out);
    int32_t (*frame_new)(void **out, void *container);
    int32_t (*foreign_picture_size)(VbaObject *picture, int32_t *width, int32_t *height);
    int32_t (*picture_handle)(VbaUiPicture *picture, int32_t *out);
    void (*picture_release_handle)(VbaUiPicture *picture);
    int32_t (*button_style)(void *button, int16_t style, int32_t color);
    int32_t (*button_font)(void *button, const VbaUiFont *font);
    int32_t (*button_tooltip)(void *button, const VbaString *text);
    int32_t (*window_fore_color)(void *window, int32_t color);
    void (*window_transparent)(void *window, int transparent);
    int32_t (*cursor_handle)(intptr_t *out, VbaObject *picture);
    int32_t (*window_drawing_font)(void *window, void *paint_dc, const VbaUiFont *local, VbaObject *foreign);
    void (*window_shortcuts)(void *window, VbaUiShortcut key, void *context);
    int (*window_contains_focus)(void *window);
    void (*button_appearance)(void *button, int flat);
    void (*window_mouse_events)(void *window, VbaUiMouse mouse, void *context);
    /* The form and the enclosing UserControls preview a key before the target. */
    void (*window_key_events)(
        void *window,
        int (*handler)(void *context, enum VbaUiKeyAction action, int16_t *key, int16_t shift, int child),
        void *context
    );
    void (*window_focus_transitions)(void *window, void (*handler)(void *context, int entering), void *context);
    void (*window_focus_next)(void *window);
    void (*window_clip_children)(void *window, int clip);
    void (*window_palette)(
        void *window, int mode, const VbaUiPicture *picture, VbaObject *foreign
    );
    int32_t (*window_hit_mask)(
        void *window, int clip, int32_t color, const VbaUiPicture *picture, VbaObject *foreign
    );
    void (*window_hit_test)(
        void *window, int (*handler)(void *context, int32_t x, int32_t y, int child, int painted),
        void *context, int windowless
    );
    /* Draws on the AutoRedraw image or on the screen. During Paint, dc is the
       device context of the event. */
    int32_t (*window_draw)(void *window, void *dc, int autoredraw, const VbaUiDrawing *drawing);
    /* The colour of a pixel, or -1 where nothing can be drawn. */
    int32_t (*window_point)(int32_t *out, void *window, void *dc, int autoredraw, int32_t x, int32_t y);
    /* Measures text, and also draws it with draw, on what window_draw draws on. */
    int32_t (*window_text)(void *window, void *dc, int autoredraw, const VbaUiText *text, VbaUiTextSize *size);
    /* Paints a local or a foreign picture on what window_draw draws on. */
    int32_t (*window_paint_picture)(
        void *window, void *dc, int autoredraw, VbaUiPicture *picture, VbaObject *foreign, const VbaUiPainting *painting
    );
    /* Reads a GIF or JPEG file; 481 if it cannot. The opacity is in the top byte
       of a pixel. The caller frees the pixels. */
    int32_t (*picture_decode)(VbaUiCanvas *out, const uint8_t *data, size_t size);
    /* Whether a font is installed (380 if not), and how its name is written. With
       380, the name can become that of the font that takes its place. */
    int32_t (*font_family)(uint16_t name[32]);
    /* Reads an OLE font and reports its changes until font_unwatch; 13 for another
       object. The caller owns the name in the style. */
    int32_t (*font_watch)(
        void **out, VbaUiFont *style, VbaObject *font, void (*changed)(void *context), void *context
    );
    int32_t (*font_read)(void *link, VbaUiFont *style);
    void (*font_unwatch)(void *link);
    int32_t (*picture_dispatch)(void **out, VbaUiPicture *picture);
    int32_t (*window_owner)(void *window, void *owner);
    int32_t (*window_modal_begin)(void *window, void *owner, void **out);
    void (*window_modal_end)(void *modal);
    void (*window_tab_events)(void *window, int (*tab)(void *context, int direction));
    void (*window_mnemonic_events)(void *window, int (*mnemonic)(void *context, void *message, int32_t shift));
    int32_t (*screen_pixels)(int32_t *out, int vertical);
    void (*window_enable)(void *window, int enabled);
    int (*window_is_enabled)(void *window);
    /* Moves a menu directly before or after another menu of the same parent. */
    int32_t (*menu_place)(void *menu, void *neighbor, int before);
    int32_t (*frame_update)(void *frame, const uint16_t *text, uint32_t length, VbaUiRect rect,
                            int enabled, int visible, int border, int appearance);
    /* Colours are OLE_COLOR values. */
    int32_t (*control_colors)(void *control, int32_t back, int32_t fore);
    void (*frame_destroy)(void *frame);
    void (*control_input)(void *control, const VbaUiInput *input, void *context, enum VbaUiClicks clicks);
    /* Calls run with the form's context once the current event is done. */
    void (*window_post)(void *window, VbaUiNotify run);
    /* Calls draw with the context after the background of a container, or after
       the whole of a label or image. The canvas is for draw_shape. */
    void (*window_shapes)(void *window, void (*draw)(void *context, void *canvas), void *context, int passive);
    void (*window_invalidate)(void *window);
    void (*draw_shape)(void *canvas, const VbaUiShape *shape);
    const VbaUiStandardHost *standard;
} VbaUiHost;
const VbaUiHost *ui_default_host(void);
#endif
