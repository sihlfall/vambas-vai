#include "ui_standard.h"
#include "ui_path.h"
#include "internal.h"
#include "../layer_02/external.h"
#include "../layer_00/case_map.h"
#include "../layer_00/path_host.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

enum { ATTRIBUTE_DIRECTORY = 16 };

static const VbaPathHost *path_host(void) {
    const VbaPathHost *paths = file_host()->paths;
    return paths && paths->stat && paths->cwd && paths->list && paths->release ? paths : NULL;
}

static int is_windows(void) {
    const VbaPathHost *paths = path_host();
    return paths && paths->case_insensitive;
}

static int same_text(const VbaString *left, const VbaString *right) {
    return !vbvrt_compare_bstr(left->data, right->data);
}

static void replace(VbaString *slot, VbaString value) {
    vbvrt_string_drop(*slot);
    *slot = value;
}

/* The current directory, of a drive if its number is not 0. */
static int32_t current_directory(VbaString *out, int32_t drive) {
    const VbaPathHost *paths = path_host();
    void *context = file_host()->context;
    uint16_t *text = NULL;
    uint32_t length = 0;
    if (!paths) return 70;
    int32_t error = paths->cwd(context, drive, &text, &length);
    if (error) return error;
    VbaStringView view = {length, text};
    error = vbvrt_string_from_view(out, &view);
    paths->release(context, text);
    return error;
}

/* The host takes a terminated text. */
static int32_t attributes_of(int32_t *out, VbaStringView path) {
    const VbaPathHost *paths = path_host();
    if (!paths) return 70;
    uint16_t *text = malloc(((size_t)path.length + 1) * sizeof(*text));
    if (!text) return 7;
    if (path.length) memcpy(text, path.data, path.length * sizeof(*text));
    text[path.length] = 0;
    VbaPathInfo info = {0};
    int32_t error = paths->stat(file_host()->context, text, &info);
    free(text);
    if (!error) *out = info.attributes;
    return error;
}

int32_t ui_files_initialize(UiControl *control) {
    if (!ui_is_files(control)) return 0;
    UiFiles *files = &control->standard->files;
    static const VbaStringView all = {3, u"*.*"};
    files->filter = UI_FILES_NORMAL | UI_FILES_ARCHIVE | UI_FILES_READ_ONLY;
    files->stale = 1;
    if (control->kind == UI_DRIVES) return 0;
    if (current_directory(&files->path, 0)) files->path = (VbaString){0};
    return vbvrt_string_from_view(&files->pattern, &all);
}

void ui_files_dispose(UiFiles *files) {
    vbvrt_string_drop(files->path);
    vbvrt_string_drop(files->pattern);
    vbvrt_string_drop(files->drive);
    *files = (UiFiles){0};
}

int32_t ui_files_copy(UiControl *control, const UiControl *source) {
    if (!ui_is_files(control)) return 0;
    UiFiles *files = &control->standard->files;
    const UiFiles *from = &source->standard->files;
    VbaString pattern = {0};
    int32_t error = vbvrt_string_copy_construct(&pattern, &from->pattern);
    if (error) return error;
    replace(&files->pattern, pattern);
    files->filter = from->filter;
    files->stale = 1;
    return 0;
}

static int32_t append(UiItems *items, VbaStringView text, int32_t position) {
    VbaString value = {0};
    int32_t error = vbvrt_string_from_view(&value, &text);
    if (error) return error;
    error = ui_items_insert(items, &value, position, vbvrt_com_call_locale());
    vbvrt_string_drop(value);
    return error;
}

/* Hidden and system files need their own property. Any property that applies to
   a file shows it. */
static int is_shown(const UiFiles *files, int32_t attributes) {
    const int32_t restricted = UI_FILES_HIDDEN | UI_FILES_SYSTEM;
    if (attributes & restricted & ~files->filter) return 0;
    return ((attributes | UI_FILES_NORMAL) & files->filter) != 0;
}

