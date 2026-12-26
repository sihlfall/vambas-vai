#include <math.h>
#include "builtins.h"
#include "../layer_00/ansi.h"
#include "../layer_00/case_map.h"
#include "../layer_00/text_compare.h"
#include "../layer_00/text_search.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif

/* Library operations share Automation coercions and ownership with Variant,
   String and SAFEARRAY operations. Outputs commit only after success. */
static int builtin_string(
    const VbaVariant *source, VbaVariant *owner, const uint16_t **text,
    const VbaLocale *conversion_locale
) {
    VbaVariant value={0};
    int error=vbvrt_borrow(&value,source); if(error) return error;
    if(value.vt==V_BSTR) { *text=value.value.pointer; return 0; }
    error=vbvrt_convert(owner,&value,V_BSTR, conversion_locale);
    if(!error) *text=owner->value.pointer;
    return error;
}
/* InStrB accepts the Compare values of InStr and -1, but always compares bytes. */
static int check_instrb_compare(const VbaVariant *source, const VbaLocale *conversion_locale) {
    VbaVariant value = {0};
    int error = vbvrt_convert(&value, source, V_I4, conversion_locale);
    if (error) return error;
    if (value.value.i4 == -1) return 0;
    VbaSearchMode unused;
    return vbvrt_search_mode(&unused, value.value.i4, conversion_locale);
}
static int builtin_string_result(
    void *out, VbaVariant *result, int dollar, const VbaLocale *conversion_locale
) {
    int error=0;
    if(dollar) error=vbv_variant_to(out,result,V_BSTR, conversion_locale);
    else { *(VbaVariant*)out=*result; memset(result,0,sizeof(*result)); }
    vbv_variant_clear(result);
    return error;
}
static uint16_t builtin_view_unit(const VbaStringView *source,uint32_t index) {
    uint16_t unit;memcpy(&unit,(const unsigned char*)source->data+(size_t)index*2,2);return unit;
}
/* Only input access differs. Keep the existing BSTR allocation and subsequent
   builtin_string_result publication, including the extra $ result conversion. */
