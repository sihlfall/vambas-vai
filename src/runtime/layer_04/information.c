#include "information.h"
#include "internal.h"
#include "../layer_02/variant_opaque_new.h"
#ifdef _WIN32
#include "../layer_03/com_dispatch.h"
#endif
#include <math.h>
#include <limits.h>
#include <string.h>

#define TYPE_TEXT(s) VBA_STATIC_STRING(s)
static VbaString type_name(uint16_t tag) {
    switch(tag) {
    case V_EMPTY:return TYPE_TEXT("Empty");case V_NULL:return TYPE_TEXT("Null");
    case V_UI1:return TYPE_TEXT("Byte");case V_I2:return TYPE_TEXT("Integer");case V_I4:return TYPE_TEXT("Long");case V_I8:return TYPE_TEXT("LongLong");
    case V_R4:return TYPE_TEXT("Single");case V_R8:return TYPE_TEXT("Double");case V_CY:return TYPE_TEXT("Currency");
    case V_DATE:return TYPE_TEXT("Date");case V_BSTR:return TYPE_TEXT("String");case V_ERROR:return TYPE_TEXT("Error");
    case V_BOOL:return TYPE_TEXT("Boolean");case V_DECIMAL:return TYPE_TEXT("Decimal");case V_VARIANT:return TYPE_TEXT("Variant");
    default:return TYPE_TEXT("Unknown");
    }
}
static VbaString builtin_name(int kind) {
    switch(kind) {
    case O_ASSERT:return TYPE_TEXT("AssertClass");
    case O_PERMISSIVE_ASSERT:return TYPE_TEXT("PermissiveAssertClass");case O_FAKES:return TYPE_TEXT("FakesProvider");
    default:return TYPE_TEXT("Object");
    }
}
/* The value a Variant holds, through one forwarding reference. */
static const VbaVariant *held_value(const VbaVariant *source) {
    return source->vt == (V_BYREF | V_VARIANT) && source->value.pointer ?
        source->value.pointer
    :
        source;
}

static int32_t typename_with_types(
    VbaString *out, const VbaVariant *source, const VbaObjectType *const *types, uint64_t count, int vb6
) {
    const VbaVariant *held = held_value(source);
    if (vbvrt_opaque_tag(held->vt)) {
        VbaStringView opaque;
        int32_t error = vbvrt_opaque_type_name(&opaque, held);
        if (error) return error;
        return vbvrt_string_from_view(out, &opaque);
    }
    VbaVariant value={0};int error=vbvrt_borrow(&value,source);if(error)return error;
    int array=(value.vt&V_ARRAY)!=0;uint16_t tag=value.vt&~V_ARRAY;
    VbaString name=type_name(tag);VbaStringView view=vbvrt_string_view(&name);const VbaObjectType *type=NULL;
    if (tag == V_RECORD) return vbvrt_record_name(out, &value);
    if(tag==V_DISPATCH) {
        if(array){
            VbaArray *descriptor=value.value.pointer;
            const VbaObjectArrayType generic={0};
            const uint8_t *iid=descriptor && !(descriptor->features&A_RECORD) && (descriptor->features&A_HAVEIID) &&
                ((descriptor->features&A_DISPATCH) || !(descriptor->features&A_UNKNOWN))?
                (const uint8_t*)descriptor-16:vbvrt_object_array_type_iid(&generic);
            name=builtin_name(0);
            if(iid){
                for(int kind=O_ASSERT;kind<=O_FAKES;kind++){
                    VbaObjectArrayType builtin={.builtin=kind};
                    if(!memcmp(iid,vbvrt_object_array_type_iid(&builtin),16)){name=builtin_name(kind);break;}
                }
                for(uint64_t i=0;i<count;i++)if(types[i] && types[i]->iid && !memcmp(iid,types[i]->iid,16)){type=types[i];break;}
            }
        }
        else {
            VbaObject *object = vbvrt_object_owner(value.value.pointer);
            if (!object) {
                name = TYPE_TEXT("Nothing");
            } else if (!vbvrt_object_native(object)) {
#ifdef _WIN32
                if (vb6) return vbvrt_com_type_name(out, object);
#endif
                name = TYPE_TEXT("Object");
            } else {
                type = vbvrt_object_projected_type(object);
                if (!type) type = object->type;
                if (vb6 && type && type->native && type->native->vb6_type_name.data) {
                    return vbvrt_string_from_view(out, &type->native->vb6_type_name);
                }
                name = type ? builtin_name(object->kind) : TYPE_TEXT("Unknown");
            }
        }
    }
    if(tag==V_DISPATCH)view=vbvrt_string_view(&name);
    if(type && type->name){if(type->name_length>INT32_MAX-2)return 14;view=(VbaStringView){(uint32_t)type->name_length,type->name};}
    if(!array)return vbvrt_string_from_view(out,&view);
    int length=(int)view.length;
    uint16_t *text=vbvrt_bstr_alloc(NULL,length+2);if(!text)return 14;
    if(length)memcpy(text,view.data,(size_t)length*2);text[length]='(';text[length+1]=')';
    *out=(VbaString){.data=text};return 0;
}
int32_t vbv_typename_with_types(
    VbaString *out, const VbaVariant *source, const VbaObjectType *const *types, uint64_t count
) {
    return typename_with_types(out, source, types, count, 0);
}

