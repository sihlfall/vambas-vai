#ifdef _WIN32
#define COBJMACROS
#endif
#include "ui_ole.h"
#include "vb_dataobject_native.h"
#include "vb_stdpicture_native.h"
#include "ui_picture.h"
#include "../layer_02/internal.h"
#include "../layer_03/com_call.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <olectl.h>
#include <shlobj.h>
#include "collection_native.h"
#endif

/* The formats that a program can supply. */
enum {
    DATA_TEXT, DATA_UNICODE, DATA_RTF, DATA_BITMAP, DATA_DIB, DATA_PALETTE, DATA_METAFILE, DATA_ENHMETAFILE,
    DATA_FILES, DATA_COUNT,
};
static const int16_t data_formats[] = {1, 13, -16639, 2, 8, 9, 3, 14, 15};

static int is_picture(int index) {
    return index >= DATA_BITMAP && index <= DATA_ENHMETAFILE;
}

typedef struct {
    VbaVariant values[DATA_COUNT];
    unsigned formats;
    unsigned rendering;
    int ended; /* The drag that supplied the data is over. */
    VbaObject *shared; /* The object of OLEStartDrag, whose data the one of OLESetData shows. */
    VbaObject *request; /* The object of the current OLESetData. */
    VbaObject *files; /* The collection behind Files, if the program has used that. */
#ifdef _WIN32
    IDataObject *incoming;
#endif
} DataObject;

/* Where the data is that a program sees through an object. */
static DataObject *data_of(VbaObject *self) {
    DataObject *data = vbvrt_native_state(self);
    return data->shared ? vbvrt_native_state(data->shared) : data;
}

static int has_ended(VbaObject *self) {
    const DataObject *data = vbvrt_native_state(self);
    return data->ended;
}

static int format_index(int16_t format) {
    for (int i = 0; i < DATA_COUNT; i++) {
        if (data_formats[i] == format) return i;
    }
    return -1;
}

static void clear_values(DataObject *data) {
    data->formats = 0;
    for (int i = 0; i < DATA_COUNT; i++) {
        vbv_variant_clear(&data->values[i]);
    }
}

#ifdef _WIN32
static void release_incoming(VbaObject *self) {
    DataObject *data = vbvrt_native_state(self);
    IDataObject *incoming = data->incoming;
    data->incoming = NULL;
    vbvrt_object_set_vb6_word(self, NULL);
    if (incoming) IDataObject_Release(incoming);
}

void ui_ole_end_data(VbaObject *self) {
    self = vbvrt_object_owner(self);
    DataObject *data = vbvrt_native_state(self);
    data->ended = 1;
    release_incoming(self);
}
#endif

static void data_dispose(VbaObject *self) {
    DataObject *data = vbvrt_native_state(self);
    clear_values(data);
    vbv_object_clear(&data->files);
    vbv_object_clear(&data->shared);
    vbv_object_clear(&data->request);
#ifdef _WIN32
    release_incoming(self);
#endif
}

const VbaNativeState vbv_native_vb_dataobject_state = {
    .size = sizeof(DataObject), .align = _Alignof(DataObject), .dispose = data_dispose,
};

#ifdef _WIN32
/* The object of a request is of no use after it. */
static void end_request(DataObject *data) {
    if (!data->request) return;
    DataObject *request = vbvrt_native_state(data->request);
    request->ended = 1;
    vbv_object_clear(&request->shared);
    vbv_object_clear(&data->request);
}

/* Asks the program for a format that it has only announced. */
static int32_t request_value(void *error, VbaObject *self, int index, const VbaLocale *locale) {
    DataObject *data = vbvrt_native_state(self);
    unsigned flag = 1u << index;
    if (data->rendering & flag) return 425;
    data->rendering |= flag;
    int16_t format = data_formats[index];
    void *args[] = {&format};
    VbaObject *outer = data->request; /* A handler can cause another request. */
    data->request = NULL;
    int32_t status = vbv_raise_event(error, self, VBN_VB_DATAOBJECT_VAMBASREQUEST, args, locale);
    end_request(data);
    data->request = outer;
    data->rendering &= ~flag;
    return status;
}

