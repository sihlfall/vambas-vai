#ifdef _WIN32
#define COBJMACROS
#include <windows.h>
#include <winspool.h>
#endif

#include "internal.h"
#include "vb_printer_native.h"
#include "vb_printers_native.h"
#include "ui_drawing.h"
#include "ui_control.h"
#include "ui_win32.h"
#include "vb_stdfont_native.h"
#include "../layer_03/com_call.h"
#include "../layer_00/floating.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    UiDrawing drawing;
    VbaString names[3];
    int16_t page;
    int read_only, track_default;
    int32_t fore_color;
    VbaObject *font;
#ifdef _WIN32
    HDC dc;
    DEVMODEW *mode;
    int printing;
#endif
} Printer;

typedef struct {
#ifdef _WIN32
    PRINTER_INFO_2W *entries;
#endif
    int32_t count;
    int loaded;
} Printers;

enum JobAction { JOB_NEXT_PAGE, JOB_END, JOB_ABORT };

enum PrinterSetting {
    PRINTER_ORIENTATION, PRINTER_COPIES, PRINTER_QUALITY, PRINTER_PAPER,
    PRINTER_BIN, PRINTER_COLOR, PRINTER_DUPLEX, PRINTER_ZOOM
};

static void release_printer(Printer *printer) {
#ifdef _WIN32
    if (printer->printing) AbortDoc(printer->dc);
    if (printer->dc) DeleteDC(printer->dc);
    free(printer->mode);
#endif
    vbv_object_clear(&printer->font);
    for (size_t i = 0; i < sizeof(printer->names) / sizeof(printer->names[0]); i++) {
        vbvrt_string_drop(printer->names[i]);
    }
}

static void dispose_printer(VbaObject *self) {
    release_printer(vbvrt_native_state(self));
}

static void dispose_printers(VbaObject *self) {
#ifdef _WIN32
    Printers *printers = vbvrt_native_state(self);
    free(printers->entries);
#else
    (void)self;
#endif
}

static int32_t initialize_printer(VbaObject *self) {
    Printer *printer = vbvrt_native_state(self);
    *printer = (Printer){.drawing = ui_drawing_new(), .page = 1, .track_default = 1};
    return 0;
}

const VbaNativeState vbv_native_vb_printer_state = {
    .size = sizeof(Printer), .align = _Alignof(Printer),
    .initialize = initialize_printer, .dispose = dispose_printer,
};

const VbaNativeState vbv_native_vb_printers_state = {
    .size = sizeof(Printers), .align = _Alignof(Printers), .dispose = dispose_printers,
};

#ifdef _WIN32
static HMODULE load_spooler(void) {
    return LoadLibraryExW(L"winspool.drv", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
}

/* A list is initialized as a unit. In particular, an allocation error never
   looks like an empty printer list on the next access. */
static int32_t get_printers(Printers *out) {
    if (out->loaded) return 0;
    HMODULE spooler = load_spooler();
    if (!spooler) return 453;
    __typeof__(&EnumPrintersW) enumerate =
        (__typeof__(&EnumPrintersW))(void *)GetProcAddress(spooler, "EnumPrintersW");
    if (!enumerate) {
        FreeLibrary(spooler);
        return 453;
    }
    PRINTER_INFO_2W *entries = NULL;
    DWORD capacity = 0;
    DWORD count = 0;
    int32_t error = 482;
    for (int attempt = 0; attempt < 4; attempt++) {
        DWORD required;
        if (enumerate(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 2,
            (BYTE *)entries, capacity, &required, &count)) {
            error = count <= INT32_MAX ? 0 : 6;
            break;
        }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || required <= capacity) break;
        void *next = realloc(entries, required);
        if (!next) {
            error = 7;
            break;
        }
        entries = next;
        capacity = required;
    }
    FreeLibrary(spooler);
    if (error) {
        free(entries);
        return error;
    }
    *out = (Printers){.entries = entries, .count = (int32_t)count, .loaded = 1};
    return 0;
}

