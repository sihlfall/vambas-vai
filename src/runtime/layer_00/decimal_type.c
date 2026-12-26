#include "decimal_type.h"
#include <float.h>
#include <string.h>

/* Supply the external definitions for the header's C11 inline functions. */
extern inline VbaDecimal vbvrt_decimal_abs(const VbaDecimal *lhs);
extern inline int vbvrt_decimal_sgn(const VbaDecimal *d);
extern inline VbaDecimal vbvrt_decimal_negative(const VbaDecimal *lhs);
extern inline VbaDecimal vbvrt_decimal_from_int64(int64_t v);
extern inline VbaDecimal vbvrt_decimal_from_currency(int64_t v);
extern inline VbaDecimal vbvrt_decimal_from_long(int32_t v);
extern inline VbaDecimal vbvrt_decimal_from_integer(int16_t v);
extern inline VbaDecimal vbvrt_decimal_from_byte(uint8_t v);

/* Five native 64-bit limbs cover the 288 bits needed when division scales a
   96-bit dividend by up to 10^57. A Decimal occupies the first two limbs. */
enum { LIMBS = 5, MAX_SCALE = 28 };
typedef struct { uint64_t w[LIMBS]; } dec_wide;
typedef struct { uint64_t lo, hi; } dec_product;

static const dec_wide max_coeff = {{UINT64_MAX, UINT32_MAX}};
static const dec_wide zero = {{0}};

static dec_wide load_coeff(const VbaDecimal *d) {
    dec_wide v = {{d->lo, d->hi}};
    return v;
}

static int cmp(const dec_wide *a, const dec_wide *b) {
    for (int i = LIMBS - 1; i >= 0; --i) {
        if (a->w[i] != b->w[i])
            return a->w[i] > b->w[i] ? 1 : -1;
    }
    return 0;
}

static void mul10(dec_wide *a) {
    uint64_t carry = 0;
    for (unsigned i = 0; i < LIMBS; ++i) {
        uint64_t n = a->w[i];
        uint64_t times8 = n << 3;
        uint64_t times2 = n << 1;
        uint64_t v = times8 + times2;
        uint64_t next = (n >> 61) + (n >> 63) + (v < times8);
        a->w[i] = v + carry;
        carry = next + (a->w[i] < v);
    }
}

/* a /= d for a 32-bit d; returns the remainder. */
static uint32_t div_small(dec_wide *a, uint32_t d) {
    /* 2^64 = radix_q * d + radix_r. Keeping radix_r in 1..d also handles
       divisors of 2^64 without overflowing a uint64_t radix quotient. */
    uint64_t radix_q = UINT64_MAX / d;
    uint64_t radix_r = UINT64_MAX % d + 1;
    uint64_t rem = 0;
    for (int i = LIMBS - 1; i >= 0; --i) {
        uint64_t v = a->w[i];
        uint64_t tail = rem * radix_r + v % d;
        a->w[i] = rem * radix_q + v / d + tail / d;
        rem = tail % d;
    }
    return (uint32_t)rem;
}

#ifdef __SIZEOF_INT128__
/* a /= d for a nonzero 64-bit d; returns the remainder. */
static uint64_t div_word(dec_wide *a, uint64_t d) {
    uint64_t rem = 0;
    for (int i = LIMBS - 1; i >= 0; --i) {
        __uint128_t v = ((__uint128_t)rem << 64) | a->w[i];
        a->w[i] = (uint64_t)(v / d);
        rem = (uint64_t)(v % d);
    }
    return rem;
}
#endif

static unsigned div10(dec_wide *a) {
    return div_small(a, 10);
}

static void add(dec_wide *a, const dec_wide *b) {
    uint64_t carry = 0;
    for (unsigned i = 0; i < LIMBS; ++i) {
        uint64_t v = a->w[i] + b->w[i];
        uint64_t next = v < a->w[i];
        a->w[i] = v + carry;
        carry = next || a->w[i] < v;
    }
}