/* The value for the target of a drag. */
static int32_t data_value(
    void *error, VbaVariant *out, VbaObject *self, int index, const VbaLocale *locale
) {
    DataObject *data = vbvrt_native_state(self);
    if (!(data->formats & 1u << index)) return 425;
    if (data->values[index].vt == V_EMPTY) {
        int32_t status = request_value(error, self, index, locale);
        if (status) return status;
        if (data->values[index].vt == V_EMPTY) return 676;
    }
    return vbv_variant_load(out, &data->values[index]);
}
#endif

/* Makes this the object of a request for data of source. */
int32_t vbv_native_vb_dataobject_vambasshare_method(
    void *error, VbaObject *self, VbaObject *source, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    source = vbvrt_object_owner(source);
    DataObject *data = vbvrt_native_state(self);
    DataObject *original = vbvrt_native_state(source);
    int32_t status = vbv_object_store(&data->shared, source);
    if (status) return status;
    return vbv_object_store(&original->request, self);
}

int32_t vbv_native_vb_dataobject_vambasclear_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    if (has_ended(self)) return 425;
    DataObject *data = data_of(self);
#ifdef _WIN32
    if (data->incoming) return 425;
#endif
    clear_values(data);
    return 0;
}

/* The format of a picture that a program supplies without one. */
static int32_t picture_format(int16_t *out, VbaObject *picture) {
    *out = data_formats[DATA_DIB];
#ifdef _WIN32
    static const int formats[] = {DATA_DIB, DATA_METAFILE, DATA_ENHMETAFILE};
    for (size_t i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        int16_t format = data_formats[formats[i]];
        int32_t status = ui_picture_data(NULL, picture, format);
        if (status == 461) continue;
        *out = format;
        return status;
    }
    return 461;
#else
    (void)picture;
    return 0;
#endif
}

int32_t vbv_native_vb_dataobject_vambassetdata_method(
    void *error, VbaObject *self, VbaVariant *value, int16_t format, int16_t deferred,
    const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    if (has_ended(self)) return 425;
    DataObject *data = data_of(self);
#ifdef _WIN32
    if (data->incoming) return 425;
#endif
    int is_object = !deferred && (value->vt == V_DISPATCH || value->vt == V_UNKNOWN);
    if (is_object && !format) {
        int32_t status = picture_format(&format, value->value.pointer);
        if (status) return status;
    }
    int index = format_index(format);
    if (index < 0) return format < 0 ? 460 : 461;
    VbaVariant next = {0};
    if (is_object) {
        if (index == DATA_RTF) return 460;
        if (!is_picture(index)) return 461;
        int32_t status = 0;
#ifdef _WIN32
        status = ui_picture_data(NULL, value->value.pointer, format);
        if (status) return status;
#endif
        status = vbv_variant_load(&next, value);
        if (status) return status;
    } else if (!deferred) {
        int is_bytes = value->vt == (V_ARRAY | V_UI1);
        if (format == 15 && !is_bytes) return 5;
        if (index > DATA_RTF) return 461;
        int32_t status = vbv_variant_load(&next, value);
        if (status) return status;
        if (index == DATA_UNICODE && !is_bytes) {
            vbv_variant_clear(&next);
            return 675;
        }
        if (next.vt != V_BSTR && !(is_bytes && index != DATA_TEXT)) {
            vbv_variant_clear(&next);
            return 13;
        }
        if (is_bytes) {
            const VbaArray *array = next.value.pointer;
            if (!array || array->dimensions != 1) {
                vbv_variant_clear(&next);
                return 13;
            }
        }
    }
    vbv_variant_clear(&data->values[index]);
    data->values[index] = next;
    data->formats |= 1u << index;
    return 0;
}

#ifdef _WIN32

/* The one request that VB6 makes for a format, in GetFormat and in GetData:
   llvm/audits/data-object/2026-12-25-vb6-wine. Registered formats are negative
   Integers. */
