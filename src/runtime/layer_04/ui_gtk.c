#include "ui_gtk.h"
#include "ui_picture.h"
#include "../layer_02/internal.h"
#if defined(__linux__)
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

/* GTK is optional for console applications. Resolve its public C ABI on first
   Show, so neither GTK headers nor GTK linker flags are required to build the
   compiler/runtime. Keep the library loaded while its types can exist. */
typedef struct GtkList {
    void *data;
    struct GtkList *next;
} GtkList;

static struct {
    void *(*box_new)(int,int);
    void (*box_pack_start)(void *,void *,int,int,unsigned);
    void *(*menu_bar_new)(void);
    void *(*menu_new)(void);
    void *(*menu_item_new_with_mnemonic)(const char *);
    void *(*check_menu_item_new_with_mnemonic)(const char *);
    void (*check_menu_item_set_active)(void *, int);
    void *(*separator_menu_item_new)(void);
    void (*menu_shell_append)(void *,void *);
    void (*menu_shell_insert)(void *, void *, int);
    void *(*container_get_children)(void *);
    int (*list_index)(void *, const void *);
    void (*list_free)(void *);
    void (*menu_item_set_submenu)(void *,void *);
    void (*menu_item_set_label)(void *,const char *);
    void (*menu_item_set_use_underline)(void *,int);
    void (*window_get_size)(void *,int *,int *);
    void (*window_get_position)(void *,int *,int *);
    void (*window_set_resizable)(void *,int);
    void (*window_set_deletable)(void *,int);
    void (*window_set_skip_taskbar_hint)(void *,int);
    void (*window_set_decorated)(void *,int);
    void (*window_set_position)(void *,int);
    void *(*widget_get_window)(void *);
    void (*window_get_frame_extents)(void *,VbaUiRect *);
    unsigned (*gdk_window_state)(void *);
    unsigned (*timeout_add_full)(int, unsigned, int (*)(void *), void *, void (*)(void *));
    int (*source_remove)(unsigned);
    void (*widget_queue_draw)(void *);
    void (*widget_get_preferred_height)(void *,int *,int *);
    void *(*pixbuf_loader_new)(void);
    int (*pixbuf_loader_write)(void *,const unsigned char *,size_t,void **);
    int (*pixbuf_loader_close)(void *,void **);
    void *(*pixbuf_loader_get_pixbuf)(void *);
    void (*window_set_icon)(void *,void *);
    void *(*message_dialog_new)(void *,int,int,int,const char *,...);
    void *(*dialog_new)(void);
    void *(*dialog_add_button)(void *,const char *,int);
    void (*dialog_set_default_response)(void *,int);
    void *(*dialog_get_content_area)(void *);
    int (*dialog_run)(void *);
    void (*window_set_modal)(void *,int);
    void (*window_set_transient_for)(void *, void *);
    void *(*window_get_screen)(void *);
    void *(*screen_default)(void);
    int (*screen_width)(void *);
    int (*screen_height)(void *);
    void *(*entry_new)(void);
    void (*entry_set_text)(void *,const char *);
    void (*entry_set_max_length)(void *,int);
    const char *(*entry_get_text)(void *);
    void (*entry_set_activates_default)(void *,int);
    uint16_t *(*utf8_to_utf16)(const char *,long,long *,long *,void *);
    void (*gfree)(void *);
    int (*init_check)(int *,char ***);
    void *(*window_new)(int);
    void (*window_set_title)(void *,const char *);
    void (*window_set_default_size)(void *,int,int);
    void (*window_iconify)(void *);
    void (*window_deiconify)(void *);
    void (*window_maximize)(void *);
    void (*window_unmaximize)(void *);
    void (*window_resize)(void *,int,int);
    void (*window_move)(void *,int,int);
    void *(*fixed_new)(void);
    void (*fixed_put)(void *,void *,int,int);
    void (*fixed_move)(void *,void *,int,int);
    void (*container_add)(void *,void *);
    void (*container_remove)(void *,void *);
    void (*container_set_border_width)(void *, unsigned);
    void *(*button_new)(void);
    void (*button_set_label)(void *,const char *);
    void (*button_set_relief)(void *, int);
    void (*button_clicked)(void *);
    void *(*event_box_new)(void);
    int (*widget_get_allocated_width)(void *);
    int (*widget_get_allocated_height)(void *);
    void *(*widget_get_style_context)(void *);
    void (*render_line)(void *, void *, double, double, double, double);
    void *(*label_new)(const char *);
    void (*label_set_text)(void *,const char *);
    void (*label_set_text_with_mnemonic)(void *, const char *);
    void (*label_set_attributes)(void *, void *);
    void (*label_set_line_wrap)(void *,int);
    void (*label_set_xalign)(void *,float);
    void (*label_set_yalign)(void *,float);
    void (*widget_destroy)(void *);
    void (*widget_show)(void *);
    void (*widget_hide)(void *);
    void (*widget_set_sensitive)(void *,int);
    void (*widget_set_size_request)(void *,int,int);
    void (*widget_add_events)(void *,int);
    int (*event_get_button)(void *,unsigned *);
    void *(*object_ref_sink)(void *);
    void (*object_unref)(void *);
    unsigned long (*signal_connect_data)(void *,const char *,void (*)(void),void *,void (*)(void *,void *),int);
    int (*events_pending)(void);
    int (*main_iteration_do)(int);
    void * (*image_new)(void);
    void (*image_set_from_pixbuf)(void *, void *);
    void * (*pixbuf_scale_simple)(void *, int, int, int);
    int (*pixbuf_width)(void *);
    int (*pixbuf_height)(void *);
    void * (*object_ref)(void *);
    int (*widget_get_mapped)(void *);
    void (*object_set_data)(void *, const char *, void *);
    void (*object_set_data_full)(void *, const char *, void *, void (*)(void *));
    void * (*object_get_data)(void *, const char *);
    void (*widget_set_tooltip_text)(void *, const char *);
    void (*widget_set_halign)(void *, int);
    void (*widget_set_valign)(void *, int);
    int (*widget_get_has_window)(void *);
    void * (*widget_get_display)(void *);
    void (*display_flush)(void *);
    void (*widget_get_preferred_width)(void *, int *, int *);
    void (*widget_get_preferred_height_for_width)(void *, int, int *, int *);
    void (*widget_override_font)(void *, const void *);
    void (*widget_override_background)(void *, unsigned, const void *);
    void * (*font_description_new)(void);
    void (*font_description_free)(void *);
    void (*font_description_set_family)(void *, const char *);
    void (*font_description_set_weight)(void *, int);
    void (*font_description_set_style)(void *, int);
    void (*font_description_set_size)(void *, int);
    void *(*attr_list_new)(void);
    void (*attr_list_insert)(void *, void *);
    void (*attr_list_unref)(void *);
    void *(*attr_underline_new)(int);
    void *(*attr_strikethrough_new)(int);
    int (*event_get_coords)(void *, double *, double *);
    int (*event_get_state)(void *, unsigned *);
    void (*window_set_cursor)(void *, void *);
    void *(*window_get_cursor)(void *);
    GtkList *(*window_peek_children)(void *);
    void (*window_get_user_data)(void *, void **);
    void * (*cursor_new_from_name)(void *, const char *);
    void * (*cursor_new_from_pixbuf)(void *, void *, int, int);
    void (*window_set_functions)(void *, unsigned);
    void *(*frame_new)(const char *);
    void (*frame_set_label_widget)(void *, void *);
    void (*frame_set_shadow_type)(void *, int);
    void (*widget_override_color)(void *, unsigned, const void *);
    void (*window_raise)(void *);
    void (*window_lower)(void *);
    void *(*widget_get_toplevel)(void *);
    void *(*window_get_focus)(void *);
    void *(*widget_get_parent)(void *);
    int (*widget_is_ancestor)(void *, void *);
    int (*widget_is_visible)(void *);
    int (*widget_is_sensitive)(void *);
    void (*widget_grab_focus)(void *);
    void (*widget_set_can_focus)(void *, int);
    int (*event_get_event_type)(void *);
    uint32_t (*event_get_time)(void *);
    int (*event_get_keyval)(void *, unsigned *);
    void (*cairo_save)(void *);
    void (*cairo_restore)(void *);
    void (*cairo_set_source_rgba)(void *, double, double, double, double);
    void (*cairo_set_operator)(void *, int);
    void (*cairo_set_antialias)(void *, int);
    void (*cairo_set_line_width)(void *, double);
    void (*cairo_set_dash)(void *, const double *, int, double);
    void (*cairo_move_to)(void *, double, double);
    void (*cairo_line_to)(void *, double, double);
    void (*cairo_arc)(void *, double, double, double, double, double);
    void (*cairo_close_path)(void *);
    void (*cairo_translate)(void *, double, double);
    void (*cairo_scale)(void *, double, double);
    void (*cairo_new_path)(void *);
    void (*cairo_fill_preserve)(void *);
    void (*cairo_clip)(void *);
    void (*cairo_stroke)(void *);
    unsigned (*keyval_to_unicode)(unsigned);
} gtk;
static int initialized;
static void *library;