static int builtin_left_result(VbaVariant *result,const VbaStringView *source,int32_t count) {
    uint32_t n=source->length;if((uint32_t)count<n)n=(uint32_t)count;
    result->vt=V_BSTR;result->value.pointer=vbvrt_bstr_alloc(source->data,n);
    return result->value.pointer?0:14;
}
static int builtin_right_result(VbaVariant *result,const VbaStringView *source,int32_t count) {
    uint32_t size=source->length,n=(uint32_t)count;if(n>size)n=size;
    const uint16_t *start=source->data?(const uint16_t*)((const unsigned char*)source->data+(size_t)(size-n)*2):NULL;
    result->vt=V_BSTR;result->value.pointer=vbvrt_bstr_alloc(start,n);
    return result->value.pointer?0:14;
}
static int builtin_trim_result(VbaVariant *result,const VbaStringView *source,int32_t sides) {
    uint32_t start=0,end=source->length;
    if(sides&1)while(start<end && builtin_view_unit(source,start)==0x20)start++;
    if(sides&2)while(end>start && builtin_view_unit(source,end-1)==0x20)end--;
    const uint16_t *text=source->data?(const uint16_t*)((const unsigned char*)source->data+(size_t)start*2):NULL;
    result->vt=V_BSTR;result->value.pointer=vbvrt_bstr_alloc(text,end-start);
    return result->value.pointer?0:14;
}
static int builtin_case_result(VbaVariant *result,const VbaStringView *source,int32_t upper) {
    uint32_t n=source->length;
    result->vt=V_BSTR;result->value.pointer=vbvrt_bstr_alloc(source->data,n);
    if(!result->value.pointer)return 14;
    vbvrt_case_text(result->value.pointer, n, upper);
    return 0;
}
static int builtin_repeat_result(VbaVariant *result,int32_t count,uint16_t unit) {
    result->vt=V_BSTR;result->value.pointer=vbvrt_bstr_alloc(NULL,(uint32_t)count);
    if(!result->value.pointer)return 14;
    uint16_t *p=result->value.pointer;
    for(int32_t i=0;i<count;i++)p[i]=unit;
    return 0;
}
int32_t vbv_case_view(
    void *out, const VbaStringView *source, int32_t upper, int32_t dollar,
    const VbaLocale *conversion_locale
) {
    VbaVariant result={0};int error=builtin_case_result(&result,source,upper);
    return error?error:builtin_string_result(out,&result,dollar, conversion_locale);
}
int32_t vbv_ascw_view(int16_t *out,const VbaStringView *source) {
    if(!source->length)return 5;
    uint16_t unit=builtin_view_unit(source,0);memcpy(out,&unit,2);return 0;
}
int32_t vbv_ascw(int16_t *out,const VbaVariant *source, const VbaLocale *conversion_locale) {
    VbaVariant owner={0}; const uint16_t *text=NULL;
    int error=builtin_string(source,&owner,&text, conversion_locale);
    if(!error) {
        VbaStringView view={vbvrt_bstr_len(text),text};error=vbv_ascw_view(out,&view);
    }
    vbv_variant_clear(&owner); return error;
}
int32_t vbv_strcomp(
    VbaVariant *out, const VbaVariant *left, const VbaVariant *right, const VbaVariant *mode,
    const VbaLocale *conversion_locale
) {
    VbaVariant comparison = {0};
    int error = vbvrt_convert(&comparison, mode, V_I4, conversion_locale);
    if (error) return error;
    int32_t compare = comparison.value.i4;
    int binary = compare == 0;
    VbaTextRule rule;
    if (!binary) error = vbvrt_text_rule(&rule, compare, conversion_locale);
    if (error) return error;

    VbaVariant a = {0}, b = {0}, oa = {0}, ob = {0};
    error = vbvrt_borrow(&a, left);
    if (error) return error;
    error = vbvrt_borrow(&b, right);
    if (error) return error;
    if (a.vt == V_NULL || b.vt == V_NULL) {
        *out = (VbaVariant){.vt = V_NULL};
        return 0;
    }
    const uint16_t *sa = NULL, *sb = NULL;
    error = builtin_string(&a, &oa, &sa, conversion_locale);
    if (!error) error = builtin_string(&b, &ob, &sb, conversion_locale);
    if (!error && binary) {
        VbaStringView left_view = {vbvrt_bstr_len(sa), sa}, right_view = {vbvrt_bstr_len(sb), sb};
        error = vbv_strcomp_view(out, &left_view, &right_view, 0);
    } else if (!error) {
        VbaStringView left_view = {vbvrt_bstr_len(sa), sa}, right_view = {vbvrt_bstr_len(sb), sb};
        int order;
        error = vbvrt_text_order(&order, &left_view, &right_view, &rule);
        if (!error) *out = (VbaVariant){.vt = V_I2, .value.i2 = (int16_t)order};
    }
    vbv_variant_clear(&oa);
    vbv_variant_clear(&ob);
    return error;
}
int32_t vbv_instr(
    VbaVariant *out, const VbaVariant *start, const VbaVariant *text, const VbaVariant *needle,
    const VbaVariant *mode, const VbaLocale *conversion_locale
) {
    VbaVariant from = {0}, comparison = {0};
    int error = vbvrt_convert(&from, start, V_I4, conversion_locale);
    if (error) return error;
    if (from.value.i4 < 1) return 5;
    error = vbvrt_convert(&comparison, mode, V_I4, conversion_locale);
    if (error) return error;
    int32_t compare = comparison.value.i4;
    VbaSearchMode search;
    error = vbvrt_search_mode(&search, compare, conversion_locale);
    if (error) return error;

    VbaVariant a = {0}, b = {0}, oa = {0}, ob = {0};
    error = vbvrt_borrow(&a, text);
    if (error) return error;
    error = vbvrt_borrow(&b, needle);
    if (error) return error;
    if (a.vt == V_NULL || b.vt == V_NULL) {
        *out = (VbaVariant){.vt = V_NULL};
        return 0;
    }
    const uint16_t *sa = NULL, *sb = NULL;
    error = builtin_string(&a, &oa, &sa, conversion_locale);
    if (!error) error = builtin_string(&b, &ob, &sb, conversion_locale);
    if (!error) {
        VbaStringView text_view = {vbvrt_bstr_len(sa), sa}, needle_view = {vbvrt_bstr_len(sb), sb};
        error = vbv_instr_view(
            out, from.value.i4, &text_view, &needle_view, compare, conversion_locale
        );
    }
    vbv_variant_clear(&oa);
    vbv_variant_clear(&ob);
    return error;
}
int32_t vbv_instrrev(
    int32_t *out, const VbaString *text, const VbaString *needle, int32_t start,
    int32_t compare, const VbaLocale *conversion_locale
) {
    VbaStringView text_view = vbvrt_string_view(text), needle_view = vbvrt_string_view(needle);
    return vbv_instrrev_view(out, &text_view, &needle_view, start, compare, conversion_locale);
}
int32_t vbv_replace(
    VbaString *out, const VbaString *text, const VbaString *find, const VbaString *replacement,
    int32_t start, int32_t count, int32_t compare, const VbaLocale *conversion_locale
) {
    VbaStringView text_view=vbvrt_string_view(text),find_view=vbvrt_string_view(find),replacement_view=vbvrt_string_view(replacement);
    return vbv_replace_view(out,&text_view,&find_view,&replacement_view,start,count,compare, conversion_locale);
}
int32_t vbv_left(
    void *out, const VbaVariant *source, const VbaVariant *length, int32_t dollar,
    const VbaLocale *conversion_locale
) {
    VbaVariant count={0},value={0},owner={0},result={0};
    int error=vbvrt_convert(&count,length,V_I4, conversion_locale); if(error) return error;
    if(count.value.i4<0) return 5;
    error=vbvrt_borrow(&value,source); if(error) return error;
    if(value.vt==V_NULL) { result.vt=V_NULL; return builtin_string_result(out,&result,dollar, conversion_locale); }
    const uint16_t *text=NULL;
    error=builtin_string(&value,&owner,&text, conversion_locale);
    if(!error) {
        VbaStringView view={vbvrt_bstr_len(text),text};
        error=builtin_left_result(&result,&view,count.value.i4);
    }
    vbv_variant_clear(&owner);
    if(error) return error;
    return builtin_string_result(out,&result,dollar, conversion_locale);
}
int32_t vbv_mid(
    void *out, const VbaVariant *source, const VbaVariant *start, const VbaVariant *length,
    int32_t dollar, const VbaLocale *conversion_locale
) {
    if(dollar!=0 && dollar!=1)return 5;
    VbaVariant from={0},count={0},optional={0},value={0},default_value={0},owner={0},result={0};
    int error=vbvrt_convert(&from,start,V_I4, conversion_locale);if(error)return error;
    error=vbvrt_borrow(&optional,length);if(error)return error;
    int32_t size=INT32_MAX;
    if(optional.vt!=V_ERROR || optional.value.error!=(int32_t)0x80020004) {
        error=vbvrt_convert(&count,&optional,V_I4, conversion_locale);if(error)return error;
        size=count.value.i4;
    }
    if(from.value.i4<1 || size<0)return 5;
    error=vbvrt_object_operand(&default_value,&source, conversion_locale);
    if(!error)error=vbvrt_borrow(&value,source);
    if(!error && value.vt==V_NULL)result.vt=V_NULL;
    else if(!error) {
        const uint16_t *text=NULL;
        error=builtin_string(&value,&owner,&text, conversion_locale);
        if(!error) {
            uint32_t total=vbvrt_bstr_len(text),offset=(uint32_t)from.value.i4-1;
            uint32_t remaining=offset<total?total-offset:0;
            uint32_t n=(uint32_t)size<remaining?(uint32_t)size:remaining;
            result.vt=V_BSTR;
            result.value.pointer=vbvrt_bstr_alloc(n?text+offset:NULL,n);
            if(!result.value.pointer)error=14;
        }
    }
    vbv_variant_clear(&owner);vbv_variant_clear(&default_value);
    if(error)return error;
    return builtin_string_result(out,&result,dollar, conversion_locale);
}
int32_t vbv_right(
    void *out, const VbaVariant *source, const VbaVariant *length, int32_t dollar,
    const VbaLocale *conversion_locale
) {
    VbaVariant count={0},value={0},owner={0},result={0};
    int error=vbvrt_convert(&count,length,V_I4, conversion_locale); if(error) return error;
    if(count.value.i4<0) return 5;
    error=vbvrt_borrow(&value,source); if(error) return error;
    if(value.vt==V_NULL) { result.vt=V_NULL; return builtin_string_result(out,&result,dollar, conversion_locale); }
    const uint16_t *text=NULL;
    error=builtin_string(&value,&owner,&text, conversion_locale);
    if(!error) {
        VbaStringView view={vbvrt_bstr_len(text),text};
        error=builtin_right_result(&result,&view,count.value.i4);
    }
    vbv_variant_clear(&owner);
    if(error) return error;
    return builtin_string_result(out,&result,dollar, conversion_locale);
}
int32_t vbv_trim(
    void *out, const VbaVariant *source, int32_t sides, int32_t dollar,
    const VbaLocale *conversion_locale
) {
    VbaVariant value={0},owner={0},result={0};
    int error=vbvrt_borrow(&value,source); if(error) return error;
    if(value.vt==V_NULL) { result.vt=V_NULL; return builtin_string_result(out,&result,dollar, conversion_locale); }
    const uint16_t *text=NULL;
    error=builtin_string(&value,&owner,&text, conversion_locale);
    if(!error) {
        VbaStringView view={vbvrt_bstr_len(text),text};
        error=builtin_trim_result(&result,&view,sides);
    }
    vbv_variant_clear(&owner);
    if(error) return error;
    return builtin_string_result(out,&result,dollar, conversion_locale);
}
int32_t vbv_case(
    void *out, const VbaVariant *source, int32_t upper, int32_t dollar,
    const VbaLocale *conversion_locale
) {
    VbaVariant value={0},owner={0},result={0};
    int error=vbvrt_borrow(&value,source);if(error)return error;
    if(value.vt==V_NULL){result.vt=V_NULL;return builtin_string_result(out,&result,dollar, conversion_locale);}
    const uint16_t *text=NULL;
    error=builtin_string(&value,&owner,&text, conversion_locale);
    if(!error) {
        VbaStringView view={vbvrt_bstr_len(text),text};
        error=builtin_case_result(&result,&view,upper);
    }
    vbv_variant_clear(&owner);
    if(error)return error;
    return builtin_string_result(out,&result,dollar, conversion_locale);
}
int32_t vbv_space(
    void *out, const VbaVariant *number_value, int32_t dollar, const VbaLocale *conversion_locale
) {
    VbaVariant count={0},result={0};
    int error=vbvrt_convert(&count,number_value,V_I4, conversion_locale); if(error) return error;
    if(count.value.i4<0) return 5;
    result.vt=V_BSTR;
    result.value.pointer=vbvrt_bstr_alloc(NULL,(uint32_t)count.value.i4);
    if(!result.value.pointer) return 14;
    uint16_t *text=result.value.pointer;
    for(int32_t i=0;i<count.value.i4;i++) text[i]=0x20;
    return builtin_string_result(out,&result,dollar, conversion_locale);
}
int32_t vbv_strreverse_view(VbaString *out, const VbaStringView *source) {
    uint32_t n = source->length;
    uint16_t *reversed = vbvrt_bstr_alloc(NULL, n);
    if (!reversed) return 14;
    for (uint32_t i = 0; i < n; i++) {
        reversed[i] = builtin_view_unit(source, n - 1 - i);
    }
    *out = (VbaString){.data = reversed};
    return 0;
}
int32_t vbv_strreverse(
    VbaString *out, const VbaVariant *source, const VbaLocale *conversion_locale
) {
    VbaVariant owner = {0};
    const uint16_t *text = NULL;
    int error = builtin_string(source, &owner, &text, conversion_locale);
    if (!error) {
        VbaStringView view = {vbvrt_bstr_len(text), text};
        error = vbv_strreverse_view(out, &view);
    }
    vbv_variant_clear(&owner);
    return error;
}
int32_t vbv_asc_view(int16_t *out,const VbaStringView *source) {
    if(!source->length)return 5;
    return vbvrt_ansi_encode_unit(out,builtin_view_unit(source,0));
}
int32_t vbv_asc(int16_t *out,const VbaVariant *source, const VbaLocale *conversion_locale) {
    VbaVariant owner={0};const uint16_t *text=NULL;
    int error=builtin_string(source,&owner,&text, conversion_locale);
    if(!error) {
        VbaStringView view={vbvrt_bstr_len(text),text};error=vbv_asc_view(out,&view);
    }
    vbv_variant_clear(&owner);return error;
}
int32_t vbv_chr(
    void *out, const VbaVariant *source, int32_t dollar, const VbaLocale *conversion_locale
) {
    VbaVariant code={0},result={0};
    int error=vbvrt_convert(&code,source,V_I4, conversion_locale);if(error)return error;
    int32_t value=code.value.i4;uint16_t unit=0;
    if(value>=0 && value<=255)unit=vbvrt_ansi_decode_byte((uint8_t)value);
    else {
#ifdef _WIN32
        CPINFO info;
        if(value < -32768 || value > 65535 || !GetCPInfo(CP_ACP,&info) || info.MaxCharSize!=2)return 5;
        uint16_t packed=(uint16_t)value;
        char bytes[2]={(char)(packed>>8),(char)packed};WCHAR decoded[2];
        if(!MultiByteToWideChar(CP_ACP,0,bytes,2,decoded,2))return 5;
        unit=(uint16_t)decoded[0];
#else
        return 5;
#endif
    }
    result.vt=V_BSTR;result.value.pointer=vbvrt_bstr_alloc(&unit,1);
    if(!result.value.pointer)return 14;
    return builtin_string_result(out,&result,dollar, conversion_locale);
}
int32_t vbv_chrb(
    void *out, const VbaVariant *source, int32_t dollar, const VbaLocale *conversion_locale
) {
    VbaVariant code = {0}, result = {0};
    int error = vbvrt_convert(&code, source, V_I4, conversion_locale);
    if (error) return error;
    if (code.value.i4 < 0 || code.value.i4 > 255) return 5;
    uint8_t byte = (uint8_t)code.value.i4;
    result.vt = V_BSTR;
    result.value.pointer = vbvrt_bstr_alloc_bytes(&byte, 1);
    if (!result.value.pointer) return 14;
    return builtin_string_result(out, &result, dollar, conversion_locale);
}
int32_t vbv_string_repeat(
    void *out, const VbaVariant *number_value, const VbaVariant *character, int32_t dollar,
    const VbaLocale *conversion_locale
) {
    VbaVariant n={0},c={0},count={0},code={0},result={0};
    int error=vbvrt_borrow(&n,number_value); if(error) return error;
    error=vbvrt_borrow(&c,character); if(error) return error;
    if(n.vt==V_NULL || c.vt==V_NULL) { result.vt=V_NULL; return builtin_string_result(out,&result,dollar, conversion_locale); }
    error=vbvrt_convert(&count,&n,V_I4, conversion_locale); if(error) return error;
    if(count.value.i4<0) return 5;
    uint16_t unit=0;
    if(c.vt==V_BSTR) {
        if(!vbvrt_bstr_len(c.value.pointer)) return 5;
        unit=((const uint16_t*)c.value.pointer)[0];
    } else {
        error=vbvrt_convert(&code,&c,V_I4, conversion_locale); if(error) return error;
        if(code.value.i4<0) return 5;
        unit=vbvrt_ansi_decode_byte((uint8_t)code.value.i4);
    }
    error=builtin_repeat_result(&result,count.value.i4,unit);
    if(error)return error;
    return builtin_string_result(out,&result,dollar, conversion_locale);
}
int32_t vbv_split(
    VbaArray **out, const VbaVariant *expression, const VbaVariant *delimiter,
    const VbaVariant *limit, const VbaVariant *mode, const VbaLocale *conversion_locale
) {
    VbaVariant max={0},comparison={0},oe={0},od={0}; const uint16_t *text=NULL,*sep=NULL;
    int error=vbvrt_convert(&max,limit,V_I4, conversion_locale); if(error) return error;
    if(max.value.i4 < -1) return 5;
    error = vbvrt_convert(&comparison, mode, V_I4, conversion_locale);
    if (error) return error;
    int32_t compare = comparison.value.i4;
    VbaSearchMode search;
    error = vbvrt_search_mode(&search, compare, conversion_locale);
    if (error) return error;
    error=builtin_string(expression,&oe,&text, conversion_locale);
    if(!error) error=builtin_string(delimiter,&od,&sep, conversion_locale);
    if(!error) {
        VbaStringView text_view={vbvrt_bstr_len(text),text},delimiter_view={vbvrt_bstr_len(sep),sep};
        error = vbv_split_view(
            out, &text_view, &delimiter_view, max.value.i4, compare, conversion_locale
        );
    }
    vbv_variant_clear(&oe);vbv_variant_clear(&od);return error;
}
int32_t vbv_iif(
    VbaVariant *out, const VbaVariant *expression, const VbaVariant *truepart,
    const VbaVariant *falsepart, const VbaLocale *conversion_locale
) {
    int16_t condition=0;
    int error=vbv_condition(&condition,expression, conversion_locale); if(error) return error;
    return vbv_variant_load(out,condition ? truepart : falsepart);
}