/* Precondition: a >= b. */
static dec_wide sub(dec_wide a, const dec_wide *b) {
    uint64_t borrow = 0;
    for (unsigned i = 0; i < LIMBS; ++i) {
        uint64_t lhs = a.w[i];
        uint64_t rhs = b->w[i] + borrow;
        a.w[i] = lhs - rhs;
        borrow = rhs < b->w[i] || lhs < rhs;
    }
    return a;
}

static void shl1(dec_wide *a) {
    for (int i = LIMBS - 1; i > 0; --i)
        a->w[i] = (a->w[i] << 1) | (a->w[i - 1] >> 63);
    a->w[0] <<= 1;
}

/* q = n / d, r = n % d, for d != 0 of at most 96 bits. Divisors of up to
   32 bits take a fast path, extended to 64 bits when int128 is available.
   Wider divisors use shift-and-subtract long division (up to 288 significant
   bits; replace with Knuth's algorithm D if needed). */
static void divmod(
    const dec_wide *n, const dec_wide *d, dec_wide *q, dec_wide *r
) {
    *q = *n;
    *r = zero;
    if (!d->w[1] && d->w[0] <= UINT32_MAX) {
        r->w[0] = div_small(q, (uint32_t)d->w[0]);
        return;
    }
#ifdef __SIZEOF_INT128__
    if (!d->w[1]) {
        r->w[0] = div_word(q, d->w[0]);
        return;
    }
#endif
    *q = zero;
    int top = LIMBS * 64 - 1;
    while (top >= 0 && !((n->w[top / 64] >> (top % 64)) & 1u))
        --top;
    for (int i = top; i >= 0; --i) {
        shl1(r);  /* r < d < 2^96, so this cannot overflow */
        r->w[0] |= (n->w[i / 64] >> (i % 64)) & 1u;
        if (cmp(r, d) >= 0) {
            *r = sub(*r, d);
            q->w[i / 64] |= UINT64_C(1) << (i % 64);
        }
    }
}

/* Drop digits until the scale is at most 28 and the coefficient fits in
 * 96 bits, then round half to even once, using the first dropped digit
 * and a sticky bit for the rest. Like VarDecAdd, a coefficient above
 * 2^96 - 1 always costs scale. sticky_in says whether the exact value
 * lies strictly above *a (a nonzero division remainder). */
static int fit_coeff(dec_wide *a, unsigned *scale, int sticky_in) {
    static const dec_wide one = {{1}};
    unsigned digit = 0;         /* Most significant discarded digit. */
    int sticky = sticky_in;     /* Anything nonzero below it. */

    while (*scale > MAX_SCALE || cmp(a, &max_coeff) > 0) {
        if (*scale == 0)
            return VBA_DECIMAL_OVERFLOW;
        sticky |= digit != 0;
        digit = div10(a);
        --*scale;
    }

    if (digit > 5 || (digit == 5 && (sticky || (a->w[0] & 1u)))) {
        add(a, &one);
        if (cmp(a, &max_coeff) > 0) {
            /* M rounded up to 2^96. 2^96 / 10 = ...033.6, so one more
             * step down rounds up to ...034; no tie is possible, and
             * this gives the same result as rounding the exact sum once. */
            if (*scale == 0)
                return VBA_DECIMAL_OVERFLOW;
            div10(a);
            add(a, &one);
            --*scale;
        }
    }
    return VBA_DECIMAL_OK;
}

static int valid(const VbaDecimal *d) {
    return d->scale <= MAX_SCALE && (d->sign == 0 || d->sign == 0x80);
}

static int is_zero(const dec_wide *a) {
    return cmp(a, &zero) == 0;
}

/* Writes scale, sign and coefficient as given: VarDecAdd and VarDecMul
 * can return a negative zero, so the caller decides the sign. */
