#include "ui_win32.h"
#include "../layer_03/ocx.h"
#ifdef _WIN32
#include <stdlib.h>
#include <string.h>

/* The host destroys and frees a WinControl, which is therefore the first member. */
typedef struct {
    WinControl base;
    VbaUiStandard look;
    int quiet; /* The program is changing the control. */
    HWND edit; /* The window that has the text, if any. */
    WNDPROC edit_proc;
    int32_t minimum, maximum, small_change, large_change, value;
    int transparent;
    int scrolling;
    int32_t scroll_start;
    int32_t current; /* The last item of the path in a list of directories. */
    HWND list;       /* The list of a combo box. */
    WNDPROC list_proc;
} WinStandard;

enum { CHECK_WIDTH = 18, DROPPED_LINES = 8 };

static const WCHAR combo_edit_property[] = L"VambasComboBox";
static const WCHAR combo_list_property[] = L"VambasComboList";

static LRESULT command(WinStandard *control, UINT message, WPARAM wparam, LPARAM lparam) {
    control->quiet++;
    LRESULT result = SendMessageW(control->base.hwnd, message, wparam, lparam);
    control->quiet--;
    return result;
}

static int is_combo(const WinStandard *control) {
    return control->look.kind == VBA_UI_COMBO;
}

static int is_check_list(const WinStandard *control) {
    return control->look.kind == VBA_UI_LIST && control->look.style == 1;
}

static void report(WinStandard *control, enum VbaUiChange change, int32_t item) {
    const VbaUiInput *input = control->base.input;
    if (input && !control->quiet) input->change(control->base.input_context, change, item);
}

static int alive(HWND window, const WinStandard *control) {
    return IsWindow(window) && (const void *)GetWindowLongPtrW(window, GWLP_USERDATA) == control;
}

static void notification(WinStandard *control, UINT code) {
    switch (control->look.kind) {
    case VBA_UI_TEXT:
        if (code == EN_CHANGE) report(control, VBA_UI_CHANGED, 0);
        break;
    case VBA_UI_CHECK:
        if (code == BN_CLICKED) report(control, VBA_UI_CLICKED, 0);
        break;
    case VBA_UI_OPTION:
        if (code == BN_CLICKED) report(control, VBA_UI_CLICKED, 0);
        if (code == BN_DOUBLECLICKED) report(control, VBA_UI_DOUBLE_CLICKED, 0);
        break;
    case VBA_UI_COMBO:
        if (code == CBN_SELCHANGE) report(control, VBA_UI_CLICKED, 0);
        if (code == CBN_DBLCLK) report(control, VBA_UI_DOUBLE_CLICKED, 0);
        if (code == CBN_EDITCHANGE) report(control, VBA_UI_CHANGED, 0);
        if (code == CBN_DROPDOWN) report(control, VBA_UI_DROPPED_DOWN, 0);
        break;
    case VBA_UI_LIST:
        if (code == LBN_SELCHANGE) report(control, VBA_UI_CLICKED, 0);
        if (code == LBN_DBLCLK) report(control, VBA_UI_DOUBLE_CLICKED, 0);
        break;
    case VBA_UI_SCROLL_BAR: case VBA_UI_DATA: case VBA_UI_BOX:
        break;
    }
}

static void show_position(WinStandard *control) {
    int reversed = control->minimum > control->maximum;
    SCROLLINFO info = {
        .cbSize = sizeof(info), .fMask = SIF_RANGE | SIF_POS,
        .nMin = min(control->minimum, control->maximum), .nMax = max(control->minimum, control->maximum),
        .nPos = reversed ? control->minimum + control->maximum - control->value : control->value,
    };
    SetScrollInfo(control->base.hwnd, SB_CTL, &info, TRUE);
}

