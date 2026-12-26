#define COBJMACROS
#include "ui_win32.h"
#include "ui_ole.h"
#include "ui_picture.h"
#include "../layer_02/internal.h"
#include "../layer_03/com_call.h"
#include "../layer_03/com_dispatch.h"
#include "../layer_03/ocx.h"
#ifdef _WIN32
#include <commctrl.h>
#include <stdlib.h>
#include <string.h>

static const WCHAR classic_site_property[] = L"VambasHostedDragSite";
static const WCHAR form_shortcut_property[] = L"VambasFormShortcuts";
static const WCHAR focus_site_property[] = L"VambasHostedFocusSite";
static const WCHAR command_button_property[] = L"VambasCommandButton";
static const WCHAR control_property[] = L"VambasControl"; /* Every control with a window. */
static _Thread_local HWND classic_source, classic_destination;
static _Thread_local HHOOK focus_hook;
static _Thread_local unsigned focus_sites;
static _Thread_local WinModal *modal_forms;
static _Thread_local WPARAM consumed_key; /* Its release is no event either. */

#define UI_POSTED (WM_APP + 0x70)

static HICON load_picture(const uint8_t *data, size_t size, int cursor);
static LRESULT CALLBACK child_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
void ui_win32_subclass(WinControl *control);
static void draw_frame(WinControl *frame, HDC dc);

/* VB6 keeps child windows in front of its lightweight controls. */
static HWND last_windowed_sibling(HWND hwnd) {
    for (HWND sibling = GetWindow(hwnd, GW_HWNDLAST); sibling; sibling = GetWindow(sibling, GW_HWNDPREV)) {
        if (sibling == hwnd) continue;
        WinControl *control = GetPropW(sibling, control_property);
        if (!control || !control->lightweight) return sibling;
    }
    return HWND_TOP;
}

static HWND child_order(const WinControl *control, int front) {
    if (control->lightweight) return front ? last_windowed_sibling(control->hwnd) : HWND_BOTTOM;
    return front ? HWND_TOP : last_windowed_sibling(control->hwnd);
}

static void place_new_child(WinControl *control) {
    HWND hwnd = control->hwnd;
    HWND after = child_order(control, 0);
    if (after == HWND_BOTTOM ? !GetWindow(hwnd, GW_HWNDNEXT) : after == GetWindow(hwnd, GW_HWNDPREV)) return;
    UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    SetWindowPos(hwnd, after, 0, 0, 0, 0, flags);
}

static int image_has_picture(const WinControl *image) {
    return image->foreign_picture || image->icon ||
        (image->picture && (image->picture->data || image->picture->bitmap));
}

static int lightweight_needs_backdrop(const WinControl *control) {
    return control->image ? !image_has_picture(control) : control->transparent;
}

static void invalidate_backdrops_above(HWND hwnd) {
    RECT bounds;
    if (!GetWindowRect(hwnd, &bounds)) return;
    for (HWND sibling = GetWindow(hwnd, GW_HWNDPREV); sibling; sibling = GetWindow(sibling, GW_HWNDPREV)) {
        WinControl *control = GetPropW(sibling, control_property);
        if (
            !control || !control->lightweight || !lightweight_needs_backdrop(control) ||
            !IsWindowVisible(sibling)
        ) continue;
        RECT rect, overlap;
        if (!GetWindowRect(sibling, &rect) || !IntersectRect(&overlap, &rect, &bounds)) continue;
        MapWindowPoints(NULL, sibling, (POINT *)&overlap, 2);
        InvalidateRect(sibling, &overlap, FALSE);
    }
}

static void child_command(HWND window, UINT message, WPARAM notification, HWND child) {
    HWND parent = GetParent(window);
    LRESULT error = SendMessageW(child, message, notification, 0);
    if (error && parent) SendMessageW(parent, VBA_OCX_PAGE_EVENT_ERROR, (WPARAM)error, 0);
}

static int receives_child_command(HWND window, HWND child) {
    if (GetParent(child) == window) return 1;
    /* Native containers such as rebars forward their children's commands. */
    return IsChild(window, child) && GetPropW(child, command_button_property) != NULL;
}

static WinControl *classic_site(HWND hwnd) {
    if (GetWindowThreadProcessId(hwnd, NULL) != GetCurrentThreadId()) return NULL;
    return GetPropW(hwnd, classic_site_property);
}

static HWND classic_hit(POINT point) {
    for (HWND hwnd = WindowFromPoint(point); hwnd; hwnd = GetAncestor(hwnd, GA_PARENT)) {
        if (classic_site(hwnd)) return hwnd;
    }
    return NULL;
}

static void classic_deliver(HWND target, HWND source, POINT point, int16_t state, int drop) {
    WinControl *to = classic_site(target);
    WinControl *from = classic_site(source);
    if (!to || !from) return;
    MapWindowPoints(NULL, target, &point, 1);
    to->classic_target(to->classic_context, from->classic_context, point.x, point.y, state, drop);
}

static void classic_finish(int drop) {
    HWND source = classic_source;
    if (!source) return;
    HWND previous = classic_destination;
    classic_source = NULL;
    classic_destination = NULL;
    SetCursor(LoadCursorW(NULL, MAKEINTRESOURCEW(32512)));
    if (GetCapture() == source) ReleaseCapture();
    POINT point;
    if (!GetCursorPos(&point)) return;
    HWND target = drop ? classic_hit(point) : NULL;
    if (previous && previous != target) classic_deliver(previous, source, point, 1, 0);
    if (target) classic_deliver(target, source, point, 2, 1);
}

static int32_t classic_begin(HWND hwnd) {
    if (classic_source == hwnd) return 0;
    if (classic_source) classic_finish(0);
    if (classic_source) return 5;
    WinControl *control = classic_site(hwnd);
    if (!control) return 5;
    SetCapture(hwnd);
    if (GetCapture() != hwnd) return 5;
    classic_source = hwnd;
    SetCursor(control->classic_cursor ? control->classic_cursor : LoadCursorW(NULL, MAKEINTRESOURCEW(32512)));
    return 0;
}

static void classic_move(HWND source) {
    POINT point;
    if (!GetCursorPos(&point)) return;
    HWND target = classic_hit(point);
    HWND previous = classic_destination;
    classic_destination = target;
    if (previous && previous != target) classic_deliver(previous, source, point, 1, 0);
    if (classic_source == source && classic_destination == target && target) {
        classic_deliver(target, source, point, target == previous ? 2 : 0, 0);
    }
}

static int32_t bitmap_new(VbaUiBitmap **out, HDC dc, int width, int height) {
    VbaUiBitmap *bitmap = malloc(sizeof(*bitmap));
    if (!bitmap) return 7;
    HBITMAP handle = CreateCompatibleBitmap(dc, width, height);
    if (!handle) {
        free(bitmap);
        return 7;
    }
    *bitmap = (VbaUiBitmap){.handle = handle, .width = width, .height = height, .references = 1};
    *out = bitmap;
    return 0;
}

static void bitmap_release(VbaUiBitmap *bitmap) {
    if (!bitmap || --bitmap->references) return;
    if (bitmap->dispatch) {
        vbv_object_clear(&bitmap->dispatch);
    } else {
        DeleteObject(bitmap->handle);
    }
    free(bitmap);
}

static VbaUiPicture bitmap_picture(VbaUiBitmap *bitmap) {
    return (VbaUiPicture){
        .bitmap = bitmap, .bitmap_width = bitmap->width, .bitmap_height = bitmap->height,
    };
}

static int32_t bitmap_draw_sized(HDC dc, VbaUiBitmap *bitmap, int width, int height, int cx, int cy) {
    if (bitmap->drawing_dc) {
        BOOL copied = StretchBlt(dc, 0, 0, cx, cy, bitmap->drawing_dc, 0, 0, width, height, SRCCOPY);
        return copied ? 0 : 5;
    }
    HDC source = CreateCompatibleDC(dc);
    if (!source) return 7;
    HGDIOBJ original = SelectObject(source, bitmap->handle);
    if (!original) {
        DeleteDC(source);
        return 5;
    }
    BOOL copied = StretchBlt(dc, 0, 0, cx, cy, source, 0, 0, width, height, SRCCOPY);
    SelectObject(source, original);
    DeleteDC(source);
    return copied ? 0 : 5;
}

static int32_t bitmap_draw(HDC dc, VbaUiBitmap *bitmap, int width, int height) {
    return bitmap_draw_sized(dc, bitmap, width, height, width, height);
}
static WinControl *ui_window(HWND hwnd) {
    WNDPROC proc = (WNDPROC)GetWindowLongPtrW(hwnd, GWLP_WNDPROC);
    if (proc == window_proc || proc == child_proc) {
        return (WinControl *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    return GetPropW(hwnd, focus_site_property);
}

static WinControl *palette_container(HWND hwnd) {
    for (; hwnd; hwnd = GetAncestor(hwnd, GA_PARENT)) {
        WinControl *control = ui_window(hwnd);
        if (control && control->has_palette_mode) return control;
    }
    return NULL;
}

static HPALETTE picture_palette(const VbaUiPicture *local, IPicture *foreign) {
    if (local && local->palette) return local->palette;
    OLE_HANDLE handle = 0;
    if (foreign) IPicture_get_hPal(foreign, &handle);
    return LongToHandle((LONG)handle);
}

static HPALETTE topmost_picture_palette(HWND hwnd) {
    for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (!IsWindowVisible(child)) continue;
        WinControl *window = ui_window(child);
        if (window) {
            HPALETTE palette = picture_palette(window->picture, window->foreign_picture);
            if (palette) return palette;
        }
        HPALETTE nested = topmost_picture_palette(child);
        if (nested) return nested;
    }
    return NULL;
}

static HPALETTE choose_palette(HDC dc, WinControl *site) {
    enum { UseZOrder = 1, Custom = 2, Container = 3, None = 4 };
    /* None contributes no palette of its own. The containing window still draws
       with its palette, or the application's default halftone palette. */
    while (site && (site->palette_mode == Container || site->palette_mode == None)) {
        site = palette_container(GetAncestor(site->hwnd, GA_PARENT));
    }

    HPALETTE palette = NULL;
    if (site && site->palette_mode == UseZOrder) {
        palette = topmost_picture_palette(site->hwnd);
        if (!palette) palette = picture_palette(site->picture, site->foreign_picture);
    } else if (site && site->palette_mode == Custom) {
        IPicture *foreign = NULL;
        if (site->palette_foreign) {
            vbv_marshal_call_query((void **)&foreign, site->palette_foreign, (const uint8_t *)&IID_IPicture);
        }
        palette = picture_palette(site->palette_picture, foreign);
        HPALETTE copy = ui_palette_copy(palette);
        if (foreign) IPicture_Release(foreign);
        if (copy) return copy;
        return CreateHalftonePalette(dc);
    }
    return palette ? ui_palette_copy(palette) : CreateHalftonePalette(dc);
}

typedef struct {
    HPALETTE palette, previous;
    UINT changes;
} WinPalette;

static WinPalette select_window_palette(WinControl *window, HDC dc) {
    WinPalette selection = {0};
    if (!window || !dc || !(GetDeviceCaps(dc, RASTERCAPS) & RC_PALETTE)) return selection;
    WinControl *site = window->has_palette_mode ? window : palette_container(GetAncestor(window->hwnd, GA_PARENT));
    if (!site) return selection;

    selection.palette = choose_palette(dc, site);
    if (selection.palette) {
        HWND root = GetAncestor(window->hwnd, GA_ROOT);
        selection.previous = SelectPalette(dc, selection.palette, GetForegroundWindow() != root);
        if (selection.previous) selection.changes = RealizePalette(dc);
    }
    return selection;
}

static void restore_window_palette(HDC dc, WinPalette selection) {
    if (selection.previous) SelectPalette(dc, selection.previous, TRUE);
    if (selection.palette) DeleteObject(selection.palette);
}

/* The native proxy tracks what a transparent windowless control paints. */
static HDC hit_ink(WinControl *window) {
    if (!window || !window->windowless || !window->transparent || window->clip_behavior) return NULL;
    RECT client;
    if (!GetClientRect(window->hwnd, &client) || client.right <= 0 || client.bottom <= 0) return NULL;
    if (window->ink && client.right <= window->ink_width && client.bottom <= window->ink_height) {
        return window->ink;
    }

    int width = max(client.right, window->ink_width);
    int height = max(client.bottom, window->ink_height);
    HDC ink = CreateCompatibleDC(NULL);
    if (!ink) return NULL;
    HBITMAP bitmap = CreateBitmap(width, height, 1, 1, NULL);
    if (!bitmap || !SelectObject(ink, bitmap)) {
        DeleteDC(ink);
        if (bitmap) DeleteObject(bitmap);
        return NULL;
    }
    PatBlt(ink, 0, 0, width, height, BLACKNESS);
    if (window->ink) {
        BitBlt(ink, 0, 0, window->ink_width, window->ink_height, window->ink, 0, 0, SRCCOPY);
        DeleteDC(window->ink);
        DeleteObject(window->ink_bitmap);
    }
    window->ink = ink;
    window->ink_bitmap = bitmap;
    window->ink_width = width;
    window->ink_height = height;
    return ink;
}

static void clear_hit_ink(WinControl *window) {
    if (window->ink) PatBlt(window->ink, 0, 0, window->ink_width, window->ink_height, BLACKNESS);
}

static int child_at_point(HWND hwnd, POINT screen) {
    for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        RECT bounds;
        if (ui_window(child) && IsWindowVisible(child) && GetWindowRect(child, &bounds) && PtInRect(&bounds, screen)) {
            return 1;
        }
    }
    return 0;
}

static int16_t mouse_buttons(WPARAM keys) {
    return (keys & MK_LBUTTON ? 1 : 0) | (keys & MK_RBUTTON ? 2 : 0) |
        (keys & MK_MBUTTON ? 4 : 0);
}

static int16_t mouse_modifiers(WPARAM keys) {
    return (keys & MK_SHIFT ? 1 : 0) | (keys & MK_CONTROL ? 2 : 0) |
        (GetKeyState(VK_MENU) < 0 ? 4 : 0);
}

static int16_t key_modifiers(void) {
    return (GetKeyState(VK_SHIFT) < 0 ? 1 : 0) | (GetKeyState(VK_CONTROL) < 0 ? 2 : 0) |
        (GetKeyState(VK_MENU) < 0 ? 4 : 0);
}

static int control_alive(HWND window, const WinControl *control) {
    return (WinControl *)GetWindowLongPtrW(window, GWLP_USERDATA) == control;
}

static int report_mouse(
    WinControl *control, enum VbaUiMouseAction action, int16_t button, int16_t shift, int32_t x, int32_t y
) {
    if (control->input) return control->input->mouse(control->input_context, action, button, shift, x, y);
    control->mouse(control->mouse_context, action, button, shift, x, y);
    return 0;
}

static int is_double_click(UINT message) {
    return message == WM_LBUTTONDBLCLK || message == WM_RBUTTONDBLCLK || message == WM_MBUTTONDBLCLK;
}

/* For a control that leaves the mouse to us. */
static int mouse_message(WinControl *control, UINT message, WPARAM keys, LPARAM point) {
    enum VbaUiMouseAction action;
    int16_t button;
    int32_t x = (short)LOWORD(point);
    int32_t y = (short)HIWORD(point);
    switch (message) {
    case WM_MOUSEMOVE:
        report_mouse(control, VBA_UI_MOUSE_MOVE, mouse_buttons(keys), mouse_modifiers(keys), x, y);
        return 1;
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
        button = 1;
        break;
    case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
        button = 2;
        break;
    case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK:
        button = 4;
        break;
    case WM_CAPTURECHANGED:
        control->pressed_buttons = 0;
        control->double_buttons = 0;
        return 0;
    default:
        return 0;
    }
    HWND window = control->hwnd;
    if (message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP) {
        RECT client;
        int click = (button == 1 || control->input) && (control->pressed_buttons & button) &&
            GetClientRect(window, &client) && PtInRect(&client, (POINT){x, y});
        action = click ? VBA_UI_MOUSE_CLICK : VBA_UI_MOUSE_UP;
        control->pressed_buttons &= ~button;
        if (!control->pressed_buttons && GetCapture() == window) ReleaseCapture();
    } else {
        int twice = control->input ? is_double_click(message) : message == WM_LBUTTONDBLCLK;
        action = twice ? VBA_UI_MOUSE_DOUBLE_CLICK : VBA_UI_MOUSE_DOWN;
        /* As in VB6, a double-click does not capture the mouse. */
        if (twice) {
            control->pressed_buttons &= ~button;
        } else {
            control->pressed_buttons |= button;
            if (GetCapture() != window) SetCapture(window);
        }
    }
    if (!control_alive(window, control)) return 1;
    int refused = report_mouse(control, action, button, mouse_modifiers(keys), x, y);
    if (refused && control_alive(window, control)) control->pressed_buttons &= ~button;
    return 1;
}

/* For a native control: the VB events surround what the control does. */
LRESULT ui_win32_press(WinControl *control, UINT message, WPARAM keys, LPARAM point, int *pressed) {
    HWND window = control->hwnd;
    int16_t button = (int16_t)(message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK ? 1 :
        message == WM_RBUTTONDOWN || message == WM_RBUTTONDBLCLK ? 2 : 4);
    int32_t x = (short)LOWORD(point);
    int32_t y = (short)HIWORD(point);
    int twice = is_double_click(message) && control->clicks != VBA_UI_CLICKS_BUTTON;
    *pressed = 0;
    int refused = report_mouse(
        control, twice ? VBA_UI_MOUSE_DOUBLE_CLICK : VBA_UI_MOUSE_DOWN, button, mouse_modifiers(keys), x, y
    );
    if (refused || !control_alive(window, control)) return 0;
    *pressed = 1;
    control->pressed_buttons |= button;
    if (twice) control->double_buttons |= button;
    return CallWindowProcW(control->original_proc, window, message, keys, point);
}

static LRESULT native_mouse_message(WinControl *control, UINT message, WPARAM keys, LPARAM point) {
    HWND window = control->hwnd;
    WNDPROC original = control->original_proc;
    int16_t shift = mouse_modifiers(keys);
    int32_t x = (short)LOWORD(point);
    int32_t y = (short)HIWORD(point);
    if (message == WM_MOUSEMOVE) {
        report_mouse(control, VBA_UI_MOUSE_MOVE, mouse_buttons(keys), shift, x, y);
        return control_alive(window, control) ? CallWindowProcW(original, window, message, keys, point) : 0;
    }
    int left = message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_LBUTTONDBLCLK;
    int right = message == WM_RBUTTONDOWN || message == WM_RBUTTONUP || message == WM_RBUTTONDBLCLK;
    int16_t button = left ? 1 : right ? 2 : 4;
    if (message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP) {
        LRESULT result = CallWindowProcW(original, window, message, keys, point);
        if (!control_alive(window, control)) return result;
        int click = control->clicks == VBA_UI_CLICKS_TEXT && (control->pressed_buttons & button) &&
            !(control->double_buttons & button);
        control->pressed_buttons &= ~button;
        control->double_buttons &= ~button;
        report_mouse(control, click ? VBA_UI_MOUSE_CLICK : VBA_UI_MOUSE_UP, button, shift, x, y);
        return result;
    }
    int pressed;
    return ui_win32_press(control, message, keys, point, &pressed);
}

static int16_t ansi_key(WCHAR wide) {
    char bytes[2] = {0};
    int count = WideCharToMultiByte(CP_ACP, 0, &wide, 1, bytes, sizeof(bytes), NULL, NULL);
    if (count == 2) return (int16_t)((uint8_t)bytes[0] << 8 | (uint8_t)bytes[1]);
    return (uint8_t)bytes[0];
}

static WCHAR wide_key(int16_t key, WCHAR original) {
    char bytes[2] = {(char)(key >> 8), (char)key};
    int lead = bytes[0] != 0;
    WCHAR wide;
    if (MultiByteToWideChar(CP_ACP, 0, bytes + !lead, 1 + lead, &wide, 1) == 1) return wide;
    return original;
}

/* Reports a key. A nonzero result means that the control must not see it. */
int ui_win32_key(WinControl *control, UINT message, WPARAM *wparam) {
    enum VbaUiKeyAction action;
    int16_t key = (int16_t)*wparam;
    switch (message) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        action = VBA_UI_KEY_DOWN;
        break;
    case WM_KEYUP: case WM_SYSKEYUP:
        action = VBA_UI_KEY_UP;
        break;
    case WM_CHAR:
        action = VBA_UI_KEY_PRESS;
        key = ansi_key((WCHAR)*wparam);
        break;
    default:
        return 0;
    }
    HWND window = control->hwnd;
    int16_t reported = key;
    int16_t shift = key_modifiers();
    if ((message == WM_SYSKEYDOWN || message == WM_SYSKEYUP) && key != VK_F10) shift |= 4;
    if (control->picturebox && control->key_events) {
        if (control->key_events(control->key_context, action, &key, shift, 0)) return 1;
    } else {
        control->input->key(control->input_context, action, &key, shift);
    }
    if (!control_alive(window, control) || !key) return 1;
    if (key != reported) {
        *wparam = action == VBA_UI_KEY_PRESS ? wide_key(key, (WCHAR)*wparam) : (uint16_t)key;
    }
    return 0;
}

static void release_cursor(WinControl *control) {
    if (control->owned_cursor) DestroyCursor(control->cursor);
    control->owned_cursor = 0;
    control->cursor = NULL;
}

static void release_tooltip(WinControl *control) {
    HWND hwnd = control->tooltip;
    VbaString text = control->tooltip_text;
    control->tooltip = NULL;
    control->tooltip_text = (VbaString){0};
    if (hwnd) DestroyWindow(hwnd);
    vbvrt_string_drop(text);
}

static LRESULT site_tool(WinControl *control, HWND hwnd, UINT message) {
    TOOLINFOW tool = {
        .cbSize = sizeof(tool),
        .uFlags = TTF_IDISHWND | TTF_SUBCLASS,
        .hwnd = control->hwnd,
        .uId = (UINT_PTR)hwnd,
        .lpszText = LPSTR_TEXTCALLBACKW,
    };
    return SendMessageW(control->tooltip, message, 0, (LPARAM)&tool);
}

