#ifndef VBA_LAYER_03_COM_CALL_H
#define VBA_LAYER_03_COM_CALL_H
#include "../layer_02/external.h"

#include "../layer_02/marshal_new.h"
#include "../layer_02/objects.h"
#include "com_send.h"
#include "../layer_02/internal.h"
#include "../layer_02/declare.h"
#include <string.h>

/* CALL leaves for compiler-built foreign calls (COM_CALL_SEMANTIC_IR_PLAN.md,
   step 0). No leaf takes formal metadata, native argument tags or an adapter.
   IR chooses receiver routing, QI, flags, argument order, put DISPIDs, borrowed
   headers, publication and result assignment. These operations do not invoke
   the old CALL binder or its Automation admission checks.

   Foreign calls preserve native Err, invocation provenance and LastDllError;
   failure publication deliberately changes Err. None reads/clears IErrorInfo,
   queries ISupportErrorInfo or calls a deferred EXCEPINFO fill-in. Foreign
   operations return HRESULTs; error publication returns a VBA status. */

/* Portable EXCEPINFO layout. Fresh call storage, owned by the caller after
   Invoke even when it fails. deferred is retained only as an ABI field. */
typedef struct VbaComCallException {
    uint16_t code, reserved;
    VbaString source, description, help_file;
    uint32_t help_context;
    void *reserved_pointer;
    void *deferred;
    int32_t status;
} VbaComCallException;

/* Project-known native error resources. help_file may be a host-supplied full
   resource path; NULL uses the portable name VbLR6.chm. Neither the captured
   Excel installation path nor its project name is baked into the runtime.
   These are immutable project-lifetime strings. The compiler can emit one
   constant binding; there is no startup initialization or path discovery.
   They are consulted only when publishing an error. */
typedef struct {
    VbaString source, help_file;
} VbaComCallOrigin;

/* A compiler-selected interface (IDispatch, a referenced dispinterface or
   IEnumVARIANT). The caller pins the non-NULL source. Success produces one
   owned reference; failure leaves out untouched. HRESULTs, including
   E_NOINTERFACE, are returned unchanged. Receiver Nothing checks and the
   boundary-specific meaning of a failed query belong to IR. */
typedef struct {
    VbaBorrowedVariantHeader *arguments;
    const int32_t *named;
    uint32_t count, named_count;
} VbaComCallParameters;

int32_t vbv_marshal_call_query(void **out, void *source, const uint8_t *iid);
void vbv_marshal_call_retain(VbaObject *view);

/* Acquire an owned copy of the stored dispatch pointer. A private event
   import wrapper supplies the interface for the declared IID. */
int32_t vbv_marshal_call_declared(void **out, VbaObject *source, const uint8_t *iid);

/* One GetIDsOfNames call, IID_NULL and LCID 1033, without folding, caching or
   GetTypeInfo. names[0] is the member; the rest are source-ordered named
   arguments. The caller supplies NUL-terminated UTF-16 names and initializes
   ids to DISPID_UNKNOWN. Partial ids on failure are the server's outputs. */
int32_t vbv_marshal_call_names(
    void *dispatch, const uint16_t *const *names, uint32_t count, int32_t *ids
);

/* One Invoke with IID_NULL and LCID 1033. Headers and named DISPIDs are already
   in SDK order (put value, named arguments, reversed positionals), borrowed
   without inspection or copying. result is fresh scratch storage, NULL when
   unused. exception is always present and fresh; bad is NULL for CallByName
   and points to caller storage for ordinary CALL. Outputs are initialized
   Empty/zero before entry and remain owned on failure too. No publication or
   result assignment is performed. Positive HRESULTs stay positive. */
int32_t vbv_marshal_call_invoke(
    void *dispatch, int32_t member, uint16_t flags,
    VbaBorrowedVariantHeader *arguments, uint32_t count, const int32_t *named,
    uint32_t named_count, VbaVariant *result, VbaComCallException *exception,
    uint32_t *bad, const VbaLocale *conversion_locale
);

/* Probe-derived HRESULT mapping, without ambient effects. Success and
   0x800A0000 map to zero; FACILITY_CONTROL errors use their low word; unmapped
   failures keep the signed HRESULT. Name resolution distinguishes an unknown
   member (ids[0] == -1, 438) from an unknown parameter (448). */
int32_t marshal_call_status(int32_t hresult);
int32_t marshal_call_name_status(int32_t hresult, int32_t member);

/* Publish a failed GetIDsOfNames using that member/parameter distinction.
   No Invoke, GetTypeInfo or EXCEPINFO. Success leaves Err unchanged. */
int32_t vbv_marshal_call_name_failure(
    int32_t hresult, int32_t member, const VbaComCallOrigin *origin
);

