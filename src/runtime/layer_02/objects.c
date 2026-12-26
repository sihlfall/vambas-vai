#include "external.h"
#include "objects.h"
#include "declare.h"
#include "internal.h"
#include "errors_internal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "records.h"

static const VbaInterface unknown_contract;

/* Link-time check for generated class modules using the native object ABI. */
void vbv_runtime_require_object_views_v5(void) {}

const VbaObjectType *vbvrt_object_projected_type(VbaObject *owner) {
    if (!owner->type) return NULL;
    const VbaNativeState *native = owner->type->native;
    return native && native->projection ? native->projection->type(owner) : NULL;
}

VbaObject *vbvrt_object_projected_target(VbaObject *owner) {
    const VbaNativeState *native = owner->type->native;
    return native && native->projection ? native->projection->target(owner) : NULL;
}

int32_t vbvrt_object_projected_error(VbaObject *owner) {
    const VbaNativeState *native = owner->type->native;
    if (!native || !native->projection || !native->projection->error) return 0;
    return native->projection->error(owner);
}

static uint64_t view_start(const VbaObjectType *type) {
    uint64_t size = vbvrt_object_native_size(type);
    uint64_t align = _Alignof(VbaObjectView);
    uint64_t padding = (align - size % align) % align;
    return padding > UINT64_MAX - size ? UINT64_MAX : size + padding;
}

uint64_t vbvrt_object_view_end(const VbaObjectType *type) {
    if (!type->interface_count && !type->iid) return vbvrt_object_native_size(type);
    uint64_t start = view_start(type);
    uint64_t capacity = (UINT64_MAX - start) / sizeof(VbaObjectView);
    uint64_t unknown = type->iid != NULL;
    if (capacity < unknown || type->interface_count > capacity - unknown) return UINT64_MAX;
    return start + (type->interface_count + unknown) * sizeof(VbaObjectView);
}

static VbaObjectView *object_views(VbaObject *owner) {
    return (VbaObjectView *)((char *)owner + view_start(owner->type));
}

VbaObject *vbvrt_object_unknown(VbaObject *owner) {
    return owner->type->iid ? (VbaObject *)object_views(owner) : owner;
}

VbaObjectView *vbvrt_object_interface(VbaObject *owner, uint64_t index) {
    return object_views(owner) + (owner->type->iid != NULL) + index;
}

