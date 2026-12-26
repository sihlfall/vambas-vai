#include "internal.h"
#include "../layer_00/path_host.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>

static int missing(const VbaVariant *value) {
    VbaVariant v={0};return !vbvrt_borrow(&v,value)&&v.vt==V_ERROR&&v.value.error==(int32_t)0x80020004;
}
static int path_units(uint16_t **out,const VbaString *text,int allow_empty,int wildcard) {
    int n=vbvrt_slen(text);if(n<0||(!n&&!allow_empty))return 52;
    if((size_t)n>SIZE_MAX/2-1)return 7;
    uint16_t *units=malloc(((size_t)n+1)*2);if(!units)return 7;int error=0;
    for(int i=0;i<n;i++) {
        uint16_t c=vbvrt_unit(text,i);units[i]=c;
        if(!c||(!wildcard&&(c=='*'||c=='?'))){error=52;break;}
        if(c>=0xd800&&c<=0xdbff) {
            if(i+1>=n){error=52;break;}uint16_t low=vbvrt_unit(text,i+1);
            if(low<0xdc00||low>0xdfff){error=52;break;}units[++i]=low;
        }else if(c>=0xdc00&&c<=0xdfff){error=52;break;}
    }
    units[n]=0;if(error){free(units);return error;}*out=units;return 0;
}
static int path_value(
    uint16_t **out, const VbaVariant *value, int allow_empty, int wildcard,
    const VbaLocale *conversion_locale
) {
    VbaString text={0};int error=vbv_variant_to(&text,value,V_BSTR, conversion_locale);
    if(!error)error=path_units(out,&text,allow_empty,wildcard);vbvrt_string_drop(text);return error;
}
static size_t length(const uint16_t *text) {size_t n=0;while(text[n])n++;return n;}
static int path_host(const VbaFileHost **out) {
    const VbaFileHost *h=file_host();const VbaPathHost *p=h->paths;
    if(!p||!p->stat||!p->cwd||!p->change||!p->list||!p->release)return 70;
    *out=h;return 0;
}
static int text_result(void *out,const uint16_t *units,uint32_t count,int variant) {
    VbaStringView view={count,units};
    return variant?vbv_variant_copy_from_string_view(out,&view):vbvrt_string_from_view(out,&view);
}
static int stat_path(const VbaFileHost *h,const uint16_t *path,VbaPathInfo *info) {
    int error=h->paths->stat(h->context,path,info);
    if(!error&&(info->size<0||info->attributes<0||info->attributes&~55))error=57;
    return error;
}
static int metadata(
    uint16_t **path, const VbaFileHost **h, VbaPathInfo *info, const VbaVariant *value,
    const VbaLocale *conversion_locale
) {
    int error=path_value(path,value,0,0, conversion_locale);if(!error)error=path_host(h);
    if(!error)error=stat_path(*h,*path,info);return error;
}
int32_t vbv_filelen(int32_t *out,const VbaVariant *value, const VbaLocale *conversion_locale) {
    uint16_t *path=NULL;const VbaFileHost *h=NULL;VbaPathInfo info={0};int error=metadata(&path,&h,&info,value, conversion_locale);
    if(!error&&(info.attributes&16))error=75;
    if(!error){(void)file_identity(info.identity,&info.size);if(info.size>INT32_MAX)error=6;}
    if(!error)*out=(int32_t)info.size;free(path);return error;
}
int32_t vbv_filedatetime(
    VbaVariant *out, const VbaVariant *value, const VbaLocale *conversion_locale
) {
    uint16_t *path=NULL;const VbaFileHost *h=NULL;VbaPathInfo info={0};int error=metadata(&path,&h,&info,value, conversion_locale);
    if(!error&&!vbvrt_date_valid(info.modified))error=6;
    if(!error)*out=(VbaVariant){.vt=V_DATE,.value.r8=info.modified};free(path);return error;
}
int32_t vbv_getattr(int32_t *out,const VbaVariant *value, const VbaLocale *conversion_locale) {
    uint16_t *path=NULL;const VbaFileHost *h=NULL;VbaPathInfo info={0};int error=metadata(&path,&h,&info,value, conversion_locale);
    if(!error)*out=info.attributes;free(path);return error;
}
static int drive_number(const uint16_t *text,int32_t *out) {
    uint16_t c=text[0];if(!c){*out=0;return 0;}if(c>='a'&&c<='z')c-=32;
    if(c<'A'||c>'Z')return 5;*out=c-'A'+1;return 0;
}
int32_t vbv_curdir(
    void *out, const VbaVariant *drive, int32_t string_result, const VbaLocale *conversion_locale
) {
    if(string_result!=0&&string_result!=1)return 5;
    uint16_t *path=NULL,*cwd=NULL;uint32_t size=0;int32_t number=0;int error=0;const VbaFileHost *h=NULL;
    if(!missing(drive)){error=path_value(&path,drive,1,0, conversion_locale);if(!error)error=drive_number(path,&number);}
    if(!error)error=path_host(&h);if(!error)error=h->paths->cwd(h->context,number,&cwd,&size);
    if(!error&&size>INT32_MAX)error=7;
    if(!error)error=text_result(out,cwd,size,!string_result);
    if(cwd)h->paths->release(h->context,cwd);free(path);return error;
}
static void entries_drop(const VbaFileHost *h,VbaPathEntry *entries,size_t count) {
    for(size_t i=0;i<count;i++)h->paths->release(h->context,entries[i].name);
    if(entries)h->paths->release(h->context,entries);
}
typedef struct {VbaFileHost host;VbaPathEntry *entries;size_t count,at;uint16_t *pattern;int attributes,active;} Search;
static Search search;
void filesystem_reset(void) {
    if(search.active)entries_drop(&search.host,search.entries,search.count);
    free(search.pattern);search=(Search){0};
}
static int separator(uint16_t c,int windows) {return c=='/'||(windows&&c=='\\');}
static int split_pattern(uint16_t *path,uint16_t **directory,uint16_t **pattern,int windows) {
    size_t n=length(path),start=0;
    for(size_t i=0;i<n;i++)if(separator(path[i],windows))start=i+1;
    if(windows&&start==0&&n>=2&&path[1]==':')start=2;
    for(size_t i=0;i<start;i++)if(path[i]=='*'||path[i]=='?')return 52;
    size_t dir_length=start?start:1,tail=n-start;
    uint16_t *dir=malloc((dir_length+1)*2),*pat=malloc((tail+1)*2);
    if(!dir||!pat){free(dir);free(pat);return 7;}
    if(start)memcpy(dir,path,start*2);else dir[0]='.';dir[dir_length]=0;
    memcpy(pat,path+start,(tail+1)*2);*directory=dir;*pattern=pat;return 0;
}
static uint16_t fold(uint16_t c,int insensitive) {return insensitive&&c>='A'&&c<='Z'?c+32:c;}
static int matches(const uint16_t *name,const uint16_t *pattern,int insensitive) {
    const uint16_t *star=NULL,*retry=NULL;
    /* Windows' conventional all-files spelling also matches extensionless names. */
    if(insensitive&&pattern[0]=='*'&&pattern[1]=='.'&&pattern[2]=='*'&&!pattern[3])return 1;
    while(*name) {
        if(*pattern=='?'||(*pattern&&fold(*pattern,insensitive)==fold(*name,insensitive))){pattern++;name++;}
        else if(*pattern=='*'){star=pattern++;retry=name;}
        else if(star){pattern=star+1;name=++retry;}else return 0;
    }
    while(*pattern=='*')pattern++;return !*pattern;
}
static int entry_order(const void *a,const void *b) {
    const uint16_t *x=((const VbaPathEntry*)a)->name,*y=((const VbaPathEntry*)b)->name;
    while(*x&&*x==*y){x++;y++;}return *x<*y?-1:*x>*y;
}
static int visible(int attributes,int requested) {return !(attributes&(2|4|16)&~requested);}
int32_t vbv_dir(
    VbaString *out, const VbaVariant *value, const VbaVariant *attributes,
    const VbaLocale *conversion_locale
) {
    int32_t requested=0;int error=vbv_variant_to(&requested,attributes,V_I4, conversion_locale);if(error)return error;
    if(requested<0||(requested&~55))return 5;
    if(!missing(value)) {
        uint16_t *path=NULL,*directory=NULL,*pattern=NULL;const VbaFileHost *h=NULL;VbaPathEntry *entries=NULL;size_t count=0;
        error=path_value(&path,value,1,1, conversion_locale);if(!error)error=path_host(&h);
        if(!error)error=split_pattern(path,&directory,&pattern,h->paths->case_insensitive);
        if(!error){error=h->paths->list(h->context,directory,&entries,&count);if(error==53||error==76)error=0;}
        free(path);free(directory);
        if(error){free(pattern);return error;}
        if(count>1)qsort(entries,count,sizeof(*entries),entry_order);
        filesystem_reset();search=(Search){*h,entries,count,0,pattern,requested,1};
    }else if(requested||!search.active)return 5;
    while(search.at<search.count) {
        VbaPathEntry *entry=&search.entries[search.at];
        if(visible(entry->attributes,search.attributes)&&matches(entry->name,search.pattern,search.host.paths->case_insensitive)) {
            error=text_result(out,entry->name,entry->length,0);if(!error)search.at++;return error;
        }
        search.at++;
    }
    error=text_result(out,NULL,0,0);if(!error)filesystem_reset();return error;
}
static int change_one(
    const VbaVariant *value, int op, const VbaVariant *attributes,
    const VbaLocale *conversion_locale
) {
    uint16_t *path=NULL;const VbaFileHost *h=NULL;int error=path_value(&path,value,0,0, conversion_locale);int32_t bits=0;VbaPathInfo info={0};
    if(!error&&attributes)error=vbv_variant_to(&bits,attributes,V_I4, conversion_locale);
    if(!error&&(bits<0||bits&~39))error=5;
    if(!error)error=path_host(&h);
    if(!error&&op!=VBA_PATH_MKDIR)error=stat_path(h,path,&info);
    if(error==53&&(op==VBA_PATH_CHDIR||op==VBA_PATH_RMDIR))error=76;
    if(!error&&op==VBA_PATH_SETATTR&&file_identity(info.identity,NULL))error=55;
    if(!error&&(op==VBA_PATH_CHDIR||op==VBA_PATH_RMDIR)&&!(info.attributes&16))error=76;
    if(!error)error=h->paths->change(h->context,op,path,NULL,bits);
    if(error==58&&op==VBA_PATH_MKDIR)error=75;
    free(path);return error;
}
int32_t vbv_chdir(const VbaVariant *path, const VbaLocale *conversion_locale) {return change_one(path,VBA_PATH_CHDIR,NULL, conversion_locale);}
int32_t vbv_mkdir(const VbaVariant *path, const VbaLocale *conversion_locale) {return change_one(path,VBA_PATH_MKDIR,NULL, conversion_locale);}
int32_t vbv_rmdir(const VbaVariant *path, const VbaLocale *conversion_locale) {return change_one(path,VBA_PATH_RMDIR,NULL, conversion_locale);}
int32_t vbv_setattr(
    const VbaVariant *path, const VbaVariant *attributes, const VbaLocale *conversion_locale
) {return change_one(path,VBA_PATH_SETATTR,attributes, conversion_locale);}
int32_t vbv_chdrive(const VbaVariant *value, const VbaLocale *conversion_locale) {
    uint16_t *path=NULL;int32_t drive=0;const VbaFileHost *h=NULL;int error=path_value(&path,value,1,0, conversion_locale);
    if(!error)error=drive_number(path,&drive);
    if(!error&&drive){error=path_host(&h);if(!error)error=h->paths->change(h->context,VBA_PATH_CHDRIVE,path,NULL,drive);}
    free(path);return error;
}
static int change_pair(uint16_t *source,uint16_t *destination,int op) {
    const VbaFileHost *h=NULL;VbaPathInfo a={0},b={0};int error=path_host(&h);
    if(!error)error=stat_path(h,source,&a);
    if(!error&&file_identity(a.identity,NULL))error=55;
    if(!error&&op==VBA_PATH_COPY&&(a.attributes&16))error=75;
    if(!error) {
        int found=stat_path(h,destination,&b);
        if(!found) {
            if(file_identity(b.identity,NULL))error=55;
            else if(op==VBA_PATH_NAME)error=58;
            else if(b.attributes&16)error=75;
            else if(b.attributes&1)error=70;
            else if(a.identity.volume==b.identity.volume&&a.identity.high==b.identity.high&&a.identity.low==b.identity.low)error=70;
        }else if(found!=53)error=found;
    }
    if(!error)error=h->paths->change(h->context,op,source,destination,0);return error;
}
int32_t vbv_filecopy(
    const VbaVariant *source, const VbaVariant *destination, const VbaLocale *conversion_locale
) {
    uint16_t *a=NULL,*b=NULL;int error=path_value(&a,source,0,0, conversion_locale);if(!error)error=path_value(&b,destination,0,0, conversion_locale);
    if(!error)error=change_pair(a,b,VBA_PATH_COPY);free(a);free(b);return error;
}
int32_t vbv_file_name(const VbaString *source,const VbaString *destination) {
    uint16_t *a=NULL,*b=NULL;int error=path_units(&a,source,0,0);if(!error)error=path_units(&b,destination,0,0);
    if(!error)error=change_pair(a,b,VBA_PATH_NAME);free(a);free(b);return error;
}
static int delete_one(const VbaFileHost *h,const uint16_t *path) {
    VbaPathInfo info={0};int error=stat_path(h,path,&info);if(error)return error;
    if(info.attributes&16)return 75;if(file_identity(info.identity,NULL))return 55;
    if(info.attributes&1)return 70;
    return h->paths->change(h->context,VBA_PATH_DELETE,path,NULL,0);
}
int32_t vbv_kill(const VbaVariant *value, const VbaLocale *conversion_locale) {
    uint16_t *path=NULL,*directory=NULL,*pattern=NULL;const VbaFileHost *h=NULL;int error=path_value(&path,value,0,1, conversion_locale);
    if(!error)error=path_host(&h);
    int wildcard=0;if(!error)for(size_t i=0;path[i];i++)if(path[i]=='*'||path[i]=='?')wildcard=1;
    if(!error&&!wildcard)error=delete_one(h,path);
    if(!error&&wildcard) {
        VbaPathEntry *entries=NULL;size_t count=0,deleted=0;
        error=split_pattern(path,&directory,&pattern,h->paths->case_insensitive);
        if(!error)error=h->paths->list(h->context,directory,&entries,&count);
        if(!error&&count>1)qsort(entries,count,sizeof(*entries),entry_order);
        for(size_t i=0;i<count&&!error;i++)if(!(entries[i].attributes&16)&&matches(entries[i].name,pattern,h->paths->case_insensitive)) {
            size_t n=length(directory),m=entries[i].length;
            if(n>SIZE_MAX/2-m-2){error=7;break;}
            uint16_t *full=malloc((n+m+2)*2);if(!full){error=7;break;}
            memcpy(full,directory,n*2);
            if(!(h->paths->case_insensitive&&n&&full[n-1]==':'))full[n++]='/';
            memcpy(full+n,entries[i].name,(m+1)*2);
            error=delete_one(h,full);free(full);if(!error)deleted++;
        }
        if(entries)entries_drop(h,entries,count);if(!error&&!deleted)error=53;
    }
    free(path);free(directory);free(pattern);return error;
}