static int32_t initialize(void) {
    if(initialized)return 0;
    if(!library) {
        library=dlopen("libgtk-3.so.0",RTLD_NOW|RTLD_LOCAL);
        if(!library)return 429;
#define LOAD(field,name) do { *(void **)(&gtk.field)=dlsym(library,name); if(!gtk.field)goto missing; } while(0)
        LOAD(box_new,"gtk_box_new");LOAD(box_pack_start,"gtk_box_pack_start");
        LOAD(menu_bar_new,"gtk_menu_bar_new");LOAD(menu_new,"gtk_menu_new");
        LOAD(menu_item_new_with_mnemonic,"gtk_menu_item_new_with_mnemonic");
        LOAD(check_menu_item_new_with_mnemonic,"gtk_check_menu_item_new_with_mnemonic");
        LOAD(check_menu_item_set_active,"gtk_check_menu_item_set_active");
        LOAD(separator_menu_item_new,"gtk_separator_menu_item_new");
        LOAD(menu_shell_append,"gtk_menu_shell_append");LOAD(menu_item_set_submenu,"gtk_menu_item_set_submenu");
        LOAD(menu_shell_insert,"gtk_menu_shell_insert");
        LOAD(container_get_children,"gtk_container_get_children");
        LOAD(list_index,"g_list_index");
        LOAD(list_free,"g_list_free");
        LOAD(menu_item_set_label,"gtk_menu_item_set_label");LOAD(menu_item_set_use_underline,"gtk_menu_item_set_use_underline");
        LOAD(window_get_size,"gtk_window_get_size");LOAD(window_get_position,"gtk_window_get_position");
        LOAD(window_set_resizable,"gtk_window_set_resizable");LOAD(window_set_decorated,"gtk_window_set_decorated");
        LOAD(window_set_deletable,"gtk_window_set_deletable");
        LOAD(window_set_skip_taskbar_hint,"gtk_window_set_skip_taskbar_hint");
        LOAD(window_set_position,"gtk_window_set_position");LOAD(widget_get_window,"gtk_widget_get_window");
        LOAD(window_get_frame_extents,"gdk_window_get_frame_extents");LOAD(widget_queue_draw,"gtk_widget_queue_draw");
        LOAD(widget_get_mapped, "gtk_widget_get_mapped");
        LOAD(gdk_window_state, "gdk_window_get_state");
        LOAD(timeout_add_full, "g_timeout_add_full");
        LOAD(source_remove, "g_source_remove");
        LOAD(widget_get_preferred_height,"gtk_widget_get_preferred_height");
        LOAD(pixbuf_loader_new,"gdk_pixbuf_loader_new");LOAD(pixbuf_loader_write,"gdk_pixbuf_loader_write");
        LOAD(pixbuf_loader_close,"gdk_pixbuf_loader_close");LOAD(pixbuf_loader_get_pixbuf,"gdk_pixbuf_loader_get_pixbuf");
        LOAD(window_set_icon,"gtk_window_set_icon");
        LOAD(init_check,"gtk_init_check");
        LOAD(message_dialog_new,"gtk_message_dialog_new");
        LOAD(dialog_new,"gtk_dialog_new");
        LOAD(dialog_add_button,"gtk_dialog_add_button");
        LOAD(dialog_set_default_response,"gtk_dialog_set_default_response");
        LOAD(dialog_get_content_area,"gtk_dialog_get_content_area");
        LOAD(dialog_run,"gtk_dialog_run");
        LOAD(window_set_modal,"gtk_window_set_modal");
        LOAD(window_set_transient_for, "gtk_window_set_transient_for");
        LOAD(window_get_screen,"gtk_window_get_screen");
        LOAD(screen_default,"gdk_screen_get_default");
        LOAD(screen_width,"gdk_screen_get_width");
        LOAD(screen_height,"gdk_screen_get_height");
        LOAD(entry_new,"gtk_entry_new");
        LOAD(entry_set_text,"gtk_entry_set_text");
        LOAD(entry_set_max_length,"gtk_entry_set_max_length");
        LOAD(entry_get_text,"gtk_entry_get_text");
        LOAD(entry_set_activates_default,"gtk_entry_set_activates_default");
        LOAD(utf8_to_utf16,"g_utf8_to_utf16");
        LOAD(gfree,"g_free");
        LOAD(window_new,"gtk_window_new");
        LOAD(window_set_title,"gtk_window_set_title");
        LOAD(window_set_default_size,"gtk_window_set_default_size");
        LOAD(window_iconify, "gtk_window_iconify");
        LOAD(window_deiconify, "gtk_window_deiconify");
        LOAD(window_maximize, "gtk_window_maximize");
        LOAD(window_unmaximize, "gtk_window_unmaximize");
        LOAD(window_resize,"gtk_window_resize");
        LOAD(window_move,"gtk_window_move");
        LOAD(fixed_new,"gtk_fixed_new");
        LOAD(fixed_put,"gtk_fixed_put");
        LOAD(fixed_move,"gtk_fixed_move");
        LOAD(container_add,"gtk_container_add");
        LOAD(container_remove,"gtk_container_remove");
        LOAD(container_set_border_width, "gtk_container_set_border_width");
        LOAD(button_new,"gtk_button_new");
        LOAD(button_set_label,"gtk_button_set_label");
        LOAD(button_set_relief, "gtk_button_set_relief");
        LOAD(button_clicked,"gtk_button_clicked");
        LOAD(event_box_new,"gtk_event_box_new");
        LOAD(widget_get_allocated_width, "gtk_widget_get_allocated_width");
        LOAD(widget_get_allocated_height, "gtk_widget_get_allocated_height");
        LOAD(widget_get_style_context, "gtk_widget_get_style_context");
        LOAD(render_line, "gtk_render_line");
        LOAD(label_new,"gtk_label_new");
        LOAD(label_set_text,"gtk_label_set_text");
        LOAD(label_set_text_with_mnemonic, "gtk_label_set_text_with_mnemonic");
        LOAD(label_set_attributes, "gtk_label_set_attributes");
        LOAD(label_set_line_wrap,"gtk_label_set_line_wrap");
        LOAD(label_set_xalign,"gtk_label_set_xalign");
        LOAD(label_set_yalign,"gtk_label_set_yalign");
        LOAD(widget_destroy,"gtk_widget_destroy");
        LOAD(widget_show,"gtk_widget_show");
        LOAD(widget_hide,"gtk_widget_hide");
        LOAD(widget_set_sensitive,"gtk_widget_set_sensitive");
        LOAD(widget_set_size_request,"gtk_widget_set_size_request");
        LOAD(widget_add_events,"gtk_widget_add_events");
        LOAD(event_get_button,"gdk_event_get_button");
        LOAD(object_ref_sink,"g_object_ref_sink");
        LOAD(object_unref,"g_object_unref");
        LOAD(signal_connect_data,"g_signal_connect_data");
        LOAD(events_pending,"gtk_events_pending");
        LOAD(main_iteration_do,"gtk_main_iteration_do");
        LOAD(image_new, "gtk_image_new");
        LOAD(image_set_from_pixbuf, "gtk_image_set_from_pixbuf");
        LOAD(pixbuf_scale_simple, "gdk_pixbuf_scale_simple");
        LOAD(pixbuf_width, "gdk_pixbuf_get_width");
        LOAD(pixbuf_height, "gdk_pixbuf_get_height");
        LOAD(object_ref, "g_object_ref");
        LOAD(object_set_data, "g_object_set_data");
        LOAD(object_set_data_full, "g_object_set_data_full");
        LOAD(object_get_data, "g_object_get_data");
        LOAD(widget_set_tooltip_text, "gtk_widget_set_tooltip_text");
        LOAD(widget_set_halign, "gtk_widget_set_halign");
        LOAD(widget_set_valign, "gtk_widget_set_valign");
        LOAD(widget_get_has_window, "gtk_widget_get_has_window");
        LOAD(widget_get_display, "gtk_widget_get_display");
        LOAD(display_flush, "gdk_display_flush");
        LOAD(widget_get_preferred_width, "gtk_widget_get_preferred_width");
        LOAD(widget_get_preferred_height_for_width, "gtk_widget_get_preferred_height_for_width");
        LOAD(widget_override_font, "gtk_widget_override_font");
        LOAD(widget_override_background, "gtk_widget_override_background_color");
        LOAD(font_description_new, "pango_font_description_new");
        LOAD(font_description_free, "pango_font_description_free");
        LOAD(font_description_set_family, "pango_font_description_set_family");
        LOAD(font_description_set_weight, "pango_font_description_set_weight");
        LOAD(font_description_set_style, "pango_font_description_set_style");
        LOAD(font_description_set_size, "pango_font_description_set_size");
        LOAD(attr_list_new, "pango_attr_list_new");
        LOAD(attr_list_insert, "pango_attr_list_insert");
        LOAD(attr_list_unref, "pango_attr_list_unref");
        LOAD(attr_underline_new, "pango_attr_underline_new");
        LOAD(attr_strikethrough_new, "pango_attr_strikethrough_new");
        LOAD(event_get_coords, "gdk_event_get_coords");
        LOAD(event_get_state, "gdk_event_get_state");
        LOAD(window_set_cursor, "gdk_window_set_cursor");
        LOAD(window_get_cursor, "gdk_window_get_cursor");
        LOAD(window_peek_children, "gdk_window_peek_children");
        LOAD(window_get_user_data, "gdk_window_get_user_data");
        LOAD(cursor_new_from_name, "gdk_cursor_new_from_name");
        LOAD(cursor_new_from_pixbuf, "gdk_cursor_new_from_pixbuf");
        LOAD(window_set_functions, "gdk_window_set_functions");
        LOAD(frame_new, "gtk_frame_new");
        LOAD(frame_set_label_widget, "gtk_frame_set_label_widget");
        LOAD(frame_set_shadow_type, "gtk_frame_set_shadow_type");
        LOAD(widget_override_color, "gtk_widget_override_color");
        LOAD(window_raise, "gdk_window_raise");
        LOAD(window_lower, "gdk_window_lower");
        LOAD(widget_get_toplevel, "gtk_widget_get_toplevel");
        LOAD(window_get_focus, "gtk_window_get_focus");
        LOAD(widget_get_parent, "gtk_widget_get_parent");
        LOAD(widget_is_ancestor, "gtk_widget_is_ancestor");
        LOAD(widget_is_visible, "gtk_widget_is_visible");
        LOAD(widget_is_sensitive, "gtk_widget_is_sensitive");
        LOAD(widget_grab_focus, "gtk_widget_grab_focus");
        LOAD(widget_set_can_focus, "gtk_widget_set_can_focus");
        LOAD(event_get_event_type, "gdk_event_get_event_type");
        LOAD(event_get_time, "gdk_event_get_time");
        LOAD(event_get_keyval, "gdk_event_get_keyval");
        LOAD(cairo_save, "cairo_save");
        LOAD(cairo_restore, "cairo_restore");
        LOAD(cairo_set_source_rgba, "cairo_set_source_rgba");
        LOAD(cairo_set_operator, "cairo_set_operator");
        LOAD(cairo_set_antialias, "cairo_set_antialias");
        LOAD(cairo_set_line_width, "cairo_set_line_width");
        LOAD(cairo_set_dash, "cairo_set_dash");
        LOAD(cairo_move_to, "cairo_move_to");
        LOAD(cairo_line_to, "cairo_line_to");
        LOAD(cairo_arc, "cairo_arc");
        LOAD(cairo_close_path, "cairo_close_path");
        LOAD(cairo_translate, "cairo_translate");
        LOAD(cairo_scale, "cairo_scale");
        LOAD(cairo_new_path, "cairo_new_path");
        LOAD(cairo_fill_preserve, "cairo_fill_preserve");
        LOAD(cairo_clip, "cairo_clip");
        LOAD(cairo_stroke, "cairo_stroke");
        LOAD(keyval_to_unicode, "gdk_keyval_to_unicode");
#undef LOAD
    }
    if(!gtk.init_check(NULL,NULL))return 429;
    initialized=1;return 0;
missing:
    dlclose(library);library=NULL;memset(&gtk,0,sizeof(gtk));return 429;
}

/* GTK labels use UTF-8; replace unpaired surrogates, reject embedded NULs
   rather than silently truncating the native caption. */
int32_t ui_gtk_library(void **out) {
    int32_t error = initialize();
    if (error) return error;
    *out = library;
    return 0;
}

int32_t ui_gtk_utf8(char **out,const uint16_t *text,uint32_t length) {
    if((size_t)length>(SIZE_MAX-1)/3)return 7;
    char *s=malloc((size_t)length*3+1);if(!s)return 7;
    size_t n=0;
    for(uint32_t i=0;i<length;i++) {
        uint32_t c=text[i];
        if(!c){free(s);return 5;}
        if(c>=0xd800 && c<=0xdbff && i+1<length && text[i+1]>=0xdc00 && text[i+1]<=0xdfff)
            c=0x10000+((c-0xd800)<<10)+(text[++i]-0xdc00);
        else if(c>=0xd800 && c<=0xdfff)c=0xfffd;
        if(c<0x80)s[n++]=(char)c;
        else if(c<0x800){s[n++]=(char)(0xc0|(c>>6));s[n++]=(char)(0x80|(c&63));}
        else if(c<0x10000){s[n++]=(char)(0xe0|(c>>12));s[n++]=(char)(0x80|((c>>6)&63));s[n++]=(char)(0x80|(c&63));}
        else {s[n++]=(char)(0xf0|(c>>18));s[n++]=(char)(0x80|((c>>12)&63));s[n++]=(char)(0x80|((c>>6)&63));s[n++]=(char)(0x80|(c&63));}
    }
    s[n]=0;*out=s;return 0;
}
typedef struct {
    void *widget, *submenu, *shell;
    GtkWindow *window;
    int separator, checked, setting_checked, submenu_attached;
    VbaUiNotify click;
    void *context;
} GtkMenu;
static void apply_window_cursor(void *window, void *cursor) {
    const char key[] = "vambas-original-cursor";
    void *original = gtk.object_get_data(window, key);
    if (cursor) {
        if (!original) {
            original = gtk.window_get_cursor(window);
            /* The window marks an original cursor inherited from its parent. */
            gtk.object_set_data_full(window, key, original ? gtk.object_ref(original) : window,
                original ? gtk.object_unref : NULL);
        }
        gtk.window_set_cursor(window, cursor);
    } else if (original) {
        gtk.window_set_cursor(window, original == window ? NULL : original);
        gtk.object_set_data(window, key, NULL);
    }
}

/* Widgets such as GtkEntry and GtkButton also receive input in GDK child
   windows. A widget without its own drawing window can still own these. */
