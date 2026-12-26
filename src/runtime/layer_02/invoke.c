#include "external.h"
#include "internal.h"
#include "testing.h"
#include "declare.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif

/* Shared native invocation contract. Arguments are evaluated by generated code
   before binding; typed BYREF views retain their storage. Object views name no
   class. */
static _Thread_local void *active_invocation_error;
void *vbv_invocation_error_push(void *error){void *previous=active_invocation_error;active_invocation_error=error;return previous;}
void vbv_invocation_error_pop(void *previous){active_invocation_error=previous;}
void vbvrt_invocation_error_status(int32_t status){if(active_invocation_error)memcpy(active_invocation_error,&status,sizeof(status));}
static int invoke_name(const char *a,const char *b) {
    if(!a || !b)return a==b;
    for(;*a && *b;a++,b++) {
        unsigned char x=(unsigned char)*a,y=(unsigned char)*b;
        if(x>='A'&&x<='Z')x+=32;if(y>='A'&&y<='Z')y+=32;
        if(x!=y)return 0;
    }
    return *a==*b;
}
void vbv_invocation_capture_clear(VbaInvocationCapture *capture) {
    VbaInvocationCapture old = *capture;
    memset(capture, 0, sizeof(*capture));
    if (old.kind == VBA_CAPTURE_ARRAY) {
        vbvrt_array_unlock(old.array);
    } else if (old.kind == VBA_CAPTURE_VALUE) {
        vbv_variant_clear(&old.value);
    }
}
int32_t vbv_invocation_capture(
    VbaInvocationCapture *out, const VbaVariant *source
) {
    VbaVariant value = {0};
    int error = vbvrt_borrow(&value, source);
    if (error) return error;

    VbaInvocationCapture next = {0};
    if (value.vt & V_ARRAY) {
        error = vbvrt_array_lock(value.value.pointer);
        if (error) return error;
        next.kind = VBA_CAPTURE_ARRAY;
        next.element_tag = value.vt & ~V_ARRAY;
        next.array = value.value.pointer;
    } else {
        error = vbv_variant_load(&next.value, source);
        if (error) return error;
        next.kind = VBA_CAPTURE_VALUE;
    }
    *out = next;
    return 0;
}
static int32_t array_index(
    int32_t *out, const VbaVariant *index, const VbaLocale *conversion_locale
) {
    if (index->vt == V_I4) {
        *out = index->value.i4;
        return 0;
    }
    if (index->vt == V_I2) {
        *out = index->value.i2;
        return 0;
    }
    return vbv_variant_to(out, index, V_I4, conversion_locale);
}
int32_t vbv_capture_index(
    void *out, const VbaInvocationCapture *capture, int32_t rank,
    const VbaVariant *indices,
    const VbaLocale *conversion_locale
) {
    VbaElement *element = out;
    if (capture->kind == VBA_CAPTURE_ARRAY) {
        VbaArray *array = capture->array;
        if (!array || rank != array->dimensions) return 9;
        uint16_t tag = (uint16_t)capture->element_tag;
        if (!vbvrt_array_element_size(tag)) return 13;

        /* Bounds are stored in reverse source order. The first source
           subscript varies fastest in column-major element storage. */
        size_t offset = 0, stride = 1;
        for (int32_t i = 0; i < rank; i++) {
            int32_t subscript = 0;
            int error = array_index(&subscript, &indices[i], conversion_locale);
            if (error) return error;
            VbaArrayBound bound = array->bounds[rank - i - 1];
            int64_t index = (int64_t)subscript - bound.lower;
            if (index < 0 || (uint64_t)index >= bound.count) return 9;
            offset += (size_t)index * stride;
            stride *= bound.count;
        }
        int error = vbvrt_array_lock(array);
        if (error) return error;

        VbaElement value = {
            .array = array,
            .data = (unsigned char *)array->data + offset * array->element_size
        };
        value.reference.vt = V_BYREF | tag;
        value.reference.value.pointer = value.data;
        *element = value;
        return 0;
    }
    if (capture->kind != VBA_CAPTURE_VALUE) return 424;
    if (rank < 0 || rank > 60) return 9;
    VbaVariant receiver = {0};
    int status = vbvrt_borrow(&receiver, &capture->value);
    if (status) return status;
    if (receiver.vt != V_DISPATCH) return 13;
    VbaInvokeArg args[60];
    memset(args, 0, sizeof(args));
    for (int32_t i = 0; i < rank; i++) {
        args[i].value = indices[i];
    }
    int32_t error[4] = {0};
    return vbvrt_object_invoke(
        error, &element->reference, &capture->value, "", I_GET | I_METHOD,
        rank, args, conversion_locale
    );
}

