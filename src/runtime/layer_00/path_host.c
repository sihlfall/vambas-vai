#ifndef __wasi__
#ifndef _WIN32
#define _GNU_SOURCE
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#endif
#include "path_host.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdio.h>
#include <time.h>

static size_t units_length(const uint16_t *s) {size_t n=0;while(s[n])n++;return n;}
static void release(void *context,void *memory) {(void)context;free(memory);}
static void drop_entries(VbaPathEntry *entries,size_t count) {for(size_t i=0;i<count;i++)free(entries[i].name);free(entries);}
static int entry_add(VbaPathEntry **entries,size_t *count,size_t *capacity,uint16_t *name,int32_t attributes) {
    if(*count==*capacity) {
        size_t next=*capacity?*capacity*2:16;
        if(next<*capacity||next>SIZE_MAX/sizeof(VbaPathEntry)){free(name);return 7;}
        VbaPathEntry *grown=malloc(next*sizeof(*grown));if(!grown){free(name);return 7;}
        if(*count)memcpy(grown,*entries,*count*sizeof(*grown));free(*entries);*entries=grown;*capacity=next;
    }
    size_t length=units_length(name);if(length>INT32_MAX){free(name);return 7;}
    (*entries)[(*count)++]=(VbaPathEntry){name,(uint32_t)length,attributes};return 0;
}
static double date_value(int year,int month,int day,int hour,int minute,int second) {
    static const int before[]={0,31,59,90,120,151,181,212,243,273,304,334};
    int64_t y=(int64_t)year-1,epoch=693593;
    int64_t days=365*y+y/4-y/100+y/400+before[month-1]+day-1-epoch;
    if(month>2&&year%4==0&&(year%100!=0||year%400==0))days++;
    double fraction=(hour*3600+minute*60+second)/86400.0;return (double)days+(days<0?-fraction:fraction);
}

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
static int error_code(DWORD code) {
    switch(code) {
    case ERROR_FILE_NOT_FOUND:return 53;
    case ERROR_PATH_NOT_FOUND:case ERROR_INVALID_DRIVE:return 76;
    case ERROR_ALREADY_EXISTS:case ERROR_FILE_EXISTS:return 58;
    case ERROR_ACCESS_DENIED:case ERROR_SHARING_VIOLATION:case ERROR_LOCK_VIOLATION:return 70;
    case ERROR_DIR_NOT_EMPTY:case ERROR_NOT_SAME_DEVICE:return 75;
    case ERROR_DISK_FULL:case ERROR_HANDLE_DISK_FULL:return 61;
    case ERROR_INVALID_NAME:case ERROR_BAD_PATHNAME:case ERROR_FILENAME_EXCED_RANGE:return 52;
    case ERROR_NOT_ENOUGH_MEMORY:case ERROR_OUTOFMEMORY:return 7;
    default:return 57;
    }
}
static int attrs(DWORD bits) {return (bits&FILE_ATTRIBUTE_READONLY?1:0)|(bits&FILE_ATTRIBUTE_HIDDEN?2:0)|(bits&FILE_ATTRIBUTE_SYSTEM?4:0)|(bits&FILE_ATTRIBUTE_DIRECTORY?16:0)|(bits&FILE_ATTRIBUTE_ARCHIVE?32:0);}
static int32_t path_stat(void *context,const uint16_t *path,VbaPathInfo *out) {
    (void)context;HANDLE file=CreateFileW((const WCHAR*)path,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);
    if(file==INVALID_HANDLE_VALUE)return error_code(GetLastError());
    BY_HANDLE_FILE_INFORMATION info;int error=0;
    if(!GetFileInformationByHandle(file,&info))error=error_code(GetLastError());
    if(!error&&GetFileType(file)!=FILE_TYPE_DISK)error=75;
    FILETIME local;SYSTEMTIME date;
    if(!error&&(!FileTimeToLocalFileTime(&info.ftLastWriteTime,&local)||!FileTimeToSystemTime(&local,&date)))error=57;
    if(!CloseHandle(file)&&!error)error=error_code(GetLastError());if(error)return error;
    *out=(VbaPathInfo){{info.dwVolumeSerialNumber,info.nFileIndexHigh,info.nFileIndexLow},
        (int64_t)(((uint64_t)info.nFileSizeHigh<<32)|info.nFileSizeLow),date_value(date.wYear,date.wMonth,date.wDay,date.wHour,date.wMinute,date.wSecond),attrs(info.dwFileAttributes)};
    return 0;
}
static int32_t path_cwd(void *context,int32_t drive,uint16_t **out,uint32_t *length) {
    (void)context;uint16_t *text=malloc(32768*sizeof(uint16_t));if(!text)return 7;
    if(!_wgetdcwd(drive,(wchar_t*)text,32768)){free(text);return 76;}
    *length=(uint32_t)units_length(text);*out=text;return 0;
}
int32_t vbvrt_executable_path(uint16_t **out, uint32_t *length) {
    for (DWORD capacity = MAX_PATH;;) {
        uint16_t *path = malloc(capacity * sizeof(*path));
        if (!path) return 7;
        DWORD n = GetModuleFileNameW(NULL, (WCHAR *)path, capacity);
        if (n && n < capacity) {
            *out = path;
            *length = n;
            return 0;
        }
        DWORD error = GetLastError();
        free(path);
        if (!n) return error_code(error);
        if (capacity == 32768) return 52;
        capacity *= 2;
        if (capacity > 32768) capacity = 32768;
    }
}
static int32_t path_change(void *context,int32_t op,const uint16_t *path,const uint16_t *other,int32_t attributes) {
    (void)context;BOOL ok=FALSE;
    switch(op) {
    case VBA_PATH_CHDIR:return _wchdir((const wchar_t*)path)?76:0;
    case VBA_PATH_CHDRIVE:return _chdrive(attributes)?76:0;
    case VBA_PATH_MKDIR:ok=CreateDirectoryW((const WCHAR*)path,NULL);break;
    case VBA_PATH_RMDIR:ok=RemoveDirectoryW((const WCHAR*)path);break;
    case VBA_PATH_DELETE:ok=DeleteFileW((const WCHAR*)path);break;
    case VBA_PATH_COPY:ok=CopyFileW((const WCHAR*)path,(const WCHAR*)other,FALSE);break;
    case VBA_PATH_NAME:ok=MoveFileExW((const WCHAR*)path,(const WCHAR*)other,MOVEFILE_COPY_ALLOWED);break;
    case VBA_PATH_SETATTR: {
        DWORD bits=GetFileAttributesW((const WCHAR*)path);if(bits==INVALID_FILE_ATTRIBUTES)return error_code(GetLastError());
        bits&=~(FILE_ATTRIBUTE_READONLY|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_ARCHIVE|FILE_ATTRIBUTE_NORMAL);
        bits|=(attributes&1?FILE_ATTRIBUTE_READONLY:0)|(attributes&2?FILE_ATTRIBUTE_HIDDEN:0)|(attributes&4?FILE_ATTRIBUTE_SYSTEM:0)|(attributes&32?FILE_ATTRIBUTE_ARCHIVE:0);
        ok=SetFileAttributesW((const WCHAR*)path,bits?bits:FILE_ATTRIBUTE_NORMAL);break;
    }
    default:return 5;
    }
    return ok?0:error_code(GetLastError());
}
static int32_t path_list(void *context,const uint16_t *directory,VbaPathEntry **out,size_t *count) {
    (void)context;size_t n=units_length(directory);if(n>INT32_MAX-3)return 7;
    uint16_t *pattern=malloc((n+3)*2);if(!pattern)return 7;memcpy(pattern,directory,n*2);
    if(n&&pattern[n-1]!='/'&&pattern[n-1]!='\\'&&pattern[n-1]!=':')pattern[n++]='\\';
    pattern[n++]='*';pattern[n]=0;
    WIN32_FIND_DATAW data;HANDLE find=FindFirstFileW((const WCHAR*)pattern,&data);free(pattern);
    if(find==INVALID_HANDLE_VALUE){DWORD code=GetLastError();if(code==ERROR_FILE_NOT_FOUND){*out=NULL;*count=0;return 0;}return error_code(code);}
    VbaPathEntry *entries=NULL;size_t used=0,capacity=0;int error=0;
    do {
        const uint16_t *name=(const uint16_t*)data.cFileName;size_t length=units_length(name);
        if((length==1&&name[0]=='.')||(length==2&&name[0]=='.'&&name[1]=='.'))continue;
        uint16_t *copy=malloc((length+1)*2);if(!copy){error=7;break;}memcpy(copy,name,(length+1)*2);
        error=entry_add(&entries,&used,&capacity,copy,attrs(data.dwFileAttributes));if(error)break;
    }while(FindNextFileW(find,&data));
    DWORD last=GetLastError();if(!error&&last!=ERROR_NO_MORE_FILES)error=error_code(last);
    if(!FindClose(find)&&!error)error=error_code(GetLastError());
    if(error){drop_entries(entries,used);return error;}*out=entries;*count=used;return 0;
}
#else
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <dirent.h>
static int error_code(int code) {
    switch(code) {
    case ENOENT:return 53;case ENOTDIR:return 76;
    case EEXIST:return 58;
    case EACCES:case EPERM:case EROFS:case EAGAIN:return 70;
    case ENOTEMPTY:case EISDIR:case EXDEV:return 75;
    case EMFILE:case ENFILE:return 67;
    case ENOSPC:case EDQUOT:return 61;
    case ENAMETOOLONG:case EINVAL:return 52;case ENOMEM:return 7;
    default:return 57;
    }
}
static int path_error(char *path,int code) {
    if(code!=ENOENT)return error_code(code);
    char *slash=strrchr(path,'/');
    if(slash&&slash!=path) {
        *slash=0;struct stat parent;int absent=stat(path,&parent)||!S_ISDIR(parent.st_mode);*slash='/';
        if(absent)return 76;
    }
    return 53;
}
static char *path_utf8(const uint16_t *path) {
    size_t n=units_length(path);if(n>(SIZE_MAX-1)/4)return NULL;
    char *text=malloc(n*4+1);if(!text)return NULL;size_t used=0;
    for(size_t i=0;i<n;i++) {
        uint32_t c=path[i];if(c>=0xd800&&c<=0xdbff)c=0x10000+((c-0xd800)<<10)+(path[++i]-0xdc00);
        if(c<128)text[used++]=(char)c;
        else if(c<0x800){text[used++]=(char)(0xc0|(c>>6));text[used++]=(char)(0x80|(c&63));}
        else if(c<0x10000){text[used++]=(char)(0xe0|(c>>12));text[used++]=(char)(0x80|((c>>6)&63));text[used++]=(char)(0x80|(c&63));}
        else {text[used++]=(char)(0xf0|(c>>18));text[used++]=(char)(0x80|((c>>12)&63));text[used++]=(char)(0x80|((c>>6)&63));text[used++]=(char)(0x80|(c&63));}
    }
    text[used]=0;return text;
}
static int utf16_text(uint16_t **out,const char *text) {
    size_t n=strlen(text);if(n>INT32_MAX||n>(SIZE_MAX/2)-1)return 7;
    uint16_t *units=malloc((n+1)*2);if(!units)return 7;size_t used=0;
    for(size_t i=0;i<n;) {
        uint32_t c=(unsigned char)text[i++],minimum=0;int more=0;
        if(c<128){}else if(c>=0xc2&&c<=0xdf){c&=31;more=1;minimum=0x80;}
        else if(c>=0xe0&&c<=0xef){c&=15;more=2;minimum=0x800;}
        else if(c>=0xf0&&c<=0xf4){c&=7;more=3;minimum=0x10000;}else {free(units);return 52;}
        while(more--){if(i>=n||((unsigned char)text[i]&0xc0)!=0x80){free(units);return 52;}c=(c<<6)|((unsigned char)text[i++]&63);}
        if(c<minimum||c>0x10ffff||(c>=0xd800&&c<=0xdfff)){free(units);return 52;}
        if(c<0x10000)units[used++]=(uint16_t)c;else {c-=0x10000;units[used++]=(uint16_t)(0xd800+(c>>10));units[used++]=(uint16_t)(0xdc00+(c&1023));}
    }
    units[used]=0;*out=units;return 0;
}
int32_t vbvrt_executable_path(uint16_t **out, uint32_t *length) {
#ifdef __linux__
    char name[PATH_MAX + 1];
    ssize_t n = readlink("/proc/self/exe", name, sizeof(name) - 1);
    if (n < 0) return error_code(errno);
    if ((size_t)n == sizeof(name) - 1) return 52;
    name[n] = '\0';
    uint16_t *path;
    int32_t error = utf16_text(&path, name);
    if (error) return error;
    *length = (uint32_t)units_length(path);
    *out = path;
    return 0;
#else
    (void)out;
    (void)length;
    return 453;
#endif
}
static int attrs(const struct stat *info,const char *name) {
    return (!(info->st_mode&0222)?1:0)|(name[0]=='.'&&strcmp(name,".")&&strcmp(name,"..")?2:0)|(S_ISDIR(info->st_mode)?16:0);
}
static int32_t path_stat(void *context,const uint16_t *path,VbaPathInfo *out) {
    (void)context;char *text=path_utf8(path);if(!text)return 7;struct stat info;
    int error=stat(text,&info)?path_error(text,errno):0;
    if(!error&&!S_ISREG(info.st_mode)&&!S_ISDIR(info.st_mode))error=75;
    struct tm date;if(!error&&!localtime_r(&info.st_mtime,&date))error=6;
    if(!error) {
        size_t n=strlen(text);while(n>1&&text[n-1]=='/')text[--n]=0;
        const char *name=strrchr(text,'/');name=name?name+1:text;
        *out=(VbaPathInfo){{(uint64_t)info.st_dev,0,(uint64_t)info.st_ino},info.st_size,
            date_value(date.tm_year+1900,date.tm_mon+1,date.tm_mday,date.tm_hour,date.tm_min,date.tm_sec),attrs(&info,name)};
    }
    free(text);return error;
}
static int32_t path_cwd(void *context,int32_t drive,uint16_t **out,uint32_t *length) {
    (void)context;if(drive)return 76;
    size_t size=256;char *text=NULL;
    for(;;) {
        text=malloc(size);if(!text)return 7;
        if(getcwd(text,size))break;
        int saved=errno;free(text);if(saved!=ERANGE)return error_code(saved);
        if(size>INT32_MAX/2)return 7;size*=2;
    }
    int error=utf16_text(out,text);free(text);if(!error)*length=(uint32_t)units_length(*out);return error;
}
static int region_unlocked(int fd) {
#ifdef F_OFD_GETLK
    struct flock query={.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=0,.l_len=0};
    if(fcntl(fd,F_OFD_GETLK,&query))return error_code(errno);if(query.l_type!=F_UNLCK)return 70;
#else
    (void)fd;
#endif
    return 0;
}
static int copy_file(const char *source,const char *destination,int exclusive) {
    int input=open(source,O_RDONLY|O_CLOEXEC);if(input<0)return error_code(errno);
    struct stat a={0},b={0};int error=fstat(input,&a)?error_code(errno):0;
    if(!error&&!S_ISREG(a.st_mode))error=75;
    if(!error&&flock(input,LOCK_EX|LOCK_NB))error=error_code(errno);
    if(!error)error=region_unlocked(input);
    int output=-1;
    if(!error){output=open(destination,O_WRONLY|O_CREAT|O_CLOEXEC|(exclusive?O_EXCL:0),0666);if(output<0)error=error_code(errno);}
    if(!error&&fstat(output,&b))error=error_code(errno);
    if(!error&&(a.st_dev==b.st_dev&&a.st_ino==b.st_ino))error=70;
    if(!error&&!S_ISREG(b.st_mode))error=75;
    if(!error&&!(b.st_mode&0222))error=70;
    if(!error&&flock(output,LOCK_EX|LOCK_NB))error=error_code(errno);
    if(!error)error=region_unlocked(output);
    if(!error&&ftruncate(output,0))error=error_code(errno);
    unsigned char bytes[16384];
    while(!error) {
        ssize_t count;do {count=read(input,bytes,sizeof(bytes));}while(count<0&&errno==EINTR);
        if(count<0){error=error_code(errno);break;}if(!count)break;
        size_t at=0;while(at<(size_t)count) {
            ssize_t done;do {done=write(output,bytes+at,(size_t)count-at);}while(done<0&&errno==EINTR);
            if(done<=0){error=done?error_code(errno):57;break;}at+=(size_t)done;
        }
    }
    if(!error&&fchmod(output,a.st_mode&0777))error=error_code(errno);
    struct timespec times[2]={a.st_atim,a.st_mtim};
    if(!error&&futimens(output,times))error=error_code(errno);
    if(output>=0&&close(output)&&!error)error=error_code(errno);
    if(close(input)&&!error)error=error_code(errno);return error;
}
static int32_t path_change(void *context,int32_t op,const uint16_t *path,const uint16_t *other,int32_t attributes) {
    (void)context;if(op==VBA_PATH_CHDRIVE)return attributes?76:0;
    char *a=path_utf8(path),*b=other?path_utf8(other):NULL;
    if(!a||(other&&!b)){free(a);free(b);return 7;}
    int error=0,result=0,guard=-1;struct stat info;
    if(op==VBA_PATH_DELETE||op==VBA_PATH_NAME||op==VBA_PATH_SETATTR) {
        if(stat(a,&info))error=error_code(errno);
        if(!error&&S_ISREG(info.st_mode)) {
            guard=open(a,O_RDONLY|O_CLOEXEC);if(guard<0)error=error_code(errno);
            if(!error&&flock(guard,LOCK_EX|LOCK_NB))error=error_code(errno);
            if(!error)error=region_unlocked(guard);
        }
    }
    if(!error)switch(op) {
    case VBA_PATH_CHDIR:result=chdir(a);break;
    case VBA_PATH_MKDIR:result=mkdir(a,0777);break;
    case VBA_PATH_RMDIR:result=rmdir(a);break;
    case VBA_PATH_DELETE:result=unlink(a);break;
    case VBA_PATH_COPY:error=copy_file(a,b,0);break;
    case VBA_PATH_SETATTR:
        if(attributes&~1){error=5;break;}
        result=chmod(a,attributes&1?info.st_mode&~0222:info.st_mode|0200);break;
    case VBA_PATH_NAME:
#ifdef __linux__
        result=renameat2(AT_FDCWD,a,AT_FDCWD,b,RENAME_NOREPLACE);
        if(result&&errno==EXDEV&&S_ISREG(info.st_mode)) {
            /* copy_file needs its own exclusive source guard. */
            if(guard>=0){close(guard);guard=-1;}
            error=copy_file(a,b,1);if(!error)result=unlink(a);else result=0;
        }
#else
        if(S_ISREG(info.st_mode)){result=link(a,b);if(!result)result=unlink(a);}else error=75;
#endif
        break;
    default:error=5;break;
    }
    if(result&&!error)error=path_error(a,errno);
    if(guard>=0&&close(guard)&&!error)error=error_code(errno);free(a);free(b);return error;
}
static int32_t path_list(void *context,const uint16_t *directory,VbaPathEntry **out,size_t *count) {
    (void)context;char *text=path_utf8(directory);if(!text)return 7;
    DIR *folder=opendir(text);int opened_error=errno;free(text);if(!folder)return opened_error==ENOENT?76:error_code(opened_error);
    VbaPathEntry *entries=NULL;size_t used=0,capacity=0;int error=0;struct dirent *entry;
    for(;;) {
        errno=0;entry=readdir(folder);if(!entry){if(errno)error=error_code(errno);break;}
        if(!strcmp(entry->d_name,".")||!strcmp(entry->d_name,".."))continue;
        struct stat info;if(fstatat(dirfd(folder),entry->d_name,&info,0)){if(errno==ENOENT)continue;error=error_code(errno);break;}
        if(!S_ISREG(info.st_mode)&&!S_ISDIR(info.st_mode))continue;
        uint16_t *name=NULL;error=utf16_text(&name,entry->d_name);if(error)break;
        error=entry_add(&entries,&used,&capacity,name,attrs(&info,entry->d_name));if(error)break;
    }
    if(closedir(folder)&&!error)error=error_code(errno);
    if(error){drop_entries(entries,used);return error;}*out=entries;*count=used;return 0;
}
#endif
const VbaPathHost *path_default_host(void) {
    static const VbaPathHost host={path_stat,path_cwd,path_change,path_list,release,
#ifdef _WIN32
        1
#else
        0
#endif
    };return &host;
}
#else
#include "path_host.h"

int32_t vbvrt_executable_path(uint16_t **out, uint32_t *length) {
    (void)out;
    (void)length;
    return 453;
}
#endif
