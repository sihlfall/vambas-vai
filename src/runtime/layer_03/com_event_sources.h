#ifndef VBA_COM_EVENT_SOURCES_H
#define VBA_COM_EVENT_SOURCES_H
#include "events.h"
#include "com_events.h"
#include "com_typeinfo.h"
#ifdef _WIN32
const VbaComEventTable *com_source_events(VbaObject *owner);
VbaObject *com_source_recover(IUnknown *identity,const VbaComEventTable *table);
IDispatch *com_source_dispatch(VbaObject *owner);
HRESULT com_public_export(VbaObject *owner,IDispatch **out);
int32_t com_source_property_changed(VbaObject *owner, const VbaString *name);
LONG com_source_live(void);
#endif
#endif