/* Dragging raises Scroll, and Change once at its end. */
static void scroll(WinStandard *control, WPARAM request) {
    int direction = control->minimum > control->maximum ? -1 : 1;
    int32_t position = control->value;
    UINT action = LOWORD(request);
    switch (action) {
    case SB_LINELEFT: position -= direction * control->small_change; break;
    case SB_LINERIGHT: position += direction * control->small_change; break;
    case SB_PAGELEFT: position -= direction * control->large_change; break;
    case SB_PAGERIGHT: position += direction * control->large_change; break;
    case SB_LEFT: position = control->minimum; break;
    case SB_RIGHT: position = control->maximum; break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: {
        SCROLLINFO info = {.cbSize = sizeof(info), .fMask = SIF_TRACKPOS};
        if (!GetScrollInfo(control->base.hwnd, SB_CTL, &info)) return;
        /* The message has only 16 bits of the position. */
        position = info.nTrackPos;
        if (LOWORD(position) != HIWORD(request)) position = (int16_t)HIWORD(request);
        if (direction < 0) position = control->minimum + control->maximum - position;
        break;
    }
    case SB_ENDSCROLL:
        if (!control->scrolling) return;
        break;
    default:
        return;
    }
    position = max(min(control->minimum, control->maximum), min(position, max(control->minimum, control->maximum)));
    int32_t previous = control->value;
    if (action == SB_THUMBTRACK && !control->scrolling) {
        control->scroll_start = control->value;
        control->scrolling = 1;
    }
    if (control->value != position) {
        control->value = position;
        show_position(control);
    }
    if (action == SB_THUMBTRACK) {
        if (previous != position) report(control, VBA_UI_SCROLLED, position);
        return;
    }
    if (control->scrolling) previous = control->scroll_start;
    control->scrolling = 0;
    if (previous != position) report(control, VBA_UI_CHANGED, position);
}

static void draw_check(HDC dc, const RECT *area, const DRAWITEMSTRUCT *item) {
    RECT check = *area;
    UINT state = DFCS_BUTTONCHECK;
    if (item->itemData) state |= DFCS_CHECKED;
    if (item->itemState & ODS_DISABLED) state |= DFCS_INACTIVE;
    DrawFrameControl(dc, &check, DFC_BUTTON, state);
}

/* A folder, whose front is lowered if it is open. */
static void draw_folder(HDC dc, const RECT *area, int open) {
    int left = area->left, right = area->right - 1, top = area->top + 1, bottom = area->bottom - 2;
    int middle = left + (right - left) / 2;
    const POINT back[] = {
        {left, bottom}, {left, top}, {middle - 1, top},
        {middle + 1, top + 2}, {right - 1, top + 2}, {right - 1, bottom},
    };
    const POINT front[] = {{left, bottom}, {left + 3, top + 5}, {right + 1, top + 5}, {right - 1, bottom}};
    HBRUSH paper = CreateSolidBrush(RGB(255, 224, 128));
    if (!paper) return;
    HGDIOBJ brush = SelectObject(dc, paper);
    HGDIOBJ pen = SelectObject(dc, GetStockObject(BLACK_PEN));
    Polygon(dc, back, sizeof(back) / sizeof(*back));
    if (open) Polygon(dc, front, sizeof(front) / sizeof(*front));
    SelectObject(dc, pen);
    SelectObject(dc, brush);
    DeleteObject(paper);
}