void vbv_invoke_argument(VbaInvokeArg *out,const char *name,const VbaVariant *value,int32_t byref) {
    out->name=name;
    if(byref && !(value->vt&V_BYREF)) out->value=(VbaVariant){.vt=V_BYREF|V_VARIANT,.value.pointer=(void*)value};
    else out->value=*value;
}
int32_t vbvrt_native_box(VbaVariant *out,const void *native,int32_t tag) {
    if(tag==V_VARIANT)return vbv_variant_load(out,native);
    if(tag==V_DISPATCH)return vbv_variant_box_object(out,*(VbaObject*const*)native);
    if(tag==V_BSTR)return vbv_variant_copy_from_string(out,native);
    if(tag&V_ARRAY) {
        VbaArray *array=*(VbaArray*const*)native;
        int32_t element_tag=tag&~V_ARRAY;
        const uint8_t *iid=element_tag==V_DISPATCH && array && (array->features&A_HAVEIID)?(const uint8_t*)array-16:NULL;
        return array_box_automation(out,array,(uint16_t)element_tag,iid);
    }
    if(tag==V_R4)return vbvrt_variant_box_float(out,tag,*(const float*)native);
    if(tag==V_R8 || tag==V_DATE)return vbvrt_variant_box_float(out,tag,*(const double*)native);
    if(tag==V_CY || tag==V_I8)return vbvrt_variant_box_number(out,tag,*(const int64_t*)native);
    if(tag==V_I2 || tag==V_BOOL)return vbvrt_variant_box_number(out,tag,*(const int16_t*)native);
    if(tag==V_UI1)return vbvrt_variant_box_number(out,tag,*(const uint8_t*)native);
    if(tag==V_I4)return vbvrt_variant_box_number(out,tag,*(const int32_t*)native);
    return 13;
}

void vbvrt_native_clear(void *native,int32_t tag) {
    if(tag==V_VARIANT)vbv_variant_clear(native);
    else if(tag==V_DISPATCH)vbv_object_clear(native);
    else if(tag==V_BSTR){VbaString old=*(VbaString*)native;memset(native,0,sizeof(old));vbvrt_string_drop(old);}
    else if(tag&V_ARRAY)array_clear_automation(native,(uint16_t)(tag&~V_ARRAY));
}
static int32_t object_invoke(
    VbaVariant *out, const VbaVariant *receiver, const char *name, int32_t flags,
    int32_t count, const VbaInvokeArg *args, const VbaLocale *conversion_locale
) {
    VbaVariant value = {0};
    int status = vbvrt_borrow(&value, receiver);
    if (status) return status;
    if (value.vt != V_DISPATCH) return 424;
    VbaObject *object = value.value.pointer;
    if (!object) return 91;
    return com_call_dynamic(out, object, name, flags, count, args, 1, conversion_locale);
}
int32_t vbvrt_object_invoke(
    void *error, VbaVariant *out, const VbaVariant *receiver, const char *name,
    int32_t flags, int32_t count, const VbaInvokeArg *args,
    const VbaLocale *conversion_locale
) {
    void *previous = vbv_invocation_error_push(error);
    int32_t status = object_invoke(out, receiver, name, flags, count, args, conversion_locale);
    vbv_invocation_error_pop(previous);
    return status;
}
/* Automation member names end at the first NUL. An empty prefix selects the
   default member. Validate the UTF-16 prefix before encoding it for dispatch. */