static void apply_input_cursors(void *window, void *widget, void *cursor) {
    for (GtkList *child = gtk.window_peek_children(window); child; child = child->next) {
        void *owner = NULL;
        gtk.window_get_user_data(child->data, &owner);
        if (owner != widget) continue;
        apply_window_cursor(child->data, cursor);
        apply_input_cursors(child->data, widget, cursor);
    }
}

static void apply_cursor(void *widget, void *data) {
    GtkInput *input = data;
    void *window = gtk.widget_get_window(widget);
    if (!window) return;
    if (gtk.widget_get_has_window(widget)) apply_window_cursor(window, input->cursor);
    apply_input_cursors(window, widget, input->cursor);
}

static void init_input(void *widget, GtkInput *input, void *context) {
    input->context = context;
    gtk.object_set_data(widget, "vambas-input", input);
    gtk.signal_connect_data(widget, "map", (void (*)(void))apply_cursor, input, NULL, 1);
}

void ui_gtk_input(void *widget, GtkInput *input) {
    init_input(widget, input, NULL);
}

/* An event handler that destroyed its widget must notice. */
void ui_gtk_end_input(void *widget) {
    gtk.object_set_data(widget, "vambas-input", NULL);
    gtk.object_set_data(widget, "vambas-form", NULL);
}

static void apply_window_functions(void *widget, void *data) {
    GtkInput *input = data;
    void *window = gtk.widget_get_window(widget);
    if (!window) return;
    /* GDK_FUNC_ALL marks the following bits as exclusions. */
    unsigned excluded = 1u;
    if (input->fixed_position) excluded |= 1u << 2;
    if (!input->minbutton) excluded |= 1u << 3;
    if (input->no_control_box) excluded |= 1u << 5;
    gtk.window_set_functions(window, excluded);
}

static int delete_window(void *widget,void *event,void *data) {
    (void)event;GtkWindow *w=data;VbaUiNotify notify=w->notify;void *context=w->context;gtk.widget_hide(widget);notify(context);return 1;
}
static void clicked(void *widget,void *data) {
    (void)widget;GtkButton *b=data;
    /* The callback may destroy b, so copy everything before calling. */
    VbaUiNotify notify=b->notify;void *context=b->context;notify(context);
}
static int focus_in(void *widget, void *event, void *data) {
    (void)event;
    GtkWindow *window = data;
    if (window->activate) window->activate(window->context);
    window = gtk.object_get_data(widget, "vambas-surface");
    if (window && window->form_focus) window->form_focus(window->context, 1);
    return 0;
}

static int focus_out(void *widget, void *event, void *data) {
    (void)event;
    GtkWindow *window = data;
    if (window->form_focus) window->form_focus(window->context, 0);
    window = gtk.object_get_data(widget, "vambas-surface");
    if (window && window->deactivate) window->deactivate(window->context);
    return 0;
}
static void window_destroy(void *window);
static int32_t window_new(
    void **out, VbaUiNotify hide, void *context, int vb6_window_class, int has_dc
) {
    (void)has_dc;
    (void)vb6_window_class;
    int32_t status=initialize();if(status)return status;
    GtkWindow *w=malloc(sizeof(*w));if(!w)return 7;
    *w=(GtkWindow){.widget=gtk.window_new(0),.fixed=gtk.fixed_new(),.notify=hide,.context=context};
    gtk.object_ref_sink(w->widget);
    w->input.minbutton = 1;
    init_input(w->widget, &w->input, context);
    gtk.signal_connect_data(w->widget, "map", (void (*)(void))apply_window_functions, &w->input, NULL, 0);
    gtk.window_set_default_size(w->widget,400,240);
    w->box=gtk.box_new(1,0);w->bar=gtk.menu_bar_new();w->input.bar=w->bar;
    gtk.container_add(w->widget,w->box);gtk.box_pack_start(w->box,w->bar,0,0,0);
    gtk.box_pack_start(w->box,w->fixed,1,1,0);gtk.widget_show(w->box);gtk.widget_show(w->fixed);
    gtk.signal_connect_data(w->widget,"focus-in-event",(void (*)(void))focus_in,w,NULL,0);
    gtk.signal_connect_data(w->widget,"focus-out-event",(void (*)(void))focus_out,w,NULL,0);
    gtk.signal_connect_data(w->widget,"delete-event",(void (*)(void))delete_window,w,NULL,0);
    status = ui_gtk_drawing_new(w);
    if (status) {
        window_destroy(w);
        return status;
    }
    gtk.object_set_data(w->widget, "vambas-surface", w);
    *out=w;return 0;
}
static void window_destroy(void *window) {
    GtkWindow *w=window;
    if (w->post) gtk.source_remove(w->post);
    gtk.object_set_data(w->widget, "vambas-surface", NULL);
    ui_gtk_end_input(w->widget);
    gtk.widget_destroy(w->widget);gtk.object_unref(w->widget);
    if (w->input.cursor) gtk.object_unref(w->input.cursor);
    free(w);
}

static int32_t picturebox_new(void **out, void *container) {
    GtkWindow *box = malloc(sizeof(*box));
    if (!box) return 7;
    *box = (GtkWindow){
        .widget = gtk.event_box_new(), .fixed = gtk.fixed_new(),
        .parent_fixed = ((GtkWindow *)container)->fixed, .picture_widget = gtk.image_new(),
        .shape_widget = gtk.image_new(),
    };
    gtk.object_ref_sink(box->widget);
    init_input(box->widget, &box->input, NULL);
    gtk.widget_set_can_focus(box->widget, 1);
    gtk.fixed_put(box->parent_fixed, box->widget, 0, 0);
    gtk.container_add(box->widget, box->fixed);
    gtk.fixed_put(box->fixed, box->picture_widget, 0, 0);
    gtk.fixed_put(box->fixed, box->shape_widget, 0, 0);
    gtk.widget_show(box->picture_widget);
    gtk.widget_show(box->shape_widget);
    gtk.widget_show(box->fixed);
    int32_t error = ui_gtk_drawing_new(box);
    if (error) {
        window_destroy(box);
        return error;
    }
    gtk.object_set_data(box->widget, "vambas-surface", box);
    *out = box;
    return 0;
}

static int32_t control_reparent(
    void *handle, void *container, int32_t left, int32_t top, int hosts_children
) {
    GtkWindow *parent = container;
    void **fixed;
    void *widget;
    if (hosts_children) {
        GtkWindow *child = handle;
        fixed = &child->parent_fixed;
        widget = child->widget;
    } else {
        GtkButton *child = handle;
        fixed = &child->fixed;
        widget = child->widget;
    }
    gtk.container_remove(*fixed, widget);
    gtk.fixed_put(parent->fixed, widget, left, top);
    *fixed = parent->fixed;
    return 0;
}

static int32_t window_title(void *window,const uint16_t *text,uint32_t length) {
    char *s=NULL;int32_t status=ui_gtk_utf8(&s,text,length);if(status)return status;
    gtk.window_set_title(((GtkWindow*)window)->widget,s);free(s);return 0;
}
static void window_visible(void *window,int visible) {
    void *widget=((GtkWindow*)window)->widget;
    if(visible)gtk.widget_show(widget);else gtk.widget_hide(widget);
}
static int32_t window_owner(void *window, void *owner_window) {
    GtkWindow *form = window;
    GtkWindow *owner = owner_window;
    gtk.window_set_transient_for(form->widget, owner ? owner->widget : NULL);
    return 0;
}
static void window_enable(void *window, int enabled) {
    GtkWindow *form = window;
    gtk.widget_set_sensitive(form->widget, enabled);
}

static int32_t window_tooltip(void *window, const VbaString *text) {
    GtkWindow *control = window;
    char *value;
    int32_t status = ui_gtk_utf8(&value, text->data, vbvrt_bstr_len(text->data));
    if (status) return status;
    gtk.widget_set_tooltip_text(control->widget, value[0] ? value : NULL);
    free(value);
    return 0;
}
static int32_t button_new(void **out,void *window,VbaUiNotify click,void *context) {
    GtkButton *b=malloc(sizeof(*b));if(!b)return 7;
    *b=(GtkButton){.widget=gtk.button_new(),.fixed=((GtkWindow*)window)->fixed,.notify=click,.context=context};
    gtk.object_ref_sink(b->widget);gtk.fixed_put(b->fixed,b->widget,0,0);
    init_input(b->widget, &b->input, context);
    gtk.signal_connect_data(b->widget,"clicked",(void (*)(void))clicked,b,NULL,0);
    *out=b;return 0;
}
void ui_gtk_destroy(void *button) {
    GtkButton *b=button;
    ui_gtk_end_input(b->widget);
    gtk.widget_destroy(b->widget);gtk.object_unref(b->widget);
    if (b->input.cursor) gtk.object_unref(b->input.cursor);
    free(b);
}
static int32_t button_update(void *button,const uint16_t *text,uint32_t length,VbaUiRect rect,int enabled,int visible) {
    char *s=NULL;int32_t status=ui_gtk_utf8(&s,text,length);if(status)return status;
    GtkButton *b=button;gtk.button_set_label(b->widget,s);free(s);
    gtk.fixed_move(b->fixed,b->widget,rect.left,rect.top);
    gtk.widget_set_size_request(b->widget,rect.width,rect.height);
    gtk.widget_set_sensitive(b->widget,enabled);
    if(visible)gtk.widget_show(b->widget);else gtk.widget_hide(b->widget);
    return 0;
}

static void button_appearance(void *handle, int flat) {
    GtkButton *button = handle;
    gtk.button_set_relief(button->widget, flat ? 2 : 0); /* GTK_RELIEF_NONE / NORMAL */
}

static int draw_label_border(void *widget, void *drawing, void *context) {
    GtkButton *label = context;
    if (!label->label_border) return 0;
    void *style = gtk.widget_get_style_context(widget);
    int right = gtk.widget_get_allocated_width(widget) - 1;
    int bottom = gtk.widget_get_allocated_height(widget) - 1;
    if (right < 0 || bottom < 0) return 0;
    gtk.render_line(style, drawing, 0, 0, right, 0);
    gtk.render_line(style, drawing, 0, bottom, right, bottom);
    gtk.render_line(style, drawing, 0, 0, 0, bottom);
    gtk.render_line(style, drawing, right, 0, right, bottom);
    return 0;
}

static int32_t event_box_new(
    void **out, void *window, VbaUiNotify click, void *context, int image
) {
    GtkButton *b = malloc(sizeof(*b));
    if (!b) return 7;
    *b = (GtkButton){
        .widget = gtk.event_box_new(), .fixed = ((GtkWindow *)window)->fixed,
        .notify = click, .context = context, .label = image ? gtk.image_new() : gtk.label_new(""),
    };
    gtk.object_ref_sink(b->widget);
    gtk.fixed_put(b->fixed, b->widget, 0, 0);
    init_input(b->widget, &b->input, context);
    if (image) {
        gtk.widget_set_halign(b->label, 1); /* GTK_ALIGN_START */
        gtk.widget_set_valign(b->label, 1);
    } else {
        gtk.label_set_xalign(b->label, 0);
        gtk.label_set_yalign(b->label, 0);
        gtk.signal_connect_data(b->widget, "draw", (void (*)(void))draw_label_border, b, NULL, 1); /* G_CONNECT_AFTER */
    }
    gtk.container_add(b->widget, b->label);
    gtk.widget_show(b->label);
    *out = b;
    return 0;
}

static int32_t label_new(void **out, void *window, VbaUiNotify click, void *context) {
    return event_box_new(out, window, click, context, 0);
}

static int32_t image_new(void **out, void *window, VbaUiNotify click, void *context) {
    return event_box_new(out, window, click, context, 1);
}

static void control_geometry(GtkButton *control, VbaUiRect rect, int enabled, int visible) {
    gtk.fixed_move(control->fixed, control->widget, rect.left, rect.top);
    gtk.widget_set_size_request(control->widget, rect.width, rect.height);
    gtk.widget_set_sensitive(control->widget, enabled);
    if (visible) gtk.widget_show(control->widget);
    else gtk.widget_hide(control->widget);
}