int32_t vbvrt_object_allocate(VbaObject **out,const VbaObjectType *type,int32_t kind) {
    if (
        !type || type->size < sizeof(VbaObject) ||
        (type->fields && (
            !type->clear_fields || type->fields->size > type->size - sizeof(VbaObject)
        ))
    ) return 5;
    uint64_t prefix = vbvrt_object_prefix_size(type);
    if (prefix < type->size || prefix > SIZE_MAX) return 7;
    if (type->native) {
        uint64_t align = type->native->align;
        if (!align || (align & (align - 1)) || align > _Alignof(max_align_t)) return 5;
        if (prefix > SIZE_MAX - (align - 1)) return 7;
        if (type->native->size > SIZE_MAX - vbvrt_native_offset(type)) return 7;
    }
    uint64_t size = vbvrt_object_view_end(type);
    if (size < type->size || size > SIZE_MAX || size == UINT64_MAX) return 7;
    uint64_t extra=0;int32_t extension=com_source_allocation(type,&extra);
    if(extension)return extension;
    uint32_t storage=extra?VBA_OBJECT_COM_STORAGE:0;
    if(extra>SIZE_MAX-size)return 7;
    size+=extra;
    VbaObject *o=malloc((size_t)size);
    if(!o) return 7;
    memset(o,0,(size_t)size);
    *o=(VbaObject){.vtbl=&vba_object_vtable,.references=1,.kind=kind,.type=type,.flags=1|storage};
    if (type->iid) {
        *object_views(o) = (VbaObjectView){&vba_object_view_vtable, o, &unknown_contract};
    }
    for (uint64_t i = 0; i < type->interface_count; i++) {
        *vbvrt_object_interface(o, i) = (VbaObjectView){&vba_object_view_vtable, o, type->interfaces + i};
    }
    if (type->native && type->native->initialize) {
        int32_t error = type->native->initialize(o);
        if (error) {
            vbv_object_clear(&o);
            return error;
        }
    }
    int32_t error = events_initialize(o);
    if(error) {vbv_object_clear(&o);return error;}
    com_source_initialize(o);
    o->flags&=~1u; /* Construction finished; keep registration flags. */
    *out=o;
    return 0;
}
static int32_t class_initialize(VbaObject *object,void *error) {
    if(!object->type->initialize)return 0;
    void *previous=vbv_invocation_error_push(error);
    int32_t status=object->type->initialize(error,object);
    vbv_invocation_error_pop(previous);
    return status;
}
int32_t vbv_class_construct(VbaObject **out,const VbaObjectType *type,void *error) {
    if(type->reference)return com_reference_construct(out,type);
    VbaObject *object=NULL;
    int32_t status=vbvrt_object_allocate(&object,type,0);
    if(status) return status;
    status=class_initialize(object,error);
    if(status) {vbv_object_clear(&object);return status;}
    *out=object;
    return 0;
}
int32_t class_new(VbaObject **out,const VbaObjectType *type) {
    int32_t error[4]={0};return vbv_class_construct(out,type,error);
}
int32_t vbv_class_load(VbaObject **out,VbaObject **slot,const VbaObjectType *type,void *error) {
    if(!*slot) {
        VbaObject *object=NULL;
        if(type->reference) {
            int32_t status=vbv_class_construct(&object,type,error);
            if(status)return status;
            VbaObject *old=*slot;*slot=object;vbv_object_clear(&old);
        } else {
            int32_t status=vbvrt_object_allocate(&object,type,0);
            if(status)return status;
            /* Publish before Class_Initialize so a reentrant read sees Me.
               Keep a construction owner in case the initializer clears or
               replaces the variable while it is still using the object. */
            vbv_object_retain(object);*slot=object;
            status=class_initialize(object,error);
            /* A failed initializer rolls back only its own publication;
               assignments made by user code must survive the callback. */
            if(status && *slot==object)vbv_object_clear(slot);
            vbv_object_clear(&object);
            if(status)return status;
        }
    }
    vbv_object_retain(*slot);*out=*slot;return 0;
}
/* A foreign object meets an imported COM type when it answers its interface;
   it is never an instance of a native class. */
static int32_t foreign_check(VbaObject *o,const VbaObjectType *type){
    if(!type->reference)return 13;
    int32_t status=com_reference_check(o,type);
    return status==430?13:status;
}
int32_t vbv_class_check_exact(VbaObject *reference, const VbaObjectType *type) {
    VbaObject *owner = vbvrt_object_owner(reference);
    if (!owner) return 91;
    return vbvrt_object_native(owner) && owner->type == type ? 0 : 13;
}
int32_t vbv_class_owner(VbaObject **out, VbaObject *reference, const VbaObjectType *type) {
    VbaObject *owner = vbvrt_object_owner(reference);
    int32_t error = vbv_class_check_exact(owner, type);
    if (error) return error;
    *out = owner;
    return 0;
}

static VbaObjectView *find_interface(VbaObject *owner, const VbaObjectType *type) {
    for (uint64_t i = 0; i < owner->type->interface_count; i++) {
        if (owner->type->interfaces[i].type == type) return vbvrt_object_interface(owner, i);
    }
    return NULL;
}

static VbaObject *select_native(VbaObject *owner, const VbaObjectType *type) {
    if (owner->type == type || (type->com_events && event_bridge()->type(owner) == type)) {
        return owner;
    }
    return (VbaObject *)find_interface(owner, type);
}

