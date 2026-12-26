#include "ui_gtk.h"
#if defined(__linux__)
#include "ui_raster.h"

#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

/* The image holds the background and what was drawn with AutoRedraw. The screen
   also has what was drawn without it, until the next Refresh. Neither exists
   before the program draws or asks for a pixel. */
struct VbaUiBitmap {
    VbaUiCanvas canvas;
    int references; /* The drawing, and the pictures that Image returned. */
};

typedef struct {
    GtkWindow *window;
    void *widget;
    VbaUiBitmap *image;
    VbaUiCanvas screen;
    int32_t back_color;
    int autoredraw;
    int painted; /* Paint has been raised for this size. */
    int width, height;
} GtkDrawing;

static struct {
    void *(*object_get_data)(void *, const char *);
    void (*object_set_data_full)(void *, const char *, void *, void (*)(void *));
    unsigned long (*signal_connect_data)(void *, const char *, void (*)(void), void *, void (*)(void *, void *), int);
    void (*object_unref)(void *);
    void (*widget_queue_draw)(void *);
    int (*widget_get_mapped)(void *);
    void *(*pixbuf_copy)(const void *);
    void *(*pixbuf_new_from_data)(const uint8_t *, int, int, int, int, int, int, void (*)(uint8_t *, void *), void *);
    uint8_t *(*pixbuf_get_pixels)(void *);
    int (*pixbuf_get_width)(void *);
    int (*pixbuf_get_height)(void *);
    int (*pixbuf_get_rowstride)(void *);
    int (*pixbuf_get_n_channels)(void *);
    void (*cairo_set_source_pixbuf)(void *, void *, double, double);
    void (*cairo_paint)(void *);
    void *(*cairo_image_surface_create)(int, int, int);
    void (*cairo_surface_flush)(void *);
    uint8_t *(*cairo_image_surface_get_data)(void *);
    int (*cairo_image_surface_get_stride)(void *);
    void (*cairo_surface_destroy)(void *);
    void *(*cairo_create)(void *);
    void (*cairo_destroy)(void *);
    void (*cairo_move_to)(void *, double, double);
    void *(*font_map_get_default)(void);
    void *(*font_map_create_context)(void *);
    void *(*layout_new)(void *);
    void (*layout_set_font_description)(void *, const void *);
    void (*layout_set_attributes)(void *, void *);
    void (*layout_set_single_paragraph_mode)(void *, int);
    void (*layout_set_text)(void *, const char *, int);
    void (*layout_get_pixel_size)(void *, int *, int *);
    void (*show_layout)(void *, void *);
    void *(*context_get_metrics)(void *, const void *, void *);
    int (*metrics_get_ascent)(void *);
    int (*metrics_get_descent)(void *);
    int (*metrics_get_average)(void *);
    void (*metrics_unref)(void *);
    void *(*description_new)(void);
    void (*description_free)(void *);
    void (*description_set_family)(void *, const char *);
    void (*description_set_absolute_size)(void *, double);
    void (*description_set_weight)(void *, int);
    void (*description_set_style)(void *, int);
    void *(*attr_list_new)(void);
    void (*attr_list_insert)(void *, void *);
    void (*attr_list_unref)(void *);
    void *(*attr_underline_new)(int);
    void *(*attr_strikethrough_new)(int);
} gtk;

