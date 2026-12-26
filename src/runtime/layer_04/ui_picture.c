#include "internal.h"
#include "ui_picture.h"
#include "ui_ole.h"
#include "ui_raster.h"

#include <stdlib.h>
#include <string.h>

enum { FILE_HEADER = 14, INFO_HEADER = 40, BLOB_HEADER = FILE_HEADER + INFO_HEADER };
/* More than any screen, but few enough that the size in bytes fits 32 bits. */
#define PICTURE_PIXELS (1 << 28)

typedef struct {
    int32_t width, height;
    int top_down;
    unsigned bits, compression;
    uint32_t masks[3]; /* Red, green and blue, for 16 and 32 bits. */
    uint32_t palette[256];
    const uint8_t *pixels;
    size_t size; /* Of the pixels up to the end of the file. */
} Bitmap;

static unsigned read16(const uint8_t *data) {
    return data[0] | (unsigned)data[1] << 8;
}

static uint32_t read32(const uint8_t *data) {
    return read16(data) | (uint32_t)read16(data + 2) << 16;
}

static void write16(uint8_t *data, unsigned value) {
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
}

static void write32(uint8_t *data, uint32_t value) {
    write16(data, value & 0xffff);
    write16(data + 2, value >> 16);
}

/* Blue is the first byte of a colour in the file. */
static uint32_t file_color(const uint8_t *data) {
    return UI_CANVAS_OPAQUE | (uint32_t)data[0] << 16 | (uint32_t)data[1] << 8 | data[2];
}

static int32_t canvas_new(VbaUiCanvas *out, int32_t width, int32_t height) {
    if (width <= 0 || height <= 0 || width > PICTURE_PIXELS / height) return 481;
    uint32_t *pixels = malloc((size_t)width * (size_t)height * sizeof(*pixels));
    if (!pixels) return 7;
    *out = (VbaUiCanvas){width, height, pixels};
    return 0;
}

static size_t row_bytes(int32_t width, unsigned bits) {
    return (size_t)(((uint64_t)width * bits + 31) / 32 * 4);
}

static int bitmap_format(Bitmap *bitmap) {
    unsigned bits = bitmap->bits;
    switch (bitmap->compression) {
    case 0: return bits == 1 || bits == 4 || bits == 8 || bits == 16 || bits == 24 || bits == 32;
    case 1: return bits == 8 && !bitmap->top_down;
    case 2: return bits == 4 && !bitmap->top_down;
    case 3: return bits == 16 || bits == 32;
    }
    return 0;
}

static int bitmap_palette(Bitmap *bitmap, const uint8_t *data, size_t size, size_t at, unsigned entry, uint32_t used) {
    for (int i = 0; i < 256; i++) bitmap->palette[i] = UI_CANVAS_OPAQUE;
    if (bitmap->bits > 8) return 1;
    uint32_t count = 1u << bitmap->bits;
    if (used && used < count) count = used;
    if (at > size || (size - at) / entry < count) return 0;
    for (uint32_t i = 0; i < count; i++) bitmap->palette[i] = file_color(data + at + i * entry);
    return 1;
}

static int bitmap_header(Bitmap *bitmap, const uint8_t *data, size_t size) {
    if (size < FILE_HEADER + 12) return 0;
    const uint8_t *info = data + FILE_HEADER;
    uint32_t header = read32(info), offset = read32(data + 10);
    if (header > size - FILE_HEADER || offset > size) return 0;
    *bitmap = (Bitmap){.pixels = data + offset, .size = size - offset};
    if (header == 12) {
        bitmap->width = (int32_t)read16(info + 4);
        bitmap->height = (int32_t)read16(info + 6);
        bitmap->bits = read16(info + 10);
        return bitmap_format(bitmap) && bitmap_palette(bitmap, data, size, FILE_HEADER + 12, 3, 0);
    }
    if (header < INFO_HEADER) return 0;
    bitmap->width = (int32_t)read32(info + 4);
    bitmap->height = (int32_t)read32(info + 8);
    if (bitmap->height == INT32_MIN) return 0;
    bitmap->top_down = bitmap->height < 0;
    bitmap->height = abs(bitmap->height);
    bitmap->bits = read16(info + 14);
    bitmap->compression = read32(info + 16);
    if (!bitmap_format(bitmap)) return 0;
    size_t colors = FILE_HEADER + (size_t)header;
    if (bitmap->compression == 3) {
        /* The masks follow the smallest header and belong to the larger ones. */
        if (size < BLOB_HEADER + 12) return 0;
        for (int i = 0; i < 3; i++) bitmap->masks[i] = read32(data + BLOB_HEADER + 4 * i);
    } else {
        static const uint32_t masks[2][3] = {{0x7c00, 0x3e0, 0x1f}, {0xff0000, 0xff00, 0xff}};
        memcpy(bitmap->masks, masks[bitmap->bits == 32], sizeof(bitmap->masks));
    }
    return bitmap_palette(bitmap, data, size, colors, 4, read32(info + 32));
}

