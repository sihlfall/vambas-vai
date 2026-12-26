#ifndef VBA_STDLIB_MATH_H
#define VBA_STDLIB_MATH_H
#include "../layer_02/variant.h"
#include "../layer_02/numeric.h"

typedef enum {
    VBA_MATH_ATN=1, VBA_MATH_COS=2, VBA_MATH_EXP=3, VBA_MATH_LOG=4,
    VBA_MATH_SIN=5, VBA_MATH_SQR=6, VBA_MATH_TAN=7
} VbaMathOperation;

/* Borrowed value snapshot; output commits only on success. Nonfinite input or
   result raises 6; finite underflow, including zero, succeeds. */
int32_t vbv_math_unary(
    double *out, const VbaVariant *source, int32_t operation, const VbaLocale *conversion_locale
);
/* Legacy VB's 24-bit generator. Missing/positive advances, zero reads, negative
   Single bits reseed. Failure preserves output and does not itself change state;
   completed argument/default-member effects remain visible.
   One stream per runtime thread, shared by modules. Reset at project teardown. */
int32_t vbv_rnd(float *out,const VbaVariant *source, const VbaLocale *conversion_locale);
void vbv_rnd_reset(void);
/* Optional Number mixes Double bits into the shared seed, retaining its low
   byte. Missing uses local seconds since midnight as a Single (VB Timer). */
int32_t vbv_randomize(const VbaVariant *source, const VbaLocale *conversion_locale);

#endif
