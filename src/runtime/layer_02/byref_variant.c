#include "variant.h"
#include "internal.h"
#include "objects.h"
#include "variant_opaque_new.h"
#include <string.h>
#include <math.h>
#include "../layer_00/floating.h"

/* Resolve binding identity, never the value of an Object/default property.
   Forwarded ParamArray bindings can add a Variant envelope. Bound the walk so
   foreign malformed cycles fail before conversion or destination mutation. */
static int resolve_binding(VbaVariant **binding,int32_t *consumed) {
    if(!consumed)return 13;
    *consumed=0;
    VbaVariant *v=*binding;
    for(int depth=0;v && v->vt==(V_BYREF|V_VARIANT) && depth<64;depth++)v=v->value.pointer;
    if (
        !v || v->vt == (V_BYREF | V_VARIANT) ||
        (!vbvrt_supported_tag(v->vt) && v->vt != V_RECORD && !vbvrt_opaque_tag(v->vt))
    ) return 13;
    if((v->vt&V_BYREF) && !v->value.pointer)return 13;
    *binding=v;return 0;
}

static int retire_variant(VbaVariant *destination) {
    int32_t status;
    int error=vbv_variant_retire(&status,destination);
    return error ? error : status==VBA_RETIRE_LOCKED ? 10 : 0;
}

static void install_variant(VbaVariant *destination,const VbaVariant *incoming,int32_t *consumed) {
    *destination=*incoming;
    *consumed=1;
}

static void exchange_object(VbaObject **destination,VbaObject *incoming,int32_t *consumed) {
    VbaObject *old=*destination;
    *destination=incoming;
    *consumed=1;
    vbv_object_clear(&old);
}

/* Unchecked, as in VBA: the view names no class. */
static int assign_object_view(VbaVariant *destination,VbaObject *incoming,int32_t *consumed) {
    exchange_object(destination->value.pointer,incoming,consumed);
    return 0;
}

/* The RHS header is borrowed, but its prepared payload can be consumed on
   success. A local cleanup cell takes that owner through move conversion;
   failure leaves it with caller IR. No fallible work follows consumption. */
static int assign_typed_view(
    VbaVariant *destination, const VbaVariant *incoming, int32_t *consumed,
    int compatible, const VbaLocale *locale
) {
    uint16_t destination_tag=destination->vt&~V_BYREF;
    if (vbvrt_opaque_tag(destination->vt)) return vbvrt_opaque_error(destination->vt);
    if(destination_tag&V_ARRAY) {
        VbaVariant prepared={0};
        int error=array_prepare_variant_assignment(&prepared,destination,incoming);if(error)return error;
        VbaArray **slot=destination->value.pointer,*old=*slot;
        uint16_t element=destination_tag&~V_ARRAY;
        /* Preparation preserves conversion/copy-versus-entry-lock ordering.
           Recheck after possible callbacks, then retire the live array owner. */
        if (
            old && (
                old->locks || (old->features & (A_RECORD | A_FIXED)) ||
                !vbvrt_array_element_size(element)
            )
        ) error = 10;
        if(!error)error=vbvrt_array_destroy_automation(old,element);
        if(error){vbv_variant_clear(&prepared);return error;}
        *slot=NULL;
        *slot=prepared.value.pointer;
        return 0; /* A copied/converted owner was installed, not the RHS. */
    }
    if(destination_tag==V_DISPATCH) {
        if(incoming->vt!=V_DISPATCH)return 424;
        return assign_object_view(destination,incoming->value.pointer,consumed);
    }
    if (destination_tag == V_R4 || destination_tag == V_R8 || destination_tag == V_DATE) {
        return vbv_assign_float(
            destination->value.pointer, incoming, destination_tag, NULL, locale
        );
    }
    size_t size;
    switch(destination_tag) {
    case V_UI1:size=1;break;
    case V_I2:case V_BOOL:size=2;break;
    case V_I4:case V_ERROR:case V_R4:size=4;break;
    case V_I8:case V_CY:case V_R8:case V_DATE:size=8;break;
    case V_BSTR:size=sizeof(void*);break;
    case V_DECIMAL:size=16;break;
    default:return 13;
    }
    VbaVariant source_value=*incoming,converted_value={0};
    int error;
    if (compatible) {
        error = variant_move_convert_compatible(
            &converted_value, &source_value, destination_tag, locale
        );
    } else {
        error = variant_move_convert(&converted_value, &source_value, destination_tag, locale);
    }
    if(error)return error;
    *consumed=1;
    void *slot=destination->value.pointer;
    if(destination_tag==V_BSTR) {
        uint16_t *old;memcpy(&old,slot,sizeof(old));
        memcpy(slot,&converted_value.value.pointer,sizeof(void*));
        vbv_bstr_free(old);
    } else if(destination_tag==V_DECIMAL) {
        memcpy(slot,&converted_value.decimal,size);memset(slot,0,2);
    } else {
        memcpy(slot,&converted_value.value,size);
    }
    return 0;
}

static int let_prepared(
    VbaVariant *destination, const VbaVariant *incoming, int32_t *consumed,
    int compatible, const VbaLocale *locale
) {
    int error=resolve_binding(&destination,consumed);if(error)return error;
    if(!incoming || (incoming->vt&V_BYREF))return 13;
    if (destination->vt & V_BYREF)
        return assign_typed_view(destination, incoming, consumed, compatible, locale);
    error=retire_variant(destination);if(error)return error;
    install_variant(destination,incoming,consumed);return 0;
}