/* A part of a pixel, scaled to 0 to 255. */
static uint32_t masked(uint32_t pixel, uint32_t mask) {
    if (!mask) return 0;
    while (!(mask & 1)) {
        mask >>= 1;
        pixel >>= 1;
    }
    return (uint32_t)(((uint64_t)(pixel & mask) * 255 + mask / 2) / mask);
}

static uint32_t bitmap_pixel(const Bitmap *bitmap, const uint8_t *row, int32_t x) {
    unsigned bits = bitmap->bits;
    if (bits == 24) return file_color(row + 3 * (size_t)x);
    if (bits < 16) {
        size_t bit = (size_t)x * bits;
        return bitmap->palette[row[bit / 8] >> (8 - bits - bit % 8) & ((1u << bits) - 1)];
    }
    uint32_t pixel = bits == 16 ? read16(row + 2 * (size_t)x) : read32(row + 4 * (size_t)x);
    uint32_t color = UI_CANVAS_OPAQUE;
    for (int i = 0; i < 3; i++) color |= masked(pixel, bitmap->masks[i]) << 8 * i;
    return color;
}

/* Pixels that the runs skip have the first colour. */
static int unpack_runs(const VbaUiCanvas *canvas, const Bitmap *bitmap) {
    size_t count = (size_t)canvas->width * (size_t)canvas->height;
    for (size_t i = 0; i < count; i++) canvas->pixels[i] = bitmap->palette[0];
    const uint8_t *data = bitmap->pixels, *end = data + bitmap->size;
    int32_t x = 0, y = canvas->height - 1;
    while (y >= 0) {
        if (end - data < 2) return 0;
        unsigned length = *data++, value = *data++;
        if (!length && value == 0) {
            x = 0;
            y--;
            continue;
        }
        if (!length && value == 1) return 1;
        if (!length && value == 2) {
            if (end - data < 2) return 0;
            x += *data++;
            y -= *data++;
            if (x > canvas->width) return 0;
            continue;
        }
        const uint8_t *literal = length ? NULL : data;
        if (literal) {
            length = value;
            size_t bytes = ((size_t)length * bitmap->bits + 15) / 16 * 2; /* whole words */
            if ((size_t)(end - data) < bytes) return 0;
            data += bytes;
        }
        for (unsigned i = 0; i < length && x < canvas->width; i++, x++) {
            unsigned index = literal ? literal[bitmap->bits == 4 ? i / 2 : i] : value;
            if (bitmap->bits == 4) index = i % 2 ? index & 15 : index >> 4;
            canvas->pixels[(size_t)y * (size_t)canvas->width + (size_t)x] = bitmap->palette[index];
        }
    }
    return 1;
}

static int unpack_rows(const VbaUiCanvas *canvas, const Bitmap *bitmap) {
    size_t stride = row_bytes(canvas->width, bitmap->bits);
    if (bitmap->size / stride < (size_t)canvas->height) return 0;
    for (int32_t y = 0; y < canvas->height; y++) {
        size_t line = (size_t)(bitmap->top_down ? y : canvas->height - 1 - y);
        const uint8_t *row = bitmap->pixels + line * stride;
        uint32_t *to = canvas->pixels + (size_t)y * (size_t)canvas->width;
        for (int32_t x = 0; x < canvas->width; x++) to[x] = bitmap_pixel(bitmap, row, x);
    }
    return 1;
}

static int32_t read_bitmap(VbaUiCanvas *out, const uint8_t *data, size_t size) {
    Bitmap bitmap;
    if (!bitmap_header(&bitmap, data, size)) return 481;
    int runs = bitmap.compression == 1 || bitmap.compression == 2;
    /* Checked before the memory for the pixels is requested. */
    if (!runs && bitmap.width > 0 && bitmap.height > 0) {
        if (bitmap.size / row_bytes(bitmap.width, bitmap.bits) < (size_t)bitmap.height) return 481;
    }
    VbaUiCanvas canvas;
    int32_t error = canvas_new(&canvas, bitmap.width, bitmap.height);
    if (error) return error;
    if (runs ? !unpack_runs(&canvas, &bitmap) : !unpack_rows(&canvas, &bitmap)) {
        free(canvas.pixels);
        return 481;
    }
    *out = canvas;
    return 0;
}

