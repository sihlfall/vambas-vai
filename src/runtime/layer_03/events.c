#include "events.h"
#include "../layer_02/internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static _Thread_local unsigned event_depth;
static _Thread_local VbaEventCleanup *event_cleanups;

void event_scope_enter(void) {
    ++event_depth;
}

void event_scope_leave(void) {
    if (--event_depth) return;
    VbaEventCleanup *cleanup = event_cleanups;
    event_cleanups = NULL;
    while (cleanup) {
        VbaEventCleanup *next = cleanup->next;
        void (*release)(void *) = cleanup->release;
        void *context = cleanup->context;
        *cleanup = (VbaEventCleanup){0};
        release(context);
        cleanup = next;
    }
}

int event_scope_active(void) {
    return event_depth != 0;
}

void event_scope_add_cleanup(VbaEventCleanup *cleanup, void (*release)(void *), void *context) {
    *cleanup = (VbaEventCleanup){.next = event_cleanups, .release = release, .context = context};
    event_cleanups = cleanup;
}

static uint64_t connection_order;
static const VbaEventBridge default_bridge={com_event_type,com_event_identity,com_event_same_contract,
 com_event_connect,com_event_invalidate,com_event_disconnect};
static VbaEventBridge bridge={com_event_type,com_event_identity,com_event_same_contract,
 com_event_connect,com_event_invalidate,com_event_disconnect};
const VbaEventBridge *event_default_bridge(void){return &default_bridge;}
const VbaEventBridge *event_bridge(void){return &bridge;}
int32_t event_set_bridge(const VbaEventBridge *next){
 if(!next){bridge=default_bridge;return 0;}
 if(!next->type || !next->identity || !next->same_contract || !next->connect || !next->invalidate || !next->disconnect)return 5;
 bridge=*next;return 0;
}
static VbaEventTarget **owner_targets(VbaObject *owner) {
 return (VbaEventTarget**)((char*)owner+owner->type->event_layout->targets_offset);
}
/* A raise in progress, positioned on the next link of its list. Removing a
   link moves every cursor positioned on it to its successor, and appending a
   link gives it to every cursor that has reached the end of that list. So
   dispatch keeps no borrowed link across a callback, and links connected
   during a raise still run in it, as VB6 and VBA do. Raises nest strictly;
   the runtime is single-threaded. */
typedef struct EventCursor {
    struct EventCursor *outer;
    VbaEventLink **list;
    VbaEventLink *next;
    uint64_t serial;
} EventCursor;

static EventCursor *cursors;
static uint64_t raise_serial;

VbaEventLink **event_subscribers(VbaObject *source) {
    source = vbvrt_object_owner(source);
    if (!vbvrt_object_native(source)) return NULL;
    const VbaEventLayout *layout = source->type->event_layout;
    if (!layout || !layout->subscribers_offset) return NULL;
    return (VbaEventLink **)((char *)source + layout->subscribers_offset);
}

static const VbaObjectType *interface_event_source(const VbaObjectView *view) {
    if (!view || !view->contract->type) return NULL;
    const VbaEventLayout *layout = view->owner->type->event_layout;
    if (!layout || !layout->source_interfaces) return NULL;
    for (const VbaObjectType *const *type = layout->source_interfaces; *type; type++) {
        if (*type == view->contract->type) return *type;
    }
    return NULL;
}

void event_link_append(VbaEventLink **list, VbaEventLink *link) {
    VbaEventLink *first = *list;
    link->next = NULL;
    link->list = list;
    link->order = ++connection_order;
    for (EventCursor *cursor = cursors; cursor; cursor = cursor->outer) {
        if (cursor->list == list && !cursor->next) cursor->next = link;
    }
    if (!first) {
        link->previous = link;
        *list = link;
        return;
    }
    VbaEventLink *last = first->previous;
    link->previous = last;
    last->next = link;
    first->previous = link;
}