static FORMATETC format_request(int16_t format) {
    CLIPFORMAT id = format == data_formats[DATA_RTF] ?
        (CLIPFORMAT)RegisterClipboardFormatW(L"Rich Text Format") :
        (CLIPFORMAT)format;
    DWORD medium = TYMED_HGLOBAL;
    if (id == CF_BITMAP || id == CF_PALETTE) {
        medium = TYMED_GDI;
    } else if (id == CF_METAFILEPICT) {
        medium = TYMED_MFPICT;
    } else if (id == CF_ENHMETAFILE) {
        medium = TYMED_ENHMF;
    }
    return (FORMATETC){
        .cfFormat = id, .dwAspect = DVASPECT_CONTENT, .lindex = -1, .tymed = medium,
    };
}

static int32_t add_drop_path(
    void *error, VbaObject *paths, const void *text, SIZE_T length, int wide, const VbaLocale *locale
) {
    if (length > INT_MAX) return 425;
    int count = (int)length;
    if (!wide) {
        count = MultiByteToWideChar(CP_ACP, 0, text, (int)length, NULL, 0);
        if (!count) return 425;
    }
    uint16_t *name = vbvrt_bstr_alloc(wide ? text : NULL, (uint32_t)count);
    if (!name) return 7;
    if (!wide && !MultiByteToWideChar(CP_ACP, 0, text, (int)length, (WCHAR *)name, count)) {
        vbvrt_string_drop((VbaString){.data = name});
        return 425;
    }
    VbaVariant path = {.vt = V_BSTR, .value.pointer = name};
    VbaVariant missing = {.vt = V_ERROR, .value.error = (int32_t)0x80020004};
    int32_t status = vbv_native_collection_add_method(error, paths, &path, &missing, &missing, &missing, locale);
    vbv_variant_clear(&path);
    return status;
}

/* Shell Clipboard Formats: CF_HDROP carries a DROPFILES header followed by
   a NUL-terminated list of NUL-terminated paths. Bound reads by the medium. */
static int32_t read_drop_paths(
    void *error, VbaObject *paths, const uint8_t *bytes, SIZE_T size, const VbaLocale *locale
) {
    if (size < sizeof(DROPFILES)) return 425;
    const DROPFILES *header = (const DROPFILES *)bytes;
    SIZE_T start = header->pFiles;
    SIZE_T width = header->fWide ? sizeof(uint16_t) : 1;
    if (start < sizeof(*header) || start > size || start % width) return 425;
    SIZE_T remaining = (size - start) / width;
    const uint8_t *text = bytes + start;
    while (remaining) {
        const uint16_t *wide = (const uint16_t *)text;
        SIZE_T length = 0;
        while (length < remaining && (header->fWide ? wide[length] : text[length])) length++;
        if (length == remaining) return 425;
        if (!length) return 0;
        int32_t status = add_drop_path(error, paths, text, length, header->fWide, locale);
        if (status) return status;
        text += (length + 1) * width;
        remaining -= length + 1;
    }
    return 425;
}

static FORMATETC format_etc(int index) {
    return format_request(data_formats[index]);
}

static int formats_index(CLIPFORMAT format) {
    if (!format) return -1;
    for (int i = 0; i < DATA_COUNT; i++) {
        if (format == format_etc(i).cfFormat) return i;
    }
    return -1;
}

/* Text and RTF become a String, other formats a Byte array of the whole block
   that starts at 1. */
static int32_t read_medium(VbaVariant *out, const STGMEDIUM *medium, int is_text) {
    SIZE_T size = GlobalSize(medium->hGlobal);
    const void *bytes = GlobalLock(medium->hGlobal);
    if (!bytes || size > INT_MAX) {
        if (bytes) GlobalUnlock(medium->hGlobal);
        return 425;
    }
    int32_t status = 0;
    if (!is_text) {
        VbaArray *array;
        VbaArrayBound bound = {.count = (uint32_t)size, .lower = 1};
        status = vbvrt_array_create(&array, V_UI1, 1, &bound);
        if (!status) {
            memcpy(array->data, bytes, size);
            *out = (VbaVariant){.vt = V_ARRAY | V_UI1, .value.pointer = array};
        }
    } else {
        const char *ansi = bytes;
        const char *nul = memchr(ansi, 0, size);
        int length = nul ? (int)(nul - ansi) : (int)size;
        int count = MultiByteToWideChar(CP_ACP, 0, ansi, length, NULL, 0);
        if (!count && length) {
            status = 425;
        } else {
            uint16_t *text = vbvrt_bstr_alloc(NULL, (uint32_t)count);
            if (!text && count) {
                status = 7;
            } else if (count && !MultiByteToWideChar(CP_ACP, 0, ansi, length, (WCHAR *)text, count)) {
                vbvrt_string_drop((VbaString){.data = text});
                status = 425;
            } else {
                *out = (VbaVariant){.vt = V_BSTR, .value.pointer = text};
            }
        }
    }
    GlobalUnlock(medium->hGlobal);
    return status;
}