static int32_t load(void) {
    if (gtk.cairo_paint) return 0;
    void *library;
    int32_t error = ui_gtk_library(&library);
    if (error) return error;
#define LOAD(field, name) do { \
        *(void **)&gtk.field = dlsym(library, name); \
        if (!gtk.field) return 429; \
    } while (0)
    LOAD(object_get_data, "g_object_get_data");
    LOAD(object_set_data_full, "g_object_set_data_full");
    LOAD(signal_connect_data, "g_signal_connect_data");
    LOAD(object_unref, "g_object_unref");
    LOAD(widget_queue_draw, "gtk_widget_queue_draw");
    LOAD(widget_get_mapped, "gtk_widget_get_mapped");
    LOAD(pixbuf_copy, "gdk_pixbuf_copy");
    LOAD(pixbuf_new_from_data, "gdk_pixbuf_new_from_data");
    LOAD(pixbuf_get_pixels, "gdk_pixbuf_get_pixels");
    LOAD(pixbuf_get_width, "gdk_pixbuf_get_width");
    LOAD(pixbuf_get_height, "gdk_pixbuf_get_height");
    LOAD(pixbuf_get_rowstride, "gdk_pixbuf_get_rowstride");
    LOAD(pixbuf_get_n_channels, "gdk_pixbuf_get_n_channels");
    LOAD(cairo_set_source_pixbuf, "gdk_cairo_set_source_pixbuf");
    LOAD(cairo_image_surface_create, "cairo_image_surface_create");
    LOAD(cairo_surface_flush, "cairo_surface_flush");
    LOAD(cairo_image_surface_get_data, "cairo_image_surface_get_data");
    LOAD(cairo_image_surface_get_stride, "cairo_image_surface_get_stride");
    LOAD(cairo_surface_destroy, "cairo_surface_destroy");
    LOAD(cairo_create, "cairo_create");
    LOAD(cairo_destroy, "cairo_destroy");
    LOAD(cairo_move_to, "cairo_move_to");
    LOAD(font_map_get_default, "pango_cairo_font_map_get_default");
    LOAD(font_map_create_context, "pango_font_map_create_context");
    LOAD(layout_new, "pango_layout_new");
    LOAD(layout_set_font_description, "pango_layout_set_font_description");
    LOAD(layout_set_attributes, "pango_layout_set_attributes");
    LOAD(layout_set_single_paragraph_mode, "pango_layout_set_single_paragraph_mode");
    LOAD(layout_set_text, "pango_layout_set_text");
    LOAD(layout_get_pixel_size, "pango_layout_get_pixel_size");
    LOAD(show_layout, "pango_cairo_show_layout");
    LOAD(context_get_metrics, "pango_context_get_metrics");
    LOAD(metrics_get_ascent, "pango_font_metrics_get_ascent");
    LOAD(metrics_get_descent, "pango_font_metrics_get_descent");
    LOAD(metrics_get_average, "pango_font_metrics_get_approximate_char_width");
    LOAD(metrics_unref, "pango_font_metrics_unref");
    LOAD(description_new, "pango_font_description_new");
    LOAD(description_free, "pango_font_description_free");
    LOAD(description_set_family, "pango_font_description_set_family");
    LOAD(description_set_absolute_size, "pango_font_description_set_absolute_size");
    LOAD(description_set_weight, "pango_font_description_set_weight");
    LOAD(description_set_style, "pango_font_description_set_style");
    LOAD(attr_list_new, "pango_attr_list_new");
    LOAD(attr_list_insert, "pango_attr_list_insert");
    LOAD(attr_list_unref, "pango_attr_list_unref");
    LOAD(attr_underline_new, "pango_attr_underline_new");
    LOAD(attr_strikethrough_new, "pango_attr_strikethrough_new");
    LOAD(cairo_paint, "cairo_paint");
#undef LOAD
    return 0;
}

static void *canvas_widget(const GtkWindow *window) {
    return window->shape_widget ? window->shape_widget : window->fixed;
}

static GtkDrawing *drawing_of(const GtkWindow *window) {
    return gtk.object_get_data ? gtk.object_get_data(canvas_widget(window), "vambas-drawing") : NULL;
}

static size_t canvas_size(const VbaUiCanvas *canvas) {
    return (size_t)canvas->width * (size_t)canvas->height * sizeof(*canvas->pixels);
}

static int32_t bitmap_new(VbaUiBitmap **out, int width, int height) {
    VbaUiBitmap *bitmap = malloc(sizeof(*bitmap));
    if (!bitmap) return 7;
    *bitmap = (VbaUiBitmap){.canvas = {width, height, NULL}, .references = 1};
    bitmap->canvas.pixels = malloc(canvas_size(&bitmap->canvas));
    if (!bitmap->canvas.pixels) {
        free(bitmap);
        return 7;
    }
    *out = bitmap;
    return 0;
}

void ui_gtk_bitmap_release(VbaUiBitmap *bitmap) {
    if (!bitmap || --bitmap->references) return;
    free(bitmap->canvas.pixels);
    free(bitmap);
}

static VbaUiPicture bitmap_picture(VbaUiBitmap *bitmap) {
    return (VbaUiPicture){
        .bitmap = bitmap, .bitmap_width = bitmap->canvas.width, .bitmap_height = bitmap->canvas.height,
    };
}

