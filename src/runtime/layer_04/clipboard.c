#ifdef _WIN32
#define COBJMACROS
#include <windows.h>
#include <olectl.h>
#endif

#include "ui_host.h"
#include "vb_clipboard_native.h"
#include "ui_ole.h"
#include "ui_picture.h"
#include "vb_stdpicture_native.h"
#include "../layer_02/internal.h"
#include "../layer_03/com_call.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

const VbaNativeState vbv_native_vb_clipboard_state = {.size = 1, .align = 1};

#ifdef _WIN32
static UINT clipboard_format(int16_t format) {
    if (format == -16639) return RegisterClipboardFormatW(L"Rich Text Format");
    return (uint16_t)format;
}

static int32_t text_format(UINT *out, int16_t format) {
    if (format != CF_TEXT && format != -16639) return 460;
    *out = clipboard_format(format);
    return *out ? 0 : 521;
}

static int32_t write_clipboard(UINT format, HANDLE data) {
    HWND window = CreateWindowExW(0, L"STATIC", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    if (!window) return 521;
    int32_t error = 521;
    if (OpenClipboard(window)) {
        if (SetClipboardData(format, data)) error = 0;
        CloseClipboard();
    }
    DestroyWindow(window);
    return error;
}

static int32_t get_text(VbaString *out, UINT format) {
    HGLOBAL handle = GetClipboardData(format);
    if (!handle) {
        *out = (VbaString){0};
        return 0;
    }
    const char *bytes = GlobalLock(handle);
    if (!bytes) return 521;
    size_t size = GlobalSize(handle);
    const char *end = memchr(bytes, 0, size);
    size_t length = end ? (size_t)(end - bytes) : size;
    int32_t error = 0;
    uint16_t *text = NULL;
    if (length > INT_MAX) {
        error = 6;
    } else if (length) {
        int units = MultiByteToWideChar(CP_ACP, 0, bytes, (int)length, NULL, 0);
        if (!units) {
            error = 521;
        } else {
            text = vbvrt_bstr_alloc(NULL, (uint32_t)units);
            if (!text) error = 7;
            else if (!MultiByteToWideChar(CP_ACP, 0, bytes, (int)length, (WCHAR *)text, units)) error = 521;
        }
    }
    GlobalUnlock(handle);
    if (error) {
        vbvrt_string_drop((VbaString){.data = text});
        return error;
    }
    *out = (VbaString){.data = text};
    return 0;
}

static int32_t set_text(const VbaString *text, UINT format) {
    uint32_t length = vbvrt_bstr_len(text->data);
    uint32_t count = 0;
    while (count < length && text->data[count]) count++;
    if (count > INT_MAX) return 6;
    int bytes = count ? WideCharToMultiByte(CP_ACP, 0, (const WCHAR *)text->data, (int)count, NULL, 0, NULL, NULL) : 0;
    if (count && !bytes) return 521;
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, (size_t)bytes + 1);
    if (!data) return 7;
    char *buffer = GlobalLock(data);
    if (!buffer) {
        GlobalFree(data);
        return 7;
    }
    int converted = bytes ? WideCharToMultiByte(
        CP_ACP, 0, (const WCHAR *)text->data, (int)count, buffer, bytes, NULL, NULL
    ) : 0;
    GlobalUnlock(data);
    int32_t error = converted == bytes ? write_clipboard(format, data) : 521;
    if (error) GlobalFree(data);
    return error;
}

static int32_t bitmap_bits(BITMAPINFO *out, uint32_t *size, HBITMAP bitmap) {
    BITMAP dimensions;
    if (!GetObjectW(bitmap, sizeof(dimensions), &dimensions)) return 461;
    int32_t width = dimensions.bmWidth;
    int32_t height = dimensions.bmHeight;
    if (width <= 0 || height <= 0) return 461;
    uint64_t bytes = (uint64_t)width * (uint32_t)height * 4;
    if (bytes > UINT32_MAX - sizeof(BITMAPFILEHEADER) - sizeof(BITMAPINFOHEADER)) return 7;
    *out = (BITMAPINFO){.bmiHeader = {
        .biSize = sizeof(BITMAPINFOHEADER), .biWidth = width, .biHeight = height,
        .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB, .biSizeImage = (DWORD)bytes,
    }};
    *size = (uint32_t)bytes;
    return 0;
}