static ExpectedVbaDecimal decimal_result(
    const dec_wide *a, unsigned scale, unsigned sign
) {
    return (ExpectedVbaDecimal){.decimal = {
        .reserved = VBA_DECIMAL_OK,
        .scale = (uint8_t)scale,
        .sign = (uint8_t)sign,
        .hi = (uint32_t)a->w[1],
        .lo = a->w[0]
    }};
}

static dec_product multiply_word(uint64_t a, uint64_t b) {
#ifdef __SIZEOF_INT128__
    __uint128_t p = (__uint128_t)a * b;
    return (dec_product){(uint64_t)p, (uint64_t)(p >> 64)};
#else
    /* Targets without a 128-bit integer need four 32-bit partial products. */
    uint64_t a0 = (uint32_t)a;
    uint64_t a1 = a >> 32;
    uint64_t b0 = (uint32_t)b;
    uint64_t b1 = b >> 32;
    uint64_t low = a0 * b0;
    uint64_t middle = a1 * b0 + (low >> 32);
    uint64_t high = middle >> 32;
    middle = (uint32_t)middle + a0 * b1;
    return (dec_product){
        (middle << 32) | (uint32_t)low,
        a1 * b1 + high + (middle >> 32)
    };
#endif
}

ExpectedVbaDecimal vbvrt_decimal_add(
    const VbaDecimal *lhs, const VbaDecimal *rhs
) {
    if (!lhs || !rhs)
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_INVALID};
    if (!valid(lhs) || !valid(rhs))
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_INVALID};

    unsigned ls = lhs->scale, rs = rhs->scale;
    unsigned lsign = lhs->sign, rsign = rhs->sign;
    dec_wide a = load_coeff(lhs), b = load_coeff(rhs);

    /* Sign of a zero result, as oleaut32 produces it. The operand with
     * the smaller scale (the left one on equal scales) is the one that
     * gets scaled up, and its sign survives an exact cancellation. If
     * that operand is itself zero (and the scales differ), the other
     * operand is returned unchanged, sign included. */
    unsigned zsign;
    if (ls < rs)
        zsign = is_zero(&a) ? rsign : lsign;
    else if (ls > rs)
        zsign = is_zero(&b) ? lsign : rsign;
    else
        zsign = lsign;

    unsigned scale = ls > rs ? ls : rs;
    for (; ls < scale; ++ls)
        mul10(&a);
    for (; rs < scale; ++rs)
        mul10(&b);

    unsigned sign = lsign;
    if (lsign == rsign) {
        add(&a, &b);
    } else if (cmp(&a, &b) >= 0) {
        a = sub(a, &b);
    } else {
        a = sub(b, &a);
        sign = rsign;
    }

    int status = fit_coeff(&a, &scale, 0);
    if (status != VBA_DECIMAL_OK)
        return (ExpectedVbaDecimal){.err_code = (uint16_t)status};
    return decimal_result(&a, scale, is_zero(&a) ? zsign : sign);
}

ExpectedVbaDecimal vbvrt_decimal_sub(
    const VbaDecimal *lhs, const VbaDecimal *rhs
) {
    if (!lhs || !rhs)
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_INVALID};

    VbaDecimal negative = *rhs;
    negative.sign ^= 0x80;
    return vbvrt_decimal_add(lhs, &negative);
}

