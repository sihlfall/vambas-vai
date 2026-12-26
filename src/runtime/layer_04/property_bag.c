#define COBJMACROS
#include "vb_propertybag_native.h"
#include "../layer_02/internal.h"
#ifdef _WIN32
#include "../layer_03/com_call.h"
#include <windows.h>
#include <olectl.h>
#endif
#include <stdlib.h>
#include <string.h>

/* VB6 PropertyBag.Contents is a little-endian byte array. Each entry has a
   12-byte header and a UTF-16 key. The final link points back to the first
   entry. See llvm/audits/vbccr/2026-12-23-vb6-property-bag. */
enum { BAG_MAGIC = 0xb293, BAG_HEADER = 8, BAG_ENTRY_HEADER = 12 };

typedef struct BagEntry {
    struct BagEntry *next;
    VbaString name;
    VbaVariant value;
} BagEntry;

typedef struct {
    BagEntry *first;
    int busy;
} PropertyBag;

typedef struct {
    uint8_t *data;
    uint32_t size, capacity;
} BagBytes;

static uint16_t read16(const uint8_t *p) {
    return p[0] | (uint16_t)p[1] << 8;
}

static uint32_t read32(const uint8_t *p) {
    return read16(p) | (uint32_t)read16(p + 2) << 16;
}

static void write16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void write32(uint8_t *p, uint32_t value) {
    write16(p, (uint16_t)value);
    write16(p + 2, (uint16_t)(value >> 16));
}

static uint16_t fold(uint16_t ch) {
    return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
}

static int key_equal(const VbaString *a, const VbaString *b) {
    uint32_t length = vbvrt_bstr_len(a->data);
    if (length != vbvrt_bstr_len(b->data)) return 0;
    for (uint32_t i = 0; i < length; i++) {
        if (fold(a->data[i]) != fold(b->data[i])) return 0;
    }
    return 1;
}

static BagEntry **find_entry(PropertyBag *bag, const VbaString *name) {
    BagEntry **link = &bag->first;
    while (*link && !key_equal(&(*link)->name, name)) link = &(*link)->next;
    return link;
}

static void entry_dispose(BagEntry *entry) {
    vbvrt_string_drop(entry->name);
    vbv_variant_clear(&entry->value);
    free(entry);
}

static void free_entries(BagEntry *first) {
    while (first) {
        BagEntry *next = first->next;
        entry_dispose(first);
        first = next;
    }
}

static void bag_dispose(VbaObject *self) {
    PropertyBag *bag = vbvrt_native_state(self);
    BagEntry *first = bag->first;
    bag->first = NULL;
    bag->busy = 1;
    free_entries(first);
}

const VbaNativeState vbv_native_vb_propertybag_state = {
    .size = sizeof(PropertyBag), .align = _Alignof(PropertyBag), .dispose = bag_dispose,
};

static int32_t bag_put(PropertyBag *bag, const VbaString *name, const VbaVariant *value, int replace) {
    if (bag->busy) return 5;
    BagEntry **link = find_entry(bag, name);
    if (*link && !replace) return 457;
    BagEntry *entry = malloc(sizeof(*entry));
    if (!entry) return 7;
    *entry = (BagEntry){0};
    int32_t status = vbvrt_string_copy_construct(&entry->name, name);
    if (!status) {
        bag->busy = 1;
        status = vbv_variant_load(&entry->value, value);
        bag->busy = 0;
    }
    if (status) {
        entry_dispose(entry);
        return status;
    }
    BagEntry *old = *link;
    if (old) *link = old->next;
    while (*link) link = &(*link)->next;
    *link = entry;
    if (old) entry_dispose(old);
    return 0;
}

static int32_t byte_array(VbaVariant *out, const uint8_t *bytes, uint32_t count, int32_t lower) {
    int64_t upper = (int64_t)lower + count - 1;
    if (count > INT32_MAX || upper > INT32_MAX || upper < INT32_MIN) return 13;
    VbaArrayBound bound = {.lower = lower, .count = count};
    VbaArray *array;
    int32_t status = vbvrt_array_create(&array, V_UI1, 1, &bound);
    if (status) return status;
    if (bytes && count) memcpy(array->data, bytes, count);
    *out = (VbaVariant){.vt = V_ARRAY | V_UI1, .value.pointer = array};
    return 0;
}