static void draw_item(WinStandard *control, const DRAWITEMSTRUCT *item) {
    HDC dc = item->hDC;
    HWND window = control->base.hwnd;
    int selected = (item->itemState & ODS_SELECTED) != 0;
    int colored = control->base.colored;
    RECT text = item->rcItem;
    HBRUSH back = colored ? control->base.background : GetSysColorBrush(COLOR_WINDOW);
    FillRect(dc, &text, selected ? GetSysColorBrush(COLOR_HIGHLIGHT) : back);
    if (item->itemID == (UINT)-1) return;
    int size = min(14, (int)(text.bottom - text.top));
    int top = text.top + (text.bottom - text.top - size) / 2;
    if (control->look.directories) text.left += 8 * min((int)item->itemID, control->current + 1);
    RECT symbol = {text.left + 2, top, text.left + 2 + size, top + size};
    if (control->look.directories) draw_folder(dc, &symbol, (int)item->itemID <= control->current);
    else draw_check(dc, &symbol, item);
    text.left += CHECK_WIDTH;
    LRESULT length = SendMessageW(window, LB_GETTEXTLEN, item->itemID, 0);
    WCHAR *label = NULL;
    if (length >= 0 && (size_t)length < SIZE_MAX / sizeof(*label) - 1) {
        label = malloc(((size_t)length + 1) * sizeof(*label));
    }
    if (label) {
        length = SendMessageW(window, LB_GETTEXT, item->itemID, (LPARAM)label);
        COLORREF fore = colored ? control->base.foreground : GetSysColor(COLOR_WINDOWTEXT);
        COLORREF previous = SetTextColor(dc, selected ? GetSysColor(COLOR_HIGHLIGHTTEXT) : fore);
        int mode = SetBkMode(dc, TRANSPARENT);
        if (length > 0) DrawTextW(dc, label, (int)length, &text, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        SetBkMode(dc, mode);
        SetTextColor(dc, previous);
        free(label);
    }
    if (item->itemState & ODS_FOCUS) DrawFocusRect(dc, &item->rcItem);
}

/* An arrow that points to the left or right, with a bar at its tip for the first or
   last record. */
static void draw_record_button(HDC dc, RECT area, const VbaUiStandard *look, int right, int bar, int enabled) {
    UINT state = DFCS_BUTTONPUSH;
    if (!look->appearance) state |= DFCS_FLAT;
    DrawFrameControl(dc, &area, DFC_BUTTON, state);
    int size = max(2, min(area.right - area.left, area.bottom - area.top) / 4);
    int middle = (area.top + area.bottom) / 2, x = (area.left + area.right) / 2;
    int tip = right ? x + size / 2 : x - size / 2;
    int base = right ? tip - size : tip + size;
    int color = enabled ? COLOR_BTNTEXT : COLOR_GRAYTEXT;
    const POINT arrow[] = {{tip, middle}, {base, middle - size}, {base, middle + size}};
    HGDIOBJ pen = SelectObject(dc, GetStockObject(DC_PEN));
    HGDIOBJ brush = SelectObject(dc, GetSysColorBrush(color));
    SetDCPenColor(dc, GetSysColor(color));
    Polygon(dc, arrow, sizeof(arrow) / sizeof(*arrow));
    if (bar) {
        int end = right ? tip + 2 : tip - 2;
        Rectangle(dc, end, middle - size, end + 1, middle + size + 1);
    }
    SelectObject(dc, brush);
    SelectObject(dc, pen);
}

static void draw_data(WinStandard *control, const DRAWITEMSTRUCT *item) {
    HDC dc = item->hDC;
    HWND window = control->base.hwnd;
    RECT text = item->rcItem;
    int enabled = IsWindowEnabled(window);
    int width = min(text.bottom - text.top, (text.right - text.left) / 4);
    for (int i = 0; i < 4; i++) {
        int left = i < 2 ? text.left + i * width : text.right - (4 - i) * width;
        RECT button = {left, text.top, left + width, text.bottom};
        draw_record_button(dc, button, &control->look, i >= 2, i == 0 || i == 3, enabled);
    }
    text.left += 2 * width + 3;
    text.right -= 2 * width + 3;
    int length = GetWindowTextLengthW(window);
    WCHAR *caption = malloc(((size_t)length + 1) * sizeof(*caption));
    if (!caption) return;
    length = GetWindowTextW(window, caption, length + 1);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, enabled ? control->base.foreground : GetSysColor(COLOR_GRAYTEXT));
    HGDIOBJ font = SelectObject(dc, (HFONT)SendMessageW(window, WM_GETFONT, 0, 0));
    DrawTextW(dc, caption, length, &text, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SelectObject(dc, font);
    free(caption);
}

/* The container paints what shows through a transparent control. */
static void draw_behind(HWND window, HDC dc) {
    HWND parent = GetParent(window);
    POINT origin = {0}, previous;
    MapWindowPoints(window, parent, &origin, 1);
    OffsetViewportOrgEx(dc, -origin.x, -origin.y, &previous);
    SendMessageW(parent, WM_ERASEBKGND, (WPARAM)dc, 0);
    SetViewportOrgEx(dc, previous.x, previous.y, NULL);
}

static void draw_area(WinStandard *control, const DRAWITEMSTRUCT *item) {
    if (control->transparent) draw_behind(control->base.hwnd, item->hDC);
    else if (control->base.background) FillRect(item->hDC, &item->rcItem, control->base.background);
    if (control->look.kind == VBA_UI_DATA) draw_data(control, item);
}

static LRESULT standard_message(WinControl *base, UINT message, WPARAM wparam, LPARAM lparam, int *handled) {
    WinStandard *control = (WinStandard *)base;
    HWND window = base->hwnd;
    *handled = 1;
    if (message == VBA_OCX_PAGE_COMMAND) {
        notification(control, HIWORD(wparam));
        return 0;
    }
    if (message == VBA_UI_SCROLL && control->look.kind == VBA_UI_SCROLL_BAR) {
        scroll(control, wparam);
        return 0;
    }
    if (message == VBA_OCX_PAGE_COLOR && control->look.kind == VBA_UI_TEXT) {
        /* A locked text box is not gray. */
        SetBkColor((HDC)wparam, GetSysColor(COLOR_WINDOW));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    }
    if (message == VBA_UI_DRAW_ITEM && control->look.kind == VBA_UI_LIST) {
        draw_item(control, (const DRAWITEMSTRUCT *)lparam);
        return TRUE;
    }
    if (message == VBA_UI_DRAW_ITEM && (control->look.kind == VBA_UI_DATA || control->look.kind == VBA_UI_BOX)) {
        draw_area(control, (const DRAWITEMSTRUCT *)lparam);
        return TRUE;
    }
    if (is_check_list(control)) {
        if (message == WM_KEYDOWN && wparam == VK_SPACE) {
            if (ui_win32_key(base, message, &wparam)) return 0;
            int32_t item = (int32_t)SendMessageW(window, LB_GETCURSEL, 0, 0);
            /* ListIndex is 0 before the first selection. */
            if (item < 0) item = (int32_t)SendMessageW(window, LB_GETCARETINDEX, 0, 0);
            if (wparam == VK_SPACE) report(control, VBA_UI_ITEM_CHECKED, item);
            return 0;
        }
        if (message == WM_CHAR && wparam == VK_SPACE) {
            ui_win32_key(base, message, &wparam);
            return 0;
        }
        if (message == WM_LBUTTONDOWN) {
            /* A press on the box checks the item, and one on the text if the item was selected. */
            int box = (int16_t)LOWORD(lparam) >= 0 && (int16_t)LOWORD(lparam) < CHECK_WIDTH;
            LRESULT hit = SendMessageW(window, LB_ITEMFROMPOINT, 0, lparam);
            LRESULT previous = SendMessageW(window, LB_GETCURSEL, 0, 0);
            int pressed;
            LRESULT result = ui_win32_press(base, message, wparam, lparam, &pressed);
            if (!alive(window, control) || !pressed || HIWORD(hit)) return result;
            if (box || LOWORD(hit) == previous) report(control, VBA_UI_ITEM_CHECKED, LOWORD(hit));
            return result;
        }
    }
    if (control->look.kind == VBA_UI_LIST && (
        message == WM_VSCROLL || message == WM_HSCROLL || message == WM_KEYDOWN
    )) {
        if (message == WM_KEYDOWN && ui_win32_key(base, message, &wparam)) return 0;
        LRESULT top = SendMessageW(window, LB_GETTOPINDEX, 0, 0);
        LRESULT result = CallWindowProcW(base->original_proc, window, message, wparam, lparam);
        if (!alive(window, control)) return result;
        if (SendMessageW(window, LB_GETTOPINDEX, 0, 0) != top) report(control, VBA_UI_SCROLLED, 0);
        return result;
    }
    *handled = 0;
    return 0;
}

/* The list of a combo box scrolls by itself. */
static LRESULT CALLBACK combo_list_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    WinStandard *control = GetPropW(window, combo_list_property);
    WNDPROC original = control->list_proc;
    if (message == WM_NCDESTROY) {
        RemovePropW(window, combo_list_property);
        SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)original);
        control->list = NULL;
    }
    if (message != WM_VSCROLL) return CallWindowProcW(original, window, message, wparam, lparam);
    LRESULT top = SendMessageW(window, LB_GETTOPINDEX, 0, 0);
    LRESULT result = CallWindowProcW(original, window, message, wparam, lparam);
    if (!IsWindow(window) || GetPropW(window, combo_list_property) != (HANDLE)control) return result;
    if (SendMessageW(window, LB_GETTOPINDEX, 0, 0) != top) report(control, VBA_UI_SCROLLED, 0);
    return result;
}