static int32_t default_name(VbaString *out) {
    HMODULE spooler = load_spooler();
    if (!spooler) return 453;
    __typeof__(&GetDefaultPrinterW) get_default =
        (__typeof__(&GetDefaultPrinterW))(void *)GetProcAddress(spooler, "GetDefaultPrinterW");
    DWORD length = 0;
    if (get_default) get_default(NULL, &length);
    int32_t error = get_default ? 484 : 453;
    if (length && length <= INT32_MAX) {
        WCHAR *name = malloc((size_t)length * sizeof(*name));
        if (!name) {
            error = 7;
        } else {
            if (get_default(name, &length)) {
                uint16_t *text = vbvrt_bstr_alloc((const uint16_t *)name, length - 1);
                if (text) {
                    *out = (VbaString){.data = text};
                    error = 0;
                } else {
                    error = 7;
                }
            }
            free(name);
        }
    }
    FreeLibrary(spooler);
    return error;
}

static int32_t copy_name(VbaString *out, const WCHAR *text) {
    size_t length = text ? wcslen(text) : 0;
    if (length > INT32_MAX) return 6;
    if (!length) {
        *out = (VbaString){0};
        return 0;
    }
    uint16_t *copy = vbvrt_bstr_alloc((const uint16_t *)text, (uint32_t)length);
    if (!copy) return 7;
    *out = (VbaString){.data = copy};
    return 0;
}

static size_t mode_size(const DEVMODEW *mode) {
    return mode->dmSize + (size_t)mode->dmDriverExtra;
}

static int32_t copy_mode(DEVMODEW **out, const DEVMODEW *mode) {
    if (!mode || mode->dmSize < offsetof(DEVMODEW, dmFormName)) return 482;
    size_t size = mode_size(mode);
    DEVMODEW *copy = malloc(size);
    if (!copy) return 7;
    memcpy(copy, mode, size);
    *out = copy;
    return 0;
}

static int32_t read_mode(DEVMODEW **out, WCHAR *name) {
    HMODULE spooler = load_spooler();
    if (!spooler) return 453;
    __typeof__(&OpenPrinterW) open_printer =
        (__typeof__(&OpenPrinterW))(void *)GetProcAddress(spooler, "OpenPrinterW");
    __typeof__(&ClosePrinter) close_printer =
        (__typeof__(&ClosePrinter))(void *)GetProcAddress(spooler, "ClosePrinter");
    __typeof__(&DocumentPropertiesW) properties =
        (__typeof__(&DocumentPropertiesW))(void *)GetProcAddress(spooler, "DocumentPropertiesW");
    if (!open_printer || !close_printer || !properties) {
        FreeLibrary(spooler);
        return 453;
    }
    int32_t error = 482;
    HANDLE handle;
    if (open_printer(name, &handle, NULL)) {
        LONG size = properties(NULL, handle, name, NULL, NULL, 0);
        if (size >= (LONG)offsetof(DEVMODEW, dmFormName)) {
            DEVMODEW *mode = malloc((size_t)size);
            if (!mode) {
                error = 7;
            } else if (properties(NULL, handle, name, mode, NULL, DM_OUT_BUFFER) == IDOK &&
                mode->dmSize >= offsetof(DEVMODEW, dmFormName) && mode_size(mode) <= (size_t)size) {
                *out = mode;
                error = 0;
            } else {
                free(mode);
            }
        }
        close_printer(handle);
    }
    FreeLibrary(spooler);
    return error;
}