int32_t vbv_typename_vb6(
    VbaString *out, const VbaVariant *source, const VbaObjectType *const *types, uint64_t count
) {
    return typename_with_types(out, source, types, count, 1);
}
#undef TYPE_TEXT

static int information_predicate(
    int16_t *out, const VbaVariant *source, int date, const VbaLocale *conversion_locale
) {
    /* VBA answers False for opaque contents, VT_UNKNOWN included. */
    if (vbvrt_opaque_tag(held_value(source)->vt)) {
        *out = 0;
        return 0;
    }
    VbaVariant owner={0},v={0},converted={0};
    int error=vbvrt_object_operand(&owner,&source, conversion_locale);
    if(!error) error=vbvrt_borrow(&v,source);
    int yes=0;
    if(!error) {
        if (v.vt == V_BSTR && date) {
            /* Only date text counts: CDate's numeric fallback does not, so
               IsDate("1E2") is False (2026-12-18 capture). */
            const uint16_t *text = v.value.pointer;
            double serial = 0;
            int clock_failed;
            int parse = vbvrt_date_parse_with_clock_error(
                &serial, &clock_failed, text, vbvrt_bstr_len(text), conversion_locale
            );
            if (clock_failed) error = parse;
            yes = !parse && vbvrt_date_valid(serial);
        } else if(v.vt==V_BSTR) {
            int conversion=vbvrt_convert(&converted,&v,V_R8, conversion_locale);
            if(conversion==7 || conversion==14) error=conversion;
            else yes=!conversion && isfinite(converted.value.r8);
        } else if(date) yes=v.vt==V_DATE && vbvrt_date_valid(v.value.r8);
        else switch(v.vt) {
        case V_UI1:case V_I2:case V_I4:case V_I8:case V_BOOL:case V_CY:case V_DECIMAL:yes=1;break;
        case V_R4:yes=isfinite(v.value.r4);break;
        case V_R8:yes=isfinite(v.value.r8);break;
        default:break;
        }
    }
    vbv_variant_clear(&converted);vbv_variant_clear(&owner);
    if(!error) *out=yes ? -1 : 0;
    return error;
}
int32_t vbv_isnumeric(int16_t *out,const VbaVariant *source, const VbaLocale *conversion_locale) {return information_predicate(out,source,0, conversion_locale);}
int32_t vbv_isdate(int16_t *out,const VbaVariant *source, const VbaLocale *conversion_locale) {return information_predicate(out,source,1, conversion_locale);}

int32_t vbv_isobject(int16_t *out,const VbaVariant *source) {
    if (vbvrt_opaque_tag(held_value(source)->vt)) {
        *out = 0;
        return 0;
    }
    VbaVariant value={0};
    int error=vbvrt_borrow(&value,source);
    if(!error) *out=value.vt==V_DISPATCH ? -1 : 0;
    return error;
}

int32_t vbv_qbcolor(int32_t *out,const VbaVariant *color, const VbaLocale *conversion_locale) {
    static const int32_t palette[]={
        0x000000,0x800000,0x008000,0x808000,0x000080,0x800080,0x008080,0xc0c0c0,
        0x808080,0xff0000,0x00ff00,0xffff00,0x0000ff,0xff00ff,0x00ffff,0xffffff
    };
    int16_t index=0;
    int error=vbv_variant_to(&index,color,V_I2, conversion_locale); if(error) return error;
    if(index<0 || index>15) return 5;
    *out=palette[index]; return 0;
}

int32_t vbv_rgb(
    int32_t *out, const VbaVariant *red, const VbaVariant *green, const VbaVariant *blue,
    const VbaLocale *conversion_locale
) {
    int16_t r=0,g=0,b=0;
    int error=vbv_variant_to(&r,red,V_I2, conversion_locale);
    if(!error) error=vbv_variant_to(&g,green,V_I2, conversion_locale);
    if(!error) error=vbv_variant_to(&b,blue,V_I2, conversion_locale);
    if(error) return error;
    if(r<0 || g<0 || b<0) return 5;
    if(r>255) r=255;
    if(g>255) g=255;
    if(b>255) b=255;
    *out=(int32_t)r+((int32_t)g<<8)+((int32_t)b<<16); return 0;
}