static int32_t label_update(void *label,const uint16_t *text,uint32_t length,VbaUiRect rect,int enabled,int visible) {
    char *s=NULL;int32_t status=ui_gtk_utf8(&s,text,length);if(status)return status;
    GtkButton *b=label;gtk.label_set_text(b->label,s);free(s);
    gtk.fixed_move(b->fixed,b->widget,rect.left,rect.top);
    gtk.widget_set_size_request(b->widget,rect.width,rect.height);
    gtk.widget_set_sensitive(b->widget,enabled);
    if(visible)gtk.widget_show(b->widget);else gtk.widget_hide(b->widget);
    return 0;
}
static void *native_handle(void *control){return *(void**)control;}
static void pump(void){if(!initialized)return;for(int i=0;i<256 && gtk.events_pending();i++)gtk.main_iteration_do(0);}
static int32_t wait_event(void){gtk.main_iteration_do(1);return 0;}
static int32_t window_bounds(void *window,VbaUiRect rect,int position) {
    void *widget=((GtkWindow*)window)->widget;
    gtk.window_set_default_size(widget,rect.width,rect.height);
    gtk.window_resize(widget,rect.width>0?rect.width:1,rect.height>0?rect.height:1);
    if(position)gtk.window_move(widget,rect.left,rect.top);
    return 0;
}

static void window_events(void *window,VbaUiNotify activate,VbaUiNotify deactivate){GtkWindow *w=window;w->activate=activate;w->deactivate=deactivate;}
static void size_allocate(void *widget, const VbaUiRect *allocation, void *context) {
    (void)widget;
    GtkWindow *w = context;
    w->resize(w->context, allocation->width, allocation->height);
}
static void window_resize_events(void *window, VbaUiResize resize) {
    GtkWindow *w = window;
    w->resize = resize;
    gtk.signal_connect_data(w->fixed, "size-allocate", (void (*)(void))size_allocate, w, NULL, 0);
}
static int32_t window_geometry(void *window,VbaUiRect *outer,VbaUiRect *client) {
 GtkWindow *w=window;int width,height,x,y;gtk.window_get_size(w->widget,&width,&height);gtk.window_get_position(w->widget,&x,&y);
 *outer=(VbaUiRect){x,y,width,height};
 void *native=gtk.widget_get_window(w->widget);if(native)gtk.window_get_frame_extents(native,outer);
 int menu_height=0;if(w->menus)gtk.widget_get_preferred_height(w->bar,NULL,&menu_height);
 *client=(VbaUiRect){x,y,width,height>menu_height?height-menu_height:0};return 0;
}
static int32_t window_outer(void *window, VbaUiRect wanted, int position) {
    GtkWindow *w = window;
    VbaUiRect outer, client;
    window_geometry(window, &outer, &client);
    int width, height;
    gtk.window_get_size(w->widget, &width, &height);
    width += wanted.width - outer.width;
    height += wanted.height - outer.height;
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    gtk.window_set_default_size(w->widget, width, height);
    gtk.window_resize(w->widget, width, height);
    if (position) {
        gtk.window_set_position(w->widget, 0);
        gtk.window_move(w->widget, wanted.left, wanted.top);
    }
    return 0;
}
static int32_t window_style(
    void *window, int border, int maxbutton, int startup, int control_box, int moveable, int show_in_taskbar
) {
    (void)maxbutton;
    GtkWindow *w = window;
    w->input.fixed_position = !moveable;
    w->input.no_control_box = !control_box;
    apply_window_functions(w->widget, &w->input);
    gtk.window_set_decorated(w->widget, border != 0);
    gtk.window_set_resizable(w->widget, border == 2 || border == 5);
    gtk.window_set_deletable(w->widget, control_box);
    gtk.window_set_skip_taskbar_hint(w->widget, !show_in_taskbar);
    gtk.window_set_position(w->widget, startup == 1 || startup == 2 ? 1 : 0);
    return 0;
}
static int32_t window_dc(void *window,int autoredraw,void **out){(void)window;(void)autoredraw;(void)out;return 453;}
static int32_t window_autoredraw(void *window, int enabled) {
    ui_gtk_drawing_autoredraw(window, enabled);
    return 0;
}

void ui_gtk_client(GtkWindow *window, int *width, int *height) {
    *width = window->inner_width;
    *height = window->inner_height;
    if (window->shape_widget) return;
    VbaUiRect outer, client;
    window_geometry(window, &outer, &client);
    *width = client.width;
    *height = client.height;
}
static int draw_paint(void *widget, void *cairo, void *data) {
    (void)widget;
    (void)cairo;
    GtkWindow *window = data;
    if (window->painted) {
        window->painted = 0;
        return 0;
    }
    if (!ui_gtk_drawing_needs_paint(window)) return 0;
    if (window->paint) window->paint(window->paint_context, NULL); /* There is no Windows DC. */
    return 0;
}

static void window_paint_events(void *handle, void (*paint)(void *context, void *dc), void *context) {
    GtkWindow *window = handle;
    if (!window->paint) {
        gtk.signal_connect_data(window->widget, "draw", (void (*)(void))draw_paint, window, NULL, 0);
    }
    window->paint = paint;
    window->paint_context = context;
    gtk.object_set_data(window->widget, "vambas-paint", window);
}

static int32_t window_refresh(void *handle) {
    void *widget = ((GtkWindow *)handle)->widget;
    gtk.widget_queue_draw(widget);
    GtkWindow *surface = gtk.object_get_data(widget, "vambas-surface");
    if (surface) ui_gtk_drawing_refresh(surface);
    GtkWindow *window = gtk.object_get_data(widget, "vambas-paint");
    if (!window || !gtk.widget_get_mapped(widget)) return 0;
    window->painted = 1;
    window->paint(window->paint_context, NULL);
    return 0;
}

static int32_t load_pixbuf(void **out, const uint8_t *data, size_t size) {
    void *loader = gtk.pixbuf_loader_new();
    if (!loader) return 7;
    int ok = gtk.pixbuf_loader_write(loader, data, size, NULL);
    if (!gtk.pixbuf_loader_close(loader, NULL)) ok = 0;
    void *pixbuf = ok ? gtk.pixbuf_loader_get_pixbuf(loader) : NULL;
    if (pixbuf) gtk.object_ref(pixbuf);
    gtk.object_unref(loader);
    if (!pixbuf) return 481;
    *out = pixbuf;
    return 0;
}

int32_t ui_gtk_decode_picture(void **out, const VbaUiPicture *picture) {
    if (picture->bitmap) return ui_gtk_bitmap_pixbuf(out, picture->bitmap);
    if (picture->bitmap_width) {
        VbaUiCanvas canvas;
        int32_t error = ui_picture_pixels(&canvas, picture);
        if (error) return error;
        error = ui_gtk_canvas_pixbuf(out, &canvas);
        free(canvas.pixels);
        return error;
    }
    uint8_t *copy = NULL;
    const uint8_t *data = picture->data;
    if (picture->cursor) {
        copy = malloc(picture->size);
        if (!copy) return 7;
        memcpy(copy, data, picture->size);
        /* The pixbuf ICO loader uses the same bitmap data. Replace the
           directory entry's hotspot with ICO planes and bit depth. */
        copy[2] = 1;
        unsigned count = copy[4] | copy[5] << 8;
        for (unsigned i = 0; i < count; i++) {
            uint8_t *entry = copy + 6 + i * 16;
            entry[4] = 1;
            entry[5] = 0;
            entry[6] = 0;
            entry[7] = 0;
        }
        data = copy;
    }
    int32_t error = load_pixbuf(out, data, picture->size);
    free(copy);
    return error == 481 ? 380 : error;
}

static int32_t picture_decode(VbaUiCanvas *out, const uint8_t *data, size_t size) {
    int32_t error = initialize();
    if (error) return error;
    void *pixbuf;
    error = load_pixbuf(&pixbuf, data, size);
    if (error) return error;
    error = ui_gtk_pixbuf_canvas(out, pixbuf);
    gtk.object_unref(pixbuf);
    return error;
}

static int32_t window_icon(void *window, const uint8_t *data, size_t size) {
    GtkWindow *w = window;
    void *pixbuf = NULL;
    if (data) {
        VbaUiPicture picture = {.data = data, .size = size};
        int32_t error = ui_gtk_decode_picture(&pixbuf, &picture);
        if (error) return error;
    }
    gtk.window_set_icon(w->widget, pixbuf);
    if (pixbuf) gtk.object_unref(pixbuf);
    return 0;
}

static int32_t window_picture(void *handle, const VbaUiPicture *picture) {
    GtkWindow *window = handle;
    const VbaUiPicture *previous = window->picture;
    window->picture = picture;
    int32_t error = ui_gtk_drawing_picture(window);
    if (error) window->picture = previous;
    return error;
}

static int max_int(int a, int b) {
    return a > b ? a : b;
}

static int32_t picturebox_update(
    void *handle, const VbaUiPicture *picture, VbaObject *foreign, VbaUiRect bounds,
    int enabled, int visible, int border, int appearance, int autoredraw
) {
    if (foreign) return 13;
    GtkWindow *box = handle;
    int picture_changed = picture != box->picture;
    if (picture_changed) {
        void *pixbuf = NULL;
        if (picture && (picture->data || picture->bitmap)) {
            int32_t status = ui_gtk_decode_picture(&pixbuf, picture);
            if (status) return status;
        }
        gtk.image_set_from_pixbuf(box->picture_widget, pixbuf);
        if (pixbuf) gtk.object_unref(pixbuf);
        box->picture = picture;
    }
    int inset = border ? appearance ? 2 : 1 : 0;
    /* Another border erases what was drawn without AutoRedraw. */
    if (inset != box->inset) ui_gtk_drawing_refresh(box);
    box->inset = inset;
    box->inner_width = max_int(bounds.width - 2 * inset, 0);
    box->inner_height = max_int(bounds.height - 2 * inset, 0);
    if (picture_changed) { /* Its image has the new size. */
        int32_t status = ui_gtk_drawing_picture(box);
        if (status) return status;
    }
    ui_gtk_drawing_autoredraw(box, autoredraw);
    gtk.container_set_border_width(box->widget, inset);
    gtk.widget_set_size_request(box->shape_widget, box->inner_width, box->inner_height);
    gtk.fixed_move(box->parent_fixed, box->widget, bounds.left, bounds.top);
    gtk.widget_set_size_request(box->widget, bounds.width, bounds.height);
    gtk.widget_set_sensitive(box->widget, enabled);
    if (visible) gtk.widget_show(box->widget);
    else gtk.widget_hide(box->widget);
    return 0;
}

static int32_t picturebox_repaint(void *handle, int renew) {
    int32_t status = renew ? ui_gtk_drawing_picture(handle) : 0;
    if (!status) ui_gtk_drawing_refresh(handle);
    return status;
}

static int32_t image_update(
    void *handle, const VbaUiPicture *picture, VbaObject *foreign, VbaUiRect rect,
    int enabled, int visible, int stretch, int border, int appearance
) {
    if (foreign) return 13;
    GtkButton *image = handle;
    void *pixbuf = NULL;
    if (picture && (picture->data || picture->bitmap) && visible) {
        int32_t error = ui_gtk_decode_picture(&pixbuf, picture);
        if (error) return error;
        if (stretch && rect.width > 0 && rect.height > 0) {
            void *scaled = gtk.pixbuf_scale_simple(pixbuf, rect.width, rect.height, 2); /* bilinear */
            gtk.object_unref(pixbuf);
            if (!scaled) return 7;
            pixbuf = scaled;
        }
    }
    gtk.image_set_from_pixbuf(image->label, pixbuf);
    if (pixbuf) gtk.object_unref(pixbuf);
    gtk.container_set_border_width(image->widget, border ? appearance ? 2 : 1 : 0);
    control_geometry(image, rect, enabled, visible);
    return 0;
}