static int32_t describe(Printer *out, const PRINTER_INFO_2W *info, int read_only) {
    Printer printer = {.drawing = ui_drawing_new(), .page = 1, .read_only = read_only};
    WCHAR entry[512];
    const WCHAR *driver = info->pDriverName;
    if (GetProfileStringW(L"devices", info->pPrinterName, L"", entry, sizeof(entry) / sizeof(*entry))) {
        WCHAR *comma = wcschr(entry, L',');
        if (comma) {
            *comma = 0;
            driver = entry;
        }
    }
    int32_t error = copy_name(&printer.names[0], info->pPrinterName);
    if (!error) error = copy_name(&printer.names[1], driver);
    if (!error) error = copy_name(&printer.names[2], info->pPortName);
    if (!error && info->pDevMode) error = copy_mode(&printer.mode, info->pDevMode);
    if (error) {
        release_printer(&printer);
        return error;
    }
    *out = printer;
    return 0;
}

static int32_t find_printer(Printer *out, const VbaString *name) {
    Printers printers = {0};
    int32_t error = get_printers(&printers);
    if (error) return error;
    error = 484;
    for (int32_t i = 0; i < printers.count; i++) {
        PRINTER_INFO_2W *info = &printers.entries[i];
        if (CompareStringOrdinal((const WCHAR *)name->data, -1, info->pPrinterName, -1, TRUE) != CSTR_EQUAL) {
            continue;
        }
        error = describe(out, info, 0);
        break;
    }
    free(printers.entries);
    return error;
}

static void change_device(Printer *printer, Printer *next) {
    next->font = printer->font;
    next->fore_color = printer->fore_color;
    printer->font = NULL;
    release_printer(printer);
    *printer = *next;
}

static int32_t load_printer(Printer *printer) {
    if (printer->names[0].data && (!printer->track_default || printer->printing)) return 0;
    VbaString name = {0};
    int32_t error = default_name(&name);
    if (error) return error;
    if (printer->names[0].data && CompareStringOrdinal(
        (const WCHAR *)name.data, -1, (const WCHAR *)printer->names[0].data, -1, TRUE
    ) == CSTR_EQUAL) {
        vbvrt_string_drop(name);
        return 0;
    }
    Printer next;
    error = find_printer(&next, &name);
    vbvrt_string_drop(name);
    if (error) return error;
    next.track_default = 1;
    change_device(printer, &next);
    return 0;
}

static int32_t load_settings(Printer *printer) {
    int32_t error = load_printer(printer);
    if (error || printer->mode) return error;
    return read_mode(&printer->mode, (WCHAR *)printer->names[0].data);
}

static void set_resolution(Printer *printer) {
    int dpi[2] = {GetDeviceCaps(printer->dc, LOGPIXELSX), GetDeviceCaps(printer->dc, LOGPIXELSY)};
    for (int axis = 0; axis < 2; axis++) {
        if (dpi[axis] <= 0) continue;
        double unit = 1440.0 / dpi[axis];
        printer->drawing.scale.pixel_twips[axis] = unit;
        if (printer->drawing.scale.mode == 3) printer->drawing.scale.units[axis] = unit;
    }
}

static int32_t load_dc(Printer *printer) {
    int32_t error = load_settings(printer);
    if (error || printer->dc) return error;
    HDC dc = CreateDCW(L"WINSPOOL", (const WCHAR *)printer->names[0].data, NULL, printer->mode);
    if (!dc) return 482;
    printer->dc = dc;
    set_resolution(printer);
    return 0;
}

static int32_t select_printer(Printer *out, Printer *value) {
    if (out == value) {
        out->track_default = 0;
        return 0;
    }
    int32_t error = load_printer(value);
    if (error) return error;
    Printer next = {.drawing = ui_drawing_new(), .page = 1};
    for (size_t i = 0; i < sizeof(next.names) / sizeof(next.names[0]); i++) {
        error = copy_name(&next.names[i], (const WCHAR *)value->names[i].data);
        if (error) {
            release_printer(&next);
            return error;
        }
    }
    if (value->mode) error = copy_mode(&next.mode, value->mode);
    if (error) {
        release_printer(&next);
        return error;
    }
    change_device(out, &next);
    return 0;
}