static int32_t read_bitmap_bits(BITMAPINFO *info, void *bits, HBITMAP bitmap) {
    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) return 7;
    int rows = info->bmiHeader.biHeight;
    int copied = GetDIBits(dc, bitmap, 0, (UINT)rows, bits, info, DIB_RGB_COLORS);
    DeleteDC(dc);
    return copied == rows ? 0 : 461;
}

static int32_t read_bitmap(VbaUiPicture *out, HBITMAP bitmap) {
    BITMAPINFO info;
    uint32_t image_size;
    int32_t error = bitmap_bits(&info, &image_size, bitmap);
    if (error) return error;
    uint32_t offset = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    uint32_t size = image_size + offset;
    uint8_t *data = malloc(size);
    if (!data) return 7;
    error = read_bitmap_bits(&info, data + offset, bitmap);
    if (!error) {
        BITMAPFILEHEADER header = {.bfType = 0x4d42, .bfSize = size, .bfOffBits = offset};
        memcpy(data, &header, sizeof(header));
        memcpy(data + sizeof(header), &info.bmiHeader, sizeof(info.bmiHeader));
        error = ui_picture_read(out, data, size, NULL);
    }
    free(data);
    return error;
}

static int32_t copy_bitmap(void **out, HBITMAP bitmap, int16_t format) {
    if (format != CF_DIB) {
        HBITMAP copy = CopyImage(bitmap, IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
        if (!copy) return 7;
        *out = copy;
        return 0;
    }
    BITMAPINFO info;
    uint32_t size;
    int32_t error = bitmap_bits(&info, &size, bitmap);
    if (error) return error;
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + size);
    if (!data) return 7;
    BITMAPINFOHEADER *header = GlobalLock(data);
    if (!header) {
        GlobalFree(data);
        return 7;
    }
    error = read_bitmap_bits(&info, header + 1, bitmap);
    if (!error) *header = info.bmiHeader;
    GlobalUnlock(data);
    if (error) {
        GlobalFree(data);
        return error;
    }
    *out = data;
    return 0;
}

void *ui_palette_copy(void *palette) {
    if (!palette) return NULL;
    UINT count = GetPaletteEntries(palette, 0, 0, NULL);
    if (!count || count > 256) return NULL;
    struct {
        WORD version, count;
        PALETTEENTRY entries[256];
    } colors = {.version = 0x300, .count = (WORD)count};
    if (GetPaletteEntries(palette, 0, count, colors.entries) != count) return NULL;
    return CreatePalette((const LOGPALETTE *)&colors);
}

/* VB6 returns the palette on a one-pixel bitmap. */
int32_t ui_palette_picture(VbaUiPicture *out, void *palette) {
    enum {
        PIXEL_OFFSET = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER),
        FILE_SIZE = PIXEL_OFFSET + sizeof(uint32_t),
    };
    BITMAPFILEHEADER file = {.bfType = 0x4d42, .bfSize = FILE_SIZE, .bfOffBits = PIXEL_OFFSET};
    BITMAPINFOHEADER info = {
        .biSize = sizeof(info), .biWidth = 1, .biHeight = 1, .biPlanes = 1, .biBitCount = 32,
    };
    uint8_t bytes[FILE_SIZE] = {0};
    memcpy(bytes, &file, sizeof(file));
    memcpy(bytes + sizeof(file), &info, sizeof(info));

    VbaUiPicture picture;
    int32_t error = ui_picture_read(&picture, bytes, sizeof(bytes), NULL);
    if (error) {
        if (palette) DeleteObject(palette);
        return error;
    }
    picture.palette = palette;
    picture.owns_palette = palette != NULL;
    *out = picture;
    return 0;
}

void ui_picture_drop_palette(VbaUiPicture *picture) {
    if (picture->owns_palette) DeleteObject(picture->palette);
    picture->palette = NULL;
    picture->owns_palette = 0;
}

int32_t ui_metafile_values(const VbaUiPicture *picture, int32_t *handle, int32_t *width, int32_t *height) {
    IPicture *metafile;
    HRESULT hr = vbv_marshal_call_query((void **)&metafile, picture->dispatch, (const uint8_t *)&IID_IPicture);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
    OLE_HANDLE value = 0;
    OLE_XSIZE_HIMETRIC cx = 0;
    OLE_YSIZE_HIMETRIC cy = 0;
    hr = IPicture_get_Handle(metafile, &value);
    if (SUCCEEDED(hr)) hr = IPicture_get_Width(metafile, &cx);
    if (SUCCEEDED(hr)) hr = IPicture_get_Height(metafile, &cy);
    IPicture_Release(metafile);
    if (FAILED(hr)) return 5;
    *handle = (int32_t)value;
    *width = cx;
    *height = cy;
    return 0;
}