static int stretch_pixels(HDC dc, int cx, int cy, const VbaUiCanvas *canvas, DWORD operation) {
    /* The canvas has red in the lowest byte and a DIB section blue. */
    static const DWORD masks[3] = {0xff, 0xff00, 0xff0000};
    struct {
        BITMAPINFOHEADER header;
        DWORD masks[3];
    } info = {.header = {
        .biSize = sizeof(info.header), .biWidth = canvas->width, .biHeight = -canvas->height,
        .biPlanes = 1, .biBitCount = 32, .biCompression = BI_BITFIELDS,
    }};
    memcpy(info.masks, masks, sizeof(masks));
    return StretchDIBits(
        dc, 0, 0, cx, cy, 0, 0, canvas->width, canvas->height,
        canvas->pixels, (const BITMAPINFO *)&info, DIB_RGB_COLORS, operation
    ) != 0;
}

/* A transparent pixel keeps the background: a mask leaves only that, and the
   picture then has nothing to add there. */
static int32_t draw_transparent(HDC dc, const VbaUiPicture *picture, int cx, int cy) {
    VbaUiCanvas canvas;
    int32_t error = ui_picture_pixels(&canvas, picture);
    if (error) return error;
    size_t count = (size_t)canvas.width * (size_t)canvas.height;
    uint32_t *mask = malloc(count * sizeof(*mask));
    if (!mask) {
        free(canvas.pixels);
        return 7;
    }
    for (size_t i = 0; i < count; i++) {
        int visible = canvas.pixels[i] >> 24 >= 128;
        mask[i] = visible ? 0 : 0xffffff;
        if (!visible) canvas.pixels[i] = 0;
    }
    VbaUiCanvas background = {canvas.width, canvas.height, mask};
    int drawn = stretch_pixels(dc, cx, cy, &background, SRCAND) && stretch_pixels(dc, cx, cy, &canvas, SRCPAINT);
    free(mask);
    free(canvas.pixels);
    return drawn ? 0 : 5;
}

static int32_t draw_bitmap_sized(HDC dc, const VbaUiPicture *picture, int cx, int cy) {
    if (!picture || !picture->bitmap_width) return 0;
    int width = picture->bitmap_width;
    int height = abs(picture->bitmap_height);
    if (cx <= 0) cx = width;
    if (cy <= 0) cy = height;
    if (picture->bitmap) return bitmap_draw_sized(dc, picture->bitmap, width, height, cx, cy);
    if (picture->transparent) return draw_transparent(dc, picture, cx, cy);
    BITMAPINFO info = {0};
    memcpy(&info.bmiHeader, picture->data + 14, sizeof(info.bmiHeader));
    int lines = StretchDIBits(
        dc, 0, 0, cx, cy, 0, 0, width, height,
        picture->data + picture->bitmap_offset, &info, DIB_RGB_COLORS, SRCCOPY
    );
    return lines ? 0 : 5;
}

static int32_t draw_bitmap(HDC dc, const VbaUiPicture *picture) {
    return draw_bitmap_sized(dc, picture, 0, 0);
}

static int32_t draw_foreign_picture(IPicture *picture, HDC dc, int cx, int cy) {
    OLE_XSIZE_HIMETRIC width;
    OLE_YSIZE_HIMETRIC height;
    IPicture_AddRef(picture);
    HRESULT hr = IPicture_get_Width(picture, &width);
    if (SUCCEEDED(hr)) hr = IPicture_get_Height(picture, &height);
    if (SUCCEEDED(hr) && width > 0 && height > 0) {
        if (cx <= 0) cx = max(1, MulDiv(width, GetDeviceCaps(dc, LOGPIXELSX), 2540));
        if (cy <= 0) cy = max(1, MulDiv(height, GetDeviceCaps(dc, LOGPIXELSY), 2540));
        hr = IPicture_Render(picture, dc, 0, 0, cx, cy, 0, height, width, -height, NULL);
    }
    IPicture_Release(picture);
    return FAILED(hr) ? 5 : 0;
}

/* A metafile fills its picture box or form: llvm/audits/vb6-graphics/2026-12-24-pictures. */
static int32_t draw_metafile(HDC dc, const VbaUiPicture *picture, const RECT *client) {
    IPicture *metafile;
    HRESULT hr = vbv_marshal_call_query((void **)&metafile, picture->dispatch, (const uint8_t *)&IID_IPicture);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
    int32_t error = draw_foreign_picture(metafile, dc, client->right, client->bottom);
    IPicture_Release(metafile);
    return error;
}

static int32_t draw_picture(HDC dc, const VbaUiPicture *picture, const RECT *client) {
    if (picture && picture->metafile) return draw_metafile(dc, picture, client);
    if (!picture || !picture->data || picture->bitmap_width) return draw_bitmap(dc, picture);
    HICON icon = load_picture(picture->data, picture->size, 0);
    if (!icon) return 380;
    BOOL drawn = DrawIconEx(dc, 0, 0, icon, 0, 0, 0, NULL, DI_NORMAL);
    DestroyIcon(icon);
    return drawn ? 0 : 5;
}

static int is_metafile(const VbaUiPicture *picture, IPicture *foreign) {
    SHORT type = 0;
    if (!foreign) return picture && picture->metafile;
    if (FAILED(IPicture_get_Type(foreign, &type))) return 0;
    return type == PICTYPE_METAFILE || type == PICTYPE_ENHMETAFILE;
}

static int32_t draw_picturebox(HWND window, HDC dc, const VbaUiPicture *picture, IPicture *foreign) {
    RECT client;
    if (!GetClientRect(window, &client)) return 5;
    if (!foreign) return draw_picture(dc, picture, &client);
    int fills = is_metafile(picture, foreign);
    return draw_foreign_picture(foreign, dc, fills ? client.right : 0, fills ? client.bottom : 0);
}

static int32_t paint_buffer(
    WinControl *w, HDC compatible, VbaUiBitmap *bitmap, const VbaUiPicture *picture,
    IPicture *foreign, int preserve
) {
    HDC dc = CreateCompatibleDC(compatible);
    if (!dc) return 7;
    HGDIOBJ original = SelectObject(dc, bitmap->handle);
    if (!original) {
        DeleteDC(dc);
        return 5;
    }
    WinPalette palette = select_window_palette(w, dc);
    RECT rect = {0, 0, bitmap->width, bitmap->height};
    int32_t status = 0;
    HBRUSH background = w->background ? w->background : GetSysColorBrush(COLOR_BTNFACE);
    if (!FillRect(dc, &rect, background)) {
        status = 5;
    } else {
        status = draw_picturebox(w->hwnd, dc, picture, foreign);
    }
    if (!status && preserve && w->bitmap) {
        int width = bitmap->width < w->bitmap->width ? bitmap->width : w->bitmap->width;
        int height = bitmap->height < w->bitmap->height ? bitmap->height : w->bitmap->height;
        status = bitmap_draw(dc, w->bitmap, width, height);
    }
    restore_window_palette(dc, palette);
    SelectObject(dc, original);
    DeleteDC(dc);
    return status;
}

static int32_t replace_buffer(
    WinControl *w, int width, int height, const VbaUiPicture *picture, IPicture *foreign, int preserve
) {
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    HWND window = w->hwnd;
    int temporary = !w->dc;
    HDC compatible = temporary ? GetDC(window) : w->dc;
    if (!compatible) return 429;
    VbaUiBitmap *bitmap = NULL;
    int32_t status = bitmap_new(&bitmap, compatible, width, height);
    if (!status) status = paint_buffer(w, compatible, bitmap, picture, foreign, preserve);
    if (temporary) ReleaseDC(window, compatible);
    if (status) {
        bitmap_release(bitmap);
        return status;
    }
    HGDIOBJ previous = SelectObject(w->memory, bitmap->handle);
    if (!previous) {
        bitmap_release(bitmap);
        return 5;
    }
    if (!w->original) w->original = previous;
    if (w->bitmap) {
        w->bitmap->drawing_dc = NULL;
        bitmap_release(w->bitmap);
    }
    bitmap->drawing_dc = w->memory;
    w->bitmap = bitmap;
    return 0;
}

/* The size of a new image. That of a form covers the screen:
   llvm/audits/data-object/2026-12-25-vb6-wine. */
static int32_t image_size(SIZE *out, const WinControl *w) {
    RECT client;
    if (!GetClientRect(w->hwnd, &client)) return 5;
    *out = (SIZE){client.right, client.bottom};
    if (w->is_form) {
        int width = GetSystemMetrics(SM_CXSCREEN), height = GetSystemMetrics(SM_CYSCREEN);
        if (out->cx < width) out->cx = width;
        if (out->cy < height) out->cy = height;
    }
    return 0;
}

/* As in VB6, the image of a window that becomes smaller keeps its size. A metafile
   is drawn again for a larger box, and for every size of a form. */
static int32_t resize_buffer(WinControl *w, int width, int height) {
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    if (w->bitmap && width <= w->bitmap->width && height <= w->bitmap->height) return 0;
    if (w->bitmap && width < w->bitmap->width) width = w->bitmap->width;
    if (w->bitmap && height < w->bitmap->height) height = w->bitmap->height;
    return replace_buffer(w, width, height, w->picture, w->foreign_picture, !is_metafile(w->picture, w->foreign_picture));
}

/* What was drawn with AutoRedraw stays as the background without it. */
static int has_background_image(const WinControl *w) {
    return w->bitmap && !w->buffered && !w->transparent;
}

static LRESULT window_default(WinControl *control, HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (control && control->mdi_client) {
        return DefFrameProcW(hwnd, control->mdi_client, message, wparam, lparam);
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

/* The brush for a child that has its own colours, or 0. */
static LRESULT child_colors(HWND hwnd, HDC dc) {
    if ((WNDPROC)GetWindowLongPtrW(hwnd, GWLP_WNDPROC) != child_proc) return 0;
    WinControl *child = (WinControl *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!child || (!child->transparent && !child->colored)) return 0;
    if (child->colored) SetTextColor(dc, child->foreground);
    if (child->transparent) {
        SetBkMode(dc, TRANSPARENT);
        return (LRESULT)GetStockObject(NULL_BRUSH);
    }
    SetBkColor(dc, child->background_color);
    return (LRESULT)child->background;
}

static LRESULT CALLBACK window_proc(HWND hwnd,UINT message,WPARAM wparam,LPARAM lparam) {
    WinControl *w=(WinControl*)GetWindowLongPtrW(hwnd,GWLP_USERDATA);
    if(message==WM_NCCREATE) {
        w=((CREATESTRUCTW*)lparam)->lpCreateParams;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,(LONG_PTR)w);
        if (w->picturebox) SetPropW(hwnd, control_property, w);
    }
    if (message == WM_NCDESTROY) RemovePropW(hwnd, control_property);
    if (w && message == WM_PRINTCLIENT) {
        HDC dc = (HDC)wparam;
        if (w->bitmap && w->memory && w->buffered) {
            BitBlt(dc, 0, 0, w->bitmap->width, w->bitmap->height, w->memory, 0, 0, SRCCOPY);
        } else {
            SendMessageW(hwnd, WM_ERASEBKGND, wparam, 0);
            if (w->picturebox && !has_background_image(w)) draw_picturebox(hwnd, dc, w->picture, w->foreign_picture);
        }
        if (w->shapes) w->shapes(w->shapes_context, dc);
        return 0;
    }
    if (hwnd == classic_source) {
        if (message == WM_MOUSEMOVE) {
            classic_move(hwnd);
            return 0;
        }
        if (message == WM_LBUTTONUP) {
            classic_finish(1);
            return 0;
        }
        if (message == WM_CAPTURECHANGED || message == WM_CANCELMODE) {
            classic_finish(0);
            return 0;
        }
    }
    if (
        w && w->classic_automatic &&
        (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK ||
            (message == WM_PARENTNOTIFY && LOWORD(wparam) == WM_LBUTTONDOWN))
    ) {
        classic_begin(hwnd);
        return 0;
    }
    if (w && w->fixed_position && message == WM_SYSCOMMAND && (wparam & 0xfff0) == SC_MOVE) {
        return 0;
    }
    if (w && w->form_focus && message == WM_KILLFOCUS) {
        w->form_focus(w->context, 0);
        if (!control_alive(hwnd, w)) return 0;
    }
    if (w && message == WM_ACTIVATE) {
        int activation = LOWORD(wparam);
        VbaUiNotify notify = activation == WA_INACTIVE ? w->deactivate : w->activate;
        void *context = w->context;
        HWND focus = GetFocus();
        if (activation == WA_INACTIVE && IsChild(hwnd, focus)) w->previous_focus = focus;
        HWND previous = w->previous_focus;
        LRESULT result = window_default(w, hwnd, message, wparam, lparam);
        if (
            activation == WA_ACTIVE && GetFocus() == hwnd && IsChild(hwnd, previous) &&
            IsWindowVisible(previous) && IsWindowEnabled(previous)
        ) {
            SetFocus(previous);
        }
        if (notify && GetWindowLongPtrW(hwnd, GWLP_USERDATA) == (LONG_PTR)w) notify(context);
        return result;
    }
    if (w && message == UI_POSTED) {
        VbaUiNotify run = w->posted;
        w->posted = NULL;
        if (run) run(w->context);
        return 0;
    }
    if (w && (w->mouse || w->input) && mouse_message(w, message, wparam, lparam)) return 0;
    if (w && ((w->input && w->input->key) || (w->picturebox && w->key_events))) {
        if (ui_win32_key(w, message, &wparam)) return 0;
    }
    if (w && w->hit_test && message == WM_NCHITTEST) {
        LRESULT hit = window_default(w, hwnd, message, wparam, lparam);
        POINT point = {(short)LOWORD(lparam), (short)HIWORD(lparam)};
        int child = w->windowless && w->transparent && child_at_point(hwnd, point);
        if (hit == HTCLIENT && ScreenToClient(hwnd, &point)) {
            int masked = w->hit_mask && PtInRegion(w->hit_mask, point.x, point.y);
            int painted = !w->clip_behavior && w->ink && GetPixel(w->ink, point.x, point.y) == RGB(255, 255, 255);
            if (!w->hit_test(w->hit_test_context, point.x, point.y, child || masked, painted)) return HTTRANSPARENT;
        }
        return hit;
    }
    if (w && w->picturebox && w->tooltip) {
        if (message == WM_NOTIFY) {
            NMHDR *header = (NMHDR *)lparam;
            if (header && header->hwndFrom == w->tooltip && header->code == TTN_GETDISPINFOW) {
                NMTTDISPINFOW *tip = (NMTTDISPINFOW *)header;
                tip->lpszText = w->tooltip_text.data ? (WCHAR *)w->tooltip_text.data : tip->szText;
                return 0;
            }
        } else if (message == WM_PARENTNOTIFY) {
            if (LOWORD(wparam) == WM_CREATE) {
                site_tool(w, (HWND)lparam, TTM_ADDTOOLW);
            } else if (LOWORD(wparam) == WM_DESTROY) {
                site_tool(w, (HWND)lparam, TTM_DELTOOLW);
            }
        }
    }
    if (w && (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORSTATIC || message == WM_CTLCOLORLISTBOX)) {
        LRESULT brush = child_colors((HWND)lparam, (HDC)wparam);
        if (brush) return brush;
        brush = SendMessageW((HWND)lparam, VBA_OCX_PAGE_COLOR, wparam, 0);
        if (brush) return brush;
    }
    if (w && message == WM_SIZE && is_metafile(w->picture, w->foreign_picture)) {
        if (w->is_form && w->memory && w->bitmap) {
            replace_buffer(w, w->bitmap->width, w->bitmap->height, w->picture, w->foreign_picture, 0);
        }
        if (w->is_form || !w->buffered) InvalidateRect(hwnd, NULL, TRUE);
    }
    if (w && message == WM_SIZE && (w->memory || w->resize)) {
        RECT client;
        if (GetClientRect(hwnd, &client)) {
            if (w->memory) {
                const VbaUiBitmap *previous = w->bitmap;
                resize_buffer(w, client.right, client.bottom);
                /* The new area may already be erased with the smaller background. */
                if (w->bitmap != previous && has_background_image(w)) InvalidateRect(hwnd, NULL, TRUE);
            }
            if (w->resize) {
                VbaUiResize resize = w->resize;
                void *context = w->context;
                LRESULT result = window_default(w, hwnd, message, wparam, lparam);
                resize(context, client.right, client.bottom);
                return result;
            }
        }
    }
    if(w && message==WM_PAINT && w->memory && w->buffered) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        WinPalette palette = select_window_palette(w, dc);
        BitBlt(
            dc, paint.rcPaint.left, paint.rcPaint.top, paint.rcPaint.right - paint.rcPaint.left,
            paint.rcPaint.bottom - paint.rcPaint.top, w->memory, paint.rcPaint.left, paint.rcPaint.top, SRCCOPY
        );
        if (w->shapes) w->shapes(w->shapes_context, dc);
        restore_window_palette(dc, palette);
        EndPaint(hwnd, &paint);
        return 0;
    }
    if (w && message == WM_PAINT && w->picturebox) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        if (dc) {
            WinPalette palette = select_window_palette(w, dc);
            if (w->foreground_set) SetTextColor(dc, w->foreground);
            if (!has_background_image(w)) draw_picturebox(hwnd, dc, w->picture, w->foreign_picture);
            if (w->paint) clear_hit_ink(w);
            if (w->shapes) w->shapes(w->shapes_context, dc);
            if (w->paint) w->paint(w->paint_context, dc);
            restore_window_palette(dc, palette);
        }
        EndPaint(hwnd, &paint);
        return 0;
    }
    if (w && message == WM_PAINT && (w->paint || w->shapes)) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        WinPalette palette = select_window_palette(w, dc);
        if (dc && w->shapes) w->shapes(w->shapes_context, dc);
        if (dc && w->paint) w->paint(w->paint_context, dc);
        restore_window_palette(dc, palette);
        EndPaint(hwnd, &paint);
        return 0;
    }
    if (w && w->has_palette_mode && (message == WM_QUERYNEWPALETTE || message == WM_PALETTECHANGED)) {
        if (message == WM_PALETTECHANGED && (HWND)wparam == GetAncestor(hwnd, GA_ROOT)) return 0;
        HDC dc = GetDC(hwnd);
        if (!dc) return 0;
        WinPalette palette = select_window_palette(w, dc);
        restore_window_palette(dc, palette);
        ReleaseDC(hwnd, dc);
        if (palette.changes && palette.changes != GDI_ERROR) InvalidateRect(hwnd, NULL, TRUE);
        return palette.changes != 0 && palette.changes != GDI_ERROR;
    }
    if (w && message == WM_SETCURSOR && w->cursor && LOWORD(lparam) == HTCLIENT) {
        SetCursor(w->cursor);
        return TRUE;
    }
    if (w && message == VBA_OCX_PAGE_VALIDATE && w->input && w->input->validate) {
        return w->input->validate(w->input_context);
    }
    if (w && message == WM_SETFOCUS) {
        SendMessageW(GetParent(hwnd), VBA_OCX_PAGE_FOCUS, 0, (LPARAM)hwnd);
        if (w->input && w->input->focus) w->input->focus(w->input_context);
        if (!control_alive(hwnd, w)) return 0;
        if (w->form_focus) {
            w->form_focus(w->context, 1);
            if (!control_alive(hwnd, w)) return 0;
        }
    }
    if(w && message==WM_ERASEBKGND && w->memory && w->buffered)return 1;
    if (w && message == WM_ERASEBKGND && w->picturebox && w->transparent) {
        HWND parent = GetParent(hwnd);
        HDC dc = (HDC)wparam;
        int saved = SaveDC(dc);
        if (parent && saved) {
            POINT offset = {0};
            RECT client;
            GetClientRect(hwnd, &client);
            IntersectClipRect(dc, 0, 0, client.right, client.bottom);
            MapWindowPoints(hwnd, parent, &offset, 1);
            OffsetViewportOrgEx(dc, -offset.x, -offset.y, NULL);
            LRESULT erased = SendMessageW(parent, WM_ERASEBKGND, wparam, 0);
            RestoreDC(dc, saved);
            if (control_alive(hwnd, w) && w->windowless && w->hit_mask) {
                HBRUSH background = w->background ? w->background : GetSysColorBrush(COLOR_BTNFACE);
                FillRgn(dc, w->hit_mask, background);
            }
            return erased;
        }
        if (saved) RestoreDC(dc, saved);
    }
    if (w && message == WM_ERASEBKGND && has_background_image(w)) {
        return !bitmap_draw((HDC)wparam, w->bitmap, w->bitmap->width, w->bitmap->height);
    }
    if (w && message == WM_ERASEBKGND && (w->background || (w->picture && !w->picturebox))) {
        RECT client;
        GetClientRect(hwnd, &client);
        HBRUSH background = w->background ? w->background : GetSysColorBrush(COLOR_BTNFACE);
        int filled = FillRect((HDC)wparam, &client, background);
        /* A picture box draws its own when it paints. */
        if (!w->picturebox) draw_picture((HDC)wparam, w->picture, &client);
        return filled;
    }
    if(w && message==WM_COMMAND && !lparam) {
        for(WinMenu *menu=w->menus;menu;menu=menu->next)if(menu->id==LOWORD(wparam)) {
            int allowed=1;for(WinMenu *m=menu;m;m=m->parent)if(!m->visible || !m->enabled)allowed=0;
            if(allowed){VbaUiNotify click=menu->click;void *context=menu->context;click(context);}return 0;
        }
    }
    if(w && w->notify && message==WM_CLOSE) {VbaUiNotify notify=w->notify;void *context=w->context;ShowWindow(hwnd,SW_HIDE);notify(context);return 0;}
    if (w && message == WM_COMMAND && lparam && receives_child_command(hwnd, (HWND)lparam)) {
        child_command(hwnd, VBA_OCX_PAGE_COMMAND, wparam, (HWND)lparam);
        return 0;
    }
    if (w && (message == WM_HSCROLL || message == WM_VSCROLL) && lparam && GetParent((HWND)lparam) == hwnd) {
        child_command(hwnd, VBA_UI_SCROLL, wparam, (HWND)lparam);
        return 0;
    }
    if (w && (message == VBA_OCX_PAGE_EVENT_ERROR || message == VBA_OCX_PAGE_FOCUS)) {
        SendMessageW(GetParent(hwnd), message, wparam, lparam);
        return 0;
    }
    if (w && message == WM_DRAWITEM) {
        const DRAWITEMSTRUCT *item = (const DRAWITEMSTRUCT *)lparam;
        if (item && ui_win32_draws_item(item->CtlType)) {
            return SendMessageW(item->hwndItem, VBA_UI_DRAW_ITEM, 0, lparam);
        }
    }
    return window_default(w, hwnd, message, wparam, lparam);
}
static int32_t register_form_class(HINSTANCE instance, const WCHAR *name, int own_dc) {
    WNDCLASSW wc = {
        .style = CS_DBLCLKS | (own_dc ? CS_OWNDC : 0),
        .lpfnWndProc = window_proc,
        .hInstance = instance,
        .hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512)),
        .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1),
        .lpszClassName = name,
    };
    if (RegisterClassW(&wc)) return 0;
    if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return 429;

    WNDCLASSW registered;
    if (!GetClassInfoW(instance, name, &registered)) return 429;
    if (registered.hInstance != instance || registered.lpfnWndProc != window_proc) return 429;
    return 0;
}

