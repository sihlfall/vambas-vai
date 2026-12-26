#ifndef VBA_LAYER_04_INTERNAL_H
#define VBA_LAYER_04_INTERNAL_H

/* Library implementation interface. Numbered layers import only interfaces
   from their own layer or below. */
#include "../layer_02/internal.h"
#include "../layer_02/builtins.h"
#include "../layer_02/numeric.h"
#include "../layer_00/clock_internal.h"
#include "object_factory.h"
#include "control.h"
#include "command.h"
#include "debug.h"
#include "files.h"
#include "information.h"
#include "interaction.h"
#include "stdlib_arrays.h"
#include "stdlib_datetime.h"
#include "stdlib_financial.h"
#include "stdlib_format.h"
#include "stdlib_math.h"
#include "testing.h"

typedef enum {
    VBA_PRINT_FILE,
    VBA_PRINT_DEBUG,
    VBA_PRINT_DRAW /* Print on a form or control. */
} VbaPrintMode;

/* What Print shows of a value. VB6 puts the sign of a negative number in place
   of the leading space, and a space after a date
   (llvm/audits/vb6-graphics/2026-12-24-print). That is not measured for
   Debug.Print, which keeps a space before each number and none after a date. */
VBA_INTERNAL int32_t print_text(
    VbaString *out, const VbaVariant *value, VbaPrintMode mode, const VbaLocale *conversion_locale
);
/* Owned encoded display snapshot with two spare bytes for a line terminator.
   File Print uses universal Boolean names and strict CP1252 projection.
   Debug uses the conversion locale's Boolean names and UTF-8, replacing
   unpaired surrogates with U+FFFD. On failure outputs are untouched. */
VBA_INTERNAL int32_t print_render(
    unsigned char **out, size_t *length, const VbaVariant *value, VbaPrintMode mode,
    const VbaLocale *conversion_locale
);
/* A private collection created for an enumeration lives as long as its cursor. */
VBA_INTERNAL int32_t vbvrt_collection_snapshot_enum(VbaObject **out, VbaObject *collection);

VBA_INTERNAL const VbaFileHost *file_host(void);
/* Returns 1 for an active identity and optionally its pre-Open length. */
VBA_INTERNAL int file_identity(VbaFileIdentity identity, int64_t *initial_size);
VBA_INTERNAL void filesystem_reset(void);

#endif
