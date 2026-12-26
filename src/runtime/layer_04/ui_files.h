#ifndef VBA_UI_FILES_H
#define VBA_UI_FILES_H
#include "ui_control.h"

/* The drive, directory and file list boxes. They are the combo and list boxes
   of ui_standard.c with items that come from the file system. The items are read
   when something first needs them. */
enum UiFileFilter {
    UI_FILES_READ_ONLY = 1, UI_FILES_HIDDEN = 2, UI_FILES_SYSTEM = 4, UI_FILES_ARCHIVE = 32,
    UI_FILES_NORMAL = 256
};
/* The arguments of a mouse event. */
typedef struct {
    int16_t button, shift;
    float x, y;
} UiMouse;
typedef struct {
    VbaString path;    /* Of a directory or file list box. */
    VbaString pattern;
    VbaString drive;   /* Empty until the first use, or without a selected drive. */
    int filter;        /* The set of UiFileFilter. */
    int32_t current;   /* The item of a directory list box that is its path. */
    UiMouse opening;   /* The double click that opens a directory. */
    int placed;        /* The native control has had its size. */
    int stale;         /* The items do not show the values above yet. */
} UiFiles;

/* The numbers of runtime/layer_04/classes/shared/Strings.vb. */
enum UiFileText { UI_FILES_PATH = 3, UI_FILES_PATTERN, UI_FILES_NAME, UI_FILES_DRIVE };

VBA_INTERNAL int32_t ui_files_initialize(UiControl *control);
VBA_INTERNAL void ui_files_dispose(UiFiles *files);
/* VB6 copies what filters the files, but not the path or the drive. */
VBA_INTERNAL int32_t ui_files_copy(UiControl *control, const UiControl *source);
/* Reads the items if they are not current. Does nothing for other controls. */
VBA_INTERNAL int32_t ui_files_update(UiControl *control);
/* What the Refresh method does before it draws. */
VBA_INTERNAL int32_t ui_files_refresh(void *error, UiControl *control);
VBA_INTERNAL int32_t ui_files_get_text(VbaString *out, UiControl *control, int16_t which);
VBA_INTERNAL int32_t ui_files_set_text(void *error, UiControl *control, int16_t which, const VbaString *value);
VBA_INTERNAL int32_t ui_files_set_filter(UiControl *control, int filter, int value);
VBA_INTERNAL int32_t ui_files_set_index(void *error, UiControl *control, int32_t index);
/* The full path of an item of a directory list box. */
VBA_INTERNAL int32_t ui_files_directory(VbaString *out, UiControl *control, int32_t item);
/* After the user has selected or opened an item. */
VBA_INTERNAL void ui_files_selected(UiControl *control);
VBA_INTERNAL void ui_files_opened(UiControl *control);

static inline int ui_is_files(const UiControl *control) {
    return control->kind == UI_DRIVES || control->kind == UI_DIRECTORIES || control->kind == UI_FILES;
}
#endif