/* In memory, the bytes of a pixel are red, green, blue and opacity. */
static void *canvas_pixbuf(const VbaUiCanvas *canvas) {
    return gtk.pixbuf_new_from_data(
        (const uint8_t *)canvas->pixels, 0, 1, 8, canvas->width, canvas->height, canvas->width * 4, NULL, NULL
    );
}

int32_t ui_gtk_canvas_pixbuf(void **out, const VbaUiCanvas *canvas) {
    int32_t error = load();
    if (error) return error;
    void *shared = canvas_pixbuf(canvas);
    if (!shared) return 7;
    *out = gtk.pixbuf_copy(shared);
    gtk.object_unref(shared);
    return *out ? 0 : 7;
}

int32_t ui_gtk_bitmap_pixbuf(void **out, const VbaUiBitmap *bitmap) {
    return ui_gtk_canvas_pixbuf(out, &bitmap->canvas);
}

int32_t ui_gtk_pixbuf_canvas(VbaUiCanvas *out, void *pixbuf) {
    int32_t error = load();
    if (error) return error;
    const uint8_t *pixels = gtk.pixbuf_get_pixels(pixbuf);
    size_t channels = (size_t)gtk.pixbuf_get_n_channels(pixbuf), stride = (size_t)gtk.pixbuf_get_rowstride(pixbuf);
    VbaUiCanvas canvas = {gtk.pixbuf_get_width(pixbuf), gtk.pixbuf_get_height(pixbuf), NULL};
    canvas.pixels = malloc(canvas_size(&canvas));
    if (!canvas.pixels) return 7;
    uint32_t *to = canvas.pixels;
    for (int32_t y = 0; y < canvas.height; y++) {
        const uint8_t *from = pixels + (size_t)y * stride;
        for (int32_t x = 0; x < canvas.width; x++, from += channels) {
            uint32_t opacity = channels == 4 ? from[3] : 255;
            *to++ = opacity << 24 | (uint32_t)from[2] << 16 | (uint32_t)from[1] << 8 | from[0];
        }
    }
    *out = canvas;
    return 0;
}

static int show_canvas(void *widget, void *cairo, void *data) {
    (void)widget;
    const VbaUiCanvas *screen = &((GtkDrawing *)data)->screen;
    if (!screen->pixels) return 0;
    void *pixbuf = canvas_pixbuf(screen);
    if (!pixbuf) return 0;
    gtk.cairo_set_source_pixbuf(cairo, pixbuf, 0, 0);
    gtk.cairo_paint(cairo);
    gtk.object_unref(pixbuf);
    return 0;
}

static void drawing_free(void *data) {
    GtkDrawing *drawing = data;
    ui_gtk_bitmap_release(drawing->image);
    free(drawing->screen.pixels);
    free(drawing);
}

int32_t ui_gtk_drawing_new(GtkWindow *window) {
    int32_t error = load();
    if (error) return error;
    GtkDrawing *drawing = malloc(sizeof(*drawing));
    if (!drawing) return 7;
    void *widget = canvas_widget(window);
    *drawing = (GtkDrawing){.window = window, .widget = widget, .back_color = (int32_t)UINT32_C(0x8000000f)};
    gtk.object_set_data_full(widget, "vambas-drawing", drawing, drawing_free);
    /* Before the shapes and the controls, which lie on the drawing. */
    gtk.signal_connect_data(widget, "draw", (void (*)(void))show_canvas, drawing, NULL, 0);
    return 0;
}

static void draw_pixbuf(const VbaUiCanvas *canvas, void *pixbuf) {
    const uint8_t *pixels = gtk.pixbuf_get_pixels(pixbuf);
    int channels = gtk.pixbuf_get_n_channels(pixbuf), stride = gtk.pixbuf_get_rowstride(pixbuf);
    int width = gtk.pixbuf_get_width(pixbuf), height = gtk.pixbuf_get_height(pixbuf);
    if (width > canvas->width) width = canvas->width;
    if (height > canvas->height) height = canvas->height;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const uint8_t *from = pixels + (size_t)y * (size_t)stride + (size_t)x * (size_t)channels;
            uint32_t *to = canvas->pixels + (size_t)y * (size_t)canvas->width + (size_t)x;
            unsigned opacity = channels == 4 ? from[3] : 255;
            if (!opacity) continue;
            uint32_t color = UI_CANVAS_OPAQUE;
            for (int i = 0; i < 3; i++) {
                unsigned under = (*to >> (8 * i)) & 255;
                color |= (uint32_t)((from[i] * opacity + under * (255 - opacity) + 127) / 255) << (8 * i);
            }
            *to = color;
        }
    }
}