static int32_t create_window(
    void **out, VbaUiNotify hide, void *context, const WCHAR *name, HWND parent, int own_dc
) {
    HMODULE module;
    if (!GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        name, &module
    )) return 429;

    int32_t status = register_form_class(module, name, own_dc);
    if (status) return status;

    WinControl *w = malloc(sizeof(*w));
    if (!w) {
        UnregisterClassW(name, module);
        return 7;
    }
    *w = (WinControl){.notify = hide, .context = context, .picturebox = parent != NULL, .enabled = 1};
    DWORD style = parent ? WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS : WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    int position = parent ? 0 : CW_USEDEFAULT;
    w->hwnd = CreateWindowExW(
        0, name, L"", style, position, position,
        400, 240, parent, NULL, module, w
    );
    if (!w->hwnd) {
        free(w);
        UnregisterClassW(name, module);
        return 429;
    }
    if (parent) place_new_child(w);
    *out = w;
    return 0;
}

static int32_t window_new(
    void **out, VbaUiNotify hide, void *context, int vb6_window_class, int has_dc
) {
    const WCHAR *name = L"VambasRuntimeForm";
    if (vb6_window_class) name = has_dc ? L"ThunderRT6FormDC" : L"ThunderRT6Form";
    int32_t status = create_window(out, hide, context, name, NULL, vb6_window_class && has_dc);
    if (status) return status;
    WinControl *window = *out;
    window->temporary_dc = !has_dc;
    window->is_form = 1;
    window->vb6_window_class = vb6_window_class;
    return 0;
}

static int32_t picturebox_new(void **out, void *container) {
    return create_window(out, NULL, NULL, L"VambasRuntimePictureBox", ((WinControl *)container)->hwnd, 0);
}

static int32_t control_reparent(
    void *handle, void *container, int32_t left, int32_t top, int hosts_children
) {
    (void)hosts_children;
    WinControl *child = handle;
    WinControl *parent = container;
    HWND previous = SetParent(child->hwnd, parent->hwnd);
    if (!previous) return 425;
    UINT flags = SWP_NOSIZE | SWP_NOACTIVATE;
    if (!SetWindowPos(child->hwnd, child_order(child, 0), left, top, 0, 0, flags)) {
        SetParent(child->hwnd, previous);
        return 5;
    }
    return 0;
}

static BOOL CALLBACK detach_owned_window(HWND hwnd, LPARAM context) {
    HWND owner = (HWND)context;
    WinControl *form = GetPropW(hwnd, form_shortcut_property);
    if (form && GetWindow(hwnd, GW_OWNER) == owner) {
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, (LONG_PTR)form->taskbar_owner);
    }
    return TRUE;
}

static void window_release_dc(void *window) {
    WinControl *w = window;
    if (!w->dc) return;
    ReleaseDC(w->hwnd, w->dc);
    w->dc = NULL;
}

static void window_destroy(void *window) {
    WinControl *w = window;
    ui_ole_revoke(&w->ole_target);
    if (w->borrowed) {
        free(w);
        return;
    }
    if (w->focus_transition) {
        RemovePropW(w->hwnd, focus_site_property);
        if (--focus_sites == 0) {
            UnhookWindowsHookEx(focus_hook);
            focus_hook = NULL;
        }
    }
    if (w->classic_target) {
        RemovePropW(w->hwnd, classic_site_property);
        if (classic_source == w->hwnd) classic_finish(0);
        if (classic_destination == w->hwnd) classic_destination = NULL;
        if (w->classic_cursor) DestroyCursor(w->classic_cursor);
    }
    HINSTANCE instance = (HINSTANCE)GetClassLongPtrW(w->hwnd, GCLP_HMODULE);
    ATOM class_atom = (ATOM)GetClassLongPtrW(w->hwnd, GCW_ATOM);
    release_tooltip(w);
    SetWindowLongPtrW(w->hwnd, GWLP_USERDATA, 0);
    if (w->memory) {
        SelectObject(w->memory, w->original);
        DeleteDC(w->memory);
        if (w->bitmap) {
            w->bitmap->drawing_dc = NULL;
            bitmap_release(w->bitmap);
        }
    }
    window_release_dc(w);
    for (WinModal *modal = modal_forms; modal; modal = modal->previous) {
        if (modal->window == w->hwnd) modal->window = NULL;
        if (modal->previous_owner == w->hwnd) modal->previous_owner = NULL;
        if (modal->owner == w->hwnd) {
            /* DestroyWindow would also destroy the modal form's native window. */
            if (modal->window && GetWindow(modal->window, GW_OWNER) == w->hwnd) {
                SetWindowLongPtrW(modal->window, GWLP_HWNDPARENT, (LONG_PTR)modal->previous_owner);
            }
            modal->owner = NULL;
            modal->focus = NULL;
        }
    }
    if (GetPropW(w->hwnd, form_shortcut_property)) {
        EnumThreadWindows(GetCurrentThreadId(), detach_owned_window, (LPARAM)w->hwnd);
    }
    if (DestroyWindow(w->hwnd) && class_atom) {
        // The class stays registered while another form of that class exists.
        UnregisterClassW(MAKEINTRESOURCEW(class_atom), instance);
    }
    if (w->taskbar_owner) DestroyWindow(w->taskbar_owner);
    if (w->hit_mask) DeleteObject(w->hit_mask);
    if (w->ink) {
        DeleteDC(w->ink);
        DeleteObject(w->ink_bitmap);
    }
    if (w->icon) DestroyIcon(w->icon);
    if (w->foreign_picture) IPicture_Release(w->foreign_picture);
    if (w->background) DeleteObject(w->background);
    if (w->drawing_font) DeleteObject(w->drawing_font);
    release_cursor(w);
    free(w);
}

static int32_t window_borrow(void **out, intptr_t hwnd) {
    if (!IsWindow((HWND)hwnd)) return 5;
    WinControl *window = calloc(1, sizeof(*window));
    if (!window) return 7;
    window->hwnd = (HWND)hwnd;
    window->borrowed = 1;
    *out = window;
    return 0;
}

static int32_t mdi_frame_new(void **out, VbaUiNotify hide, void *context, int has_dc) {
    void *handle;
    int32_t status = create_window(&handle, hide, context, L"VambasRuntimeMDIForm", NULL, 0);
    if (status) return status;
    WinControl *frame = handle;
    frame->temporary_dc = !has_dc;
    RECT bounds;
    if (!GetClientRect(frame->hwnd, &bounds)) {
        window_destroy(frame);
        return 5;
    }
    CLIENTCREATESTRUCT client = {.idFirstChild = 0x8000};
    frame->mdi_client = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"MDICLIENT", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
        0, 0, bounds.right, bounds.bottom, frame->hwnd, NULL, GetModuleHandleW(NULL), &client
    );
    if (!frame->mdi_client) {
        window_destroy(frame);
        return 429;
    }
    *out = frame;
    return 0;
}
static int32_t set_text(HWND hwnd,const uint16_t *text,uint32_t length) {
    if((size_t)length>SIZE_MAX/sizeof(WCHAR)-1)return 7;
    for(uint32_t i=0;i<length;i++)if(!text[i])return 5;
    WCHAR *s=malloc(((size_t)length+1)*sizeof(*s));if(!s)return 7;
    if(length)memcpy(s,text,(size_t)length*sizeof(*s));s[length]=0;
    int32_t status=SetWindowTextW(hwnd,s)?0:5;free(s);return status;
}
static int32_t window_title(void *window,const uint16_t *text,uint32_t length){return set_text(((WinControl*)window)->hwnd,text,length);}
static void show_window(WinControl *window, int command) {
    if (!window->shown && (window->startup == 1 || window->startup == 2)) {
        RECT bounds;
        GetWindowRect(window->hwnd, &bounds);
        SetWindowPos(
            window->hwnd, NULL,
            (GetSystemMetrics(SM_CXSCREEN) - (bounds.right - bounds.left)) / 2,
            (GetSystemMetrics(SM_CYSCREEN) - (bounds.bottom - bounds.top)) / 2,
            0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE
        );
    }
    window->shown = 1;
    ShowWindow(window->hwnd, command);
}

static void window_visible(void *window, int visible) {
    WinControl *form = window;
    if (visible) {
        show_window(form, SW_SHOW);
    } else {
        ShowWindow(form->hwnd, SW_HIDE);
    }
}

static void window_enable(void *window, int enabled) {
    WinControl *form = window;
    form->enabled = enabled;
    EnableWindow(form->hwnd, enabled && !form->disabled_by);
}

static int window_is_enabled(void *window) {
    WinControl *form = window;
    return IsWindowEnabled(form->hwnd) != FALSE;
}

static BOOL CALLBACK disable_for_modal(HWND hwnd, LPARAM context) {
    WinModal *modal = (WinModal *)context;
    WinControl *form = GetPropW(hwnd, form_shortcut_property);
    if (
        modal->window && hwnd != modal->window && form && !form->disabled_by &&
        IsWindowVisible(hwnd)
    ) {
        form->disabled_by = modal;
        EnableWindow(hwnd, FALSE);
    }
    return TRUE;
}

static BOOL CALLBACK enable_after_modal(HWND hwnd, LPARAM context) {
    WinModal *modal = (WinModal *)context;
    WinControl *form = GetPropW(hwnd, form_shortcut_property);
    if (form && form->disabled_by == modal) {
        form->disabled_by = NULL;
        EnableWindow(hwnd, form->enabled);
    }
    return TRUE;
}

static int32_t assign_window_owner(HWND hwnd, HWND owner, HWND *previous_owner) {
    SetLastError(0);
    LONG_PTR previous = SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, (LONG_PTR)owner);
    if (!previous && GetLastError()) return 5;
    if (previous_owner) *previous_owner = (HWND)previous;
    return 0;
}

static int32_t window_owner(void *window, void *owner_window) {
    WinControl *form = window;
    WinControl *owner = owner_window;
    if (form->borrowed) return 5;
    return assign_window_owner(form->hwnd, owner ? owner->hwnd : form->taskbar_owner, NULL);
}

static int32_t window_modal_begin(void *window, void *owner_window, void **out) {
    WinControl *form = window;
    HWND hwnd = form->hwnd;
    if (form->borrowed) return 5;
    for (WinModal *modal = modal_forms; modal; modal = modal->previous) {
        if (modal->window == hwnd) return 400;
    }
    WinControl *requested = owner_window;
    HWND owner = requested ? requested->hwnd : GetActiveWindow();
    if (!owner || owner == hwnd || !GetPropW(owner, form_shortcut_property)) owner = NULL;

    WinModal *modal = malloc(sizeof(*modal));
    if (!modal) return 7;
    *modal = (WinModal){.previous = modal_forms, .window = hwnd, .owner = owner};
    if (owner) {
        modal->focus = GetFocus();
        int32_t status = assign_window_owner(hwnd, owner, &modal->previous_owner);
        if (status) {
            free(modal);
            return status;
        }
    }
    modal_forms = modal;
    EnumThreadWindows(GetCurrentThreadId(), disable_for_modal, (LPARAM)modal);
    *out = modal;
    return 0;
}

static void window_modal_end(void *scope) {
    WinModal *modal = scope;
    EnumThreadWindows(GetCurrentThreadId(), enable_after_modal, (LPARAM)modal);
    HWND window = modal->window;
    HWND owner = modal->owner;
    HWND focus = modal->focus;
    HWND active = GetActiveWindow();
    if (window && owner && GetWindow(window, GW_OWNER) == owner) {
        SetWindowLongPtrW(window, GWLP_HWNDPARENT, (LONG_PTR)modal->previous_owner);
    }
    modal_forms = modal->previous;
    free(modal);

    if (
        owner && (!active || active == owner || active == window) &&
        (!window || !IsWindowVisible(window)) && IsWindowVisible(owner) && IsWindowEnabled(owner)
    ) {
        if (!IsChild(owner, focus) || !IsWindowVisible(focus) || !IsWindowEnabled(focus)) {
            focus = owner;
        }
        SetFocus(focus);
    }
}

static int32_t button_new(void **out,void *window,VbaUiNotify click,void *context) {
    WinControl *b=malloc(sizeof(*b));if(!b)return 7;
    *b=(WinControl){.notify=click,.context=context};
    b->hwnd=CreateWindowExW(0,L"BUTTON",L"",WS_CHILD|WS_TABSTOP|BS_PUSHBUTTON,
                           0,0,1,1,((WinControl*)window)->hwnd,NULL,GetModuleHandleW(NULL),NULL);
    if(!b->hwnd){free(b);return 429;}
    if (!SetPropW(b->hwnd, command_button_property, b)) {
        DestroyWindow(b->hwnd);
        free(b);
        return 7;
    }
    SetWindowLongPtrW(b->hwnd,GWLP_USERDATA,(LONG_PTR)b);
    ui_win32_subclass(b);
    *out=b;return 0;
}

static int32_t frame_new(void **out, void *container) {
    WinControl *parent = container;
    WinControl *frame = calloc(1, sizeof(*frame));
    if (!frame) return 7;
    frame->hwnd = CreateWindowExW(
        WS_EX_CONTROLPARENT, L"BUTTON", L"", WS_CHILD | WS_CLIPCHILDREN | BS_GROUPBOX,
        0, 0, 1, 1, parent->hwnd, NULL, GetModuleHandleW(NULL), NULL
    );
    if (!frame->hwnd) {
        free(frame);
        return 429;
    }
    frame->frame = 1;
    frame->frame_border = 1;
    SetWindowLongPtrW(frame->hwnd, GWLP_USERDATA, (LONG_PTR)frame);
    ui_win32_subclass(frame);
    SendMessageW(frame->hwnd, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), FALSE);
    *out = frame;
    return 0;
}
void ui_win32_destroy(void *button) {
    WinControl *b = button;
    release_tooltip(b);
    if (b->lightweight) invalidate_backdrops_above(b->hwnd);
    DestroyWindow(b->hwnd);
    if (b->icon) DestroyIcon(b->icon);
    if (b->foreign_picture) IPicture_Release(b->foreign_picture);
    if (b->font) DeleteObject(b->font);
    if (b->background) DeleteObject(b->background);
    release_cursor(b);
    free(b);
}
static int32_t button_update(void *button,const uint16_t *text,uint32_t length,VbaUiRect rect,int enabled,int visible) {
    WinControl *b=button;int32_t status=set_text(b->hwnd,text,length);if(status)return status;
    SetWindowPos(b->hwnd,NULL,rect.left,rect.top,rect.width,rect.height,SWP_NOZORDER|SWP_NOACTIVATE);
    EnableWindow(b->hwnd,enabled);ShowWindow(b->hwnd,visible?SW_SHOW:SW_HIDE);return 0;
}
static int32_t frame_update(
    void *handle, const uint16_t *text, uint32_t length, VbaUiRect rect,
    int enabled, int visible, int border, int appearance
) {
    WinControl *frame = handle;
    frame->frame_border = border;
    frame->frame_flat = !appearance;
    int32_t error = button_update(frame, text, length, rect, enabled, visible);
    InvalidateRect(frame->hwnd, NULL, TRUE);
    return error;
}

static void draw_frame(WinControl *frame, HDC dc) {
    RECT area;
    GetClientRect(frame->hwnd, &area);
    FillRect(dc, &area, frame->colored ? frame->background : GetSysColorBrush(COLOR_BTNFACE));
    if (!frame->frame_border) {
        /* VB6 shows no caption without a border. */
        if (frame->shapes) frame->shapes(frame->shapes_context, dc);
        return;
    }
    WCHAR buffer[256];
    WCHAR *text = buffer;
    int length = GetWindowTextLengthW(frame->hwnd);
    if ((size_t)length >= sizeof(buffer) / sizeof(*buffer)) text = malloc(((size_t)length + 1) * sizeof(*text));
    length = text ? GetWindowTextW(frame->hwnd, text, length + 1) : 0;

    HFONT font = (HFONT)SendMessageW(frame->hwnd, WM_GETFONT, 0, 0);
    HGDIOBJ previous = font ? SelectObject(dc, font) : NULL;
    TEXTMETRICW metrics;
    GetTextMetricsW(dc, &metrics);
    RECT edge = area;
    edge.top = metrics.tmHeight / 2;
    if (frame->frame_flat) FrameRect(dc, &edge, GetSysColorBrush(COLOR_WINDOWFRAME));
    else DrawEdge(dc, &edge, EDGE_ETCHED, BF_RECT);
    if (length > 0) {
        COLORREF color = frame->colored ? frame->foreground : GetSysColor(COLOR_BTNTEXT);
        if (!IsWindowEnabled(frame->hwnd)) color = GetSysColor(COLOR_GRAYTEXT);
        SetTextColor(dc, color);
        SetBkColor(dc, frame->colored ? frame->background_color : GetSysColor(COLOR_BTNFACE));
        SetBkMode(dc, OPAQUE);
        RECT caption = {area.left + 9, 0, area.right - 2, metrics.tmHeight};
        DrawTextW(dc, text, length, &caption, DT_SINGLELINE | DT_LEFT | DT_TOP);
    }
    if (previous) SelectObject(dc, previous);
    if (text != buffer) free(text);
    if (frame->shapes) frame->shapes(frame->shapes_context, dc);
}

static void draw_image(const WinControl *image, HDC dc) {
    RECT rect;
    GetClientRect(image->hwnd, &rect);
    int width = image->stretch ? rect.right : 0;
    int height = image->stretch ? rect.bottom : 0;
    if (image->foreign_picture) {
        draw_foreign_picture(image->foreign_picture, dc, width, height);
    } else if (image->icon) {
        DrawIconEx(dc, 0, 0, image->icon, width, height, 0, NULL, DI_NORMAL);
    } else {
        draw_bitmap_sized(dc, image->picture, width, height);
    }
    if (image->shapes) image->shapes(image->shapes_context, dc);
}

/* Draw into another child's DC when the label is behind an empty Image. */
static void draw_label_client(const WinControl *label, HDC dc) {
    HWND hwnd = label->hwnd;
    RECT rect;
    GetClientRect(hwnd, &rect);
    if (!label->transparent) {
        HBRUSH background = label->colored ? label->background : GetSysColorBrush(COLOR_BTNFACE);
        FillRect(dc, &rect, background);
    }

    int length = GetWindowTextLengthW(hwnd);
    if (length > 0 && length < INT_MAX) {
        WCHAR buffer[256];
        WCHAR *text = buffer;
        if ((size_t)length >= sizeof(buffer) / sizeof(*buffer)) text = malloc(((size_t)length + 1) * sizeof(*text));
        if (text) {
            length = GetWindowTextW(hwnd, text, length + 1);
            DWORD style = GetWindowLongPtrW(hwnd, GWL_STYLE);
            UINT flags = DT_EXPANDTABS | ((style & SS_NOPREFIX) ? DT_NOPREFIX : 0);
            switch (style & SS_TYPEMASK) {
            case SS_CENTER:
                flags |= DT_CENTER | DT_WORDBREAK;
                break;
            case SS_RIGHT:
                flags |= DT_RIGHT | DT_WORDBREAK;
                break;
            case SS_LEFT:
                flags |= DT_WORDBREAK;
                break;
            }
            if (label->font) SelectObject(dc, label->font);
            COLORREF color = label->colored ? label->foreground : GetSysColor(COLOR_WINDOWTEXT);
            SetTextColor(dc, IsWindowEnabled(hwnd) ? color : GetSysColor(COLOR_GRAYTEXT));
            SetBkMode(dc, TRANSPARENT);
            DrawTextW(dc, text, length, &rect, flags);
            if (text != buffer) free(text);
        }
    }
    if (label->shapes) label->shapes(label->shapes_context, dc);
}

static void print_client(HWND window, HWND target, HDC dc) {
    RECT rect;
    if (!GetClientRect(window, &rect)) return;
    MapWindowPoints(window, target, (POINT *)&rect, 2);
    if (!RectVisible(dc, &rect)) return;
    int saved = SaveDC(dc);
    if (!saved) return;
    IntersectClipRect(dc, rect.left, rect.top, rect.right, rect.bottom);
    OffsetViewportOrgEx(dc, rect.left, rect.top, NULL);
    SendMessageW(window, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT | PRF_ERASEBKGND);
    RestoreDC(dc, saved);
}

static void draw_lightweight_border(HWND window, HWND target, HDC dc) {
    int edge = (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_CLIENTEDGE) != 0;
    if (!edge && !(GetWindowLongPtrW(window, GWL_STYLE) & WS_BORDER)) return;
    RECT rect;
    if (!GetWindowRect(window, &rect)) return;
    MapWindowPoints(NULL, target, (POINT *)&rect, 2);
    if (edge) {
        DrawEdge(dc, &rect, EDGE_SUNKEN, BF_RECT);
    } else {
        FrameRect(dc, &rect, GetSysColorBrush(COLOR_WINDOWFRAME));
    }
}

/* The clipped DC leaves windows in front alone while the control keeps its HWND for input. */
static void draw_lightweight_backdrop(const WinControl *control, HDC dc) {
    HWND hwnd = control->hwnd;
    HWND parent = GetParent(hwnd);
    if (!parent) return;
    print_client(parent, hwnd, dc);
    HWND sibling = GetWindow(hwnd, GW_HWNDLAST);
    for (; sibling && sibling != hwnd; sibling = GetWindow(sibling, GW_HWNDPREV)) {
        WinControl *behind = GetPropW(sibling, control_property);
        if (!behind || !behind->lightweight || !IsWindowVisible(sibling)) continue;
        print_client(sibling, hwnd, dc);
        draw_lightweight_border(sibling, hwnd, dc);
    }
}

