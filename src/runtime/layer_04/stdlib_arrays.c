#include "internal.h"
#include "../layer_00/text_search.h"
#include <limits.h>
#include <string.h>

int32_t vbv_array_literal(
    VbaVariant *out, int32_t lower, int32_t count, const VbaVariant *const *values
) {
    if ((lower != 0 && lower != 1) || count < 0 || (count && !values)) return 5;
    VbaArrayBound bound = {(uint32_t)count, lower};
    VbaArray *array = NULL;
    int error = vbvrt_array_create(&array, V_VARIANT, 1, &bound);
    if (error) return error;
    VbaVariant *elements = array->data;
    for (int32_t i = 0; i < count; i++) {
        if (!values[i]) {
            error = 13;
            break;
        }
        error = vbv_variant_load(elements + i, values[i]);
        if (error) break;
    }
    if (error) {
        array->locks++;
        for (int32_t i = 0; i < count; i++) vbv_variant_clear(&elements[i]);
        if (count) memset(array->data, 0, (size_t)count * array->element_size);
        if (!--array->locks) {
            (void)vbvrt_array_release_automation_layout_storage(array);
        }
        return error;
    }
    *out = (VbaVariant){.vt = V_ARRAY | V_VARIANT, .value.pointer = array};
    return 0;
}

static int array_text_shape_with_tag(VbaArray *source,uint16_t tag) {
    if(!source)return 9;
    if(source->dimensions!=1 || (tag!=V_BSTR && tag!=V_VARIANT))return 13;
    if(source->bounds[0].count && !source->data)return 13;
    if(source->bounds[0].count>INT32_MAX)return 7;
    return 0;
}
static int array_text_operand(VbaArray **out,uint16_t *out_tag,const VbaVariant *source) {
    VbaVariant v={0};int error=vbvrt_borrow(&v,source);if(error)return error;
    if(v.vt==V_NULL)return 94;
    if(v.vt!=(V_ARRAY|V_BSTR) && v.vt!=(V_ARRAY|V_VARIANT))return 13;
    VbaArray *a=v.value.pointer;uint16_t tag=v.vt&~V_ARRAY;
    error=array_text_shape_with_tag(a,tag);if(error)return error;
    *out=a;*out_tag=tag;return 0;
}
/* Normalize once so default-property callbacks and element conversions cannot
   be repeated by sizing/search passes. Always unlock and clear partial owners. */