ExpectedVbaDecimal vbvrt_decimal_mul(
    const VbaDecimal *lhs, const VbaDecimal *rhs
) {
    if (!lhs || !rhs)
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_INVALID};
    if (!valid(lhs) || !valid(rhs))
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_INVALID};

    /* 96 x 96 -> 192 bits, using the two native 64-bit coefficient limbs. */
    dec_wide a = load_coeff(lhs), b = load_coeff(rhs), p = zero;
    for (unsigned i = 0; i < 2; ++i) {
        uint64_t carry = 0;
        for (unsigned j = 0; j < 2; ++j) {
            dec_product product = multiply_word(a.w[i], b.w[j]);
            uint64_t v = product.lo + p.w[i + j];
            product.hi += v < product.lo;
            p.w[i + j] = v + carry;
            carry = product.hi + (p.w[i + j] < v);
        }
        p.w[i + 2] = carry;
    }

    unsigned scale = (unsigned)lhs->scale + rhs->scale;  /* up to 56 */

    /* oleaut32 returns a plain +0 at scale 0 in two cases:
     * - both coefficients fit in 32 bits and the scale exceeds 28 + 19
     *   (the 64-bit product is then certainly below half a unit);
     * - an operand needs more than 32 bits and the product is zero.
     * Every other result, zero included, carries the XOR of the signs. */
    int small = !(a.w[1] | b.w[1]) && (a.w[0] | b.w[0]) <= UINT32_MAX;
    if (small ? scale > MAX_SCALE + 19 : is_zero(&p)) {
        return decimal_result(&zero, 0, 0);
    }

    int status = fit_coeff(&p, &scale, 0);
    if (status != VBA_DECIMAL_OK)
        return (ExpectedVbaDecimal){.err_code = (uint16_t)status};
    return decimal_result(&p, scale, lhs->sign ^ rhs->sign);
}

ExpectedVbaDecimal vbvrt_decimal_div(
    const VbaDecimal *lhs, const VbaDecimal *rhs
) {
    if (!lhs || !rhs)
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_INVALID};
    if (!valid(lhs) || !valid(rhs))
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_INVALID};

    dec_wide n = load_coeff(lhs), d = load_coeff(rhs), q, r;
    if (is_zero(&d))
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_DIVIDE_BY_ZERO};

    unsigned sign = lhs->sign ^ rhs->sign;   /* always, negative zero included */
    int natural = (int)lhs->scale - (int)rhs->scale;

    /* Compute the quotient at scale 29, one guard digit beyond the
     * maximum, with the remainder as sticky bit. fit_coeff then keeps as
     * many digits as fit (at most scale 28) and rounds once; an exact
     * quotient loses only zeros there. */
    unsigned k = (unsigned)(MAX_SCALE + 1 - natural);   /* 1 .. 57 */
    for (unsigned i = 0; i < k; ++i)
        mul10(&n);
    divmod(&n, &d, &q, &r);

    unsigned scale = MAX_SCALE + 1;
    int status = fit_coeff(&q, &scale, !is_zero(&r));
    if (status != VBA_DECIMAL_OK)
        return (ExpectedVbaDecimal){.err_code = (uint16_t)status};

    /* VarDecDiv removes trailing zeros from every quotient, exact or not
     * (checked in Excel: 2.00 / 2 gives 1 at scale 0, not 1.00). */
    while (scale > 0) {
        dec_wide t = q;
        if (div10(&t) != 0)
            break;
        q = t;
        --scale;
    }
    return decimal_result(&q, scale, sign);
}

static const double powers10[MAX_SCALE + 1] = {
    1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9,
    1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19,
    1e20, 1e21, 1e22, 1e23, 1e24, 1e25, 1e26, 1e27, 1e28
};

/* ---- Floating-point environment ----------------------------------------
 * The conversions must round every double operation exactly once, as with
 * SSE2. On x87 (FLT_EVAL_METHOD 2) that needs 53-bit precision control,
 * plus volatile doubles to force rounding where needed and to keep the
 * arithmetic between the two control-word changes. */
#if FLT_EVAL_METHOD == 2 && defined(__clang__) && \
    (defined(__i386__) || defined(__x86_64__))
