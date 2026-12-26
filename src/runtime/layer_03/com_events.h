#ifndef VBA_COM_EVENTS_H
#define VBA_COM_EVENTS_H
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#endif
#include "../layer_02/objects.h"
#include "../layer_02/marshal.h"
#ifdef _WIN32
#include <windows.h>
#include <ocidl.h>
/* Compiler-owned immutable event ABI. The compiler selects the outgoing IID
   and DISPIDs. Argument marshalling lives entirely in the synthesized sender
   and receiver procedures; the tables carry no parameter descriptions.
   The DISPID index identifies both the event descriptor and the corresponding
   column in the target's handler row. */
typedef void (*VbaComEventInvoke)(void *context, void **arguments);
/* Synthesized RECEIVE procedure. arguments holds count borrowed incoming
   headers in declaration order; the sink resolves positional and named COM
   arguments. Before the handler runs, bad names the declaration index of the
   argument being prepared. */
typedef int32_t (*VbaComEventReceiver)(
    void *context, VbaComEventInvoke invoke, VARIANT *const *arguments,
    uint32_t *bad, const VbaLocale *conversion_locale
);
typedef struct {
    DISPID dispid;
    uint32_t count;
    VbaComEventSender sender;
    VbaComEventReceiver receiver;
} VbaComPreparedEvent;
typedef struct {
    DISPID dispid;
    uint32_t index;
} VbaComEventIndex;
typedef struct VbaComEventTable {
    uint32_t version;
    const VbaObjectType *native_type;
    IID source_iid;
    uint32_t count;
    const VbaComPreparedEvent *events; /* In source column order. */
    const VbaComEventIndex *dispatch; /* Sorted by signed DISPID. */
} VbaComEventTable;
_Static_assert(
    sizeof(VbaComPreparedEvent) == VBA_ABI_LAYOUT(24, 16, 16) &&
    sizeof(VbaComEventTable) == VBA_ABI_LAYOUT(56, 36, 36),
    "COM event metadata layout"
);
/* Register before construction. Registration owns no instance; new instances
   embed public views. Both entry points require compiler event metadata and an
   initialized owner STA. Import acquires canonical IUnknown ownership and
   leaves fresh output storage untouched on failure. Imported reference types
   also support ordinary member calls. */
HRESULT com_event_register_compiled(const VbaObjectType *type);
HRESULT com_event_import_compiled(VbaObject **out,IUnknown *source,const VbaObjectType *type);
HRESULT com_event_unregister_source(const VbaObjectType *type);
/* Returns an owned public interface for a registered, constructed native object. */
HRESULT com_event_export_source(VbaObject *owner,IConnectionPointContainer **out);
#endif
#endif
