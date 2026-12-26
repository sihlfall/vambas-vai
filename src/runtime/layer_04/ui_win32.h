#ifndef VBA_UI_WIN32_H
#define VBA_UI_WIN32_H
#include "ui_host.h"
#ifdef _WIN32
#include <windows.h>
#include <olectl.h>

/* Private to the Win32 host. */
typedef struct WinMenu WinMenu;
typedef struct WinModal {
    struct WinModal *previous;
    HWND window, owner, focus, previous_owner;
} WinModal;
struct VbaUiBitmap {
    HBITMAP handle;
    HDC drawing_dc;
    int width, height;
    size_t references;
    VbaObject *dispatch;
};
typedef struct WinControl WinControl;
struct WinControl {HWND hwnd;VbaUiNotify notify;void *context;
 VbaUiNotify activate,deactivate;HDC dc,memory;VbaUiBitmap *bitmap;HGDIOBJ original;
 int startup,shown,buffered;HICON icon;HMENU bar;WinMenu *menus;UINT next_id;
 int unclipped;
 int temporary_dc; /* Form with HasDC=False. */
 WNDPROC original_proc;
 const VbaUiInput *input;
 void *input_context;
 enum VbaUiClicks clicks;
 VbaUiNotify posted;
 VbaUiResize resize;
 HCURSOR cursor;
 int owned_cursor, image, stretch, transparent, allow_min_button;
 int lightweight; /* A Label or Image represented by a child window. */
 HFONT font;
 HFONT drawing_font;
 LOGFONTW drawing_font_description;
 HWND tooltip;
 HWND mdi_client;
 int is_form; /* Its image covers the screen. */
 int vb6_window_class, fixed_position;
 HWND taskbar_owner;
 void (*form_focus)(void *context, int entering);
 void *ole_target;
 VbaUiClassicTarget classic_target;
 void *classic_context;
 int classic_automatic;
 HCURSOR classic_cursor;
 VbaString tooltip_text;
 const VbaUiPicture *picture;
 IPicture *foreign_picture;
 VbaObject *foreign_picture_source; /* Borrowed from the PictureBox's picture slot. */
 int picturebox, frame, frame_border, frame_flat;
 int colored; /* The parent answers WM_CTLCOLOR messages with these colours. */
 int borrowed, enabled;
 WinModal *disabled_by;
 HWND previous_focus;
 HBRUSH background;
 COLORREF foreground, background_color;
 int foreground_set;
 int palette_mode, has_palette_mode;
 const VbaUiPicture *palette_picture;
 VbaObject *palette_foreign;
 int flat_button;
 void (*paint)(void *context, void *dc);
 void *paint_context;
 void (*shapes)(void *context, void *canvas); /* Draws Line and Shape controls. */
 void *shapes_context;
 VbaUiShortcut shortcut;
 void *shortcut_context;
 VbaUiMouse mouse;
 void *mouse_context;
 int16_t pressed_buttons, double_buttons;
 int (*key_events)(void *context, enum VbaUiKeyAction action, int16_t *key, int16_t shift, int child);
 void *key_context;
 int (*tab)(void *context, int direction);
 int (*mnemonic)(void *context, void *message, int32_t shift);
 void (*focus_transition)(void *context, int entering);
 void *focus_transition_context;
 int (*hit_test)(void *context, int32_t x, int32_t y, int child, int painted);
 HDC ink;
 HBITMAP ink_bitmap;
 int windowless, clip_behavior, ink_width, ink_height;
 HRGN hit_mask;
 void *hit_test_context;
 /* Set for the controls of ui_standard_win32.c. Sees the messages first. */
 LRESULT (*standard)(WinControl *control, UINT message, WPARAM wparam, LPARAM lparam, int *handled);
};
struct WinMenu {WinControl *window;WinMenu *parent,*next;HMENU popup;WCHAR *text;UINT id;int enabled,visible,checked;VbaUiNotify click;void *context;};

/* Routes the messages of a child window through the host. */
VBA_INTERNAL void ui_win32_subclass(WinControl *control);
VBA_INTERNAL void ui_win32_destroy(void *control);
/* Whether an enabled control of the runtime covers this point of the screen
   inside the window. Child windows that the program creates itself do not count. */
VBA_INTERNAL int ui_win32_covered(HWND window, POINT point);
/* Handles a mouse press on a native control. pressed is 0 if the press was refused
   or the control has ended. */
/* Whether its parent passes the drawing on to a child of this type. */
static inline int ui_win32_draws_item(UINT type) {
    return type == ODT_BUTTON || type == ODT_LISTBOX || type == ODT_STATIC;
}
VBA_INTERNAL LRESULT ui_win32_press(WinControl *control, UINT message, WPARAM keys, LPARAM point, int *pressed);
/* Reports a key. A nonzero result means that the control must not see it. */
VBA_INTERNAL int ui_win32_key(WinControl *control, UINT message, WPARAM *wparam);
VBA_INTERNAL int32_t ui_win32_draw_dc(HDC dc, WinControl *window, const VbaUiDrawing *drawing);
VBA_INTERNAL int32_t ui_win32_paint_dc(
    HDC dc, WinControl *window, VbaUiPicture *picture, VbaObject *foreign, const VbaUiPainting *painting
);
VBA_INTERNAL HFONT ui_win32_create_font(HDC dc, const VbaUiFont *font);
VBA_INTERNAL extern const VbaUiStandardHost ui_win32_standard;
#endif
#endif