int32_t vbv_class_select(VbaObject **out, VbaObject *reference, const VbaObjectType *type) {
    if (!type) {
        VbaObject *owner = vbvrt_object_owner(reference);
        *out = vbvrt_object_native(owner) ? vbvrt_object_unknown(owner) : reference;
        return 0;
    }
    const VbaObjectView *view = vbvrt_object_view(reference);
    if (view && view->contract->type == type) {
        *out = reference;
        return 0;
    }
    VbaObject *owner = view ? view->owner : reference;
    if (!owner || !vbvrt_object_native(owner) || type->reference) {
        int32_t error = 0;
        if (owner) {
            error = vbvrt_object_native(owner) ?
                com_reference_check(owner, type)
            :
                foreign_check(owner, type);
        }
        if (error) return error;
        *out = reference;
        return 0;
    }
    VbaObject *selected = select_native(owner, type);
    if (!selected) {
        VbaObject *target = vbvrt_object_projected_target(owner);
        if (target) selected = select_native(target, type);
    }
    if (!selected) return 13;
    *out = selected;
    return 0;
}

int32_t vbv_class_check(VbaObject *o, const VbaObjectType *type, int32_t nullable) {
    if (!o && !nullable) return 91;
    VbaObject *selected;
    return vbv_class_select(&selected, o, type);
}

int32_t vbv_class_cast(VbaObject **out, VbaObject *reference, const VbaObjectType *type) {
    if (type && type->reference && reference) return com_reference_select(out, reference, type);
    VbaObject *selected;
    int32_t error = vbv_class_select(&selected, reference, type);
    if (error) return error;
    vbv_object_retain(selected);
    *out = selected;
    return 0;
}

static void clear_selected_input(VbaObject **slot) {
    if (!*slot) return;
    int32_t dll_error = vbvrt_declare_last_error();
    VbaErrorGuard guard;
    vbvrt_error_enter(&guard);
    vbv_object_clear(slot);
    vbvrt_error_leave(&guard);
    vbvrt_declare_error_restore(dll_error);
}

int32_t vbv_class_select_move(
    VbaObject **out, VbaObject *reference, const VbaObjectType *type
) {
    VbaObject *selected;
    if (type && type->reference && reference) {
        int32_t error = com_reference_select(&selected, reference, type);
        if (error) return error;
        clear_selected_input(&reference);
        *out = selected;
        return 0;
    }
    int32_t error = vbv_class_select(&selected, reference, type);
    if (error) return error;
    if (vbvrt_object_owner(selected) != vbvrt_object_owner(reference)) {
        vbv_object_retain(selected);
        clear_selected_input(&reference);
    }
    *out = selected;
    return 0;
}

int32_t vbv_class_rebind(VbaObject **slot, const VbaObjectType *type) {
    VbaObject *previous = *slot;
    VbaObject *selected;
    int imported = previous && type && type->reference;
    int32_t error = imported ?
        com_reference_select(&selected, previous, type)
    :
        vbv_class_select(&selected, previous, type);
    if (error) return error;
    int projected = vbvrt_object_owner(selected) != vbvrt_object_owner(previous);
    if (projected && !imported) vbv_object_retain(selected);
    *slot = selected;
    if (imported || projected) clear_selected_input(&previous);
    return 0;
}

int32_t vbv_class_select_slot(
    VbaObject **out, VbaObject **slot, const VbaObjectType *type
) {
    VbaObject *selected;
    int32_t error = vbv_class_select_move(&selected, *slot, type);
    if (error) return error;
    *slot = NULL;
    VbaObject *previous = *out;
    *out = selected;
    clear_selected_input(&previous);
    return 0;
}

int32_t vbv_typeof(int16_t *out,const VbaVariant *source,const VbaObjectType *type,int32_t builtin) {
    VbaVariant value={0};int error=vbvrt_borrow(&value,source);if(error)return error;
    int matches=0;
    if(value.vt==V_DISPATCH) {
        VbaObject *object=value.value.pointer;
        if(!object)return 91;
        matches=type ? !vbv_class_check(object,type,0) : !vbv_object_check(object, builtin);
    }
    *out=matches ? -1 : 0;return 0;
}
int32_t vbv_interface_resolve_slot(
    VbaInterfaceTarget *out, VbaObject *reference, const VbaObjectType *type,
    uint32_t slot, VbaInterfaceMethod fallback
) {
    if (!reference) return 91;
    const VbaObjectView *view = vbvrt_object_view(reference);
    VbaObject *owner = view ? view->owner : reference;
    if (!vbvrt_object_native(owner)) return 13;
    if (owner->type == type && fallback) {
        *out = (VbaInterfaceTarget){fallback, owner};
        return 0;
    }
    if (!view || view->contract->type != type) view = find_interface(owner, type);
    if (!view || slot >= view->contract->count) return 13;
    VbaInterfaceMethod method = view->contract->methods[slot];
    if (!method) return 13;
    *out = (VbaInterfaceTarget){method, owner};
    return 0;
}
int32_t vbv_object_check(VbaObject *o, int32_t kind) {
    if (!o || !kind) return 0;
    o = vbvrt_object_owner(o);
    return !vbvrt_object_native(o) || o->kind != kind ? 13 : 0;
}
/* A slot may also hold a foreign COM pointer (for example one copied in with
   RtlMoveMemory). Its lifetime belongs to its own IUnknown implementation. */
