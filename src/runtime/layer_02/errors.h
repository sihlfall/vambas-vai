#ifndef VBA_ERRORS_H
#define VBA_ERRORS_H
#include "variant.h"
/* Per-runtime Err state, independent of activation-local On Error policy.
   Source literals passed to capture are compiler-owned immutable values. */
void vbv_err_clear(void);
void vbv_err_reset(void); /* Project/test boundary, including raised-number history. */
void vbv_err_capture(int32_t code,const VbaString *source);
void vbv_err_raise_failure(int32_t code,const VbaString *source);
int32_t vbv_err_raise(
    const VbaVariant *number_value, const VbaVariant *source, const VbaVariant *description,
    const VbaVariant *help_file, const VbaVariant *help_context, const VbaString *origin,
    const VbaLocale *conversion_locale
);
int32_t vbv_err_get(void *out,int32_t property);
int32_t vbv_err_set(int32_t property,const VbaVariant *value, const VbaLocale *conversion_locale);
int32_t vbv_error_text(
    void *out, const VbaVariant *number, int32_t dollar, const VbaLocale *conversion_locale
);
int32_t vbv_error_value(
    VbaString *out, int64_t integral, double floating, int32_t tag,
    const VbaLocale *conversion_locale
);
#endif