static int32_t control_colors(void *handle, int32_t back, int32_t fore) {
    COLORREF background, foreground;
    if (FAILED(OleTranslateColor((OLE_COLOR)back, NULL, &background))) return 380;
    if (FAILED(OleTranslateColor((OLE_COLOR)fore, NULL, &foreground))) return 380;
    if (!handle) return 0;
    WinControl *control = handle;
    HBRUSH brush = CreateSolidBrush(background);
    if (!brush) return 7;
    if (control->background) DeleteObject(control->background);
    control->background = brush;
    control->background_color = background;
    control->foreground = foreground;
    control->colored = 1;
    InvalidateRect(control->hwnd, NULL, TRUE);
    if (control->lightweight) invalidate_backdrops_above(control->hwnd);
    return 0;
}


static int32_t button_style(void *handle, int16_t style, int32_t value) {
    COLORREF color;
    if (FAILED(OleTranslateColor((OLE_COLOR)value, NULL, &color))) return 380;
    if (!handle) return 0;
    WinControl *button = handle;
    HBRUSH background = style ? CreateSolidBrush(color) : NULL;
    if (style && !background) return 7;
    LONG_PTR flags = GetWindowLongPtrW(button->hwnd, GWL_STYLE) & ~(BS_TYPEMASK | BS_FLAT);
    SetWindowLongPtrW(button->hwnd, GWL_STYLE,
        flags | (style ? BS_OWNERDRAW : BS_PUSHBUTTON | (button->flat_button ? BS_FLAT : 0)));
    if (button->background) DeleteObject(button->background);
    button->background = background;
    InvalidateRect(button->hwnd, NULL, TRUE);
    return 0;
}

static void button_appearance(void *handle, int flat) {
    WinControl *button = handle;
    button->flat_button = flat;
    if (!button->background) {
        LONG_PTR flags = GetWindowLongPtrW(button->hwnd, GWL_STYLE) & ~BS_FLAT;
        SetWindowLongPtrW(button->hwnd, GWL_STYLE, flags | (flat ? BS_FLAT : 0));
    }
    InvalidateRect(button->hwnd, NULL, TRUE);
}

static LRESULT draw_button(WinControl *button, const DRAWITEMSTRUCT *item) {
    UINT state = DFCS_BUTTONPUSH;
    if (button->flat_button) state |= DFCS_FLAT;
    if (item->itemState & ODS_DISABLED) state |= DFCS_INACTIVE;
    if (item->itemState & ODS_SELECTED) state |= DFCS_PUSHED;
    RECT area = item->rcItem;
    DrawFrameControl(item->hDC, &area, DFC_BUTTON, state);
    InflateRect(&area, -3, -3);
    if (!(item->itemState & ODS_DISABLED)) FillRect(item->hDC, &area, button->background);
    if (item->itemState & ODS_FOCUS) DrawFocusRect(item->hDC, &area);
    int length = GetWindowTextLengthW(button->hwnd);
    if (length <= 0 || (size_t)length >= SIZE_MAX / sizeof(WCHAR) - 1) return TRUE;
    WCHAR *text = malloc(((size_t)length + 1) * sizeof(*text));
    if (!text) return TRUE;
    int saved = SaveDC(item->hDC);
    if (saved) {
        HFONT font = (HFONT)SendMessageW(button->hwnd, WM_GETFONT, 0, 0);
        if (font) SelectObject(item->hDC, font);
        SetBkMode(item->hDC, TRANSPARENT);
        SetTextColor(item->hDC, GetSysColor(item->itemState & ODS_DISABLED ? COLOR_GRAYTEXT : COLOR_BTNTEXT));
        if (item->itemState & ODS_SELECTED) OffsetRect(&area, 1, 1);
        length = GetWindowTextW(button->hwnd, text, length + 1);
        DrawTextW(item->hDC, text, length, &area, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        RestoreDC(item->hDC, saved);
    }
    free(text);
    return TRUE;
}

static LRESULT CALLBACK child_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    WinControl *control = (WinControl *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (message == WM_NCDESTROY) {
        RemovePropW(hwnd, command_button_property);
        RemovePropW(hwnd, control_property);
    }
    if (message == WM_SETFOCUS) {
        SendMessageW(GetParent(hwnd), VBA_OCX_PAGE_FOCUS, 0, (LPARAM)hwnd);
    }
    if (message == VBA_OCX_PAGE_VALIDATE && control->input && control->input->validate) {
        return control->input->validate(control->input_context);
    }
    if (message == VBA_OCX_PAGE_COLOR) {
        LRESULT brush = child_colors(hwnd, (HDC)wparam);
        if (brush) return brush;
    }
    if (control->standard) {
        int handled = 0;
        LRESULT result = control->standard(control, message, wparam, lparam, &handled);
        if (handled) return result;
    }
    if (message == VBA_OCX_PAGE_COMMAND) {
        if (HIWORD(wparam) == BN_CLICKED && control->notify) control->notify(control->context);
        return 0;
    }
    if (control->frame && message == WM_COMMAND && lparam && receives_child_command(hwnd, (HWND)lparam)) {
        child_command(hwnd, VBA_OCX_PAGE_COMMAND, wparam, (HWND)lparam);
        return 0;
    }
    if (control->frame && (message == WM_HSCROLL || message == WM_VSCROLL) && lparam && GetParent((HWND)lparam) == hwnd) {
        child_command(hwnd, VBA_UI_SCROLL, wparam, (HWND)lparam);
        return 0;
    }
    if (control->frame && (message == VBA_OCX_PAGE_EVENT_ERROR || message == VBA_OCX_PAGE_FOCUS)) {
        SendMessageW(GetParent(hwnd), message, wparam, lparam);
        return 0;
    }
    if (control->frame && message == WM_PRINTCLIENT) {
        draw_frame(control, (HDC)wparam);
        return 0;
    }
    if (control->frame && message == WM_ERASEBKGND) return 1;
    if (control->frame && message == WM_PAINT) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        if (dc) draw_frame(control, dc);
        EndPaint(hwnd, &paint);
        return 0;
    }
    if (control->frame && (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORSTATIC || message == WM_CTLCOLORLISTBOX)) {
        LRESULT brush = child_colors((HWND)lparam, (HDC)wparam);
        if (brush) return brush;
        brush = SendMessageW((HWND)lparam, VBA_OCX_PAGE_COLOR, wparam, 0);
        if (brush) return brush;
    }
    if (control->frame && message == WM_DRAWITEM) {
        const DRAWITEMSTRUCT *item = (const DRAWITEMSTRUCT *)lparam;
        if (item && ui_win32_draws_item(item->CtlType)) {
            return SendMessageW(item->hwndItem, VBA_UI_DRAW_ITEM, 0, lparam);
        }
    }
    if (message == VBA_UI_DRAW_ITEM && control->background) {
        return draw_button(control, (const DRAWITEMSTRUCT *)lparam);
    }
    if (control->frame && message == WM_NCHITTEST) return HTCLIENT; /* A group box is transparent. */
    if (control->input) {
        if (control->clicks == VBA_UI_CLICKS_INSIDE) {
            if (mouse_message(control, message, wparam, lparam)) return 0;
        } else if (message >= WM_MOUSEFIRST && message <= WM_MBUTTONDBLCLK) {
            return native_mouse_message(control, message, wparam, lparam);
        }
        if (ui_win32_key(control, message, &wparam)) return 0;
        if (message == WM_SETFOCUS) control->input->focus(control->input_context);
    }
    if (message == WM_SETCURSOR && control->cursor) {
        SetCursor(control->cursor);
        return TRUE;
    }
    if (message == WM_PRINTCLIENT && control->lightweight) {
        HDC dc = (HDC)wparam;
        if (control->image) {
            if (image_has_picture(control)) draw_image(control, dc);
            return 0;
        }
        draw_label_client(control, dc);
        return 0;
    }
    if (message == WM_ERASEBKGND && control->lightweight && lightweight_needs_backdrop(control)) return 1;
    if (message == WM_PAINT && control->lightweight && (control->image || control->transparent)) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        if (dc) {
            int backdrop = lightweight_needs_backdrop(control);
            if (backdrop) draw_lightweight_backdrop(control, dc);
            if (!control->image) {
                draw_label_client(control, dc);
            } else if (!backdrop) {
                draw_image(control, dc);
            }
        }
        EndPaint(hwnd, &paint);
        return 0;
    }
    if (message == WM_PAINT && control->shapes) {
        LRESULT result = CallWindowProcW(control->original_proc, hwnd, message, wparam, lparam);
        HDC dc = GetDC(hwnd);
        if (dc) {
            control->shapes(control->shapes_context, dc);
            ReleaseDC(hwnd, dc);
        }
        return result;
    }
    return CallWindowProcW(control->original_proc, hwnd, message, wparam, lparam);
}

void ui_win32_subclass(WinControl *control) {
    if (!control->original_proc && GetParent(control->hwnd)) {
        control->original_proc = (WNDPROC)SetWindowLongPtrW(control->hwnd, GWLP_WNDPROC, (LONG_PTR)child_proc);
        SetPropW(control->hwnd, control_property, control);
        place_new_child(control);
    }
}

int ui_win32_covered(HWND window, POINT point) {
    int covered = 0;
    HWND hit = WindowFromPoint(point); /* Passes over disabled controls. */
    while (hit && hit != window) {
        if (GetPropW(hit, control_property)) covered = 1;
        hit = GetAncestor(hit, GA_PARENT);
    }
    return hit && covered;
}

static int32_t static_new(void **out, void *window, VbaUiNotify click, void *context, int image) {
    WinControl *parent = window;
    WinControl *label = malloc(sizeof(*label));
    if (!label) return 7;
    *label = (WinControl){.notify = click, .context = context, .image = image, .lightweight = 1};
    label->hwnd = CreateWindowExW(
        0, L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS | SS_LEFT | SS_NOTIFY,
        0, 0, 1, 1, parent->hwnd, NULL, GetModuleHandleW(NULL), NULL
    );
    if (!label->hwnd) {
        free(label);
        return 429;
    }
    SetWindowLongPtrW(label->hwnd, GWLP_USERDATA, (LONG_PTR)label);
    ui_win32_subclass(label);
    *out = label;
    return 0;
}

static int32_t label_new(void **out, void *window, VbaUiNotify click, void *context) {
    return static_new(out, window, click, context, 0);
}

static int32_t image_new(void **out, void *window, VbaUiNotify click, void *context) {
    return static_new(out, window, click, context, 1);
}
static void *native_handle(void *control){return ((WinControl*)control)->hwnd;}
static WinControl *dispatch_form(HWND window) {
    HWND root = GetAncestor(window, GA_ROOT);
    return root ? GetPropW(root, form_shortcut_property) : NULL;
}

/* The arrow keys move the focus between the buttons of a form. */
static int leaves_arrows(HWND window, LRESULT code) {
    if ((code & (DLGC_RADIOBUTTON | DLGC_WANTARROWS)) == DLGC_RADIOBUTTON) return 1;
    if ((WNDPROC)GetWindowLongPtrW(window, GWLP_WNDPROC) != child_proc) return 0;
    WinControl *control = (WinControl *)GetWindowLongPtrW(window, GWLP_USERDATA);
    return control && control->input && control->clicks == VBA_UI_CLICKS_BUTTON;
}

/* Handles the keys that VB6 uses for the form. Its controls do not see them. */
static int form_navigation(MSG *message, int16_t shift) {
    HWND window = message->hwnd;
    WPARAM key = message->wParam;
    WinControl *form = dispatch_form(window);
    if (!form) return 0;
    if (message->message == WM_SYSKEYDOWN) {
        if (!(shift & 4) || key == VK_MENU) return 0;
        if (form->mnemonic && form->mnemonic(form->context, message, shift)) return 1;
        form = dispatch_form(window);
        WCHAR character = (WCHAR)MapVirtualKeyW((UINT)key, 2); /* MAPVK_VK_TO_CHAR */
        return form && character && form->shortcut(form->shortcut_context, character, 1, 0);
    }
    int tab = key == VK_TAB;
    int arrow = !shift && key >= VK_LEFT && key <= VK_DOWN;
    if (!(shift & 6) && (tab || arrow) && form->tab) {
        LRESULT code = SendMessageW(window, WM_GETDLGCODE, key, (LPARAM)message);
        int traverse = tab ? !(code & DLGC_WANTTAB) : leaves_arrows(window, code);
        if (traverse && !(code & DLGC_WANTALLKEYS)) {
            int direction = tab ? shift & VBA_UI_TAB_BACK : VBA_UI_TAB_ARROW | (key == VK_LEFT || key == VK_UP);
            form = dispatch_form(window);
            if (form && form->tab && form->tab(form->context, direction)) return 1;
        }
    }
    if (key != VK_RETURN && key != VK_ESCAPE) return 0;
    form = dispatch_form(window);
    /* Some controls change how they handle the key after a dialog query. */
    if (!form || !form->shortcut(form->shortcut_context, (uint16_t)key, 0, 1)) return 0;
    if (SendMessageW(window, WM_GETDLGCODE, key, (LPARAM)message) & DLGC_WANTALLKEYS) return 0;
    form = dispatch_form(window);
    return form && form->shortcut(form->shortcut_context, (uint16_t)key, 0, 0);
}

static int preview_site_key(
    HWND window, HWND target, enum VbaUiKeyAction action, int16_t *key, int16_t shift
) {
    if (!window || GetPropW(window, form_shortcut_property)) return 0;
    if (preview_site_key(GetAncestor(window, GA_PARENT), target, action, key, shift)) return 1;
    if (!IsWindow(target)) return 1;
    WinControl *site = GetPropW(window, focus_site_property);
    if (!site || !site->key_events || !IsChild(window, target)) return 0;
    return site->key_events(site->key_context, action, key, shift, 1);
}

static void dispatch_message(MSG *message) {
    if (classic_source && message->message == WM_KEYDOWN && message->wParam == VK_ESCAPE) {
        classic_finish(0);
        return;
    }
    int down = message->message == WM_KEYDOWN || message->message == WM_SYSKEYDOWN;
    int up = message->message == WM_KEYUP || message->message == WM_SYSKEYUP;
    int16_t shift = key_modifiers();
    if (down) {
        WPARAM key = message->wParam;
        consumed_key = 0;
        if (form_navigation(message, shift)) {
            if (message->message == WM_KEYDOWN) consumed_key = key;
            return;
        }
    }
    if (up && consumed_key && message->wParam == consumed_key) {
        consumed_key = 0;
        return;
    }
    if (message->message == WM_SYSCHAR) {
        WinControl *form = dispatch_form(message->hwnd);
        if (form && form->shortcut(form->shortcut_context, (uint16_t)message->wParam, 1, 0)) return;
    }
    if (down || up || message->message == WM_CHAR) {
        WinControl *form = dispatch_form(message->hwnd);
        enum VbaUiKeyAction action = down ? VBA_UI_KEY_DOWN : up ? VBA_UI_KEY_UP : VBA_UI_KEY_PRESS;
        HWND target = message->hwnd;
        int16_t original = action == VBA_UI_KEY_PRESS ? ansi_key((WCHAR)message->wParam) : (int16_t)message->wParam;
        int16_t key = original;
        int consumed = form && form->key_events &&
            form->key_events(form->key_context, action, &key, shift, target != form->hwnd);
        if (target && !IsWindow(target)) return;
        if (!consumed) consumed = preview_site_key(GetAncestor(target, GA_PARENT), target, action, &key, shift);
        /* Clearing KeyDown still allows the corresponding KeyPress. */
        if (consumed) {
            if (down && !key && IsWindow(target)) TranslateMessage(message);
            return;
        }
        if (key != original) {
            message->wParam = action == VBA_UI_KEY_PRESS ? wide_key(key, (WCHAR)message->wParam) : (uint16_t)key;
        }
    }
    TranslateMessage(message);
    DispatchMessageW(message);
}

static void pump(void) {
    MSG message;
    for(int i=0;i<256 && PeekMessageW(&message,NULL,0,0,PM_REMOVE);i++) {
        if(message.message==WM_QUIT){PostQuitMessage((int)message.wParam);break;}
        dispatch_message(&message);
    }
}
static int32_t wait_event(void) {
    MSG message;int result=GetMessageW(&message,NULL,0,0);
    if(result<0)return 5;
    if(!result){PostQuitMessage((int)message.wParam);return -1;}
    dispatch_message(&message);return 0;
}
static int32_t window_bounds(void *window,VbaUiRect client,int position) {
    HWND hwnd=((WinControl*)window)->hwnd;RECT outer={0,0,client.width,client.height};
    if(!AdjustWindowRectEx(&outer,(DWORD)GetWindowLongPtrW(hwnd,GWL_STYLE),GetMenu(hwnd)!=NULL,(DWORD)GetWindowLongPtrW(hwnd,GWL_EXSTYLE)))return 5;
    return SetWindowPos(hwnd,NULL,client.left,client.top,outer.right-outer.left,outer.bottom-outer.top,
                        SWP_NOZORDER|SWP_NOACTIVATE|(position?0:SWP_NOMOVE))?0:5;
}

static void window_events(void *window,VbaUiNotify activate,VbaUiNotify deactivate){WinControl *w=window;w->activate=activate;w->deactivate=deactivate;}
static void window_resize_events(void *window, VbaUiResize resize) {
    WinControl *w = window;
    w->resize = resize;
}
static int32_t window_geometry(void *window,VbaUiRect *outer,VbaUiRect *client) {
 HWND hwnd=((WinControl*)window)->hwnd;RECT o,c;
 if(!GetWindowRect(hwnd,&o)||!GetClientRect(hwnd,&c))return 5;
 *outer=(VbaUiRect){o.left,o.top,o.right-o.left,o.bottom-o.top};
 *client=(VbaUiRect){o.left,o.top,c.right,c.bottom};return 0;
}
static int32_t window_outer(void *window, VbaUiRect outer, int position) {
    WinControl *w = window;
    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
    if (!position) flags |= SWP_NOMOVE;
    if (!SetWindowPos(w->hwnd, NULL, outer.left, outer.top, outer.width, outer.height, flags)) return 5;
    if (position) w->startup = 0;
    return 0;
}

static int32_t screen_pixels(int32_t *out, int vertical) {
    int pixels = GetSystemMetrics(vertical ? SM_CYSCREEN : SM_CXSCREEN);
    if (pixels <= 0) return 5;
    *out = pixels;
    return 0;
}