void vbv_object_retain(VbaObject *o) {
    if (!o) return;
    const VbaComVtbl *vtbl = vbvrt_object_vtable(o);
    if (vtbl == &vba_object_vtable) {
        o->references++;
    } else if (vtbl == &vba_object_view_vtable) {
        ((const VbaObjectView *)o)->owner->references++;
    } else {
        vtbl->add_ref(o);
    }
}
static void object_release_foreign(VbaObject *o) {
    int32_t dll_error = vbvrt_declare_last_error();
    VbaErrState saved = vbvrt_err_save();
    int32_t error[4] = {0};
    void *previous = vbv_invocation_error_push(error);
    o->vtbl->release(o);
    vbv_invocation_error_pop(previous);
    vbvrt_err_restore(saved);
    vbvrt_declare_error_restore(dll_error);
}

static _Thread_local VbaTeardown *teardown;

void vbv_teardown_enter(VbaTeardown *t, int32_t unwinding) {
    *t = (VbaTeardown){.outer = teardown, .unwinding = unwinding};
    teardown = t;
}

int32_t vbv_teardown_leave(VbaTeardown *t) {
    teardown = t->outer;
    return t->error;
}

int32_t vbv_object_release(VbaObject **slot) {
    VbaTeardown t;
    vbv_teardown_enter(&t, 0);
    vbv_object_clear(slot);
    return vbv_teardown_leave(&t);
}

static int object_terminable(const VbaObject *o) {
    return !(o->flags & 3) && o->type->terminate;
}

/* Run Class_Terminate once. The caller's reference is the protective one that
   permits Me to escape. Set the once flag before calling code that can reenter
   release; while the terminator runs, a release reaching zero leaves disposal
   to the caller. The terminator's statements are outside the teardown that
   released the object. */
static void object_terminate(VbaObject *o) {
    o->flags |= 2 | VBA_OBJECT_TERMINATING;
    VbaTeardown *outer = teardown;
    teardown = NULL;
    VbaErrState saved = vbvrt_err_save();
    int32_t error[4] = {0};
    void *previous = vbv_invocation_error_push(error);
    int32_t status = o->type->terminate(error, o);
    vbv_invocation_error_pop(previous);
    vbvrt_err_restore(saved);
    teardown = outer;
    o->flags &= ~(uint32_t)VBA_OBJECT_TERMINATING;
    if (status) {
        fprintf(stderr, "Unhandled Class_Terminate error %d\n", status);
        exit(status > 0 ? status : 1);
    }
}

/* A field cleanup error goes to the current teardown, the first one winning.
   The fields it left unreleased are abandoned with the allocation. */
static void object_dispose(VbaObject *o) {
    o->flags |= 4; /* Public entries cannot resurrect an allocation in disposal. */
    events_dispose(o);
    com_source_dispose(o);
    if (o->type->dispose) o->type->dispose(o);
    if (o->type->clear_fields) {
        VbaTeardown *t = teardown;
        int32_t error = o->type->clear_fields(o + 1, t && t->unwinding);
        if (error && t && !t->error) t->error = error;
    }
    if (o->type->native && o->type->native->dispose) o->type->native->dispose(o);
    free(o);
}

/* Drop one counted reference. A count that is already zero belongs to an
   object whose disposal is deferred or under way: the release comes from a
   stale owner and has nothing left to drop. Disposal can also call back into
   code that recovers the object from a raw pointer, such as a window procedure
   run by DestroyWindow. Its balanced retain and release must not dispose the
   object again. */
