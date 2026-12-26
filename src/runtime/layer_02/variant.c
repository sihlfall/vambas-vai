#include "variant.h"
#include "wide.h"
#include "../layer_00/parse_double.h"
#include "../layer_00/floating.h"
#include "internal.h"

#include "arrays.h"
#include "control.h"
#include "records.h"
#include "conversion.h"
#include "../layer_00/operators.h"
#include "errors.h"
#include "variant_opaque_new.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <limits.h>
#include <float.h>

#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif

/* Admit composite/provider values above layer 01; scalar references use its
   resolution worker without acquiring an owner or evaluating an object. */
int vbvrt_borrow(VbaVariant *out, const VbaVariant *v) {
    if (v->vt == (V_BYREF | V_ARRAY | V_DISPATCH)) {
        return vbvrt_object_array_borrow(out, v);
    }
    if (!vbvrt_supported_tag(v->vt)) {
        return vbvrt_opaque_tag(v->vt) ?
            vbvrt_opaque_error(v->vt)
        :
            13;
    }
    if (v->vt == V_RECORD && !vbvrt_record_variant_foreign(v)) return 13;
    if (v->vt == (V_VARIANT | V_BYREF)) {
        v = v->value.pointer;
        if (!v || v->vt == (V_VARIANT | V_BYREF)) return 13;
        return vbvrt_borrow(out, v);
    }
    if (vbvrt_scalar_tag(v->vt & ~V_BYREF)) {
        struct ExpectedVbaVariant read = vbvrt_scalar_borrow_resolve_ref(v);
        if (read.err_code) return read.err_code;
        *out = read.value;
        return 0;
    }
    *out = *v;
    if (!(v->vt & V_BYREF)) return 0;
    if (!v->value.pointer) return 13;
    VbaVariant value = { .vt = v->vt & ~V_BYREF };
    if ((value.vt & V_ARRAY) || value.vt == V_DISPATCH) {
        memcpy(&value.value.pointer, v->value.pointer, sizeof(void *));
        *out = value;
        return 0;
    }
    return 13;
}

int vbvrt_variant_replaceable(const VbaVariant *v) {
    if(v->vt&V_BYREF)return 0; /* A view owns no payload. */
    if (vbvrt_opaque_tag(v->vt)) return vbvrt_opaque_replaceable(v);
    if (v->vt & V_ARRAY) {
        VbaArray *array = v->value.pointer;
        if (!array) return 0;
        if (array->locks) return 10;
        uint16_t tag = v->vt & ~V_ARRAY;
        if ((array->features & A_RECORD) || !vbvrt_array_element_size(tag)) return 13;
        return 0;
    }
    if (v->vt == V_RECORD) {
        /* Provider boxes hold the foreign layout, never native locked owners. */
        return vbvrt_record_variant_foreign(v) ? 0 : 13;
    }
    return 0;
}
int32_t vbv_record_variant_copy(VbaVariant *out,const VbaVariant *source) {
    if (source->vt & V_BYREF) {
        memcpy(out, source, sizeof(*out));
        return 0;
    }
#ifdef _WIN32
    if(source->vt==V_RECORD || (source->vt&V_ARRAY && !(source->vt&V_BYREF))) {
        VARIANT next={0};HRESULT hr=VariantCopy(&next,(VARIANT*)(void*)source);
        if(FAILED(hr)) {
            vbv_variant_clear((VbaVariant*)&next);
            return hr==E_OUTOFMEMORY?7:hr==DISP_E_ARRAYISLOCKED?10:440;
        }
        if (source->vt == V_RECORD) next.wReserved1 = next.wReserved2 = next.wReserved3 = 0;
        memcpy(out,&next,sizeof(*out));return 0;
    }
#endif
    return vbv_variant_load(out,source);
}
#ifdef _WIN32
/* Records whose provider is clearing them while a Variant still shows them.
   A callback that rewrites such a Variant releases nothing: the release in
   progress still owns the record. */
typedef struct RecordRelease {
    const void *record;
    struct RecordRelease *next;
} RecordRelease;
static _Thread_local RecordRelease *record_releases;