/* The background colour with the picture. The colour of the desktop theme
   shows through where a window has the default colour. */
static int32_t draw_background(const GtkDrawing *drawing, const VbaUiCanvas *canvas) {
    uint32_t color;
    int32_t error = ui_gtk_color(&color, drawing->back_color);
    if (error) return error;
    if (drawing->back_color != (int32_t)UINT32_C(0x8000000f)) color |= UI_CANVAS_OPAQUE;
    size_t count = (size_t)canvas->width * (size_t)canvas->height;
    for (size_t i = 0; i < count; i++) canvas->pixels[i] = color;
    const VbaUiPicture *picture = drawing->window->picture;
    if (!picture || (!picture->data && !picture->bitmap)) return 0;
    void *pixbuf;
    error = ui_gtk_decode_picture(&pixbuf, picture);
    if (error) return error;
    draw_pixbuf(canvas, pixbuf);
    gtk.object_unref(pixbuf);
    return 0;
}

static void copy_canvas(const VbaUiCanvas *to, const VbaUiCanvas *from) {
    for (int32_t y = 0; y < from->height; y++) {
        memcpy(
            to->pixels + (size_t)y * (size_t)to->width, from->pixels + (size_t)y * (size_t)from->width,
            (size_t)from->width * sizeof(*from->pixels)
        );
    }
}

/* Earlier pictures of the image keep the previous pixels. */
static int32_t replace_image(GtkDrawing *drawing, int width, int height, int preserve) {
    VbaUiBitmap *image;
    int32_t error = bitmap_new(&image, width, height);
    if (error) return error;
    VbaUiCanvas screen = {width, height, malloc(canvas_size(&image->canvas))};
    error = screen.pixels ? draw_background(drawing, &image->canvas) : 7;
    if (error) {
        ui_gtk_bitmap_release(image);
        free(screen.pixels);
        return error;
    }
    memcpy(screen.pixels, image->canvas.pixels, canvas_size(&screen));
    if (preserve && drawing->image) {
        copy_canvas(&image->canvas, &drawing->image->canvas);
        copy_canvas(&screen, &drawing->screen);
    }
    ui_gtk_bitmap_release(drawing->image);
    free(drawing->screen.pixels);
    drawing->image = image;
    drawing->screen = screen;
    return 0;
}

static void client_size(const GtkDrawing *drawing, int *width, int *height) {
    ui_gtk_client(drawing->window, width, height);
    if (*width < 1) *width = 1;
    if (*height < 1) *height = 1;
}

/* The image only becomes larger, so that a smaller window keeps its drawing. */
static int32_t prepare(GtkDrawing *drawing) {
    int width, height;
    client_size(drawing, &width, &height);
    if (drawing->image) {
        const VbaUiCanvas *canvas = &drawing->image->canvas;
        if (width <= canvas->width && height <= canvas->height) return 0;
        if (width < canvas->width) width = canvas->width;
        if (height < canvas->height) height = canvas->height;
    }
    return replace_image(drawing, width, height, 1);
}

static void show_image(GtkDrawing *drawing) {
    if (!drawing->image) return;
    memcpy(drawing->screen.pixels, drawing->image->canvas.pixels, canvas_size(&drawing->screen));
    gtk.widget_queue_draw(drawing->widget);
}

void ui_gtk_drawing_autoredraw(GtkWindow *window, int enabled) {
    GtkDrawing *drawing = drawing_of(window);
    if (!drawing) return;
    if (enabled && !drawing->autoredraw) show_image(drawing);
    drawing->autoredraw = enabled;
}