void event_link_remove(VbaEventLink *link) {
    VbaEventLink **list = link->list;
    if (!list) return;
    for (EventCursor *cursor = cursors; cursor; cursor = cursor->outer) {
        if (cursor->next == link) cursor->next = link->next;
    }
    VbaEventLink *first = *list;
    VbaEventLink *next = link->next;
    if (link == first) {
        *list = next;
        if (next) next->previous = link->previous;
    } else {
        link->previous->next = next;
        if (next) {
            next->previous = link->previous;
        } else {
            first->previous = link->previous;
        }
    }
    link->next = NULL;
    link->previous = NULL;
    link->list = NULL;
}

static void forward_expire(VbaEventTarget *target) {
    event_link_remove(&target->link);
    if (target->forward_slot) {
        *target->forward_slot = target->forwards;
        if (target->forwards) target->forwards->forward_slot = target->forward_slot;
    }
    target->forwards = NULL;
    target->forward_slot = NULL;
    target->owner = NULL;
    target->slot = NULL;
    target->generation++;
}

int32_t event_forward_connect(
    VbaEventTarget **out, VbaObject *owner, VbaObject *prototype, VbaObject *source, int16_t index
) {
    owner = vbvrt_object_owner(owner);
    prototype = vbvrt_object_owner(prototype);
    if (!owner || !prototype || !source) return 91;
    VbaEventLink **subscribers = event_subscribers(source);
    if (!subscribers || !vbvrt_object_native(owner)) return 0;
    for (uint64_t i = 0; i < owner->type->event_field_count; i++) {
        VbaEventTarget *field = owner_targets(owner)[i];
        if (!field || !field->owner || vbvrt_object_owner(*field->slot) != prototype) continue;
        VbaEventTarget *target = malloc(sizeof(*target));
        if (!target) return 7;
        *target = (VbaEventTarget){
            .link = {.kind = VBA_EVENT_LINK_TARGET}, .references = 1, .owner = owner,
            .slot = field->slot, .field = field->field, .control_index = index,
            .forwards = field->forwards, .forward_slot = &field->forwards
        };
        if (target->forwards) target->forwards->forward_slot = &target->forwards;
        field->forwards = target;
        event_link_append(subscribers, &target->link);
        *out = target;
        return 0;
    }
    return 0;
}

void event_forward_disconnect(VbaEventTarget *target) {
    forward_expire(target);
    event_target_release(target);
}

static int16_t delivered_index = -1;

int16_t vbv_event_control_index(int16_t index) {
    int16_t delivered = delivered_index;
    delivered_index = -1;
    return delivered < 0 ? index : delivered;
}

void event_target_retain(VbaEventTarget *target){target->references++;}
void event_target_release(VbaEventTarget *target){if(!--target->references)free(target);}
int32_t events_initialize(VbaObject *owner) {
 if(!owner->type->event_field_count)return 0;
 VbaEventTarget **owned=owner_targets(owner);
 for(uint64_t i=0;i<owner->type->event_field_count;i++) {
  if(owned[i])continue;
  const VbaEventField *field=owner->type->event_fields+i;
  VbaObject **slot=(VbaObject**)((char*)owner+field->offset);
  VbaEventTarget *target=malloc(sizeof(*target));
  if(!target){events_dispose(owner);return 7;}
  *target=(VbaEventTarget){.link={.kind=VBA_EVENT_LINK_TARGET},.references=1,.owner=owner,.slot=slot,.field=field,.control_index=-1};
  owned[i]=target;
 }
 return 0;
}
void events_dispose(VbaObject *owner) {
 if(!owner->type->event_field_count)return;
 VbaEventTarget **owned=owner_targets(owner);
 VbaErrState saved=vbvrt_err_save();
 int32_t cleanup_error[4]={0};void *previous=vbv_invocation_error_push(cleanup_error);
 /* Expire every field before any Unadvise/Release can reenter another sink. */
 for(uint64_t i=0;i<owner->type->event_field_count;i++) {
  VbaEventTarget *target=owned[i];if(!target)continue;
  while(target->forwards)forward_expire(target->forwards);
  event_link_remove(&target->link);
  target->owner=NULL;target->slot=NULL;target->generation++;
  bridge.invalidate(target->connection);
 }
 for(uint64_t i=0;i<owner->type->event_field_count;i++) {
  VbaEventTarget *target=owned[i];if(!target)continue;
  owned[i]=NULL;
  void *connection=target->connection;target->connection=NULL;
  (void)bridge.disconnect(connection);
  event_target_release(target);
 }
 vbvrt_err_restore(saved);
 vbv_invocation_error_pop(previous);
}
int event_target_capture(
    VbaEventTarget *target, uint64_t generation, uint32_t column,
    VbaObject **receiver, VbaEventCall *call
) {
    VbaObject *owner = target->owner;
    if (!owner || target->generation != generation) return 0;
    const VbaEventField *field = target->field;
    if (!column || column > field->handler_count) return 0;
    VbaEventCall handler = field->calls[column - 1];
    if (!handler) return 0;
    vbv_object_retain(owner);
    *receiver = owner;
    *call = handler;
    return 1;
}

