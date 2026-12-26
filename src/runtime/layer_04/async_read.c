#define COBJMACROS
#include "vb_asyncproperty_native.h"
#include "vb_asyncreader_native.h"
#include "../layer_02/internal.h"

typedef struct {
    VbaString name, status_text;
    VbaVariant value;
    int32_t kind, bytes_read, bytes_max, status_code, value_error;
} AsyncProperty;

static void property_dispose(VbaObject *self) {
    AsyncProperty *property = vbvrt_native_state(self);
    vbvrt_string_drop(property->name);
    vbvrt_string_drop(property->status_text);
    vbv_variant_clear(&property->value);
}

const VbaNativeState vbv_native_vb_asyncproperty_state = {
    .size = sizeof(AsyncProperty), .align = _Alignof(AsyncProperty), .dispose = property_dispose,
};

int32_t vbv_native_vb_asyncproperty_asynctype_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    AsyncProperty *property = vbvrt_native_state(self);
    *out = property->kind;
    return 0;
}

int32_t vbv_native_vb_asyncproperty_propertyname_get(
    void *error, VbaString *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    AsyncProperty *property = vbvrt_native_state(self);
    return vbvrt_string_copy_construct(out, &property->name);
}

int32_t vbv_native_vb_asyncproperty_bytesread_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    AsyncProperty *property = vbvrt_native_state(self);
    *out = property->bytes_read;
    return 0;
}

int32_t vbv_native_vb_asyncproperty_bytesmax_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    AsyncProperty *property = vbvrt_native_state(self);
    *out = property->bytes_max;
    return 0;
}

int32_t vbv_native_vb_asyncproperty_statuscode_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    AsyncProperty *property = vbvrt_native_state(self);
    *out = property->status_code;
    return 0;
}

int32_t vbv_native_vb_asyncproperty_status_get(
    void *error, VbaString *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    AsyncProperty *property = vbvrt_native_state(self);
    return vbvrt_string_copy_construct(out, &property->status_text);
}

int32_t vbv_native_vb_asyncproperty_value_get(
    void *error, VbaVariant *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    AsyncProperty *property = vbvrt_native_state(self);
    if (property->value_error) return property->value_error;
    return vbv_variant_load(out, &property->value);
}

#ifdef _WIN32
#include "../layer_03/com_call.h"
#include "../layer_03/events.h"
#include <olectl.h>
#include <urlmon.h>
#include <stdlib.h>
#include <string.h>

/* VB6 reports this Err.Number for invalid AsyncRead parameters and for an
   unmatched CancelAsyncRead name. The description uses E_INVALIDARG. */
#define ASYNC_INVALID_PARAMETER INT32_C(-2147024882)

enum { ASYNC_PICTURE = 0, ASYNC_FILE = 1, ASYNC_BYTES = 2, ASYNC_SYNCHRONOUS = 1 };

typedef struct AsyncRead AsyncRead;
typedef struct {
    AsyncRead *pending;
} AsyncReader;

struct AsyncRead {
    IBindStatusCallback callback;
    ULONG references;
    AsyncRead *next;
    VbaObject *reader; /* Borrowed while the reader owns a list entry. */
    VbaObject *result;
    IBinding *binding;
    uint8_t *bytes;
    uint32_t size, capacity;
    DWORD options;
    int32_t event_error;
    int starting;
    int stopped;
};

typedef HRESULT (WINAPI *CreateMoniker)(IMoniker *, LPCWSTR, IMoniker **);
typedef HRESULT (WINAPI *CreateBindContext)(DWORD, IBindStatusCallback *, IEnumFORMATETC *, IBindCtx **);

static INIT_ONCE urlmon_once = INIT_ONCE_STATIC_INIT;
static CreateMoniker create_moniker;
static CreateBindContext create_bind_context;