static int array_text_snapshot_with_tag(
    VbaArray **out, VbaArray *source, uint16_t tag, const VbaLocale *conversion_locale
) {
    int error=array_text_shape_with_tag(source,tag);if(error)return error;
    error=vbvrt_array_lock(source);if(error)return error;
    uint32_t count=source->bounds[0].count;VbaArray *result=NULL;
    VbaArrayBound bounds={count,0};error=vbvrt_array_create(&result,V_BSTR,1,&bounds);
    for(uint32_t i=0;!error && i<count;i++) {
        VbaVariant string={.vt=V_BSTR},owner={0},borrowed={0},converted={0};
        const VbaVariant *value=NULL;
        if(tag==V_BSTR){string.value.pointer=((void**)source->data)[i];value=&string;}
        else value=(VbaVariant*)source->data+i;
        error=vbvrt_object_operand(&owner,&value, conversion_locale);
        if(!error)error=vbvrt_borrow(&borrowed,value);
        if(!error && (borrowed.vt&V_ARRAY))error=13;
        if(!error)error=vbvrt_convert(&converted,&borrowed,V_BSTR, conversion_locale);
        if(!error){((void**)result->data)[i]=converted.value.pointer;memset(&converted,0,sizeof(converted));}
        vbv_variant_clear(&converted);vbv_variant_clear(&owner);
    }
    vbvrt_array_unlock(source);
    if (error) {
        if (result) {
#ifndef _WIN32
            void **p = result->data;
            for (uint32_t i = 0; i < count; i++) vbv_bstr_free(p[i]);
#endif
            (void)vbvrt_array_release_automation_layout_storage(result);
        }
        return error;
    }
    *out=result;return 0;
}
int32_t vbv_join_array_with_tag(
    VbaString *out, VbaArray *source, uint16_t tag, const VbaString *delimiter,
    const VbaLocale *conversion_locale
) {
    VbaArray *strings=NULL;int error=array_text_snapshot_with_tag(&strings,source,tag, conversion_locale);if(error)return error;
    uint32_t count=strings->bounds[0].count;uint16_t **items=strings->data;
    int32_t separator=vbvrt_slen(delimiter);
    uint64_t length=count ? (uint64_t)(count-1)*(uint32_t)separator : 0;
    for(uint32_t i=0;i<count && length<=INT32_MAX;i++)length+=vbvrt_bstr_len(items[i]);
    if (length > INT32_MAX) {
#ifndef _WIN32
        for (uint32_t i = 0; i < count; i++) vbv_bstr_free(items[i]);
#endif
        (void)vbvrt_array_release_automation_layout_storage(strings);
        return 14;
    }
    VbaVariant result={.vt=V_BSTR};result.value.pointer=vbvrt_bstr_alloc(NULL,(uint32_t)length);
    if(!result.value.pointer)error=14;
    else {
        uint16_t *text=result.value.pointer;uint32_t at=0;
        for(uint32_t i=0;i<count;i++) {
            if(i)for(int32_t j=0;j<separator;j++)text[at++]=vbvrt_unit(delimiter,j);
            uint32_t n=vbvrt_bstr_len(items[i]);if(n)memcpy(text+at,items[i],(size_t)n*2);at+=n;
        }
        error=vbv_variant_to(out,&result,V_BSTR, conversion_locale);
    }
    vbv_variant_clear(&result);
#ifndef _WIN32
    for (uint32_t i = 0; i < count; i++) vbv_bstr_free(items[i]);
#endif
    (void)vbvrt_array_release_automation_layout_storage(strings);
    return error;
}
int32_t vbv_join(
    VbaString *out, const VbaVariant *source, const VbaString *delimiter,
    const VbaLocale *conversion_locale
) {
    VbaArray *array=NULL;uint16_t tag=0;int error=array_text_operand(&array,&tag,source);return error?error:vbv_join_array_with_tag(out,array,tag,delimiter, conversion_locale);
}
int32_t vbv_filter_prepare_array(
    VbaArray **out, VbaArray *source, uint16_t tag, int32_t compare,
    const VbaLocale *conversion_locale
) {
    int error=array_text_shape_with_tag(source,tag);if(error)return error;
    VbaSearchMode mode;
    error = vbvrt_search_mode(&mode, compare, conversion_locale);
    if (error) return error;
    return array_text_snapshot_with_tag(out,source,tag, conversion_locale);
}
static int array_text_contains_view(
    const uint16_t *text, const VbaStringView *match, VbaSearchMode mode
) {
    VbaStringView view = {vbvrt_bstr_len(text), text};
    return vbvrt_search_find(&view, match, 0, mode, NULL) >= 0;
}
int32_t vbv_filter_view(
    VbaArray **out, VbaArray *strings, const VbaStringView *match, int16_t include,
    int32_t compare, const VbaLocale *conversion_locale
) {
    int error=array_text_shape_with_tag(strings,V_BSTR);if(error)return error;
    VbaSearchMode mode;
    error = vbvrt_search_mode(&mode, compare, conversion_locale);
    if (error) return error;
    if (compare == VBA_LCID_USER_DEFAULT) mode = VBA_SEARCH_CASE;
    uint32_t n=strings->bounds[0].count,count=0;uint16_t **items=strings->data;
    for(uint32_t i=0;i<n;i++)if(array_text_contains_view(items[i],match,mode)==(include!=0))count++;
    VbaArrayBound bound={count,0};VbaArray *result=NULL;error=vbvrt_array_create(&result,V_BSTR,1,&bound);
    uint32_t at=0;
    for(uint32_t i=0;!error && i<n;i++) {
        if(array_text_contains_view(items[i],match,mode)!=(include!=0))continue;
        uint16_t *copy=vbvrt_bstr_alloc(items[i],vbvrt_bstr_len(items[i]));
        if(!copy)error=14;else ((void**)result->data)[at++]=copy;
    }
    if (error) {
        if (result) {
#ifndef _WIN32
            void **p = result->data;
            for (uint32_t i = 0; i < count; i++) vbv_bstr_free(p[i]);
#endif
            (void)vbvrt_array_release_automation_layout_storage(result);
        }
        return error;
    }
    *out=result;return 0;
}
int32_t vbv_filter_array_with_tag(
    VbaArray **out, VbaArray *source, uint16_t tag, const VbaString *match, int16_t include,
    int32_t compare, const VbaLocale *conversion_locale
) {
    VbaArray *strings=NULL;int error=vbv_filter_prepare_array(&strings,source,tag,compare, conversion_locale);if(error)return error;
    VbaStringView match_view=vbvrt_string_view(match);
    error=vbv_filter_view(out,strings,&match_view,include,compare,conversion_locale);
#ifndef _WIN32
    void **p = strings->data;
    uint32_t count = strings->bounds[0].count;
    for (uint32_t i = 0; i < count; i++) vbv_bstr_free(p[i]);
#endif
    (void)vbvrt_array_release_automation_layout_storage(strings);
    return error;
}
int32_t vbv_filter(
    VbaArray **out, const VbaVariant *source, const VbaString *match, int16_t include,
    int32_t compare, const VbaLocale *conversion_locale
) {
    VbaArray *array=NULL;uint16_t tag=0;int error=array_text_operand(&array,&tag,source);return error?error:vbv_filter_array_with_tag(out,array,tag,match,include,compare, conversion_locale);
}
