#ifndef VBA_LAYER_00_CASE_MAP_H
#define VBA_LAYER_00_CASE_MAP_H
#include "basic.h"

/* Locale-independent mappings of one code point, on generated tables. Neither
   changes the UTF-16 length. */

/* Unicode simple case folding: `ς` and `σ` become equal, `ſ` and `s` too. */
VBA_INTERNAL uint32_t vbvrt_case_fold(uint32_t code);
/* Uppercase to lowercase only where the mapping is reversible, as measured for
   LCase: `ς`, `ſ` and `İ` stay unchanged. */
VBA_INTERNAL uint32_t vbvrt_case_lower(uint32_t code);
/* The inverse of vbvrt_case_lower, as measured for UCase. */
VBA_INTERNAL uint32_t vbvrt_case_upper(uint32_t code);
/* Applies one of the last two mappings to UTF-16 text in place. Unpaired
   surrogates stay unchanged. */
VBA_INTERNAL void vbvrt_case_text(uint16_t *text, uint32_t length, int upper);
#endif