/* Adds the subdirectories or files of the path in the order of the language. */
static int32_t list_entries(UiItems *items, const UiFiles *files, int directories) {
    const VbaPathHost *paths = path_host();
    void *context = file_host()->context;
    VbaStringView pattern = vbvrt_string_view(&files->pattern);
    uint32_t length = vbvrt_bstr_len(files->path.data);
    if (!paths || !length) return 0;
    uint16_t *path = malloc(((size_t)length + 1) * sizeof(*path));
    if (!path) return 7;
    memcpy(path, files->path.data, length * sizeof(*path));
    path[length] = 0;
    VbaPathEntry *entries = NULL;
    size_t count = 0;
    int32_t error = paths->list(context, path, &entries, &count);
    free(path);
    if (error) return error == 7 ? 7 : 0; /* A directory that cannot be read looks empty. */
    for (size_t i = 0; i < count; i++) {
        const VbaPathEntry *entry = entries + i;
        VbaStringView name = {entry->length, entry->name};
        int wanted = !(entry->attributes & ATTRIBUTE_DIRECTORY) == !directories;
        if (wanted && directories) {
            wanted = !(entry->attributes & (UI_FILES_HIDDEN | UI_FILES_SYSTEM));
        } else if (wanted) {
            wanted = is_shown(files, entry->attributes) && ui_pattern_matches(pattern, name);
        }
        if (!error && wanted) error = append(items, name, UI_ITEM_AUTOMATIC);
        paths->release(context, entry->name);
    }
    if (entries) paths->release(context, entries);
    return error;
}

/* The directories down to the path, then those in it. */
static int32_t list_directories(UiItems *items, UiFiles *files) {
    int windows = is_windows();
    VbaStringView path = vbvrt_string_view(&files->path);
    int32_t depth = path.length ? ui_path_depth(path, windows) : -1;
    files->current = depth;
    for (int32_t part = 0; part <= depth; part++) {
        VbaStringView name = {(uint32_t)ui_path_part(path, part, windows), path.data};
        if (part) {
            uint32_t start = ui_path_name(name, windows);
            name.data += start;
            name.length -= start;
        }
        int32_t error = append(items, name, part);
        if (error) return error;
    }
    UiItems inner;
    ui_items_initialize(&inner, 1, 0);
    int32_t error = list_entries(&inner, files, 1);
    for (int32_t i = 0; i < inner.count && !error; i++) {
        error = ui_items_insert(items, &inner.items[i].text, items->count, vbvrt_com_call_locale());
    }
    ui_items_clear(&inner);
    items->index = files->current;
    return error;
}

#ifdef _WIN32
/* A fixed drive has its label, as in "c: [SYSTEM]". Asking others can wait for
   a medium or a network. */
static int32_t list_drives(UiItems *items) {
    DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        if (!(drives & (UINT32_C(1) << i))) continue;
        WCHAR root[] = {(WCHAR)('A' + i), ':', '\\', 0};
        WCHAR label[MAX_PATH + 1] = {0};
        WCHAR text[MAX_PATH + 8] = {(WCHAR)('a' + i), ':', ' ', '['};
        uint32_t n = 2;
        UINT type = GetDriveTypeW(root);
        if (type == DRIVE_NO_ROOT_DIR) continue;
        if (
            type == DRIVE_FIXED &&
            GetVolumeInformationW(root, label, MAX_PATH + 1, NULL, NULL, NULL, NULL, 0) && label[0]
        ) {
            n = 4;
            for (int k = 0; label[k]; k++) text[n++] = label[k];
            text[n++] = ']';
        }
        int32_t error = append(items, (VbaStringView){n, (const uint16_t *)text}, items->count);
        if (error) return error;
    }
    return 0;
}
#else
/* All files are below one root. */
static int32_t list_drives(UiItems *items) {
    return append(items, (VbaStringView){1, u"/"}, 0);
}
#endif

static int32_t find_drive(const UiItems *items, VbaStringView name) {
    if (!name.length) return -1;
    for (int32_t i = 0; i < items->count; i++) {
        const VbaString *text = &items->items[i].text;
        if (vbvrt_case_upper(text->data[0]) == vbvrt_case_upper(name.data[0])) return i;
    }
    return -1;
}