/* The edit field of a combo box has the focus and the keys. */
static LRESULT CALLBACK combo_edit_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    WinStandard *control = GetPropW(window, combo_edit_property);
    WNDPROC original = control->edit_proc;
    if (message == WM_NCDESTROY) {
        RemovePropW(window, combo_edit_property);
        SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)original);
        control->edit = NULL;
    } else if (control->base.input) {
        if (ui_win32_key(&control->base, message, &wparam)) return 0;
        const VbaUiInput *input = control->base.input;
        int left = message == WM_LBUTTONDOWN;
        if (left && input->press && input->press(
            control->base.input_context, (short)LOWORD(lparam), (short)HIWORD(lparam)
        )) return 0;
        if (message == WM_SETFOCUS) {
            HWND combo = control->base.hwnd;
            SendMessageW(GetParent(combo), VBA_OCX_PAGE_FOCUS, 0, (LPARAM)combo);
            control->base.input->focus(control->base.input_context);
        }
    }
    return CallWindowProcW(original, window, message, wparam, lparam);
}

static int32_t attach_combo(WinStandard *control) {
    COMBOBOXINFO info = {.cbSize = sizeof(info)};
    if (!GetComboBoxInfo(control->base.hwnd, &info) || !info.hwndList) return 429;
    if (!SetPropW(info.hwndList, combo_list_property, control)) return 7;
    control->list = info.hwndList;
    control->list_proc = (WNDPROC)SetWindowLongPtrW(control->list, GWLP_WNDPROC, (LONG_PTR)combo_list_proc);
    if (control->look.style == 2) return 0;
    if (!info.hwndItem) return 429;
    if (!SetPropW(info.hwndItem, combo_edit_property, control)) return 7;
    control->edit = info.hwndItem;
    control->edit_proc = (WNDPROC)SetWindowLongPtrW(control->edit, GWLP_WNDPROC, (LONG_PTR)combo_edit_proc);
    return 0;
}