static BOOL CALLBACK load_urlmon(PINIT_ONCE once, PVOID parameter, PVOID *context) {
    (void)once;
    (void)parameter;
    (void)context;
    HMODULE module = LoadLibraryW(L"urlmon.dll");
    if (!module) return FALSE;

    CreateMoniker moniker = (CreateMoniker)(void *)GetProcAddress(module, "CreateURLMoniker");
    CreateBindContext bind = (CreateBindContext)(void *)GetProcAddress(module, "CreateAsyncBindCtx");
    if (!moniker || !bind) {
        FreeLibrary(module);
        return FALSE;
    }
    create_moniker = moniker;
    create_bind_context = bind;
    return TRUE;
}

static AsyncProperty *read_property(AsyncRead *read) {
    return vbvrt_native_state(read->result);
}

static ULONG STDMETHODCALLTYPE read_add_ref(IBindStatusCallback *callback) {
    AsyncRead *read = (AsyncRead *)callback;
    return ++read->references;
}

static ULONG STDMETHODCALLTYPE read_release(IBindStatusCallback *callback) {
    AsyncRead *read = (AsyncRead *)callback;
    ULONG remaining = --read->references;
    if (!remaining) {
        vbv_object_clear(&read->result);
        free(read->bytes);
        free(read);
    }
    return remaining;
}

static HRESULT STDMETHODCALLTYPE read_query(
    IBindStatusCallback *callback, REFIID iid, void **out
) {
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IBindStatusCallback)) {
        *out = NULL;
        return E_NOINTERFACE;
    }
    read_add_ref(callback);
    *out = callback;
    return S_OK;
}

static AsyncRead *find_read(AsyncReader *reader, const VbaString *name) {
    uint32_t length = vbvrt_bstr_len(name->data);
    for (AsyncRead *read = reader->pending; read; read = read->next) {
        VbaString other = read_property(read)->name;
        if (length == vbvrt_bstr_len(other.data) &&
            (!length || CompareStringOrdinal(
                (LPCWSTR)name->data, (int)length, (LPCWSTR)other.data, (int)length, TRUE
            ) == CSTR_EQUAL)
        ) return read;
    }
    return NULL;
}

/* Callers retain their own reference across detachment and any COM calls. */
static void detach_read(AsyncRead *read) {
    if (!read->reader) return;
    AsyncReader *reader = vbvrt_native_state(read->reader);
    AsyncRead **link = &reader->pending;
    while (*link != read) link = &(*link)->next;
    *link = read->next;
    read->next = NULL;
    read->reader = NULL;
    read_release(&read->callback);
}

static void cancel_read(AsyncRead *read) {
    read_add_ref(&read->callback);
    detach_read(read);
    IBinding *binding = read->binding;
    read->binding = NULL;
    if (binding) {
        IBinding_Abort(binding);
        IBinding_Release(binding);
    }
    read_release(&read->callback);
}

static void reader_dispose(VbaObject *self) {
    AsyncReader *reader = vbvrt_native_state(self);
    while (reader->pending) cancel_read(reader->pending);
}

const VbaNativeState vbv_native_vb_asyncreader_state = {
    .size = sizeof(AsyncReader), .align = _Alignof(AsyncReader), .dispose = reader_dispose,
};

static int32_t notify_read(AsyncRead *read, VbaObject *reader, uint32_t event) {
    VbaObject *argument = read->result;
    vbv_object_retain(argument);
    void *arguments[] = {&argument};
    int32_t frame[4] = {0};
    int32_t status = vbv_raise_event(frame, reader, event, arguments, vbvrt_com_call_locale());
    vbv_object_clear(&argument);
    return status;
}

