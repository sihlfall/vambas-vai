#ifndef VBA_LAYER_00_TEXT_SEARCH_H
#define VBA_LAYER_00_TEXT_SEARCH_H
#include "locale.h"
#include "strings.h"

/* Matching for InStr, InStrRev, Replace, Split, Filter and Like, independent of
   the host. VBA does not search with its StrComp rules: characters match by
   case pairs and a few expansions, while accents, width and ignorable
   characters stay significant. Measured results: the audits in
   llvm/audits/text-comparison. */
typedef enum {
    VBA_SEARCH_BINARY,
    VBA_SEARCH_FOLD, /* The iso locale: Unicode simple case folding. */
    VBA_SEARCH_CASE, /* Case pairs without expansions. */
    VBA_SEARCH_TEXT  /* Case pairs; `ß` matches `ss`, `æ` matches `ae`. */
} VbaSearchMode;

/* InStr and Filter, but not the other functions, find no expansions with this
   LCID. */
enum { VBA_LCID_USER_DEFAULT = 1024, VBA_LCID_SYSTEM_DEFAULT = 2048 };

/* Resolves a Compare argument: 0 is binary, 1 is the locale's text mode, larger
   values are LCIDs. Returns 5 for vbDatabaseCompare, negative values and unknown
   LCIDs. */
VBA_INTERNAL int32_t vbvrt_search_mode(
    VbaSearchMode *out, int32_t compare, const VbaLocale *locale
);

/* Returns the first match at or after start, or -1. With length, a match covers
   whole characters and its UTF-16 length is stored, which can differ from the
   needle's. Without length, a match may begin or end inside an expansion: `a` and
   `e` are found in `æ`, as InStr does. */
VBA_INTERNAL int32_t vbvrt_search_find(
    const VbaStringView *text, const VbaStringView *needle, uint32_t start,
    VbaSearchMode mode, uint32_t *length
);
/* Returns the last match that ends at or before end, or -1. It may begin or
   end inside an expansion, as for InStrRev. */
VBA_INTERNAL int32_t vbvrt_search_find_last(
    const VbaStringView *text, const VbaStringView *needle, uint32_t end,
    VbaSearchMode mode
);

/* Reads mapped UTF-16 units. second is set inside an expansion. */
typedef struct {
    const VbaStringView *text;
    uint32_t at;
    uint32_t second;
} VbaSearchCursor;

VBA_INTERNAL int vbvrt_search_done(const VbaSearchCursor *cursor);
VBA_INTERNAL uint16_t vbvrt_search_next(VbaSearchCursor *cursor, VbaSearchMode mode);
#endif
