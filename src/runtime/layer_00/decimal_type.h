#ifndef VBA_DECIMAL_TYPE_H
#define VBA_DECIMAL_TYPE_H
#include "basic.h"
#include <stdint.h>
#include <stddef.h>

/* Native integer fields, including the low 64 coefficient bits. On Windows
   this is DECIMAL; reserved overlays vt when embedded in a Variant. */
typedef struct {
    uint16_t reserved;
    uint8_t scale, sign;
    uint32_t hi;
    uint64_t lo;
} VbaDecimal;

_Static_assert(sizeof(VbaDecimal) == 16, "DECIMAL size");
_Static_assert(offsetof(VbaDecimal, reserved) == 0, "DECIMAL reserved offset");
_Static_assert(offsetof(VbaDecimal, scale) == 2, "DECIMAL scale offset");
_Static_assert(offsetof(VbaDecimal, sign) == 3, "DECIMAL sign offset");
_Static_assert(offsetof(VbaDecimal, hi) == 4, "DECIMAL high bits offset");
_Static_assert(offsetof(VbaDecimal, lo) == 8, "DECIMAL low bits offset");

typedef union {
    uint16_t err_code;
    VbaDecimal decimal;
} ExpectedVbaDecimal;

_Static_assert(sizeof(ExpectedVbaDecimal) == sizeof(VbaDecimal), "Expected Decimal size");

/* Runtime error numbers; err_code can be propagated directly. */
enum {
    VBA_DECIMAL_OK = 0,
    VBA_DECIMAL_INVALID = 13,
    VBA_DECIMAL_OVERFLOW = 6,
    VBA_DECIMAL_DIVIDE_BY_ZERO = 11
};

/* err_code is zero for a valid Decimal, sharing its reserved field. On failure
   only err_code is valid. Inputs' reserved fields are ignored. swiftcall returns
   the result in two registers on Linux/Windows x64; x86 uses an indirect return.
   The helpers only read their operands, so pure permits memory reads without
   observable side effects. */
__attribute__((swiftcall, pure))
ExpectedVbaDecimal vbvrt_decimal_add(
    const VbaDecimal *lhs, const VbaDecimal *rhs
);
__attribute__((swiftcall, pure))
ExpectedVbaDecimal vbvrt_decimal_sub(
    const VbaDecimal *lhs, const VbaDecimal *rhs
);
__attribute__((swiftcall, pure))
ExpectedVbaDecimal vbvrt_decimal_mul(
    const VbaDecimal *lhs, const VbaDecimal *rhs
);
__attribute__((swiftcall, pure))
ExpectedVbaDecimal vbvrt_decimal_div(
    const VbaDecimal *lhs, const VbaDecimal *rhs
);

/* Int floors; Fix truncates towards zero. Both return scale zero. Round uses
   ties to even, retaining the input scale when digits >= scale. All three
   preserve the sign, including zero, and clear reserved on success. Null or
   malformed operands and negative digits return error 13. */
__attribute__((swiftcall, pure))
ExpectedVbaDecimal vbvrt_decimal_int(const VbaDecimal *value);
__attribute__((swiftcall, pure))
ExpectedVbaDecimal vbvrt_decimal_fix(const VbaDecimal *value);
__attribute__((swiftcall, pure))
ExpectedVbaDecimal vbvrt_decimal_round(const VbaDecimal *value, int digits);

enum { VBA_CMP_LT = 0, VBA_CMP_EQ = 1, VBA_CMP_GT = 2, VBA_CMP_ERROR = 3 };

/* Bits 0-1 hold VBA_CMP_LT, _EQ, _GT or _ERROR. Bits 2 and up hold the
   runtime error code, zero on success. Results <= VBA_CMP_GT are valid.
   Null pointers or malformed operands return error 13. Signed zeros compare equal;
   reserved is ignored. */
__attribute__((swiftcall, pure))
uint32_t vbvrt_decimal_cmp(const VbaDecimal *lhs, const VbaDecimal *rhs);

/* Scale zero converts exactly. Otherwise convert the magnitude to Double
   using the same formula as to_double, then round ties to even and check the
   target range. Rounded zero is valid for either sign, including Byte.
   Invalid operands return error 13; overflow returns 6. On failure value is
   zero; reserved is ignored. */