static void object_drop(VbaObject *o) {
    if (!o->references) return;
    if (--o->references) return;
    if (o->flags & (4 | VBA_OBJECT_TERMINATING)) return;
    int32_t dll_error = vbvrt_declare_last_error();
    if (object_terminable(o)) {
        o->references = 1;
        object_terminate(o);
        if (o->references > 1) {
            o->references--;
            vbvrt_declare_error_restore(dll_error);
            return;
        }
        o->references = 0;
    }
    object_dispose(o);
    vbvrt_declare_error_restore(dll_error);
}

void vbv_object_clear(VbaObject **slot) {
    VbaObject *o = vbvrt_object_owner(*slot);
    *slot = NULL;
    if (!o) return;
    if (!vbvrt_object_native(o)) {
        object_release_foreign(o);
        return;
    }
    object_drop(o);
}

void vbvrt_object_terminate_visible(VbaObject *o) {
    if (!vbvrt_object_native(o) || o->references != 1 || !object_terminable(o)) return;
    int32_t dll_error = vbvrt_declare_last_error();
    object_terminate(o);
    vbvrt_declare_error_restore(dll_error);
}

void vbvrt_object_release_visible(VbaObject *o, int owned) {
    if (owned) {
        object_drop(o);
        return;
    }
    if (o->references || (o->flags & (4 | VBA_OBJECT_TERMINATING))) return;
    int32_t dll_error = vbvrt_declare_last_error();
    object_dispose(o);
    vbvrt_declare_error_restore(dll_error);
}

void vbv_object_release_cell(VbaObject **cell) {
    for (VbaObject *reference = *cell; reference; reference = *cell) {
        VbaObject *o = vbvrt_object_owner(reference);
        if (!vbvrt_object_native(o)) {
            vbv_object_clear(cell);
            continue;
        }
        vbvrt_object_terminate_visible(o);
        int owned = *cell == reference;
        vbvrt_object_release_visible(o, owned);
        if (owned && *cell == reference) *cell = NULL;
    }
}
void vbv_object_clear_guarded(void **value) {
    if (!value) return;
    VbaObject *owned = *value;
    *value = NULL;
    VbaErrorGuard guard;
    vbvrt_error_enter(&guard);
    int32_t dll_error = vbvrt_declare_last_error();
    vbv_object_clear(&owned);
    vbvrt_declare_error_restore(dll_error);
    vbvrt_error_leave(&guard);
}

/* Report a field cleanup error of the object the store releases. */
int32_t vbv_object_store(VbaObject **slot, VbaObject *object) {
    vbv_object_retain(object);
    VbaObject *old = *slot;
    *slot = object;
    return vbv_object_release(&old);
}

const void *vbvrt_object_identity(VbaObject *object){
 if(!object)return NULL;
 object=vbvrt_object_owner(object);
 if(!vbvrt_object_native(object))return object_foreign_identity(object);
 const void *identity=event_bridge()->identity(object);
 return identity?identity:vbvrt_object_unknown(object);
}
int16_t vbv_object_equal(VbaObject *a,VbaObject *b){
 return vbvrt_object_identity(a)==vbvrt_object_identity(b)?-1:0;
}

/* The concrete/default reference answers queries for its embedded views.
   Windows source and host-assigned IIDs use the existing COM source storage. */
