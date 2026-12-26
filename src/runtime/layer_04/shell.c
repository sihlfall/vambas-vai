#include "../layer_02/internal.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#if defined(_WIN32)
#include <windows.h>

typedef struct {
    const WCHAR *title;
    int length;
    WCHAR *buffer;
    DWORD process;
    HWND target;
} ActivationSearch;

static BOOL CALLBACK activation_window(HWND window, LPARAM context) {
    ActivationSearch *search = (ActivationSearch *)context;
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER)) return TRUE;
    if (search->process) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process != search->process) return TRUE;
        search->target = window;
        return FALSE;
    }
    int length = GetWindowTextW(window, search->buffer, search->length + 2);
    if (length < search->length) return TRUE;
    if (CompareStringOrdinal(search->title, search->length, search->buffer, search->length, TRUE) != CSTR_EQUAL) {
        return TRUE;
    }
    if (length == search->length || !search->target) search->target = window;
    return length != search->length;
}

static int32_t activation_wait(void) {
    DWORD process = GetCurrentProcessId();
    for (;;) {
        DWORD foreground = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &foreground);
        if (foreground == process) return 0;
        if (MsgWaitForMultipleObjects(0, NULL, FALSE, 25, QS_ALLINPUT) == WAIT_FAILED) return 5;
        MSG message;
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                PostQuitMessage((int)message.wParam);
                return 5;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
}

static int32_t launch(double *out, const uint16_t *text, uint32_t length, int16_t style) {
    WCHAR *command = calloc((size_t)length + 1, sizeof(WCHAR));
    if (!command) return 7;
    memcpy(command, text, length * sizeof(WCHAR));
    STARTUPINFOW startup = {
        .cb = sizeof(startup), .dwFlags = STARTF_USESHOWWINDOW, .wShowWindow = (WORD)style,
    };
    PROCESS_INFORMATION process = {0};
    BOOL started = CreateProcessW(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process);
    DWORD error = started ? ERROR_SUCCESS : GetLastError();
    free(command);
    switch (error) {
    case ERROR_SUCCESS:
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        *out = process.dwProcessId;
        return 0;
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return 53;
    case ERROR_ACCESS_DENIED:
        return 70;
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:
        return 7;
    default:
        return 5;
    }
}
#elif defined(__linux__)
#include <dlfcn.h>
#include <sys/types.h>

typedef struct {
    unsigned domain;
    int code;
    char *message;
} ShellError;

/* GLib's process API is available independently of GTK and the display. Its
   default spawn mode reaps children without requiring a Forms event loop. */
static int32_t launch(double *out, const uint16_t *text, uint32_t length, int16_t style) {
    (void)style;
    void *lib = dlopen("libglib-2.0.so.0", RTLD_LAZY | RTLD_LOCAL);
    if (!lib) return 453;
    char *(*to_utf8)(const uint16_t *, long, long *, long *, ShellError **) = dlsym(lib, "g_utf16_to_utf8");
    int (*parse)(const char *, int *, char ***, ShellError **) = dlsym(lib, "g_shell_parse_argv");
    int (*spawn)(const char *, char **, char **, int, void (*)(void *), void *, pid_t *, ShellError **) =
        dlsym(lib, "g_spawn_async");
    void (*free_text)(void *) = dlsym(lib, "g_free");
    void (*free_args)(char **) = dlsym(lib, "g_strfreev");
    void (*free_error)(ShellError *) = dlsym(lib, "g_error_free");
    if (!to_utf8 || !parse || !spawn || !free_text || !free_args || !free_error) {
        dlclose(lib);
        return 453;
    }
    enum {
        G_SPAWN_SEARCH_PATH = 1 << 2,
        G_SPAWN_ERROR_FORK = 0,
        G_SPAWN_ERROR_ACCES = 3,
        G_SPAWN_ERROR_PERM = 4,
        G_SPAWN_ERROR_NOENT = 8,
        G_SPAWN_ERROR_NOMEM = 9,
        G_SPAWN_ERROR_NOTDIR = 10,
    };
    char *command = to_utf8(text, length, NULL, NULL, NULL);
    char **argv = NULL;
    ShellError *failure = NULL;
    pid_t pid;
    int32_t error = 5;
    if (command && parse(command, NULL, &argv, NULL)) {
        if (spawn(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, &pid, &failure)) {
            *out = pid;
            error = 0;
        } else if (failure) {
            switch (failure->code) {
            case G_SPAWN_ERROR_NOENT:
            case G_SPAWN_ERROR_NOTDIR:
                error = 53;
                break;
            case G_SPAWN_ERROR_ACCES:
            case G_SPAWN_ERROR_PERM:
                error = 70;
                break;
            case G_SPAWN_ERROR_FORK:
            case G_SPAWN_ERROR_NOMEM:
                error = 7;
                break;
            }
        }
    }
    if (failure) free_error(failure);
    free_args(argv);
    free_text(command);
    dlclose(lib);
    return error;
}
#else
static int32_t launch(double *out, const uint16_t *text, uint32_t length, int16_t style) {
    (void)out;
    (void)text;
    (void)length;
    (void)style;
    return 453;
}
#endif

int32_t vbv_shell(
    double *out, const VbaVariant *pathname, const VbaVariant *windowstyle,
    const VbaLocale *locale
) {
    int16_t style;
    int32_t error = vbv_variant_to(&style, windowstyle, V_I2, locale);
    if (error) return error;
    if (style < 0 || style > 9) return 5;
    VbaString command = {0};
    error = vbv_variant_to(&command, pathname, V_BSTR, locale);
    if (error) return error;
    uint32_t length = vbvrt_bstr_len(command.data);
    if (!length) error = 53;
    for (uint32_t i = 0; !error && i < length; i++) {
        if (!command.data[i]) error = 5;
    }
    if (!error) error = launch(out, command.data, length, style);
    vbvrt_string_drop(command);
    return error;
}

int32_t vbv_appactivate(const VbaVariant *target, const VbaVariant *wait, const VbaLocale *locale) {
#ifdef _WIN32
    int16_t should_wait;
    int32_t error = vbv_variant_to(&should_wait, wait, V_BOOL, locale);
    if (error) return error;
    VbaVariant value = {0};
    error = vbvrt_borrow(&value, target);
    if (error) return error;
    ActivationSearch search = {0};
    if (value.vt == V_BSTR) {
        uint32_t length = vbvrt_bstr_len(value.value.pointer);
        if (!length || length > INT32_MAX - 2) return 5;
        search.title = value.value.pointer;
        search.length = (int)length;
        if (wmemchr(search.title, 0, length)) return 5;
        search.buffer = malloc(((size_t)length + 2) * sizeof(*search.buffer));
        if (!search.buffer) return 7;
    } else {
        double numeric;
        error = vbv_variant_to(&numeric, &value, V_R8, locale);
        if (error) return error;
        if (!(numeric >= 1 && numeric <= UINT32_MAX) || numeric != (DWORD)numeric) return 5;
        search.process = (DWORD)numeric;
    }
    EnumWindows(activation_window, (LPARAM)&search);
    free(search.buffer);
    if (!search.target) return 5;
    if (should_wait) {
        error = activation_wait();
        if (error) return error;
    }
    return SetForegroundWindow(search.target) ? 0 : 5;
#else
    (void)target;
    (void)wait;
    (void)locale;
    return 453;
#endif
}
