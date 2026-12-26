#ifndef VBA_NATIVE_COMPAT_H
#define VBA_NATIVE_COMPAT_H
#include <stdint.h>

/* Original portable adapters for explicitly selected kernel32 imports.
   These are not an implementation of the general Win32 API. */
typedef struct {
    uint16_t year,month,weekday,day,hour,minute,second,millisecond;
} VbaSystemTime;

typedef struct {
    void *context;
    /* Zero succeeds. Performance callbacks return Win32 error codes on failure;
       local/sleep callbacks return VBA error numbers. Outputs are staged. */
    int32_t (*counter)(void *,int64_t *);
    int32_t (*frequency)(void *,int64_t *);
    int32_t (*local)(void *,VbaSystemTime *);
    int32_t (*sleep)(void *,uint32_t);
} VbaNativeTimingHost;

/* All callbacks required; copied process-wide, installed before running VBA.
   NULL restores the OS adapter. Counter/frequency must share a fixed timebase.
   This host is independent of VbaClockHost's GetTickCount/Now/Timer services. */
const VbaNativeTimingHost *native_timing_default_host(void);
int32_t native_timing_set_host(const VbaNativeTimingHost *host);

/* Addresses denote raw native storage, without marshalling or Currency scaling.
   BOOL queries publish eight bytes only on success; failure records LastDllError
   without raising or changing Err. Successful operations preserve both states. */
int32_t vbv_performance_counter(uintptr_t address);
int32_t vbv_performance_frequency(uintptr_t address);
int32_t vbv_local_system_time(uintptr_t address);
int32_t vbv_sleep(uint32_t milliseconds);
int32_t vbv_memory_lstrlen_a(uintptr_t address);
#endif