#  define VBA_X87 1
#  define X87_VOLATILE volatile
typedef unsigned short fpu_state;
static inline fpu_state fpu_enter(void) {
    unsigned short old, cw;
    __asm__ volatile ("fnstcw %0" : "=m"(old) : : "memory");
    cw = (unsigned short)((old & ~0x0300u) | 0x0200u);       /* 53 bits */
    if (cw != old)
        __asm__ volatile ("fldcw %0" : : "m"(cw) : "memory");
    return old;
}
static inline void fpu_leave(fpu_state old) {
    __asm__ volatile ("fldcw %0" : : "m"(old) : "memory");
}
#elif FLT_EVAL_METHOD == 0
#  define VBA_X87 0
#  define X87_VOLATILE
typedef int fpu_state;
static inline fpu_state fpu_enter(void) { return 0; }
static inline void fpu_leave(fpu_state old) { (void)old; }
#else
#  error "unsupported FLT_EVAL_METHOD: add a path that rounds each step to double"
#endif

/* ---- Decimal -> double / single (VarR8FromDec, VarR4FromDec) ---------- */

/* oleaut32's formula, rounding in each step on purpose. Unsigned result. */
static double ole_formula(const VbaDecimal *d) {
    fpu_state old = fpu_enter();
    /* Loading an integer (fild) ignores precision control: round lo to a
     * double explicitly by storing it. */
    X87_VOLATILE double l = (double)d->lo;
    X87_VOLATILE double v = (l + (double)d->hi * 18446744073709551616.0)
                            / powers10[d->scale];
    fpu_leave(old);
    return v;
}

struct ExpectedDouble vbvrt_decimal_to_double(const VbaDecimal *d) {
    if (!d || !valid(d))
        return (struct ExpectedDouble){.err_code = VBA_DECIMAL_INVALID};
    double v = ole_formula(d);
    return (struct ExpectedDouble){.value = d->sign ? -v : v};
}

/* VarR4FromDec: the double result, rounded once more to single. */
struct ExpectedSingle vbvrt_decimal_to_single(const VbaDecimal *d) {
    if (!d || !valid(d))
        return (struct ExpectedSingle){.err_code = VBA_DECIMAL_INVALID};
    X87_VOLATILE double v = ole_formula(d);   /* a real double before (float) */
    return (struct ExpectedSingle){.value = (float)(d->sign ? -v : v)};
}

/* ---- double / single -> Decimal (VarDecFromR8, VarDecFromR4) ---------- */

/* floor(x / 65536) without relying on >> of a negative int. */
static int floor_shift16(int x) {
    return x >= 0 ? x >> 16 : -((-x + 65535) >> 16);
}

/* Both conversions share one algorithm and differ only in the number of
 * significant digits kept: 15 for double, 7 for single. */
static double scale_digits(double dbl, int exp, int digits, int *power_out) {
    int power = (digits - 1) - floor_shift16(exp * 19728);
    if (power >= 0) {
        if (power > MAX_SCALE) power = MAX_SCALE;
        dbl *= powers10[power];
    } else if (power != -1 || dbl >= powers10[digits]) {
        dbl /= powers10[-power];
    } else {
        power = 0;
    }
    if (dbl < powers10[digits - 1] && power < MAX_SCALE) {
        dbl *= 10;
        ++power;
    }
    *power_out = power;
    return dbl;
}

/* exp must already be checked: -94 <= exp <= 96. */
static ExpectedVbaDecimal decimal_from_binary(double input, int exp, int digits) {
    fpu_state old = fpu_enter();
    X87_VOLATILE double in = input;            /* read only after the switch */
    uint8_t sign = 0;
    double magnitude = in;
    if (magnitude < 0) {
        magnitude = -magnitude;
        sign = 0x80;
    }
    int power;
    X87_VOLATILE double scaled = scale_digits(magnitude, exp, digits, &power);
    double dbl = scaled;

    /* Round half to even. dbl < 2^53, so the subtraction is exact. */
    uint64_t mant = (uint64_t)dbl;
    double frac = dbl - (double)mant;
    if (frac > 0.5 || (frac == 0.5 && (mant & 1))) ++mant;
    fpu_leave(old);                             /* only integer work remains */
    if (!mant) return (ExpectedVbaDecimal){0};   /* +0, sign dropped */

    if (power < 0) {
        /* Up to 10^14 (double) or 10^22 (single) whole-number factors. */
        dec_wide v = {{mant}};
        for (int i = 0; i < -power; ++i) mul10(&v);
        if (cmp(&v, &max_coeff) > 0)            /* cannot happen for |input| < 2^96 */
            return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_OVERFLOW};
        return decimal_result(&v, 0, sign);
    }

    /* Remove trailing zeros: at most digits - 1, never below scale 0. */
    int limit = power < digits - 1 ? power : digits - 1;
    while (limit > 0 && mant % 10 == 0) {
        mant /= 10;
        --power;
        --limit;
    }
    dec_wide v = {{mant}};
    return decimal_result(&v, (unsigned)power, sign);
}