/* Publish a failed Invoke into Err. Only DISP_E_EXCEPTION uses EXCEPINFO:
   nonzero scode wins over wCode; neither discards the strings and gives 440.
   A deferred exception supplies no details and gives 440 with native texts; its callback is not
   invoked. Missing fields use native error texts and the compiler-supplied
   origin. Native texts use HelpContext 1000000 + the error number (440 for
   an unmapped HRESULT). An unmapped number without a supplied description,
   including an exception scode, first requests GetTypeInfo(0, 1033). The
   returned interface is released without reading metadata. target may be NULL for non-Invoke errors.
   Success leaves Err unchanged. Snapshot allocation failure records/returns 7.
   The exception remains owned and unchanged for explicit cleanup. */
int32_t vbv_marshal_call_failure(
    void *target, int32_t hresult, const VbaComCallException *exception,
    const VbaComCallOrigin *origin
);

/* Consume an owned Invoke result into fresh native Variant storage, using the
   same raw transfer as PUBLIC result publication. No dereferencing, copying,
   integer normalization, interface conversion or content admission. VT_BYREF
   headers stay references to the server's storage, including nested headers,
   as measured and decided in the CALL plan. Only header-private reserved bytes
   are zeroed (DECIMAL keeps its full layout). This leaf is portable.

   The compiler composes assignment separately: VT_UNKNOWN is 13 for Let and
   424 for Set, UI4-to-Long wraps, Object Let evaluates a DISPATCH's default
   member, and typed arrays/Objects retain their declaration checks. RECEIVE
   imports/scalar-source normalization must not replace these CALL rules. */
void vbv_marshal_call_result_take(VbaVariant *out, VbaVariant *owned);

/* Raw Invoke-result cleanup, including failed-call outputs. A directly owned
   array with root locks returns DISP_E_ARRAYISLOCKED and stays owned. Otherwise
   detach/consume before calling VariantClear, returning its HRESULT without
   resurrecting a partially cleared payload. Exception cleanup consumes its
   strings and zeros it, without deferred fill-in. Both are idempotent on empty
   storage and preserve native error state. */
int32_t vbv_marshal_call_result_clear(VbaVariant *owned);
void vbv_marshal_call_exception_clear(VbaComCallException *exception);

int32_t vbv_marshal_call_variant_slot_ref(VbaVariantSlotRef *out, VbaVariant *slot);

int32_t com_call_dynamic(
    VbaVariant *out, VbaObject *object, const char *member, int32_t flags,
    int32_t count, const VbaInvokeArg *actual, int32_t argument_error,
    const VbaLocale *conversion_locale
);
int32_t com_default_value(
    VbaVariant *out, VbaObject *object, int32_t *found, const VbaLocale *conversion_locale
);

/* Borrowed only while Invoke runs. Runtime-owned assertion providers may
   report the caller's source location without changing its isolated error frame. */
const void *marshal_call_site(void);

/* Shared call scope for COM operations. */
typedef struct {
    VbaErrState saved;
    int32_t error[4];
    void *previous;
    int32_t dll_error;
} VbaComCallGuard;

static inline void com_call_enter(VbaComCallGuard *guard) {
    guard->dll_error = vbvrt_declare_last_error();
    guard->saved = vbvrt_err_save();
    memset(guard->error, 0, sizeof(guard->error));
    guard->previous = vbv_invocation_error_push(guard->error);
}

static inline void com_call_leave(const VbaComCallGuard *guard) {
    vbvrt_err_restore(guard->saved);
    vbv_invocation_error_pop(guard->previous);
    vbvrt_declare_error_restore(guard->dll_error);
}

/* What a call site applies to its captured receiver. */
enum {
    VBA_CALL_MEMBER,
    VBA_CALL_DEFAULT,
    VBA_CALL_INDEX
};
/* Extract the pinned receiver without copying its payload. A captured array
   returns NULL unless the call site names a member. A value that is neither an
   array nor an object raises 13 for an index and 424 otherwise. */
int32_t vbv_marshal_call_object(
    void **out, const VbaInvocationCapture *source, int32_t application
);

/* A captured array's default application. Headers are in SDK order;
   this dynamic indexing branch never resolves a member or invokes a binder. */
int32_t vbv_marshal_call_array(
    VbaVariant *result, const VbaInvocationCapture *receiver, uint16_t flags,
    const VbaBorrowedVariantHeader *arguments, uint32_t count,
    const VbaLocale *conversion_locale
);

/* Explicit language-result operations, separate from raw transfer. Let
   consumes owned on success or failure; BYREF headers remain references. */
/* Follows at most levels default members, or with 0 all of them. */
int32_t vbv_marshal_call_let(
    VbaVariant *out, VbaVariant *owned, int32_t levels,
    const VbaComCallOrigin *origin, const VbaLocale *conversion_locale
);
int32_t vbv_marshal_call_scalar_source(VbaBorrowedVariantHeader *out, const VbaVariant *source, uint16_t destination);
int32_t vbv_marshal_call_set(VbaObject **out, const VbaVariant *source);
int32_t vbv_marshal_call_argument(
    VbaVariant *out, const VbaVariant *source, uint16_t tag, const VbaLocale *locale
);

#endif
