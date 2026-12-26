#ifndef VBA_LAYER_03_COM_SERVER_H
#define VBA_LAYER_03_COM_SERVER_H
#include "../layer_02/objects.h"
#ifdef _WIN32
#include <windows.h>
#include <unknwn.h>
typedef struct {
 uint32_t version; /* 1. Immutable until the last factory reference is released. */
 CLSID clsid;
 const VbaObjectType *native_type;
} VbaComClass;
#endif

#ifdef _WIN32
/* STA-only, nonaggregating factories. DLL hosts can delegate DllGetClassObject
   and DllCanUnloadNow to these functions. No registry writes occur. */
HRESULT com_server_get_class_object(const VbaComClass *classes,size_t count,REFCLSID clsid,REFIID iid,void **out);
HRESULT com_server_can_unload(void);
/* Publish a running class object with CoRegisterClassObject; revoke on its STA.
   The host supplies its message loop and deployment/ProgID registration. */
HRESULT com_server_register(const VbaComClass *contract,DWORD *cookie);
HRESULT com_server_revoke(DWORD cookie);
#endif

#endif
