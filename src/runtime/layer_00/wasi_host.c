#ifdef __wasi__
#include "file_host.h"
#include "path_host.h"
#include <stdlib.h>

/* WASI's default host has no native file sharing/locking or path adapter yet.
   Preserve the host interfaces so embedders can install their own services.
   Report unavailable services without acquiring resources or changing outputs. */
static int32_t unavailable_open(
    void *context, void **out, VbaFileIdentity *identity,
    const uint16_t *path, uint32_t length, int32_t mode
) {
    (void)context;
    (void)out;
    (void)identity;
    (void)path;
    (void)length;
    (void)mode;
    return 453;
}

static int32_t unavailable_open_options(
    void *context, void **out, VbaFileIdentity *identity,
    const uint16_t *path, uint32_t length, int32_t mode,
    int32_t access, int32_t deny
) {
    (void)access;
    (void)deny;
    return unavailable_open(context, out, identity, path, length, mode);
}

static int32_t unavailable_read(
    void *context, void *handle, void *buffer, size_t count, size_t *done
) {
    (void)context;
    (void)handle;
    (void)buffer;
    (void)count;
    (void)done;
    return 453;
}

static int32_t unavailable_write(
    void *context, void *handle, const void *buffer, size_t count, size_t *done
) {
    (void)context;
    (void)handle;
    (void)buffer;
    (void)count;
    (void)done;
    return 453;
}

static int32_t unavailable_seek(
    void *context, void *handle, int64_t offset, int origin, int64_t *out
) {
    (void)context;
    (void)handle;
    (void)offset;
    (void)origin;
    (void)out;
    return 453;
}

static int32_t unavailable_handle(void *context, void *handle) {
    (void)context;
    (void)handle;
    return 453;
}

static int32_t unavailable_length(void *context, void *handle, int64_t *out) {
    (void)context;
    (void)handle;
    (void)out;
    return 453;
}

static int32_t unavailable_stat(
    void *context, const uint16_t *path, VbaPathInfo *out
) {
    (void)context;
    (void)path;
    (void)out;
    return 453;
}

static int32_t unavailable_cwd(
    void *context, int32_t drive, uint16_t **out, uint32_t *length
) {
    (void)context;
    (void)drive;
    (void)out;
    (void)length;
    return 453;
}

static int32_t unavailable_change(
    void *context, int32_t operation, const uint16_t *path,
    const uint16_t *other, int32_t attributes
) {
    (void)context;
    (void)operation;
    (void)path;
    (void)other;
    (void)attributes;
    return 453;
}

static int32_t unavailable_list(
    void *context, const uint16_t *directory, VbaPathEntry **out, size_t *count
) {
    (void)context;
    (void)directory;
    (void)out;
    (void)count;
    return 453;
}

static void release(void *context, void *memory) {
    (void)context;
    free(memory);
}

const VbaPathHost *path_default_host(void) {
    static const VbaPathHost host = {
        .stat = unavailable_stat,
        .cwd = unavailable_cwd,
        .change = unavailable_change,
        .list = unavailable_list,
        .release = release
    };
    return &host;
}

const VbaFileHost *vbvrt_file_default_host(void) {
    static VbaFileHost host = {
        .open = unavailable_open,
        .read = unavailable_read,
        .write = unavailable_write,
        .seek = unavailable_seek,
        .truncate = unavailable_handle,
        .close = unavailable_handle,
        .length = unavailable_length,
        .open_options = unavailable_open_options
    };
    host.paths = path_default_host();
    return &host;
}
#endif