int32_t vbv_partition_long(VbaString *out,int32_t number,int32_t start,int32_t stop,int32_t interval) {
    if(start<0 || stop<=start || interval<1)return 5;
    char before[24],after[24],low[24]="",high[24]="",text[64];
    int a=snprintf(before,sizeof(before),"%lld",(long long)start-1);
    int b=snprintf(after,sizeof(after),"%lld",(long long)stop+1);
    int width=a>b?a:b;
    if(number<start)memcpy(high,before,(size_t)a+1);
    else if(number>stop)memcpy(low,after,(size_t)b+1);
    else {
        int64_t lower=(int64_t)start+((int64_t)number-start)/interval*interval;
        int64_t upper=lower+interval-1;if(upper>stop)upper=stop;
        snprintf(low,sizeof(low),"%lld",(long long)lower);snprintf(high,sizeof(high),"%lld",(long long)upper);
    }
    int length=snprintf(text,sizeof(text),"%*s:%*s",width,low,width,high);
    uint16_t *units = vbvrt_bstr_alloc(NULL, (uint32_t)length);
    if (!units) return 14;
    for (int i = 0; i < length; i++) units[i] = (unsigned char)text[i];
    VbaString result = {.data = units};
    *out = result;
    return 0;
}
int32_t vbv_partition(
    VbaVariant *out, const VbaVariant *number, const VbaVariant *start, const VbaVariant *stop,
    const VbaVariant *interval, const VbaLocale *conversion_locale
) {
    const VbaVariant *inputs[]={number,start,stop,interval};VbaVariant owners[4]={{0}},values[4]={{0}};
    int error=0,null=0;int32_t converted[4]={0};
    for(int i=0;i<4 && !error;i++) {
        error=vbvrt_object_operand(&owners[i],&inputs[i], conversion_locale);
        if(!error)error=vbvrt_borrow(&values[i],inputs[i]);
        if(!error && values[i].vt==V_NULL)null=1;
    }
    if(!error && !null)for(int i=0;i<4 && !error;i++)error=vbv_variant_to(&converted[i],&values[i],V_I4, conversion_locale);
    VbaString text={0};VbaVariant result={.vt=V_NULL};
    if(!error && !null)error=vbv_partition_long(&text,converted[0],converted[1],converted[2],converted[3]);
    if(!error && !null)error=vbv_variant_copy_from_string(&result,&text);
    for(int i=3;i>=0;i--)vbv_variant_clear(&owners[i]);vbvrt_string_drop(text);
    if(!error)*out=result;else vbv_variant_clear(&result);return error;
}
int32_t vbv_choose(
    VbaVariant *out, float index, int32_t count, const VbaVariant *const *choices
) {
    if (count < 0 || (count && !choices)) return 5;
    /* Compare in Double so INT32_MAX is exact. Conversion to an integer is
       safe only after excluding NaN, infinity and every out-of-range index. */
    double selected = trunc((double)index);
    if (!(selected >= 1 && selected <= count)) {
        *out = (VbaVariant){.vt = V_NULL};
        return 0;
    }
    return vbv_variant_load(out, choices[(int32_t)selected - 1]);
}
int32_t vbv_switch(
    VbaVariant *out, int32_t count, const VbaVariant *const *expressions,
    const VbaLocale *conversion_locale
) {
    if(count<0 || (count&1) || (count && !expressions))return 5;
    for(int i=0;i<count;i+=2) {
        int16_t truth=0;int error=vbv_condition(&truth,expressions[i], conversion_locale);if(error)return error;
        if(truth)return vbv_variant_load(out,expressions[i+1]);
    }
    *out=(VbaVariant){.vt=V_NULL};return 0;
}