static char *mnemonic_text(const char *caption) {
    size_t length = strlen(caption);
    if (length > (SIZE_MAX - 1) / 2) return NULL;
    char *result = malloc(length * 2 + 1);
    if (!result) return NULL;
    size_t to = 0;
    for (size_t i = 0; i < length; i++) {
        char c = caption[i];
        if (c == '&' && caption[i + 1] == '&') {
            i++;
        } else if (c == '&' && caption[i + 1]) {
            c = '_';
        } else if (c == '_') {
            result[to++] = '_';
        }
        result[to++] = c;
    }
    result[to] = 0;
    return result;
}

static void override_font(void *widget, const VbaUiFont *font, const char *family) {
    void *description = gtk.font_description_new();
    gtk.font_description_set_family(description, family[0] ? family : "Arial");
    gtk.font_description_set_size(description, (int)(font->size * 1024 / 10000));
    gtk.font_description_set_weight(description, font->weight);
    gtk.font_description_set_style(description, font->italic ? 2 : 0);
    gtk.widget_override_font(widget, description);
    /* The style shows the font only later, but the text height decides sizes now. */
    gtk.object_set_data_full(widget, "vambas-font", description, gtk.font_description_free);
}

/* The widget that shows a control's text, which is not always its outer one. */
static void *text_widget(void *control) {
    void *widget = native_handle(control);
    void *text = gtk.object_get_data(widget, "vambas-text");
    return text ? text : widget;
}

/* The widget inside a control that has the focus and the input. */
static void *input_widget(void *control) {
    void *widget = native_handle(control);
    void *inner = gtk.object_get_data(widget, "vambas-focus");
    return inner ? inner : widget;
}

static int32_t control_font(void *control, const VbaUiFont *font) {
    char *family = NULL;
    int32_t error = ui_gtk_utf8(&family, font->name.data, vbvrt_bstr_len(font->name.data));
    if (error) return error;
    override_font(text_widget(control), font, family);
    free(family);
    return 0;
}

/* GTK has no counterpart of the Windows system colours. These are their usual values. */
int32_t ui_gtk_color(uint32_t *out, int32_t value) {
    static const uint32_t system_colors[] = {
        0xc8c8c8, 0x000000, 0xd1b499, 0xdbcdbf, 0xf0f0f0, 0xffffff, 0x646464, 0x000000, 0x000000,
        0x000000, 0xb4b4b4, 0xfcf7f4, 0xababab, 0xd77800, 0xffffff, 0xf0f0f0, 0xa0a0a0, 0x6d6d6d,
        0x000000, 0x000000, 0xffffff, 0x696969, 0xe3e3e3, 0x000000, 0xe1ffff,
    };
    uint32_t color = (uint32_t)value;
    if (color >> 24 == 0x80) {
        color &= UINT32_C(0xffffff);
        if (color >= sizeof(system_colors) / sizeof(system_colors[0])) return 380;
        color = system_colors[color];
    } else if (color >> 24) {
        return 380;
    }
    /* The table has blue in the highest byte, as OLE_COLOR does. */
    *out = color;
    return 0;
}

static int32_t resolve_color(double *rgba, int32_t value) {
    uint32_t color;
    int32_t error = ui_gtk_color(&color, value);
    if (error) return error;
    rgba[0] = (color & 255) / 255.0;
    rgba[1] = ((color >> 8) & 255) / 255.0;
    rgba[2] = ((color >> 16) & 255) / 255.0;
    rgba[3] = 1;
    return 0;
}

static int32_t control_colors(void *control, int32_t back, int32_t fore) {
    double background[4], foreground[4];
    int32_t error = resolve_color(background, back);
    if (!error) error = resolve_color(foreground, fore);
    if (error || !control) return error;
    gtk.widget_override_background(native_handle(control), 0, background);
    gtk.widget_override_color(text_widget(control), 0, foreground);
    return 0;
}

typedef struct {
    void (*draw)(void *context, void *canvas);
    void *context;
} GtkShapes;

static int draw_shapes(void *widget, void *cairo, void *data) {
    (void)widget;
    GtkShapes *shapes = data;
    shapes->draw(shapes->context, cairo);
    return 0;
}

static void end_shapes(void *data, void *closure) {
    (void)closure;
    free(data);
}

static void window_shapes(void *window, void (*draw)(void *context, void *canvas), void *context, int passive) {
    void *widget = *(void **)window;
    if (!passive) {
        GtkWindow *container = window;
        widget = container->shape_widget ? container->shape_widget : container->fixed;
    }
    GtkShapes *shapes = gtk.object_get_data(widget, "vambas-shapes");
    if (!shapes) {
        shapes = malloc(sizeof(*shapes));
        if (!shapes) return;
        /* On a container before its children, and on a label after its text. */
        gtk.signal_connect_data(
            widget, "draw", (void (*)(void))draw_shapes, shapes, end_shapes,
            passive || widget != ((GtkWindow *)window)->fixed
        );
        gtk.object_set_data(widget, "vambas-shapes", shapes);
    }
    *shapes = (GtkShapes){draw, context};
}

static void window_invalidate(void *window) {
    gtk.widget_queue_draw(*(void **)window);
}

static void shape_source(void *cairo, int32_t value) {
    double color[4] = {0, 0, 0, 1};
    (void)resolve_color(color, value);
    gtk.cairo_set_source_rgba(cairo, color[0], color[1], color[2], color[3]);
}

static void shape_path(void *cairo, const VbaUiShape *shape, double inset) {
    const double turn = 1.5707963267948966;
    double left = shape->left + inset, top = shape->top + inset;
    double right = shape->right - 1 + inset, bottom = shape->bottom - 1 + inset;
    gtk.cairo_new_path(cairo);
    if (shape->shape == 2 || shape->shape == 3) {
        double width = (right - left) / 2, height = (bottom - top) / 2;
        if (width <= 0 || height <= 0) return;
        gtk.cairo_save(cairo);
        gtk.cairo_translate(cairo, left + width, top + height);
        gtk.cairo_scale(cairo, width, height);
        gtk.cairo_arc(cairo, 0, 0, 1, 0, 4 * turn);
        gtk.cairo_restore(cairo);
        gtk.cairo_close_path(cairo);
        return;
    }
    double radius = shape->corner / 2.0;
    if (!shape->corner) {
        gtk.cairo_move_to(cairo, left, top);
        gtk.cairo_line_to(cairo, right, top);
        gtk.cairo_line_to(cairo, right, bottom);
        gtk.cairo_line_to(cairo, left, bottom);
    } else {
        gtk.cairo_arc(cairo, right - radius, top + radius, radius, -turn, 0);
        gtk.cairo_arc(cairo, right - radius, bottom - radius, radius, 0, turn);
        gtk.cairo_arc(cairo, left + radius, bottom - radius, radius, turn, 2 * turn);
        gtk.cairo_arc(cairo, left + radius, top + radius, radius, 2 * turn, 3 * turn);
    }
    gtk.cairo_close_path(cairo);
}

/* Hatches are 8 pixels apart, as in Windows. */
static void shape_hatch(void *cairo, const VbaUiShape *shape) {
    int style = shape->fill_style;
    int left = shape->left, top = shape->top, right = shape->right, bottom = shape->bottom;
    int height = bottom - top;
    gtk.cairo_save(cairo);
    gtk.cairo_clip(cairo);
    gtk.cairo_set_line_width(cairo, 1);
    gtk.cairo_new_path(cairo);
    if (style == 2 || style == 6) {
        for (int y = top + (7 - (top & 7)); y < bottom; y += 8) {
            gtk.cairo_move_to(cairo, left, y + 0.5);
            gtk.cairo_line_to(cairo, right, y + 0.5);
        }
    }
    if (style == 3 || style == 6) {
        for (int x = left + (7 - (left & 7)); x < right; x += 8) {
            gtk.cairo_move_to(cairo, x + 0.5, top);
            gtk.cairo_line_to(cairo, x + 0.5, bottom);
        }
    }
    if (style == 4 || style == 7) {
        for (int x = left - height - ((left - height - top) & 7); x < right; x += 8) {
            gtk.cairo_move_to(cairo, x, top);
            gtk.cairo_line_to(cairo, x + height, bottom);
        }
    }
    if (style == 5 || style == 7) {
        for (int x = left - ((left + top) & 7); x < right + height; x += 8) {
            gtk.cairo_move_to(cairo, x, top);
            gtk.cairo_line_to(cairo, x - height, bottom);
        }
    }
    gtk.cairo_stroke(cairo);
    gtk.cairo_restore(cairo);
}

/* Cairo has no counterpart of most raster operations. The others draw normally. */
static int shape_mode(void *cairo, int mode, int32_t *color) {
    enum { DIFFERENCE = 23 }; /* CAIRO_OPERATOR_DIFFERENCE */
    if (mode == 11) return 0;
    if (mode == 1) *color = 0;
    if (mode == 16 || mode == 6) *color = 0xffffff;
    if (mode == 6 || mode == 7) gtk.cairo_set_operator(cairo, DIFFERENCE);
    return 1;
}

static void draw_shape(void *canvas, const VbaUiShape *shape) {
    static const double dashes[][6] = {{18, 6}, {3, 3}, {9, 6, 3, 6}, {9, 3, 3, 3, 3, 3}};
    static const int lengths[] = {2, 2, 4, 6};
    int32_t back = shape->back_color, fill = shape->fill_color, border = shape->border_color;
    gtk.cairo_save(canvas);
    if (!shape_mode(canvas, shape->draw_mode, &back)) {
        gtk.cairo_restore(canvas);
        return;
    }
    shape_mode(canvas, shape->draw_mode, &fill);
    shape_mode(canvas, shape->draw_mode, &border);
    if (shape->line) {
        gtk.cairo_new_path(canvas);
        gtk.cairo_move_to(canvas, shape->left + 0.5, shape->top + 0.5);
        gtk.cairo_line_to(canvas, shape->right + 0.5, shape->bottom + 0.5);
    } else {
        shape_path(canvas, shape, 0.5);
        if (!shape->fill_style || shape->opaque) {
            shape_source(canvas, shape->fill_style ? back : fill);
            gtk.cairo_fill_preserve(canvas);
        }
        if (shape->fill_style > 1) {
            shape_source(canvas, fill);
            shape_hatch(canvas, shape);
            shape_path(canvas, shape, 0.5);
        }
    }
    if (shape->border_style) {
        int dash = shape->border_style - 2;
        shape_source(canvas, border);
        gtk.cairo_set_line_width(canvas, shape->border_width);
        if (shape->border_width == 1 && dash >= 0 && dash < 4) {
            gtk.cairo_set_dash(canvas, dashes[dash], lengths[dash], 0);
        }
        if (shape->line && (shape->left == shape->right || shape->top == shape->bottom)) {
            gtk.cairo_set_antialias(canvas, 1); /* CAIRO_ANTIALIAS_NONE */
        }
        gtk.cairo_stroke(canvas);
    }
    gtk.cairo_restore(canvas);
}

static int32_t frame_new(void **out, void *container) {
    GtkWindow *box = malloc(sizeof(*box));
    if (!box) return 7;
    /* The frame is a backdrop, so that child positions count from its corner. */
    *box = (GtkWindow){
        .widget = gtk.event_box_new(), .fixed = gtk.fixed_new(),
        .parent_fixed = ((GtkWindow *)container)->fixed, .picture_widget = gtk.frame_new(NULL),
    };
    void *caption = gtk.label_new("");
    gtk.frame_set_label_widget(box->picture_widget, caption);
    gtk.object_ref_sink(box->widget);
    init_input(box->widget, &box->input, NULL);
    gtk.object_set_data(box->widget, "vambas-text", caption);
    gtk.fixed_put(box->parent_fixed, box->widget, 0, 0);
    gtk.container_add(box->widget, box->fixed);
    gtk.fixed_put(box->fixed, box->picture_widget, 0, 0);
    gtk.widget_show(caption);
    gtk.widget_show(box->fixed);
    *out = box;
    return 0;
}

