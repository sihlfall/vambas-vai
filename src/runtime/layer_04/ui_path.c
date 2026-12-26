#include "ui_path.h"
#include "../layer_00/case_map.h"
#include <stdlib.h>
#include <string.h>

static int is_separator(uint16_t c, int windows) {
    return c == (windows ? '\\' : '/');
}

int ui_path_is_drive(VbaStringView path) {
    if (path.length < 2 || path.data[1] != ':') return 0;
    uint16_t c = path.data[0];
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

int ui_path_same_drive(VbaStringView left, VbaStringView right) {
    if (!ui_path_is_drive(left) || !ui_path_is_drive(right)) return 0;
    return vbvrt_case_upper(left.data[0]) == vbvrt_case_upper(right.data[0]);
}

static int is_share(VbaStringView path) {
    return path.length > 2 && path.data[0] == '\\' && path.data[1] == '\\';
}

/* The root includes its separator, if it has one. */
static uint32_t root_length(VbaStringView path, int windows) {
    uint32_t n = 0;
    if (windows && ui_path_is_drive(path)) {
        n = 2;
    } else if (windows && is_share(path)) {
        /* The server and the share. */
        n = 2;
        while (n < path.length && path.data[n] != '\\') n++;
        if (n < path.length) n++;
        while (n < path.length && path.data[n] != '\\') n++;
    }
    return n < path.length && is_separator(path.data[n], windows) ? n + 1 : n;
}

int32_t ui_path_part(VbaStringView path, int32_t n, int windows) {
    uint32_t end = root_length(path, windows);
    for (; n > 0; n--) {
        while (end < path.length && is_separator(path.data[end], windows)) end++;
        if (end >= path.length) return -1;
        while (end < path.length && !is_separator(path.data[end], windows)) end++;
    }
    return (int32_t)end;
}

int32_t ui_path_depth(VbaStringView path, int windows) {
    int32_t depth = 0;
    while (ui_path_part(path, depth + 1, windows) >= 0) depth++;
    return depth;
}

uint32_t ui_path_name(VbaStringView path, int windows) {
    uint32_t n = path.length;
    while (n && !is_separator(path.data[n - 1], windows) && !(windows && path.data[n - 1] == ':')) n--;
    return n;
}

int32_t ui_path_resolve(VbaString *out, VbaStringView base, VbaStringView value, int windows) {
    const uint16_t separator = windows ? '\\' : '/';
    size_t capacity = (size_t)base.length + value.length + 2;
    if (capacity > INT32_MAX) return 7;
    uint16_t *path = malloc(capacity * sizeof(*path));
    if (!path) return 7;
    uint32_t used = 0, at = 0;
    if (windows && is_share(value)) {
        at = root_length(value, windows);
        memcpy(path, value.data, at * sizeof(*path));
        used = at;
    } else {
        if (windows && ui_path_is_drive(value)) at = 2;
        int from_root = at < value.length && is_separator(value.data[at], windows);
        used = from_root ? root_length(base, windows) : base.length;
        if (used) memcpy(path, base.data, used * sizeof(*path));
        if (at && from_root) path[0] = value.data[0]; /* The drive as it was written. */
    }
    if (!used || (windows && used == 2 && path[1] == ':')) path[used++] = separator;
    uint32_t root = root_length((VbaStringView){used, path}, windows);

    while (at < value.length) {
        uint32_t start = at;
        while (at < value.length && !is_separator(value.data[at], windows)) at++;
        uint32_t length = at - start;
        const uint16_t *part = value.data + start;
        at++;
        if (!length || (length == 1 && part[0] == '.')) continue;
        if (length == 2 && part[0] == '.' && part[1] == '.') {
            while (used > root && !is_separator(path[used - 1], windows)) used--;
            if (used > root) used--;
            continue;
        }
        if (!is_separator(path[used - 1], windows)) path[used++] = separator;
        memcpy(path + used, part, length * sizeof(*path));
        used += length;
    }
    while (used > root && is_separator(path[used - 1], windows)) used--;
    VbaStringView view = {used, path};
    int32_t error = vbvrt_string_from_view(out, &view);
    free(path);
    return error;
}

/* Takes the next pattern of a list, without the spaces after it. */
static int next_pattern(VbaStringView *rest, VbaStringView *pattern) {
    if (!rest->data) return 0;
    uint32_t n = 0;
    while (n < rest->length && rest->data[n] != ';') n++;
    *pattern = (VbaStringView){n, rest->data};
    if (n < rest->length) {
        *rest = (VbaStringView){rest->length - n - 1, rest->data + n + 1};
    } else {
        *rest = (VbaStringView){0};
    }
    while (pattern->length && pattern->data[pattern->length - 1] == ' ') pattern->length--;
    return 1;
}

int ui_pattern_valid(VbaStringView patterns, int windows) {
    for (uint32_t i = 0; i < patterns.length; i++) {
        uint16_t c = patterns.data[i];
        if (c == '/' || (windows && (c == '\\' || c == ':'))) return 0;
    }
    VbaStringView pattern;
    while (next_pattern(&patterns, &pattern)) {
        if (!pattern.length) return 0;
    }
    return 1;
}

int ui_pattern_has_wildcard(VbaStringView patterns) {
    for (uint32_t i = 0; i < patterns.length; i++) {
        uint16_t c = patterns.data[i];
        if (c == '*' || c == '?' || c == ';') return 1;
    }
    return 0;
}

static int matches(VbaStringView pattern, VbaStringView name) {
    uint32_t p = 0, n = 0, star = UINT32_MAX, retry = 0;
    while (n < name.length) {
        if (p < pattern.length && pattern.data[p] == '*') {
            star = p++;
            retry = n;
        } else if (
            p < pattern.length &&
            (pattern.data[p] == '?' || vbvrt_case_upper(pattern.data[p]) == vbvrt_case_upper(name.data[n]))
        ) {
            p++;
            n++;
        } else if (star != UINT32_MAX) {
            p = star + 1;
            n = ++retry;
        } else {
            return 0;
        }
    }
    while (p < pattern.length && pattern.data[p] == '*') p++;
    return p == pattern.length;
}

/* A name without an extension also matches "name.*" and "name.". */
int ui_pattern_matches(VbaStringView patterns, VbaStringView name) {
    int dotted = 0;
    for (uint32_t i = 0; i < name.length; i++) dotted |= name.data[i] == '.';
    VbaStringView pattern;
    while (next_pattern(&patterns, &pattern)) {
        if (matches(pattern, name)) return 1;
        uint32_t n = pattern.length;
        if (n && pattern.data[n - 1] == '*') n--;
        if (!n || pattern.data[n - 1] != '.' || dotted) continue;
        pattern.length = n - 1;
        if (matches(pattern, name)) return 1;
    }
    return 0;
}