static DWORD native_style(const VbaUiStandard *look, DWORD *extended, const WCHAR **name) {
    static const DWORD text_alignment[] = {ES_LEFT, ES_RIGHT, ES_CENTER};
    DWORD style = 0;
    int sunken = 0;
    switch (look->kind) {
    case VBA_UI_TEXT:
        *name = L"EDIT";
        style = text_alignment[look->alignment] | ES_AUTOVSCROLL;
        if (look->multi_line) {
            style |= ES_MULTILINE | ES_WANTRETURN;
            if (look->scroll_bars & 1) style |= WS_HSCROLL | ES_AUTOHSCROLL;
            if (look->scroll_bars & 2) style |= WS_VSCROLL;
        } else {
            style |= ES_AUTOHSCROLL;
        }
        if (look->keeps_selection) style |= ES_NOHIDESEL;
        if (look->border && !look->appearance) style |= WS_BORDER;
        sunken = look->border && look->appearance;
        break;
    case VBA_UI_CHECK: case VBA_UI_OPTION:
        *name = L"BUTTON";
        style = BS_MULTILINE | (look->kind == VBA_UI_CHECK ? BS_3STATE : BS_RADIOBUTTON);
        if (look->alignment) style |= BS_LEFTTEXT;
        if (look->style) style |= BS_PUSHLIKE;
        if (!look->appearance) style |= BS_FLAT;
        break;
    case VBA_UI_COMBO:
        *name = L"COMBOBOX";
        style = WS_VSCROLL | CBS_NOINTEGRALHEIGHT;
        style |= look->style == 2 ? CBS_DROPDOWNLIST : look->style == 1 ? CBS_SIMPLE : CBS_DROPDOWN;
        if (look->style != 2) style |= CBS_AUTOHSCROLL;
        break;
    case VBA_UI_LIST:
        *name = L"LISTBOX";
        style = LBS_NOTIFY | LBS_NOINTEGRALHEIGHT;
        style |= look->columns ? LBS_MULTICOLUMN | WS_HSCROLL : WS_VSCROLL;
        if (look->style || look->directories) style |= LBS_OWNERDRAWFIXED | LBS_HASSTRINGS;
        if (look->multi_select == 1) style |= LBS_MULTIPLESEL;
        if (look->multi_select == 2) style |= LBS_EXTENDEDSEL;
        if (!look->appearance) style |= WS_BORDER;
        sunken = look->appearance;
        break;
    case VBA_UI_SCROLL_BAR:
        *name = L"SCROLLBAR";
        style = look->vertical ? SBS_VERT : SBS_HORZ;
        break;
    case VBA_UI_DATA: case VBA_UI_BOX:
        *name = L"STATIC";
        style = SS_OWNERDRAW | SS_NOTIFY;
        if (look->border && !look->appearance) style |= WS_BORDER;
        sunken = look->kind == VBA_UI_BOX && look->border && look->appearance;
        break;
    }
    *extended = sunken ? WS_EX_CLIENTEDGE : 0;
    return style;
}

