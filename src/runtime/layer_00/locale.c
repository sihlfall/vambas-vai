#include "locale.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "locale_windows.h"
#endif

#include "locale_data.h"

const VbaLocale *vbv_locale_system = &vbv_locale_iso;

static const char *installed_source = "fallback";
__attribute__((weak)) VbaLocaleProgram vbv_locale_program;

int32_t vbvrt_locale_install(const VbaLocale *locale) {
    if (!vbvrt_locale_valid(locale)) return 5;
    vbv_locale_system = locale;
    installed_source = "installed";
    return 0;
}

int32_t vbv_locale_install(const VbaLocale *locale) {
    return vbvrt_locale_install(locale);
}

const VbaLocale *vbvrt_locale_host(void) {
    return vbv_locale_program.fixed ? vbv_locale_program.fixed : vbv_locale_system;
}

static int ascii_lower(char c) {
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

static int name_equal_n(const char *a, const char *b, size_t n) {
    size_t i = 0;
    while (i < n && a[i] && ascii_lower(a[i]) == ascii_lower(b[i])) i++;
    return i == n && !a[i];
}

static const VbaLocale *find_n(const char *name, size_t n) {
    for (uint32_t i = 0; i < vbvrt_locale_builtin_count; i++) {
        if (name_equal_n(vbvrt_locale_builtins[i]->name, name, n)) return vbvrt_locale_builtins[i];
    }
    for (uint32_t i = 0; i < vbv_locale_program.count; i++) {
        if (name_equal_n(vbv_locale_program.custom[i]->name, name, n)) return vbv_locale_program.custom[i];
    }
    return NULL;
}

const VbaLocale *vbvrt_locale_find(const char *name) {
    return name ? find_n(name, strlen(name)) : NULL;
}

int32_t vbv_locale_configure(
    const VbaLocale *fixed, const VbaLocale *const *custom, uint32_t count
) {
    if (fixed && !vbvrt_locale_valid(fixed)) return 5;
    if (count && !custom) return 5;
    for (uint32_t i = 0; i < count; i++) {
        const VbaLocale *locale = custom[i];
        if (!vbvrt_locale_valid(locale)) return 5;
        for (uint32_t j = 0; j < vbvrt_locale_builtin_count; j++) {
            if (name_equal_n(vbvrt_locale_builtins[j]->name, locale->name, strlen(locale->name))) return 5;
        }
        for (uint32_t j = 0; j < i; j++) {
            if (name_equal_n(custom[j]->name, locale->name, strlen(locale->name))) return 5;
        }
    }
    vbv_locale_program.custom = custom;
    vbv_locale_program.count = count;
    vbv_locale_program.fixed = fixed;
    return 0;
}

const char *vbvrt_locale_source(void) {
    return installed_source;
}

int32_t vbvrt_locale_os_available(void) {
#ifdef _WIN32
    return 1;
#else
    return 0;
#endif
}

#ifdef _WIN32
/* Only startup reads NLS. Conversion workers use the immutable published copy.
   Separate slots keep the previous snapshot valid if a later startup fails. */
static VbaLocale snapshots[2];
static VbaLocaleWindowsStorage snapshot_storage[2];

static int os_locale(const VbaLocale **out) {
    unsigned slot = vbv_locale_system == &snapshots[0] ? 1 : 0;
    VbaLocale value;
    int error = vbvrt_locale_windows_snapshot(&value, &snapshot_storage[slot]);
    if (error) {
        fprintf(stderr, "vambas: cannot snapshot Windows conversion locale\n");
        return error;
    }
    snapshots[slot] = value;
    *out = &snapshots[slot];
    return 0;
}
#endif

int vbvrt_locale_is_os(const VbaLocale *locale) {
#ifdef _WIN32
    return locale == &snapshots[0] || locale == &snapshots[1];
#else
    (void)locale;
    return 0;
#endif
}

static int source_is(const char *source, size_t length, const char *name) {
    return strlen(name) == length && !memcmp(source, name, length);
}

int32_t vbv_locale_startup(const char *sources) {
    if (!sources) sources = "env,os,iso";
    const char *at = sources;
    unsigned seen = 0;
    const VbaLocale *fallback = NULL;
    for (;;) {
        const char *end = strchr(at, ',');
        size_t length = end ? (size_t)(end - at) : strlen(at);
        unsigned bit = 0;
        if (source_is(at, length, "env")) {
            bit = 1;
        } else if (source_is(at, length, "os")) {
            bit = 2;
        } else if ((fallback = find_n(at, length))) {
            bit = 4;
        }
        if (!bit || (seen & bit) || (end ? bit == 4 : bit != 4)) {
            fprintf(stderr, "vambas: invalid system locale source chain: %s\n", sources);
            return 5;
        }
        seen |= bit;
        if (!end) break;
        at = end + 1;
    }

    const VbaLocale *locale = fallback;
    const char *source = "fallback";
    at = sources;
    for (;;) {
        const char *end = strchr(at, ',');
        size_t length = end ? (size_t)(end - at) : strlen(at);
        if (source_is(at, length, "env")) {
            const char *name = getenv("VAMBAS_LOCALE");
            if (name) {
                locale = vbvrt_locale_find(name);
                if (!locale) {
                    fprintf(stderr, "vambas: unknown conversion locale in VAMBAS_LOCALE: %s\n", name);
                    return 5;
                }
                source = "env";
                break;
            }
        }
#ifdef _WIN32
        if (source_is(at, length, "os")) {
            int error = os_locale(&locale);
            if (error) return error;
            source = "os";
            break;
        }
#endif
        if (!end) break;
        at = end + 1;
    }
    int32_t error = vbvrt_locale_install(locale);
    if (error) return error;
    installed_source = source;
    return 0;
}