static int32_t reserve(BagBytes *b, uint32_t amount) {
    if (amount > INT32_MAX - b->size) return 7;
    uint32_t need = b->size + amount;
    if (need <= b->capacity) return 0;
    uint32_t capacity = b->capacity ? b->capacity : 64;
    while (capacity < need) capacity = capacity <= INT32_MAX / 2 ? capacity * 2 : INT32_MAX;
    uint8_t *data = malloc(capacity);
    if (!data) return 7;
    if (b->size) memcpy(data, b->data, b->size);
    free(b->data);
    b->data = data;
    b->capacity = capacity;
    return 0;
}

static int32_t append_bytes(BagBytes *b, const void *data, uint32_t count) {
    int32_t status = reserve(b, count);
    if (status) return status;
    if (count) memcpy(b->data + b->size, data, count);
    b->size += count;
    return 0;
}

static unsigned scalar_size(uint16_t tag) {
    switch (tag) {
    case V_EMPTY: case V_NULL: return 0;
    case V_UI1: return 1;
    case V_I2: case V_BOOL: return 2;
    case V_I4: case V_R4: return 4;
    case V_R8: case V_CY: case V_DATE: return 8;
    default: return UINT32_MAX;
    }
}

#ifdef _WIN32
static int32_t load_picture(VbaVariant *out, const uint8_t *p, uint32_t count) {
    if (count < 24 || memcmp(p, &CLSID_StdPicture, 16) || read32(p + 16) != 0x746c) return 13;
    uint32_t size = read32(p + 20);
    if (size > count - 24 || size > INT32_MAX - 8) return 13;
    IStream *stream = NULL;
    if (FAILED(CreateStreamOnHGlobal(NULL, TRUE, &stream))) return 7;
    ULONG wrote;
    HRESULT hr = IStream_Write(stream, p + 16, size + 8, &wrote);
    if (SUCCEEDED(hr) && wrote != size + 8) hr = E_FAIL;
    if (SUCCEEDED(hr)) hr = IStream_Seek(stream, (LARGE_INTEGER){0}, STREAM_SEEK_SET, NULL);
    void *picture = NULL;
    if (SUCCEEDED(hr)) hr = OleLoadPicture(stream, (LONG)(size + 8), FALSE, &IID_IDispatch, &picture);
    IStream_Release(stream);
    if (FAILED(hr)) return 13;
    *out = (VbaVariant){.vt = V_DISPATCH, .value.pointer = picture};
    return 0;
}

static int32_t save_picture(BagBytes *b, VbaObject *picture) {
    IPersistStream *persist = NULL;
    if (vbv_marshal_call_query((void **)&persist, picture, (const uint8_t *)&IID_IPersistStream) < 0) return 445;
    CLSID clsid;
    HRESULT hr = IPersistStream_GetClassID(persist, &clsid);
    if (SUCCEEDED(hr) && !IsEqualCLSID(&clsid, &CLSID_StdPicture)) hr = E_NOINTERFACE;
    IStream *stream = NULL;
    if (SUCCEEDED(hr)) hr = CreateStreamOnHGlobal(NULL, TRUE, &stream);
    if (SUCCEEDED(hr)) hr = OleSaveToStream(persist, stream);
    IPersistStream_Release(persist);
    STATSTG stat;
    HGLOBAL storage;
    if (SUCCEEDED(hr)) hr = IStream_Stat(stream, &stat, STATFLAG_NONAME);
    if (SUCCEEDED(hr)) hr = GetHGlobalFromStream(stream, &storage);
    int32_t status = 445;
    if (SUCCEEDED(hr) && stat.cbSize.QuadPart <= INT32_MAX) {
        const void *bytes = GlobalLock(storage);
        if (bytes) {
            status = append_bytes(b, bytes, (uint32_t)stat.cbSize.QuadPart);
            GlobalUnlock(storage);
        }
    }
    if (stream) IStream_Release(stream);
    return status;
}
#endif

static int32_t read_value(VbaVariant *out, uint16_t tag, const uint8_t *p, uint32_t size) {
    unsigned fixed = scalar_size(tag);
    if (fixed != UINT32_MAX) {
        if (size < fixed) return 13;
        *out = (VbaVariant){.vt = tag};
        /* All supported targets store Automation scalar payloads little-endian. */
        memcpy(&out->value, p, fixed);
        return 0;
    }
    switch (tag) {
    case V_BSTR: {
        if (size < 4) return 13;
        uint32_t length = read32(p);
        if (length > (size - 4) / 2) return 13;
        uint16_t *text = vbvrt_bstr_alloc(NULL, length);
        if (!text && length) return 7;
        for (uint32_t i = 0; i < length; i++) text[i] = read16(p + 4 + i * 2);
        *out = (VbaVariant){.vt = V_BSTR, .value.pointer = text};
        return 0;
    }
    case V_ARRAY | V_UI1: {
        if (size < 10 || read16(p) != 1) return 13;
        uint32_t count = read32(p + 2);
        if (count > size - 10) return 13;
        return byte_array(out, p + 10, count, (int32_t)read32(p + 6));
    }
    case V_DISPATCH:
        if (size < 16) return 13;
        if (!memcmp(p, (uint8_t[16]){0}, 16)) {
            *out = (VbaVariant){.vt = V_DISPATCH};
            return 0;
        }
#ifdef _WIN32
        return load_picture(out, p, size);
#else
        return 445;
#endif
    default: return 445;
    }
}