int32_t vbv_ascb(int16_t *out,const VbaVariant *source, const VbaLocale *conversion_locale) {
    VbaVariant owner={0};const uint16_t *text=NULL;
    int error=builtin_string(source,&owner,&text, conversion_locale);
    if(!error) {
        if(!vbvrt_bstr_bytes(text))error=5;
        else *out=((const unsigned char*)text)[0];
    }
    vbv_variant_clear(&owner);return error;
}
int32_t vbv_instrb(
    VbaVariant *out, const VbaVariant *start, const VbaVariant *text, const VbaVariant *needle,
    const VbaVariant *mode, const VbaLocale *conversion_locale
) {
    int32_t from=0;int error=vbv_variant_to(&from,start,V_I4, conversion_locale);if(error)return error;
    if(from<1)return 5;
    error = check_instrb_compare(mode, conversion_locale);
    if (error) return error;
    VbaVariant a={0},b={0},oa={0},ob={0},result={.vt=V_I4};
    error=vbvrt_borrow(&a,text);if(error)return error;
    error=vbvrt_borrow(&b,needle);if(error)return error;
    if(a.vt==V_NULL || b.vt==V_NULL){*out=(VbaVariant){.vt=V_NULL};return 0;}
    const uint16_t *sa=NULL,*sb=NULL;
    error=builtin_string(&a,&oa,&sa, conversion_locale);
    if(!error)error=builtin_string(&b,&ob,&sb, conversion_locale);
    if(!error) {
        uint32_t n=vbvrt_bstr_bytes(sa),m=vbvrt_bstr_bytes(sb),index=(uint32_t)from-1;
        if(n && !m)result.value.i4=from;
        else if(n && m<=n && index<=n-m) {
            const unsigned char *bytes=(const unsigned char*)sa;
            for(uint32_t i=index;i<=n-m;i++)if(!memcmp(bytes+i,sb,m)) {
                if(i>=INT32_MAX){error=6;break;}
                result.value.i4=(int32_t)i+1;break;
            }
        }
        if(!error)*out=result;
    }
    vbv_variant_clear(&oa);vbv_variant_clear(&ob);return error;
}
int32_t vbv_midb(
    VbaString *out, const VbaVariant *source, const VbaVariant *start, const VbaVariant *length,
    const VbaLocale *conversion_locale
) {
    int32_t from=0,size=INT32_MAX;VbaVariant optional={0},owner={0};
    int error=vbv_variant_to(&from,start,V_I4, conversion_locale);if(error)return error;
    error=vbvrt_borrow(&optional,length);if(error)return error;
    if(optional.vt!=V_ERROR || (uint32_t)optional.value.error!=UINT32_C(0x80020004)) {
        error=vbv_variant_to(&size,&optional,V_I4, conversion_locale);if(error)return error;
    }
    if(from<1 || size<0)return 5;
    const uint16_t *text=NULL;
    error=builtin_string(source,&owner,&text, conversion_locale);
    VbaVariant result={.vt=V_BSTR};
    if(!error) {
        uint32_t total=vbvrt_bstr_bytes(text),offset=(uint32_t)from-1;
        uint32_t remaining=offset<total?total-offset:0,n=(uint32_t)size<remaining?(uint32_t)size:remaining;
        result.value.pointer=vbvrt_bstr_alloc_bytes(n?(const unsigned char*)text+offset:NULL,n);
        if(!result.value.pointer)error=14;
    }
    vbv_variant_clear(&owner);
    if(!error)error=vbv_variant_to(out,&result,V_BSTR, conversion_locale);
    vbv_variant_clear(&result);return error;
}

