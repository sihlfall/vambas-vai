#include "floating.h"

extern inline uint64_t vbvrt_double_bits(double n);
extern inline uint32_t vbvrt_single_bits(float n);
extern inline int vbvrt_double_signaling(double n);
extern inline int vbvrt_single_signaling(float n);
extern inline const char *vbvrt_nonfinite_text(uint64_t bits);

struct ExpectedDouble vbvrt_double_round(double value, int digits) {
    if (digits < 0 || digits > 28) return (struct ExpectedDouble) { .err_code = 5 };
    if (!isfinite(value)) return (struct ExpectedDouble) { .err_code = 6 };
    static const double powers[] = {
        1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9,
        1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19,
        1e20, 1e21, 1e22, 1e23, 1e24, 1e25, 1e26, 1e27, 1e28
    };
    double scaled = value * powers[digits];
    double result = value;
    if (isfinite(scaled) && fabs(scaled) < 0x1p52) {
        double whole = vbvrt_round_to_even(scaled);
        result = whole == 0 ? copysign(0, value) : whole / powers[digits];
    }
    return (struct ExpectedDouble) { .value = result };
}