static int32_t read_entries(PropertyBag *bag, const uint8_t *data, uint32_t size) {
    if (!size) return 0;
    if (
        !data || size < BAG_HEADER + BAG_ENTRY_HEADER || size > INT32_MAX ||
        read32(data) != BAG_MAGIC || read32(data + 4) != size
    ) return 13;
    BagEntry **tail = &bag->first;
    uint32_t offset = BAG_HEADER;
    for (;;) {
        uint32_t left = size - offset;
        if (left < BAG_ENTRY_HEADER) return 13;
        const uint8_t *p = data + offset;
        uint32_t length = read16(p + 2);
        int32_t link = (int32_t)read32(p + 8);
        uint32_t extent = link > 0 ? (uint32_t)link : left;
        uint32_t header = BAG_ENTRY_HEADER + length * 2;
        if (
            extent < header || extent > left || extent % 4 ||
            (link <= 0 && (int64_t)offset + link != BAG_HEADER)
        ) return 13;
        BagEntry *entry = malloc(sizeof(*entry));
        if (!entry) return 7;
        *entry = (BagEntry){0};
        entry->name.data = vbvrt_bstr_alloc(NULL, length);
        if (!entry->name.data && length) {
            free(entry);
            return 7;
        }
        for (uint32_t i = 0; i < length; i++) entry->name.data[i] = read16(p + BAG_ENTRY_HEADER + 2 * i);
        int32_t status = read_value(&entry->value, read16(p), p + header, extent - header);
        if (status || *find_entry(bag, &entry->name)) {
            entry_dispose(entry);
            return status ? status : 13;
        }
        *tail = entry;
        tail = &entry->next;
        if (link <= 0) return 0;
        offset += extent;
    }
}

static int32_t append_value(BagBytes *b, const VbaVariant *v) {
    unsigned fixed = scalar_size(v->vt);
    if (fixed != UINT32_MAX) return append_bytes(b, &v->value, fixed);
    switch (v->vt) {
    case V_BSTR: {
        uint32_t length = vbvrt_bstr_bytes(v->value.pointer);
        if (length % 2) return 13;
        uint8_t prefix[4];
        write32(prefix, length / 2);
        int32_t status = append_bytes(b, prefix, sizeof(prefix));
        if (status) return status;
        return append_bytes(b, v->value.pointer, length);
    }
    case V_ARRAY | V_UI1: {
        const VbaArray *array = v->value.pointer;
        if (!array || array->dimensions != 1 || array->element_size != 1) return 445;
        uint8_t prefix[10];
        write16(prefix, 1);
        write32(prefix + 2, array->bounds[0].count);
        write32(prefix + 6, (uint32_t)array->bounds[0].lower);
        int32_t status = append_bytes(b, prefix, sizeof(prefix));
        if (status) return status;
        return append_bytes(b, array->data, array->bounds[0].count);
    }
    case V_DISPATCH:
        if (!v->value.pointer) return append_bytes(b, (uint8_t[16]){0}, 16);
#ifdef _WIN32
        return save_picture(b, v->value.pointer);
#else
        return 445;
#endif
    default: return 445;
    }
}

static int32_t write_entries(BagBytes *b, const BagEntry *entry) {
    if (!entry) return 0;
    int32_t status = append_bytes(b, (uint8_t[BAG_HEADER]){0}, BAG_HEADER);
    if (status) return status;
    for (; entry; entry = entry->next) {
        uint32_t start = b->size;
        uint32_t length = vbvrt_bstr_len(entry->name.data);
        if (length > UINT16_MAX) return 7;
        uint32_t header = BAG_ENTRY_HEADER + length * 2;
        status = reserve(b, header);
        if (status) return status;
        uint8_t *p = b->data + start;
        uint32_t hash = 0;
        for (uint32_t i = 0; i < length; i++) {
            uint16_t ch = fold(entry->name.data[i]);
            hash = ((hash << 13) | (hash >> 19)) ^ ch;
            write16(p + BAG_ENTRY_HEADER + i * 2, ch);
        }
        write16(p, entry->value.vt);
        write16(p + 2, (uint16_t)length);
        write32(p + 4, hash);
        b->size += header;
        status = append_value(b, &entry->value);
        if (status) return status;
        status = append_bytes(b, (uint8_t[3]){0}, (0u - b->size) & 3u);
        if (status) return status;
        write32(b->data + start + 8, entry->next ? b->size - start : BAG_HEADER - start);
    }
    write32(b->data, BAG_MAGIC);
    write32(b->data + 4, b->size);
    return 0;
}