typedef struct {
    size_t offset;
    DWORD field;
    int16_t minimum, maximum, fallback;
} Setting;

#define SETTING(member, field, min, max, fallback) {offsetof(DEVMODEW, member), field, min, max, fallback}
static const Setting settings[] = {
    [PRINTER_ORIENTATION] = SETTING(dmOrientation, DM_ORIENTATION, 1, 2, 1),
    [PRINTER_COPIES] = SETTING(dmCopies, DM_COPIES, 1, INT16_MAX, 1),
    [PRINTER_QUALITY] = SETTING(dmPrintQuality, DM_PRINTQUALITY, -4, INT16_MAX, 300),
    [PRINTER_PAPER] = SETTING(dmPaperSize, DM_PAPERSIZE, 1, INT16_MAX, 1),
    [PRINTER_BIN] = SETTING(dmDefaultSource, DM_DEFAULTSOURCE, 1, INT16_MAX, 7),
    [PRINTER_COLOR] = SETTING(dmColor, DM_COLOR, 1, 2, 1),
    [PRINTER_DUPLEX] = SETTING(dmDuplex, DM_DUPLEX, 1, 3, 1),
    [PRINTER_ZOOM] = SETTING(dmScale, DM_SCALE, 1, 1000, 100),
};
#undef SETTING

static const Setting *setting_at(int16_t index) {
    if (index < 0 || (size_t)index >= sizeof(settings) / sizeof(*settings)) return NULL;
    return &settings[index];
}

static int32_t get_setting(int16_t *out, Printer *printer, int16_t index) {
    const Setting *setting = setting_at(index);
    if (!setting) return 5;
    int32_t error = load_settings(printer);
    if (error) return error;
    int16_t value;
    memcpy(&value, (const char *)printer->mode + setting->offset, sizeof(value));
    *out = printer->mode->dmFields & setting->field ? value : setting->fallback;
    return 0;
}

static int32_t set_setting(Printer *printer, int16_t index, int16_t value) {
    if (printer->read_only) return 383;
    const Setting *setting = setting_at(index);
    if (!setting) return 5;
    if (value < setting->minimum || value > setting->maximum || !value) return 380;
    int32_t error = load_settings(printer);
    if (error) return error;
    if (printer->printing) return 396;
    DEVMODEW *mode;
    error = copy_mode(&mode, printer->mode);
    if (error) return error;
    memcpy((char *)mode + setting->offset, &value, sizeof(value));
    mode->dmFields |= setting->field;
    if (printer->dc) {
        HDC dc = ResetDCW(printer->dc, mode);
        if (!dc) {
            free(mode);
            return 482;
        }
        printer->dc = dc;
        set_resolution(printer);
    }
    free(printer->mode);
    printer->mode = mode;
    return 0;
}

static HFONT printer_font(Printer *printer) {
    static const VbaUiFont default_font = {.size = 81600, .weight = FW_NORMAL};
    if (!printer->font) return ui_win32_create_font(printer->dc, &default_font);
    VbaObject *owner = vbvrt_object_owner(printer->font);
    if (vbvrt_object_native(owner) && owner->type->native == &vbv_native_vb_stdfont_state) {
        UiFont *font = vbvrt_native_state(owner);
        return ui_win32_create_font(printer->dc, &font->style);
    }
    IFont *font;
    HRESULT hr = vbv_marshal_call_query((void **)&font, printer->font, (const uint8_t *)&IID_IFont);
    if (FAILED(hr)) return NULL;
    HFONT handle;
    LOGFONTW description;
    CY size;
    hr = IFont_get_hFont(font, &handle);
    if (SUCCEEDED(hr) && !GetObjectW(handle, sizeof(description), &description)) hr = E_FAIL;
    if (SUCCEEDED(hr)) hr = IFont_get_Size(font, &size);
    IFont_Release(font);
    if (FAILED(hr)) return NULL;
    description.lfHeight = (LONG)(-(size.int64 * GetDeviceCaps(printer->dc, LOGPIXELSY) + 360000) / 720000);
    return CreateFontIndirectW(&description);
}

