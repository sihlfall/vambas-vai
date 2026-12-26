#ifndef __wasi__
#ifndef _WIN32
#define _GNU_SOURCE
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#endif
#include "file_host.h"
#include "path_host.h"
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static int host_error(DWORD code) {
    switch(code) {
    case ERROR_FILE_NOT_FOUND:return 53;
    case ERROR_PATH_NOT_FOUND:case ERROR_INVALID_DRIVE:return 76;
    case ERROR_TOO_MANY_OPEN_FILES:return 67;
    case ERROR_ACCESS_DENIED:case ERROR_SHARING_VIOLATION:case ERROR_LOCK_VIOLATION:return 70;
    case ERROR_DISK_FULL:case ERROR_HANDLE_DISK_FULL:return 61;
    case ERROR_INVALID_NAME:case ERROR_BAD_PATHNAME:case ERROR_FILENAME_EXCED_RANGE:return 52;
    case ERROR_NOT_ENOUGH_MEMORY:case ERROR_OUTOFMEMORY:return 7;
    default:return 57;
    }
}
static int32_t host_open_options(void *context,void **out,VbaFileIdentity *identity,const uint16_t *path,uint32_t length,int32_t mode,int32_t access,int32_t deny) {
    (void)context;(void)length;
    _Static_assert(sizeof(WCHAR)==sizeof(uint16_t),"Windows UTF-16 path units");
    DWORD desired=(access&1?GENERIC_READ:0)|(access&2?GENERIC_WRITE:0);
    DWORD sharing=(deny&1?0:FILE_SHARE_READ)|(deny&2?0:FILE_SHARE_WRITE)|FILE_SHARE_DELETE;
    HANDLE h=CreateFileW((const WCHAR*)path,desired,sharing,NULL,mode==1?OPEN_EXISTING:OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return host_error(GetLastError());
    BY_HANDLE_FILE_INFORMATION info;
    if(!GetFileInformationByHandle(h,&info)){int e=host_error(GetLastError());CloseHandle(h);return e;}
    if(GetFileType(h)!=FILE_TYPE_DISK || (info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)){CloseHandle(h);return 75;}
    *identity=(VbaFileIdentity){info.dwVolumeSerialNumber,info.nFileIndexHigh,info.nFileIndexLow};*out=h;return 0;
}
static int32_t host_read(void *context,void *h,void *buffer,size_t count,size_t *done) {
    (void)context;DWORD n=0;if(count>MAXDWORD)count=MAXDWORD;
    if(!ReadFile(h,buffer,(DWORD)count,&n,NULL))return host_error(GetLastError());*done=n;return 0;
}
static int32_t host_write(void *context,void *h,const void *buffer,size_t count,size_t *done) {
    (void)context;DWORD n=0;if(count>MAXDWORD)count=MAXDWORD;
    if(!WriteFile(h,buffer,(DWORD)count,&n,NULL))return host_error(GetLastError());*done=n;return 0;
}
static int32_t host_seek(void *context,void *h,int64_t offset,int origin,int64_t *out) {
    (void)context;LARGE_INTEGER distance,result;distance.QuadPart=offset;
    if(!SetFilePointerEx(h,distance,&result,origin==0?FILE_BEGIN:origin==1?FILE_CURRENT:FILE_END))return host_error(GetLastError());
    if(out)*out=result.QuadPart;return 0;
}
static int32_t host_truncate(void *context,void *h) {(void)context;return SetEndOfFile(h)?0:host_error(GetLastError());}
static int32_t host_close(void *context,void *h) {(void)context;return CloseHandle(h)?0:host_error(GetLastError());}
static int32_t host_length(void *context,void *h,int64_t *out) {
    (void)context;LARGE_INTEGER size;if(!GetFileSizeEx(h,&size))return host_error(GetLastError());*out=size.QuadPart;return 0;
}
static int32_t host_lock(void *context,void *h,int64_t start,int64_t length,int32_t unlock) {
    (void)context;OVERLAPPED position={0};position.Offset=(DWORD)start;position.OffsetHigh=(DWORD)((uint64_t)start>>32);
    uint64_t size=length?(uint64_t)length:UINT64_C(0x7fffffffffffffff)-(uint64_t)start;
    BOOL ok=unlock?UnlockFileEx(h,0,(DWORD)size,(DWORD)(size>>32),&position):
        LockFileEx(h,LOCKFILE_EXCLUSIVE_LOCK|LOCKFILE_FAIL_IMMEDIATELY,0,(DWORD)size,(DWORD)(size>>32),&position);
    return ok?0:host_error(GetLastError());
}
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <unistd.h>
static int host_error(int code) {
    switch(code) {
    case ENOENT:return 53;
    case ENOTDIR:return 76;
    case EACCES:case EPERM:case EROFS:case EAGAIN:return 70;
    case EMFILE:case ENFILE:return 67;
    case ENOSPC:case EDQUOT:return 61;
    case ENAMETOOLONG:case EINVAL:return 52;
    case EISDIR:return 75;
    case ENOMEM:return 7;
    default:return 57;
    }
}
static int descriptor(void *handle) {return (int)((intptr_t)handle-1);}
static int32_t host_open_options(void *context,void **out,VbaFileIdentity *identity,const uint16_t *path,uint32_t length,int32_t mode,int32_t access,int32_t deny) {
    (void)context;
    if((size_t)length>(SIZE_MAX-1)/4)return 7;
    char *utf8=malloc((size_t)length*4+1);if(!utf8)return 7;
    size_t used=0;
    for(uint32_t i=0;i<length;i++) {
        uint32_t code=path[i];
        if(code>=0xd800 && code<=0xdbff) {code=0x10000+((code-0xd800)<<10)+(path[++i]-0xdc00);}
        if(code<0x80)utf8[used++]=(char)code;
        else if(code<0x800){utf8[used++]=(char)(0xc0|(code>>6));utf8[used++]=(char)(0x80|(code&63));}
        else if(code<0x10000){utf8[used++]=(char)(0xe0|(code>>12));utf8[used++]=(char)(0x80|((code>>6)&63));utf8[used++]=(char)(0x80|(code&63));}
        else {utf8[used++]=(char)(0xf0|(code>>18));utf8[used++]=(char)(0x80|((code>>12)&63));utf8[used++]=(char)(0x80|((code>>6)&63));utf8[used++]=(char)(0x80|(code&63));}
    }
    utf8[used]=0;
    int flags=(access==1?O_RDONLY:access==2?O_WRONLY:O_RDWR)|(mode==1?0:O_CREAT)|O_CLOEXEC;
    int fd;do {fd=open(utf8,flags,0666);}while(fd<0&&errno==EINTR);
    int e=fd<0?host_error(errno):0;
    if(fd<0&&errno==ENOENT) {
        char *slash=strrchr(utf8,'/');
        if(slash&&slash!=utf8){*slash=0;struct stat parent;if(stat(utf8,&parent)||!S_ISDIR(parent.st_mode))e=76;}
    }
    free(utf8);if(e)return e;
    struct stat info;
    if(fstat(fd,&info)){e=host_error(errno);close(fd);return e;}
    if(!S_ISREG(info.st_mode)){close(fd);return 75;}
    /* flock is tied to this open description, including read-only descriptors.
       POSIX conservatively treats every Open deny clause as deny-all. */
    if(flock(fd,(deny?LOCK_EX:LOCK_SH)|LOCK_NB)){e=host_error(errno);close(fd);return e;}
    *identity=(VbaFileIdentity){(uint64_t)info.st_dev,0,(uint64_t)info.st_ino};*out=(void*)((intptr_t)fd+1);return 0;
}
static int host_region_check(int fd,int64_t position,int64_t length) {
#ifdef F_OFD_GETLK
    struct flock query={.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=(off_t)position,.l_len=(off_t)length};
    if(fcntl(fd,F_OFD_GETLK,&query))return host_error(errno);
    return query.l_type==F_UNLCK?0:70;
#else
    (void)fd;(void)position;(void)length;return 0;
#endif
}
static int host_range_check(int fd,size_t count) {
    if(!count)return 0;
    off_t position=lseek(fd,0,SEEK_CUR);if(position==(off_t)-1)return host_error(errno);
    return host_region_check(fd,(int64_t)position,(int64_t)count);
}
static int32_t host_read(void *context,void *handle,void *buffer,size_t count,size_t *done) {
    (void)context;int e=host_range_check(descriptor(handle),count);if(e)return e;
    ssize_t n;do {n=read(descriptor(handle),buffer,count);}while(n<0&&errno==EINTR);
    if(n<0)return host_error(errno);*done=(size_t)n;return 0;
}
static int32_t host_write(void *context,void *handle,const void *buffer,size_t count,size_t *done) {
    (void)context;int e=host_range_check(descriptor(handle),count);if(e)return e;
    ssize_t n;do {n=write(descriptor(handle),buffer,count);}while(n<0&&errno==EINTR);
    if(n<0)return host_error(errno);*done=(size_t)n;return 0;
}
static int32_t host_seek(void *context,void *handle,int64_t offset,int origin,int64_t *out) {
    (void)context;off_t p=lseek(descriptor(handle),(off_t)offset,origin==0?SEEK_SET:origin==1?SEEK_CUR:SEEK_END);
    if(p==(off_t)-1)return host_error(errno);if(out)*out=(int64_t)p;return 0;
}
static int32_t host_truncate(void *context,void *handle) {
    (void)context;int fd=descriptor(handle);off_t p=lseek(fd,0,SEEK_CUR);
    if(p==(off_t)-1)return host_error(errno);
    int error=host_region_check(fd,(int64_t)p,0);if(error)return error;
    if(ftruncate(fd,p))return host_error(errno);return 0;
}
static int32_t host_close(void *context,void *handle) {(void)context;return close(descriptor(handle))?host_error(errno):0;}
static int32_t host_length(void *context,void *handle,int64_t *out) {
    (void)context;struct stat info;if(fstat(descriptor(handle),&info))return host_error(errno);*out=(int64_t)info.st_size;return 0;
}
static int32_t host_lock(void *context,void *handle,int64_t start,int64_t length,int32_t unlock) {
    (void)context;
#ifdef F_OFD_SETLK
    int fd=descriptor(handle),flags=fcntl(fd,F_GETFL);if(flags<0)return host_error(errno);
    if(!unlock) {
        struct flock query={.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=(off_t)start,.l_len=(off_t)length};
        if(fcntl(fd,F_OFD_GETLK,&query))return host_error(errno);
        if(query.l_type!=F_UNLCK)return 70;
    }
    /* Read-only file descriptions can take shared kernel locks only. Runtime
       identity checks still exclude all other handles in this instance. */
    struct flock range={.l_type=unlock?F_UNLCK:(flags&O_ACCMODE)==O_RDONLY?F_RDLCK:F_WRLCK,
        .l_whence=SEEK_SET,.l_start=(off_t)start,.l_len=(off_t)length};
    return fcntl(fd,F_OFD_SETLK,&range)?host_error(errno):0;
#else
    (void)handle;(void)start;(void)length;(void)unlock;return 70;
#endif
}
#endif

static int32_t host_open(void *context,void **out,VbaFileIdentity *identity,const uint16_t *path,uint32_t length,int32_t mode) {
    return host_open_options(context,out,identity,path,length,mode,mode==1?1:mode==2?2:3,0);
}
const VbaFileHost *vbvrt_file_default_host(void) {
    static VbaFileHost host={NULL,host_open,host_read,host_write,host_seek,host_truncate,host_close,host_length,host_open_options,host_lock,NULL};
    host.paths=path_default_host();return &host;
}
#endif