static int32_t metafile_publish(VbaUiPicture *out, HRESULT hr, IDispatch *picture, int16_t type) {
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 481;
    vbv_object_clear(&out->dispatch);
    out->dispatch = (VbaObject *)picture;
    out->metafile = type;
    return 0;
}

/* Lets OLE hold the metafile, which it deletes. */
static int32_t metafile_new(VbaUiPicture *out, PICTDESC *description) {
    IDispatch *picture = NULL;
    HRESULT hr = OleCreatePictureIndirect(description, &IID_IDispatch, TRUE, (void **)&picture);
    if (FAILED(hr)) DeleteMetaFile(description->wmf.hmeta);
    return metafile_publish(out, hr, picture, PICTYPE_METAFILE);
}

/* OLE only takes the size of an enhanced metafile from its header when it loads
   the metafile itself: Wine gives a picture made from a handle no size. */
static int32_t enhanced_new(VbaUiPicture *out, const void *data, UINT size) {
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
    void *copy = memory ? GlobalLock(memory) : NULL;
    if (!copy) {
        if (memory) GlobalFree(memory);
        return 7;
    }
    memcpy(copy, data, size);
    GlobalUnlock(memory);
    IStream *stream;
    HRESULT hr = CreateStreamOnHGlobal(memory, TRUE, &stream);
    if (FAILED(hr)) {
        GlobalFree(memory);
        return 7;
    }
    IDispatch *picture = NULL;
    hr = OleLoadPicture(stream, (LONG)size, FALSE, &IID_IDispatch, (void **)&picture);
    IStream_Release(stream);
    return metafile_publish(out, hr, picture, PICTYPE_ENHMETAFILE);
}

int32_t ui_metafile_copy(VbaUiPicture *out, void *data, int16_t format) {
    if (format == CF_ENHMETAFILE) {
        UINT size = GetEnhMetaFileBits(data, 0, NULL);
        if (!size) return 481;
        uint8_t *bits = malloc(size);
        if (!bits) return 7;
        int32_t error = GetEnhMetaFileBits(data, size, bits) == size ? enhanced_new(out, bits, size) : 481;
        free(bits);
        return error;
    }
    const METAFILEPICT *picture = GlobalLock(data);
    if (!picture) return 425;
    PICTDESC description = {.cbSizeofstruct = sizeof(description)};
    description.picType = PICTYPE_METAFILE;
    description.wmf.hmeta = CopyMetaFileW(picture->hMF, NULL);
    description.wmf.xExt = picture->xExt;
    description.wmf.yExt = picture->yExt;
    GlobalUnlock(data);
    return description.wmf.hmeta ? metafile_new(out, &description) : 481;
}

/* The placeable header of [MS-WMF] 2.3.2.3 comes before the metafile. It has the
   bounds and the number of their units in an inch. */
enum { PLACEABLE_HEADER = 22 };

int32_t ui_metafile_read(VbaUiPicture *out, const uint8_t *data, size_t size) {
    static const uint8_t placeable[4] = {0xd7, 0xcd, 0xc6, 0x9a};
    if (size > INT32_MAX) return 481;
    if (size <= PLACEABLE_HEADER || memcmp(data, placeable, sizeof(placeable))) {
        ENHMETAHEADER header;
        if (size < sizeof(header)) return 481;
        memcpy(&header, data, sizeof(header));
        if (header.iType != EMR_HEADER || header.dSignature != ENHMETA_SIGNATURE || header.nBytes > size) return 481;
        *out = (VbaUiPicture){0};
        return enhanced_new(out, data, header.nBytes);
    }
    int16_t bounds[4];
    uint16_t inch;
    memcpy(bounds, data + 6, sizeof(bounds));
    memcpy(&inch, data + 14, sizeof(inch));
    if (!inch) return 481;
    PICTDESC description = {.cbSizeofstruct = sizeof(description), .picType = PICTYPE_METAFILE};
    description.wmf.xExt = MulDiv(abs(bounds[2] - bounds[0]), 2540, inch);
    description.wmf.yExt = MulDiv(abs(bounds[3] - bounds[1]), 2540, inch);
    description.wmf.hmeta = SetMetaFileBitsEx((UINT)size - PLACEABLE_HEADER, data + PLACEABLE_HEADER);
    if (!description.wmf.hmeta) return 481;
    *out = (VbaUiPicture){0};
    return metafile_new(out, &description);
}