ExpectedVbaDecimal vbvrt_decimal_from_double(double input) {
    uint64_t bits;
    memcpy(&bits, &input, sizeof bits);
    int exp = (int)((bits >> 52) & 0x7ff) - 1022;
    if (exp < -94) return (ExpectedVbaDecimal){0};      /* +-0, tiny, subnormal */
    if (exp > 96)                                       /* also Inf and NaN */
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_OVERFLOW};
    return decimal_from_binary(input, exp, 15);
}

ExpectedVbaDecimal vbvrt_decimal_from_single(float input) {
    uint32_t bits;
    memcpy(&bits, &input, sizeof bits);
    int exp = (int)((bits >> 23) & 0xff) - 126;        /* oleaut32's SNGBIAS */
    if (exp < -94) return (ExpectedVbaDecimal){0};
    if (exp > 96)
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_OVERFLOW};
    return decimal_from_binary((double)input, exp, 7); /* widening is exact */
}

/* ---- Comparison --------------------------------------------------------- */
uint32_t vbvrt_decimal_cmp(const VbaDecimal *lhs, const VbaDecimal *rhs) {
    if (!lhs || !rhs || !valid(lhs) || !valid(rhs))
        return VBA_CMP_ERROR | ((unsigned)VBA_DECIMAL_INVALID << 2);

    dec_wide a = load_coeff(lhs), b = load_coeff(rhs);
    int neg_a = lhs->sign && !is_zero(&a);
    int neg_b = rhs->sign && !is_zero(&b);
    if (neg_a != neg_b)
        return neg_a ? VBA_CMP_LT : VBA_CMP_GT;
    for (unsigned s = lhs->scale; s < rhs->scale; ++s)
        mul10(&a);
    for (unsigned s = rhs->scale; s < lhs->scale; ++s)
        mul10(&b);
    int c = cmp(&a, &b);
    return (unsigned)((neg_a ? -c : c) + 1);
}

/* ---- Fix, Int, Round on the 96-bit coefficient --------------------------- */

static const uint64_t pow10_u64[20] = {
    1u, 10u, 100u, 1000u, 10000u, 100000u, 1000000u, 10000000u, 100000000u,
    1000000000u, 10000000000u, 100000000000u, 1000000000000u,
    10000000000000u, 100000000000000u, 1000000000000000u,
    10000000000000000u, 100000000000000000u, 1000000000000000000u,
    10000000000000000000u
};

/* Divide the coefficient (hi:lo) by 10^k, k <= 28, in place. Returns how
 * the dropped part R compares with half a unit: -1 below, 0 exactly half,
 * +1 above. *inexact is set when R != 0. */