int32_t vbv_native_vb_propertybag_contents_get(
    void *error, VbaVariant *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    PropertyBag *bag = vbvrt_native_state(self);
    if (bag->busy) return 5;
    BagBytes bytes = {0};
    bag->busy = 1;
    int32_t status = write_entries(&bytes, bag->first);
    bag->busy = 0;
    if (!status) status = byte_array(out, bytes.data, bytes.size, 0);
    free(bytes.data);
    return status;
}

int32_t vbv_native_vb_propertybag_contents_let(
    void *error, VbaObject *self, VbaVariant *source, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    PropertyBag *bag = vbvrt_native_state(self);
    if (bag->busy) return 5;
    VbaVariant value;
    int32_t status = vbvrt_borrow(&value, source);
    if (status) return status;
    if (value.vt != (V_ARRAY | V_UI1)) return 13;
    const VbaArray *array = value.value.pointer;
    if (!array || array->dimensions != 1 || array->element_size != 1) return 13;
    PropertyBag next = {0};
    status = read_entries(&next, array->data, array->bounds[0].count);
    if (status) {
        free_entries(next.first);
        return status;
    }
    BagEntry *old = bag->first;
    *bag = next;
    free_entries(old);
    return 0;
}

static int hex_digit(uint16_t ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    ch = fold(ch);
    return ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
}

int32_t vbv_native_vb_propertybag_vambasbytes_method(
    void *error, VbaVariant *out, VbaObject *self, const VbaString *hex, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
    uint32_t length = vbvrt_bstr_len(hex->data);
    if (length % 2) return 13;
    VbaVariant value = {0};
    int32_t status = byte_array(&value, NULL, length / 2, 0);
    if (status) return status;
    uint8_t *bytes = ((VbaArray *)value.value.pointer)->data;
    for (uint32_t i = 0; i < length; i += 2) {
        int hi = hex_digit(hex->data[i]), lo = hex_digit(hex->data[i + 1]);
        if (hi < 0 || lo < 0) {
            vbv_variant_clear(&value);
            return 13;
        }
        bytes[i / 2] = (uint8_t)(hi * 16 + lo);
    }
    *out = value;
    return 0;
}

int32_t vbv_native_vb_propertybag_vambaspicture_method(
    void *error, VbaVariant *out, VbaObject *self, const VbaString *hex, const VbaLocale *locale
) {
    VbaVariant value = {0};
    int32_t status = vbv_native_vb_propertybag_vambasbytes_method(error, &value, self, hex, locale);
    if (status) return status;
    VbaArray *bytes = value.value.pointer;
    status = read_value(out, V_DISPATCH, bytes->data, vbvrt_bstr_len(hex->data) / 2);
    vbv_variant_clear(&value);
    return status;
}

int32_t vbv_native_vb_propertybag_vambasread_method(
    void *error, VbaVariant *out, VbaObject *self, const VbaString *name, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    PropertyBag *bag = vbvrt_native_state(self);
    BagEntry *entry = *find_entry(bag, name);
    if (!entry) return 5;
    int busy = bag->busy;
    bag->busy = 1;
    int32_t status = vbv_variant_load(out, &entry->value);
    bag->busy = busy;
    return status;
}

int32_t vbv_native_vb_propertybag_vambasadd_method(
    void *error, VbaObject *self, const VbaString *name, VbaVariant *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return bag_put(vbvrt_native_state(self), name, value, 0);
}

int32_t vbv_native_vb_propertybag_vambaswrite_method(
    void *error, VbaObject *self, const VbaString *name, VbaVariant *value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return bag_put(vbvrt_native_state(self), name, value, 1);
}

int32_t vbv_native_vb_propertybag_vambasremove_method(
    void *error, VbaObject *self, const VbaString *name, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    PropertyBag *bag = vbvrt_native_state(self);
    if (bag->busy) return 5;
    BagEntry **link = find_entry(bag, name);
    if (*link) {
        BagEntry *old = *link;
        *link = old->next;
        entry_dispose(old);
    }
    return 0;
}