/* Without a drive, that of the current directory is selected. */
static int32_t select_drive(UiItems *items, UiFiles *files) {
    VbaString directory = {0};
    VbaStringView name = vbvrt_string_view(&files->drive);
    if (!name.length && !current_directory(&directory, 0)) name = vbvrt_string_view(&directory);
    items->index = find_drive(items, name);
    vbvrt_string_drop(directory);
    VbaString drive = {0};
    if (items->index >= 0) {
        int32_t error = vbvrt_string_copy_construct(&drive, &items->items[items->index].text);
        if (error) return error;
    }
    replace(&files->drive, drive);
    return 0;
}

int32_t ui_files_update(UiControl *control) {
    if (!ui_is_files(control) || !control->standard->files.stale) return 0;
    UiStandard *standard = control->standard;
    UiFiles *files = &standard->files;
    UiItems items;
    int32_t error;
    ui_items_initialize(&items, control->kind == UI_FILES, standard->items.several);
    if (control->kind == UI_DRIVES) {
        error = list_drives(&items);
        if (!error) error = select_drive(&items, files);
    } else if (control->kind == UI_DIRECTORIES) {
        error = list_directories(&items, files);
    } else {
        error = list_entries(&items, files, 0);
    }
    if (error) {
        ui_items_clear(&items);
        return error;
    }
    files->stale = 0;
    ui_items_clear(&standard->items);
    standard->items = items;
    standard->top = 0;
    return ui_standard_show_items(control);
}

int32_t ui_files_refresh(void *error, UiControl *control) {
    if (!ui_is_files(control)) return 0;
    UiFiles *files = &control->standard->files;
    VbaString drive = {0};
    int32_t status = ui_files_update(control);
    if (!status) status = vbvrt_string_copy_construct(&drive, &files->drive);
    if (status) return status;
    int32_t top = ui_standard_top(control);
    files->stale = 1;
    status = ui_files_update(control);
    if (!status) status = ui_standard_scroll(control, top);
    int changed = !same_text(&drive, &files->drive);
    vbvrt_string_drop(drive);
    return status || !changed ? status : ui_raise_now(error, control, EVENT_CHANGE, NULL);
}

int32_t ui_files_directory(VbaString *out, UiControl *control, int32_t item) {
    const UiFiles *files = &control->standard->files;
    const UiItems *items = &control->standard->items;
    VbaStringView path = vbvrt_string_view(&files->path);
    if (item < 0 || item >= items->count) return vbvrt_string_from_view(out, &(VbaStringView){0});
    if (item > files->current) {
        return ui_path_resolve(out, path, vbvrt_string_view(&items->items[item].text), is_windows());
    }
    path.length = (uint32_t)ui_path_part(path, item, is_windows());
    return vbvrt_string_from_view(out, &path);
}

/* The absolute form of a directory that exists. */
static int32_t resolve_directory(VbaString *out, const UiFiles *files, VbaStringView value) {
    int windows = is_windows();
    VbaStringView base = vbvrt_string_view(&files->path);
    VbaString other = {0}, path = {0};
    if (windows && ui_path_is_drive(value) && !ui_path_same_drive(base, value)) {
        int32_t error = current_directory(&other, (int32_t)vbvrt_case_upper(value.data[0]) - 'A' + 1);
        if (error) return error == 7 ? 7 : 68;
        base = vbvrt_string_view(&other);
    }
    int32_t error = ui_path_resolve(&path, base, value, windows);
    vbvrt_string_drop(other);
    if (error) return error;
    int32_t attributes = 0, ignored;
    VbaStringView view = vbvrt_string_view(&path);
    error = attributes_of(&attributes, view);
    if (error && error != 7) {
        error = 76;
        view.length = (uint32_t)ui_path_part(view, 0, windows);
        if (windows && ui_path_is_drive(view) && attributes_of(&ignored, view)) error = 68;
    } else if (!error && !(attributes & ATTRIBUTE_DIRECTORY)) {
        error = 76;
    }
    if (error) {
        vbvrt_string_drop(path);
        return error;
    }
    *out = path;
    return 0;
}

/* Takes over path. */
static int32_t change_path(void *error, UiControl *control, VbaString path) {
    UiFiles *files = &control->standard->files;
    if (same_text(&files->path, &path)) {
        vbvrt_string_drop(path);
        return 0;
    }
    replace(&files->path, path);
    files->stale = 1;
    int32_t status = ui_files_update(control);
    if (status) return status;
    return ui_raise_now(error, control, control->kind == UI_FILES ? EVENT_PATH_CHANGE : EVENT_CHANGE, NULL);
}

