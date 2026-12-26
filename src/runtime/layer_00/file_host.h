#ifndef VBA_FILE_HOST_H
#define VBA_FILE_HOST_H
#include <stdint.h>
#include <stddef.h>

/* Host boundary: no FILE*, descriptor, HANDLE, errno or path encoding escapes
   into VBA semantics. Callbacks return VBA error numbers, zero on success.
   open returns a non-null handle and never truncates. Paths are validated,
   NUL-terminated UTF-16; length
   excludes the terminator. Identity must identify the underlying regular file.
   mode is 1=Input, 2=Output, 4=Random, 8=Append or 32=Binary.
   Random/Binary are read/write and create missing files.
   read/write may transfer fewer bytes; zero read means EOF. seek origins are
   0=start, 1=current, 2=end. Failed seek must leave the cursor unchanged.
   close consumes a handle even when it returns error. */
typedef struct {uint64_t volume,high,low;} VbaFileIdentity;
typedef struct {
    void *context;
    int32_t (*open)(void *,void **,VbaFileIdentity *,const uint16_t *,uint32_t,int32_t);
    int32_t (*read)(void *,void *,void *,size_t,size_t *);
    int32_t (*write)(void *,void *,const void *,size_t,size_t *);
    int32_t (*seek)(void *,void *,int64_t,int,int64_t *);
    int32_t (*truncate)(void *,void *);
    int32_t (*close)(void *,void *);
    /* Non-consuming metadata query; must not change the cursor. */
    int32_t (*length)(void *,void *,int64_t *);
    /* Optional extended open. access/deny are Read=1, Write=2 bit sets.
       open still supplies the legacy mode defaults. Neither open truncates. */
    int32_t (*open_options)(void *,void **,VbaFileIdentity *,const uint16_t *,uint32_t,int32_t,int32_t,int32_t);
    /* Optional nonblocking byte-range lock; length=0 means through future EOF.
       unlock!=0 releases exactly this range. Closing releases every lock. */
    int32_t (*lock)(void *,void *,int64_t,int64_t,int32_t);
    const struct VbaPathHost *paths; /* Optional metadata/directory/mutation services. */
} VbaFileHost;
const VbaFileHost *vbvrt_file_default_host(void);
/* The table copies this interface. Change it only with no active files; NULL
   selects the built-in POSIX/Windows adapter. Context must outlive open files. */
int32_t file_set_host(const VbaFileHost *host);
#endif