static HRESULT STDMETHODCALLTYPE read_start(
    IBindStatusCallback *callback, DWORD reserved, IBinding *binding
) {
    (void)reserved;
    AsyncRead *read = (AsyncRead *)callback;
    if (!read->reader) return E_ABORT;
    IBinding_AddRef(binding);
    read->binding = binding;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE read_priority(IBindStatusCallback *callback, LONG *priority) {
    (void)callback;
    (void)priority;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE read_low_resource(IBindStatusCallback *callback, DWORD reserved) {
    (void)callback;
    (void)reserved;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE read_progress(
    IBindStatusCallback *callback, ULONG bytes, ULONG maximum, ULONG code, LPCWSTR text
) {
    AsyncRead *read = (AsyncRead *)callback;
    if (!read->reader) return E_ABORT;
    if (bytes > INT32_MAX || maximum > INT32_MAX) return E_OUTOFMEMORY;

    VbaString status = {0};
    if (text && *text) {
        status.data = vbvrt_bstr_alloc((const uint16_t *)text, (uint32_t)wcslen(text));
        if (!status.data) return E_OUTOFMEMORY;
    }
    AsyncProperty *property = read_property(read);
    vbvrt_string_drop(property->status_text);
    property->status_text = status;
    property->bytes_read = (int32_t)bytes;
    property->bytes_max = (int32_t)maximum;
    property->status_code = (int32_t)code;

    /* The final progress event can read Value just like the completion event.
       URLMon may report END before its final OnDataAvailable callback. */
    if (code == BINDSTATUS_ENDDOWNLOADDATA) return S_OK;

    VbaObject *reader = read->reader;
    vbv_object_retain(reader);
    read_add_ref(callback);
    int32_t error = notify_read(read, reader, VBN_VB_ASYNCREADER_PROGRESS);
    vbv_object_clear(&reader);
    if (error) read->event_error = error;
    int active = read->reader != NULL;
    int starting = read->starting;
    read_release(callback);
    if (error && !starting) event_unhandled_error(error);
    return active && !error ? S_OK : E_ABORT;
}

static int32_t picture_value(VbaVariant *out, const uint8_t *data, uint32_t size) {
    if (!size) return 481;
    IStream *stream;
    HRESULT result = CreateStreamOnHGlobal(NULL, TRUE, &stream);
    if (FAILED(result)) return 7;

    ULONG written;
    result = IStream_Write(stream, data, size, &written);
    if (SUCCEEDED(result) && written != size) result = E_FAIL;
    if (SUCCEEDED(result)) result = IStream_Seek(stream, (LARGE_INTEGER){0}, STREAM_SEEK_SET, NULL);
    void *picture;
    if (SUCCEEDED(result)) result = OleLoadPicture(stream, (LONG)size, FALSE, &IID_IUnknown, &picture);
    IStream_Release(stream);
    if (FAILED(result)) return result == E_OUTOFMEMORY ? 7 : 481;
    *out = (VbaVariant){.vt = V_UNKNOWN, .value.pointer = picture};
    return 0;
}

static int32_t file_value(VbaVariant *out, const uint8_t *data, uint32_t size) {
    WCHAR directory[MAX_PATH], path[MAX_PATH];
    DWORD length = GetTempPathW(MAX_PATH, directory);
    if (!length || length >= MAX_PATH) return 75;
    if (!GetTempFileNameW(directory, L"VB", 0, path)) return 75;

    int32_t status = 75;
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD written;
        BOOL complete = !size || (WriteFile(file, data, size, &written, NULL) && written == size);
        if (CloseHandle(file) && complete) {
            uint16_t *name = vbvrt_bstr_alloc((const uint16_t *)path, (uint32_t)wcslen(path));
            if (name) {
                *out = (VbaVariant){.vt = V_BSTR, .value.pointer = name};
                return 0;
            }
            status = 14;
        }
    }
    DeleteFileW(path);
    return status;
}

static int32_t publish_value(AsyncRead *read) {
    AsyncProperty *property = read_property(read);
    if (property->kind == ASYNC_PICTURE) return picture_value(&property->value, read->bytes, read->size);
    if (property->kind == ASYNC_FILE) return file_value(&property->value, read->bytes, read->size);

    VbaArrayBound bound = {.lower = 0, .count = read->size};
    VbaArray *array;
    int32_t status = vbvrt_array_create(&array, V_UI1, 1, &bound);
    if (status) return status;
    if (read->size) memcpy(array->data, read->bytes, read->size);
    property->value = (VbaVariant){.vt = V_ARRAY | V_UI1, .value.pointer = array};
    return 0;
}

static int32_t bind_error(HRESULT result) {
    if (result == E_OUTOFMEMORY) return 7;
    if (result == INET_E_RESOURCE_NOT_FOUND || result == INET_E_OBJECT_NOT_FOUND) return 419;
    return (int32_t)result;
}

static HRESULT STDMETHODCALLTYPE read_stop(
    IBindStatusCallback *callback, HRESULT result, LPCWSTR message
) {
    (void)message;
    AsyncRead *read = (AsyncRead *)callback;
    read_add_ref(callback);
    read->stopped = 1;
    IBinding *binding = read->binding;
    read->binding = NULL;
    VbaObject *reader = read->reader;
    vbv_object_retain(reader);
    detach_read(read);
    if (binding) IBinding_Release(binding);

    if (reader && !read->event_error && (!read->starting || SUCCEEDED(result))) {
        AsyncProperty *property = read_property(read);
        property->value_error = FAILED(result) ? bind_error(result) : publish_value(read);
        free(read->bytes);
        read->bytes = NULL;
        read->capacity = 0;
        if (property->status_code == BINDSTATUS_ENDDOWNLOADDATA) {
            read->event_error = notify_read(read, reader, VBN_VB_ASYNCREADER_PROGRESS);
        }
        if (!read->event_error) {
            read->event_error = notify_read(read, reader, VBN_VB_ASYNCREADER_COMPLETE);
        }
    }
    vbv_object_clear(&reader);
    int32_t error = read->event_error;
    int starting = read->starting;
    read_release(callback);
    if (error && !starting) event_unhandled_error(error);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE read_bind_info(
    IBindStatusCallback *callback, DWORD *flags, BINDINFO *info
) {
    AsyncRead *read = (AsyncRead *)callback;
    DWORD size = info->cbSize;
    *info = (BINDINFO){.cbSize = size, .dwBindVerb = BINDVERB_GET};
    *flags = BINDF_NEEDFILE | (read->options & (BINDF_GETNEWESTVERSION | BINDF_RESYNCHRONIZE));
    if (!(read->options & ASYNC_SYNCHRONOUS)) *flags |= BINDF_ASYNCHRONOUS | BINDF_ASYNCSTORAGE;
    return S_OK;
}

static HRESULT read_stream(AsyncRead *read, IStream *stream) {
    uint8_t buffer[4096];
    for (;;) {
        ULONG count = 0;
        HRESULT result = IStream_Read(stream, buffer, sizeof(buffer), &count);
        if (!read->reader) return E_ABORT;
        if (count > INT32_MAX - read->size) return E_OUTOFMEMORY;
        uint32_t needed = read->size + count;
        if (needed > read->capacity) {
            uint32_t capacity = read->capacity ? read->capacity : sizeof(buffer);
            while (capacity < needed) capacity = capacity <= INT32_MAX / 2 ? capacity * 2 : INT32_MAX;
            uint8_t *bytes = realloc(read->bytes, capacity);
            if (!bytes) return E_OUTOFMEMORY;
            read->bytes = bytes;
            read->capacity = capacity;
        }
        if (count) {
            memcpy(read->bytes + read->size, buffer, count);
            read->size = needed;
        }
        if (result == E_PENDING || result == S_FALSE || (result == S_OK && !count)) return S_OK;
        if (FAILED(result)) return result;
    }
}

static HRESULT STDMETHODCALLTYPE read_data(
    IBindStatusCallback *callback, DWORD flags, DWORD size, FORMATETC *format, STGMEDIUM *medium
) {
    (void)flags;
    (void)size;
    (void)format;
    AsyncRead *read = (AsyncRead *)callback;
    if (!read->reader) return E_ABORT;
    if (!medium || medium->tymed != TYMED_ISTREAM || !medium->pstm) return DV_E_TYMED;
    IStream *stream = medium->pstm;
    read_add_ref(callback);
    IStream_AddRef(stream);
    HRESULT result = read_stream(read, stream);
    IStream_Release(stream);
    read_release(callback);
    return result;
}

static HRESULT STDMETHODCALLTYPE read_object(
    IBindStatusCallback *callback, REFIID iid, IUnknown *object
) {
    (void)callback;
    (void)iid;
    (void)object;
    return E_NOTIMPL;
}

static IBindStatusCallbackVtbl read_vtable = {
    read_query, read_add_ref, read_release, read_start, read_priority, read_low_resource,
    read_progress, read_stop, read_bind_info, read_data, read_object,
};

static HRESULT bind_read(AsyncRead *read, LPCWSTR target) {
    IMoniker *moniker;
    HRESULT result = create_moniker(NULL, target, &moniker);
    if (FAILED(result)) return result;
    IBindCtx *context;
    result = create_bind_context(0, &read->callback, NULL, &context);
    if (SUCCEEDED(result)) {
        IStream *stream = NULL;
        result = IMoniker_BindToStorage(moniker, context, NULL, &IID_IStream, (void **)&stream);
        if (stream) IStream_Release(stream);
        IBindCtx_Release(context);
    }
    IMoniker_Release(moniker);
    return result;
}
#else
const VbaNativeState vbv_native_vb_asyncreader_state = {.size = 1, .align = 1};
#endif

int32_t vbv_native_vb_asyncreader_start_method(
    void *error, VbaObject *self, VbaObject *result, const VbaString *target,
    int32_t kind, const VbaString *name, int32_t options, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    if (kind < ASYNC_PICTURE || kind > ASYNC_BYTES) return ASYNC_INVALID_PARAMETER;
    if (!target->data || !target->data[0]) return 693;
    AsyncReader *reader = vbvrt_native_state(self);
    if (find_read(reader, name)) return 689;
    if (!InitOnceExecuteOnce(&urlmon_once, load_urlmon, NULL, NULL)) return 453;

    AsyncRead *read = calloc(1, sizeof(*read));
    if (!read) return 7;
    read->callback.lpVtbl = &read_vtable;
    read->references = 1;
    read->options = (DWORD)options;
    read->starting = 1;
    read->result = vbvrt_object_owner(result);
    vbv_object_retain(read->result);
    AsyncProperty *property = read_property(read);
    int32_t status = vbvrt_string_copy_construct(&property->name, name);
    if (status) {
        read_release(&read->callback);
        return status;
    }
    property->kind = kind;
    property->value_error = (int32_t)E_FAIL;

    read->reader = self;
    read_add_ref(&read->callback);
    read->next = reader->pending;
    reader->pending = read;

    HRESULT hr = bind_read(read, (LPCWSTR)target->data);
    if (!read->stopped && hr == S_OK) read_stop(&read->callback, hr, NULL);
    if (FAILED(hr)) cancel_read(read);
    status = read->event_error;
    read->starting = 0;
    read_release(&read->callback);
    if (status) return status;
    if (FAILED(hr)) return bind_error(hr);
    return 0;
#else
    (void)self;
    (void)result;
    (void)target;
    (void)kind;
    (void)name;
    (void)options;
    return 453;
#endif
}

int32_t vbv_native_vb_asyncreader_cancel_method(
    void *error, VbaObject *self, const VbaString *name, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    AsyncRead *read = find_read(vbvrt_native_state(self), name);
    if (!read) return ASYNC_INVALID_PARAMETER;
    cancel_read(read);
    return 0;
#else
    (void)self;
    (void)name;
    return 453;
#endif
}