/* What GetData of an exported object returns if OLESetData supplied nothing:
   error 676 as an Automation error code. */
#define DATA_NOT_SUPPLIED ((HRESULT)0x800A02A4)

static HRESULT make_medium(STGMEDIUM *out, const VbaVariant *value, int index) {
    if (is_picture(index)) {
        void *data;
        int32_t error = ui_picture_data(&data, value->value.pointer, data_formats[index]);
        if (error) return error == 7 ? E_OUTOFMEMORY : DV_E_FORMATETC;
        *out = (STGMEDIUM){.tymed = format_etc(index).tymed};
        if (index == DATA_DIB || index == DATA_METAFILE) {
            out->hGlobal = data;
        } else if (index == DATA_ENHMETAFILE) {
            out->hEnhMetaFile = data;
        } else {
            out->hBitmap = data; /* Or a palette, which has no member of its own. */
        }
        return S_OK;
    }
    const void *bytes = NULL;
    const WCHAR *text = NULL;
    SIZE_T size = 0;
    int count = 0, converted = 0;
    SIZE_T tail = 0;
    if (value->vt == (V_ARRAY | V_UI1)) {
        VbaArray *array = value->value.pointer;
        if (!array || array->dimensions != 1) return DV_E_FORMATETC;
        size = array->bounds[0].count;
        bytes = array->data;
        if (index == DATA_UNICODE) {
            const uint8_t *text = bytes;
            if (size % sizeof(uint16_t)) return DV_E_FORMATETC;
            if (!size || text[size - 2] || text[size - 1]) tail = sizeof(uint16_t);
        }
    } else {
        text = value->value.pointer;
        uint32_t length = vbvrt_bstr_len(value->value.pointer);
        if (length > INT_MAX) return E_OUTOFMEMORY;
        count = (int)length;
        converted = WideCharToMultiByte(CP_ACP, 0, text, count, NULL, 0, NULL, NULL);
        if (!converted && count) return DV_E_FORMATETC;
        size = (SIZE_T)converted;
        tail = 1;
    }
    if (tail > SIZE_MAX - size) return E_OUTOFMEMORY;
    SIZE_T capacity = size + tail;
    HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, capacity ? capacity : 1);
    if (!handle) return E_OUTOFMEMORY;
    void *destination = GlobalLock(handle);
    if (!destination) {
        GlobalFree(handle);
        return E_OUTOFMEMORY;
    }
    HRESULT hr = S_OK;
    if (bytes && size) {
        memcpy(destination, bytes, size);
    } else if (
        converted && !WideCharToMultiByte(CP_ACP, 0, text, count, destination, converted, NULL, NULL)
    ) {
        hr = DV_E_FORMATETC;
    }
    GlobalUnlock(handle);
    if (FAILED(hr)) {
        GlobalFree(handle);
        return hr;
    }
    *out = (STGMEDIUM){.tymed = TYMED_HGLOBAL, .hGlobal = handle};
    return S_OK;
}

static int32_t file_count(void *error, int32_t *out, const DataObject *data, const VbaLocale *locale) {
    *out = 0;
    return data->files ? vbv_native_collection_count_get(error, out, data->files, locale) : 0;
}

/* The names of all files, each with its NUL. Without out, only their length. */
static int32_t copy_file_names(
    void *error, uint16_t *out, SIZE_T *units, VbaObject *files, int32_t count, const VbaLocale *locale
) {
    *units = 0;
    for (int32_t i = 1; i <= count; i++) {
        VbaVariant index = {.vt = V_I4, .value.i4 = i};
        VbaVariant name = {0};
        int32_t status = vbv_native_collection_item_get(error, &name, files, &index, locale);
        if (status) return status;
        uint32_t length = vbvrt_bstr_len(name.value.pointer);
        if (out && length) memcpy(out + *units, name.value.pointer, length * sizeof(*out));
        vbv_variant_clear(&name);
        *units += length + 1;
    }
    return 0;
}