/* The form in which the runtime keeps a bitmap. */
static int32_t store_bitmap(VbaUiPicture *out, const VbaUiCanvas *canvas) {
    size_t count = (size_t)canvas->width * (size_t)canvas->height;
    int transparent = 0;
    for (size_t i = 0; i < count && !transparent; i++) transparent = canvas->pixels[i] < UI_CANVAS_OPAQUE;
    unsigned bits = transparent ? 32 : 24;
    size_t stride = row_bytes(canvas->width, bits), size = BLOB_HEADER + stride * (size_t)canvas->height;
    uint8_t *data = malloc(size);
    if (!data) return 7;
    memset(data, 0, size); /* The rest of the header, and the end of each row. */
    data[0] = 'B';
    data[1] = 'M';
    write32(data + 2, (uint32_t)size);
    write32(data + 10, BLOB_HEADER);
    write32(data + 14, INFO_HEADER);
    write32(data + 18, (uint32_t)canvas->width);
    write32(data + 22, (uint32_t)canvas->height);
    write16(data + 26, 1);
    write16(data + 28, bits);
    for (int32_t y = 0; y < canvas->height; y++) {
        const uint32_t *from = canvas->pixels + (size_t)(canvas->height - 1 - y) * (size_t)canvas->width;
        uint8_t *to = data + BLOB_HEADER + (size_t)y * stride;
        for (int32_t x = 0; x < canvas->width; x++, to += bits / 8) {
            to[0] = (uint8_t)(from[x] >> 16);
            to[1] = (uint8_t)(from[x] >> 8);
            to[2] = (uint8_t)from[x];
            if (transparent) to[3] = (uint8_t)(from[x] >> 24);
        }
    }
    *out = (VbaUiPicture){
        .data = data, .size = size, .transparent = transparent,
        .bitmap_width = canvas->width, .bitmap_height = canvas->height, .bitmap_offset = BLOB_HEADER,
    };
    return 0;
}

int32_t ui_picture_pixels(VbaUiCanvas *out, const VbaUiPicture *picture) {
    int32_t error = read_bitmap(out, picture->data, picture->size);
    if (error || !picture->transparent) return error;
    for (int32_t y = 0; y < out->height; y++) {
        const uint8_t *row = picture->data + BLOB_HEADER + (size_t)(out->height - 1 - y) * (size_t)out->width * 4;
        uint32_t *to = out->pixels + (size_t)y * (size_t)out->width;
        for (int32_t x = 0; x < out->width; x++) {
            to[x] = (to[x] & ~UI_CANVAS_OPAQUE) | (uint32_t)row[4 * (size_t)x + 3] << 24;
        }
    }
    return 0;
}

static int valid_icon(const uint8_t *data, size_t size) {
    unsigned entries = read16(data + 4);
    size_t header = 6 + 16 * (size_t)entries;
    if (!entries || size < header) return 0;
    for (unsigned i = 0; i < entries; i++) {
        const uint8_t *entry = data + 6 + 16 * i;
        uint32_t length = read32(entry + 8), offset = read32(entry + 12);
        if (offset < header || offset > size || length < 4 || length > size - offset) return 0;
    }
    return 1;
}

/* VB6 takes the first image, whatever size it asks Windows for, except with
   vbLPCustom, where it takes the nearest. */
static const uint8_t *choose_icon(const uint8_t *data, const UiPictureChoice *choice) {
    const uint8_t *best = data + 6;
    if (choice->size != 4 || (choice->width <= 0 && choice->height <= 0)) return best;
    int64_t distance = INT64_MAX;
    unsigned entries = read16(data + 4);
    for (unsigned i = 0; i < entries; i++) {
        const uint8_t *entry = data + 6 + 16 * i;
        int64_t width = entry[0] ? entry[0] : 256, height = entry[1] ? entry[1] : 256;
        int64_t away = 0;
        if (choice->width > 0) away += llabs(width - choice->width);
        if (choice->height > 0) away += llabs(height - choice->height);
        if (away >= distance) continue;
        distance = away;
        best = entry;
    }
    return best;
}