int32_t ui_gtk_drawing_picture(GtkWindow *window) {
    GtkDrawing *drawing = drawing_of(window);
    /* A picture box shows its picture without a drawing, but a form cannot. */
    int needed = drawing && window->picture && !window->picture_widget;
    if (!drawing || (!drawing->image && !needed)) return 0;
    int width, height;
    client_size(drawing, &width, &height);
    int32_t error = replace_image(drawing, width, height, 0);
    if (error) return error;
    gtk.widget_queue_draw(drawing->widget);
    return 0;
}

int32_t ui_gtk_drawing_reset(GtkWindow *window) {
    GtkDrawing *drawing = drawing_of(window);
    if (!drawing || !drawing->image) return 0;
    const VbaUiCanvas *canvas = &drawing->image->canvas;
    int width, height;
    client_size(drawing, &width, &height);
    /* An empty image has the size of the window again. */
    if (canvas->width > width || canvas->height > height) return ui_gtk_drawing_picture(window);
    int32_t error = draw_background(drawing, canvas);
    if (error) return error;
    show_image(drawing);
    return 0;
}

int32_t ui_gtk_image(void *handle, VbaUiPicture *picture, int16_t *matches) {
    GtkDrawing *drawing = drawing_of(handle);
    if (!drawing) return 453;
    int32_t error = prepare(drawing);
    if (error) return error;
    if (!picture->bitmap && !picture->data) {
        drawing->image->references++;
        *picture = bitmap_picture(drawing->image);
    }
    *matches = picture->bitmap == drawing->image ? -1 : 0;
    return 0;
}

/* A copy without transparent pixels, which the desktop theme would fill. */
int32_t ui_gtk_store_image(void *handle, const VbaUiPicture *image, VbaUiPicture *out) {
    (void)handle;
    const VbaUiCanvas *from = &image->bitmap->canvas;
    VbaUiBitmap *copy;
    int32_t error = bitmap_new(&copy, from->width, from->height);
    if (error) return error;
    size_t count = (size_t)from->width * (size_t)from->height;
    for (size_t i = 0; i < count; i++) copy->canvas.pixels[i] = from->pixels[i] | UI_CANVAS_OPAQUE;
    *out = bitmap_picture(copy);
    return 0;
}

int32_t ui_gtk_drawing_background(GtkWindow *window, int32_t color) {
    GtkDrawing *drawing = drawing_of(window);
    if (!drawing) return 0;
    drawing->back_color = color;
    return ui_gtk_drawing_reset(window);
}

void ui_gtk_drawing_refresh(GtkWindow *window) {
    GtkDrawing *drawing = drawing_of(window);
    if (drawing) show_image(drawing);
}

int ui_gtk_drawing_needs_paint(GtkWindow *window) {
    GtkDrawing *drawing = drawing_of(window);
    if (!drawing) return 1;
    int width, height;
    ui_gtk_client(window, &width, &height);
    int same = drawing->painted && drawing->width == width && drawing->height == height;
    drawing->painted = 1;
    drawing->width = width;
    drawing->height = height;
    return !same || !drawing->screen.pixels;
}

int32_t ui_gtk_clear(void *handle, void *dc) {
    (void)dc;
    GtkDrawing *drawing = drawing_of(handle);
    if (!drawing) return 453;
    if (drawing->autoredraw) return ui_gtk_drawing_reset(handle);
    show_image(drawing);
    return 0;
}

int32_t ui_gtk_draw(void *handle, void *dc, int autoredraw, const VbaUiDrawing *what) {
    (void)dc;
    GtkDrawing *drawing = drawing_of(handle);
    if (!drawing) return 453;
    VbaUiDrawing resolved = *what;
    uint32_t color, fill_color;
    /* VB6 accepts any number as the colour of a graphics statement. */
    if (ui_gtk_color(&color, what->color)) color = (uint32_t)what->color & ~UI_CANVAS_OPAQUE;
    int32_t error = ui_gtk_color(&fill_color, what->fill_color);
    if (error) fill_color = color; /* Of BF, which has only one colour. */
    resolved.color = (int32_t)color;
    resolved.fill_color = (int32_t)fill_color;
    if (!autoredraw && !gtk.widget_get_mapped(drawing->widget)) return 0;
    error = prepare(drawing);
    if (!error && autoredraw) error = ui_raster_draw(&drawing->image->canvas, &resolved);
    if (!error) error = ui_raster_draw(&drawing->screen, &resolved);
    if (error) return error;
    gtk.widget_queue_draw(drawing->widget);
    return 0;
}