static int screen_dpi(int vertical) {
    HDC dc = GetDC(NULL);
    if (!dc) return 96;
    int dpi = GetDeviceCaps(dc, vertical ? LOGPIXELSY : LOGPIXELSX);
    ReleaseDC(NULL, dc);
    return dpi > 0 ? dpi : 96;
}
static int32_t window_style(
    void *window, int border, int maxbutton, int startup, int control_box, int moveable, int show_in_taskbar
) {
    WinControl *form = window;
    if (!show_in_taskbar && !form->taskbar_owner) {
        /* A hidden owner suppresses the taskbar button without changing the frame. */
        HWND owner = CreateWindowExW(
            0, L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, GetModuleHandleW(NULL), NULL
        );
        if (!owner) return 429;
        int32_t error = assign_window_owner(form->hwnd, owner, NULL);
        if (error) {
            DestroyWindow(owner);
            return error;
        }
        form->taskbar_owner = owner;
    }
    form->startup = startup;
    form->fixed_position = !moveable;
    DWORD style = border == 0 ? WS_POPUP : WS_OVERLAPPED | WS_CAPTION;
    if (border && control_box) style |= WS_SYSMENU;
    if (border == 2 || border == 5) style |= WS_THICKFRAME;
    if (border != 0 && border != 3 && border != 4 && border != 5) style |= WS_MINIMIZEBOX;
    form->allow_min_button = (style & WS_MINIMIZEBOX) != 0;
    if (maxbutton && (border == 1 || border == 2)) style |= WS_MAXIMIZEBOX;
    DWORD ex = border == 4 || border == 5 ? WS_EX_TOOLWINDOW : 0;
    if (form->vb6_window_class && show_in_taskbar) ex |= WS_EX_APPWINDOW;
    RECT client;
    GetClientRect(form->hwnd, &client);
    LONG_PTR current_style = GetWindowLongPtrW(form->hwnd, GWL_STYLE);
    SetWindowLongPtrW(form->hwnd, GWL_STYLE, style | (current_style & (WS_VISIBLE | WS_DISABLED | WS_CLIPCHILDREN)));
    SetWindowLongPtrW(form->hwnd, GWL_EXSTYLE, ex);
    SetWindowPos(
        form->hwnd, NULL, 0, 0, 0, 0,
        SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE
    );
    return window_bounds(window, (VbaUiRect){0, 0, client.right, client.bottom}, 0);
}
static void window_min_button(void *window, int enabled) {
    WinControl *w = window;
    LONG_PTR style = GetWindowLongPtrW(w->hwnd, GWL_STYLE);
    LONG_PTR changed = enabled && w->allow_min_button ? style | WS_MINIMIZEBOX : style & ~WS_MINIMIZEBOX;
    if (changed == style) return;
    SetWindowLongPtrW(w->hwnd, GWL_STYLE, changed);
    SetWindowPos(w->hwnd, NULL, 0, 0, 0, 0,
        SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}
static int32_t prepare_dc(WinControl *w, int autoredraw) {
    if (!w->dc && (!autoredraw || !w->temporary_dc)) {
        w->dc = GetDC(w->hwnd);
        if (!w->dc) return 429;
        if (w->drawing_font) SelectObject(w->dc, w->drawing_font);
    }
    if (autoredraw && !w->memory) {
        w->memory = CreateCompatibleDC(w->dc);
        if (!w->memory) return 7;
        if (w->drawing_font) SelectObject(w->memory, w->drawing_font);
    }
    return 0;
}

static int32_t window_dc(void *window, int autoredraw, void **out) {
    WinControl *w = window;
    int32_t status = prepare_dc(w, autoredraw);
    if (status) return status;
    if (autoredraw) {
        SIZE size;
        status = image_size(&size, w);
        if (!status) status = resize_buffer(w, size.cx, size.cy);
        if (status) return status;
    }
    HDC dc = autoredraw ? w->memory : w->dc;
    if (w->foreground_set) SetTextColor(dc, w->foreground);
    *out = dc;
    return 0;
}
static int32_t window_autoredraw(void *window,int enabled) {
 WinControl *w=window;
 if(enabled){void *dc=NULL;int32_t status=window_dc(window,1,&dc);if(status)return status;}
 w->buffered=enabled!=0;return 0;
}
static int32_t window_refresh(void *window){HWND hwnd=((WinControl*)window)->hwnd;return RedrawWindow(hwnd,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_UPDATENOW|RDW_NOCHILDREN)?0:5;}

static UINT window_border(HWND window, int border, int appearance) {
    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
    LONG_PTR old_style = GetWindowLongPtrW(window, GWL_STYLE);
    LONG_PTR old_ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
    LONG_PTR style = (old_style & ~WS_BORDER) | (border && !appearance ? WS_BORDER : 0);
    LONG_PTR ex = (old_ex & ~WS_EX_CLIENTEDGE) | (border && appearance ? WS_EX_CLIENTEDGE : 0);
    if (style != old_style || ex != old_ex) {
        SetWindowLongPtrW(window, GWL_STYLE, style);
        SetWindowLongPtrW(window, GWL_EXSTYLE, ex);
        flags |= SWP_FRAMECHANGED;
    }
    return flags;
}

static int32_t resize_picturebox(
    WinControl *w, VbaUiRect bounds, UINT flags, const VbaUiPicture *picture, IPicture *foreign,
    int picture_changed, int autoredraw
) {
    if (!SetWindowPos(w->hwnd, NULL, bounds.left, bounds.top, bounds.width, bounds.height, flags)) return 5;
    if (picture_changed && (w->bitmap || autoredraw)) {
        RECT client;
        if (!GetClientRect(w->hwnd, &client)) return 5;
        int32_t status = prepare_dc(w, 1);
        if (status) return status;
        return replace_buffer(w, client.right, client.bottom, picture, foreign, 0);
    } else if (autoredraw) {
        void *dc;
        return window_dc(w, 1, &dc);
    }
    return 0;
}

static int32_t picturebox_update(
    void *handle, const VbaUiPicture *picture, VbaObject *value, VbaUiRect bounds,
    int enabled, int visible, int border, int appearance, int autoredraw
) {
    WinControl *w = handle;
    IPicture *foreign = NULL;
    int foreign_changed = value != (w ? w->foreign_picture_source : NULL);
    if (foreign_changed && value) {
        HRESULT hr = vbv_marshal_call_query((void **)&foreign, value, (const uint8_t *)&IID_IPicture);
        if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
    }
    if (!w) {
        if (foreign) IPicture_Release(foreign);
        return 0;
    }
    /* Another size alone keeps what is drawn. Windows has the new area painted. */
    int picture_changed = w->picture != picture || foreign_changed;
    UINT flags = window_border(w->hwnd, border, appearance);
    int redraw = picture_changed || w->buffered != (autoredraw != 0) || (flags & SWP_FRAMECHANGED);
    int32_t status = resize_picturebox(w, bounds, flags, picture, foreign, picture_changed, autoredraw);
    if (status) {
        if (foreign) IPicture_Release(foreign);
        return status;
    }
    IPicture *previous = NULL;
    if (picture_changed) {
        previous = w->foreign_picture;
        w->foreign_picture = foreign;
        w->foreign_picture_source = value;
        w->picture = picture;
    }
    w->buffered = autoredraw != 0;
    EnableWindow(w->hwnd, enabled);
    ShowWindow(w->hwnd, visible ? SW_SHOWNA : SW_HIDE);
    if (redraw) InvalidateRect(w->hwnd, NULL, TRUE);
    if (previous) IPicture_Release(previous);
    return 0;
}

static int32_t picturebox_repaint(void *handle, int renew) {
    WinControl *w = handle;
    if (renew && w->bitmap) {
        SIZE size;
        int32_t status = image_size(&size, w);
        if (!status) status = replace_buffer(w, size.cx, size.cy, w->picture, w->foreign_picture, 0);
        if (status) return status;
    }
    InvalidateRect(w->hwnd, NULL, TRUE);
    return 0;
}

static int32_t window_picture(void *handle, const VbaUiPicture *picture) {
    WinControl *w = handle;
    if (w->bitmap || w->buffered) {
        SIZE size;
        int32_t status = image_size(&size, w);
        if (!status) status = prepare_dc(w, 1);
        if (!status) status = replace_buffer(w, size.cx, size.cy, picture, NULL, 0);
        if (status) return status;
    }
    w->picture = picture;
    InvalidateRect(w->hwnd, NULL, TRUE);
    return 0;
}

/* Drawing on the screen leaves out the controls on the window. */
static void exclude_children(HDC dc, HWND window) {
    for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        RECT rect;
        if (!IsWindowVisible(child) || !GetWindowRect(child, &rect)) continue;
        MapWindowPoints(NULL, window, (POINT *)&rect, 2);
        ExcludeClipRect(dc, rect.left, rect.top, rect.right, rect.bottom);
    }
}

static void clip_window_drawing(WinControl *window, HDC dc) {
    if (!window) return;
    if (!window->unclipped && dc != window->memory) exclude_children(dc, window->hwnd);
    if (window->windowless && window->transparent && window->clip_behavior) {
        if (window->hit_mask) {
            ExtSelectClipRgn(dc, window->hit_mask, RGN_AND);
        } else {
            IntersectClipRect(dc, 0, 0, 0, 0);
        }
    }
}

static int32_t drawing_dc(HDC *out, HWND *release, WinControl *w, void *paint_dc, int autoredraw) {
    *release = NULL;
    if (paint_dc) {
        *out = paint_dc;
        return 0;
    }
    if (w->temporary_dc && !autoredraw && !w->dc) {
        HDC dc = GetDC(w->hwnd);
        if (!dc) return 429;
        if (w->drawing_font) SelectObject(dc, w->drawing_font);
        if (w->foreground_set) SetTextColor(dc, w->foreground);
        *out = dc;
        *release = w->hwnd;
        return 0;
    }
    void *dc;
    int32_t error = window_dc(w, autoredraw, &dc);
    if (error) return error;
    *out = dc;
    return 0;
}

static int32_t clear_surface(WinControl *w, HDC dc) {
    if (dc != w->memory && has_background_image(w)) {
        return bitmap_draw(dc, w->bitmap, w->bitmap->width, w->bitmap->height);
    }
    RECT rect;
    if (!GetClientRect(w->hwnd, &rect)) return 5;
    if (dc == w->memory && w->bitmap) {
        SIZE size;
        int32_t error = image_size(&size, w);
        if (error) return error;
        SetRect(&rect, 0, 0, size.cx, size.cy);
        InvalidateRect(w->hwnd, NULL, FALSE);
        /* An empty image has the size of the window again. */
        if (w->bitmap->width > rect.right || w->bitmap->height > rect.bottom) {
            error = replace_buffer(w, rect.right, rect.bottom, NULL, NULL, 0);
            if (error) return error;
        }
    }
    HBRUSH background = w->background ? w->background : GetSysColorBrush(COLOR_BTNFACE);
    int saved = SaveDC(dc);
    WinPalette palette = select_window_palette(w, dc);
    clip_window_drawing(w, dc);
    BOOL filled = FillRect(dc, &rect, background);
    int32_t error = filled ? draw_picturebox(w->hwnd, dc, w->picture, w->foreign_picture) : 5;
    restore_window_palette(dc, palette);
    if (saved) RestoreDC(dc, saved);
    return error;
}

static int32_t picturebox_clear(void *handle, void *paint_dc) {
    WinControl *w = handle;
    HDC dc;
    HWND release;
    int32_t status = drawing_dc(&dc, &release, w, paint_dc, w->buffered);
    if (status) return status;
    status = clear_surface(w, dc);
    if (!status) clear_hit_ink(w);
    if (release) ReleaseDC(release, dc);
    return status;
}

static HBRUSH drawing_brush(const VbaUiDrawing *drawing) {
    static const int hatches[] = {
        [2] = HS_HORIZONTAL, [3] = HS_VERTICAL, [4] = HS_FDIAGONAL,
        [5] = HS_BDIAGONAL, [6] = HS_CROSS, [7] = HS_DIAGCROSS,
    };
    COLORREF color;
    if (FAILED(OleTranslateColor((OLE_COLOR)drawing->fill_color, NULL, &color))) color = drawing->fill_color & 0xffffff;
    if (drawing->fill_style == 1) return GetStockObject(NULL_BRUSH);
    if (!drawing->fill_style) return CreateSolidBrush(color);
    return CreateHatchBrush(hatches[drawing->fill_style], color);
}

static BOOL draw_on(HDC dc, const VbaUiDrawing *drawing) {
    int x1 = drawing->x1, y1 = drawing->y1, x2 = drawing->x2, y2 = drawing->y2;
    if (drawing->kind == VBA_UI_DRAW_LINE) return MoveToEx(dc, x1, y1, NULL) && LineTo(dc, x2, y2);
    int left = x1 < x2 ? x1 : x2, right = (x1 > x2 ? x1 : x2) + 1;
    int top = y1 < y2 ? y1 : y2, bottom = (y1 > y2 ? y1 : y2) + 1;
    int start_x = drawing->start_x, start_y = drawing->start_y;
    int end_x = drawing->end_x, end_y = drawing->end_y;
    switch (drawing->kind) {
    case VBA_UI_DRAW_LINE: break;
    case VBA_UI_DRAW_BOX:
        /* Without a border, VB6 fills only the inside. */
        if (drawing->style == PS_NULL) return Rectangle(dc, left + 1, top + 1, right, bottom);
        return Rectangle(dc, left, top, right, bottom);
    case VBA_UI_DRAW_ELLIPSE: return Ellipse(dc, left, top, right, bottom);
    case VBA_UI_DRAW_ARC: return Arc(dc, left, top, right, bottom, start_x, start_y, end_x, end_y);
    case VBA_UI_DRAW_PIE: return Pie(dc, left, top, right, bottom, start_x, start_y, end_x, end_y);
    }
    return FALSE;
}

static void record_hit_drawing(HDC ink, const VbaUiDrawing *drawing) {
    VbaUiDrawing mask = *drawing;
    mask.fill_color = RGB(255, 255, 255);
    HPEN pen = CreatePen(mask.style, mask.width, RGB(255, 255, 255));
    HBRUSH brush = drawing_brush(&mask);
    int saved = pen && brush ? SaveDC(ink) : 0;
    if (saved) {
        SelectObject(ink, pen);
        SelectObject(ink, brush);
        SetBkMode(ink, TRANSPARENT);
        draw_on(ink, &mask);
        RestoreDC(ink, saved);
    }
    if (pen) DeleteObject(pen);
    if (brush) DeleteObject(brush);
}

int32_t ui_win32_draw_dc(HDC dc, WinControl *w, const VbaUiDrawing *drawing) {
    COLORREF color;
    /* VB6 accepts any number as the colour of a graphics statement. */
    if (FAILED(OleTranslateColor((OLE_COLOR)drawing->color, NULL, &color))) color = drawing->color & 0xffffff;
    HPEN pen = CreatePen(drawing->style, drawing->width, color);
    HBRUSH brush = drawing_brush(drawing);
    int saved = pen && brush ? SaveDC(dc) : 0;
    BOOL drawn = FALSE;
    if (saved) {
        WinPalette palette = select_window_palette(w, dc);
        SelectObject(dc, pen);
        SelectObject(dc, brush);
        SetBkMode(dc, TRANSPARENT);
        SetROP2(dc, drawing->mode);
        clip_window_drawing(w, dc);
        drawn = draw_on(dc, drawing);
        restore_window_palette(dc, palette);
        RestoreDC(dc, saved);
    }
    if (pen) DeleteObject(pen);
    if (brush) DeleteObject(brush);
    if (!drawn) return 5;
    HDC ink = hit_ink(w);
    if (ink) record_hit_drawing(ink, drawing);
    if (w && dc == w->memory) InvalidateRect(w->hwnd, NULL, FALSE);
    return 0;
}

static int32_t window_draw(void *handle, void *paint_dc, int autoredraw, const VbaUiDrawing *drawing) {
    HDC dc;
    HWND release;
    int32_t error = drawing_dc(&dc, &release, handle, paint_dc, autoredraw);
    if (error) return error;
    error = ui_win32_draw_dc(dc, handle, drawing);
    if (release) ReleaseDC(release, dc);
    return error;
}

static int32_t window_point(int32_t *out, void *handle, void *paint_dc, int autoredraw, int32_t x, int32_t y) {
    WinControl *w = handle;
    HDC dc;
    HWND release;
    int32_t error = drawing_dc(&dc, &release, w, paint_dc, autoredraw);
    if (error) return error;
    RECT client;
    /* The image can be larger than a window that has become smaller. */
    int kept = w->bitmap && dc == w->memory;
    if (kept) SetRect(&client, 0, 0, w->bitmap->width, w->bitmap->height);
    if (kept || GetClientRect(w->hwnd, &client)) {
        POINT point = {x, y};
        *out = PtInRect(&client, point) ? (int32_t)GetPixel(dc, x, y) : -1;
    } else {
        error = 5;
    }
    if (release) ReleaseDC(release, dc);
    return error;
}

static int32_t picture_empty(VbaObject **out) {
    PICTDESC description = {.cbSizeofstruct = sizeof(description), .picType = PICTYPE_NONE};
    IDispatch *picture;
    HRESULT hr = OleCreatePictureIndirect(&description, &IID_IDispatch, FALSE, (void **)&picture);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 453;
    hr = vbv_com_dispatch_import(out, (IUnknown *)picture);
    IDispatch_Release(picture);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
    return 0;
}

static int32_t picturebox_image(void *handle, VbaUiPicture *picture, int16_t *matches) {
    WinControl *w = handle;
    void *dc;
    int32_t status = window_dc(w, 1, &dc);
    if (status) return status;
    if (!picture->bitmap && !picture->data) {
        w->bitmap->references++;
        *picture = bitmap_picture(w->bitmap);
    }
    *matches = picture->bitmap == w->bitmap ? -1 : 0;
    return 0;
}

static int32_t picturebox_store_image(void *handle, const VbaUiPicture *image, VbaUiPicture *out) {
    WinControl *w = handle;
    VbaUiBitmap *source = image->bitmap;
    /* A detached buffer is stable. Assigning the box's own Image as Picture
       also detaches it when picturebox_update installs the new drawing buffer. */
    if (!source->drawing_dc || (w && source == w->bitmap)) {
        source->references++;
        *out = bitmap_picture(source);
        return 0;
    }
    VbaUiBitmap *bitmap;
    int32_t status = bitmap_new(&bitmap, source->drawing_dc, source->width, source->height);
    if (status) return status;
    HDC dc = CreateCompatibleDC(source->drawing_dc);
    if (!dc) {
        bitmap_release(bitmap);
        return 7;
    }
    HGDIOBJ original = SelectObject(dc, bitmap->handle);
    if (!original) {
        DeleteDC(dc);
        bitmap_release(bitmap);
        return 5;
    }
    status = bitmap_draw(dc, source, source->width, source->height);
    SelectObject(dc, original);
    DeleteDC(dc);
    if (status) {
        bitmap_release(bitmap);
        return status;
    }
    *out = bitmap_picture(bitmap);
    return 0;
}
/* CreateIconFromResourceEx expects a cursor resource's hotspot words
   immediately before the bitmap. In a .cur file they live in the directory. */
static HICON load_picture(const uint8_t *data, size_t size, int cursor) {
    if (size < 22) return NULL;
    const uint8_t *entry = ui_picture_entry(data);
    uint32_t length, offset;
    memcpy(&length, entry + 8, 4);
    memcpy(&offset, entry + 12, 4);
    if (offset > size || length > size - offset) return NULL;
    if (!cursor) return CreateIconFromResourceEx((PBYTE)data + offset, length, TRUE, 0x30000, 0, 0, 0);
    if (length > UINT32_MAX - 4) return NULL;
    uint8_t *resource = malloc((size_t)length + 4);
    if (!resource) return NULL;
    memcpy(resource, entry + 4, 4);
    memcpy(resource + 4, data + offset, length);
    HICON icon = CreateIconFromResourceEx(resource, length + 4, FALSE, 0x30000, 0, 0, 0);
    free(resource);
    return icon;
}

static int32_t window_icon(void *window, const uint8_t *data, size_t size) {
    HICON icon = NULL;
    if (data) {
        icon = load_picture(data, size, 0);
        if (!icon) return 380;
    }
    WinControl *w = window;
    SendMessageW(w->hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);
    SendMessageW(w->hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icon);
    if (w->icon) DestroyIcon(w->icon);
    w->icon = icon;
    return 0;
}

static int32_t foreign_picture_size(VbaObject *foreign, int32_t *width, int32_t *height) {
    IPicture *picture;
    HRESULT hr = vbv_marshal_call_query((void **)&picture, foreign, (const uint8_t *)&IID_IPicture);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
    OLE_HANDLE handle;
    OLE_XSIZE_HIMETRIC cx = 0;
    OLE_YSIZE_HIMETRIC cy = 0;
    hr = IPicture_get_Handle(picture, &handle);
    if (SUCCEEDED(hr) && handle) {
        hr = IPicture_get_Width(picture, &cx);
        if (SUCCEEDED(hr)) hr = IPicture_get_Height(picture, &cy);
    }
    IPicture_Release(picture);
    if (FAILED(hr)) return 5;
    *width = MulDiv(cx, 1440, 2540);
    *height = MulDiv(cy, 1440, 2540);
    return 0;
}

static int32_t image_update(
    void *image, const VbaUiPicture *picture, VbaObject *foreign, VbaUiRect rect,
    int enabled, int visible, int stretch, int border, int appearance
) {
    WinControl *control = image;
    HICON icon = NULL;
    IPicture *automation = NULL;
    if (foreign) {
        HRESULT hr = vbv_marshal_call_query((void **)&automation, foreign, (const uint8_t *)&IID_IPicture);
        if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
        SHORT type;
        if (SUCCEEDED(IPicture_get_Type(automation, &type)) && type == PICTYPE_NONE) {
            IPicture_Release(automation);
            automation = NULL;
        }
    } else if (picture && picture->data && !picture->bitmap_width) {
        /* The cursor's image uses the same bitmap encoding as an icon. */
        icon = load_picture(picture->data, picture->size, 0);
        if (!icon) return 380;
    }
    if (control->icon) DestroyIcon(control->icon);
    IPicture *previous = control->foreign_picture;
    control->foreign_picture = automation;
    control->picture = picture;
    control->icon = icon;
    control->stretch = stretch;
    invalidate_backdrops_above(control->hwnd);
    UINT flags = window_border(control->hwnd, border, appearance);
    SetWindowPos(control->hwnd, NULL, rect.left, rect.top, rect.width, rect.height, flags);
    EnableWindow(control->hwnd, enabled);
    ShowWindow(control->hwnd, visible ? SW_SHOW : SW_HIDE);
    InvalidateRect(control->hwnd, NULL, TRUE);
    invalidate_backdrops_above(control->hwnd);
    if (previous) IPicture_Release(previous);
    return 0;
}

static int32_t picture_handle(VbaUiPicture *picture, int32_t *out) {
    if (picture->bitmap) {
        *out = HandleToLong(picture->bitmap->handle);
        return 0;
    }
    if (!picture->handle && picture->bitmap_width) {
        BITMAPINFO info = {0};
        memcpy(&info.bmiHeader, picture->data + 14, sizeof(info.bmiHeader));
        void *pixels;
        HBITMAP bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
        if (!bitmap) return 7;
        size_t stride = (size_t)((((uint64_t)info.bmiHeader.biWidth * info.bmiHeader.biBitCount + 31) / 32) * 4);
        memcpy(pixels, picture->data + picture->bitmap_offset, stride * (size_t)abs(info.bmiHeader.biHeight));
        picture->handle = bitmap;
    } else if (!picture->handle) {
        picture->handle = load_picture(picture->data, picture->size, picture->cursor);
        if (!picture->handle) return 380;
    }
    *out = HandleToLong(picture->handle);
    return 0;
}

/* A 32-bit bitmap from the top row on, selected into a device context. */
typedef struct {
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ previous;
    uint32_t *pixels; /* 0xRRGGBB */
} PixelSection;

static void section_delete(PixelSection *section) {
    if (section->previous) SelectObject(section->dc, section->previous);
    if (section->bitmap) DeleteObject(section->bitmap);
    if (section->dc) DeleteDC(section->dc);
}

static int32_t section_new(PixelSection *out, int width, int height) {
    BITMAPINFO info = {.bmiHeader = {
        .biSize = sizeof(info.bmiHeader), .biWidth = width, .biHeight = -height, .biPlanes = 1, .biBitCount = 32,
    }};
    void *pixels = NULL;
    PixelSection section = {.dc = CreateCompatibleDC(NULL)};
    section.bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
    if (section.dc && section.bitmap) section.previous = SelectObject(section.dc, section.bitmap);
    if (!section.previous) {
        section_delete(&section);
        return 7;
    }
    section.pixels = pixels;
    *out = section;
    return 0;
}

static int stretch(HDC dc, const VbaUiPainting *painting, HDC source, DWORD operation) {
    return StretchBlt(
        dc, painting->x, painting->y, painting->width, painting->height,
        source, painting->source_x, painting->source_y, painting->source_width, painting->source_height, operation
    ) != 0;
}

/* The mask leaves the background where the icon is transparent. */
static int32_t paint_icon(HDC dc, const VbaUiPainting *painting, HICON icon, int width, int height) {
    PixelSection mask, colors;
    int32_t error = section_new(&mask, width, height);
    if (error) return error;
    error = section_new(&colors, width, height);
    if (error) {
        section_delete(&mask);
        return error;
    }
    int drawn = DrawIconEx(mask.dc, 0, 0, icon, width, height, 0, NULL, DI_MASK) &&
        DrawIconEx(colors.dc, 0, 0, icon, width, height, 0, NULL, DI_NORMAL) &&
        stretch(dc, painting, mask.dc, SRCAND) && stretch(dc, painting, colors.dc, SRCPAINT);
    section_delete(&colors);
    section_delete(&mask);
    return drawn ? 0 : 5;
}

