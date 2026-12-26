#ifndef VBA_LAYER_00_STRINGS_H
#define VBA_LAYER_00_STRINGS_H
#include "basic.h"
#include "platform.h"
#include <stddef.h>

/* Ordinary String is one BSTR pointer. The wrapper only provides C type
   identity; its layout is exactly a BSTR value/slot. All non-null owned values
   use the Automation allocator, including empty and one-unit Strings. */
typedef struct { uint16_t *data; } VbaString;
_Static_assert(sizeof(VbaString)==sizeof(void*), "BSTR String layout");

#define VBA_STATIC_STRING(text) ({ static const struct {uint32_t bytes;uint16_t units[sizeof(u##text)/2];} literal={sizeof(u##text)-2,u##text}; (VbaString){.data=(uint16_t*)literal.units}; })

/* Borrowed read-only UTF-16 contents. A null data pointer is valid at length 0.
   The source snapshot must outlive every use; mode is reserved and ignored. */
typedef struct { uint32_t length; const uint16_t *data; } VbaStringView;
_Static_assert(sizeof(VbaStringView)==VBA_ABI_LAYOUT(16,8,8), "private StringView layout");
int32_t vbv_string_view_compare(
    const VbaStringView *left, const VbaStringView *right, int32_t mode
);
/* Constructors require fresh output; failure leaves it untouched. Copying
   preserves null pointers and odd BSTR byte lengths. Borrowed views carry no
   owner and must not outlive their storage. Free only owned allocations. */
int32_t vbvrt_string_copy_construct(VbaString *out, const VbaString *source);
int32_t vbv_string_align(
    VbaString *out, const VbaString *source, int32_t width, int32_t right
);
void vbv_bstr_free(void *value);
/* Total allocation includes the four-byte prefix and two-byte terminator;
   alloc_storage returns the prefix, other allocators return the contents. */
void *vbv_bstr_alloc_storage(uint64_t storage_bytes);
void vbv_bstr_free_storage(void *storage);
struct VbaLocale;
int32_t vbv_instrrev_view(
    int32_t *out, const VbaStringView *text, const VbaStringView *needle,
    int32_t start, int32_t compare, const struct VbaLocale *locale
);
/* Borrowed results alias source; no ownership transfer or allocation.
   On error the output is untouched. Materialize before unrelated effects. */
int32_t vbv_trim_slice(VbaStringView *out, const VbaStringView *source, int32_t sides);
int32_t mid_slice(
    VbaStringView *out, const VbaStringView *source, int32_t start, int32_t count
);
int32_t vbv_string_mid(
    VbaString *out, const VbaString *source, int32_t start, int32_t count
);
int32_t vbvrt_string_from_view(VbaString *out, const VbaStringView *source);
void vbv_fixed_string_from_view(void *out, uint32_t width, const VbaStringView *source);
VBA_INTERNAL uint32_t vbvrt_bstr_bytes(const uint16_t *s);
VBA_INTERNAL uint16_t *vbvrt_bstr_alloc_bytes(const void *source, uint32_t bytes);
VBA_INTERNAL uint32_t vbvrt_bstr_len(const uint16_t *s);
VBA_INTERNAL uint16_t *vbvrt_bstr_alloc(const uint16_t *s, uint32_t n);
/* Ordinary value length only; raw inline storage requires an explicit view. */
VBA_INTERNAL int vbvrt_slen(const VbaString *s);
VBA_INTERNAL uint16_t vbvrt_unit(const VbaString *s, int i);
VBA_INTERNAL VbaStringView vbvrt_string_view(const VbaString *s);
VBA_INTERNAL int32_t vbvrt_view_find(
    const VbaStringView *text, const VbaStringView *needle, uint32_t start
);
VBA_INTERNAL void vbvrt_string_drop(VbaString s);
VBA_INTERNAL int vbvrt_compare_bstr(const uint16_t *a, const uint16_t *b);
/* Format-compatible casing on UTF-16. Pass NULL to count output units first.
   The caller provides space for that count. Source and output may alias. */
VBA_INTERNAL uint32_t vbvrt_format_case(
    uint16_t *out, const uint16_t *text, uint32_t length, int upper,
    const struct VbaLocale *locale
);

#ifdef _WIN32
/* Allocation-failure hook shared by SDK BSTR and SAFEARRAY callers. */
VBA_INTERNAL int vbvrt_sdk_allocation_fails(void);
#endif
#endif
