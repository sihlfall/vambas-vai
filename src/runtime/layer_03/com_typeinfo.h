#ifndef VBA_LAYER_03_COM_TYPEINFO_H
#define VBA_LAYER_03_COM_TYPEINFO_H
#include "../layer_02/objects.h"
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#include "com_server.h"
/* Explicit, immutable Automation ABI. Names are ASCII-folded compiler member
   names. Every name group must have exactly one ID; accessors share that ID.
   Default and enumerator members retain DISPID_VALUE and DISPID_NEWENUM.
   A zero count uses compiler-assigned IDs (including source attributes).
   A nonzero count supplies a complete per-interface override of ordinary IDs. */
typedef struct {const char *name;DISPID id;} VbaComMemberID;
typedef struct {
 const VbaObjectType *native_type; /* Compiled class or Implements declaration. */
 IID iid; /* Dispatch-only; no custom/dual vtable is inferred. */
 const WCHAR *name;
 uint32_t count;
 const VbaComMemberID *members;
} VbaComInterface;
typedef struct {const WCHAR *name;const VbaComClass *contract;} VbaComCoclass;
typedef struct {
 uint32_t version; /* 1: interfaces; 2: additionally publish coclasses. */
 GUID libid;
 WORD major,minor;
 LCID locale;
 const WCHAR *name;
 uint32_t count;
 const VbaComInterface *interfaces;
 uint32_t class_count;
 const VbaComCoclass *classes;
} VbaComLibrary;

typedef struct VbaComTypeBinding VbaComTypeBinding;
VbaComTypeBinding *com_type_binding(const VbaObjectType *type);
HRESULT com_type_thread(VbaComTypeBinding *binding);
void com_type_retain(VbaComTypeBinding *binding);
void com_type_release(VbaComTypeBinding *binding);
const IID *com_type_iid(VbaComTypeBinding *binding);
const VbaDispatchContract *com_type_contract(VbaComTypeBinding *binding);
HRESULT com_type_info(VbaComTypeBinding *binding,ITypeInfo **out);
DISPID com_group_id(const VbaDispatchContract *contract,VbaComTypeBinding *binding,uint32_t group);
const VbaDispatchGroup *com_dispatch_group(const VbaDispatchContract *contract,VbaComTypeBinding *binding,DISPID id);

typedef struct VbaComLibraryState VbaComLibraryState;
struct VbaComTypeBinding {
 VbaComLibraryState *library;
 const VbaComInterface *contract;
 ITypeInfo *info;
 DISPID *group_ids; /* Optional host override, resolved once at registration. */
 VbaDispatchID *ids;
};
struct VbaComLibraryState {
 VbaComLibraryState *next;
 const VbaComLibrary *contract;
 DWORD thread;
 uint64_t live;
 ITypeLib *info;
 VbaComTypeBinding bindings[];
};
extern VBA_INTERNAL VbaComLibraryState *vba_com_libraries;
#endif

#ifdef _WIN32
/* Call on an initialized STA, before constructing exported instances. Metadata
   stays caller-owned and immutable until unregister. A non-NULL path requests
   an ordinary .tlb file; NULL builds in memory. Nothing is registered in the
   Windows registry. Output owns an SDK ITypeLib reference. Registration is
   transactional; duplicate LIBIDs, IIDs and native types fail. */
HRESULT com_library_register(const VbaComLibrary *contract,const WCHAR *path,ITypeLib **out);
/* Busy while instances retain interfaces from this library. Previously acquired
   SDK type information remains valid after successful unregister. */
HRESULT com_library_unregister(REFGUID libid);
#endif

#endif
