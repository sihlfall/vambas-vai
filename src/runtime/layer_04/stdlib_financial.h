#ifndef VBA_STDLIB_FINANCIAL_H
#define VBA_STDLIB_FINANCIAL_H
#include "../layer_02/variant.h"
#include "../layer_02/arrays.h"

/* Required arguments are prepared Double values. DDB borrows a Factor snapshot;
   Missing supplies 2, other values Let-coerce to Double. Outputs commit only on
   success. Domain errors raise 5, nonfinite/overflow raises 6. */
int32_t vbv_sln(double *out,double cost,double salvage,double life);
int32_t vbv_syd(double *out,double cost,double salvage,double life,double period);
int32_t vbv_ddb(
    double *out, double cost, double salvage, double life, double period, const VbaVariant *factor,
    const VbaLocale *conversion_locale
);

/* Options are borrowed Variant snapshots. Missing supplies zero; PV/FV Let-coerce
   to Double and Due to Integer, with nonzero Due selecting beginning payments.
   Option conversion precedes numeric validation. Zero formula divisors raise 11.
   All helpers leave outputs unchanged on failure. */
int32_t vbv_fv(
    double *out, double rate, double nper, double pmt, const VbaVariant *pv, const VbaVariant *due,
    const VbaLocale *conversion_locale
);
int32_t vbv_pv(
    double *out, double rate, double nper, double pmt, const VbaVariant *fv, const VbaVariant *due,
    const VbaLocale *conversion_locale
);
int32_t vbv_pmt(
    double *out, double rate, double nper, double pv, const VbaVariant *fv, const VbaVariant *due,
    const VbaLocale *conversion_locale
);
int32_t vbv_nper(
    double *out, double rate, double pmt, double pv, const VbaVariant *fv, const VbaVariant *due,
    const VbaLocale *conversion_locale
);
int32_t vbv_ipmt(
    double *out, double rate, double per, double nper, double pv, const VbaVariant *fv,
    const VbaVariant *due, const VbaLocale *conversion_locale
);
int32_t vbv_ppmt(
    double *out, double rate, double per, double nper, double pv, const VbaVariant *fv,
    const VbaVariant *due, const VbaLocale *conversion_locale
);

/* Iteration starts at Guess (Missing=0.1); bounded to 20 evaluations, with
   domain/nonconvergence errors 5. Cash flows borrow ByRef Double() descriptor
   slots, see later argument mutations, and are locked only while computing. */
int32_t vbv_rate(
    double *out, double nper, double pmt, double pv, const VbaVariant *fv, const VbaVariant *due,
    const VbaVariant *guess, const VbaLocale *conversion_locale
);
/* Explicit-tag entry points keep declaration facts out of descriptor recovery. */
int32_t vbv_npv_with_tag(double *out,double rate,VbaArray *const *values,uint16_t tag);
int32_t vbv_irr_with_tag(
    double *out, VbaArray *const *values, uint16_t tag, const VbaVariant *guess,
    const VbaLocale *conversion_locale
);
int32_t vbv_mirr_with_tag(double *out,VbaArray *const *values,uint16_t tag,double finance_rate,double reinvest_rate);
#endif
