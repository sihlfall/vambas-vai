#ifndef VBA_LAYER_00_ANSI_H
#define VBA_LAYER_00_ANSI_H
#include "strings.h"

/* Character conversions use Windows ACP on Windows, Windows-1252 elsewhere.
   Encoding preserves the existing replacement and DBCS packed-code rules. */
uint16_t vbvrt_ansi_decode_byte(uint8_t value);
int vbvrt_ansi_encode_unit(int16_t *out, uint16_t value);
/* Resolves an LCID argument, 0 meaning the default: the given named locale, or the
   Windows user region for the system and iso locales. Returns 0 if unknown.
   Outside Windows, only the built-in LCIDs are known. */
VBA_INTERNAL uint32_t vbvrt_ansi_lcid(int32_t lcid, const struct VbaLocale *locale);
/* The default ANSI code page of a resolved LCID. */
VBA_INTERNAL uint32_t vbvrt_ansi_codepage(uint32_t lcid);
/* Byte BSTR / UTF-16 BSTR conversion, using the selected Windows code page.
   Outside Windows, 1254 is Turkish and any other value selects 1252.
   Source is borrowed; output is a fresh owner released with vbv_bstr_free.
   Null input produces null output. Failure leaves output untouched (error 7).
   Invocation/error-state preservation belongs to the caller above this layer. */
int32_t vbvrt_ansi_encode(void **out, const VbaStringView *source, uint32_t codepage);
int32_t vbvrt_ansi_decode(VbaString *out, const void *source, uint32_t codepage);
#endif