static int32_t paint_bitmap(HDC dc, const VbaUiPainting *painting, HBITMAP bitmap) {
    HDC source = CreateCompatibleDC(dc);
    if (!source) return 7;
    HGDIOBJ previous = SelectObject(source, bitmap);
    int drawn = previous && stretch(dc, painting, source, painting->operation);
    if (previous) SelectObject(source, previous);
    DeleteDC(source);
    return drawn ? 0 : 5;
}

/* OLE always draws all of a metafile, so a part is a larger picture in a clip. */
static int32_t paint_metafile(
    HDC dc, const VbaUiPainting *painting, IPicture *picture, OLE_XSIZE_HIMETRIC width, OLE_YSIZE_HIMETRIC height
) {
    if (!painting->source_width || !painting->source_height) return 5;
    int left = painting->x - MulDiv(painting->source_x, painting->width, painting->source_width);
    int top = painting->y - MulDiv(painting->source_y, painting->height, painting->source_height);
    int across = MulDiv(painting->width, MulDiv(width, 96, 2540), painting->source_width);
    int down = MulDiv(painting->height, MulDiv(height, 96, 2540), painting->source_height);
    if (!across || !down) return 0;
    RECT clip = {
        min(painting->x, painting->x + painting->width), min(painting->y, painting->y + painting->height),
        max(painting->x, painting->x + painting->width), max(painting->y, painting->y + painting->height),
    };
    IntersectClipRect(dc, clip.left, clip.top, clip.right, clip.bottom);
    HRESULT hr = IPicture_Render(picture, dc, left, top, across, down, 0, height, width, -height, NULL);
    return FAILED(hr) ? 5 : 0;
}

static int32_t paint_foreign(HDC dc, const VbaUiPainting *painting, VbaObject *foreign) {
    IPicture *picture;
    HRESULT hr = vbv_marshal_call_query((void **)&picture, foreign, (const uint8_t *)&IID_IPicture);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 481;
    SHORT type = PICTYPE_NONE;
    OLE_HANDLE handle = 0;
    OLE_XSIZE_HIMETRIC width = 0;
    OLE_YSIZE_HIMETRIC height = 0;
    hr = IPicture_get_Type(picture, &type);
    if (SUCCEEDED(hr)) hr = IPicture_get_Handle(picture, &handle);
    if (SUCCEEDED(hr)) hr = IPicture_get_Width(picture, &width);
    if (SUCCEEDED(hr)) hr = IPicture_get_Height(picture, &height);
    int32_t status = SUCCEEDED(hr) ? 0 : 5;
    if (!status && type != PICTYPE_BITMAP && painting->has_operation) status = 5;
    if (!status && type == PICTYPE_BITMAP) {
        status = paint_bitmap(dc, painting, LongToHandle((LONG)handle));
    } else if (!status && (type == PICTYPE_METAFILE || type == PICTYPE_ENHMETAFILE)) {
        status = paint_metafile(dc, painting, picture, width, height);
    } else if (!status) {
        /* The picture draws itself, with the source measured from its lower edge. */
        int left = MulDiv(painting->source_x, 2540, 96), top = MulDiv(painting->source_y, 2540, 96);
        int across = MulDiv(painting->source_width, 2540, 96), down = MulDiv(painting->source_height, 2540, 96);
        hr = IPicture_Render(
            picture, dc, painting->x, painting->y, painting->width, painting->height,
            left, height - top, across, -down, NULL
        );
        if (FAILED(hr)) status = 5;
    }
    IPicture_Release(picture);
    return status;
}

static int32_t paint_local(HDC dc, const VbaUiPainting *painting, VbaUiPicture *picture) {
    if (picture->bitmap && picture->bitmap->drawing_dc) {
        return stretch(dc, painting, picture->bitmap->drawing_dc, painting->operation) ? 0 : 5;
    }
    if (picture->bitmap_width) {
        int32_t handle;
        int32_t error = picture_handle(picture, &handle);
        return error ? error : paint_bitmap(dc, painting, LongToHandle(handle));
    }
    const uint8_t *entry = ui_picture_entry(picture->data);
    HICON icon = load_picture(picture->data, picture->size, 0);
    if (!icon) return 481;
    int32_t error = paint_icon(dc, painting, icon, entry[0] ? entry[0] : 256, entry[1] ? entry[1] : 256);
    DestroyIcon(icon);
    return error;
}

int32_t ui_win32_paint_dc(
    HDC dc, WinControl *w, VbaUiPicture *picture, VbaObject *foreign, const VbaUiPainting *painting
) {
    /* As in VB6, where the image cannot be read while it is drawn on. */
    if (w && dc == w->memory && picture && picture->bitmap && picture->bitmap == w->bitmap) return 0;
    VbaUiDrawing pattern = {.fill_style = painting->fill_style, .fill_color = painting->fill_color};
    HBRUSH brush = drawing_brush(&pattern);
    int saved = brush ? SaveDC(dc) : 0;
    if (!saved) {
        if (brush) DeleteObject(brush);
        return 7;
    }
    WinPalette palette = select_window_palette(w, dc);
    SelectObject(dc, brush);
    SetBkMode(dc, TRANSPARENT);
    SetStretchBltMode(dc, COLORONCOLOR);
    clip_window_drawing(w, dc);
    int32_t error = foreign ? paint_foreign(dc, painting, foreign) : paint_local(dc, painting, picture);
    restore_window_palette(dc, palette);
    RestoreDC(dc, saved);
    DeleteObject(brush);
    if (!error) {
        HDC ink = hit_ink(w);
        if (ink && (picture || foreign)) {
            int64_t x2 = (int64_t)painting->x + painting->width;
            int64_t y2 = (int64_t)painting->y + painting->height;
            int64_t left = max(0, min(painting->x, x2));
            int64_t top = max(0, min(painting->y, y2));
            int64_t right = min(w->ink_width, max(painting->x, x2));
            int64_t bottom = min(w->ink_height, max(painting->y, y2));
            if (left < right && top < bottom) {
                PatBlt(ink, (int)left, (int)top, (int)(right - left), (int)(bottom - top), WHITENESS);
            }
        }
        if (w && dc == w->memory) InvalidateRect(w->hwnd, NULL, FALSE);
    }
    return error;
}

static int32_t window_paint_picture(
    void *handle, void *paint_dc, int autoredraw, VbaUiPicture *picture, VbaObject *foreign,
    const VbaUiPainting *painting
) {
    HDC dc;
    HWND release;
    int32_t error = drawing_dc(&dc, &release, handle, paint_dc, autoredraw);
    if (error) return error;
    error = ui_win32_paint_dc(dc, handle, picture, foreign, painting);
    if (release) ReleaseDC(release, dc);
    return error;
}

/* A pixel is transparent if the picture shows the background there, be it black
   or white. */
static int32_t picture_opacity(const VbaUiCanvas *canvas, IPicture *picture) {
    OLE_XSIZE_HIMETRIC width = 0;
    OLE_YSIZE_HIMETRIC height = 0;
    IPicture_get_Width(picture, &width);
    IPicture_get_Height(picture, &height);
    size_t count = (size_t)canvas->width * (size_t)canvas->height;
    static const uint32_t colors[] = {0, 0xffffff};
    PixelSection sections[2];
    int32_t error = section_new(&sections[0], canvas->width, canvas->height);
    if (error) return error;
    error = section_new(&sections[1], canvas->width, canvas->height);
    if (error) {
        section_delete(&sections[0]);
        return error;
    }
    for (int i = 0; i < 2 && !error; i++) {
        for (size_t at = 0; at < count; at++) sections[i].pixels[at] = colors[i];
        HRESULT hr = IPicture_Render(
            picture, sections[i].dc, 0, 0, canvas->width, canvas->height, 0, height, width, -height, NULL
        );
        if (FAILED(hr)) error = 481;
    }
    GdiFlush();
    for (size_t at = 0; at < count && !error; at++) {
        uint32_t on_black = sections[0].pixels[at] & 0xffffff, on_white = sections[1].pixels[at] & 0xffffff;
        if (on_black == colors[0] && on_white == colors[1]) canvas->pixels[at] &= 0xffffff;
    }
    section_delete(&sections[0]);
    section_delete(&sections[1]);
    return error;
}

static int32_t bitmap_canvas(VbaUiCanvas *out, HBITMAP bitmap) {
    BITMAP object;
    if (!GetObjectW(bitmap, sizeof(object), &object) || object.bmWidth <= 0 || object.bmHeight <= 0) return 481;
    PixelSection section;
    int32_t error = section_new(&section, object.bmWidth, object.bmHeight);
    if (error) return error;
    VbaUiPainting whole = {
        .width = object.bmWidth, .height = object.bmHeight,
        .source_width = object.bmWidth, .source_height = object.bmHeight, .operation = SRCCOPY,
    };
    error = paint_bitmap(section.dc, &whole, bitmap);
    GdiFlush();
    size_t count = (size_t)object.bmWidth * (size_t)object.bmHeight;
    uint32_t *pixels = error ? NULL : malloc(count * sizeof(*pixels));
    if (!error && !pixels) error = 7;
    for (size_t i = 0; i < count && !error; i++) {
        uint32_t color = section.pixels[i];
        pixels[i] = 0xff000000 | (color & 0xff) << 16 | (color & 0xff00) | (color >> 16 & 0xff);
    }
    section_delete(&section);
    if (!error) *out = (VbaUiCanvas){object.bmWidth, object.bmHeight, pixels};
    return error;
}

static int32_t open_picture(IPicture **out, const uint8_t *data, size_t size) {
    if (size > LONG_MAX) return 7;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
    void *copy = memory ? GlobalLock(memory) : NULL;
    if (!copy) {
        if (memory) GlobalFree(memory);
        return 7;
    }
    memcpy(copy, data, size);
    GlobalUnlock(memory);
    IStream *stream;
    if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream))) {
        GlobalFree(memory);
        return 7;
    }
    HRESULT hr = OleLoadPicture(stream, (LONG)size, TRUE, &IID_IPicture, (void **)out);
    IStream_Release(stream);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 481;
    return 0;
}

static int32_t picture_decode(VbaUiCanvas *out, const uint8_t *data, size_t size) {
    IPicture *picture;
    int32_t error = open_picture(&picture, data, size);
    if (error) return error;
    SHORT type = PICTYPE_NONE;
    OLE_HANDLE handle = 0;
    DWORD attributes = 0;
    IPicture_get_Type(picture, &type);
    IPicture_get_Handle(picture, &handle);
    IPicture_get_Attributes(picture, &attributes);
    VbaUiCanvas canvas;
    error = type == PICTYPE_BITMAP ? bitmap_canvas(&canvas, LongToHandle((LONG)handle)) : 481;
    if (!error && attributes & PICTURE_TRANSPARENT) {
        error = picture_opacity(&canvas, picture);
        if (error) free(canvas.pixels);
    }
    IPicture_Release(picture);
    if (!error) *out = canvas;
    return error;
}

static int32_t picture_dispatch(void **out, VbaUiPicture *picture) {
    VbaObject **cached = picture->bitmap ? &picture->bitmap->dispatch : &picture->dispatch;
    if (!*cached) {
        PICTDESC description = {
            .cbSizeofstruct = sizeof(description),
            .picType = PICTYPE_NONE,
        };
        if (picture->data || picture->bitmap) {
            int32_t handle;
            int32_t status = picture_handle(picture, &handle);
            if (status) return status == 7 ? E_OUTOFMEMORY : E_FAIL;
            if (picture->bitmap_width) {
                description.picType = PICTYPE_BITMAP;
                description.bmp.hbitmap = LongToHandle(handle);
                description.bmp.hpal = ui_palette_copy(picture->palette);
            } else {
                description.picType = PICTYPE_ICON;
                description.icon.hicon = LongToHandle(handle);
            }
        }
        IDispatch *dispatch = NULL;
        HRESULT hr = OleCreatePictureIndirect(&description, &IID_IDispatch, TRUE, (void **)&dispatch);
        if (FAILED(hr)) return hr;
        *cached = (VbaObject *)dispatch;
    }
    vbv_object_retain(*cached);
    *out = *cached;
    return S_OK;
}

static void picture_release_handle(VbaUiPicture *picture) {
    if (picture->bitmap_width) {
        DeleteObject(picture->handle);
    } else if (picture->cursor) {
        DestroyCursor(picture->handle);
    } else {
        DestroyIcon(picture->handle);
    }
}

static void control_input(void *handle, const VbaUiInput *input, void *context, enum VbaUiClicks clicks) {
    WinControl *control = handle;
    control->input = input;
    control->input_context = context;
    control->clicks = clicks;
}

static void window_post(void *window, VbaUiNotify run) {
    WinControl *control = window;
    control->posted = run;
    PostMessageW(control->hwnd, UI_POSTED, 0, 0);
}

static void set_pointer(void *handle, int value, const VbaUiPicture *picture, intptr_t foreign) {
    static const WORD ids[] = {
        0, 32512, 32515, 32513, 32512, 32646, 32643, 32645,
        32642, 32644, 32516, 32514, 32648, 32650, 32651, 32646,
    };
    WinControl *control = handle;
    if (control->borrowed) return;
    HCURSOR cursor = NULL;
    int owned = 0;
    if (value == 99 && picture && picture->data) {
        cursor = (HCURSOR)load_picture(picture->data, picture->size, picture->cursor);
        owned = cursor != NULL;
    } else if (value == 99 && foreign) {
        cursor = (HCURSOR)foreign;
    } else if (value > 0 && value < (int)(sizeof(ids) / sizeof(ids[0]))) {
        cursor = LoadCursorW(NULL, MAKEINTRESOURCEW(ids[value]));
    }
    HCURSOR previous = control->owned_cursor ? control->cursor : NULL;
    control->cursor = cursor;
    control->owned_cursor = owned;
    if (cursor && !control->picturebox) ui_win32_subclass(control);
    POINT point;
    RECT client;
    HWND hwnd = control->hwnd;
    if (GetCursorPos(&point) && WindowFromPoint(point) == hwnd &&
        ScreenToClient(hwnd, &point) && GetClientRect(hwnd, &client) &&
        PtInRect(&client, point)
    ) {
        SendMessageW(hwnd, WM_SETCURSOR, (WPARAM)hwnd, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    }
    if (previous) DestroyCursor(previous);
}

static int32_t cursor_handle(intptr_t *out, VbaObject *value) {
    IPicture *picture;
    HRESULT hr = vbv_marshal_call_query((void **)&picture, value, (const uint8_t *)&IID_IPicture);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
    SHORT type;
    OLE_HANDLE handle = 0;
    hr = IPicture_get_Type(picture, &type);
    if (SUCCEEDED(hr) && type != PICTYPE_NONE && type != PICTYPE_UNINITIALIZED) {
        hr = type == PICTYPE_ICON ? IPicture_get_Handle(picture, &handle) : E_INVALIDARG;
    }
    IPicture_Release(picture);
    if (FAILED(hr)) return 380;
    *out = (intptr_t)LongToHandle(handle);
    return 0;
}

static HWND create_tooltip(HWND owner) {
    static HMODULE tooltip_library;
    if (!tooltip_library) tooltip_library = LoadLibraryW(L"comctl32.dll");
    return CreateWindowExW(
        WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_ALWAYSTIP,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, owner,
        NULL, GetModuleHandleW(NULL), NULL
    );
}

static int32_t set_tooltip(WinControl *label, const VbaString *text) {
    uint32_t length = vbvrt_bstr_len(text->data);
    if (!length && !label->tooltip) return 0;
    VbaString next = {0};
    int32_t error = vbvrt_string_copy_construct(&next, text);
    if (error) return error;
    if (!label->tooltip) {
        label->tooltip = create_tooltip(label->hwnd);
        if (!label->tooltip) {
            vbvrt_string_drop(next);
            return 429;
        }
        TOOLINFOW tool = {.cbSize = sizeof(tool), .uFlags = TTF_IDISHWND | TTF_SUBCLASS,
            .hwnd = GetParent(label->hwnd), .uId = (UINT_PTR)label->hwnd, .lpszText = (WCHAR *)next.data};
        if (!SendMessageW(label->tooltip, TTM_ADDTOOLW, 0, (LPARAM)&tool)) {
            DestroyWindow(label->tooltip);
            label->tooltip = NULL;
            vbvrt_string_drop(next);
            return 429;
        }
    } else {
        TOOLINFOW tool = {.cbSize = sizeof(tool), .uFlags = TTF_IDISHWND | TTF_SUBCLASS,
            .hwnd = GetParent(label->hwnd), .uId = (UINT_PTR)label->hwnd,
            .lpszText = length ? (WCHAR *)next.data : L""};
        SendMessageW(label->tooltip, TTM_UPDATETIPTEXTW, 0, (LPARAM)&tool);
    }
    vbvrt_string_drop(label->tooltip_text);
    label->tooltip_text = next;
    return 0;
}

typedef struct {
    WinControl *control;
    BOOL failed;
} SiteTooltip;

static BOOL CALLBACK add_child_tool(HWND hwnd, LPARAM context) {
    SiteTooltip *site = (SiteTooltip *)context;
    site->failed = !site_tool(site->control, hwnd, TTM_ADDTOOLW);
    return !site->failed;
}

static int32_t window_tooltip(void *window, const VbaString *text) {
    WinControl *control = window;
    if (!vbvrt_bstr_len(text->data)) {
        release_tooltip(control);
        return 0;
    }

    VbaString next = {0};
    int32_t status = vbvrt_string_copy_construct(&next, text);
    if (status) return status;
    if (!control->tooltip) {
        control->tooltip = create_tooltip(control->hwnd);
        SiteTooltip site = {.control = control};
        if (!control->tooltip || !site_tool(control, control->hwnd, TTM_ADDTOOLW)) {
            site.failed = TRUE;
        } else {
            EnumChildWindows(control->hwnd, add_child_tool, (LPARAM)&site);
        }
        if (site.failed) {
            release_tooltip(control);
            vbvrt_string_drop(next);
            return 429;
        }
    }
    vbvrt_string_drop(control->tooltip_text);
    control->tooltip_text = next;
    SendMessageW(control->tooltip, TTM_UPDATE, 0, 0);
    return 0;
}

static int32_t window_help_context(void *window, int32_t id) {
    WinControl *control = window;
    return SetWindowContextHelpId(control->hwnd, (DWORD)id) ? 0 : 5;
}

static int32_t window_zorder(void *window, int front) {
    WinControl *control = window;
    HWND hwnd = control->hwnd;
    UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    if (!SetWindowPos(hwnd, child_order(control, front), 0, 0, 0, 0, flags)) return 5;
    HWND parent = GetParent(hwnd);
    RECT rect;
    if (control->lightweight && parent && IsWindowVisible(hwnd) && GetWindowRect(hwnd, &rect)) {
        MapWindowPoints(NULL, parent, (POINT *)&rect, 2);
        RedrawWindow(parent, &rect, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    return 0;
}

static int right_to_left_enabled(void) {
    return GetSystemMetrics(SM_MIDEASTENABLED) != 0;
}

static int32_t window_ole_target(void *window, VbaUiOleTarget target, void *context) {
    WinControl *control = window;
    if (!target) {
        ui_ole_revoke(&control->ole_target);
        return 0;
    }
    if (control->ole_target) return 0;
    return ui_ole_register(&control->ole_target, control->hwnd, target, context);
}

static int32_t window_ole_drag(
    int32_t *effect, void *window, VbaObject *data, int32_t allowed,
    VbaUiOleFeedback feedback, void *context
) {
    WinControl *control = window;
    return ui_ole_drag(effect, control->hwnd, data, allowed, feedback, context);
}

/* As DragDetect, but the release stays in the queue for the control. */
static int window_drag_gesture(void *window, int32_t x, int32_t y) {
    HWND hwnd = ((WinControl *)window)->hwnd;
    int wide = GetSystemMetrics(SM_CXDRAG), high = GetSystemMetrics(SM_CYDRAG);
    int moved = 0;
    POINT start = {x, y};
    ClientToScreen(hwnd, &start);
    SetCapture(hwnd);
    while (!moved && GetCapture() == hwnd) {
        MSG message;
        if (!PeekMessageW(&message, NULL, WM_MOUSEFIRST, WM_MOUSELAST, PM_NOREMOVE)) {
            /* Without a button there is no release to wait for. */
            if (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) >= 0) break;
            MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_MOUSE);
            continue;
        }
        if (message.message != WM_MOUSEMOVE) break;
        PeekMessageW(&message, NULL, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE);
        moved = abs(message.pt.x - start.x) >= wide || abs(message.pt.y - start.y) >= high;
    }
    if (GetCapture() == hwnd) ReleaseCapture();
    return moved;
}

static int32_t window_classic_site(void *window, int automatic, VbaUiClassicTarget target, void *context) {
    WinControl *control = window;
    if (!control->classic_target && !SetPropW(control->hwnd, classic_site_property, control)) return 7;
    control->classic_target = target;
    control->classic_context = context;
    control->classic_automatic = automatic;
    return 0;
}

static int32_t classic_foreign_icon(HICON *out, VbaObject *foreign) {
    void *view;
    int32_t hr = vbv_marshal_call_query(&view, foreign, (const uint8_t *)&IID_IPicture);
    if (hr < 0) return 380;
    IPicture *picture = view;
    SHORT type;
    OLE_HANDLE handle = 0;
    hr = IPicture_get_Type(picture, &type);
    if (hr >= 0 && type == PICTYPE_ICON) hr = IPicture_get_Handle(picture, &handle);
    IPicture_Release(picture);
    if (hr < 0 || !handle) return 380;
    *out = (HICON)LongToHandle((LONG)handle);
    return 0;
}

static int32_t window_classic_icon(void *window, const VbaUiPicture *local, VbaObject *foreign) {
    WinControl *control = window;
    HCURSOR next = NULL;
    if (local && local->cursor) {
        next = (HCURSOR)load_picture(local->data, local->size, 1);
        if (!next) return 380;
    } else if (local || foreign) {
        HICON icon;
        if (local) {
            if (!local->data || local->bitmap_width) return 380;
            icon = load_picture(local->data, local->size, 0);
            if (!icon) return 380;
        } else {
            int32_t status = classic_foreign_icon(&icon, foreign);
            if (status) return status;
        }
        ICONINFO info;
        BOOL got_info = GetIconInfo(icon, &info);
        if (local) DestroyIcon(icon);
        if (!got_info) return 380;
        info.fIcon = FALSE;
        info.xHotspot = 0;
        info.yHotspot = 0;
        next = (HCURSOR)CreateIconIndirect(&info);
        DeleteObject(info.hbmMask);
        if (info.hbmColor) DeleteObject(info.hbmColor);
        if (!next) return 380;
    }
    HCURSOR previous = control->classic_cursor;
    control->classic_cursor = next;
    if (classic_source == control->hwnd) SetCursor(next ? next : LoadCursorW(NULL, MAKEINTRESOURCEW(32512)));
    if (previous) DestroyCursor(previous);
    return 0;
}

static int32_t window_classic_drag(void *window, int16_t action) {
    WinControl *control = window;
    if (action == 1) return classic_begin(control->hwnd);
    if (classic_source == control->hwnd) classic_finish(action == 2);
    return 0;
}

static LOGFONTW describe_font(HDC dc, const VbaUiFont *font) {
    LOGFONTW description = {
        .lfHeight = (LONG)(-(font->size * GetDeviceCaps(dc, LOGPIXELSY) + 360000) / 720000),
        .lfWeight = font->weight, .lfCharSet = (BYTE)font->charset,
        .lfItalic = font->italic != 0, .lfUnderline = font->underline != 0,
        .lfStrikeOut = font->strikethrough != 0,
    };
    const WCHAR *family = font->name.data ? (const WCHAR *)font->name.data : L"Arial";
    wcsncpy(description.lfFaceName, family, LF_FACESIZE - 1);
    return description;
}

HFONT ui_win32_create_font(HDC dc, const VbaUiFont *font) {
    LOGFONTW description = describe_font(dc, font);
    return CreateFontIndirectW(&description);
}

static int32_t window_drawing_font(void *window, void *paint_dc, const VbaUiFont *local, VbaObject *foreign) {
    WinControl *control = window;
    LOGFONTW description = {0};
    if (foreign) {
        IFont *font;
        HRESULT hr = vbv_marshal_call_query((void **)&font, foreign, (const uint8_t *)&IID_IFont);
        if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
        HFONT handle;
        hr = IFont_get_hFont(font, &handle);
        if (SUCCEEDED(hr) && !GetObjectW(handle, sizeof(description), &description)) hr = E_FAIL;
        IFont_Release(font);
        if (FAILED(hr)) return 5;
    }
    if (!control) return 0;
    if (local) {
        HDC dc = GetDC(control->hwnd);
        if (!dc) return 429;
        description = describe_font(dc, local);
        ReleaseDC(control->hwnd, dc);
    }
    if (memcmp(&description, &control->drawing_font_description, sizeof(description)) != 0) {
        HFONT new_font = NULL;
        if (local || foreign) {
            new_font = CreateFontIndirectW(&description);
            if (!new_font) return 7;
        }
        HFONT select = new_font ? new_font : GetStockObject(SYSTEM_FONT);
        if (control->dc) SelectObject(control->dc, select);
        if (control->memory) SelectObject(control->memory, select);
        if (paint_dc) SelectObject(paint_dc, select);
        if (control->drawing_font) DeleteObject(control->drawing_font);
        control->drawing_font = new_font;
        control->drawing_font_description = description;
    }
    if (paint_dc && control->drawing_font) SelectObject(paint_dc, control->drawing_font);
    return 0;
}

static int32_t draw_window_text(WinControl *w, HDC dc, const VbaUiText *text, VbaUiTextSize *out) {
    TEXTMETRICW metrics;
    SIZE size = {0};
    if (text->length > INT_MAX || !GetTextMetricsW(dc, &metrics)) return 5;
    if (text->length && !GetTextExtentPoint32W(dc, (const WCHAR *)text->text, (int)text->length, &size)) return 5;
    *out = (VbaUiTextSize){.width = size.cx, .height = metrics.tmHeight, .average = metrics.tmAveCharWidth};
    if (!text->draw || !text->length) return 0;
    COLORREF color, back;
    if (FAILED(OleTranslateColor((OLE_COLOR)text->color, NULL, &color))) return 380;
    if (FAILED(OleTranslateColor((OLE_COLOR)text->back_color, NULL, &back))) return 380;
    int saved = SaveDC(dc);
    if (!saved) return 5;
    clip_window_drawing(w, dc);
    WinPalette palette = select_window_palette(w, dc);
    SetTextColor(dc, color);
    SetBkColor(dc, back);
    SetBkMode(dc, text->opaque ? OPAQUE : TRANSPARENT);
    SetTextAlign(dc, TA_LEFT | TA_TOP | TA_NOUPDATECP);
    BOOL drawn = ExtTextOutW(dc, text->x, text->y, 0, NULL, (const WCHAR *)text->text, (UINT)text->length, NULL);
    restore_window_palette(dc, palette);
    RestoreDC(dc, saved);
    if (!drawn) return 5;
    HDC ink = hit_ink(w);
    int ink_state = ink ? SaveDC(ink) : 0;
    if (ink_state) {
        HFONT font = GetCurrentObject(dc, OBJ_FONT);
        if (font) SelectObject(ink, font);
        SetTextColor(ink, RGB(255, 255, 255));
        SetBkColor(ink, RGB(255, 255, 255));
        SetBkMode(ink, text->opaque ? OPAQUE : TRANSPARENT);
        ExtTextOutW(ink, text->x, text->y, 0, NULL, (const WCHAR *)text->text, (UINT)text->length, NULL);
        RestoreDC(ink, ink_state);
    }
    if (dc == w->memory) InvalidateRect(w->hwnd, NULL, FALSE);
    return 0;
}

static int32_t window_text(
    void *handle, void *paint_dc, int autoredraw, const VbaUiText *text, VbaUiTextSize *out
) {
    HDC dc;
    HWND release;
    int32_t error = drawing_dc(&dc, &release, handle, paint_dc, autoredraw);
    if (error) return error;
    error = window_drawing_font(
        handle, release ? dc : paint_dc, text->foreign_font ? NULL : text->font, text->foreign_font
    );
    if (!error) error = draw_window_text(handle, dc, text, out);
    if (release) ReleaseDC(release, dc);
    return error;
}

static int CALLBACK found_family(const LOGFONTW *font, const TEXTMETRICW *metrics, DWORD type, LPARAM context) {
    (void)metrics;
    (void)type;
    memcpy((WCHAR *)context, font->lfFaceName, LF_FACESIZE * sizeof(WCHAR));
    return 0;
}

static int32_t font_family(uint16_t name[32]) {
    LOGFONTW wanted = {.lfCharSet = DEFAULT_CHARSET};
    memcpy(wanted.lfFaceName, name, sizeof(wanted.lfFaceName));
    HDC dc = GetDC(NULL);
    if (!dc) return 7;
    int missing = EnumFontFamiliesExW(dc, &wanted, found_family, (LPARAM)name, 0);
    HFONT font = missing ? CreateFontIndirectW(&wanted) : NULL;
    if (font) {
        HGDIOBJ previous = SelectObject(dc, font);
        WCHAR face[LF_FACESIZE];
        if (GetTextFaceW(dc, LF_FACESIZE, face)) memcpy(name, face, sizeof(face));
        SelectObject(dc, previous);
        DeleteObject(font);
    }
    ReleaseDC(NULL, dc);
    return missing ? 380 : 0;
}

typedef struct {
    IPropertyNotifySink sink;
    LONG references;
    IFont *font;
    IConnectionPoint *point;
    DWORD cookie;
    void (*changed)(void *context); /* NULL after font_unwatch. */
    void *context;
} FontLink;

static HRESULT STDMETHODCALLTYPE font_sink_query(IPropertyNotifySink *sink, REFIID iid, void **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IPropertyNotifySink)) return E_NOINTERFACE;
    *out = sink;
    IPropertyNotifySink_AddRef(sink);
    return S_OK;
}