static int drop_digits96(uint64_t *lo, uint32_t *hi, unsigned k, int *inexact) {
    *inexact = 0;
    if (k == 0)
        return -1;
    if (*hi == 0 && k <= 19) {                  /* one native division */
        uint64_t p = pow10_u64[k], r = *lo % p;
        *lo /= p;
        *inexact = r != 0;
        return (r > p / 2) - (r < p / 2);
    }
    /* Up to 9 digits per pass, in three 32-bit limbs. The last (most
     * significant) remainder decides; earlier ones act as a sticky bit. */
    uint32_t w[3] = {(uint32_t)*lo, (uint32_t)(*lo >> 32), *hi};
    int half = -1;
    while (k > 0) {
        unsigned step = k < 9 ? k : 9;
        uint32_t p = (uint32_t)pow10_u64[step];
        uint64_t rem = 0;
        for (int i = 2; i >= 0; --i) {
            uint64_t v = (rem << 32) | w[i];
            w[i] = (uint32_t)(v / p);
            rem = v % p;
        }
        half = rem > p / 2 ? 1 : rem < p / 2 ? -1 : (*inexact ? 1 : 0);
        *inexact |= rem != 0;
        k -= step;
    }
    *lo = ((uint64_t)w[1] << 32) | w[0];
    *hi = w[2];
    return half;
}

static ExpectedVbaDecimal from_parts(
    uint64_t lo, uint32_t hi, unsigned scale, unsigned sign
) {
    dec_wide v = {{lo, hi}};
    return decimal_result(&v, scale, sign);
}

/* Fix: towards zero. Int: towards minus infinity. Scale 0, sign kept. */
static ExpectedVbaDecimal to_integer(const VbaDecimal *d, int floor) {
    if (!d || !valid(d))
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_INVALID};
    uint64_t lo = d->lo;
    uint32_t hi = d->hi;
    int inexact;
    drop_digits96(&lo, &hi, d->scale, &inexact);
    if (floor && d->sign && inexact && ++lo == 0)
        ++hi;                       /* no overflow: digits were dropped */
    return from_parts(lo, hi, 0, d->sign);
}

ExpectedVbaDecimal vbvrt_decimal_fix(const VbaDecimal *d) {
    return to_integer(d, 0);
}

ExpectedVbaDecimal vbvrt_decimal_int(const VbaDecimal *d) {
    return to_integer(d, 1);
}

/* Round(x, digits), half to even; digits >= scale returns x unchanged. */
ExpectedVbaDecimal vbvrt_decimal_round(const VbaDecimal *d, int digits) {
    if (!d || !valid(d) || digits < 0)
        return (ExpectedVbaDecimal){.err_code = VBA_DECIMAL_INVALID};
    if ((unsigned)digits >= d->scale)
        return from_parts(d->lo, d->hi, d->scale, d->sign);
    uint64_t lo = d->lo;
    uint32_t hi = d->hi;
    int inexact;
    int half = drop_digits96(&lo, &hi, d->scale - (unsigned)digits, &inexact);
    if ((half > 0 || (half == 0 && (lo & 1))) && ++lo == 0)
        ++hi;
    return from_parts(lo, hi, (unsigned)digits, d->sign);
}

/* Out of Decimal: scale 0 converts exactly; otherwise, like oleaut32, convert to Double first (the CDbl formula,
 * rounding in each step), then round that double half to even and check
 * the range. Checked in Excel: CInt(2.5000000000000000000000000001) is 2
 * and CLngLng(9223372036854775807.4) overflows. A value that rounds to
 * zero is fine for every type, so CByte(-0.5) gives 0. */
/* neg_limit: largest allowed magnitude of a negative result; pos_bound: the
 * smallest positive magnitude that overflows. Both are exact double
 * constants, so no arithmetic (and no x87 excess precision) touches them. */