static int32_t read_icon(VbaUiPicture *out, const uint8_t *data, size_t size, const UiPictureChoice *choice) {
    if (!valid_icon(data, size)) return 481;
    if (choice) {
        const uint8_t *entry = choose_icon(data, choice);
        size_t length = read32(entry + 8);
        const uint8_t *image = data + read32(entry + 12);
        static const uint8_t png[4] = {0x89, 'P', 'N', 'G'};
        int bitmap = length > INFO_HEADER && read32(image) == INFO_HEADER;
        if (!bitmap && memcmp(image, png, sizeof(png))) return 481;
        uint8_t *copy = malloc(22 + length);
        if (!copy) return 7;
        memcpy(copy, data, 4);
        write16(copy + 4, 1);
        memcpy(copy + 6, entry, 12);
        write32(copy + 18, 22);
        memcpy(copy + 22, image, length);
        *out = (VbaUiPicture){.data = copy, .size = 22 + length, .cursor = data[2] == 2};
        return 0;
    }
    uint8_t *copy = malloc(size);
    if (!copy) return 7;
    memcpy(copy, data, size);
    *out = (VbaUiPicture){.data = copy, .size = size, .cursor = data[2] == 2};
    return 0;
}

int32_t ui_picture_read(VbaUiPicture *out, const uint8_t *data, size_t size, const UiPictureChoice *choice) {
    if (size < 6) return 481;
    uint32_t format = read32(data);
    if (format == 0x10000 || format == 0x20000) return read_icon(out, data, size, choice);
    int gif = !memcmp(data, "GIF8", 4), jpeg = data[0] == 0xff && data[1] == 0xd8;
    VbaUiCanvas canvas;
    int32_t error = 481;
    if (data[0] == 'B' && data[1] == 'M') {
        error = read_bitmap(&canvas, data, size);
    } else if (gif || jpeg) {
        const VbaUiHost *host = ui_default_host();
        if (!host->picture_decode) return 453;
        error = host->picture_decode(&canvas, data, size);
    } else {
#ifdef _WIN32
        return ui_metafile_read(out, data, size);
#endif
    }
    if (error) return error;
    error = store_bitmap(out, &canvas);
    free(canvas.pixels);
    return error;
}

/* VB6 names the file in these errors. */
static int32_t file_error(int32_t error, const uint16_t *path, uint32_t length) {
    static const char *const messages[] = {"File not found: '", "Path not found: '", "Path/File access error: '"};
    if (error == 7 || error == 67) return error;
    if (error != 53 && error != 76) error = 75;
    const char *message = messages[error == 53 ? 0 : error == 76 ? 1 : 2];
    size_t start = strlen(message);
    uint16_t *text = malloc((start + length + 1) * sizeof(*text));
    if (!text) return 7;
    for (size_t i = 0; i < start; i++) text[i] = (uint8_t)message[i];
    memcpy(text + start, path, length * sizeof(*text));
    text[start + length] = '\'';
    int32_t status = vbvrt_err_describe(error, text, (uint32_t)start + length + 1);
    free(text);
    return status;
}

static int32_t read_open_file(uint8_t **out, size_t *size, const VbaFileHost *host, void *file) {
    int64_t length;
    int32_t error = host->length(host->context, file, &length);
    if (error) return error;
    if (length < 0 || length > INT32_MAX) return 7;
    uint8_t *data = malloc((size_t)length + 1);
    if (!data) return 7;
    size_t filled = 0;
    while (filled < (size_t)length) {
        size_t done = 0;
        error = host->read(host->context, file, data + filled, (size_t)length - filled, &done);
        if (error) {
            free(data);
            return error;
        }
        if (!done) break;
        filled += done;
    }
    *out = data;
    *size = filled;
    return 0;
}

static int32_t read_file(uint8_t **out, size_t *size, const uint16_t *path, uint32_t length) {
    for (uint32_t i = 0; i < length; i++) {
        if (path[i] == '*' || path[i] == '?') return 75;
    }
    const VbaFileHost *host = file_host();
    VbaFileIdentity identity;
    void *file;
    int32_t error = host->open(host->context, &file, &identity, path, length, 1);
    if (error) return error;
    error = read_open_file(out, size, host, file);
    int32_t closed = host->close(host->context, file);
    if (!error && closed) {
        free(*out);
        return closed;
    }
    return error;
}

int32_t ui_picture_load(VbaUiPicture *out, const VbaString *path, const UiPictureChoice *choice) {
    const uint16_t *name = path->data;
    uint32_t length = 0, limit = vbvrt_bstr_len(name);
    while (length < limit && name[length]) length++;
    uint16_t *terminated = malloc(((size_t)length + 1) * sizeof(*terminated));
    if (!terminated) return 7;
    if (length) memcpy(terminated, name, length * sizeof(*terminated));
    terminated[length] = 0;
    uint8_t *data;
    size_t size;
    int32_t error = read_file(&data, &size, terminated, length);
    if (error) {
        error = file_error(error, terminated, length);
        free(terminated);
        return error;
    }
    free(terminated);
    error = ui_picture_read(out, data, size, choice);
    free(data);
    return error;
}