/* CF_HDROP with the names in Files. OLESetData can add them when it is asked. */
static int32_t files_medium(void *error, STGMEDIUM *out, VbaObject *self) {
    DataObject *data = vbvrt_native_state(self);
    const VbaLocale *locale = vbvrt_com_call_locale();
    int32_t count;
    int32_t status = file_count(error, &count, data, locale);
    if (status) return status;
    if (!count) {
        status = request_value(error, self, DATA_FILES, locale);
        if (!status) status = file_count(error, &count, data, locale);
        if (status) return status;
        if (!count) return 676;
    }
    SIZE_T units;
    status = copy_file_names(error, NULL, &units, data->files, count, locale);
    if (status) return status;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + (units + 1) * sizeof(uint16_t));
    if (!memory) return 7;
    DROPFILES *header = GlobalLock(memory);
    if (!header) {
        GlobalFree(memory);
        return 7;
    }
    *header = (DROPFILES){.pFiles = sizeof(*header), .fWide = TRUE};
    status = copy_file_names(error, (uint16_t *)(header + 1), &units, data->files, count, locale);
    GlobalUnlock(memory);
    if (status) {
        GlobalFree(memory);
        return status;
    }
    *out = (STGMEDIUM){.tymed = TYMED_HGLOBAL, .hGlobal = memory};
    return 0;
}

typedef struct {
    IDataObject iface;
    ULONG refs;
    VbaObject *owner;
} ExportedData;

static HRESULT STDMETHODCALLTYPE exported_query(IDataObject *self, REFIID iid, void **out);
static ULONG STDMETHODCALLTYPE exported_retain(IDataObject *self) {
    ExportedData *data = (ExportedData *)self;
    return ++data->refs;
}

static HRESULT STDMETHODCALLTYPE exported_query(IDataObject *self, REFIID iid, void **out) {
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDataObject)) return E_NOINTERFACE;
    exported_retain(self);
    *out = self;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE exported_release(IDataObject *self) {
    ExportedData *data = (ExportedData *)self;
    ULONG refs = --data->refs;
    if (!refs) {
        vbv_object_clear(&data->owner);
        free(data);
    }
    return refs;
}

static HRESULT STDMETHODCALLTYPE exported_has(IDataObject *self, FORMATETC *format) {
    DataObject *data = vbvrt_native_state(((ExportedData *)self)->owner);
    if (format->lindex != -1) return DV_E_LINDEX;
    if (format->dwAspect != DVASPECT_CONTENT) return DV_E_DVASPECT;
    int index = formats_index(format->cfFormat);
    if (index < 0 || !(data->formats & (1u << index))) return DV_E_FORMATETC;
    return format->tymed & format_etc(index).tymed ? S_OK : DV_E_TYMED;
}

static HRESULT STDMETHODCALLTYPE exported_get(IDataObject *self, FORMATETC *format, STGMEDIUM *out) {
    HRESULT hr = exported_has(self, format);
    if (FAILED(hr)) return hr;
    int index = formats_index(format->cfFormat);
    VbaObject *owner = ((ExportedData *)self)->owner;
    VbaVariant value = {0};
    int32_t error[4] = {0};
    int32_t status;
    if (index == DATA_FILES) {
        status = files_medium(error, out, owner);
        if (status == 676) return DATA_NOT_SUPPLIED;
        return !status ? S_OK : status == 7 ? E_OUTOFMEMORY : DV_E_FORMATETC;
    }
    status = data_value(error, &value, owner, index, vbvrt_com_call_locale());
    if (status == 676) return DATA_NOT_SUPPLIED;
    if (status) return status == 7 ? E_OUTOFMEMORY : DV_E_FORMATETC;
    hr = make_medium(out, &value, index);
    vbv_variant_clear(&value);
    return hr;
}