static int call_by_name_text(char **out, const VbaString *name) {
    int32_t units = vbvrt_slen(name);
    if (units < 0) return 438;
    int32_t length = 0;
    while (length < units && vbvrt_unit(name, length)) length++;
    if (!length) {
        *out = NULL;
        return 0;
    }
    if ((size_t)length > (SIZE_MAX - 1) / 3) return 7;
    char *text = malloc((size_t)length * 3 + 1);
    if (!text) return 7;
    size_t used = 0;
    for (int32_t i = 0; i < length; i++) {
        uint32_t code = vbvrt_unit(name, i);
        if (code >= 0xd800 && code <= 0xdbff) {
            uint32_t low = i + 1 < length ? vbvrt_unit(name, i + 1) : 0;
            if (low < 0xdc00 || low > 0xdfff) {
                free(text);
                return 438;
            }
            code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
            i++;
        } else if (code >= 0xdc00 && code <= 0xdfff) {
            free(text);
            return 438;
        }
        if (code < 0x80) {
            text[used++] = (char)code;
        } else if (code < 0x800) {
            text[used++] = (char)(0xc0 | (code >> 6));
            text[used++] = (char)(0x80 | (code & 63));
        } else if (code < 0x10000) {
            text[used++] = (char)(0xe0 | (code >> 12));
            text[used++] = (char)(0x80 | ((code >> 6) & 63));
            text[used++] = (char)(0x80 | (code & 63));
        } else {
            text[used++] = (char)(0xf0 | (code >> 18));
            text[used++] = (char)(0x80 | ((code >> 12) & 63));
            text[used++] = (char)(0x80 | ((code >> 6) & 63));
            text[used++] = (char)(0x80 | (code & 63));
        }
    }
    text[used] = 0;
    *out = text;
    return 0;
}
/* CallByName reports the standard text and the source of its caller instead of
   those of the member: llvm/audits/callbyname-errors/2026-12-24-vb6-wine. With
   an empty record, the call site captures the status as its own. */
static int32_t forget_member_error(void *error, int32_t status) {
    static const int32_t none;
    if (error) memcpy(error, &none, sizeof(none));
    vbv_err_clear();
    return status < 0 ? 440 : status;
}

static int call_by_name(
    void *error, VbaVariant *out, VbaObject *receiver, const VbaString *name,
    int32_t call_type, int32_t count, const VbaInvokeArg *args,
    const VbaLocale *conversion_locale
) {
    if(count<0 || (count && !args) || (size_t)count>SIZE_MAX/sizeof(*args))return 5;
    if(!receiver)return 91;
    int setter=call_type==I_LET || call_type==I_SET;
    if(setter && !count)return 450;
    char *text=NULL;int status=call_by_name_text(&text,name);if(status)return status;
    VbaInvokeArg *prepared=NULL;
    VbaVariant rhs={0},result={0};
    if(setter) {
        prepared=malloc((size_t)count*sizeof(*prepared));
        if(!prepared){free(text);return 7;}
        memcpy(prepared,args,(size_t)count*sizeof(*prepared));
        prepared[count-1].name="\1value";
        if(call_type==I_LET) {
            /* The member receives a copy, but an object as it is. */
            status=vbv_variant_load(&rhs,&args[count-1].value);
            if(!status)prepared[count-1].value=rhs;
        }
    }
    if (!status) {
        status = com_call_dynamic(
            &result, receiver, text ? text : "", call_type | ((call_type & I_METHOD) ? I_ALLOW_SUB : 0),
            count, prepared ? prepared : args, 0, conversion_locale
        );
        if (status) status = forget_member_error(error, status);
    }
    free(prepared);free(text);vbv_variant_clear(&rhs);
    if(!status){*out=result;memset(&result,0,sizeof(result));}
    vbv_variant_clear(&result);return status;
}
int32_t vbv_call_by_name(
    void *error, VbaVariant *out, VbaObject *receiver, const VbaString *name,
    int32_t call_type, int32_t count, const VbaInvokeArg *args,
    const VbaLocale *conversion_locale
) {
    if(call_type!=I_METHOD && call_type!=I_GET && call_type!=I_LET && call_type!=I_SET)return 5;
    return call_by_name(error,out,receiver,name,call_type,count,args, conversion_locale);
}
int32_t vbv_rtc_call_by_name(
    void *error, VbaVariant *out, VbaObject *receiver, intptr_t name,
    int32_t call_type, VbaArray **arguments, int32_t lcid,
    const VbaLocale *conversion_locale
) {
    if(call_type!=I_METHOD && call_type!=I_GET && call_type!=(I_METHOD|I_GET) && call_type!=I_LET && call_type!=I_SET)return 5;
    /* Accept the selectors used by the supported source libraries. Mapping an
       LCID to locale data is deferred; conversions use the supplied pointer. */
    if(lcid!=0 && lcid!=0x409)return 5;
    if(!receiver)return 91;
    if(!name)return 438;
    VbaArray *array=arguments?*arguments:NULL;
    if(array && (array->dimensions!=1 || array->element_size!=sizeof(VbaVariant) || !(array->features&A_VARIANT)))return 13;
    uint32_t count=array?array->bounds[0].count:0;
    if(count>INT32_MAX || (size_t)count>SIZE_MAX/sizeof(VbaInvokeArg))return 7;
    VbaInvokeArg *args=count?malloc((size_t)count*sizeof(*args)):NULL;
    if(count && !args)return 7;
    int status=array?vbvrt_array_lock(array):0;
    if(status){free(args);return status;}
    for(uint32_t i=0;i<count;i++)vbv_invoke_argument(args+i,"",(VbaVariant*)array->data+i,1);
    VbaString method={.data=(uint16_t*)(intptr_t)name};
    if (vbvrt_slen(&method)) {
        status = call_by_name(error, out, receiver, &method, call_type, (int32_t)count, args, conversion_locale);
    } else {
        status = 438;
    }
    if(array)vbvrt_array_unlock(array);
    free(args);return status;
}
/* The code of a default member can read other default members. No parameter
   passes through that code, so the nesting has a counter for each thread. The
   limit turns endless recursion into an error before a stack of 1 MB ends: a
   level takes 4 to 5 KB on Windows x64. VB6 reaches 200 levels, but not 500. */
