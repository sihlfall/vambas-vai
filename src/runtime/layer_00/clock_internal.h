#ifndef VBA_LAYER_00_CLOCK_INTERNAL_H
#define VBA_LAYER_00_CLOCK_INTERNAL_H

#include "basic.h"
#include "clock.h"

/* Pure conversions used by the POSIX clock adapter. Error 6 leaves the output
   untouched. These helpers read no clock and invoke no host callback. */
struct tm;
VBA_INTERNAL int32_t boot_nanoseconds(
    int64_t seconds, int64_t nanoseconds, uint64_t *out
);
VBA_INTERNAL int32_t local_time_from_tm(
    const struct tm *local, VbaLocalTime *out
);

#endif