static int32_t change_pattern(void *error, UiControl *control, VbaStringView value) {
    UiFiles *files = &control->standard->files;
    VbaString pattern = {0};
    int32_t status = vbvrt_string_from_view(&pattern, &value);
    if (status) return status;
    if (same_text(&files->pattern, &pattern)) {
        vbvrt_string_drop(pattern);
        return 0;
    }
    replace(&files->pattern, pattern);
    files->stale = 1;
    status = ui_files_update(control);
    return status ? status : ui_raise_now(error, control, EVENT_PATTERN_CHANGE, NULL);
}

static int has_slash(VbaStringView text) {
    for (uint32_t i = 0; i < text.length; i++) {
        if (text.data[i] == '/') return 1;
    }
    return 0;
}

static int32_t set_path(void *error, UiControl *control, VbaStringView value) {
    VbaString path = {0};
    if (!value.length) return 0;
    if (is_windows() && has_slash(value)) return 380;
    int32_t status = resolve_directory(&path, &control->standard->files, value);
    return status ? status : change_path(error, control, path);
}

/* Whether the name is a file in the directory. */
static int32_t find_file(const VbaString *directory, VbaStringView name) {
    VbaString path = {0};
    int32_t attributes = 0;
    int32_t error = ui_path_resolve(&path, vbvrt_string_view(directory), name, is_windows());
    if (error) return error;
    error = attributes_of(&attributes, vbvrt_string_view(&path));
    vbvrt_string_drop(path);
    if (error == 7) return 7;
    return error || attributes & ATTRIBUTE_DIRECTORY ? 53 : 0;
}

/* FileName accepts a directory, a pattern or a file, each with a path before it.
   VB6 opens a file with DblClick, as if the user had selected it. */
static int32_t set_file_name(void *error, UiControl *control, VbaStringView value) {
    UiFiles *files = &control->standard->files;
    int windows = is_windows();
    VbaString path = {0};
    int32_t status;
    if (!value.length) return 0;
    int pattern = ui_pattern_has_wildcard(value);
    if (!pattern && !resolve_directory(&path, files, value)) return change_path(error, control, path);

    uint32_t start = ui_path_name(value, windows);
    VbaStringView name = {value.length - start, value.data + start};
    if (start) {
        status = resolve_directory(&path, files, (VbaStringView){start, value.data});
    } else {
        status = vbvrt_string_copy_construct(&path, &files->path);
    }
    if (!status && pattern && !ui_pattern_valid(name, windows)) status = 380;
    if (!status && !pattern) status = find_file(&path, name);
    if (status) {
        vbvrt_string_drop(path);
        return status;
    }
    /* A handler can assign the property that value came from. */
    VbaString copy = {0};
    status = vbvrt_string_from_view(&copy, &name);
    if (status) {
        vbvrt_string_drop(path);
        return status;
    }
    status = change_path(error, control, path);
    if (!status) status = change_pattern(error, control, vbvrt_string_view(&copy));
    vbvrt_string_drop(copy);
    if (status || pattern) return status;
    UiItems *items = &control->standard->items;
    if (items->count && !items->several) {
        items->index = 0;
        ui_standard_show_index(control);
    }
    return ui_raise_now(error, control, EVENT_DBLCLICK, NULL);
}

/* Shows the drive of the item, which can be -1, as the value of Drive. */
static int32_t change_drive(int *changed, UiControl *control, int32_t item) {
    UiStandard *standard = control->standard;
    VbaString drive = {0};
    if (item >= 0) {
        int32_t error = vbvrt_string_copy_construct(&drive, &standard->items.items[item].text);
        if (error) return error;
    }
    standard->items.index = item;
    *changed = !same_text(&standard->files.drive, &drive);
    replace(&standard->files.drive, drive);
    return 0;
}

static int32_t set_drive(void *error, UiControl *control, int32_t item) {
    int changed;
    int32_t status = change_drive(&changed, control, item);
    if (status) return status;
    ui_standard_show_index(control);
    return changed ? ui_raise_now(error, control, EVENT_CHANGE, NULL) : 0;
}

