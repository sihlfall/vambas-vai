#ifndef VBA_DEBUG_H
#define VBA_DEBUG_H
#include "../layer_02/variant.h"

/* UTF-8 bytes, including embedded NULs, never a C string. A callback reports
   committed bytes even on failure; short successful writes are retried. Zero
   progress is error 57. The runtime copies this struct, not its context.
   Sink callbacks must not reenter debug output or replace the sink (error 5).
   Like file/Err state, the sink and print column belong to one runtime instance. */
typedef struct {
    void *context;
    int32_t (*write)(void *context,const unsigned char *utf8,size_t length,size_t *written);
} VbaDebugSink;

/* NULL restores UTF-8 stderr output. Replacing a sink resets the print column. */
int32_t debug_set_sink(const VbaDebugSink *sink);
int32_t vbv_debug_print(const VbaVariant *value,int32_t newline, const VbaLocale *conversion_locale);
/* kind=0 next 14-column zone, 1 one-based Tab, 2 Spc; amount fits Integer. */
int32_t vbv_debug_print_control(int32_t amount,int32_t kind);
#endif