static int strconv_separator(uint16_t c) {return c==0 || (c>=9 && c<=13) || c==32;}

static void strconv_case(uint16_t *units, uint32_t n, int casing) {
    if (casing != 3) {
        vbvrt_case_text(units, n, casing == 1);
        return;
    }
    vbvrt_case_text(units, n, 0);
    for (uint32_t i = 0; i < n; i++) {
        if (!i || strconv_separator(units[i - 1])) vbvrt_case_text(&units[i], 1, 1);
    }
}

#ifdef _WIN32
static int strconv_map(VbaString *text, uint32_t lcid, DWORD mapping) {
    int n = vbvrt_slen(text);
    if (!mapping || !n) return 0;
    int size = LCMapStringW(lcid, mapping, (LPCWSTR)text->data, n, NULL, 0);
    if (!size) return 5;
    uint16_t *mapped = vbvrt_bstr_alloc(NULL, (uint32_t)size);
    if (!mapped) return 14;
    if (!LCMapStringW(lcid, mapping, (LPCWSTR)text->data, n, (LPWSTR)mapped, size)) {
        vbv_bstr_free(mapped);
        return 5;
    }
    vbvrt_string_drop(*text);
    text->data = mapped;
    return 0;
}
#endif

/* Casing passes through the code page, which replaces letters outside it. */
static int strconv_text(
    VbaString *out, const uint16_t *source, int mode, uint32_t lcid
) {
    VbaStringView view = {vbvrt_bstr_len(source), source};
    uint32_t codepage = vbvrt_ansi_codepage(lcid);
    if (mode & 64) return vbvrt_ansi_decode(out, source, codepage);
    VbaString text = {0};
    int error = 0;
    if (mode & 3) {
        void *bytes = NULL;
        error = vbvrt_ansi_encode(&bytes, &view, codepage);
        if (!error) error = vbvrt_ansi_decode(&text, bytes, codepage);
        vbv_bstr_free(bytes);
        if (error) return error;
        strconv_case(text.data, (uint32_t)vbvrt_slen(&text), mode & 3);
    } else {
        text.data = vbvrt_bstr_alloc(view.data, view.length);
        if (!text.data) return 14;
    }
#ifdef _WIN32
    DWORD mapping = 0;
    if (mode & 4) mapping |= LCMAP_FULLWIDTH;
    if (mode & 8) mapping |= LCMAP_HALFWIDTH;
    if (mode & 16) mapping |= LCMAP_KATAKANA;
    if (mode & 32) mapping |= LCMAP_HIRAGANA;
    error = strconv_map(&text, lcid, mapping);
#endif
    if (!error && (mode & 128)) {
        void *bytes = NULL;
        view = (VbaStringView){(uint32_t)vbvrt_slen(&text), text.data};
        error = vbvrt_ansi_encode(&bytes, &view, codepage);
        if (!error) {
            vbvrt_string_drop(text);
            text.data = bytes;
        }
    }
    if (error) {
        vbvrt_string_drop(text);
        return error;
    }
    *out = text;
    return 0;
}