static int record_releasing(const void *record) {
    for (const RecordRelease *r = record_releases; r; r = r->next) {
        if (r->record == record) return 1;
    }
    return 0;
}

/* An owned VT_RECORD payload: RecordClear, then the provider's Release, then
   the buffer, whatever RecordClear reports. RecordDestroy is not called. */
static void record_variant_release(void *record, void *info) {
    RecordRelease entry = {record, record_releases};
    record_releases = &entry;
    IRecordInfo *provider = info;
    if (provider) {
        if (record) (void)provider->lpVtbl->RecordClear(provider, record);
        provider->lpVtbl->Release(provider);
    }
    record_releases = entry.next;
    CoTaskMemFree(record);
}
#endif

/* Release v's owned payload while v keeps showing it. The tag is left alone.
   A callback that rewrites v during the release drops nothing of the old
   payload: an Object's protective reference belonged to v, a record stays
   owned by this release, and an array is locked by its walk. */
static int32_t variant_release_visible(int32_t *status, VbaVariant *v) {
    if(v->vt&V_ARRAY) {
        VbaArray *array=v->value.pointer;
        if(array && array->locks){*status=VBA_RETIRE_LOCKED;return 0;}
        vbvrt_array_destroy_automation_retire_variant(
            array, (uint16_t)(v->vt & ~V_ARRAY)
        );
    } else if(v->vt==V_DISPATCH) {
        VbaObject *reference = v->value.pointer;
        VbaObject *object = vbvrt_object_owner(reference);
        if (!vbvrt_object_native(object)) {
            vbv_object_clear(&object);
        } else {
            vbvrt_object_terminate_visible(object);
            vbvrt_object_release_visible(
                object, v->vt == V_DISPATCH && v->value.pointer == reference
            );
        }
    } else if(v->vt==V_BSTR) {
        vbv_bstr_free(v->value.pointer);
    } else if(v->vt==V_RECORD) {
#ifdef _WIN32
        record_variant_release(v->value.record.record, v->value.record.info);
#else
        return 13;
#endif
    }
    *status=VBA_RETIRE_DONE;
    return 0;
}

static int32_t variant_retire(int32_t *status, VbaVariant *v) {
    for (;;) {
        int borrowed = (v->vt & V_BYREF) != 0;
#ifdef _WIN32
        borrowed = borrowed ||
            (v->vt == V_RECORD && record_releasing(v->value.record.record));
#endif
        if (borrowed) {
            v->vt=V_EMPTY;*status=VBA_RETIRE_DONE;return 0;
        }
        if (vbvrt_opaque_tag(v->vt)) {
            if (vbvrt_opaque_replaceable(v)) {
                *status = VBA_RETIRE_LOCKED;
                return 0;
            }
            opaque_clear(v);
            *status = VBA_RETIRE_DONE;
            return 0;
        }
        if(!vbvrt_supported_tag(v->vt))return 13;
        VbaVariant old = *v;
        int32_t error = variant_release_visible(status, v);
        if (error || *status == VBA_RETIRE_LOCKED) return error;
        /* Inactive payload bytes are deliberately not an owner. */
        if (!memcmp(v, &old, sizeof(old))) {
            v->vt = V_EMPTY;
            return 0;
        }
        /* A callback replaced the value under release; retire that one too. */
        if (v->vt == V_EMPTY) return 0;
    }
}

/* The release reports a field cleanup error of an object it tears down once
   the value is retired, as VBA raises it at the assignment. */