#define LET_SCALAR(name, type, tag, member) \
int32_t vbv_let_byref_variant_from_##name( \
    VbaVariant *destination, type source, int32_t *consumed, \
    const VbaLocale *locale \
) { \
    const VbaVariant incoming = {.vt = tag, .value.member = source}; \
    return let_prepared(destination, &incoming, consumed, 0, locale); \
}
LET_SCALAR(boolean,int16_t,V_BOOL,boolean)
LET_SCALAR(byte,uint8_t,V_UI1,byte)
LET_SCALAR(integer,int16_t,V_I2,i2)
LET_SCALAR(long,int32_t,V_I4,i4)
LET_SCALAR(longlong,int64_t,V_I8,i8)
LET_SCALAR(currency,int64_t,V_CY,i8)
LET_SCALAR(date,double,V_DATE,r8)

static int let_typed_float(
    VbaVariant *destination, const VbaVariant *incoming, int32_t *consumed,
    const VbaLocale *locale
) {
    int error = resolve_binding(&destination, consumed);
    if (error) return error;
    if (destination->vt & V_BYREF) {
        uint16_t tag = destination->vt & ~V_BYREF;
        if (tag == V_R4 || tag == V_R8 || tag == V_DATE) {
            return vbvrt_scalar_assign_typed_float(
                destination->value.pointer, incoming, tag
            );
        }
        if (
            tag == V_BOOL &&
            ((incoming->vt == V_R4 && isnan(incoming->value.r4)) ||
             (incoming->vt == V_R8 && isnan(incoming->value.r8)))
        ) return 6;
    }
    if (
        (incoming->vt == V_R4 && vbvrt_single_signaling(incoming->value.r4)) ||
        (incoming->vt == V_R8 && vbvrt_double_signaling(incoming->value.r8))
    ) return 6;
    return let_prepared(destination, incoming, consumed, 0, locale);
}

int32_t vbv_let_byref_variant_from_single(
    VbaVariant *destination, float source, int32_t *consumed,
    const VbaLocale *locale
) {
    const VbaVariant incoming = {.vt = V_R4, .value.r4 = source};
    return let_typed_float(destination, &incoming, consumed, locale);
}

int32_t vbv_let_byref_variant_from_double(
    VbaVariant *destination, double source, int32_t *consumed,
    const VbaLocale *locale
) {
    const VbaVariant incoming = {.vt = V_R8, .value.r8 = source};
    return let_typed_float(destination, &incoming, consumed, locale);
}

int32_t vbv_let_byref_variant_from_string(
    VbaVariant *destination, uint16_t *source, int32_t *consumed,
    const VbaLocale *locale
) {
    const VbaVariant incoming={.vt=V_BSTR,.value.pointer=source};
    return let_prepared(destination, &incoming, consumed, 0, locale);
}

int32_t vbv_let_byref_variant_from_variant(
    VbaVariant *destination, const VbaVariant *source, int32_t *consumed,
    const VbaLocale *locale
) {
    return let_prepared(destination, source, consumed, 0, locale);
}

int32_t vbv_let_byref_variant_from_longlong_compatible(
    VbaVariant *destination, int64_t source, int32_t *consumed,
    const VbaLocale *locale
) {
    const VbaVariant incoming = { .vt = V_I8, .value.i8 = source };
    return let_prepared(destination, &incoming, consumed, 1, locale);
}

int32_t vbv_let_byref_variant_from_variant_compatible(
    VbaVariant *destination, const VbaVariant *source, int32_t *consumed,
    const VbaLocale *locale
) {
    return let_prepared(destination, source, consumed, 1, locale);
}

int32_t vbv_set_byref_variant_from_object(
    VbaVariant *destination, void *source, int32_t *consumed,
    const VbaLocale *locale
) {
    int error=resolve_binding(&destination,consumed);if(error)return error;
    const VbaVariant incoming={.vt=V_DISPATCH,.value.pointer=source};
    if (destination->vt & V_BYREF) return assign_typed_view(destination, &incoming, consumed, 0, locale);
    int32_t status;
    error=vbv_variant_prepare_object_exchange(&status,destination);if(error)return error;
    if(status==VBA_RETIRE_LOCKED)return 10;
    VbaObject *old=destination->value.pointer;
    install_variant(destination,&incoming,consumed);
    vbv_object_clear(&old);return 0;
}

int32_t vbv_set_byref_variant_from_variant(
    VbaVariant *destination, const VbaVariant *source, int32_t *consumed,
    const VbaLocale *locale
) {
    /* Lowering validates and prepares before evaluating the destination. Keep
       this check for runtime callers without acquiring another Object owner. */
    if(!consumed)return 13;
    *consumed=0;
    if (!source || (source->vt != V_DISPATCH && source->vt != 13 /* VT_UNKNOWN */)) return 424;
    int error=resolve_binding(&destination,consumed);if(error)return error;
    if (destination->vt & V_BYREF) return assign_typed_view(destination, source, consumed, 0, locale);
    error=retire_variant(destination);if(error)return error;
    install_variant(destination,source,consumed);return 0;
}
