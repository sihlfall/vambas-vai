#include "strings.h"
#include "case_map.h"
#include "text_search.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif

uint32_t vbvrt_format_case(
    uint16_t *out, const uint16_t *text, uint32_t length, int upper,
    const struct VbaLocale *locale
) {
    /* Measured alike in every region. */
    (void)locale;
    if (!out) return length;
    if (out != text) memcpy(out, text, (size_t)length * 2);
    vbvrt_case_text(out, length, upper);
    return length;
}

uint32_t vbvrt_bstr_bytes(const uint16_t *s) {
    uint32_t bytes = 0;
    if (s) memcpy(&bytes, (const unsigned char*)s - 4, 4);
    return bytes;
}

uint32_t vbvrt_bstr_len(const uint16_t *s) {
    return vbvrt_bstr_bytes(s) / 2;
}

#ifdef _WIN32
/* -alloc variants consult the test hook before SDK allocations. The probe
   is freed immediately: OleAut32 allocations are released by the SDK. */
int vbvrt_sdk_allocation_fails(void) {
#ifdef VBA_TEST_ALLOC_HOOKS
    void *probe=malloc(1);
    if(!probe) return 1;
    free(probe);
#endif
    return 0;
}

#endif

uint16_t *vbvrt_bstr_alloc(const uint16_t *s, uint32_t n) {
    if(n>INT32_MAX)return NULL;
#if UINTPTR_MAX == UINT32_MAX
    if(n>(SIZE_MAX-6)/2)return NULL;
#endif
#ifdef _WIN32
    if(vbvrt_sdk_allocation_fails()) return NULL;
    return (uint16_t*)SysAllocStringLen((const OLECHAR*)s,n);
#else
    unsigned char *p=malloc((size_t)n*2+6);
    if (!p) return NULL;
    uint32_t bytes=n*2;
    memcpy(p,&bytes,4);
    uint16_t *out=(uint16_t*)(p+4);
    if (s && n) memcpy(out,s,(size_t)n*2);
    out[n]=0;
    return out;
#endif
}

/* Byte BSTRs retain odd lengths and a full UTF-16 zero terminator. */
uint16_t *vbvrt_bstr_alloc_bytes(const void *source,uint32_t bytes) {
#if UINTPTR_MAX == UINT32_MAX
    if(bytes>SIZE_MAX-6)return NULL;
#endif
#ifdef _WIN32
    if(vbvrt_sdk_allocation_fails()) return NULL;
    return (uint16_t*)SysAllocStringByteLen((const char*)source,bytes);
#else
    if(bytes>INT32_MAX)return NULL;
    unsigned char *p=malloc((size_t)bytes+6);if(!p)return NULL;
    memcpy(p,&bytes,4);
    if(source && bytes)memcpy(p+4,source,bytes);
    p[4+bytes]=p[5+bytes]=0;return (uint16_t*)(p+4);
#endif
}

void vbv_bstr_free(void *s) {
#ifdef _WIN32
    SysFreeString((BSTR)s);
#else
    if (s) free((unsigned char*)s-4);
#endif
}

int vbvrt_slen(const VbaString *s) { return (int)vbvrt_bstr_len(s->data); }

uint16_t vbvrt_unit(const VbaString *s,int i) { uint16_t unit;memcpy(&unit,(const unsigned char*)s->data+(size_t)i*2,2);return unit; }

VbaStringView vbvrt_string_view(const VbaString *s) { return (VbaStringView){vbvrt_bstr_len(s->data),s->data}; }

void vbvrt_string_drop(VbaString s) { vbv_bstr_free(s.data); }

static int string_from_units(VbaString *out,const uint16_t *data,uint32_t length) {
    if(length>INT32_MAX)return 14;
    uint16_t *next=vbvrt_bstr_alloc(data,length);if(!next)return 14;
    *out=(VbaString){.data=next};return 0;
}

int32_t vbvrt_string_from_view(VbaString *out,const VbaStringView *view) { return string_from_units(out,view->data,view->length); }

static int string_from_bstr(VbaString *out,const uint16_t *b) {
    uint16_t *next=b?vbvrt_bstr_alloc_bytes(b,vbvrt_bstr_bytes(b)):NULL;
    if(b && !next)return 14;
    *out=(VbaString){.data=next};return 0;
}

int32_t vbvrt_string_copy_construct(VbaString *out,const VbaString *s) { return string_from_bstr(out,s->data); }

int32_t vbv_string_align(VbaString *out,const VbaString *source,int32_t width,int32_t right) {
    if(width<0 || (right!=0 && right!=1))return 5;
    int32_t length=vbvrt_slen(source),copied=length<width?length:width;
    uint16_t *data=vbvrt_bstr_alloc(NULL,(uint32_t)width);if(!data)return 14;
    for(int32_t i=0;i<width;i++)data[i]=32;
    if(copied)memcpy(data+(right?width-copied:0),source->data,(size_t)copied*2);
    *out=(VbaString){.data=data};return 0;
}