int32_t vbv_variant_retire(int32_t *status, VbaVariant *v) {
    if (!status || !v) return 13;
    VbaTeardown t;
    vbv_teardown_enter(&t, 0);
    int32_t error = variant_retire(status, v);
    int32_t teardown_error = vbv_teardown_leave(&t);
    return error ? error : teardown_error;
}
int32_t vbv_variant_prepare_object_exchange(int32_t *status,VbaVariant *v) {
    if(!status || !v || (v->vt&V_BYREF))return 13;
    if(v->vt==V_DISPATCH){*status=VBA_RETIRE_DONE;return 0;}
    int32_t error=vbv_variant_retire(status,v);
    if(error || *status==VBA_RETIRE_LOCKED)return error;
    *v=(VbaVariant){.vt=V_DISPATCH};return 0;
}
int32_t vbv_variant_exit(VbaVariant *value) {
    if (!(value->vt & V_BYREF) && (value->vt & V_ARRAY)) {
        const VbaArray *array = value->value.pointer;
        if (array && array->locks) return 10;
    }
    vbv_variant_clear(value);
    return 0;
}
void vbv_variant_clear(VbaVariant *v) {
    if(v->vt==V_RECORD) {
        void *record=v->value.record.record,*info=v->value.record.info;memset(v,0,sizeof(*v));
#ifdef _WIN32
        record_variant_release(record, info);
#else
        (void)record;
        (void)info;
#endif
        return;
    }
    if(v->vt==V_DISPATCH) {
        VbaObject *object=v->value.pointer;memset(v,0,sizeof(*v));
        vbv_object_clear(&object);return;
    }
    /* Opaque contents, VT_UNKNOWN included (also a Declare output awaiting
       its IDispatch conversion), are detached before their release. */
    if (vbvrt_opaque_tag(v->vt)) {
        opaque_clear(v);
        return;
    }
    if ((v->vt&V_ARRAY) && !(v->vt&V_BYREF)) {
        array_clear_variant(v);return;
    }
    if (v->vt == V_BSTR) vbv_bstr_free(v->value.pointer);
    memset(v,0,sizeof(*v));
}
void vbv_variant_clear_cell(VbaVariant *cell) {
    while (cell->vt != V_EMPTY) {
        if (vbvrt_opaque_tag(cell->vt)) {
            if (vbvrt_opaque_replaceable(cell)) return;
        } else if ((cell->vt & V_ARRAY) && !(cell->vt & V_BYREF)) {
            VbaArray *array = cell->value.pointer;
            uint16_t tag = cell->vt & ~V_ARRAY;
            if (
                array && (
                    array->locks || (array->features & A_RECORD) ||
                    !vbvrt_array_element_size(tag)
                )
            ) return;
            *cell = (VbaVariant){0};
            (void)vbvrt_array_destroy_automation(array, tag);
            continue;
        }
        /* Every other payload is detached from the cell before its release. */
        vbv_variant_clear(cell);
    }
}
int32_t vbv_variant_load_field(VbaVariant *out, const VbaVariant *source) {
    if ((source->vt & V_BYREF) && (source->vt & V_ARRAY)) {
        *out = *source;
        return 0;
    }
    return vbv_variant_load(out, source);
}