static HRESULT STDMETHODCALLTYPE exported_here(IDataObject *self, FORMATETC *format, STGMEDIUM *out) {
    (void)self;
    (void)format;
    (void)out;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE exported_canonical(IDataObject *self, FORMATETC *in, FORMATETC *out) {
    (void)self;
    (void)in;
    out->ptd = NULL;
    return DATA_S_SAMEFORMATETC;
}

static HRESULT STDMETHODCALLTYPE exported_set(IDataObject *self, FORMATETC *f, STGMEDIUM *value, BOOL take) {
    (void)self;
    (void)f;
    (void)value;
    (void)take;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE exported_enum(IDataObject *self, DWORD direction, IEnumFORMATETC **out) {
    *out = NULL;
    if (direction != DATADIR_GET) return E_NOTIMPL;
    DataObject *data = vbvrt_native_state(((ExportedData *)self)->owner);
    FORMATETC formats[DATA_COUNT];
    UINT count = 0;
    for (int i = 0; i < DATA_COUNT; i++) {
        if (data->formats & (1u << i)) formats[count++] = format_etc(i);
    }
    static HMODULE shell;
    if (!shell) shell = LoadLibraryW(L"shell32.dll");
    if (!shell) return E_NOTIMPL;
    typedef HRESULT (WINAPI *EnumFormats)(UINT, const FORMATETC *, IEnumFORMATETC **);
    EnumFormats enumerate = (EnumFormats)(void *)GetProcAddress(shell, "SHCreateStdEnumFmtEtc");
    return enumerate ? enumerate(count, formats, out) : E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE exported_advise(
    IDataObject *self, FORMATETC *format, DWORD flags, IAdviseSink *sink, DWORD *connection
) {
    (void)self;
    (void)format;
    (void)flags;
    (void)sink;
    (void)connection;
    return OLE_E_ADVISENOTSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE exported_unadvise(IDataObject *self, DWORD connection) {
    (void)self;
    (void)connection;
    return OLE_E_ADVISENOTSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE exported_enum_advise(IDataObject *self, IEnumSTATDATA **out) {
    (void)self;
    *out = NULL;
    return OLE_E_ADVISENOTSUPPORTED;
}

static IDataObjectVtbl exported_vtable = {
    .QueryInterface = exported_query, .AddRef = exported_retain, .Release = exported_release,
    .GetData = exported_get, .GetDataHere = exported_here, .QueryGetData = exported_has,
    .GetCanonicalFormatEtc = exported_canonical, .SetData = exported_set, .EnumFormatEtc = exported_enum,
    .DAdvise = exported_advise, .DUnadvise = exported_unadvise, .EnumDAdvise = exported_enum_advise,
};

int32_t ui_ole_export_data(void **out, VbaObject *self) {
    DataObject *data = vbvrt_native_state(self);
    if (data->incoming) {
        IDataObject_AddRef(data->incoming);
        *out = data->incoming;
        return 0;
    }
    ExportedData *exported = malloc(sizeof(*exported));
    if (!exported) return 7;
    vbv_object_retain(self);
    *exported = (ExportedData){.iface = {&exported_vtable}, .refs = 1, .owner = self};
    *out = &exported->iface;
    return 0;
}

#endif

int32_t vbv_native_vb_dataobject_vambasreadfiles_method(
    void *error, VbaObject *self, VbaObject *paths, const VbaLocale *locale
) {
    DataObject *data = vbvrt_native_state(self);
#ifdef _WIN32
    if (!data->incoming) return vbv_object_store(&data->files, paths);
    FORMATETC request = format_request(CF_HDROP);
    if (IDataObject_QueryGetData(data->incoming, &request) != S_OK) return 0;
    STGMEDIUM medium = {0};
    HRESULT hr = IDataObject_GetData(data->incoming, &request, &medium);
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 425;
    int32_t status = 425;
    if (medium.tymed == TYMED_HGLOBAL) {
        SIZE_T size = GlobalSize(medium.hGlobal);
        const uint8_t *bytes = GlobalLock(medium.hGlobal);
        if (bytes) {
            status = read_drop_paths(error, paths, bytes, size, locale);
            GlobalUnlock(medium.hGlobal);
        }
    }
    ReleaseStgMedium(&medium);
    return status;
#else
    (void)error;
    (void)locale;
    return vbv_object_store(&data->files, paths);
#endif
}

int ui_ole_has_data(VbaObject *self) {
    const DataObject *data = vbvrt_native_state(self);
#ifdef _WIN32
    if (data->incoming) return 1;
#endif
    return data->formats != 0;
}

int32_t vbv_native_vb_dataobject_vambasadopt_method(
    void *error, VbaObject *self, intptr_t handle, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    if (!handle) return 5;
    DataObject *data = vbvrt_native_state(self);
    if (data->incoming || data->formats || data->ended) return 5;
    IDataObject *incoming = (IDataObject *)handle;
    IDataObject_AddRef(incoming);
    data->incoming = incoming;
    vbvrt_object_set_vb6_word(self, incoming);
    return 0;
#else
    (void)self;
    (void)handle;
    return 453;
#endif
}

int32_t vbv_native_vb_dataobject_getformat_method(
    void *error, int16_t *out, VbaObject *self, int16_t format, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    if (has_ended(self)) return 425;
    DataObject *data = data_of(self);
    int index = format_index(format);
    int present = index >= 0 && (data->formats & (1u << index));
#ifdef _WIN32
    if (data->incoming) {
        FORMATETC request = format_request(format);
        present = IDataObject_QueryGetData(data->incoming, &request) == S_OK;
    }
#endif
    *out = present ? -1 : 0;
    return 0;
}

#ifdef _WIN32
/* Fetches the data of an incoming drag. The caller releases the medium. */
static int32_t request_data(STGMEDIUM *out, IDataObject *incoming, int16_t format) {
    FORMATETC request = format_request(format);
    if (IDataObject_QueryGetData(incoming, &request) != S_OK) return 461;
    STGMEDIUM medium = {0};
    HRESULT hr = IDataObject_GetData(incoming, &request, &medium);
    if (hr == DATA_NOT_SUPPLIED) return 676;
    if (FAILED(hr)) return hr == E_OUTOFMEMORY ? 7 : 425;
    if (medium.tymed != request.tymed) {
        ReleaseStgMedium(&medium);
        return 425;
    }
    *out = medium;
    return 0;
}

static int32_t bitmap_file_new(uint8_t **out, SIZE_T info, SIZE_T pixels) {
    if (info > MAXDWORD - sizeof(BITMAPFILEHEADER) - pixels) return 7;
    BITMAPFILEHEADER header = {.bfType = 0x4d42};
    header.bfOffBits = (DWORD)(sizeof(header) + info);
    header.bfSize = (DWORD)(header.bfOffBits + pixels);
    uint8_t *file = malloc(header.bfSize);
    if (!file) return 7;
    memcpy(file, &header, sizeof(header));
    *out = file;
    return 0;
}

/* The content of a BMP file with the pixels of a bitmap. */
static int32_t bitmap_file(uint8_t **out, SIZE_T *size, HBITMAP bitmap) {
    BITMAP object;
    if (!GetObjectW(bitmap, sizeof(object), &object) || object.bmWidth <= 0 || object.bmHeight <= 0) return 481;
    BITMAPINFOHEADER info = {
        .biSize = sizeof(info), .biWidth = object.bmWidth, .biHeight = object.bmHeight,
        .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB,
    };
    uint64_t pixels = (uint64_t)object.bmWidth * (uint64_t)object.bmHeight * 4;
    if (pixels > INT_MAX) return 7;
    uint8_t *file;
    int32_t error = bitmap_file_new(&file, sizeof(info), (SIZE_T)pixels);
    if (error) return error;
    uint8_t *start = file + sizeof(BITMAPFILEHEADER);
    memcpy(start, &info, sizeof(info));
    HDC dc = GetDC(NULL);
    int rows = GetDIBits(
        dc, bitmap, 0, (UINT)object.bmHeight, start + sizeof(info), (BITMAPINFO *)&info, DIB_RGB_COLORS
    );
    ReleaseDC(NULL, dc);
    if (rows != object.bmHeight) {
        free(file);
        return 481;
    }
    *out = file;
    *size = sizeof(BITMAPFILEHEADER) + sizeof(info) + (SIZE_T)pixels;
    return 0;
}

/* CF_DIB is the content of a BMP file without its file header. */
static int32_t dib_file(uint8_t **out, SIZE_T *size, HGLOBAL memory) {
    SIZE_T available = GlobalSize(memory);
    const uint8_t *dib = GlobalLock(memory);
    if (!dib) return 425;
    int32_t error = 481;
    BITMAPINFOHEADER info;
    if (available >= sizeof(info)) {
        memcpy(&info, dib, sizeof(info));
        uint64_t before = info.biSize;
        if (info.biSize == sizeof(info) && info.biCompression == BI_BITFIELDS) before += 3 * sizeof(DWORD);
        uint64_t colors = info.biClrUsed;
        if (!colors && info.biBitCount <= 8) colors = 1u << info.biBitCount;
        before += colors * sizeof(RGBQUAD);
        if (info.biSize >= sizeof(info) && before <= available) {
            uint8_t *file;
            error = bitmap_file_new(&file, (SIZE_T)before, available - (SIZE_T)before);
            if (!error) {
                memcpy(file + sizeof(BITMAPFILEHEADER), dib, available);
                *out = file;
                *size = sizeof(BITMAPFILEHEADER) + available;
            }
        }
    }
    GlobalUnlock(memory);
    return error;
}
#endif

#ifdef _WIN32
/* The palette that a source offers with a bitmap, or NULL. */
static void read_palette(VbaUiPicture *out, IDataObject *incoming) {
    STGMEDIUM medium;
    if (request_data(&medium, incoming, CF_PALETTE)) return;
    out->palette = ui_palette_copy(medium.hBitmap);
    out->owns_palette = out->palette != NULL;
    ReleaseStgMedium(&medium);
}
#endif

int32_t vbv_native_vb_dataobject_vambasrequiredata_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return has_ended(self) ? 425 : 0;
}

int32_t vbv_native_vb_dataobject_vambasreadpicture_method(
    void *error, VbaObject *self, VbaObject *picture, int16_t format, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    DataObject *data = vbvrt_native_state(self);
    if (data->ended) return 425;
#ifdef _WIN32
    if (!data->incoming) return 425;
    VbaUiPicture *out = vbvrt_native_state(vbvrt_object_owner(picture));
    IDataObject *incoming = data->incoming;
    STGMEDIUM medium;
    int32_t status = request_data(&medium, incoming, format);
    if (status) return status;
    if (format == CF_PALETTE) {
        void *palette = ui_palette_copy(medium.hBitmap);
        ReleaseStgMedium(&medium);
        return ui_palette_picture(out, palette);
    }
    if (format == CF_METAFILEPICT || format == CF_ENHMETAFILE) {
        void *data = format == CF_METAFILEPICT ? medium.hMetaFilePict : (void *)medium.hEnhMetaFile;
        status = ui_metafile_copy(out, data, format);
        ReleaseStgMedium(&medium);
        return status;
    }
    uint8_t *file = NULL;
    SIZE_T size = 0;
    status = format == CF_BITMAP ?
        bitmap_file(&file, &size, medium.hBitmap) :
        dib_file(&file, &size, medium.hGlobal);
    ReleaseStgMedium(&medium);
    if (status) return status;
    status = ui_picture_read(out, file, size, NULL);
    free(file);
    if (!status && format == CF_BITMAP) read_palette(out, incoming);
    return status;
#else
    (void)picture;
    (void)format;
    return 461;
#endif
}

/* An object that a program fills for a drag of its own only answers GetFormat. */
int32_t vbv_native_vb_dataobject_vambasreaddata_method(
    void *error, VbaVariant *out, VbaObject *self, int16_t format, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    DataObject *data = vbvrt_native_state(self);
    if (data->ended || !data->incoming) return 425;
    if (format == CF_HDROP) return 5;
    STGMEDIUM medium;
    int32_t status = request_data(&medium, data->incoming, format);
    if (status) return status;
    status = medium.tymed == TYMED_HGLOBAL ?
        read_medium(out, &medium, format == CF_TEXT || format == data_formats[DATA_RTF]) :
        461;
    ReleaseStgMedium(&medium);
    return status;
#else
    (void)out;
    (void)self;
    (void)format;
    return 425;
#endif
}

/* The drag that this object supplied is over. A target that still holds the
   exported IDataObject can go on reading the data. */
int32_t vbv_native_vb_dataobject_vambasend_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    DataObject *data = vbvrt_native_state(self);
    data->ended = 1;
    return 0;
}
