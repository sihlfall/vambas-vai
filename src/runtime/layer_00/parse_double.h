#ifndef VBA_PARSE_DOUBLE_H
#define VBA_PARSE_DOUBLE_H

#include <stddef.h>
#include <stdint.h>
#include "locale.h"

/* Parse exactly len UTF-16 code units (no terminating NUL required), using '.'
 * and an optional E/e/D/d exponent. Outer whitespace and whitespace after a
 * leading sign are accepted: ASCII whitespace, NBSP and narrow NBSP. Truncate
 * to 20 significant decimal digits, then round to binary64, nearest with ties
 * to even. Return 0 on success, 13 for invalid input or 6 for overflow; errors
 * leave *out unchanged. Underflow succeeds and preserves the sign of zero. Only
 * ASCII syntax is accepted; grouping, currency symbols and VBA type suffixes
 * are not accepted. The common &H/&O radix syntax, read at 32 bits, is accepted
 * before decimal parsing. */
int32_t vbvrt_parse_double(
    double *out, const uint16_t *buf, size_t len, const VbaLocale *locale
);

/* Fixed file/Val decimal grammar, retaining all significant digits (up to
   1024 counted input units). Correctly rounded binary64, independent of locale;
   unlike conversion parsing, no 20-digit truncation or radix recognition. */
int32_t vbvrt_parse_double_universal(double *out, const uint16_t *buf, size_t len);

/* Locale-free decimal rendering of a finite binary64 value. Round to 1..17
   significant digits, exact ties away from zero as OleAut32 does. Use fixed
   notation unless the value reaches 10^digits or needs more than `digits`
   fractional digits; otherwise an uppercase, at least two-digit exponent.
   Requires a 64-byte output buffer; preserves negative zero. */
int vbvrt_float_text(char *out, double value, int digits);

#endif /* VBA_PARSE_DOUBLE_H */