static int32_t printer_text(void *context, const VbaUiText *text, VbaUiTextSize *out) {
    Printer *printer = context;
    HDC dc = printer->dc;
    if (text->length > INT_MAX) return 482;
    HFONT font = printer_font(printer);
    if (!font) return 482;
    int saved = SaveDC(dc);
    if (!saved) {
        DeleteObject(font);
        return 482;
    }
    SelectObject(dc, font);
    TEXTMETRICW metrics;
    SIZE size = {0};
    BOOL success = GetTextMetricsW(dc, &metrics);
    if (success && text->length) {
        success = GetTextExtentPoint32W(dc, (const WCHAR *)text->text, (int)text->length, &size);
    }
    if (success && text->draw && text->length) {
        COLORREF color;
        if (FAILED(OleTranslateColor((OLE_COLOR)text->color, NULL, &color))) color = text->color & 0xffffff;
        SetTextColor(dc, color);
        SetBkMode(dc, text->opaque ? OPAQUE : TRANSPARENT);
        SetTextAlign(dc, TA_LEFT | TA_TOP | TA_NOUPDATECP);
        success = TextOutW(dc, text->x, text->y, (const WCHAR *)text->text, (int)text->length);
    }
    RestoreDC(dc, saved);
    DeleteObject(font);
    if (!success) return 482;
    *out = (VbaUiTextSize){.width = size.cx, .height = metrics.tmHeight, .average = metrics.tmAveCharWidth};
    return 0;
}

static int32_t printer_draw(void *context, const VbaUiDrawing *drawing) {
    Printer *printer = context;
    return ui_win32_draw_dc(printer->dc, NULL, drawing);
}

static int32_t printer_paint(
    void *context, VbaUiPicture *picture, VbaObject *foreign, const VbaUiPainting *painting
) {
    Printer *printer = context;
    return ui_win32_paint_dc(printer->dc, NULL, picture, foreign, painting);
}

static int32_t dimensions(int32_t *out, Printer *printer, int cap, int vertical) {
    int dpi = GetDeviceCaps(printer->dc, vertical ? LOGPIXELSY : LOGPIXELSX);
    if (dpi <= 0) return 482;
    *out = MulDiv(GetDeviceCaps(printer->dc, cap), 1440, dpi);
    return 0;
}

static int32_t printer_surface(UiSurface *out, Printer *printer) {
    UiSurface surface = {
        .drawing = &printer->drawing, .handle = printer, .fore_color = printer->fore_color,
        .text = printer_text, .draw = printer_draw, .paint = printer_paint,
    };
    int32_t error = load_dc(printer);
    if (error) return error;
    error = dimensions(&surface.client[0], printer, HORZRES, 0);
    if (error) return error;
    error = dimensions(&surface.client[1], printer, VERTRES, 1);
    if (error) return error;
    *out = surface;
    return 0;
}

static int32_t start_job(Printer *printer) {
    if (printer->printing) return 0;
    DOCINFOW document = {.cbSize = sizeof(document), .lpszDocName = L"Visual Basic document"};
    if (StartDocW(printer->dc, &document) <= 0) return 482;
    if (StartPage(printer->dc) <= 0) {
        AbortDoc(printer->dc);
        return 482;
    }
    printer->printing = 1;
    printer->page = 1;
    return 0;
}

