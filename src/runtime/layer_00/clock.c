#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "clock_host.h"
#include "clock_internal.h"
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

/* Conversions used by the POSIX adapter, kept free of clock reads. */
int32_t boot_nanoseconds(int64_t seconds,int64_t nanoseconds,uint64_t *out) {
    if (seconds < 0 || nanoseconds < 0 || nanoseconds > 999999999 || (uint64_t)seconds >
        (UINT64_MAX - (uint64_t)nanoseconds) / UINT64_C(1000000000)) return 6;
    *out = (uint64_t)seconds * UINT64_C(1000000000) + (uint64_t)nanoseconds;
    return 0;
}
int32_t local_time_from_tm(const struct tm *local,VbaLocalTime *out) {
    if(local->tm_year< -1800 || local->tm_year>8099)return 6;
    *out=(VbaLocalTime){local->tm_year+1900,local->tm_mon+1,local->tm_mday,local->tm_hour,local->tm_min,local->tm_sec};
    return 0;
}

static int32_t os_boot(void *context,uint64_t *out) {
    (void)context;
#ifdef _WIN32
    uint64_t milliseconds = GetTickCount64();
    if (milliseconds > UINT64_MAX / UINT64_C(1000000)) return 6;
    *out = milliseconds * UINT64_C(1000000);
    return 0;
#elif defined(__linux__)
    struct timespec now;
    if (clock_gettime(CLOCK_BOOTTIME, &now) != 0) return 5;
    return boot_nanoseconds(now.tv_sec, now.tv_nsec, out);
#else
    /* Do not silently substitute a clock that excludes suspended time. */
    (void)out;return 453;
#endif
}

static int32_t os_local(void *context,VbaLocalTime *out) {
    (void)context;
#ifdef _WIN32
    SYSTEMTIME now;GetLocalTime(&now);
    *out=(VbaLocalTime){now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond};return 0;
#elif defined(__unix__) || defined(__APPLE__)
    struct timespec now;struct tm local;
    if(clock_gettime(CLOCK_REALTIME,&now)!=0)return 5;
    if(!localtime_r(&now.tv_sec,&local))return 6;
    return local_time_from_tm(&local,out);
#else
    (void)out;return 453;
#endif
}

static int32_t os_timer(void *context,float *out) {
    (void)context;
#ifdef _WIN32
    SYSTEMTIME now;GetLocalTime(&now);
    *out=(float)(now.wHour*3600+now.wMinute*60+now.wSecond+now.wMilliseconds/1000.0);return 0;
#elif defined(__unix__) || defined(__APPLE__)
    struct timespec now;struct tm local;
    if(clock_gettime(CLOCK_REALTIME,&now)!=0)return 5;
    if(!localtime_r(&now.tv_sec,&local))return 6;
    *out=(float)(local.tm_hour*3600+local.tm_min*60+local.tm_sec+now.tv_nsec/1e9);return 0;
#else
    (void)out;return 453;
#endif
}

static const VbaClockHost default_host={NULL,os_boot,os_local,os_timer};
static VbaClockHost host={NULL,os_boot,os_local,os_timer};

const VbaClockHost *clock_default_host(void) {return &default_host;}
int32_t clock_set_host(const VbaClockHost *next) {
    if(!next){host=default_host;return 0;}
    if(!next->boot || !next->local || !next->timer)return 5;
    host=*next;return 0;
}

int32_t vbv_boot_clock_read(uint64_t *out) {
    if(!out)return 5;
    uint64_t value=0;int32_t error=host.boot(host.context,&value);
    if(!error)*out=value;
    return error;
}
int32_t vbvrt_local_clock_read(VbaLocalTime *out) {
    if(!out)return 5;
    VbaLocalTime value={0};int32_t error=host.local(host.context,&value);
    if(!error)*out=value;
    return error;
}
int32_t vbvrt_timer_read(float *out) {
    if(!out)return 5;
    float value=0;int32_t error=host.timer(host.context,&value);
    if(!error)*out=value;
    return error;
}