__attribute__((swiftcall, pure))
struct ExpectedInt64 vbvrt_decimal_to_longlong(const VbaDecimal *value);
__attribute__((swiftcall, pure))
struct ExpectedInt64 vbvrt_decimal_to_long(const VbaDecimal *value);
__attribute__((swiftcall, pure))
struct ExpectedInt64 vbvrt_decimal_to_integer(const VbaDecimal *value);
__attribute__((swiftcall, pure))
struct ExpectedInt64 vbvrt_decimal_to_byte(const VbaDecimal *value);

/* Round exactly to scale four with ties to even, then check the signed 64-bit
   Currency range. The value is the raw Currency integer. Invalid operands
   return error 13; overflow returns 6. On failure value is zero. */
__attribute__((swiftcall, pure))
struct ExpectedInt64 vbvrt_decimal_to_currency(const VbaDecimal *value);

/* Round the coefficient, aligned sum and quotient separately to binary64.
   Preserve signed zero.
   Invalid inputs return error 13 with value zero; reserved is ignored. */
__attribute__((swiftcall, pure))
struct ExpectedDouble vbvrt_decimal_to_double(const VbaDecimal *value);

/* Round the binary64 conversion once more to binary32; preserve signed zero.
   Invalid inputs return error 13 with value zero; reserved is ignored. */
__attribute__((swiftcall, pure))
struct ExpectedSingle vbvrt_decimal_to_single(const VbaDecimal *value);

/* Scale to about 15 significant decimal digits with ties-to-even rounding.
   Underflow and signed zero produce positive zero; nonfinite inputs and
   overflow return error 6. */
__attribute__((swiftcall, pure))
ExpectedVbaDecimal vbvrt_decimal_from_double(double value);

/* Seven significant digits; the same zero and error rules as from_double. */
__attribute__((swiftcall, pure))
ExpectedVbaDecimal vbvrt_decimal_from_single(float value);

/* Unchecked helpers for valid, non-null operands. Preserve scale and
   coefficient, clear reserved, and let callers restore the Variant tag.
   Negation flips the sign even for zero; Sgn treats both zeros as zero. */
__attribute__((swiftcall, pure))
inline VbaDecimal vbvrt_decimal_abs(const VbaDecimal *lhs) {
    VbaDecimal a = *lhs;
    a.reserved = 0;
    a.sign = 0;
    return a;
}

__attribute__((swiftcall, pure))
inline int vbvrt_decimal_sgn(const VbaDecimal *d) {
    return !(d->lo | d->hi) ? 0 : (d->sign & (uint8_t)0x80) ? -1 : 1;
}

__attribute__((swiftcall, pure))
inline VbaDecimal vbvrt_decimal_negative(const VbaDecimal *lhs) {
    VbaDecimal a = *lhs;
    a.reserved = 0;
    a.sign ^= (uint8_t)0x80;
    return a;
}

__attribute__((swiftcall, pure))
inline VbaDecimal vbvrt_decimal_from_int64(int64_t v) {
    uint64_t mag = v < 0 ? 0 - (uint64_t)v : (uint64_t)v;   /* safe for INT64_MIN */
    return (VbaDecimal){.sign = v < 0 ? 0x80 : 0, .lo = mag};
}

/* Currency's raw integer is already the exact coefficient at scale four.
   Keep trailing zeros and clear reserved, as with the integer helpers. */
__attribute__((swiftcall, pure))
inline VbaDecimal vbvrt_decimal_from_currency(int64_t v) {
    VbaDecimal d = vbvrt_decimal_from_int64(v);
    d.scale = 4;
    return d;
}

__attribute__((swiftcall, pure))
inline VbaDecimal vbvrt_decimal_from_long(int32_t v)    { return vbvrt_decimal_from_int64(v); }

__attribute__((swiftcall, pure))
inline VbaDecimal vbvrt_decimal_from_integer(int16_t v) { return vbvrt_decimal_from_int64(v); }

__attribute__((swiftcall, pure))
inline VbaDecimal vbvrt_decimal_from_byte(uint8_t v)    { return vbvrt_decimal_from_int64(v); }

#endif
