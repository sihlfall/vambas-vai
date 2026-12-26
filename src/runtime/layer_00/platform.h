#ifndef VBA_PLATFORM_H
#define VBA_PLATFORM_H
#include <stdint.h>
#include <limits.h>

#ifdef VBA_RUNTIME_POINTER_BITS
_Static_assert(sizeof(void*)*CHAR_BIT==VBA_RUNTIME_POINTER_BITS,"runtime target pointer width does not match its build variant");
#endif

/* Private metadata follows the target C ABI. Windows x86 and wasm32 align
   64-bit members to eight bytes; the SysV i386 ABI aligns them to four. Keep exact
   assertions for all three layouts rather than disabling them on x86. */
#if UINTPTR_MAX == UINT64_MAX
#define VBA_ABI_LAYOUT(x64,win32,posix32) (x64)
#elif UINTPTR_MAX == UINT32_MAX
#if defined(_WIN32) || defined(__wasm32__)
#define VBA_ABI_LAYOUT(x64,win32,posix32) (win32)
#else
#define VBA_ABI_LAYOUT(x64,win32,posix32) (posix32)
#endif
#else
#error Unsupported native pointer width
#endif

/* SysV i386 alone gives 64-bit scalars four-byte member alignment. The
   identity macro on x64 preserves its existing code even without optimization. */
#if UINTPTR_MAX == UINT64_MAX || defined(_WIN32) || defined(__wasm32__)
#define VBA_SCALAR_ALIGNMENT(size) (size)
#else
#define VBA_SCALAR_ALIGNMENT(size) ((size)==8?4:(size))
#endif

/* VBA record (UDT) members of eight or more bytes, including Variant, align at
   four on every 32-bit target (VB6/VBA x86 member alignment) and at eight on
   x64. Applies to native record layouts only; explicit foreign C layouts keep
   their natural alignment, limited by their packing. */
#if UINTPTR_MAX == UINT64_MAX
#define VBA_RECORD_ALIGNMENT(alignment) ((alignment)>8?8:(alignment))
#else
#define VBA_RECORD_ALIGNMENT(alignment) ((alignment)>4?4:(alignment))
#endif

#endif
