#ifndef VBA_LAYER_04_CONTROL_H
#define VBA_LAYER_04_CONTROL_H
#include "../layer_02/control.h"
void vbv_stop(void);
/* Standalone native End: flush/close VBA files, then exit successfully without
   VBA unwinding, Class_Terminate callbacks or C atexit handlers. Never returns. */
_Noreturn void vbv_end(void);
int32_t vbv_beep(void);
#endif
