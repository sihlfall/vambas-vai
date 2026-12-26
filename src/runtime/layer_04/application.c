#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "vb_application_native.h"
#include "ui_host.h"
#include "../layer_00/path_host.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__linux__)
#include <sys/syscall.h>
#include <unistd.h>
#endif

enum { APP_TITLE_LIMIT = 40 };

typedef struct {
    uint16_t title[APP_TITLE_LIMIT];
    uint32_t length;
} AppState;

const VbaNativeState vbv_native_vb_application_state = {
    .size = sizeof(AppState),
    .align = _Alignof(AppState),
};

#ifdef _WIN32
static HANDLE app_instance;
static int32_t app_instance_error;
static bool previous_instance;

static void close_app_instance(void) {
    CloseHandle(app_instance);
}

static int32_t open_app_instance(void) {
    uint16_t *path;
    uint32_t length;
    int32_t error = vbvrt_executable_path(&path, &length);
    if (error) return error;

    if (!CharUpperBuffW((WCHAR *)path, (DWORD)length)) {
        free(path);
        return 5;
    }
    // Kernel object names have a length limit and reserve '\\' for namespaces.
    uint64_t key = UINT64_C(14695981039346656037);
    for (uint32_t i = 0; i < length; i++) {
        key ^= path[i];
        key *= UINT64_C(1099511628211);
    }
    free(path);

    WCHAR name[] = L"Local\\Vambas.App.PrevInstance.0000000000000000";
    const WCHAR hex[] = L"0123456789abcdef";
    for (size_t i = sizeof(name) / sizeof(*name) - 2; key; i--) {
        name[i] = hex[key & 15];
        key >>= 4;
    }

    HANDLE instance = CreateMutexW(NULL, FALSE, name);
    DWORD status = GetLastError();
    if (!instance) return status == ERROR_ACCESS_DENIED ? 70 : 5;
    if (atexit(close_app_instance)) {
        CloseHandle(instance);
        return 7;
    }
    app_instance = instance;
    previous_instance = status == ERROR_ALREADY_EXISTS;
    return 0;
}

void vbv_application_start(void) {
    app_instance_error = open_app_instance();
}
#endif

static bool path_separator(uint16_t unit) {
#ifdef _WIN32
    if (unit == '\\') return true;
#endif
    return unit == '/';
}

static int32_t executable_name(VbaString *out, bool directory) {
    uint16_t *path;
    uint32_t length;
    int32_t error = vbvrt_executable_path(&path, &length);
    if (error) return error;

    uint32_t start = length;
    while (start && !path_separator(path[start - 1])) start--;
    VbaStringView result;
    if (directory) {
        uint32_t end = start;
        bool root = end <= 1;
#ifdef _WIN32
        root = root || path[end - 2] == ':';
#endif
        if (!root) end--;
        result = (VbaStringView){.data = path, .length = end};
    } else {
        uint32_t end = length;
        while (end > start && path[end - 1] != '.') end--;
        if (end > start + 1) length = end - 1;
        result = (VbaStringView){.data = path + start, .length = length - start};
    }
    error = vbvrt_string_from_view(out, &result);
    free(path);
    return error;
}

static int32_t set_title(VbaObject *self, const VbaString *value, uint32_t limit) {
    AppState next = {0};
    uint32_t length = vbvrt_bstr_len(value->data);
    if (length > limit) length = limit;
    for (uint32_t i = 0; i < length; i++) {
        if (!value->data[i]) {
            length = i;
            break;
        }
    }
    if (length) {
#ifdef _WIN32
        char bytes[4 * APP_TITLE_LIMIT];
        int n = WideCharToMultiByte(
            CP_ACP, 0, (const WCHAR *)value->data, (int)length, bytes, sizeof(bytes), NULL, NULL
        );
        if (!n) return 5;
        if ((uint32_t)n > limit) n = (int)limit;
        int units = MultiByteToWideChar(CP_ACP, 0, bytes, n, (WCHAR *)next.title, APP_TITLE_LIMIT);
        if (!units) return 5;
        length = (uint32_t)units;
#else
        memcpy(next.title, value->data, length * sizeof(*next.title));
#endif
    }
    next.length = length;
    AppState *state = vbvrt_native_state(self);
    *state = next;
    return 0;
}

int32_t vbv_native_vb_application_hinstance_get(
    void *error, intptr_t *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    (void)self;
    const VbaUiHost *host = ui_default_host();
    if (!host->instance) return 453;
    *out = host->instance();
    return 0;
}

int32_t vbv_native_vb_application_threadid_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)error;
    (void)self;
    (void)conversion_locale;
#ifdef _WIN32
    *out = (int32_t)GetCurrentThreadId();
    return 0;
#elif defined(__linux__)
    long thread = syscall(SYS_gettid);
    if (thread < 0) return 5;
    *out = (int32_t)thread;
    return 0;
#else
    (void)out;
    return 453;
#endif
}

int32_t vbv_native_vb_application_previnstance_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)error;
    (void)self;
    (void)conversion_locale;
#ifdef _WIN32
    if (app_instance_error) return app_instance_error;
    *out = previous_instance ? -1 : 0;
    return 0;
#else
    (void)out;
    return 453;
#endif
}

int32_t vbv_native_vb_application_path_get(
    void *error, VbaString *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)error;
    (void)self;
    (void)conversion_locale;
    return executable_name(out, true);
}

int32_t vbv_native_vb_application_exename_get(
    void *error, VbaString *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)error;
    (void)self;
    (void)conversion_locale;
    return executable_name(out, false);
}

int32_t vbv_native_vb_application_initializetitle_method(
    void *error, VbaObject *self, const VbaString *value, const VbaLocale *conversion_locale
) {
    (void)error;
    (void)conversion_locale;
    return set_title(self, value, APP_TITLE_LIMIT - 1);
}

int32_t vbv_native_vb_application_title_get(
    void *error, VbaString *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)error;
    (void)conversion_locale;
    const AppState *state = vbvrt_native_state(self);
    VbaStringView title = {.data = state->title, .length = state->length};
    return vbvrt_string_from_view(out, &title);
}

int32_t vbv_native_vb_application_title_let(
    void *error, VbaObject *self, const VbaString *value, const VbaLocale *conversion_locale
) {
    (void)error;
    (void)conversion_locale;
    return set_title(self, value, APP_TITLE_LIMIT);
}