enum { DEFAULT_NESTING_LIMIT = 200 };
static _Thread_local int default_nesting;

int32_t object_default(
    VbaVariant *out, void *object, const VbaLocale *conversion_locale
) {
    if (default_nesting >= DEFAULT_NESTING_LIMIT) return 28;
    int32_t error[4] = {0};
    VbaVariant receiver = { .vt = V_DISPATCH, .value.pointer = object };
    VbaVariant result = {0};
    default_nesting++;
    int status = vbvrt_object_invoke(
        active_invocation_error ? active_invocation_error : error,
        &result, &receiver, "", I_GET | I_METHOD, 0, NULL, conversion_locale
    );
    default_nesting--;
    if (!status) {
        *out = result;
    } else {
        /* A native getter can produce an owner before reporting failure.
           Discard it without letting cleanup callbacks replace that failure. */
        VbaErrState failure = vbvrt_err_save();
        int32_t dll_error = vbvrt_declare_last_error();
        int32_t cleanup_error[4] = {0};
        void *previous = vbv_invocation_error_push(cleanup_error);
        vbv_variant_clear(&result);
        vbv_invocation_error_pop(previous);
        vbvrt_err_restore(failure);
        vbvrt_declare_error_restore(dll_error);
    }
    return status;
}
int32_t vbv_object_value_at(
    VbaVariant *out, const VbaVariant *source, int32_t levels, void *error,
    const VbaLocale *conversion_locale
) {
    void *previous = active_invocation_error;
    active_invocation_error = error;
    int32_t status = vbvrt_object_value_levels(out, source, levels, conversion_locale);
    active_invocation_error = previous;
    return status;
}
/* The value of a(i) = x: an array element takes the default value of an object,
   while the default member of an object receives x itself. */