int32_t vbv_variant_load(VbaVariant *out, const VbaVariant *source) {
    const VbaVariant *held = source->vt == (V_BYREF | V_VARIANT) && source->value.pointer ?
        source->value.pointer
    :
        source;
    if (vbvrt_opaque_tag(held->vt)) return opaque_copy(out, held);
    VbaVariant value;
    int error=vbvrt_borrow(&value,source);
    if (error) return error;
    if (value.vt == V_RECORD) {
#ifdef _WIN32
        return vbv_record_variant_copy(out, &value);
#else
        return 13;
#endif
    }
    if (value.vt&V_ARRAY) {
        VbaArray *copy=NULL;
        VbaArray *array=value.value.pointer;
        const uint8_t *iid=array && (array->features&A_HAVEIID)?(const uint8_t*)array-16:NULL;
        error=array_copy_automation(&copy,array,(uint16_t)(value.vt&~V_ARRAY),iid);
        if(error) return error;
        value.value.pointer=copy;
    }
    if (value.vt==V_BSTR && value.value.pointer) {
        value.value.pointer=vbvrt_bstr_alloc_bytes(value.value.pointer,vbvrt_bstr_bytes(value.value.pointer));
        if (!value.value.pointer) return 14;
    }
    if(value.vt==V_DISPATCH) vbv_object_retain(value.value.pointer);
    *out=value;
    return 0;
}
int32_t vbv_variant_box_object(VbaVariant *out,void *object) {
    vbv_object_retain(object);
    *out=(VbaVariant){.vt=V_DISPATCH,.value.pointer=object};return 0;
}
int32_t vbv_variant_object(void *out,const VbaVariant *source) {
    VbaVariant value={0};int error=vbvrt_borrow(&value,source);
    if(error) return error;
    if(value.vt!=V_DISPATCH) return 424;
    vbv_object_retain(value.value.pointer);memcpy(out,&value.value.pointer,sizeof(void*));return 0;
}
int32_t vbv_variant_prepare_set(VbaVariant *out, const VbaVariant *source) {
    if (!source) return 13;
    if (source->vt == (V_BYREF | V_VARIANT)) source = source->value.pointer;
    if (!source) return 13;
    uint16_t tag = source->vt & ~V_BYREF;
    if (tag != V_DISPATCH && tag != 13 /* VT_UNKNOWN */) {
        VbaVariant value;
        int32_t error = vbvrt_borrow(&value, source);
        if (error) return error;
        return 13;
    }
    return vbv_variant_load(out, source);
}
int32_t vbv_string_align_width(int32_t *out,const void *storage,int32_t variant) {
    if(!storage || (variant!=0 && variant!=1))return 5;
    int32_t width;
    if(variant) {
        VbaVariant value={0};int error=vbvrt_borrow(&value,storage);
        if(error)return error;
        if(value.vt!=V_BSTR)return 13;
        uint32_t length=vbvrt_bstr_len(value.value.pointer);
        if(length>INT32_MAX)return 14;
        width=(int32_t)length;
    } else {
        width=vbvrt_slen(storage);
    }
    *out=width;return 0;
}
int32_t vbv_string_pointer(
    intptr_t *out, const VbaVariant *source, VbaString *temporary, void *error,
    const VbaLocale *locale
) {
    VbaVariant value = {0};
    int status = vbvrt_borrow(&value, source);
    if (status) return status;
    if (value.vt == V_BSTR) {
        *out = (intptr_t)value.value.pointer;
        return 0;
    }
    VbaString converted = {0};
    status = vbv_variant_to_at(&converted, source, V_BSTR, error, locale);
    if (status) {
        vbvrt_string_drop(converted);
        return status;
    }
    VbaString old = *temporary;
    *temporary = converted;
    vbvrt_string_drop(old);
    *out = (intptr_t)converted.data;
    return 0;
}

/* Object evaluation and composite admission stay above the scalar layer. */
/* Local conversion policy: zero is correct, one reproduces VBA Let/CCur's
   unchecked LongLong-to-Currency product. Never process-global state. */
static int convert_profile(
    VbaVariant *out, const VbaVariant *source, uint16_t tag, int compatible,
    const VbaLocale *locale
) {
    VbaVariant value;
    int error = vbvrt_borrow(&value, source);
    if (error) return error;
    if (value.vt == V_NULL) return 94;
    if (value.vt == V_ERROR) return 13;
    if (value.vt == V_RECORD || tag == V_RECORD) return 13;
    if (value.vt & V_ARRAY) {
        if (value.vt == (V_ARRAY | V_UI1) && tag == V_BSTR) {
            return vbvrt_byte_array_bstr(out, value.value.pointer);
        }
        return 13;
    }
    if (value.vt == V_DISPATCH) {
        if (tag == V_DISPATCH) return vbv_variant_load(out, &value);
        VbaVariant simple = {0};
        error = vbvrt_object_value(&simple, &value, locale);
        if (error) return error;
        error = convert_profile(out, &simple, tag, compatible, locale);
        vbv_variant_clear(&simple);
        return error;
    }
    if (tag == V_DISPATCH) return 13;
    return vbvrt_scalar_convert(out, &value, tag, compatible, locale);
}

int vbvrt_convert(
    VbaVariant *out, const VbaVariant *source, uint16_t tag, const VbaLocale *locale
) {
    return convert_profile(out, source, tag, 0, locale);
}