/* StrConv keeps encoded byte strings as BSTRs with a byte length, including
   odd lengths. Assignment to Byte() uses the ordinary BSTR/array bridge. */
int32_t vbv_strconv(
    VbaVariant *out, const VbaVariant *source, const VbaVariant *conversion,
    const VbaVariant *locale, const VbaLocale *conversion_locale
) {
    VbaVariant flags = {0}, language = {0}, value = {0}, owner = {0};
    int error = vbvrt_convert(&flags, conversion, V_I2, conversion_locale);
    if (!error) error = vbvrt_convert(&language, locale, V_I4, conversion_locale);
    if (error) return error;
    int mode = flags.value.i2;
    if (
        mode < 0 || mode > 255 || (mode & 12) == 12 || (mode & 48) == 48 ||
        (mode & 192) == 192 || ((mode & 192) && (mode & 3))
    ) return 5;
    uint32_t lcid = vbvrt_ansi_lcid(language.value.i4, conversion_locale);
    if (!lcid) return 5;
#ifdef _WIN32
    WORD primary = PRIMARYLANGID(LANGIDFROMLCID(lcid));
    int asian = primary == LANG_JAPANESE || primary == LANG_CHINESE || primary == LANG_KOREAN;
    if ((mode & 12) && !asian) return 5;
    if ((mode & 48) && primary != LANG_JAPANESE) return 5;
#else
    /* East Asian transformations require a Windows host. */
    if (mode & 60) return 5;
#endif
    error = vbvrt_borrow(&value, source);
    if (error) return error;
    if (value.vt == V_NULL) {
        *out = (VbaVariant){.vt = V_NULL};
        return 0;
    }
    const uint16_t *text = NULL;
    if (value.vt == (V_ARRAY | V_UI1)) {
        VbaArray *array = value.value.pointer;
        size_t size = array ? vbvrt_array_count(array) : 0;
        if (size > INT32_MAX) return 14;
        owner.vt = V_BSTR;
        owner.value.pointer = vbvrt_bstr_alloc_bytes(array ? array->data : NULL, (uint32_t)size);
        if (!owner.value.pointer) return 14;
        text = owner.value.pointer;
    } else {
        error = builtin_string(&value, &owner, &text, conversion_locale);
        if (error) return error;
    }
    VbaString result = {0};
    error = strconv_text(&result, text, mode, lcid);
    vbv_variant_clear(&owner);
    if (error) return error;
    if (!result.data) result.data = vbvrt_bstr_alloc(NULL, 0);
    if (!result.data) return 14;
    *out = (VbaVariant){.vt = V_BSTR, .value.pointer = result.data};
    return 0;
}