_Noreturn void event_unhandled_error(int32_t status) {
    fprintf(stderr, "Unhandled event handler error %d\n", status);
    exit(status > 0 ? status : 1);
}

static void deliver_native(int32_t *frame, VbaEventTarget *target, uint32_t column, void **arguments) {
    VbaObject *receiver = NULL;
    VbaEventCall call = NULL;
    if (!event_target_capture(
        target, target->generation, column, &receiver, &call
    )) return;
    void *saved = vbv_invocation_error_push(frame);
    delivered_index = target->control_index;
    event_scope_enter();
    int32_t status = call(frame, receiver, arguments);
    event_scope_leave();
    vbv_invocation_error_pop(saved);
    if (status) event_unhandled_error(status);
    vbv_object_clear(&receiver);
}

/* Delivers to every subscriber, in connection order, including those connected
   by a callback during the raise. A link is delivered at most once per raise,
   even if a callback reconnects it. A foreign sink's publication failure does
   not stop the raise: the first one is returned after the last subscriber. */
int32_t vbv_raise_event_with_sender(
    void *error, VbaObject *source, uint32_t column,
    VbaComEventSender sender, void **arguments, const VbaLocale *conversion_locale
) {
    if (!source) return 91;
    if (!column) return 5;
    VbaEventLink **list = event_subscribers(source);
    if (!list || !*list) return 0;
    const VbaObjectView *view = vbvrt_object_view(source);
    const VbaObjectType *contract = interface_event_source(view);
    if (view && view->contract->type && !contract) return 459;
    const VbaObjectType *event_type = contract ? contract : vbvrt_object_owner(source)->type;
    vbv_object_retain(source);
    /* Each subscriber starts at the raising call site, so a successful
       subscriber does not lend its provenance to a later failure. */
    int32_t origin[4] = {0};
    if (error) memcpy(origin, error, sizeof(origin));
    int32_t failure[4] = {0};
    int32_t status = 0;
    VbaComEventDelivery delivery = {
        .sender = sender,
        .pending_column = sender ? 0 : column
    };
    EventCursor cursor = {.outer = cursors, .list = list, .next = *list, .serial = ++raise_serial};
    cursors = &cursor;
    while (cursor.next) {
        VbaEventLink *link = cursor.next;
        cursor.next = link->next;
        if (link->delivered == cursor.serial) continue;
        link->delivered = cursor.serial;
        int32_t frame[4];
        memcpy(frame, origin, sizeof(frame));
        if (link->kind != VBA_EVENT_LINK_CONNECTION) {
            VbaEventTarget *target = (VbaEventTarget *)link;
            if (!target->field->source || target->field->source == event_type) {
                deliver_native(frame, target, column, arguments);
            }
            continue;
        }
        if (contract) continue;
        void *saved = vbv_invocation_error_push(frame);
        int32_t published = com_source_fire(
            frame, source, &delivery, arguments, link, conversion_locale
        );
        vbv_invocation_error_pop(saved);
        if (published && !status) {
            status = published;
            memcpy(failure, frame, sizeof(failure));
        }
    }
    cursors = cursor.outer;
    if (status && error) memcpy(error, failure, sizeof(failure));
    vbv_object_clear(&source);
    return status;
}