int32_t ui_files_get_text(VbaString *out, UiControl *control, int16_t which) {
    const UiFiles *files = &control->standard->files;
    const UiItems *items = &control->standard->items;
    static const VbaString empty;
    int32_t error = 0;
    switch (which) {
    case UI_FILES_PATH: return vbvrt_string_copy_construct(out, &files->path);
    case UI_FILES_PATTERN: return vbvrt_string_copy_construct(out, &files->pattern);
    case UI_FILES_NAME:
        error = ui_files_update(control);
        if (error) return error;
        return vbvrt_string_copy_construct(out, items->index < 0 ? &empty : &items->items[items->index].text);
    case UI_FILES_DRIVE:
        error = ui_files_update(control);
        return error ? error : vbvrt_string_copy_construct(out, &files->drive);
    }
    return 5;
}

int32_t ui_files_set_text(void *error, UiControl *control, int16_t which, const VbaString *value) {
    VbaStringView text = vbvrt_string_view(value);
    int32_t status = 0;
    switch (which) {
    case UI_FILES_PATH: return set_path(error, control, text);
    case UI_FILES_PATTERN:
        if (!text.length) return 0;
        return ui_pattern_valid(text, is_windows()) ? change_pattern(error, control, text) : 380;
    case UI_FILES_NAME: return set_file_name(error, control, text);
    case UI_FILES_DRIVE: {
        if (!text.length) return 380;
        status = ui_files_update(control);
        if (status) return status;
        int32_t item = find_drive(&control->standard->items, text);
        return item < 0 ? 68 : set_drive(error, control, item);
    }
    }
    return 5;
}

int32_t ui_files_set_filter(UiControl *control, int filter, int value) {
    UiFiles *files = &control->standard->files;
    files->filter = value ? files->filter | filter : files->filter & ~filter;
    files->stale = 1;
    /* The designer file sets several of these. */
    return control->handle ? ui_files_update(control) : 0;
}

/* The numbers of ListIndex start after the path of a directory list box. */
int32_t ui_files_set_index(void *error, UiControl *control, int32_t index) {
    UiItems *items = &control->standard->items;
    int32_t none = -1;
    if (control->kind == UI_DIRECTORIES) {
        index += control->standard->files.current + 1;
        none = 0;
    }
    if (index < none || index >= items->count) return 381;
    if (items->several) {
        /* VB6 cannot move the caret of a multiple selection. */
        if (index == items->index) return 0;
        return index < 0 ? ui_raise_now(error, control, EVENT_CLICK, NULL) : 381;
    }
    if (control->kind == UI_DRIVES) return set_drive(error, control, index);
    if (index == items->index) return 0;
    items->index = index;
    ui_standard_show_index(control);
    return ui_raise_now(error, control, EVENT_CLICK, NULL);
}

void ui_files_selected(UiControl *control) {
    int changed;
    if (change_drive(&changed, control, control->standard->items.index) || !changed) return;
    ui_raise_control(control, EVENT_CHANGE, NULL);
}

static int32_t open_directory(UiControl *control) {
    UiStandard *standard = control->standard;
    VbaString path = {0};
    int32_t attributes = 0;
    if (standard->items.index == standard->files.current) return 0;
    int32_t error = ui_files_directory(&path, control, standard->items.index);
    if (error) return error;
    /* The directory can have gone since it was listed. */
    error = attributes_of(&attributes, vbvrt_string_view(&path));
    if (error || !(attributes & ATTRIBUTE_DIRECTORY)) {
        vbvrt_string_drop(path);
        return error;
    }
    replace(&standard->files.path, path);
    standard->files.stale = 1;
    error = ui_files_update(control);
    if (!error) ui_raise_control(control, EVENT_CHANGE, NULL);
    return error;
}

/* The second press of the double click comes after its result. */
void ui_files_opened(UiControl *control) {
    UiMouse mouse = control->standard->files.opening;
    void *arguments[] = {&mouse.button, &mouse.shift, &mouse.x, &mouse.y};
    (void)open_directory(control);
    if (mouse.button) ui_raise_control(control, EVENT_MOUSEDOWN, arguments);
}