static ULONG STDMETHODCALLTYPE font_sink_addref(IPropertyNotifySink *sink) {
    return (ULONG)InterlockedIncrement(&((FontLink *)sink)->references);
}

static ULONG STDMETHODCALLTYPE font_sink_release(IPropertyNotifySink *sink) {
    LONG references = InterlockedDecrement(&((FontLink *)sink)->references);
    if (!references) free(sink);
    return (ULONG)references;
}

static HRESULT STDMETHODCALLTYPE font_sink_changed(IPropertyNotifySink *sink, DISPID id) {
    (void)id;
    FontLink *link = (FontLink *)sink;
    if (link->changed) link->changed(link->context);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE font_sink_request(IPropertyNotifySink *sink, DISPID id) {
    (void)sink;
    (void)id;
    return S_OK;
}

static IPropertyNotifySinkVtbl font_sink_vtable = {
    font_sink_query, font_sink_addref, font_sink_release, font_sink_changed, font_sink_request
};

static int32_t font_read(void *handle, VbaUiFont *style) {
    IFont *font = ((FontLink *)handle)->font;
    BSTR name = NULL;
    CY size;
    SHORT weight, charset;
    BOOL italic, underline, strikethrough;
    HRESULT hr = IFont_get_Name(font, &name);
    if (SUCCEEDED(hr)) hr = IFont_get_Size(font, &size);
    if (SUCCEEDED(hr)) hr = IFont_get_Weight(font, &weight);
    if (SUCCEEDED(hr)) hr = IFont_get_Charset(font, &charset);
    if (SUCCEEDED(hr)) hr = IFont_get_Italic(font, &italic);
    if (SUCCEEDED(hr)) hr = IFont_get_Underline(font, &underline);
    if (SUCCEEDED(hr)) hr = IFont_get_Strikethrough(font, &strikethrough);
    if (FAILED(hr)) {
        SysFreeString(name);
        return hr == E_OUTOFMEMORY ? 7 : 5;
    }
    *style = (VbaUiFont){
        .size = size.int64, .charset = charset, .weight = weight, .italic = italic ? -1 : 0,
        .underline = underline ? -1 : 0, .strikethrough = strikethrough ? -1 : 0,
    };
    VbaStringView view = {.data = (const uint16_t *)name, .length = SysStringLen(name)};
    int32_t error = view.length ? vbvrt_string_from_view(&style->name, &view) : 0;
    SysFreeString(name);
    return error;
}

static void font_unwatch(void *handle) {
    FontLink *link = handle;
    link->changed = NULL;
    if (link->point) {
        IConnectionPoint_Unadvise(link->point, link->cookie);
        IConnectionPoint_Release(link->point);
        link->point = NULL;
    }
    IFont_Release(link->font);
    IPropertyNotifySink_Release(&link->sink);
}

static HRESULT font_connect(FontLink *link) {
    IConnectionPointContainer *container;
    HRESULT hr = IFont_QueryInterface(link->font, &IID_IConnectionPointContainer, (void **)&container);
    if (FAILED(hr)) return hr;
    IConnectionPoint *point;
    hr = IConnectionPointContainer_FindConnectionPoint(container, &IID_IPropertyNotifySink, &point);
    IConnectionPointContainer_Release(container);
    if (FAILED(hr)) return hr;
    hr = IConnectionPoint_Advise(point, (IUnknown *)&link->sink, &link->cookie);
    if (FAILED(hr)) {
        IConnectionPoint_Release(point);
        return hr;
    }
    link->point = point;
    return S_OK;
}

static int32_t font_watch(
    void **out, VbaUiFont *style, VbaObject *object, void (*changed)(void *context), void *context
) {
    IFont *font;
    HRESULT hr = vbv_marshal_call_query((void **)&font, object, (const uint8_t *)&IID_IFont);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
    FontLink *link = malloc(sizeof(*link));
    if (!link) {
        IFont_Release(font);
        return 7;
    }
    *link = (FontLink){.sink.lpVtbl = &font_sink_vtable, .references = 1, .font = font};
    int32_t error = font_read(link, style);
    if (!error && FAILED(font_connect(link))) {
        vbvrt_string_drop(style->name);
        error = 5;
    }
    if (error) {
        font_unwatch(link);
        return error;
    }
    link->changed = changed;
    link->context = context;
    *out = link;
    return 0;
}

static void install_font(WinControl *control, HFONT font) {
    SendMessageW(control->hwnd, WM_SETFONT, (WPARAM)font, TRUE);
    if (control->font) DeleteObject(control->font);
    control->font = font;
}

static int32_t button_font(void *handle, const VbaUiFont *font) {
    WinControl *button = handle;
    HDC dc = GetDC(button->hwnd);
    if (!dc) return 429;
    HFONT native_font = ui_win32_create_font(dc, font);
    ReleaseDC(button->hwnd, dc);
    if (!native_font) return 7;
    install_font(button, native_font);
    return 0;
}

static int32_t button_tooltip(void *handle, const VbaString *text) {
    return set_tooltip(handle, text);
}

static int32_t label_render(
    void *handle, const uint16_t *text, uint32_t length, VbaUiRect *rect,
    int enabled, int visible, const VbaUiLabel *style, const VbaUiFont *font
) {
    WinControl *label = handle;
    HDC dc = GetDC(label->hwnd);
    if (!dc) return 429;
    HFONT native_font = ui_win32_create_font(dc, font);
    if (!native_font) {
        ReleaseDC(label->hwnd, dc);
        return 7;
    }
    if (style->autosize) {
        int edge_x = style->border ? 2 * GetSystemMetrics(SM_CXBORDER) : 0;
        int edge_y = style->border ? 2 * GetSystemMetrics(SM_CYBORDER) : 0;
        HGDIOBJ previous = SelectObject(dc, native_font);
        RECT measure = {0, 0, style->wordwrap && rect->width > edge_x ? rect->width - edge_x : 0, 0};
        UINT flags = DT_CALCRECT | (style->wordwrap ? DT_WORDBREAK : 0) | (style->mnemonic ? 0 : DT_NOPREFIX);
        const WCHAR *caption = length ? (const WCHAR *)text : L" ";
        DrawTextW(dc, caption, length ? (int)length : 1, &measure, flags);
        if (!style->wordwrap) rect->width = (length ? measure.right : 0) + edge_x;
        rect->height = measure.bottom + edge_y;
        SelectObject(dc, previous);
    }
    ReleaseDC(label->hwnd, dc);

    int32_t error = set_tooltip(label, &style->tooltip);
    if (error) {
        DeleteObject(native_font);
        return error;
    }
    DWORD alignment = style->alignment == 1 ? SS_RIGHT :
        style->alignment == 2 ? SS_CENTER : style->wordwrap ? SS_LEFT : SS_LEFTNOWORDWRAP;
    invalidate_backdrops_above(label->hwnd);
    LONG_PTR native_style = GetWindowLongPtrW(label->hwnd, GWL_STYLE) & ~(SS_TYPEMASK | SS_NOPREFIX);
    SetWindowLongPtrW(label->hwnd, GWL_STYLE, native_style | alignment | (style->mnemonic ? 0 : SS_NOPREFIX));
    UINT frame_flags = window_border(label->hwnd, style->border, 0);
    if (frame_flags & SWP_FRAMECHANGED) {
        SetWindowPos(label->hwnd, NULL, 0, 0, 0, 0, frame_flags | SWP_NOMOVE | SWP_NOSIZE);
    }
    label->transparent = !style->backstyle;
    error = button_update(label, text, length, *rect, enabled, visible);
    if (error) {
        DeleteObject(native_font);
        return error;
    }
    install_font(label, native_font);
    invalidate_backdrops_above(label->hwnd);
    if (label->transparent) {
        RECT area;
        GetWindowRect(label->hwnd, &area);
        HWND parent = GetParent(label->hwnd);
        MapWindowPoints(NULL, parent, (POINT *)&area, 2);
        InvalidateRect(parent, &area, TRUE);
    }
    return 0;
}

static int has_children(WinMenu *menu) {for(WinMenu *m=menu->window->menus;m;m=m->next)if(m->parent==menu)return 1;return 0;}
static int32_t rebuild_menu(WinControl *w,WinMenu *parent,HMENU target) {
 while(GetMenuItemCount(target)>0)RemoveMenu(target,0,MF_BYPOSITION);
 for(WinMenu *m=w->menus;m;m=m->next)if(m->parent==parent && m->visible) {
  MENUITEMINFOW item={.cbSize=sizeof(item),.fMask=MIIM_ID|MIIM_STATE|MIIM_FTYPE,.wID=m->id,.fState=(m->enabled ? MFS_ENABLED : MFS_DISABLED) | (m->checked ? MFS_CHECKED : 0)};
  if(m->text && !wcscmp(m->text,L"-"))item.fType=MFT_SEPARATOR;
  else {item.fMask|=MIIM_STRING;item.dwTypeData=m->text?m->text:L"";}
  if(has_children(m) || !parent){int32_t status=rebuild_menu(w,m,m->popup);if(status)return status;item.fMask|=MIIM_SUBMENU;item.hSubMenu=m->popup;}
  if(!InsertMenuItemW(target,(UINT)-1,TRUE,&item))return 5;
 }
 DrawMenuBar(w->hwnd);return 0;
}
static int32_t menu_new(void **out,void *window,void *parent,VbaUiNotify click,void *context,int separator) {
 (void)separator;
 WinControl *w=window;WinMenu *m=malloc(sizeof(*m));if(!m)return 7;*m=(WinMenu){0};
 if(!w->bar){w->bar=CreateMenu();if(!w->bar){free(m);return 7;}SetMenu(w->hwnd,w->bar);}
 m->popup=CreatePopupMenu();if(!m->popup){free(m);return 7;}
 m->window=w;m->parent=parent;m->click=click;m->context=context;m->id=++w->next_id;m->enabled=m->visible=1;
 WinMenu **tail=&w->menus;while(*tail)tail=&(*tail)->next;*tail=m;
 *out=m;return 0;
}
static int32_t menu_place(void *menu, void *neighbor, int before) {
    WinMenu *item = menu;
    WinMenu *peer = neighbor;
    WinControl *window = item->window;
    WinMenu **slot = &window->menus;
    while (*slot != item) slot = &(*slot)->next;
    *slot = item->next;
    slot = &window->menus;
    while (*slot != peer) slot = &(*slot)->next;
    if (!before) slot = &peer->next;
    item->next = *slot;
    *slot = item;
    return rebuild_menu(window, NULL, window->bar);
}
static void menu_destroy(void *menu) {
 WinMenu *m=menu;WinControl *w=m->window;
 /* Remove all attachments before destroying this item's submenu. */
 while(GetMenuItemCount(w->bar)>0)RemoveMenu(w->bar,0,MF_BYPOSITION);
 for(WinMenu *n=w->menus;n;n=n->next)while(GetMenuItemCount(n->popup)>0)RemoveMenu(n->popup,0,MF_BYPOSITION);
 WinMenu **slot=&w->menus;while(*slot && *slot!=m)slot=&(*slot)->next;if(*slot)*slot=m->next;
 for(WinMenu *n=w->menus;n;n=n->next)if(n->parent==m)n->parent=NULL;
 DestroyMenu(m->popup);free(m->text);free(m);rebuild_menu(w,NULL,w->bar);
}
static int32_t menu_update(
    void *menu, const uint16_t *text, uint32_t length, int enabled, int visible, int checked
) {
    WinMenu *item = menu;
    if ((size_t)length > SIZE_MAX / sizeof(WCHAR) - 1) return 7;
    WCHAR *caption = malloc(((size_t)length + 1) * sizeof(*caption));
    if (!caption) return 7;
    if (length) memcpy(caption, text, length * sizeof(*caption));
    caption[length] = 0;

    WCHAR *old_caption = item->text;
    int old_enabled = item->enabled;
    int old_visible = item->visible;
    int old_checked = item->checked;
    item->text = caption;
    item->enabled = enabled;
    item->visible = visible;
    item->checked = checked;
    int32_t status = rebuild_menu(item->window, NULL, item->window->bar);
    if (status) {
        item->text = old_caption;
        item->enabled = old_enabled;
        item->visible = old_visible;
        item->checked = old_checked;
        free(caption);
        rebuild_menu(item->window, NULL, item->window->bar);
        return status;
    }
    free(old_caption);
    return 0;
}
static intptr_t instance(void){return (intptr_t)GetModuleHandleW(NULL);}

static WCHAR *dialog_text(const VbaString *s) {
    int n=vbvrt_slen(s);
    WCHAR *out=malloc(((size_t)n+1)*sizeof(*out));if(!out)return NULL;
    for(int i=0;i<n;i++)out[i]=vbvrt_unit(s,i);out[n]=0;return out;
}
static int32_t msgbox(int16_t *out,const VbaDialog *d) {
    if(d->has_help || (d->buttons&MB_HELP))return 453;
    WCHAR *prompt=dialog_text(&d->prompt),*title=dialog_text(&d->title);
    if(!prompt || !title){free(prompt);free(title);return 7;}
    int result=MessageBoxW(NULL,prompt,title,(UINT)d->buttons);
    free(prompt);free(title);if(!result)return 429;*out=(int16_t)result;return 0;
}
typedef struct {
    const VbaDialog *d;
    WCHAR *prompt, *title, *initial;
    VbaString result;
    int32_t status;
    const VbaLocale *conversion_locale;
} InputState;
static INT_PTR CALLBACK input_proc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp) {
    InputState *s=(InputState*)GetWindowLongPtrW(hwnd,DWLP_USER);
    if(message==WM_INITDIALOG) {
        s=(InputState*)lp;SetWindowLongPtrW(hwnd,DWLP_USER,(LONG_PTR)s);
        SetWindowTextW(hwnd,s->title);
        CreateWindowExW(0,L"STATIC",s->prompt,WS_CHILD|WS_VISIBLE,12,12,290,65,hwnd,NULL,NULL,NULL);
        HWND edit=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",s->initial,WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
                                 12,85,290,25,hwnd,(HMENU)(INT_PTR)100,NULL,NULL);
        SendMessageW(edit,EM_SETLIMITTEXT,255,0);
        CreateWindowExW(0,L"BUTTON",L"OK",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_DEFPUSHBUTTON,320,12,75,25,hwnd,(HMENU)(INT_PTR)IDOK,NULL,NULL);
        CreateWindowExW(0,L"BUTTON",L"Cancel",WS_CHILD|WS_VISIBLE|WS_TABSTOP,320,45,75,25,hwnd,(HMENU)(INT_PTR)IDCANCEL,NULL,NULL);
        RECT r;GetWindowRect(hwnd,&r);
        int x=s->d->has_x?s->d->x/15:(GetSystemMetrics(SM_CXSCREEN)-(r.right-r.left))/2;
        int y=s->d->has_y?s->d->y/15:(GetSystemMetrics(SM_CYSCREEN)-(r.bottom-r.top))/3;
        SetWindowPos(hwnd,NULL,x,y,0,0,SWP_NOSIZE|SWP_NOZORDER);
        SendMessageW(edit,EM_SETSEL,0,-1);SetFocus(edit);return FALSE;
    }
    if(s && message==WM_COMMAND && (LOWORD(wp)==IDOK || LOWORD(wp)==IDCANCEL)) {
        if(LOWORD(wp)==IDOK) {
            WCHAR text[256];int n=GetDlgItemTextW(hwnd,100,text,256);
            VbaVariant value={.vt=V_BSTR,.value.pointer=vbvrt_bstr_alloc((const uint16_t*)text,(uint32_t)n)};
            s->status=value.value.pointer?vbv_variant_to(&s->result,&value,V_BSTR,s->conversion_locale):14;vbv_variant_clear(&value);
        }
        EndDialog(hwnd,LOWORD(wp));return TRUE;
    }
    if(message==WM_CLOSE){EndDialog(hwnd,IDCANCEL);return TRUE;}
    return FALSE;
}
static int32_t inputbox(VbaString *out,const VbaDialog *d, const VbaLocale *conversion_locale) {
    if(d->has_help)return 453;
    InputState s = {
        .d = d, .prompt = dialog_text(&d->prompt), .title = dialog_text(&d->title),
        .initial = dialog_text(&d->initial), .conversion_locale = conversion_locale
    };
    if(!s.prompt || !s.title || !s.initial)s.status=7;
    if(!s.status) {
        /* Empty menu/class/title follow the aligned standard dialog header. */
        struct {DLGTEMPLATE header;WORD menu,window_class,title;} template={0};
        template.header.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME;
        template.header.cx=275;template.header.cy=85;
        INT_PTR result=DialogBoxIndirectParamW(GetModuleHandleW(NULL),&template.header,NULL,input_proc,(LPARAM)&s);
        if(result==-1)s.status=429;
    }
    free(s.prompt);free(s.title);free(s.initial);
    if(!s.status)*out=s.result;else vbvrt_string_drop(s.result);return s.status;
}
static void window_paint_events(void *window, void (*paint)(void *context, void *dc), void *context) {
    WinControl *control = window;
    control->paint = paint;
    control->paint_context = context;
}