int32_t ui_gtk_paint_picture(
    void *handle, void *dc, int autoredraw, VbaUiPicture *picture, VbaObject *foreign, const VbaUiPainting *painting
) {
    (void)dc;
    GtkDrawing *drawing = drawing_of(handle);
    if (!drawing || foreign) return 453;
    if (!autoredraw && !gtk.widget_get_mapped(drawing->widget)) return 0;
    /* As in VB6, where the image cannot be read while it is drawn on. */
    if (autoredraw && picture->bitmap && picture->bitmap == drawing->image) return 0;
    VbaUiPainting resolved = *painting;
    uint32_t color;
    int32_t error = ui_gtk_color(&color, painting->fill_color);
    if (error) return error;
    resolved.fill_color = (int32_t)color;
    void *pixbuf;
    error = ui_gtk_decode_picture(&pixbuf, picture);
    if (error) return error;
    VbaUiCanvas source;
    error = ui_gtk_pixbuf_canvas(&source, pixbuf);
    gtk.object_unref(pixbuf);
    if (error) return error;
    error = prepare(drawing);
    if (!error) {
        int transparent = !picture->bitmap_width;
        if (autoredraw) ui_raster_paint(&drawing->image->canvas, &source, &resolved, transparent);
        ui_raster_paint(&drawing->screen, &source, &resolved, transparent);
        gtk.widget_queue_draw(drawing->widget);
    }
    free(source.pixels);
    return error;
}

int32_t ui_gtk_point(int32_t *out, void *handle, void *dc, int autoredraw, int32_t x, int32_t y) {
    (void)dc;
    GtkDrawing *drawing = drawing_of(handle);
    if (!drawing) return 453;
    *out = -1;
    if (!autoredraw && !gtk.widget_get_mapped(drawing->widget)) return 0;
    int32_t error = prepare(drawing);
    if (error) return error;
    /* The image can be larger than a window that has become smaller. */
    int width = drawing->image->canvas.width, height = drawing->image->canvas.height;
    if (!autoredraw) ui_gtk_client(handle, &width, &height);
    if (x < 0 || y < 0 || x >= width || y >= height) return 0;
    const VbaUiCanvas *canvas = autoredraw ? &drawing->image->canvas : &drawing->screen;
    *out = (int32_t)(canvas->pixels[(size_t)y * (size_t)canvas->width + (size_t)x] & ~UI_CANVAS_OPAQUE);
    return 0;
}

static int32_t describe_font(void **out, const VbaUiFont *font) {
    char *family = NULL;
    int32_t error = ui_gtk_utf8(&family, font->name.data, vbvrt_bstr_len(font->name.data));
    if (error) return error;
    void *description = gtk.description_new();
    gtk.description_set_family(description, family[0] ? family : "Arial");
    free(family);
    /* A point is 1/72 inch, the size has four decimal places, and Pango counts in 1/1024. */
    gtk.description_set_absolute_size(description, (double)font->size * 96 / 720000 * 1024);
    gtk.description_set_weight(description, font->weight);
    gtk.description_set_style(description, font->italic ? 2 : 0);
    *out = description;
    return 0;
}

static int32_t text_layout(void **out, VbaUiTextSize *size, const VbaUiText *text) {
    void *description;
    int32_t error = describe_font(&description, text->font);
    if (error) return error;
    char *characters = NULL;
    /* VB6 shows a NUL like other characters without a glyph, but Pango would end there. */
    uint16_t *visible = malloc(((size_t)text->length + 1) * sizeof(*visible));
    if (!visible) error = 7;
    for (uint32_t i = 0; !error && i < text->length; i++) visible[i] = text->text[i] ? text->text[i] : ' ';
    if (!error) error = ui_gtk_utf8(&characters, visible, text->length);
    free(visible);
    if (error) {
        gtk.description_free(description);
        return error;
    }
    void *context = gtk.font_map_create_context(gtk.font_map_get_default());
    void *metrics = gtk.context_get_metrics(context, description, NULL);
    size->height = (gtk.metrics_get_ascent(metrics) + 512) / 1024 + (gtk.metrics_get_descent(metrics) + 512) / 1024;
    size->average = (gtk.metrics_get_average(metrics) + 512) / 1024;
    gtk.metrics_unref(metrics);
    void *layout = gtk.layout_new(context);
    gtk.object_unref(context);
    gtk.layout_set_font_description(layout, description);
    gtk.description_free(description);
    gtk.layout_set_single_paragraph_mode(layout, 1);
    gtk.layout_set_text(layout, characters, -1);
    free(characters);
    if (text->font->underline || text->font->strikethrough) {
        void *attributes = gtk.attr_list_new();
        if (text->font->underline) gtk.attr_list_insert(attributes, gtk.attr_underline_new(1));
        if (text->font->strikethrough) gtk.attr_list_insert(attributes, gtk.attr_strikethrough_new(1));
        gtk.layout_set_attributes(layout, attributes);
        gtk.attr_list_unref(attributes);
    }
    int height;
    gtk.layout_get_pixel_size(layout, &size->width, &height);
    if (!text->length) size->width = 0;
    *out = layout;
    return 0;
}

