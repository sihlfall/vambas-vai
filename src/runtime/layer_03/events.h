#ifndef VBA_EVENTS_H
#define VBA_EVENTS_H
#include "../layer_02/external.h"

/* VB permits temporary form drawing resources within a delivered event, even
   when the event belongs to a different form. Nested events share that scope. */
typedef struct VbaEventCleanup {
    struct VbaEventCleanup *next;
    void (*release)(void *context);
    void *context;
} VbaEventCleanup;

void event_scope_enter(void);
void event_scope_leave(void);
int event_scope_active(void);
void event_scope_add_cleanup(VbaEventCleanup *cleanup, void (*release)(void *), void *context);

/* One node of a native source's subscriber list: a WithEvents target or, on
   Windows, a foreign sink connected to the source's connection point. Both
   kinds share one list, so a raise delivers them in connection order.
   Appending assigns the next global order, so the list stays sorted and the
   newest link is last. next ends at NULL; the first link's previous names the
   last link, so appending needs no tail field in the source. list names the
   source's head while linked and is NULL otherwise. delivered holds the
   serial of the last raise that delivered to this link. */
typedef struct VbaEventLink {
    struct VbaEventLink *next;
    struct VbaEventLink *previous;
    struct VbaEventLink **list;
    uint64_t order;
    uint64_t delivered;
    uint32_t kind;
} VbaEventLink;
enum { VBA_EVENT_LINK_TARGET = 1, VBA_EVENT_LINK_CONNECTION = 2 };
/* One separately retained forwarder per WithEvents slot, indexed by trailing
   owner storage. Native sources link these resources without retaining them or
   their receivers. A COM sink can retain an expired resource after disconnect.
   Direct and late-bound stores supply the owner and event-field index;
   ordinary object stores never search for event storage. Source links expire
   before foreign cleanup. There is no process-wide target registry. */
typedef struct VbaEventTarget {
 VbaEventLink link; /* First member: a linked target is found from its link. */
 uint64_t references,generation;
 VbaObject *owner;
 VbaObject **slot;
 const VbaEventField *field;
 void *connection;
 /* Additional sources that use this field's handlers, and the array index that
    each of them reports. The field's own target has no index (-1). */
 struct VbaEventTarget *forwards, **forward_slot;
 int16_t control_index;
} VbaEventTarget;
/* The subscriber head of a native event source, or NULL for any other object. */
VbaEventLink **event_subscribers(VbaObject *source);
void event_link_append(VbaEventLink **list,VbaEventLink *link);
/* Unlinks link if it is linked. A raise positioned on it moves to its successor. */
void event_link_remove(VbaEventLink *link);
/* An unhandled error in an event handler ends the program, as in VB6 and VBA:
   it never reaches the procedure that raised the event. */
_Noreturn void event_unhandled_error(int32_t status);
int32_t events_initialize(VbaObject *owner);
void events_dispose(VbaObject *owner);
/* field indexes the owner's immutable event_fields and dense target array.
   An imported field takes the selected view for its declared IID. */
int32_t vbv_events_store_field(VbaObject *owner,uint64_t field,VbaObject *value);
void event_target_retain(VbaEventTarget *target);
void event_target_release(VbaEventTarget *target);
/* Connects source to the handlers of the WithEvents field of owner that holds
   prototype. Handlers receive index as their control array index. *out stays
   NULL if no field holds prototype. The caller keeps source alive until it
   disconnects. Disposal of owner expires the connection. */
int32_t event_forward_connect(
    VbaEventTarget **out, VbaObject *owner, VbaObject *prototype, VbaObject *source, int16_t index
);
void event_forward_disconnect(VbaEventTarget *target);
/* Called first by a handler thunk of an indexed field: the index of the source
   that raised the event, or index for the source in the field itself. */
int16_t vbv_event_control_index(int16_t index);
/* Captures an owned receiver and its checked handler by source column.
   The caller must release the receiver even if argument conversion fails. */
int event_target_capture(
    VbaEventTarget *target, uint64_t generation, uint32_t column,
    VbaObject **receiver, VbaEventCall *call
);
/* Foreign event-source bridge. WithEvents storage and object identity reach
   foreign sources only through the installed bridge: type returns the native
   contract type of an imported source (NULL for anything else), connect
   attaches a target and stores its connection, invalidate stops delivery and
   disconnect releases a connection. The default is the COM bridge on Windows
   and an inert bridge elsewhere. */
const VbaEventBridge *event_default_bridge(void);
/* The installed bridge, never NULL. */
const VbaEventBridge *event_bridge(void);
/* The runtime copies this interface; every callback is required (5 otherwise).
   NULL restores the default. Process-wide and unsynchronized: change it only
   while no WithEvents field holds a foreign source. */
int32_t event_set_bridge(const VbaEventBridge *bridge);
/* Default bridge implementations; Linux supplies inert ones with no COM services. */
const VbaObjectType *com_event_type(VbaObject *object);
const void *com_event_identity(VbaObject *object);
int com_event_same_contract(VbaObject *a,VbaObject *b);
int32_t com_event_connect(VbaEventTarget *target,VbaObject *source,uint64_t generation);
void com_event_invalidate(void *connection);
int32_t com_event_disconnect(void *connection);
int32_t com_event_check_apartment(void);
int32_t com_source_allocation(const VbaObjectType *type,uint64_t *extra);
void com_source_initialize(VbaObject *owner);
void com_source_dispose(VbaObject *owner);
const void *com_source_identity(VbaObject *owner);
/* QueryInterface for interfaces other than IUnknown/IDispatch on a native
   object: its embedded COM views on Windows. Returns an HRESULT. */
int32_t com_source_query(VbaObject *owner,const void *iid,void **out);
/* Borrowed IDispatch-compatible target for a native object's Automation calls:
   its public dispatch view, or the foreign object behind an import wrapper.
   Returns S_OK, E_NOTIMPL when the object publishes no members, or a failure. */
int32_t com_object_delegate(VbaObject *object,void **out);
int32_t com_event_query(VbaObject *object, const void *iid, void **out);
/* One sender per raise. A pending column supplies an index into the source's
   COM event descriptors when the raise reaches its first foreign sink. */
typedef struct {
    VbaComEventSender sender;
    uint32_t pending_column;
} VbaComEventDelivery;
int32_t com_source_fire(
    void *error, VbaObject *owner, VbaComEventDelivery *delivery, void **arguments,
    VbaEventLink *link, const VbaLocale *conversion_locale
);
#endif