static struct ExpectedInt64 decimal_to_range(
    const VbaDecimal *d, double neg_limit, double pos_bound
) {
    if (!d || !valid(d))
        return (struct ExpectedInt64){.err_code = VBA_DECIMAL_INVALID};

    /* Scale 0: already an integer, converted exactly, without Double
     * (checked in Excel: CLngLng(CDec("9007199254740993")) keeps the 3). */
    if (d->scale == 0) {
        uint64_t mag = d->lo;
        if (d->sign && mag != 0) {
            if (d->hi != 0 || mag > (uint64_t)neg_limit)
                return (struct ExpectedInt64){.err_code = VBA_DECIMAL_OVERFLOW};
            return (struct ExpectedInt64){.value = (int64_t)(0 - mag)};
        }
        if (d->hi != 0 || mag >= (uint64_t)pos_bound)
            return (struct ExpectedInt64){.err_code = VBA_DECIMAL_OVERFLOW};
        return (struct ExpectedInt64){.value = (int64_t)mag};
    }

    X87_VOLATILE double m = ole_formula(d);    /* magnitude, as CDbl computes it */

    /* Half to even on the double. From 2^52 on, every double is an
     * integer; below, truncation and the subtraction are exact. */
    if (m < 4503599627370496.0) {
        fpu_state old = fpu_enter();
        X87_VOLATILE double t = (double)(uint64_t)m;
        X87_VOLATILE double frac = m - t;
        if (frac > 0.5 || (frac == 0.5 && ((uint64_t)t & 1)))
            t += 1.0;
        m = t;
        fpu_leave(old);
    }

    if (d->sign && m != 0) {
        if (m > neg_limit)
            return (struct ExpectedInt64){.err_code = VBA_DECIMAL_OVERFLOW};
        return (struct ExpectedInt64){.value = (int64_t)(0 - (uint64_t)m)};
    }
    if (m >= pos_bound)
        return (struct ExpectedInt64){.err_code = VBA_DECIMAL_OVERFLOW};
    return (struct ExpectedInt64){.value = (int64_t)(uint64_t)m};
}

struct ExpectedInt64 vbvrt_decimal_to_longlong(const VbaDecimal *d) {
    return decimal_to_range(d, 9223372036854775808.0, 9223372036854775808.0);
}

struct ExpectedInt64 vbvrt_decimal_to_long(const VbaDecimal *d) {
    return decimal_to_range(d, 2147483648.0, 2147483648.0);
}

struct ExpectedInt64 vbvrt_decimal_to_integer(const VbaDecimal *d) {
    return decimal_to_range(d, 32768.0, 32768.0);
}

struct ExpectedInt64 vbvrt_decimal_to_byte(const VbaDecimal *d) {
    return decimal_to_range(d, 0.0, 256.0);
}

/* Out of Decimal: round exactly, half to even, to 4 decimal places, then
 * check the Currency range. Returns the raw Currency integer. */
struct ExpectedInt64 vbvrt_decimal_to_currency(const VbaDecimal *d) {
    if (!d || !valid(d))
        return (struct ExpectedInt64){.err_code = VBA_DECIMAL_INVALID};
    uint64_t lo = d->lo;
    uint32_t hi = d->hi;

    if (d->scale <= 4) {
        /* Append zeros: multiply by 10^(4 - scale) <= 10^4. The result
         * must stay below 2^64 here; the range check follows below. */
        uint64_t f = pow10_u64[4 - d->scale];
        if (hi != 0 || lo > UINT64_MAX / f)
            return (struct ExpectedInt64){.err_code = VBA_DECIMAL_OVERFLOW};
        lo *= f;
    } else {
        int inexact;
        int half = drop_digits96(&lo, &hi, d->scale - 4u, &inexact);
        if ((half > 0 || (half == 0 && (lo & 1))) && ++lo == 0)
            ++hi;
        if (hi != 0)
            return (struct ExpectedInt64){.err_code = VBA_DECIMAL_OVERFLOW};
    }

    if (d->sign && lo != 0) {
        if (lo > (UINT64_C(1) << 63))
            return (struct ExpectedInt64){.err_code = VBA_DECIMAL_OVERFLOW};
        return (struct ExpectedInt64){.value = (int64_t)(0 - lo)};
    }
    if (lo > (uint64_t)INT64_MAX)
        return (struct ExpectedInt64){.err_code = VBA_DECIMAL_OVERFLOW};
    return (struct ExpectedInt64){.value = (int64_t)lo};
}