enum {
    HR_OK=0,
    HR_NOTIMPL=(int32_t)0x80004001u,HR_NOINTERFACE=(int32_t)0x80004002u,HR_POINTER=(int32_t)0x80004003u,
    HR_MEMBERNOTFOUND=(int32_t)0x80020003u,HR_UNKNOWNNAME=(int32_t)0x80020006u,HR_BADINDEX=(int32_t)0x8002000Bu
};
static const uint8_t iid_unknown[16]={0,0,0,0,0,0,0,0,0xc0,0,0,0,0,0,0,0x46};
static const uint8_t iid_dispatch[16]={0x00,0x04,0x02,0x00,0,0,0,0,0xc0,0,0,0,0,0,0,0x46};
static uint32_t count_of(uint64_t references){return references>UINT32_MAX?UINT32_MAX:(uint32_t)references;}
static int32_t VBA_COM_CALL object_query(VbaObject *self,const void *iid,void **out){
    if(!out)return HR_POINTER;
    *out=NULL;
    if(!iid)return HR_POINTER;
    if(self->flags&4)return HR_NOINTERFACE;
    int32_t forwarded = com_event_query(self, iid, out);
    if (forwarded != HR_NOTIMPL) return forwarded;
    forwarded = com_enum_query(self, iid, out);
    if (forwarded != HR_NOTIMPL) return forwarded;
    if (!memcmp(iid, iid_unknown, 16) || !memcmp(iid, iid_dispatch, 16)) {
        vbv_object_retain(self);
        *out = !memcmp(iid, iid_unknown, 16) ? vbvrt_object_unknown(self) : self;
        return HR_OK;
    }
    const uint8_t *native_iid=self->type->iid;
    int matches=native_iid && !memcmp(iid,native_iid,16);
    if (!matches && self->kind > 0) {
        VbaObjectArrayType type = {.builtin = self->kind};
        const uint8_t *identity = vbvrt_object_array_type_iid(&type);
        matches = identity && !memcmp(iid, identity, 16);
    }
    if (matches) {
        vbv_object_retain(self);
        *out = self;
        return HR_OK;
    }
    for (uint64_t i = 0; i < self->type->interface_count; i++) {
        const VbaObjectType *contract = self->type->interfaces[i].type;
        native_iid = contract->iid;
        if (!native_iid || memcmp(iid, native_iid, 16)) continue;
        if (contract->reference && contract->reference->implementation) {
            return com_source_query(self, iid, out);
        }
        vbv_object_retain(self);
        *out = vbvrt_object_interface(self, i);
        return HR_OK;
    }
    void *delegate=NULL;
    if(com_object_delegate(self,&delegate)==HR_OK && delegate)
        return ((VbaObject*)delegate)->vtbl->query_interface(delegate,iid,out);
    return com_source_query(self,iid,out);
}
static uint32_t VBA_COM_CALL object_add_ref(VbaObject *self){
    if(!self->references || (self->flags&4))return 0;
    vbv_object_retain(self);return count_of(self->references);
}
static uint32_t VBA_COM_CALL object_release(VbaObject *self){
    if(!self->references || (self->flags&4))return 0;
    uint32_t remaining=count_of(self->references-1);
    /* Final release can run Class_Terminate; keep the caller's error state. */
    int32_t dll_error=vbvrt_declare_last_error();VbaErrState saved=vbvrt_err_save();
    int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
    vbv_object_clear(&self);
    vbv_invocation_error_pop(previous);vbvrt_err_restore(saved);vbvrt_declare_error_restore(dll_error);
    return remaining;
}
static int32_t VBA_COM_CALL object_type_info_count(VbaObject *self,uint32_t *out){
    void *delegate=NULL;int32_t hr=com_object_delegate(self,&delegate);
    if(hr==HR_OK)return ((VbaObject*)delegate)->vtbl->type_info_count(delegate,out);
    if(hr!=HR_NOTIMPL)return hr;
    if(!out)return HR_POINTER;
    *out=0;return HR_OK;
}
static int32_t VBA_COM_CALL object_type_info(VbaObject *self,uint32_t index,uint32_t locale,void **out){
    void *delegate=NULL;int32_t hr=com_object_delegate(self,&delegate);
    if(hr==HR_OK)return ((VbaObject*)delegate)->vtbl->type_info(delegate,index,locale,out);
    if(hr!=HR_NOTIMPL)return hr;
    if(!out)return HR_POINTER;
    *out=NULL;return HR_BADINDEX;
}
static int32_t VBA_COM_CALL object_ids_of_names(VbaObject *self,const void *iid,uint16_t **names,uint32_t count,uint32_t locale,int32_t *out){
    void *delegate=NULL;int32_t hr=com_object_delegate(self,&delegate);
    if(hr==HR_OK)return ((VbaObject*)delegate)->vtbl->ids_of_names(delegate,iid,names,count,locale,out);
    if(hr!=HR_NOTIMPL)return hr;
#ifndef _WIN32
    if (self->type->dispatch) return com_public_names(self, NULL, iid, names, count, locale, out);
#endif
    if (!self->type->dispatch && self->type->invoke) return com_builtin_names(self, iid, names, count, locale, out);
    if(out)for(uint32_t i=0;i<count;i++)out[i]=-1; /* DISPID_UNKNOWN */
    return HR_UNKNOWNNAME;
}
static int32_t VBA_COM_CALL object_invoke(VbaObject *self,int32_t member,const void *iid,uint32_t locale,uint16_t flags,void *params,void *result,void *exception,uint32_t *bad){
    void *delegate=NULL;int32_t hr=com_object_delegate(self,&delegate);
    if(hr==HR_OK)return ((VbaObject*)delegate)->vtbl->invoke(delegate,member,iid,locale,flags,params,result,exception,bad);
    if(hr!=HR_NOTIMPL)return hr;
#ifndef _WIN32
    if (self->type->dispatch) return com_public_invoke(self, NULL, member, iid, locale, flags, params, result, exception, bad, vbvrt_com_call_locale());
#endif
    if (!self->type->dispatch && self->type->invoke) return com_builtin_invoke(self, member, iid, locale, flags, params, result, exception, bad, vbvrt_com_call_locale());
    return HR_MEMBERNOTFOUND;
}
const VbaComVtbl vba_object_vtable={object_query,object_add_ref,object_release,object_type_info_count,object_type_info,object_ids_of_names,object_invoke};

