#ifndef VBA_CLOCK_HOST_H
#define VBA_CLOCK_HOST_H
#include "clock.h"

/* Host boundary for every clock the runtime reads. Callbacks return VBA error
   numbers, zero on success, and receive the installed context. Outputs are
   never NULL; the runtime publishes them only on success.
   boot: unsigned nanoseconds since boot, including suspended time.
   local: one snapshot of local Gregorian wall-clock fields, whole seconds.
   timer: seconds since local midnight, as returned by Timer. */
typedef struct {
    void *context;
    int32_t (*boot)(void *,uint64_t *);
    int32_t (*local)(void *,VbaLocalTime *);
    int32_t (*timer)(void *,float *);
} VbaClockHost;
const VbaClockHost *clock_default_host(void);
/* The runtime copies this interface; every callback is required (5 otherwise).
   NULL selects the built-in POSIX/Windows adapter. The host is process-wide
   and unsynchronized: install it before running VBA code. */
int32_t clock_set_host(const VbaClockHost *host);
#endif