static int32_t job_action(Printer *printer, enum JobAction action) {
    if (printer->read_only) return 438;
    if (!printer->printing) {
        if (action != JOB_NEXT_PAGE) return 0;
        int32_t error = load_dc(printer);
        if (error) return error == 484 ? 482 : error;
        error = start_job(printer);
        if (error) return error;
    }
    if (action == JOB_ABORT) {
        AbortDoc(printer->dc);
        DeleteDC(printer->dc);
        printer->dc = NULL;
        printer->printing = 0;
        return 0;
    }
    int result = EndPage(printer->dc);
    if (result > 0) {
        result = action == JOB_END ? EndDoc(printer->dc) : StartPage(printer->dc);
    }
    if (result <= 0) AbortDoc(printer->dc);
    printer->printing = result > 0 && action == JOB_NEXT_PAGE;
    if (!printer->printing) {
        DeleteDC(printer->dc);
        printer->dc = NULL;
    }
    if (result <= 0) return 482;
    if (printer->page < INT16_MAX) printer->page++;
    return ui_drawing_home(&printer->drawing);
}
#else
static int32_t get_printers(Printers *out) {
    (void)out;
    return 453;
}

static int32_t load_printer(Printer *printer) {
    (void)printer;
    return 453;
}

static int32_t printer_surface(UiSurface *out, Printer *printer) {
    (void)out;
    (void)printer;
    return 453;
}

static int32_t job_action(Printer *printer, enum JobAction action) {
    (void)printer;
    (void)action;
    return 453;
}
#endif

int32_t vbv_native_vb_printers_count_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    Printers *printers = vbvrt_native_state(self);
    int32_t status = get_printers(printers);
    if (status) return status;
    *out = printers->count;
    return 0;
}

int32_t vbv_native_vb_printers_vambasitem_method(
    void *error, VbaObject *self, int32_t index, VbaObject *out, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)index;
    (void)out;
    (void)locale;
#ifdef _WIN32
    Printers *printers = vbvrt_native_state(self);
    int32_t status = get_printers(printers);
    if (status) return status;
    if (index < 0 || index >= printers->count) return 9;
    return describe(vbvrt_native_state(out), &printers->entries[index], 1);
#else
    return 453;
#endif
}

int32_t vbv_native_vb_printers_vambaswalk_method(
    void *error, VbaObject **out, VbaObject *self, VbaObject *snapshot, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    return vbvrt_collection_snapshot_enum(out, snapshot);
}

int32_t vbv_native_vb_printer_vambasselect_method(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)value;
    (void)locale;
#ifdef _WIN32
    if (!value) return 91;
    return select_printer(vbvrt_native_state(self), vbvrt_native_state(value));
#else
    return 453;
#endif
}

static int32_t printer_name(VbaString *out, Printer *printer, int n) {
    int32_t status = load_printer(printer);
    if (status) return status;
    return vbvrt_string_copy_construct(out, &printer->names[n]);
}

#define PRINTER_NAME(member, index) \
int32_t vbv_native_vb_printer_##member##_get( \
    void *error, VbaString *out, VbaObject *self, const VbaLocale *locale \
) { \
    (void)error; \
    (void)locale; \
    return printer_name(out, vbvrt_native_state(self), index); \
}
PRINTER_NAME(devicename, 0)
PRINTER_NAME(drivername, 1)
PRINTER_NAME(port, 2)
#undef PRINTER_NAME

int32_t vbv_native_vb_printer_hdc_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)out;
    (void)self;
    (void)locale;
#ifdef _WIN32
    Printer *printer = vbvrt_native_state(self);
    int32_t status = load_dc(printer);
    if (status) return status;
    *out = HandleToLong(printer->dc);
    return 0;
#else
    return 453;
#endif
}

static int32_t paper_size(int32_t *out, VbaObject *self, int vertical) {
    (void)out;
    (void)self;
    (void)vertical;
#ifdef _WIN32
    Printer *printer = vbvrt_native_state(self);
    int32_t status = load_dc(printer);
    if (status) return status;
    return dimensions(out, printer, vertical ? PHYSICALHEIGHT : PHYSICALWIDTH, vertical);
#else
    return 453;
#endif
}

int32_t vbv_native_vb_printer_width_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return paper_size(out, self, 0);
}