static int32_t frame_update(
    void *handle, const uint16_t *text, uint32_t length, VbaUiRect rect,
    int enabled, int visible, int border, int appearance
) {
    (void)appearance;
    GtkWindow *box = handle;
    char *caption;
    int32_t error = ui_gtk_utf8(&caption, text, length);
    if (error) return error;
    char *converted = mnemonic_text(caption);
    free(caption);
    if (!converted) return 7;
    gtk.label_set_text_with_mnemonic(text_widget(box), converted);
    free(converted);
    /* VB6 draws neither the border nor the caption without a border. */
    if (border) gtk.widget_show(box->picture_widget);
    else gtk.widget_hide(box->picture_widget);
    gtk.fixed_move(box->parent_fixed, box->widget, rect.left, rect.top);
    gtk.widget_set_size_request(box->widget, rect.width, rect.height);
    gtk.widget_set_size_request(box->picture_widget, rect.width, rect.height);
    gtk.widget_set_sensitive(box->widget, enabled);
    if (visible) gtk.widget_show(box->widget);
    else gtk.widget_hide(box->widget);
    return 0;
}

static int window_contains_focus(void *control) {
    void *widget = native_handle(control);
    void *focus = gtk.window_get_focus(gtk.widget_get_toplevel(widget));
    return focus && (focus == widget || gtk.widget_is_ancestor(focus, widget));
}

static int32_t window_set_focus(void *control) {
    void *widget = native_handle(control);
    if (!gtk.widget_is_visible(widget) || !gtk.widget_is_sensitive(widget)) return 5;
    gtk.widget_grab_focus(input_widget(control));
    return window_contains_focus(control) ? 0 : 5;
}

static int32_t window_zorder(void *control, int front) {
    void *widget = native_handle(control);
    void *window = gtk.widget_get_has_window(widget) ? gtk.widget_get_window(widget) : NULL;
    if (!window) return 0;
    if (front) gtk.window_raise(window);
    else gtk.window_lower(window);
    return 0;
}

static int32_t label_render(
    void *handle, const uint16_t *text, uint32_t length, VbaUiRect *rect,
    int enabled, int visible, const VbaUiLabel *style, const VbaUiFont *font
) {
    char *caption = NULL, *tooltip = NULL, *family = NULL;
    int32_t error = ui_gtk_utf8(&caption, text, length);
    if (!error) error = ui_gtk_utf8(&tooltip, style->tooltip.data, vbvrt_bstr_len(style->tooltip.data));
    if (!error) error = ui_gtk_utf8(&family, font->name.data, vbvrt_bstr_len(font->name.data));
    if (!error && style->mnemonic) {
        char *converted = mnemonic_text(caption);
        free(caption);
        caption = converted;
        if (!caption) error = 7;
    }
    if (error) {
        free(caption);
        free(tooltip);
        free(family);
        return error;
    }
    GtkButton *label = handle;
    // Pango markup normalizes carriage returns. Apply styling to literal text.
    if (style->mnemonic) {
        gtk.label_set_text_with_mnemonic(label->label, caption);
    } else {
        gtk.label_set_text(label->label, caption);
    }
    free(caption);

    void *attributes = NULL;
    if (font->underline || font->strikethrough) {
        attributes = gtk.attr_list_new();
        if (font->underline) {
            gtk.attr_list_insert(attributes, gtk.attr_underline_new(1)); /* PANGO_UNDERLINE_SINGLE */
        }
        if (font->strikethrough) {
            gtk.attr_list_insert(attributes, gtk.attr_strikethrough_new(1));
        }
    }
    gtk.label_set_attributes(label->label, attributes);
    if (attributes) gtk.attr_list_unref(attributes);

    override_font(label->label, font, family);
    free(family);
    gtk.widget_set_tooltip_text(label->widget, tooltip[0] ? tooltip : NULL);
    free(tooltip);

    static const float alignment[] = {0, 1, 0.5};
    gtk.label_set_xalign(label->label, alignment[style->alignment]);
    gtk.label_set_line_wrap(label->label, style->wordwrap != 0);
    double transparent[4] = {0, 0, 0, 0};
    gtk.widget_override_background(label->widget, 0, style->backstyle ? NULL : transparent);
    label->label_border = style->border;
    gtk.container_set_border_width(label->widget, style->border);
    gtk.widget_queue_draw(label->widget);
    if (style->autosize) {
        int edge = 2 * style->border;
        if (style->wordwrap) {
            int width = rect->width > edge ? rect->width - edge : 0;
            gtk.widget_get_preferred_height_for_width(label->label, width, NULL, &rect->height);
        } else {
            gtk.widget_get_preferred_width(label->label, NULL, &rect->width);
            gtk.widget_get_preferred_height(label->label, NULL, &rect->height);
            rect->width += edge;
        }
        rect->height += edge;
    }
    control_geometry(label, *rect, enabled, visible);
    return 0;
}

static int16_t event_modifiers(unsigned state) {
    return (state & 1 ? 1 : 0) | (state & (1 << 2) ? 2 : 0) | (state & (1 << 3) ? 4 : 0);
}

static int report_mouse(
    GtkInput *input, void *event, enum VbaUiMouseAction action, int16_t button
) {
    double x, y;
    unsigned state = 0;
    if (!gtk.event_get_coords(event, &x, &y)) return 0;
    gtk.event_get_state(event, &state);
    if (input->bar && gtk.widget_is_visible(input->bar)) y -= gtk.widget_get_allocated_height(input->bar);
    return input->events->mouse(
        input->events_context, action, button, event_modifiers(state), (int32_t)x, (int32_t)y
    );
}

static int motion_event(void *widget, void *event, void *data) {
    (void)widget;
    unsigned state = 0;
    gtk.event_get_state(event, &state);
    int16_t button = (state & (1 << 8) ? 1 : 0) | (state & (1 << 10) ? 2 : 0) | (state & (1 << 9) ? 4 : 0);
    GtkInput *input = data;
    int own = input->clicks == VBA_UI_CLICKS_INSIDE; /* The control may be gone afterwards. */
    report_mouse(input, event, VBA_UI_MOUSE_MOVE, button);
    return own;
}

/* GDK counts the middle button as 2 and the right one as 3. */
static int16_t vb_button(unsigned button) {
    return button == 1 ? 1 : button == 3 ? 2 : button == 2 ? 4 : 0;
}

static int press_event(void *widget, void *event, void *data) {
    (void)widget;
    GtkInput *input = data;
    int own = input->clicks == VBA_UI_CLICKS_INSIDE;
    unsigned number = 0;
    gtk.event_get_button(event, &number);
    int16_t button = vb_button(number);
    /* GDK reports a double click in addition to its second press. */
    if (!button || gtk.event_get_event_type(event) != 4) return own; /* GDK_BUTTON_PRESS */
    uint32_t time = gtk.event_get_time(event);
    int twice = input->clicks != VBA_UI_CLICKS_BUTTON && input->last_button == number &&
        time - input->last_time < 400;
    input->last_button = twice ? 0 : number;
    input->last_time = time;
    input->pressed |= button;
    if (twice) input->twice |= button;
    gtk.object_ref(widget);
    int refused = report_mouse(input, event, twice ? VBA_UI_MOUSE_DOUBLE_CLICK : VBA_UI_MOUSE_DOWN, button);
    int alive = gtk.object_get_data(widget, "vambas-input") == input;
    gtk.object_unref(widget);
    if (!alive) return 1;
    if (refused) input->pressed &= ~button;
    return own || refused;
}

static int release_event(void *widget, void *event, void *data) {
    GtkInput *input = data;
    unsigned number = 0;
    gtk.event_get_button(event, &number);
    int16_t button = vb_button(number);
    if (!button) return 0;
    int click = (input->pressed & button) && !(input->twice & button) && input->clicks != VBA_UI_CLICKS_LIST &&
        input->clicks != VBA_UI_CLICKS_BUTTON;
    if (click && input->clicks == VBA_UI_CLICKS_INSIDE) {
        double x, y;
        click = gtk.event_get_coords(event, &x, &y) && x >= 0 && y >= 0 &&
            x < gtk.widget_get_allocated_width(widget) && y < gtk.widget_get_allocated_height(widget);
    }
    input->pressed &= ~button;
    input->twice &= ~button;
    report_mouse(input, event, click ? VBA_UI_MOUSE_CLICK : VBA_UI_MOUSE_UP, button);
    return 1;
}

/* Runs once the native control has handled a release. */
static void after_event(void *widget, void *event, void *data) {
    if (gtk.event_get_event_type(event) == 7) release_event(widget, event, data); /* GDK_BUTTON_RELEASE */
}

static int control_focus_in(void *widget, void *event, void *data) {
    (void)widget;
    (void)event;
    GtkInput *input = data;
    input->events->focus(input->events_context);
    return 0;
}

static void control_input(void *handle, const VbaUiInput *events, void *context, enum VbaUiClicks clicks) {
    void *widget = input_widget(handle);
    GtkInput *input = gtk.object_get_data(widget, "vambas-input");
    input->events = events;
    input->events_context = context;
    input->clicks = clicks;
    /* GDK_POINTER_MOTION_MASK, GDK_BUTTON_PRESS_MASK, GDK_BUTTON_RELEASE_MASK, GDK_FOCUS_CHANGE_MASK */
    gtk.widget_add_events(widget, 1 << 2 | 1 << 8 | 1 << 9 | 1 << 14);
    gtk.signal_connect_data(widget, "motion-notify-event", (void (*)(void))motion_event, input, NULL, 0);
    gtk.signal_connect_data(widget, "button-press-event", (void (*)(void))press_event, input, NULL, 0);
    if (clicks == VBA_UI_CLICKS_INSIDE) {
        gtk.signal_connect_data(widget, "button-release-event", (void (*)(void))release_event, input, NULL, 0);
    } else {
        gtk.signal_connect_data(widget, "event-after", (void (*)(void))after_event, input, NULL, 0);
    }
    if (events->focus) {
        gtk.signal_connect_data(widget, "focus-in-event", (void (*)(void))control_focus_in, input, NULL, 0);
    }
}

static int run_posted(void *data) {
    GtkWindow *window = data;
    VbaUiNotify run = window->posted;
    window->post = 0;
    run(window->context);
    return 0;
}

static void window_form_focus(void *window, void (*handler)(void *context, int entering)) {
    GtkWindow *form = window;
    form->form_focus = handler;
}

static void window_post(void *handle, VbaUiNotify run) {
    GtkWindow *window = handle;
    window->posted = run;
    if (!window->post) window->post = gtk.timeout_add_full(0, 0, run_posted, window, NULL);
}

/* The virtual key code of a GDK key value, or 0. */
static int16_t virtual_key(unsigned value) {
    static const struct { uint16_t value; uint8_t key; } keys[] = {
        {0xff08, 8}, {0xff09, 9}, {0xfe20, 9}, {0xff0b, 12}, {0xff0d, 13}, {0xff8d, 13}, {0xff13, 19},
        {0xffe5, 20}, {0xff1b, 27}, {0xff55, 33}, {0xff56, 34}, {0xff57, 35}, {0xff50, 36}, {0xff51, 37},
        {0xff52, 38}, {0xff53, 39}, {0xff54, 40}, {0xff61, 44}, {0xff63, 45}, {0xffff, 46},
        {0xffe1, 16}, {0xffe2, 16}, {0xffe3, 17}, {0xffe4, 17}, {0xffe9, 18}, {0xffea, 18},
        {0xffaa, 106}, {0xffab, 107}, {0xffad, 109}, {0xffae, 110}, {0xffaf, 111},
        {0xff7f, 144}, {0xff14, 145},
        {';', 186}, {':', 186}, {'=', 187}, {'+', 187}, {',', 188}, {'<', 188}, {'-', 189}, {'_', 189},
        {'.', 190}, {'>', 190}, {'/', 191}, {'?', 191}, {'`', 192}, {'~', 192}, {'[', 219}, {'{', 219},
        {'\\', 220}, {'|', 220}, {']', 221}, {'}', 221}, {'\'', 222}, {'"', 222},
    };
    if (value >= 'a' && value <= 'z') return (int16_t)(value - 'a' + 'A');
    if ((value >= 'A' && value <= 'Z') || (value >= '0' && value <= '9') || value == ' ') return (int16_t)value;
    if (value >= 0xffbe && value <= 0xffd5) return (int16_t)(value - 0xffbe + 112); /* F1 to F24 */
    if (value >= 0xffb0 && value <= 0xffb9) return (int16_t)(value - 0xffb0 + 96);  /* The number pad. */
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        if (keys[i].value == value) return keys[i].key;
    }
    return 0;
}