static int32_t copy_metafile(void **out, IPicture *picture, HGDIOBJ handle, int16_t format) {
    if (format == CF_ENHMETAFILE) {
        *out = CopyEnhMetaFileW(handle, NULL);
        return *out ? 0 : 7;
    }
    OLE_XSIZE_HIMETRIC width;
    OLE_YSIZE_HIMETRIC height;
    if (FAILED(IPicture_get_Width(picture, &width)) || FAILED(IPicture_get_Height(picture, &height))) return 5;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(METAFILEPICT));
    METAFILEPICT *data = memory ? GlobalLock(memory) : NULL;
    HMETAFILE copy = data ? CopyMetaFileW(handle, NULL) : NULL;
    if (data) {
        *data = (METAFILEPICT){.mm = MM_ANISOTROPIC, .xExt = width, .yExt = height, .hMF = copy};
        GlobalUnlock(memory);
    }
    if (!copy) {
        if (memory) GlobalFree(memory);
        return 7;
    }
    *out = memory;
    return 0;
}

int32_t ui_picture_data(void **out, VbaObject *value, int16_t format) {
    if (!value) return 91;
    int is_metafile = format == CF_METAFILEPICT || format == CF_ENHMETAFILE;
    VbaObject *owner = vbvrt_object_owner(value);
    if (vbvrt_object_native(owner) && owner->type->native == &vbv_native_vb_stdpicture_state) {
        VbaUiPicture *picture = vbvrt_native_state(owner);
        if (picture->metafile) {
            value = picture->dispatch;
        } else {
            if (!picture->bitmap_width || is_metafile) return 461;
            if (!out) return 0;
            if (format == CF_PALETTE) {
                *out = ui_palette_copy(picture->palette);
                return 0;
            }
            int32_t handle;
            int32_t error = ui_default_host()->picture_handle(picture, &handle);
            if (error) return error;
            return copy_bitmap(out, LongToHandle(handle), format);
        }
    }
    IPicture *picture;
    HRESULT hr = vbv_marshal_call_query((void **)&picture, value, (const uint8_t *)&IID_IPicture);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 13;
    SHORT kind;
    OLE_HANDLE handle;
    int32_t error = 461;
    int wanted = format == CF_METAFILEPICT ? PICTYPE_METAFILE :
        format == CF_ENHMETAFILE ? PICTYPE_ENHMETAFILE : PICTYPE_BITMAP;
    if (SUCCEEDED(IPicture_get_Type(picture, &kind)) && kind == wanted &&
        SUCCEEDED(IPicture_get_Handle(picture, &handle))) {
        error = 0;
        if (out && is_metafile) {
            error = copy_metafile(out, picture, LongToHandle(handle), format);
        } else if (out && format == CF_PALETTE) {
            OLE_HANDLE palette = 0;
            IPicture_get_hPal(picture, &palette);
            *out = ui_palette_copy(LongToHandle(palette));
        } else if (out) {
            error = copy_bitmap(out, LongToHandle(handle), format);
        }
    }
    IPicture_Release(picture);
    return error;
}

/* A metafile goes to the clipboard in the format of its type, also if the program
   names the other one. */
static int32_t set_metafile(VbaObject *value) {
    static const int16_t formats[] = {CF_METAFILEPICT, CF_ENHMETAFILE};
    for (size_t i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        void *data;
        int32_t error = ui_picture_data(&data, value, formats[i]);
        if (error == 461) continue;
        if (error) return error;
        error = write_clipboard((UINT)formats[i], data);
        if (!error) return 0;
        if (formats[i] == CF_ENHMETAFILE) {
            DeleteEnhMetaFile(data);
        } else {
            METAFILEPICT *picture = GlobalLock(data);
            if (picture) {
                DeleteMetaFile(picture->hMF);
                GlobalUnlock(data);
            }
            GlobalFree(data);
        }
        return error;
    }
    return 461;
}

/* The metafile format that was put on the clipboard first, or 0. Windows adds the
   other one after it. */