static int32_t variant_move_convert_at_depth(
    VbaVariant *destination_value, VbaVariant *source_value,
    uint16_t destination_tag, unsigned default_depth, int compatible,
    const VbaLocale *locale
) {
    if (
        !destination_value || !source_value ||
        destination_value == source_value || destination_value->vt != V_EMPTY
    ) return 13;
    uint16_t source_tag = source_value->vt;
    if (
        (source_tag & V_BYREF) || (destination_tag & V_BYREF)
    ) return 13;
    if (
        !vbvrt_supported_tag(source_tag) && source_tag != V_RECORD &&
        !vbvrt_opaque_tag(source_tag)
    ) return 13;
    if (
        source_tag == V_DECIMAL && (
            source_value->decimal.scale > 28 || (
                source_value->decimal.sign != 0 &&
                source_value->decimal.sign != 0x80
            )
        )
    ) return 13;
    if (
        source_tag == V_DATE && destination_tag == V_DATE &&
        !vbvrt_date_valid(source_value->value.r8)
    ) return 6;
    if (
        (source_tag == V_R4 && destination_tag == V_R4 &&
         vbvrt_single_signaling(source_value->value.r4)) ||
        (source_tag == V_R8 && destination_tag == V_R8 &&
         vbvrt_double_signaling(source_value->value.r8))
    ) return 6;

    if (source_tag == destination_tag) {
        /* The source owns this exact representation already. In particular,
           a String temporary needs no second BSTR and an Object no AddRef. */
        *destination_value = *source_value;
        *source_value = (VbaVariant) {0};
        return 0;
    }
    if (source_tag == V_RECORD || destination_tag == V_RECORD) return 13;

    VbaVariant converted_value = {0};
    int32_t error_number = 0;
    if (source_tag == V_DISPATCH) {
        if (default_depth >= 64) return 28;
        VbaVariant default_value = {0};
        error_number = object_default(
            &default_value, source_value->value.pointer, locale
        );
        if (error_number) goto fail_cleanup_converted;
        if (default_value.vt & V_BYREF) {
            /* A borrowed result needs an independent owner before conversion.
               An already owned String result goes straight to the move path. */
            VbaVariant owned_default_value = {0};
            error_number = vbv_variant_load(&owned_default_value, &default_value);
            vbv_variant_clear(&default_value);
            if (error_number) goto fail_cleanup_converted;
            default_value = owned_default_value;
        }
        error_number = variant_move_convert_at_depth(
            &converted_value, &default_value, destination_tag, default_depth + 1,
            compatible, locale
        );
        vbv_variant_clear(&default_value);
        if (error_number) goto fail_cleanup_converted;
    } else {
        /* Only a representation change reaches the copy-producing converter.
           Keep the source owner until all fallible preparation has succeeded. */
        error_number = convert_profile(
            &converted_value, source_value, destination_tag, compatible, locale
        );
        if (error_number) goto fail_cleanup_converted;
    }
    error_number = vbvrt_variant_replaceable (source_value);
    if (error_number) goto fail_cleanup_converted;

    /* Commit both cleanup cells before releasing the displaced source owner.
       A lock/conversion error above leaves the original source for caller IR. */
    VbaVariant previous_source_value = *source_value;
    *source_value = (VbaVariant) {0};
    *destination_value = converted_value;
    vbv_variant_clear (&previous_source_value);
    return 0;

fail_cleanup_converted:
    vbv_variant_clear(&converted_value);
    return error_number;
}

int32_t variant_move_convert(
    VbaVariant *destination_value, VbaVariant *source_value,
    uint16_t destination_tag, const VbaLocale *locale
) {
    return variant_move_convert_at_depth(
        destination_value, source_value, destination_tag, 0, 0, locale
    );
}

int32_t variant_move_convert_compatible(
    VbaVariant *destination_value, VbaVariant *source_value,
    uint16_t destination_tag, const VbaLocale *locale
) {
    return variant_move_convert_at_depth(
        destination_value, source_value, destination_tag, 0, 1, locale
    );
}

