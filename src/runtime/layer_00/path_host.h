#ifndef VBA_PATH_HOST_H
#define VBA_PATH_HOST_H
#include "file_host.h"

typedef struct {VbaFileIdentity identity;int64_t size;double modified;int32_t attributes;} VbaPathInfo;
typedef struct {uint16_t *name;uint32_t length;int32_t attributes;} VbaPathEntry;
enum {VBA_PATH_CHDIR=1,VBA_PATH_CHDRIVE,VBA_PATH_MKDIR,VBA_PATH_RMDIR,VBA_PATH_SETATTR,VBA_PATH_COPY,VBA_PATH_DELETE,VBA_PATH_NAME};
/* Paths are validated NUL-terminated UTF-16. All allocated results are released
   with release, including each entry name and then the list. No OS handles cross
   this boundary. A failed list/cwd call releases its own partial allocations. */
typedef struct VbaPathHost {
    int32_t (*stat)(void *,const uint16_t *,VbaPathInfo *);
    int32_t (*cwd)(void *,int32_t,uint16_t **,uint32_t *);
    int32_t (*change)(void *,int32_t,const uint16_t *,const uint16_t *,int32_t);
    int32_t (*list)(void *,const uint16_t *,VbaPathEntry **,size_t *);
    void (*release)(void *,void *);
    int case_insensitive;
} VbaPathHost;
const VbaPathHost *path_default_host(void);
/* Full path of the running executable. The caller releases the UTF-16 buffer. */
int32_t vbvrt_executable_path(uint16_t **out, uint32_t *length);
#endif
