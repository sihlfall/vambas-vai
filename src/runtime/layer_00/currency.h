#ifndef VBA_CURRENCY_H
#define VBA_CURRENCY_H
#include "basic.h"
#include "locale.h"
#include <stdint.h>

/* Exact scaled-integer conversions, rounded once to nearest, ties to even.
   These helpers have no observable effects beyond returning their result. */
double vbv_currency_to_double(int64_t value);
float vbv_currency_to_single(int64_t value);
/* The caller must first check -922337203685477.5 <= value <= 922337203685477.5
   using ordered comparisons, rejecting NaN and infinities as well. */
int64_t vbv_double_to_currency_unchecked(double value);
/* Currency is passed as its raw integer, scaled by 10000. The ordinary
   Currency-to-LongLong conversion rounds exactly, ties to even, and cannot
   overflow. The reverse conversion checks the exact product; overflow returns
   error 6 with value zero. These helpers do not reproduce VBA's unchecked
   LongLong-to-Currency multiplication. */
__attribute__((const))
int64_t vbv_currency_to_longlong(int64_t value);
/* Round the raw Currency integer to 0..28 decimal places, ties to even,
   then rescale with overflow checking. Four or more places preserve value.
   This is the integer quotient/remainder path used by typed Round. */
__attribute__((swiftcall, const))
struct ExpectedInt64 vbvrt_currency_round(int64_t value, int digits);
__attribute__((swiftcall, const))
struct ExpectedInt64 vbvrt_longlong_to_currency(int64_t value);
/* VBA's own conversion multiplies modulo 2^64, without an overflow error. */
__attribute__((const))
int64_t vbv_longlong_to_currency_unchecked(int64_t value);
/* Reproduce the Windows x64 OleAut32 bugs observed in the 2026-12-08 probes:
   VarI8FromCy's high-word-dependent rounding and VarCyFromI8's rejection of
   the otherwise valid endpoints +/-922337203685477. Implemented portably;
   callers select these only where the operation uses Automation coercion. */
__attribute__((const))
int64_t vbvrt_currency_to_longlong_oleaut32(int64_t value);
__attribute__((swiftcall, const))
struct ExpectedInt64 vbvrt_longlong_to_currency_oleaut32(int64_t value);
/* Parse the portable numeric text profile without allocating. Failure leaves
   the destination unchanged, including when the source is out of range. */
int32_t vbv_currency_from_text(
    int64_t *out, const uint16_t *text, uint32_t length,
    const VbaLocale *locale
);
/* Align the payload explicitly so swiftcall returns { i32, i64 } in registers
   on both 32- and 64-bit Linux/Windows targets. This is a compiler/runtime ABI. */
struct OptionalI64 {
    int has_value;
    _Alignas(8) int64_t value;
};

inline struct ExpectedInt64 vbvrt_currency_add(int64_t a, int64_t b) {
    if ((b > 0 && a > INT64_MAX - b) ||
        (b < 0 && a < INT64_MIN - b)) {
        return (struct ExpectedInt64){ .err_code = VBA_ERR_CODE_OVERFLOW };
    }
    return (struct ExpectedInt64){ .value = a + b };
}

inline struct ExpectedInt64 vbvrt_currency_subtract(int64_t a, int64_t b) {
    if ((b > 0 && a < INT64_MIN + b) ||
        (b < 0 && a > INT64_MAX + b)) {
        return (struct ExpectedInt64){ .err_code = VBA_ERR_CODE_OVERFLOW };
    }
    return (struct ExpectedInt64){ .value = a - b };
}

/* Check the exact product's range before ties-to-even rounding. The helper is
   pure; callers raise error 6 when has_value is zero. */
__attribute__((swiftcall, const))
struct OptionalI64 vbv_currency_multiply(int64_t a, int64_t b);
#endif