static int32_t VBA_COM_CALL view_query(VbaObject *reference, const void *iid, void **out) {
    if (!out) return HR_POINTER;
    *out = NULL;
    VbaObject *owner = vbvrt_object_owner(reference);
    int32_t status = com_source_view_status(owner);
    if (status) return status;
    return object_query(owner, iid, out);
}
static uint32_t VBA_COM_CALL view_add_ref(VbaObject *reference) {
    VbaObject *owner = vbvrt_object_owner(reference);
    return com_source_view_status(owner) ? 0 : object_add_ref(owner);
}
static uint32_t VBA_COM_CALL view_release(VbaObject *reference) {
    VbaObject *owner = vbvrt_object_owner(reference);
    return com_source_view_status(owner) ? 0 : object_release(owner);
}
static int32_t VBA_COM_CALL view_type_info_count(VbaObject *reference, uint32_t *out) {
    if (!out) return HR_POINTER;
    *out = 0;
    return com_source_view_status(vbvrt_object_owner(reference));
}
static int32_t VBA_COM_CALL view_type_info(VbaObject *reference, uint32_t index, uint32_t locale, void **out) {
    (void)index;
    (void)locale;
    if (!out) return HR_POINTER;
    *out = NULL;
    int32_t status = com_source_view_status(vbvrt_object_owner(reference));
    return status ? status : HR_BADINDEX;
}
static int32_t VBA_COM_CALL view_ids_of_names(
    VbaObject *reference, const void *iid, uint16_t **names, uint32_t count, uint32_t locale, int32_t *out
) {
    const VbaObjectView *view = vbvrt_object_view(reference);
    int32_t status = com_source_view_status(view->owner);
    if (status) return status;
    if (!view->contract->type) return object_ids_of_names(view->owner, iid, names, count, locale, out);
    return com_view_names(reference, iid, names, count, locale, out);
}
static int32_t VBA_COM_CALL view_invoke(
    VbaObject *reference, int32_t member, const void *iid, uint32_t locale,
    uint16_t flags, void *params, void *result, void *exception, uint32_t *bad
) {
    const VbaObjectView *view = vbvrt_object_view(reference);
    int32_t status = com_source_view_status(view->owner);
    if (status) return status;
    if (!view->contract->type) {
        return object_invoke(view->owner, member, iid, locale, flags, params, result, exception, bad);
    }
    return com_view_invoke(reference, member, iid, locale, flags, params, result, exception, bad);
}
const VbaComVtbl vba_object_view_vtable = {
    view_query, view_add_ref, view_release, view_type_info_count, view_type_info, view_ids_of_names, view_invoke
};