static void window_shapes(void *window, void (*draw)(void *context, void *canvas), void *context, int passive) {
    (void)passive;
    WinControl *control = window;
    control->shapes = draw;
    control->shapes_context = context;
}

static void window_invalidate(void *window) {
    InvalidateRect(((WinControl *)window)->hwnd, NULL, TRUE);
}

static COLORREF shape_color(int32_t value) {
    COLORREF color;
    return FAILED(OleTranslateColor((OLE_COLOR)value, NULL, &color)) ? 0 : color;
}

static HBRUSH shape_brush(const VbaUiShape *shape) {
    static const int hatches[] = {HS_HORIZONTAL, HS_VERTICAL, HS_FDIAGONAL, HS_BDIAGONAL, HS_CROSS, HS_DIAGCROSS};
    if (shape->fill_style == 0) return CreateSolidBrush(shape_color(shape->fill_color));
    if (shape->fill_style > 1) {
        return CreateHatchBrush(hatches[shape->fill_style - 2], shape_color(shape->fill_color));
    }
    return shape->opaque ? CreateSolidBrush(shape_color(shape->back_color)) : NULL;
}

static void draw_shape(void *canvas, const VbaUiShape *shape) {
    static const int pens[] = {PS_NULL, PS_SOLID, PS_DASH, PS_DOT, PS_DASHDOT, PS_DASHDOTDOT, PS_INSIDEFRAME};
    HDC dc = canvas;
    int saved = SaveDC(dc);
    if (!saved) return;
    HPEN pen = CreatePen(pens[shape->border_style], shape->border_width, shape_color(shape->border_color));
    HBRUSH brush = shape->line ? NULL : shape_brush(shape);
    SetROP2(dc, shape->draw_mode);
    SetBkMode(dc, shape->opaque && shape->fill_style ? OPAQUE : TRANSPARENT);
    SetBkColor(dc, shape_color(shape->back_color));
    if (pen) SelectObject(dc, pen);
    SelectObject(dc, brush ? brush : GetStockObject(NULL_BRUSH));
    if (shape->line) {
        MoveToEx(dc, shape->left, shape->top, NULL);
        LineTo(dc, shape->right, shape->bottom);
    } else if (shape->shape == 2 || shape->shape == 3) {
        Ellipse(dc, shape->left, shape->top, shape->right, shape->bottom);
    } else if (shape->corner) {
        RoundRect(dc, shape->left, shape->top, shape->right, shape->bottom, shape->corner, shape->corner);
    } else {
        Rectangle(dc, shape->left, shape->top, shape->right, shape->bottom);
    }
    RestoreDC(dc, saved);
    if (pen) DeleteObject(pen);
    if (brush) DeleteObject(brush);
}

static void window_mouse_events(void *window, VbaUiMouse mouse, void *context) {
    WinControl *control = window;
    control->mouse = mouse;
    control->mouse_context = context;
}

static void window_form_focus(void *window, void (*handler)(void *context, int entering)) {
    WinControl *form = window;
    form->form_focus = handler;
}

static void window_key_events(
    void *window,
    int (*handler)(void *context, enum VbaUiKeyAction action, int16_t *key, int16_t shift, int child),
    void *context
) {
    WinControl *control = window;
    control->key_events = handler;
    control->key_context = context;
}

static void window_tab_events(void *window, int (*tab)(void *context, int direction)) {
    WinControl *control = window;
    control->tab = tab;
}

static void window_mnemonic_events(void *window, int (*mnemonic)(void *context, void *message, int32_t shift)) {
    WinControl *control = window;
    control->mnemonic = mnemonic;
}

static WinControl *focus_site(HWND window) {
    while (window) {
        WinControl *site = GetPropW(window, focus_site_property);
        if (site) return site;
        window = GetAncestor(window, GA_PARENT);
    }
    return NULL;
}

static LRESULT CALLBACK focus_transition_hook(int code, WPARAM wparam, LPARAM lparam) {
    if (code == HC_ACTION) {
        const CWPRETSTRUCT *message = (const CWPRETSTRUCT *)lparam;
        if (message->message == WM_SETFOCUS || message->message == WM_KILLFOCUS) {
            WinControl *site = focus_site(message->hwnd);
            if (site && site != focus_site((HWND)message->wParam)) {
                site->focus_transition(site->focus_transition_context, message->message == WM_SETFOCUS);
            }
        }
    }
    return CallNextHookEx(NULL, code, wparam, lparam);
}

static void window_focus_transitions(void *window, void (*handler)(void *context, int entering), void *context) {
    WinControl *control = window;
    if (!control->focus_transition) {
        if (!SetPropW(control->hwnd, focus_site_property, control)) return;
        if (!focus_hook) {
            focus_hook = SetWindowsHookExW(WH_CALLWNDPROCRET, focus_transition_hook, NULL, GetCurrentThreadId());
        }
        if (!focus_hook) {
            RemovePropW(control->hwnd, focus_site_property);
            return;
        }
        focus_sites++;
    }
    control->focus_transition = handler;
    control->focus_transition_context = context;
}

static void window_focus_next(void *window) {
    WinControl *control = window;
    HWND parent = GetParent(control->hwnd);
    HWND next = parent ? GetNextDlgTabItem(parent, control->hwnd, FALSE) : NULL;
    if (next && next != control->hwnd) SetFocus(next);
}

static void window_clip_children(void *window, int clip) {
    WinControl *control = window;
    control->unclipped = !clip;
    LONG_PTR style = GetWindowLongPtrW(control->hwnd, GWL_STYLE) & ~WS_CLIPCHILDREN;
    SetWindowLongPtrW(control->hwnd, GWL_STYLE, style | (clip ? WS_CLIPCHILDREN : 0));
}

static void window_palette(void *window, int mode, const VbaUiPicture *picture, VbaObject *foreign) {
    WinControl *control = window;
    control->has_palette_mode = 1;
    control->palette_mode = mode;
    control->palette_picture = picture;
    control->palette_foreign = foreign;
    InvalidateRect(control->hwnd, NULL, TRUE);
}

static HRGN pixel_mask_region(const uint32_t *pixels, int width, int height, COLORREF key) {
    uint32_t rgb = (uint32_t)GetRValue(key) << 16 | (uint32_t)GetGValue(key) << 8 | GetBValue(key);
    size_t limit = (UINT32_MAX - sizeof(RGNDATAHEADER)) / sizeof(RECT);
    size_t capacity = 64, count = 0;
    RGNDATA *data = malloc(sizeof(RGNDATAHEADER) + capacity * sizeof(RECT));
    if (!data) return NULL;

    RECT bounds = {width, height, 0, 0};
    for (int y = 0; y < height; y++) {
        const uint32_t *row = pixels + (size_t)y * (size_t)width;
        for (int x = 0; x < width;) {
            if ((row[x] & UINT32_C(0xffffff)) == rgb) {
                x++;
                continue;
            }
            int left = x;
            do {
                x++;
            } while (x < width && (row[x] & UINT32_C(0xffffff)) != rgb);
            if (count == capacity) {
                if (capacity >= limit) {
                    free(data);
                    return NULL;
                }
                capacity = min(capacity * 2, limit);
                RGNDATA *grown = realloc(data, sizeof(RGNDATAHEADER) + capacity * sizeof(RECT));
                if (!grown) {
                    free(data);
                    return NULL;
                }
                data = grown;
            }
            ((RECT *)data->Buffer)[count++] = (RECT){left, y, x, y + 1};
            if (left < bounds.left) bounds.left = left;
            if (x > bounds.right) bounds.right = x;
            if (y < bounds.top) bounds.top = y;
            bounds.bottom = y + 1;
        }
    }

    DWORD size = (DWORD)(count * sizeof(RECT));
    data->rdh = (RGNDATAHEADER){
        .dwSize = sizeof(data->rdh), .iType = RDH_RECTANGLES, .nCount = (DWORD)count,
        .nRgnSize = size, .rcBound = bounds,
    };
    HRGN region = count ? ExtCreateRegion(NULL, sizeof(data->rdh) + size, data) : CreateRectRgn(0, 0, 0, 0);
    free(data);
    return region;
}

static int32_t picture_mask_region(
    HRGN *out, COLORREF key, const VbaUiPicture *picture, VbaObject *value
) {
    int32_t width = 0, height = 0;
    if (picture && picture->bitmap_width) {
        width = picture->bitmap_width;
        height = picture->bitmap_height;
    } else if (value) {
        int32_t status = foreign_picture_size(value, &width, &height);
        if (status) return status;
    }
    if (width <= 0 || height <= 0) {
        *out = NULL;
        return 0;
    }

    BITMAPINFO info = {.bmiHeader = {
        .biSize = sizeof(BITMAPINFOHEADER), .biWidth = width, .biHeight = -height,
        .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB,
    }};
    void *pixels = NULL;
    HBITMAP bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
    if (!bitmap) return 7;
    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) {
        DeleteObject(bitmap);
        return 7;
    }
    HGDIOBJ previous = SelectObject(dc, bitmap);
    int32_t error = previous ? 0 : 5;
    if (!error && value) {
        IPicture *foreign = NULL;
        HRESULT hr = vbv_marshal_call_query((void **)&foreign, value, (const uint8_t *)&IID_IPicture);
        if (SUCCEEDED(hr)) {
            error = draw_foreign_picture(foreign, dc, width, height);
            IPicture_Release(foreign);
        } else {
            error = hr == E_OUTOFMEMORY ? 7 : 481;
        }
    } else if (!error) {
        error = draw_bitmap(dc, picture);
    }
    HRGN region = NULL;
    if (!error) {
        GdiFlush();
        region = pixel_mask_region(pixels, width, height, key);
        if (!region) error = 7;
    }
    DeleteDC(dc);
    DeleteObject(bitmap);
    if (error) return error;
    *out = region;
    return 0;
}

static int32_t window_hit_mask(
    void *window, int clip, int32_t color, const VbaUiPicture *picture, VbaObject *foreign
) {
    COLORREF key;
    if (FAILED(OleTranslateColor((OLE_COLOR)color, NULL, &key))) return 380;
    HRGN region;
    int32_t error = picture_mask_region(&region, key, picture, foreign);
    if (error) return error;
    WinControl *control = window;
    if (control->hit_mask) DeleteObject(control->hit_mask);
    control->hit_mask = region;
    control->clip_behavior = clip;
    InvalidateRect(control->hwnd, NULL, TRUE);
    return 0;
}

static void window_hit_test(
    void *window, int (*handler)(void *context, int32_t x, int32_t y, int child, int painted),
    void *context, int windowless
) {
    WinControl *control = window;
    control->hit_test = handler;
    control->hit_test_context = context;
    control->windowless = windowless;
}

static int32_t window_fore_color(void *window, int32_t value) {
    COLORREF color;
    if (FAILED(OleTranslateColor((OLE_COLOR)value, NULL, &color))) return 380;
    if (window) {
        WinControl *control = window;
        control->foreground = color;
        control->foreground_set = 1;
        if (control->dc) SetTextColor(control->dc, color);
        if (control->memory) SetTextColor(control->memory, color);
    }
    return 0;
}

static void window_tab_stop(void *window, int enabled) {
    HWND hwnd = ((WinControl *)window)->hwnd;
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    LONG_PTR updated = enabled ? style | WS_TABSTOP : style & ~WS_TABSTOP;
    if (updated != style) SetWindowLongPtrW(hwnd, GWL_STYLE, updated);
}

static int32_t window_set_focus(void *window) {
    HWND hwnd = ((WinControl *)window)->hwnd;
    if (!IsWindowVisible(hwnd) || !IsWindowEnabled(hwnd)) return 5;
    SetFocus(hwnd);
    HWND focused = GetFocus();
    return focused == hwnd || IsChild(hwnd, focused) ? 0 : 5;
}

static int16_t window_state(void *window) {
    HWND hwnd = ((WinControl *)window)->hwnd;
    return IsIconic(hwnd) ? 1 : IsZoomed(hwnd) ? 2 : 0;
}

static void window_set_state(void *window, int16_t state) {
    static const int commands[] = {SW_RESTORE, SW_SHOWMINIMIZED, SW_SHOWMAXIMIZED};
    show_window(window, commands[state]);
}

static int32_t picturebox_back_color(void *window, int32_t value) {
    WinControl *control = window;
    COLORREF color;
    if (FAILED(OleTranslateColor((OLE_COLOR)value, NULL, &color))) return 380;
    if (!control) return 0;
    HBRUSH brush = CreateSolidBrush(color);
    if (!brush) return 7;
    HBRUSH previous = control->background;
    control->background = brush;
    if (control->bitmap) {
        int32_t error = picturebox_clear(control, control->memory);
        if (error) {
            control->background = previous;
            DeleteObject(brush);
            return error;
        }
    }
    if (previous) DeleteObject(previous);
    /* The controls on it can show its background. */
    int covered = control->shapes || GetWindow(control->hwnd, GW_CHILD);
    if (!control->picturebox || control->transparent || covered) {
        InvalidateRect(control->hwnd, NULL, TRUE);
        if (!control->picturebox && !control->buffered && IsWindowVisible(control->hwnd)) {
            return picturebox_clear(control, NULL);
        }
        return 0;
    }
    /* VB6 clears a picture box at once and does not raise Paint. */
    return control->buffered || !IsWindowVisible(control->hwnd) ? 0 : picturebox_clear(control, NULL);
    return 0;
}

static void window_transparent(void *window, int transparent) {
    WinControl *control = window;
    if (control->transparent == transparent) return;
    control->transparent = transparent;
    InvalidateRect(control->hwnd, NULL, TRUE);
}

static void window_shortcuts(void *window, VbaUiShortcut key, void *context) {
    WinControl *control = window;
    control->shortcut = key;
    control->shortcut_context = context;
    SetPropW(control->hwnd, form_shortcut_property, control);
}

static int window_contains_focus(void *window) {
    HWND hwnd = ((WinControl *)window)->hwnd;
    HWND focused = GetFocus();
    return hwnd == focused || IsChild(hwnd, focused);
}

typedef struct WinTimer {
    struct WinTimer *next;
    UINT_PTR id;
    DWORD started;
    int waiting_for_first_tick;
    VbaUiNotify tick;
    void *context;
} WinTimer;

static _Thread_local WinTimer *timers;

static void CALLBACK timer_tick(HWND window, UINT message, UINT_PTR id, DWORD time) {
    (void)window;
    (void)message;
    for (WinTimer *timer = timers; timer; timer = timer->next) {
        if (timer->id == id) {
            /* KillTimer leaves queued messages behind, even if the ID is reused. */
            if (timer->waiting_for_first_tick && (int32_t)(time - timer->started) < 0) return;
            timer->waiting_for_first_tick = 0;
            timer->tick(timer->context);
            return;
        }
    }
}

static int32_t timer_start(void **out, uint32_t interval, VbaUiNotify tick, void *context) {
    WinTimer *timer = malloc(sizeof(*timer));
    if (!timer) return 7;
    DWORD started = GetTickCount();
    UINT_PTR id = SetTimer(NULL, 0, interval, timer_tick);
    if (!id) {
        free(timer);
        return 7;
    }
    *timer = (WinTimer){
        .next = timers, .id = id, .started = started, .waiting_for_first_tick = 1,
        .tick = tick, .context = context
    };
    timers = timer;
    *out = timer;
    return 0;
}

static void timer_stop(void *handle) {
    WinTimer *timer = handle;
    WinTimer **link = &timers;
    while (*link != timer) link = &(*link)->next;
    *link = timer->next;
    KillTimer(NULL, timer->id);
    free(timer);
}

const VbaUiHost *ui_default_host(void) {
    static const VbaUiHost host = {
        .name = "win32",
        .window_new = window_new,
        .window_destroy = window_destroy,
        .window_title = window_title,
        .window_visible = window_visible,
        .button_new = button_new,
        .button_destroy = ui_win32_destroy,
        .button_update = button_update,
        .native_handle = native_handle,
        .pump = pump,
        .wait = wait_event,
        .window_bounds = window_bounds,
        .label_new = label_new,
        .label_update = button_update,
        .msgbox = msgbox,
        .inputbox = inputbox,
        .window_events = window_events,
        .window_geometry = window_geometry,
        .window_outer = window_outer,
        .window_style = window_style,
        .window_form_focus = window_form_focus,
        .window_dc = window_dc,
        .window_release_dc = window_release_dc,
        .window_refresh = window_refresh,
        .window_icon = window_icon,
        .window_picture = window_picture,
        .menu_new = menu_new,
        .menu_destroy = menu_destroy,
        .menu_update = menu_update,
        .instance = instance,
        .window_autoredraw = window_autoredraw,
        .image_new = image_new,
        .image_update = image_update,
        .label_render = label_render,
        .control_input = control_input,
        .window_post = window_post,
        .standard = &ui_win32_standard,
        .pointer = set_pointer,
        .window_min_button = window_min_button,
        .dpi = screen_dpi,
        .picturebox_new = picturebox_new,
        .picturebox_update = picturebox_update,
        .picturebox_image = picturebox_image,
        .picturebox_store_image = picturebox_store_image,
        .bitmap_release = bitmap_release,
        .control_reparent = control_reparent,
        .window_resize_events = window_resize_events,
        .window_tooltip = window_tooltip,
        .window_help_context = window_help_context,
        .window_zorder = window_zorder,
        .right_to_left_enabled = right_to_left_enabled,
        .mdi_frame_new = mdi_frame_new,
        .window_ole_target = window_ole_target,
        .window_ole_drag = window_ole_drag,
        .window_drag_gesture = window_drag_gesture,
        .window_classic_site = window_classic_site,
        .window_classic_icon = window_classic_icon,
        .window_classic_drag = window_classic_drag,
        .window_paint_events = window_paint_events,
        .window_shapes = window_shapes,
        .window_invalidate = window_invalidate,
        .draw_shape = draw_shape,
        .window_tab_stop = window_tab_stop,
        .window_set_focus = window_set_focus,
        .window_state = window_state,
        .window_set_state = window_set_state,
        .picturebox_back_color = picturebox_back_color,
        .timer_start = timer_start,
        .timer_stop = timer_stop,
        .window_borrow = window_borrow,
        .picturebox_clear = picturebox_clear,
        .picturebox_repaint = picturebox_repaint,
        .picture_empty = picture_empty,
        .frame_new = frame_new,
        .foreign_picture_size = foreign_picture_size,
        .picture_handle = picture_handle,
        .picture_release_handle = picture_release_handle,
        .button_style = button_style,
        .button_font = button_font,
        .button_tooltip = button_tooltip,
        .window_fore_color = window_fore_color,
        .window_transparent = window_transparent,
        .cursor_handle = cursor_handle,
        .window_drawing_font = window_drawing_font,
        .window_text = window_text,
        .font_family = font_family,
        .font_watch = font_watch,
        .font_read = font_read,
        .font_unwatch = font_unwatch,
        .window_shortcuts = window_shortcuts,
        .window_contains_focus = window_contains_focus,
        .button_appearance = button_appearance,
        .window_mouse_events = window_mouse_events,
        .window_key_events = window_key_events,
        .window_focus_transitions = window_focus_transitions,
        .window_focus_next = window_focus_next,
        .window_clip_children = window_clip_children,
        .window_hit_test = window_hit_test,
        .window_hit_mask = window_hit_mask,
        .window_palette = window_palette,
        .window_draw = window_draw,
        .window_paint_picture = window_paint_picture,
        .picture_decode = picture_decode,
        .window_point = window_point,
        .picture_dispatch = picture_dispatch,
        .window_owner = window_owner,
        .window_modal_begin = window_modal_begin,
        .window_modal_end = window_modal_end,
        .window_tab_events = window_tab_events,
        .window_mnemonic_events = window_mnemonic_events,
        .screen_pixels = screen_pixels,
        .window_enable = window_enable,
        .window_is_enabled = window_is_enabled,
        .menu_place = menu_place,
        .frame_update = frame_update,
        .control_colors = control_colors,
        .frame_destroy = ui_win32_destroy,
    };
    return &host;
}
#endif
