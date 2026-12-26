#ifndef VBA_CLOCK_H
#define VBA_CLOCK_H
#include <stdint.h>
/* Unsigned nanoseconds since boot, including time spent suspended. The bits
   travel through IR LongLong without signed arithmetic. No wall-clock origin.
   Fresh output is unchanged on error; does not change Err or LastDllError. */
int32_t vbv_boot_clock_read(uint64_t *out);

/* Local Gregorian wall-clock fields from one host snapshot. Whole seconds;
   no process timezone/locale mutation. Failure leaves output untouched. */
typedef struct {int32_t year,month,day,hour,minute,second;} VbaLocalTime;
int32_t vbvrt_local_clock_read(VbaLocalTime *out);
int32_t vbvrt_timer_read(float *out);
#endif