int32_t vbv_raise_event(
    void *error, VbaObject *source, uint32_t column,
    void **arguments, const VbaLocale *conversion_locale
) {
    return vbv_raise_event_with_sender(error, source, column, NULL, arguments, conversion_locale);
}

static int imported_source(const VbaEventTarget *target) {
    const VbaObjectType *type = target->field->source;
    return bridge.type == default_bridge.type && type && type->reference && type->com_events;
}

/* Attaches target to source: links a native source, connects a foreign one. */
static int32_t event_attach(VbaEventTarget *target, VbaObject *source, uint64_t generation) {
    if (!source) return 0;
    if (imported_source(target) || bridge.type(source)) {
        return bridge.connect(target, source, generation);
    }
    VbaEventLink **subscribers = event_subscribers(source);
    if (subscribers) event_link_append(subscribers, &target->link);
    return 0;
}

static int event_current(const VbaEventTarget *target, uint64_t generation) {
    return target->owner && target->generation == generation;
}

int32_t vbv_events_store_field(VbaObject *owner, uint64_t field, VbaObject *value) {
    if (!owner) return 91;
    if (field >= owner->type->event_field_count) return 5;
    VbaObject **slot = (VbaObject **)((char *)owner + owner->type->event_fields[field].offset);
    VbaEventTarget *target = owner_targets(owner)[field];
    /* Disposal expires all targets before foreign cleanup. A reentrant store
       into an expired owner remains a plain field write and cannot reconnect. */
    if (!target || !target->owner) return vbv_object_store(slot, value);
    if (value) {
        if (imported_source(target)) {
            int32_t status = com_event_check_apartment();
            if (status) return status;
        } else {
            const VbaObjectView *view = vbvrt_object_view(value);
            VbaObject *source = vbvrt_object_owner(value);
            const VbaObjectType *type = interface_event_source(view);
            if (!type) type = bridge.type(source);
            if (!type && vbvrt_object_native(source)) type = source->type;
            if (target->field->source && type != target->field->source) return 459;
        }
    }
    /* VB's order (event-boundary probes B1-B7, A5-A7): detach the old source,
       ignoring a failed Unadvise; attach the new one; only then commit the
       field and release the old source. Every store reconnects, even to the
       same source. Callbacks during detach and attach see the old field. A
       failed attach reattaches the old source and keeps it. A reentrant store
       supersedes this one: it wins, and this store neither commits nor
       restores. The target resource and receiver survive arbitrary reentry. */
    event_target_retain(target);
    vbv_object_retain(owner);
    vbv_object_retain(value);
    uint64_t generation = ++target->generation;
    void *connection = target->connection;
    target->connection = NULL;
    event_link_remove(&target->link);
    VbaErrState before = vbvrt_err_save();
    (void)bridge.disconnect(connection);
    vbvrt_err_restore(before);
    int32_t status = 0;
    if (event_current(target, generation)) {
        status = event_attach(target, value, generation);
        if (!event_current(target, generation)) {
            status = 0;
            vbvrt_err_restore(before);
        } else if (status) {
            VbaErrState failure = vbvrt_err_save();
            (void)event_attach(target, *slot, generation);
            vbvrt_err_restore(failure);
        } else {
            vbv_object_retain(value);
            VbaObject *old = *slot;
            *slot = value;
            vbv_object_clear(&old);
        }
    }
    vbv_object_clear(&value);
    vbv_object_clear(&owner);
    event_target_release(target);
    return status;
}