static void *bstr_alloc_bytes(uint32_t bytes) { return vbvrt_bstr_alloc_bytes(NULL,bytes); }

void *vbv_bstr_alloc_storage(uint64_t bytes) {
    if(bytes<6 || bytes-6>UINT32_MAX)return NULL;
    void *data=bstr_alloc_bytes((uint32_t)(bytes-6));
    return data?(unsigned char*)data-4:NULL;
}

void vbv_bstr_free_storage(void *storage) {
    vbv_bstr_free(storage?(unsigned char*)storage+4:NULL);
}

int vbvrt_compare_bstr(const uint16_t *a,const uint16_t *b) {
    VbaStringView left={vbvrt_bstr_len(a),a},right={vbvrt_bstr_len(b),b};
    return vbv_string_view_compare(&left,&right,0);
}

int32_t vbv_string_view_compare(const VbaStringView *left,const VbaStringView *right,int32_t mode) {
    (void)mode; /* Reserved for locale/comparison mode; currently binary UTF-16. */
    uint32_t na=left->length,nb=right->length,n=na<nb?na:nb;
    for(uint32_t i=0;i<n;i++) {
        uint16_t a,b;
        memcpy(&a,(const unsigned char*)left->data+(size_t)i*2,2);
        memcpy(&b,(const unsigned char*)right->data+(size_t)i*2,2);
        if(a!=b)return a<b?-1:1;
    }
    return na<nb?-1:na>nb?1:0;
}

void vbv_fixed_string_from_view(void *out,uint32_t width,const VbaStringView *source) {
    uint32_t n=source->length<width?source->length:width;
    if(n)memmove(out,source->data,(size_t)n*2);
    const uint16_t space=32;
    for(uint32_t i=n;i<width;i++)memcpy((unsigned char*)out+(size_t)i*2,&space,2);
}

static VbaStringView view_slice(const VbaStringView *source,uint32_t start,uint32_t length) {
    return (VbaStringView){length,length?(const uint16_t*)((const unsigned char*)source->data+(size_t)start*2):NULL};
}

int32_t mid_slice(VbaStringView *out,const VbaStringView *source,int32_t start,int32_t count) {
    if(start<1 || count<0)return 5;
    uint32_t at=(uint32_t)start-1;
    if(at>source->length)at=source->length;
    uint32_t n=(uint32_t)count<source->length-at?(uint32_t)count:source->length-at;
    *out=view_slice(source,at,n);return 0;
}

int32_t vbv_string_mid(VbaString *out,const VbaString *source,int32_t start,int32_t count) {
    VbaStringView view=vbvrt_string_view(source),slice;
    int32_t error=mid_slice(&slice,&view,start,count);
    return error?error:vbvrt_string_from_view(out,&slice);
}

int32_t vbv_trim_slice(VbaStringView *out,const VbaStringView *source,int32_t sides) {
    if(sides<1 || sides>3)return 5;
    uint32_t start=0,end=source->length;
    uint16_t unit;
    if(sides&1)while(start<end) {
        memcpy(&unit,(const unsigned char*)source->data+(size_t)start*2,2);
        if(unit!=32)break;
        ++start;
    }
    if(sides&2)while(end>start) {
        memcpy(&unit,(const unsigned char*)source->data+(size_t)(end-1)*2,2);
        if(unit!=32)break;
        --end;
    }
    *out=view_slice(source,start,end-start);return 0;
}

int32_t vbvrt_view_find(const VbaStringView *text,const VbaStringView *needle,uint32_t start) {
    uint32_t n=text->length,m=needle->length;
    if(m>n || start>n-m)return -1;
    if(!m)return (int32_t)start;
    for(uint32_t at=start;at<=n-m;at++) {
        if(!memcmp((const unsigned char*)text->data+(size_t)at*2,needle->data,(size_t)m*2))return (int32_t)at;
    }
    return -1;
}

int32_t vbv_instrrev_view(
    int32_t *out, const VbaStringView *text, const VbaStringView *needle,
    int32_t start, int32_t compare, const struct VbaLocale *locale
) {
    if (start == 0 || start < -1) return 5;
    VbaSearchMode mode;
    int32_t error = vbvrt_search_mode(&mode, compare, locale);
    if (error) return error;
    int32_t n = (int32_t)text->length, result = 0;
    if (start == -1) start = n;
    if (n && start <= n) {
        if (!needle->length) {
            result = start;
        } else {
            result = vbvrt_search_find_last(text, needle, (uint32_t)start, mode) + 1;
        }
    }
    *out = result;
    return 0;
}