int32_t vbv_element_value_at(
    VbaVariant *out, const VbaVariant *source, const VbaInvocationCapture *receiver,
    void *error, const VbaLocale *conversion_locale
) {
    if (receiver->kind != VBA_CAPTURE_ARRAY) return vbv_variant_load(out, source);
    return vbv_object_value_at(out, source, 1, error, conversion_locale);
}
int32_t vbvrt_variant_query_content(
    int16_t *out, const VbaVariant *source, int32_t operation,
    const VbaLocale *conversion_locale
) {
    VbaVariant value = {0};
    if (vbvrt_borrow(&value, source) || value.vt != V_DISPATCH || !value.value.pointer) {
        *out = (int16_t)vbv_variant_query(source, operation);
        return 0;
    }
    VbaVariant content = {0};
    int32_t found = 0;
    int32_t status = com_default_value(&content, value.value.pointer, &found, conversion_locale);
    if (status) return status;
    /* The value of a default member that returns an object is that object. */
    *out = (int16_t)vbv_variant_query(found ? &content : &value, operation);
    vbv_variant_clear(&content);
    return 0;
}
int32_t vbv_variant_query_at(
    int16_t *out, const VbaVariant *source, int32_t operation, void *error,
    const VbaLocale *conversion_locale
) {
    void *previous = vbv_invocation_error_push(error);
    int32_t status = vbvrt_variant_query_content(out, source, operation, conversion_locale);
    vbv_invocation_error_pop(previous);
    return status;
}
int32_t vbv_variant_to_at(
    void *out, const VbaVariant *source, int32_t tag, void *error,
    const VbaLocale *locale
) {
    void *previous = active_invocation_error;
    active_invocation_error = error;
    int32_t status = vbv_variant_to(out, source, tag, locale);
    active_invocation_error = previous;
    return status;
}
int32_t vbv_variant_to_at_compatible(
    void *out, const VbaVariant *source, int32_t tag, void *error,
    const VbaLocale *locale
) {
    void *previous = active_invocation_error;
    active_invocation_error = error;
    int32_t status = vbv_variant_to_compatible(out, source, tag, locale);
    active_invocation_error = previous;
    return status;
}
/* Follows at most levels default members, or with 0 all of them. The counter
   is that of one chain: a default member whose code reads other default members
   starts chains of its own. */
int32_t vbvrt_object_value_levels(
    VbaVariant *out, const VbaVariant *source, int32_t levels,
    const VbaLocale *conversion_locale
) {
    VbaVariant value = {0};
    int32_t status = vbvrt_borrow(&value, source);
    if (status) return status;
    if (value.vt != V_DISPATCH) return vbv_variant_load(out, source);

    VbaVariant owner = {0};
    for (int32_t level = 0; value.vt == V_DISPATCH && (!levels || level < levels); level++) {
        VbaVariant next = {0};
        status = level < 64 ? object_default(&next, value.value.pointer, conversion_locale) : 28;
        vbv_variant_clear(&owner);
        if (status) return status;
        owner = next;
        status = vbvrt_borrow(&value, &owner);
        if (status) break;
    }
    if (!status) status = vbv_variant_load(out, &owner);
    vbv_variant_clear(&owner);
    return status;
}
int32_t vbvrt_object_value(
    VbaVariant *out, const VbaVariant *source, const VbaLocale *conversion_locale
) {
    return vbvrt_object_value_levels(out, source, 0, conversion_locale);
}
int32_t vbvrt_builtin_invoke(
    void *error, VbaVariant *out, VbaObject *object, const char *name, int32_t flags,
    int32_t count, const VbaInvokeArg *args, const VbaLocale *conversion_locale
) {
    (void)out;
    int method=0;
    if(object->kind==O_ASSERT || object->kind==O_PERMISSIVE_ASSERT) {
        const char *names[]={"AreEqual","AreNotEqual","AreSame","AreNotSame","IsTrue","IsFalse","IsNothing","IsNotNothing","SequenceEquals","NotSequenceEquals","Fail","Inconclusive","Succeed"};
        if(!(flags&I_METHOD))return 438;
        if(!(flags&(I_DISCARD|I_ALLOW_SUB)))return 450;
        for(int i=0;i<13;i++)if(invoke_name(name,names[i]))method=i+1;
        if(!method)return 438;
    } else return 438;
    VbaObjectArg *native=count?malloc((size_t)count*sizeof(*native)):NULL;
    VbaVariant *values=count?malloc((size_t)count*sizeof(*values)):NULL;
    if(count && (!native||!values)){free(native);free(values);return 7;}
    int status=0;
    for(int i=0;i<count;i++) {
        status=vbvrt_borrow(values+i,&args[i].value);if(status)break;
        native[i]=(VbaObjectArg){args[i].name?args[i].name:"",values[i].vt==V_DISPATCH,values[i].vt==V_DISPATCH?(const void*)&values[i].value.pointer:(const void*)&args[i].value};
    }
    if(!status) {
        int32_t *origin=error;
        status=vbv_test_assert(object,method,count,native,origin?origin[1]:0,origin?origin[2]:0,origin?origin[3]:0, conversion_locale);
    }
    free(values);free(native);return status;
}
