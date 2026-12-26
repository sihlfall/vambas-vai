#ifndef VBA_COMMAND_H
#define VBA_COMMAND_H
#include "../layer_02/variant.h"
/* argc/argv are borrowed for the lifetime of the native entry point. POSIX
   joins decoded UTF-8 arguments with spaces; shell quoting is already lost.
   Windows reads the original UTF-16 command line after the executable name. */
void vbv_command_init(int32_t argc,char **argv);
/* An embedding host can supply its own raw argument tail. Copied atomically;
   NULL restores the process command line. Install before running VBA code. */
int32_t command_set(const VbaString *tail, const VbaLocale *conversion_locale);
int32_t vbv_command(void *out,int32_t dollar, const VbaLocale *conversion_locale);
int32_t vbv_environ(
    void *out, const VbaVariant *key, int32_t dollar, const VbaLocale *conversion_locale
);
#endif