int32_t vbv_native_vb_printer_height_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return paper_size(out, self, 1);
}

int32_t vbv_native_vb_printer_page_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    Printer *printer = vbvrt_native_state(self);
    *out = printer->page;
    return 0;
}

int32_t vbv_native_vb_printer_vambassetting_method(
    void *error, int16_t *out, VbaObject *self, int16_t index, const VbaLocale *locale
) {
    (void)error;
    (void)out;
    (void)self;
    (void)index;
    (void)locale;
#ifdef _WIN32
    return get_setting(out, vbvrt_native_state(self), index);
#else
    return 453;
#endif
}

int32_t vbv_native_vb_printer_vambassetsetting_method(
    void *error, VbaObject *self, int16_t index, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)index;
    (void)value;
    (void)locale;
#ifdef _WIN32
    return set_setting(vbvrt_native_state(self), index, value);
#else
    return 453;
#endif
}

int32_t vbv_native_vb_printer_vambasdrawing_method(
    void *error, double *out, VbaObject *self, int16_t field, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiSurface surface;
    int32_t status = printer_surface(&surface, vbvrt_native_state(self));
    if (status) return status;
    return ui_drawing_get(out, &surface, field);
}

int32_t vbv_native_vb_printer_vambassetdrawing_method(
    void *error, VbaObject *self, int16_t field, double value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    Printer *printer = vbvrt_native_state(self);
    if (printer->read_only) return 383;
    UiSurface surface;
    int32_t status = printer_surface(&surface, printer);
    if (status) return status;
    return ui_drawing_set(&surface, field, value);
}

int32_t vbv_native_vb_printer_vambasscaledistance_method(
    void *error, float *out, VbaObject *self, float distance, int32_t from, int32_t to,
    int16_t vertical, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    UiSurface surface;
    int32_t status = printer_surface(&surface, vbvrt_native_state(self));
    if (status) return status;
    return ui_scale_distance(out, &surface.drawing->scale, distance, from, to, vertical != 0);
}

int32_t vbv_native_vb_printer_vambasbindfont_method(
    void *error, VbaObject *self, VbaObject *value, const VbaLocale *locale
) {
    Printer *printer = vbvrt_native_state(self);
    if (printer->font && printer->read_only) return 383;
    if (!printer->font) {
        VbaObject *owner = vbvrt_object_owner(value);
        if (vbvrt_object_native(owner) && owner->type->native == &vbv_native_vb_stdfont_state) {
            int32_t status = vbv_native_vb_stdfont_size_let(error, owner, 81600, locale);
            if (status) return status;
#ifdef _WIN32
        } else {
            IFont *font;
            HRESULT hr = vbv_marshal_call_query((void **)&font, value, (const uint8_t *)&IID_IFont);
            if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
            CY size = {.int64 = 81600};
            hr = IFont_put_Size(font, size);
            IFont_Release(font);
            if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 380;
#endif
        }
    }
    return vbv_object_store(&printer->font, value);
}

int32_t vbv_native_vb_printer_forecolor_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    Printer *printer = vbvrt_native_state(self);
    *out = printer->fore_color;
    return 0;
}

int32_t vbv_native_vb_printer_forecolor_let(
    void *error, VbaObject *self, int32_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    Printer *printer = vbvrt_native_state(self);
    if (printer->read_only) return 383;
    printer->fore_color = value;
    return 0;
}

int32_t vbv_native_vb_printer_trackdefault_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    Printer *printer = vbvrt_native_state(self);
    *out = printer->track_default ? -1 : 0;
    return 0;
}

int32_t vbv_native_vb_printer_trackdefault_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    Printer *printer = vbvrt_native_state(self);
    if (printer->read_only) return 383;
    printer->track_default = value != 0;
    return 0;
}