static int32_t variant_to(
    void *out, const VbaVariant *source, int32_t tag, int compatible,
    const VbaLocale *locale
) {
    VbaVariant value = {0};
    int error = convert_profile(
        &value, source, (uint16_t)tag, compatible, locale
    );
    if (error) return error;
    if (tag == V_BSTR) {
        VbaString result = {.data = value.value.pointer};
        *(VbaString *)out = result;
        return 0;
    }
    if (tag==V_UI1) memcpy(out,&value.value.byte,1);
    else if (tag==V_BOOL || tag==V_I2) memcpy(out,&value.value.i2,2);
    else if (tag==V_I4) memcpy(out,&value.value.i4,4);
    else if (tag==V_R4) memcpy(out,&value.value.r4,4);
    else if (tag==V_I8 || tag==V_R8 || tag==V_DATE || tag==V_CY) memcpy(out,&value.value.r8,8);
    else if (tag==V_DECIMAL) {memcpy(out,&value.decimal,16);memset(out,0,2);}
    else error=13;
    vbv_variant_clear(&value);
    return error;
}
int32_t vbv_variant_to(
    void *out, const VbaVariant *source, int32_t tag, const VbaLocale *locale
) {
    return variant_to(out, source, tag, 0, locale);
}

int32_t vbv_variant_to_compatible(
    void *out, const VbaVariant *source, int32_t tag, const VbaLocale *locale
) {
    return variant_to(out, source, tag, 1, locale);
}

static int32_t assign_float(
    void *out, const VbaVariant *source, uint16_t tag, const VbaLocale *locale
) {
    VbaVariant value = {0};
    int error = vbvrt_borrow(&value, source);
    if (error) return error;
    if (value.vt == V_DISPATCH) {
        VbaVariant simple = {0};
        error = vbvrt_object_value(&simple, &value, locale);
        if (error) return error;
        error = assign_float(out, &simple, tag, locale);
        vbv_variant_clear(&simple);
        return error;
    }
    return vbvrt_scalar_assign_float(out, &value, tag, locale);
}

int32_t vbv_assign_float(
    void *out, const VbaVariant *source, int32_t tag, void *error,
    const VbaLocale *locale
) {
    void *previous = vbv_invocation_error_push(error);
    int32_t status = assign_float(out, source, (uint16_t)tag, locale);
    vbv_invocation_error_pop(previous);
    return status;
}

static int32_t variant_store(
    VbaVariant *destination, const VbaVariant *source, int compatible,
    const VbaLocale *locale
) {
    if (destination->vt==(V_VARIANT|V_BYREF)) {
        VbaVariant *p=destination->value.pointer;
        if (!p || p->vt==(V_VARIANT|V_BYREF)) return 13;
        return variant_store(p, source, compatible, locale);
    }
    VbaVariant value={0};
    if (!(destination->vt&V_BYREF)) {
        int locked=vbvrt_variant_replaceable(destination);if(locked)return locked;
        int error=vbv_variant_load(&value,source);
        if (error) return error;
        VbaVariant old=*destination; *destination=value;vbv_variant_clear(&old);return 0;
    }
    uint16_t tag=destination->vt&~V_BYREF;
    if (!destination->value.pointer) return 13;
    if (vbvrt_opaque_tag(destination->vt)) return vbvrt_opaque_error(destination->vt);
    if(tag==V_DISPATCH) {
        void *object=NULL;int error=vbv_variant_object(&object,source);if(error)return error;
        /* Unchecked, as in VBA: the view names no class. */
        error=vbv_object_store(destination->value.pointer,object);
        vbv_object_clear((VbaObject**)&object);return error;
    }
    if(tag&V_ARRAY)return array_store_variant(destination,source);
    if (tag == V_R4 || tag == V_R8 || tag == V_DATE) {
        return assign_float(destination->value.pointer, source, tag, locale);
    }
    int error = convert_profile(&value, source, tag, compatible, locale);
    if (error) return error;
    if (tag==V_BSTR) {
        void **slot=destination->value.pointer;
        void *old=*slot; *slot=value.value.pointer;
        value.vt=V_EMPTY; vbv_bstr_free(old);
    } else if (tag==V_UI1) memcpy(destination->value.pointer,&value.value.byte,1);
    else if (tag==V_I2 || tag==V_BOOL) memcpy(destination->value.pointer,&value.value.i2,2);
    else if (tag==V_I4) memcpy(destination->value.pointer,&value.value.i4,4);
    else if (tag==V_R4) memcpy(destination->value.pointer,&value.value.r4,4);
    else if (tag==V_I8 || tag==V_R8 || tag==V_DATE || tag==V_CY) memcpy(destination->value.pointer,&value.value.r8,8);
    else if (tag==V_DECIMAL) {memcpy(destination->value.pointer,&value.decimal,16);memset(destination->value.pointer,0,2);}
    else { vbv_variant_clear(&value); return 13; }
    vbv_variant_clear(&value); return 0;
}