static UINT first_metafile(void) {
    UINT format = 0;
    while ((format = EnumClipboardFormats(format))) {
        if (format == CF_METAFILEPICT || format == CF_ENHMETAFILE) break;
    }
    return format;
}

/* An empty picture stands for missing data. The default format prefers
   bitmaps, then metafiles, then palettes. */
static int32_t get_picture(VbaUiPicture *out, UINT format) {
    if (!format || format == CF_BITMAP || format == CF_DIB) {
        HBITMAP bitmap = GetClipboardData(CF_BITMAP);
        if (bitmap) return read_bitmap(out, bitmap);
        if (format) return 0;
        format = first_metafile();
        if (!format) format = CF_PALETTE;
    }
    HANDLE data = GetClipboardData(format);
    if (!data) return 0;
    if (format == CF_PALETTE) {
        HPALETTE copy = ui_palette_copy(data);
        if (!copy) return 7;
        return ui_palette_picture(out, copy);
    }
    return ui_metafile_copy(out, data, (int16_t)format);
}

static int32_t set_picture(VbaObject *value, int16_t format) {
    if (!value) return 91;
    if (format == 0 || format == CF_METAFILEPICT || format == CF_ENHMETAFILE) {
        int32_t status = set_metafile(value);
        if (status != 461) return status;
    }
    if (format != 0 && format != CF_BITMAP && format != CF_DIB) return 461;
    void *data;
    int32_t error = ui_picture_data(&data, value, format);
    if (error) return error;
    error = write_clipboard(format == CF_DIB ? CF_DIB : CF_BITMAP, data);
    if (error && format == CF_DIB) GlobalFree(data);
    if (error && format != CF_DIB) DeleteObject(data);
    return error;
}
#endif

int32_t vbv_native_vb_clipboard_clear_method(void *error, VbaObject *self, const VbaLocale *locale) {
    (void)error;
    (void)self;
    (void)locale;
#ifdef _WIN32
    if (!OpenClipboard(NULL)) return 521;
    BOOL cleared = EmptyClipboard();
    CloseClipboard();
    return cleared ? 0 : 521;
#else
    return 453;
#endif
}

int32_t vbv_native_vb_clipboard_getformat_method(
    void *error, int16_t *out, VbaObject *self, int16_t format, const VbaLocale *locale
) {
    (void)error;
    (void)out;
    (void)self;
    (void)format;
    (void)locale;
#ifdef _WIN32
    UINT id = clipboard_format(format);
    *out = id && IsClipboardFormatAvailable(id) ? -1 : 0;
    return 0;
#else
    return 453;
#endif
}

int32_t vbv_native_vb_clipboard_gettext_method(
    void *error, VbaString *out, VbaObject *self, int16_t format, const VbaLocale *locale
) {
    (void)error;
    (void)out;
    (void)self;
    (void)format;
    (void)locale;
#ifdef _WIN32
    UINT id;
    int32_t status = text_format(&id, format);
    if (status) return status;
    if (!OpenClipboard(NULL)) return 521;
    status = get_text(out, id);
    CloseClipboard();
    return status;
#else
    return 453;
#endif
}

int32_t vbv_native_vb_clipboard_settext_method(
    void *error, VbaObject *self, const VbaString *text, int16_t format, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)text;
    (void)format;
    (void)locale;
#ifdef _WIN32
    UINT id;
    int32_t status = text_format(&id, format);
    if (status) return status;
    return set_text(text, id);
#else
    return 453;
#endif
}

int32_t vbv_native_vb_clipboard_vambasreadpicture_method(
    void *error, VbaObject *self, VbaObject *picture, int16_t format, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)picture;
    (void)format;
    (void)locale;
#ifdef _WIN32
    switch (format) {
    case 0:
    case CF_BITMAP:
    case CF_DIB:
    case CF_METAFILEPICT:
    case CF_ENHMETAFILE:
    case CF_PALETTE:
        if (!OpenClipboard(NULL)) return 521;
        int32_t status = get_picture(vbvrt_native_state(picture), (UINT)format);
        CloseClipboard();
        return status;
    default:
        return 460;
    }
#else
    return 453;
#endif
}

int32_t vbv_native_vb_clipboard_setdata_method(
    void *error, VbaObject *self, VbaObject *value, int16_t format, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)value;
    (void)format;
    (void)locale;
#ifdef _WIN32
    return set_picture(value, format);
#else
    return 453;
#endif
}