int32_t vbv_native_vb_printer_vambasdraw_method(
    void *error, VbaObject *self, int16_t method, int16_t flags, float x1, float y1,
    float x2, float y2, int32_t color, float start, float end, float aspect, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    Printer *printer = vbvrt_native_state(self);
    if (printer->read_only) return 438;
    UiSurface surface;
    int32_t status = printer_surface(&surface, printer);
    if (status) return status == 484 ? 482 : status;
#ifdef _WIN32
    if (method != GRAPHICS_SCALE) {
        status = start_job(printer);
        if (status) return status;
    }
#endif
    UiGraphics graphics = {
        .kind = method, .flags = flags, .x1 = x1, .y1 = y1, .x2 = x2, .y2 = y2,
        .color = color, .start = start, .end = end, .aspect = aspect,
    };
    return ui_drawing_draw(&surface, &graphics);
}

int32_t vbv_native_vb_printer_paintpicture_method(
    void *error, VbaObject *self, VbaObject *picture, float x, float y, VbaVariant *width, VbaVariant *height,
    VbaVariant *source_x, VbaVariant *source_y, VbaVariant *source_width, VbaVariant *source_height,
    VbaVariant *operation, const VbaLocale *locale
) {
    (void)error;
    Printer *printer = vbvrt_native_state(self);
    if (printer->read_only) return 438;
    VbaVariant *options[] = {width, height, source_x, source_y, source_width, source_height, operation};
    UiPainting painting;
    VbaUiPicture *local;
    VbaObject *foreign;
    int32_t status = ui_prepare_painting(&painting, &local, &foreign, picture, x, y, options, locale);
    if (status) return status;
    UiSurface surface;
    status = printer_surface(&surface, printer);
    if (status) return status == 484 ? 482 : status;
#ifdef _WIN32
    status = start_job(printer);
    if (status) return status;
#endif
    return ui_drawing_paint(&surface, local, foreign, &painting);
}

int32_t vbv_native_vb_printer_vambasprint_method(
    void *error, VbaObject *self, int16_t kind, VbaVariant *value, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)kind;
    (void)value;
    (void)locale;
#ifdef _WIN32
    Printer *printer = vbvrt_native_state(self);
    if (printer->read_only) return 438;
    VbaString text = {0};
    int32_t amount = 0;
    int32_t status = 0;
    if (kind == PRINT_TEXT) status = print_text(&text, value, VBA_PRINT_DRAW, locale);
    if (kind == PRINT_TAB || kind == PRINT_SPACES) status = vbv_variant_to(&amount, value, V_I4, locale);
    UiSurface surface;
    if (!status) status = printer_surface(&surface, printer);
    if (!status) status = start_job(printer);
    if (!status) status = ui_print(&surface, kind, amount, &text);
    vbvrt_string_drop(text);
    return status == 484 ? 482 : status;
#else
    return 453;
#endif
}

static int32_t text_size(float *out, VbaObject *self, const VbaString *text, int vertical) {
    Printer *printer = vbvrt_native_state(self);
    if (printer->read_only) return 438;
    UiSurface surface;
    int32_t status = printer_surface(&surface, printer);
    if (status) return status;
    return ui_print_size(out, &surface, text, vertical);
}

int32_t vbv_native_vb_printer_textwidth_method(
    void *error, float *out, VbaObject *self, const VbaString *text, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return text_size(out, self, text, 0);
}

int32_t vbv_native_vb_printer_textheight_method(
    void *error, float *out, VbaObject *self, const VbaString *text, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return text_size(out, self, text, 1);
}

#define PRINTER_JOB(member, action) \
int32_t vbv_native_vb_printer_##member##_method(void *error, VbaObject *self, const VbaLocale *locale) { \
    (void)error; \
    (void)locale; \
    return job_action(vbvrt_native_state(self), action); \
}
PRINTER_JOB(newpage, JOB_NEXT_PAGE)
PRINTER_JOB(enddoc, JOB_END)
PRINTER_JOB(killdoc, JOB_ABORT)
#undef PRINTER_JOB