/* The character that a key types, or 0. */
static int16_t key_character(unsigned value, int16_t shift) {
    int16_t key = virtual_key(value);
    if (shift & 4) return 0;
    if ((shift & 2) && key >= 'A' && key <= 'Z') return (int16_t)(key - 'A' + 1);
    if (key == 8 || key == 9 || key == 13 || key == 27) return key;
    unsigned character = gtk.keyval_to_unicode(value);
    if (shift & 2) return 0;
    return character < 256 ? (int16_t)character : '?';
}

static GtkInput *focused_input(void *widget) {
    void *focus = gtk.window_get_focus(widget);
    GtkInput *input = NULL;
    /* The button of a combo box has the focus for it. */
    for (; focus && !input; focus = gtk.widget_get_parent(focus)) input = gtk.object_get_data(focus, "vambas-input");
    return input && input->events && input->events->key ? input : NULL;
}

/* Handles the keys that VB6 uses for the form. Its controls do not see them. */
static int form_navigation(void *widget, unsigned value, int16_t shift) {
    GtkWindow *form = gtk.object_get_data(widget, "vambas-form");
    int16_t key = virtual_key(value);
    if (shift & 4) {
        unsigned character = gtk.keyval_to_unicode(value);
        return form->shortcut && character && character < 0x10000 &&
            form->shortcut(form->shortcut_context, (uint16_t)character, 1, 0);
    }
    if (shift & 2) return 0;
    if (key == 9) return form->tab && form->tab(form->context, shift & 1);
    if (!shift && key >= 37 && key <= 40) {
        GtkInput *input = focused_input(widget);
        return input && input->clicks == VBA_UI_CLICKS_BUTTON && form->tab &&
            form->tab(form->context, VBA_UI_TAB_ARROW | (key == 37 || key == 38));
    }
    if (key != 13 && key != 27) return 0;
    return form->shortcut && form->shortcut(form->shortcut_context, (uint16_t)key, 0, 0);
}

static int preview_site_key(
    void *widget, void *target, void *root, enum VbaUiKeyAction action, int16_t *key, int16_t shift
) {
    if (!widget || widget == root) return 0;
    gtk.object_ref(widget);
    int consumed = preview_site_key(gtk.widget_get_parent(widget), target, root, action, key, shift);
    GtkWindow *site = gtk.object_get_data(widget, "vambas-surface");
    if (!consumed && site && site->key_events && gtk.window_get_focus(root) == target) {
        consumed = site->key_events(site->key_context, action, key, shift, widget != target);
    }
    gtk.object_unref(widget);
    return consumed;
}

/* Shows a key to the form, the enclosing UserControls, and then the target. */
static int report_key(void *widget, enum VbaUiKeyAction action, int16_t *key, int16_t shift) {
    GtkWindow *form = gtk.object_get_data(widget, "vambas-form");
    void *target = gtk.window_get_focus(widget);
    if (form->key_events && form->key_events(form->key_context, action, key, shift, target != NULL)) return 1;
    if (!gtk.object_get_data(widget, "vambas-form")) return 1;
    if (target != gtk.window_get_focus(widget)) return 1;
    if (preview_site_key(target, target, widget, action, key, shift)) return 1;
    if (!gtk.object_get_data(widget, "vambas-form")) return 1;
    GtkInput *input = focused_input(widget);
    if (input) input->events->key(input->events_context, action, key, shift);
    return !*key || !gtk.object_get_data(widget, "vambas-form");
}

static int key_pressed(void *widget, unsigned value, int16_t shift) {
    GtkWindow *form = gtk.object_get_data(widget, "vambas-form");
    form->consumed_key = 0;
    if (form_navigation(widget, value, shift)) {
        form = gtk.object_get_data(widget, "vambas-form");
        if (form && !(shift & 4)) form->consumed_key = value;
        return 1;
    }
    int16_t key = virtual_key(value);
    int16_t character = key_character(value, shift);
    int refused = key && report_key(widget, VBA_UI_KEY_DOWN, &key, shift);
    if (!gtk.object_get_data(widget, "vambas-form")) return 1;
    /* VB6 raises KeyPress even if KeyDown discards the key. */
    if (character && report_key(widget, VBA_UI_KEY_PRESS, &character, shift)) return 1;
    if (refused) return 1;
    /* A button is clicked when the space bar is released. */
    GtkInput *input = focused_input(widget);
    return input && input->clicks == VBA_UI_CLICKS_BUTTON && value == ' ';
}

static int key_released(void *widget, unsigned value, int16_t shift) {
    GtkWindow *form = gtk.object_get_data(widget, "vambas-form");
    if (form->consumed_key == value) {
        form->consumed_key = 0;
        return 1;
    }
    int16_t key = virtual_key(value);
    if (key && report_key(widget, VBA_UI_KEY_UP, &key, shift)) return 1;
    GtkInput *input = focused_input(widget);
    if (!input || input->clicks != VBA_UI_CLICKS_BUTTON || value != ' ') return 0;
    gtk.button_clicked(gtk.window_get_focus(widget));
    return 1;
}

static int form_key_event(void *widget, void *event, void *data) {
    (void)data;
    unsigned value = 0, state = 0;
    if (!gtk.object_get_data(widget, "vambas-form") || !gtk.event_get_keyval(event, &value)) return 0;
    gtk.event_get_state(event, &state);
    int16_t shift = event_modifiers(state);
    int press = gtk.event_get_event_type(event) == 8; /* GDK_KEY_PRESS */
    gtk.object_ref(widget);
    int handled = press ? key_pressed(widget, value, shift) : key_released(widget, value, shift);
    gtk.object_unref(widget);
    return handled;
}

static void connect_keys(GtkWindow *form) {
    if (form->keys_connected) return;
    form->keys_connected = 1;
    gtk.object_set_data(form->widget, "vambas-form", form);
    gtk.signal_connect_data(form->widget, "key-press-event", (void (*)(void))form_key_event, NULL, NULL, 0);
    gtk.signal_connect_data(form->widget, "key-release-event", (void (*)(void))form_key_event, NULL, NULL, 0);
}

static void window_key_events(
    void *window,
    int (*handler)(void *context, enum VbaUiKeyAction action, int16_t *key, int16_t shift, int child),
    void *context
) {
    GtkWindow *surface = window;
    surface->key_events = handler;
    surface->key_context = context;
    if (!surface->parent_fixed) connect_keys(surface);
}

static void window_shortcuts(void *window, VbaUiShortcut key, void *context) {
    GtkWindow *form = window;
    form->shortcut = key;
    form->shortcut_context = context;
    connect_keys(form);
}

static void window_tab_events(void *window, int (*tab)(void *context, int direction)) {
    GtkWindow *form = window;
    form->tab = tab;
    connect_keys(form);
}

static void set_pointer(void *handle, int value, const VbaUiPicture *picture, intptr_t foreign) {
    (void)foreign;
    static const char *const names[] = {
        NULL, "default", "crosshair", "text", "default", "move", "nesw-resize", "ns-resize",
        "nwse-resize", "ew-resize", "n-resize", "wait", "no-drop", "progress", "help", "all-scroll",
    };
    void *widget = native_handle(handle);
    GtkInput *input = gtk.object_get_data(widget, "vambas-input");
    void *display = gtk.widget_get_display(widget);
    void *cursor = NULL;
    if (value == 99 && picture && picture->data) {
        void *pixbuf = NULL;
        if (!ui_gtk_decode_picture(&pixbuf, picture)) {
            const uint8_t *entry = ui_picture_entry(picture->data);
            int x = picture->cursor ? entry[4] | entry[5] << 8 : 0;
            int y = picture->cursor ? entry[6] | entry[7] << 8 : 0;
            if (x < gtk.pixbuf_width(pixbuf) && y < gtk.pixbuf_height(pixbuf)) {
                cursor = gtk.cursor_new_from_pixbuf(display, pixbuf, x, y);
            }
            gtk.object_unref(pixbuf);
        }
    } else if (value > 0 && value < (int)(sizeof(names) / sizeof(names[0]))) {
        cursor = gtk.cursor_new_from_name(display, names[value]);
    }
    if (input->cursor) gtk.object_unref(input->cursor);
    input->cursor = cursor;
    apply_cursor(widget, input);
    void *inner = input_widget(handle);
    if (inner != widget) apply_cursor(inner, input);
}

static void window_min_button(void *handle, int enabled) {
    GtkWindow *window = handle;
    window->input.minbutton = enabled;
    apply_window_functions(window->widget, &window->input);
}

static int menu_checkable(const GtkMenu *menu) {
    return !menu->separator && menu->shell != menu->window->bar;
}

static void menu_set_checked(GtkMenu *menu) {
    if (!menu_checkable(menu)) return;
    menu->setting_checked = 1;
    gtk.check_menu_item_set_active(menu->widget, menu->checked);
    menu->setting_checked = 0;
}

static void menu_clicked(void *widget, void *context) {
    (void)widget;
    GtkMenu *menu = context;
    if (menu->setting_checked) return;
    /* GTK toggles the check box on activation. VB leaves it to the event handler. */
    menu_set_checked(menu);
    menu->click(menu->context);
}

static void menu_create_widget(GtkMenu *menu) {
    menu->widget = menu->separator ?
        gtk.separator_menu_item_new()
    : menu_checkable(menu) ?
        gtk.check_menu_item_new_with_mnemonic("")
    :
        gtk.menu_item_new_with_mnemonic("");
    gtk.object_ref_sink(menu->widget);
    gtk.signal_connect_data(menu->widget, "activate", (void (*)(void))menu_clicked, menu, NULL, 0);
}

static int32_t menu_new(
    void **out, void *window, void *parent, VbaUiNotify click, void *context, int separator
) {
    GtkWindow *form = window;
    GtkMenu *parent_menu = parent;
    GtkMenu *menu = malloc(sizeof(*menu));
    if (!menu) return 7;

    *menu = (GtkMenu){
        .window = form, .separator = separator,
        .shell = parent_menu ? parent_menu->submenu : form->bar,
        .click = click, .context = context
    };
    menu_create_widget(menu);
    menu->submenu = gtk.menu_new();
    gtk.object_ref_sink(menu->submenu);
    if (parent_menu) {
        gtk.menu_item_set_submenu(parent_menu->widget, parent_menu->submenu);
        parent_menu->submenu_attached = 1;
    } else {
        form->menus++;
        gtk.widget_show(form->bar);
    }
    gtk.menu_shell_append(menu->shell, menu->widget);
    *out = menu;
    return 0;
}

static int32_t menu_place(void *menu, void *neighbor, int before) {
    GtkMenu *item = menu;
    GtkMenu *peer = neighbor;
    gtk.container_remove(item->shell, item->widget);
    void *siblings = gtk.container_get_children(item->shell);
    int index = gtk.list_index(siblings, peer->widget);
    gtk.list_free(siblings);
    gtk.menu_shell_insert(item->shell, item->widget, before ? index : index + 1);
    return 0;
}

static void menu_destroy(void *menu) {
    GtkMenu *item = menu;
    gtk.widget_destroy(item->widget);
    gtk.object_unref(item->widget);
    gtk.object_unref(item->submenu);
    free(item);
}

