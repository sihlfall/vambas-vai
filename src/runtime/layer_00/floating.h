#ifndef VBA_FLOATING_H
#define VBA_FLOATING_H
#include "basic.h"
#include <math.h>
#include <string.h>

/* Round to 0..28 decimal places using the existing scaled binary64 path.
   Invalid digits return 5; nonfinite inputs return 6. Preserve signed zero.
   A scaled magnitude >= 2^52 (including scaling overflow) keeps the input. */
__attribute__((swiftcall, const))
struct ExpectedDouble vbvrt_double_round(double value, int digits);

static inline double vbvrt_round_to_even(double d) {
    /* Round to nearest, ties to even, independent of ambient C fenv. */
    double floor_d = floor(d), fraction = d - floor_d;
    return fraction < 0.5 ?
        floor_d
    : fraction > 0.5 ?
        floor_d + 1
    : fmod(floor_d, 2) == 0 ?
        floor_d
    :
        floor_d + 1;
}

inline uint64_t vbvrt_double_bits(double n) {
    uint64_t bits;
    memcpy(&bits, &n, sizeof(bits));
    return bits;
}

inline uint32_t vbvrt_single_bits(float n) {
    uint32_t bits;
    memcpy(&bits, &n, sizeof(bits));
    return bits;
}

inline int vbvrt_double_signaling(double n) {
    uint64_t bits = vbvrt_double_bits(n);
    return (bits & UINT64_C(0x7ff8000000000000)) == UINT64_C(0x7ff0000000000000) &&
        (bits & UINT64_C(0x0007ffffffffffff)) != 0;
}

inline int vbvrt_single_signaling(float n) {
    uint32_t bits = vbvrt_single_bits(n);
    return (bits & UINT32_C(0x7fc00000)) == UINT32_C(0x7f800000) &&
        (bits & UINT32_C(0x003fffff)) != 0;
}

/* The host capture distinguishes the default negative indefinite payload from
   other negative quiet NaNs. A Single is widened before String conversion. */
inline const char *vbvrt_nonfinite_text(uint64_t bits) {
    uint64_t magnitude = bits & UINT64_C(0x7fffffffffffffff);
    if (magnitude == UINT64_C(0x7ff0000000000000)) {
        return bits >> 63 ? "-inf" : "inf";
    }
    if (!(bits & UINT64_C(0x0008000000000000))) {
        return bits >> 63 ? "-nan(snan)" : "nan(snan)";
    }
    if (bits == UINT64_C(0xfff8000000000000)) return "-nan(ind)";
    return bits >> 63 ? "-nan" : "nan";
}
#endif
