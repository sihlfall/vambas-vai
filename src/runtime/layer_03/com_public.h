#ifndef VBA_LAYER_03_COM_PUBLIC_H
#define VBA_LAYER_03_COM_PUBLIC_H
#include "../layer_02/external.h"

#include "../layer_02/marshal_new.h"
#include "../layer_02/objects.h"
#include "com_call.h"

/* Native PUBLIC dispatch and shared error/result operations. Compiled classes
   expose their generated PUBLIC entries through the names/invoke functions;
   runtime-owned providers use the builtin names/invoke functions. The generated
   entries prepare declared formals with com_receive.h and call their members.
   Foreign references remain borrowed,
   and ownership/error publication retain the existing call-boundary rules. */

/* The outer loop's record of one call, passed to the entry as its context.
   The outer loop fills exception (EXCEPINFO *, NULL when the caller passed
   none) and iid (the interface a published IErrorInfo names), and owns
   published (IErrorInfo *) after the entry returns. */
typedef struct {
    void *exception;
    const void *iid;
    void *published;
    int32_t result;
    int32_t entered;
} VbaComPublicCall;

/* After the member call, on every path that called it: marks the member as
   entered, so that a later failure (publication, result export) does not name
   an argument. A nonzero VBA status is recorded before any cleanup can
   reenter native code: into the caller's EXCEPINFO when there is one,
   otherwise as an IErrorInfo snapshot for the outer loop to publish. result
   becomes DISP_E_EXCEPTION, as VBA returns with and without pExcepInfo, or the
   HRESULT of a failed snapshot. The entry still publishes ByRef temporaries
   afterwards: VBA commits writes made before the error. Other hosts record
   DISP_E_EXCEPTION without details. */
void vbv_com_public_member_status(VbaComPublicCall *call, int32_t status);

/* Move an owned result into the caller's pVarResult, consuming owned (left
   Empty). The previous contents of out are overwritten without being cleared,
   as VBA does: the caller's VARIANT is output storage. The value is not
   checked or copied; objects keep their pointers (native objects are
   COM-compatible IDispatch implementations). An entry that wants another
   object pointer exports it first. */
void vbv_marshal_result_publish(VbaVariant *out, VbaVariant *owned);

/* Native and foreign PUBLIC dispatch share the generated entry ABI. */
#ifdef _WIN32
#include "com_typeinfo.h"
/* Shared header placement; storage is zero-initialized by the caller.
   paramarray is its one-based formal index, or zero. Extras follow all formal
   slots. setter is 1 for a put value, 0 for PUBLIC reads/methods, -1 for event
   callbacks (which reject DISPID_PROPERTYPUT). bad is optional for name errors. */
HRESULT com_place_arguments(
    VARIANT **arguments, UINT *source, const DISPPARAMS *params,
    uint32_t formals, int paramarray, int setter, UINT *bad
);
HRESULT com_public_names(
    VbaObject *owner, VbaComTypeBinding *binding, REFIID iid,
    LPOLESTR *names, UINT count, LCID locale, DISPID *out
);
HRESULT com_public_invoke(
    VbaObject *owner, VbaComTypeBinding *binding, DISPID member, REFIID iid,
    LCID locale, WORD flags, DISPPARAMS *params, VARIANT *result,
    EXCEPINFO *exception, UINT *bad, const VbaLocale *conversion_locale
);
#else
typedef struct VbaComPublicParameters {
    VbaVariant *rgvarg;
    int32_t *rgdispidNamedArgs;
    uint32_t cArgs, cNamedArgs;
} VbaComPublicParameters;
int32_t com_public_names(
    VbaObject *owner, void *binding, const uint8_t *iid,
    uint16_t **names, uint32_t count, uint32_t locale, int32_t *out
);
int32_t com_public_invoke(
    VbaObject *owner, void *binding, int32_t member, const uint8_t *iid,
    uint32_t locale, uint16_t flags, VbaComPublicParameters *params,
    VbaVariant *result, VbaComCallException *exception, uint32_t *bad,
    const VbaLocale *conversion_locale
);
#endif
int32_t com_builtin_names(
    VbaObject *object, const void *iid, uint16_t **names, uint32_t count,
    uint32_t locale, int32_t *ids
);
int32_t com_builtin_invoke(
    VbaObject *object, int32_t member, const void *iid, uint32_t locale,
    uint16_t flags, void *params, void *result, void *exception, uint32_t *bad,
    const VbaLocale *conversion_locale
);

/* The ParamArray of a public entry: a fresh zero-based Variant array of the
   count incoming headers in declaration order (bounds 0..-1 for none). As in
   VBA, a reference is borrowed: the element is the incoming VT_BYREF header,
   so the member's writes reach the caller's referent, one level deep. Any
   other value is an independent copy through vbv_marshal_variant_import,
   without content checks; VT_ERROR DISP_E_PARAMNOTFOUND stays a missing
   value. A NULL reference is a type mismatch (VBA faults on it). On failure
   index names the rejected header and out is untouched. Destroying the array
   clears the copies and leaves borrowed referents alone. Value copies need
   Windows; other hosts return E_NOTIMPL for them. */
int32_t vbv_marshal_paramarray_pack(
    VbaArray **out, VbaVariant *const *extras, uint32_t count, uint32_t *index
);

#endif