static int32_t create(void **out, void *container, const VbaUiStandard *look) {
    WinStandard *control = malloc(sizeof(*control));
    if (!control) return 7;
    *control = (WinStandard){.look = *look, .maximum = 32767, .small_change = 1, .large_change = 1};
    const WCHAR *name = NULL;
    DWORD extended = 0;
    DWORD style = native_style(look, &extended, &name);
    HWND window = CreateWindowExW(
        extended, name, L"", WS_CHILD | WS_TABSTOP | style, 0, 0, 1, 1,
        ((WinControl *)container)->hwnd, NULL, GetModuleHandleW(NULL), NULL
    );
    if (!window) {
        free(control);
        return 429;
    }
    control->base.hwnd = window;
    control->base.standard = standard_message;
    SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)control);
    ui_win32_subclass(&control->base);
    SendMessageW(window, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), FALSE);
    int32_t error = 0;
    if (look->kind == VBA_UI_TEXT) control->edit = window;
    if (look->kind == VBA_UI_COMBO) error = attach_combo(control);
    if (error) {
        ui_win32_destroy(control);
        return error;
    }
    *out = control;
    return 0;
}

static int32_t text_height(void *handle);

static int32_t place(void *handle, VbaUiRect rect, int enabled, int visible) {
    WinStandard *control = handle;
    HWND window = control->base.hwnd;
    if (is_check_list(control)) SendMessageW(window, LB_SETITEMHEIGHT, 0, text_height(control) + 4);
    if (control->look.directories) SendMessageW(window, LB_SETITEMHEIGHT, 0, text_height(control) + 2);
    /* The height of a combo box includes its list. */
    if (is_combo(control) && control->look.style != 1) rect.height += DROPPED_LINES * text_height(control) + 2;
    SetWindowPos(window, NULL, rect.left, rect.top, rect.width, rect.height, SWP_NOZORDER | SWP_NOACTIVATE);
    if (control->look.kind == VBA_UI_LIST && control->look.columns) {
        RECT area;
        GetClientRect(window, &area);
        SendMessageW(window, LB_SETCOLUMNWIDTH, (WPARAM)max(1, area.right / control->look.columns), 0);
    }
    EnableWindow(window, enabled);
    ShowWindow(window, visible ? SW_SHOWNA : SW_HIDE);
    return 0;
}

static WCHAR *terminated(const VbaString *text) {
    uint32_t length = vbvrt_bstr_len(text->data);
    if ((size_t)length > SIZE_MAX / sizeof(WCHAR) - 1) return NULL;
    WCHAR *copy = malloc(((size_t)length + 1) * sizeof(*copy));
    if (!copy) return NULL;
    if (length) memcpy(copy, text->data, (size_t)length * sizeof(*copy));
    copy[length] = 0;
    return copy;
}

static int32_t set_text(void *handle, const VbaString *text) {
    WinStandard *control = handle;
    WCHAR *copy = terminated(text);
    if (!copy) return 7;
    int32_t error = command(control, WM_SETTEXT, 0, (LPARAM)copy) ? 0 : 7;
    if (control->look.kind == VBA_UI_DATA) InvalidateRect(control->base.hwnd, NULL, TRUE);
    free(copy);
    return error;
}

static int32_t get_text(void *handle, VbaString *out) {
    WinStandard *control = handle;
    HWND window = control->edit ? control->edit : control->base.hwnd;
    int length = GetWindowTextLengthW(window);
    WCHAR *text = malloc(((size_t)length + 1) * sizeof(*text));
    if (!text) return 7;
    length = GetWindowTextW(window, text, length + 1);
    out->data = vbvrt_bstr_alloc((const uint16_t *)text, (uint32_t)length);
    free(text);
    return out->data || !length ? 0 : 7;
}

static void set_selection(void *handle, int32_t start, int32_t length) {
    WinStandard *control = handle;
    if (control->edit) SendMessageW(control->edit, EM_SETSEL, (WPARAM)start, start + length);
}

static void get_selection(void *handle, int32_t *start, int32_t *length) {
    WinStandard *control = handle;
    DWORD first = 0, last = 0;
    if (control->edit) SendMessageW(control->edit, EM_GETSEL, (WPARAM)&first, (LPARAM)&last);
    *start = (int32_t)first;
    *length = (int32_t)(last - first);
}