static void menu_set_separator(GtkMenu *item, int separator) {
    if (item->separator == separator) return;

    void *siblings = gtk.container_get_children(item->shell);
    int index = gtk.list_index(siblings, item->widget);
    gtk.list_free(siblings);
    if (item->submenu_attached) gtk.menu_item_set_submenu(item->widget, NULL);
    gtk.widget_destroy(item->widget);
    gtk.object_unref(item->widget);
    item->separator = separator;
    menu_create_widget(item);
    if (!separator && item->submenu_attached) gtk.menu_item_set_submenu(item->widget, item->submenu);
    gtk.menu_shell_insert(item->shell, item->widget, index);
}

static int32_t menu_update(
    void *menu, const uint16_t *text, uint32_t length, int enabled, int visible, int checked
) {
    GtkMenu *item = menu;
    char *label;
    int32_t status = ui_gtk_utf8(&label, text, length);
    if (status) return status;

    /* GTK uses underscores for mnemonics, VB uses ampersands. */
    size_t size = strlen(label);
    char *mnemonic = malloc(size * 2 + 1);
    if (!mnemonic) {
        free(label);
        return 7;
    }
    size_t at = 0;
    for (size_t i = 0; i < size; i++) {
        if (label[i] == '_') mnemonic[at++] = '_';
        if (label[i] == '&' && i + 1 < size && label[i + 1] == '&') {
            mnemonic[at++] = '&';
            i++;
        } else {
            mnemonic[at++] = label[i] == '&' ? '_' : label[i];
        }
    }
    mnemonic[at] = 0;

    menu_set_separator(item, size == 1 && label[0] == '-');
    if (!item->separator) {
        gtk.menu_item_set_label(item->widget, mnemonic);
        gtk.menu_item_set_use_underline(item->widget, 1);
    }
    free(mnemonic);
    free(label);
    gtk.widget_set_sensitive(item->widget, enabled);
    item->checked = checked;
    menu_set_checked(item);
    if (visible) {
        gtk.widget_show(item->widget);
    } else {
        gtk.widget_hide(item->widget);
    }
    return 0;
}

static int dialog_utf8(char **out,const VbaString *s) {
    VbaVariant value={0};int status=vbv_variant_copy_from_string(&value,s);
    if(!status)status=ui_gtk_utf8(out,value.value.pointer,vbvrt_bstr_len(value.value.pointer));
    vbv_variant_clear(&value);return status;
}
static void close_dialog(void *dialog) {
    void *display = gtk.widget_get_display(dialog);
    gtk.widget_destroy(dialog);
    /* A caller can return without running the GTK loop again. */
    gtk.display_flush(display);
}

static int32_t msgbox(int16_t *out,const VbaDialog *d) {
    /* GTK has no system-modal, WinHelp or right-to-left flag equivalent. */
    if(d->has_help || (d->buttons&~0x1037f))return 453;
    int status=initialize();if(status)return status;
    char *prompt=NULL,*title=NULL;status=dialog_utf8(&prompt,&d->prompt);
    if(!status)status=dialog_utf8(&title,&d->title);
    if(status){free(prompt);free(title);return status;}
    int icon=(d->buttons&0xf0)==16?3:(d->buttons&0xf0)==32?2:(d->buttons&0xf0)==48?1:(d->buttons&0xf0)==64?0:4;
    void *dialog=gtk.message_dialog_new(NULL,1,icon,0,"%s",prompt);
    free(prompt);gtk.window_set_title(dialog,title);free(title);
    static const int ids[6][3]={{1,0,0},{1,2,0},{3,4,5},{6,7,2},{6,7,0},{4,2,0}};
    static const char *labels[]={"","OK","Cancel","Abort","Retry","Ignore","Yes","No"};
    int group=d->buttons&15;
    for(int i=0;i<3 && ids[group][i];i++)gtk.dialog_add_button(dialog,labels[ids[group][i]],ids[group][i]);
    int selected=(d->buttons>>8)&3;
    gtk.dialog_set_default_response(dialog,selected<3 && ids[group][selected]?ids[group][selected]:ids[group][0]);
    int result;
    do {result=gtk.dialog_run(dialog);} while(result<0 && (group==2 || group==4));
    close_dialog(dialog);
    if(result<0) {
        if(group==0)result=1;
        else if(group==1 || group==3 || group==5)result=2;
        else return 5;
    }
    *out=(int16_t)result;return 0;
}
static int32_t inputbox(VbaString *out,const VbaDialog *d, const VbaLocale *conversion_locale) {
    if(d->has_help)return 453;
    int status=initialize();if(status)return status;
    char *prompt=NULL,*title=NULL,*initial=NULL;
    status=dialog_utf8(&prompt,&d->prompt);
    if(!status)status=dialog_utf8(&title,&d->title);
    if(!status)status=dialog_utf8(&initial,&d->initial);
    if(status){free(prompt);free(title);free(initial);return status;}
    void *dialog=gtk.dialog_new();gtk.window_set_title(dialog,title);gtk.window_set_modal(dialog,1);
    gtk.window_set_default_size(dialog,400,160);
    {
        void *screen=gtk.window_get_screen(dialog);
        gtk.window_move(dialog,d->has_x?d->x/15:(gtk.screen_width(screen)-400)/2,
                       d->has_y?d->y/15:(gtk.screen_height(screen)-160)/3);
    }
    void *area=gtk.dialog_get_content_area(dialog),*label=gtk.label_new(prompt),*entry=gtk.entry_new();
    gtk.label_set_line_wrap(label,1);gtk.container_add(area,label);gtk.widget_show(label);
    gtk.entry_set_max_length(entry,255);gtk.entry_set_text(entry,initial);gtk.entry_set_activates_default(entry,1);
    gtk.container_add(area,entry);gtk.widget_show(entry);
    gtk.dialog_add_button(dialog,"OK",1);gtk.dialog_add_button(dialog,"Cancel",2);gtk.dialog_set_default_response(dialog,1);
    free(prompt);free(title);free(initial);
    VbaString result={0};
    if(gtk.dialog_run(dialog)==1) {
        long length=0;uint16_t *text=gtk.utf8_to_utf16(gtk.entry_get_text(entry),-1,NULL,&length,NULL);
        if(!text)status=7;
        else if(length>INT32_MAX)status=7;
        else {
            VbaVariant value={.vt=V_BSTR,.value.pointer=vbvrt_bstr_alloc(text,(uint32_t)length)};
            status=value.value.pointer?vbv_variant_to(&result,&value,V_BSTR, conversion_locale):14;vbv_variant_clear(&value);
        }
        gtk.gfree(text);
    }
    close_dialog(dialog);
    if (!status) {
        *out = result;
    } else {
        vbvrt_string_drop(result);
    }
    return status;
}
static int16_t window_state(void *window) {
    void *native = gtk.widget_get_window(((GtkWindow *)window)->widget);
    unsigned state = native ? gtk.gdk_window_state(native) : 0;
    return state & (1u << 1) ? 1 : state & (1u << 2) ? 2 : 0;
}

static void window_set_state(void *window, int16_t state) {
    GtkWindow *form = window;
    if (state == 1) {
        gtk.window_iconify(form->widget);
    } else {
        if (state == 2) {
            gtk.window_maximize(form->widget);
        } else if (window_state(form) != 1) {
            gtk.window_unmaximize(form->widget);
        }
        gtk.window_deiconify(form->widget);
    }
    gtk.widget_show(form->widget);
}

static int32_t picturebox_back_color(void *window, int32_t value) {
    GtkWindow *box = window;
    double rgba[4];
    int32_t error = resolve_color(rgba, value);
    if (error || !box) return error;
    /* The default colour is that of the desktop theme. */
    int themed = (uint32_t)value == UINT32_C(0x8000000f);
    gtk.widget_override_background(box->widget, 0, themed ? NULL : rgba);
    gtk.widget_queue_draw(box->widget);
    return ui_gtk_drawing_background(box, value);
}

typedef struct {
    VbaUiNotify tick;
    void *context;
} GtkTimer;

static int timer_tick(void *context) {
    GtkTimer *timer = context;
    timer->tick(timer->context);
    return 1;
}

static int32_t timer_start(void **out, uint32_t interval, VbaUiNotify tick, void *context) {
    int32_t status = initialize();
    if (status) return status;
    GtkTimer *timer = malloc(sizeof(*timer));
    if (!timer) return 7;
    *timer = (GtkTimer){.tick = tick, .context = context};
    unsigned id = gtk.timeout_add_full(0, interval, timer_tick, timer, free);
    if (!id) return 7;
    *out = (void *)(uintptr_t)id;
    return 0;
}

static void timer_stop(void *handle) {
    gtk.source_remove((unsigned)(uintptr_t)handle);
}

static int32_t screen_pixels(int32_t *out, int vertical) {
    int32_t status = initialize();
    if (status) return status;
    void *screen = gtk.screen_default();
    if (!screen) return 429;
    *out = vertical ? gtk.screen_height(screen) : gtk.screen_width(screen);
    return 0;
}

const VbaUiHost *ui_default_host(void) {
    static const VbaUiHost host = {
        .name = "gtk3",
        .window_new = window_new,
        .window_destroy = window_destroy,
        .window_title = window_title,
        .window_visible = window_visible,
        .window_owner = window_owner,
        .button_new = button_new,
        .button_destroy = ui_gtk_destroy,
        .button_update = button_update,
        .native_handle = native_handle,
        .pump = pump,
        .wait = wait_event,
        .window_bounds = window_bounds,
        .label_new = label_new,
        .label_update = label_update,
        .msgbox = msgbox,
        .inputbox = inputbox,
        .window_events = window_events,
        .window_geometry = window_geometry,
        .window_outer = window_outer,
        .window_style = window_style,
        .window_form_focus = window_form_focus,
        .window_dc = window_dc,
        .window_refresh = window_refresh,
        .window_icon = window_icon,
        .window_picture = window_picture,
        .menu_new = menu_new,
        .menu_destroy = menu_destroy,
        .menu_update = menu_update,
        .window_autoredraw = window_autoredraw,
        .image_new = image_new,
        .image_update = image_update,
        .label_render = label_render,
        .control_input = control_input,
        .window_post = window_post,
        .standard = &ui_gtk_standard,
        .window_key_events = window_key_events,
        .window_shortcuts = window_shortcuts,
        .window_tab_events = window_tab_events,
        .pointer = set_pointer,
        .window_min_button = window_min_button,
        .picturebox_new = picturebox_new,
        .picturebox_update = picturebox_update,
        .picturebox_repaint = picturebox_repaint,
        .control_reparent = control_reparent,
        .window_resize_events = window_resize_events,
        .window_paint_events = window_paint_events,
        .window_shapes = window_shapes,
        .window_invalidate = window_invalidate,
        .draw_shape = draw_shape,
        .window_tooltip = window_tooltip,
        .window_zorder = window_zorder,
        .window_set_focus = window_set_focus,
        .window_state = window_state,
        .window_set_state = window_set_state,
        .window_contains_focus = window_contains_focus,
        .picturebox_back_color = picturebox_back_color,
        .picturebox_clear = ui_gtk_clear,
        .picturebox_image = ui_gtk_image,
        .picturebox_store_image = ui_gtk_store_image,
        .bitmap_release = ui_gtk_bitmap_release,
        .window_draw = ui_gtk_draw,
        .window_paint_picture = ui_gtk_paint_picture,
        .picture_decode = picture_decode,
        .window_text = ui_gtk_text,
        .window_point = ui_gtk_point,
        .timer_start = timer_start,
        .timer_stop = timer_stop,
        .frame_new = frame_new,
        .button_font = control_font,
        .button_tooltip = window_tooltip,
        .button_appearance = button_appearance,
        .screen_pixels = screen_pixels,
        .window_enable = window_enable,
        .menu_place = menu_place,
        .frame_update = frame_update,
        .control_colors = control_colors,
        .frame_destroy = window_destroy,
    };
    return &host;
}
#elif !defined(_WIN32)
/* Other hosts keep the object model usable without pretending to show UI. */
const VbaUiHost *ui_default_host(void){static const VbaUiHost host={.name="unavailable"};return &host;}
#endif