/* The old value's release reports a field cleanup error of an object it
   tears down after the store, as VBA raises it at the assignment. */
static int32_t variant_store_reported(
    VbaVariant *destination, const VbaVariant *source, int compatible,
    const VbaLocale *locale
) {
    VbaTeardown t;
    vbv_teardown_enter(&t, 0);
    int32_t error = variant_store(destination, source, compatible, locale);
    int32_t teardown_error = vbv_teardown_leave(&t);
    return error ? error : teardown_error;
}

int32_t vbv_variant_store(
    VbaVariant *destination, const VbaVariant *source, const VbaLocale *locale
) {
    return variant_store_reported(destination, source, 0, locale);
}

int32_t vbv_variant_store_compatible(
    VbaVariant *destination, const VbaVariant *source, const VbaLocale *locale
) {
    return variant_store_reported(destination, source, 1, locale);
}

int vbvrt_object_operand(
    VbaVariant *owned, const VbaVariant **source, const VbaLocale *conversion_locale
) {
    VbaVariant borrowed = {0};
    int error = vbvrt_borrow(&borrowed, *source);
    if (error) return error;
    if (borrowed.vt != V_DISPATCH) return 0;
    error = vbvrt_object_value(owned, *source, conversion_locale);
    if (!error) *source = owned;
    return error;
}

int32_t vbv_variant_query(const VbaVariant *source,int32_t op) {
    if (source->vt==(V_VARIANT|V_BYREF)) source=source->value.pointer;
    if (!source || source->vt==(V_VARIANT|V_BYREF)) return 0;
    uint16_t tag=source->vt&~V_BYREF;
    if (op==1) return tag==V_DISPATCH ? 9 : tag==(V_ARRAY|V_DISPATCH) ? V_ARRAY|9 : tag;
    if (op==2) return tag==V_EMPTY ? -1 : 0;
    if (op==3) return tag==V_NULL ? -1 : 0;
    if (op==4) {
        VbaVariant v;
        return !vbvrt_borrow(&v,source) && v.vt==V_ERROR && (uint32_t)v.value.error==UINT32_C(0x80020004) ? -1 : 0;
    }
    if (op==5) return tag&V_ARRAY ? -1 : 0;
    if (op==6) return tag==V_ERROR ? -1 : 0;
    return 0;
}
int32_t vbv_variant_len(
    VbaVariant *out, const VbaVariant *source, int32_t bytes, const VbaLocale *conversion_locale
) {
    VbaVariant v,result={0};
    int error=vbvrt_borrow(&v,source); if (error) return error;
    if (v.vt==V_NULL) { result.vt=V_NULL; *out=result; return 0; }
    VbaVariant text={0};
    if (v.vt!=V_BSTR) { error=vbvrt_convert(&text,&v,V_BSTR, conversion_locale); if (error) return error; v=text; }
    int64_t length=(bytes ? (int64_t)vbvrt_bstr_bytes(v.value.pointer) : (int64_t)vbvrt_bstr_len(v.value.pointer));
    vbv_variant_clear(&text);
    if (length>INT32_MAX) return 6;
    result.vt=V_I4; result.value.i4=(int32_t)length; *out=result; return 0;
}