static int32_t position(void *handle, int32_t x, int32_t y) {
    WinStandard *control = handle;
    HWND edit = control->edit;
    LPARAM point = MAKELPARAM(x, y);
    if (!edit) {
        LRESULT item = SendMessageW(control->base.hwnd, LB_ITEMFROMPOINT, 0, point);
        return HIWORD(item) ? -1 : LOWORD(item);
    }
    LRESULT found = SendMessageW(edit, EM_CHARFROMPOS, 0, point);
    if (found == -1) return -1;
    if (control->look.kind != VBA_UI_TEXT || !control->look.multi_line) return LOWORD(found);
    /* Of the position there are only 16 bits. */
    LRESULT line = SendMessageW(edit, EM_LINEINDEX, HIWORD(found), 0);
    return (int32_t)(line + (WORD)(LOWORD(found) - LOWORD(line)));
}

static int32_t replace_selection(void *handle, const VbaString *text) {
    WinStandard *control = handle;
    if (!control->edit) return 380;
    WCHAR *copy = terminated(text);
    if (!copy) return 7;
    control->quiet++;
    SendMessageW(control->edit, EM_REPLACESEL, FALSE, (LPARAM)copy);
    control->quiet--;
    free(copy);
    return 0;
}

/* Applies a changed look to the existing window. */
static void restyle(WinStandard *control) {
    HWND window = control->base.hwnd;
    const WCHAR *name;
    DWORD extended;
    DWORD style = native_style(&control->look, &extended, &name);
    DWORD kept = WS_CHILD | WS_TABSTOP | WS_VISIBLE | WS_DISABLED | ES_READONLY;
    kept &= (DWORD)GetWindowLongPtrW(window, GWL_STYLE);
    if (control->look.kind != VBA_UI_TEXT) kept &= ~(DWORD)ES_READONLY;
    SetWindowLongPtrW(window, GWL_STYLE, (LONG_PTR)(style | kept));
    SetWindowLongPtrW(window, GWL_EXSTYLE, (LONG_PTR)extended);
    SetWindowPos(window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    InvalidateRect(window, NULL, TRUE);
}

static int32_t set_option(void *handle, enum VbaUiStandardOption option, int32_t value) {
    WinStandard *control = handle;
    HWND window = control->base.hwnd;
    switch (option) {
    case VBA_UI_MAX_LENGTH:
        if (control->edit) SendMessageW(control->edit, EM_SETLIMITTEXT, (WPARAM)value, 0);
        return 0;
    case VBA_UI_PASSWORD:
        if (control->look.kind != VBA_UI_TEXT || control->look.multi_line) return 0;
        SendMessageW(window, EM_SETPASSWORDCHAR, (WPARAM)value, 0);
        InvalidateRect(window, NULL, TRUE);
        return 0;
    case VBA_UI_LOCKED:
        if (control->edit) SendMessageW(control->edit, EM_SETREADONLY, value != 0, 0);
        return 0;
    case VBA_UI_VALUE:
        if (control->look.kind == VBA_UI_SCROLL_BAR) {
            control->value = value;
            control->scrolling = 0;
            show_position(control);
        } else {
            command(control, BM_SETCHECK, (WPARAM)value, 0);
        }
        return 0;
    case VBA_UI_DROPPED:
        /* The program's own ShowDropDown raises DropDown too. */
        SendMessageW(window, CB_SHOWDROPDOWN, value != 0, 0);
        return 0;
    case VBA_UI_TOP:
        if (!is_combo(control)) SendMessageW(window, LB_SETTOPINDEX, (WPARAM)value, 0);
        else if (control->list) SendMessageW(control->list, LB_SETTOPINDEX, (WPARAM)value, 0);
        else if (SendMessageW(window, CB_SETTOPINDEX, (WPARAM)value, 0)) return 380;
        return 0;
    case VBA_UI_ALIGNMENT:
        control->look.alignment = (int16_t)value;
        restyle(control);
        return 0;
    case VBA_UI_BORDER:
        control->look.border = (int16_t)value;
        restyle(control);
        return 0;
    case VBA_UI_APPEARANCE:
        control->look.appearance = (int16_t)value;
        restyle(control);
        return 0;
    case VBA_UI_COLUMNS:
        control->look.columns = (int16_t)value;
        return 0;
    case VBA_UI_TRANSPARENT:
        control->transparent = value;
        InvalidateRect(window, NULL, TRUE);
        return 0;
    case VBA_UI_CURRENT:
        control->current = value;
        return 0;
    }
    return 5;
}

static int32_t get_option(void *handle, enum VbaUiStandardOption option) {
    WinStandard *control = handle;
    HWND window = control->base.hwnd;
    if (option != VBA_UI_TOP) return 0;
    if (!is_combo(control)) return (int32_t)SendMessageW(window, LB_GETTOPINDEX, 0, 0);
    /* A closed list has no size yet. */
    if (control->look.style != 1 && !SendMessageW(window, CB_GETDROPPEDSTATE, 0, 0)) return -1;
    return (int32_t)SendMessageW(window, CB_GETTOPINDEX, 0, 0);
}

static void set_range(void *handle, int32_t minimum, int32_t maximum, int32_t small_change, int32_t large_change) {
    WinStandard *control = handle;
    control->minimum = minimum;
    control->maximum = maximum;
    control->small_change = small_change;
    control->large_change = large_change;
    show_position(control);
}

static int32_t insert_item(void *handle, int32_t position, const VbaString *text) {
    WinStandard *control = handle;
    WCHAR *copy = terminated(text);
    if (!copy) return 7;
    UINT message = is_combo(control) ? CB_INSERTSTRING : LB_INSERTSTRING;
    LRESULT result = command(control, message, (WPARAM)position, (LPARAM)copy);
    free(copy);
    return result < 0 ? 7 : 0;
}

static void remove_item(void *handle, int32_t position) {
    WinStandard *control = handle;
    int combo = is_combo(control);
    if (position < 0) {
        command(control, combo ? CB_RESETCONTENT : LB_RESETCONTENT, 0, 0);
    } else {
        command(control, combo ? CB_DELETESTRING : LB_DELETESTRING, (WPARAM)position, 0);
    }
}

static void select_item(void *handle, int32_t position, int selected) {
    WinStandard *control = handle;
    HWND window = control->base.hwnd;
    if (is_check_list(control)) {
        SendMessageW(window, LB_SETITEMDATA, (WPARAM)position, selected != 0);
        InvalidateRect(window, NULL, FALSE);
    } else if (control->look.multi_select) {
        command(control, LB_SETSEL, selected != 0, position);
    }
}

static void set_index(void *handle, int32_t position) {
    WinStandard *control = handle;
    if (is_combo(control)) {
        command(control, CB_SETCURSEL, (WPARAM)position, 0);
    } else if (control->look.multi_select) {
        if (position >= 0) command(control, LB_SETCARETINDEX, (WPARAM)position, FALSE);
    } else {
        command(control, LB_SETCURSEL, (WPARAM)position, 0);
    }
}

static int32_t get_index(void *handle) {
    WinStandard *control = handle;
    UINT message = is_combo(control) ? CB_GETCURSEL : control->look.multi_select ? LB_GETCARETINDEX : LB_GETCURSEL;
    return (int32_t)SendMessageW(control->base.hwnd, message, 0, 0);
}

static int item_selected(void *handle, int32_t position) {
    WinStandard *control = handle;
    HWND window = control->base.hwnd;
    if (is_combo(control)) return get_index(handle) == position;
    if (is_check_list(control)) return SendMessageW(window, LB_GETITEMDATA, (WPARAM)position, 0) > 0;
    return SendMessageW(window, LB_GETSEL, (WPARAM)position, 0) > 0;
}

static int32_t text_height(void *handle) {
    HWND window = ((WinControl *)handle)->hwnd;
    HDC dc = GetDC(window);
    if (!dc) return 0;
    HGDIOBJ previous = SelectObject(dc, (HFONT)SendMessageW(window, WM_GETFONT, 0, 0));
    TEXTMETRICW metrics = {0};
    GetTextMetricsW(dc, &metrics);
    SelectObject(dc, previous);
    ReleaseDC(window, dc);
    return metrics.tmHeight;
}

const VbaUiStandardHost ui_win32_standard = {
    .create = create, .destroy = ui_win32_destroy, .place = place,
    .set_text = set_text, .get_text = get_text,
    .set_selection = set_selection, .get_selection = get_selection, .replace_selection = replace_selection,
    .position = position,
    .set_option = set_option, .get_option = get_option, .set_range = set_range,
    .insert_item = insert_item, .remove_item = remove_item, .select_item = select_item,
    .set_index = set_index, .get_index = get_index, .item_selected = item_selected,
    .text_height = text_height,
};
#endif