typedef struct {
    const uint8_t *opacity;
    int width, height, stride;
    int left; /* The part of the mask before the start of the text. */
} TextMask;

static void draw_mask(const VbaUiCanvas *canvas, const TextMask *mask, const VbaUiText *text, const uint32_t *colors) {
    int text_width = mask->width - 2 * mask->left;
    for (int row = 0; row < mask->height; row++) {
        int64_t y = (int64_t)text->y + row;
        if (y < 0 || y >= canvas->height) continue;
        for (int column = 0; column < mask->width; column++) {
            int64_t x = (int64_t)text->x + column - mask->left;
            if (x < 0 || x >= canvas->width) continue;
            uint32_t *pixel = canvas->pixels + (size_t)y * (size_t)canvas->width + (size_t)x;
            int inside = column >= mask->left && column < mask->left + text_width;
            if (text->opaque && inside) *pixel = colors[1] | UI_CANVAS_OPAQUE;
            unsigned opacity = mask->opacity[(size_t)row * (size_t)mask->stride + (size_t)column];
            if (!opacity) continue;
            uint32_t color = UI_CANVAS_OPAQUE;
            for (int shift = 0; shift < 24; shift += 8) {
                unsigned over = (colors[0] >> shift) & 255, under = (*pixel >> shift) & 255;
                color |= (uint32_t)((over * opacity + under * (255 - opacity) + 127) / 255) << shift;
            }
            *pixel = color;
        }
    }
}

int32_t ui_gtk_text(void *handle, void *dc, int autoredraw, const VbaUiText *text, VbaUiTextSize *size) {
    (void)dc;
    GtkDrawing *drawing = drawing_of(handle);
    if (!drawing || text->foreign_font) return 453;
    void *layout;
    int32_t error = text_layout(&layout, size, text);
    if (error) return error;
    if (!text->draw || !size->width || (!autoredraw && !gtk.widget_get_mapped(drawing->widget))) {
        gtk.object_unref(layout);
        return 0;
    }
    uint32_t colors[2];
    error = ui_gtk_color(&colors[0], text->color);
    if (!error) error = ui_gtk_color(&colors[1], text->back_color);
    if (!error) error = prepare(drawing);
    if (error) {
        gtk.object_unref(layout);
        return error;
    }
    /* Slanted letters reach beyond their width. */
    TextMask mask = {.width = size->width + 2 * size->height, .height = size->height, .left = size->height};
    void *image = gtk.cairo_image_surface_create(2, mask.width, mask.height); /* opacity only */
    void *cairo = gtk.cairo_create(image);
    gtk.cairo_move_to(cairo, mask.left, 0);
    gtk.show_layout(cairo, layout);
    gtk.cairo_destroy(cairo);
    gtk.object_unref(layout);
    gtk.cairo_surface_flush(image);
    mask.opacity = gtk.cairo_image_surface_get_data(image);
    mask.stride = gtk.cairo_image_surface_get_stride(image);
    if (mask.opacity) {
        if (autoredraw) draw_mask(&drawing->image->canvas, &mask, text, colors);
        draw_mask(&drawing->screen, &mask, text, colors);
    }
    gtk.cairo_surface_destroy(image);
    if (!mask.opacity) return 7;
    gtk.widget_queue_draw(drawing->widget);
    return 0;
}
#endif
