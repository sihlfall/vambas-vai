/* Original implementation based on the published Microsoft API contracts and
   POSIX interfaces. No Wine implementation code is used. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "native_compat.h"
#include "internal.h"
#include <string.h>
#include <time.h>
#include <errno.h>
#ifdef _WIN32
#include <windows.h>
#elif defined(__unix__) || defined(__APPLE__)
#include <sched.h>
#include <unistd.h>
#endif

_Static_assert(sizeof(VbaSystemTime)==16,"SYSTEMTIME requires eight WORDs");

static int32_t os_counter(void *context,int64_t *out) {
    (void)context;
#ifdef _WIN32
    LARGE_INTEGER value;
    if(!QueryPerformanceCounter(&value)){DWORD error=GetLastError();return error?(int32_t)error:31;}
    *out=value.QuadPart;return 0;
#elif defined(__linux__)
    struct timespec value;
    if(clock_gettime(CLOCK_BOOTTIME,&value)!=0)return 31; /* ERROR_GEN_FAILURE */
    if(value.tv_sec<0 || value.tv_nsec<0 || value.tv_nsec>999999999 ||
       (uint64_t)value.tv_sec>((uint64_t)INT64_MAX-(uint64_t)value.tv_nsec)/UINT64_C(1000000000))return 534;
    *out=(int64_t)value.tv_sec*INT64_C(1000000000)+value.tv_nsec;return 0;
#else
    (void)out;return 50; /* ERROR_NOT_SUPPORTED */
#endif
}
static int32_t os_frequency(void *context,int64_t *out) {
    (void)context;
#ifdef _WIN32
    LARGE_INTEGER value;
    if(!QueryPerformanceFrequency(&value)){DWORD error=GetLastError();return error?(int32_t)error:31;}
    *out=value.QuadPart;return 0;
#elif defined(__linux__)
    *out=INT64_C(1000000000);return 0;
#else
    (void)out;return 50;
#endif
}
static int32_t os_local(void *context,VbaSystemTime *out) {
    (void)context;
#ifdef _WIN32
    SYSTEMTIME value;GetLocalTime(&value);
    *out=(VbaSystemTime){value.wYear,value.wMonth,value.wDayOfWeek,value.wDay,value.wHour,value.wMinute,value.wSecond,value.wMilliseconds};return 0;
#elif defined(__unix__) || defined(__APPLE__)
    struct timespec now;struct tm value;
    if(clock_gettime(CLOCK_REALTIME,&now)!=0)return 5;
    if(!localtime_r(&now.tv_sec,&value) || value.tm_year< -1900 || value.tm_year>63635)return 6;
    *out=(VbaSystemTime){(uint16_t)(value.tm_year+1900),(uint16_t)(value.tm_mon+1),(uint16_t)value.tm_wday,
        (uint16_t)value.tm_mday,(uint16_t)value.tm_hour,(uint16_t)value.tm_min,(uint16_t)value.tm_sec,(uint16_t)(now.tv_nsec/1000000)};
    return 0;
#else
    (void)out;return 453;
#endif
}
static int32_t os_sleep(void *context,uint32_t milliseconds) {
    (void)context;
#ifdef _WIN32
    Sleep(milliseconds);return 0;
#elif defined(__unix__) || defined(__APPLE__)
    if(milliseconds==UINT32_MAX) { for(;;)pause(); }
    if(!milliseconds)return sched_yield()==0?0:5;
    struct timespec request={(time_t)(milliseconds/1000),(long)(milliseconds%1000)*1000000};
    while(nanosleep(&request,&request)!=0) { if(errno!=EINTR)return 5; }
    return 0;
#else
    (void)milliseconds;return 453;
#endif
}

static const VbaNativeTimingHost default_host={NULL,os_counter,os_frequency,os_local,os_sleep};
static VbaNativeTimingHost host={NULL,os_counter,os_frequency,os_local,os_sleep};
const VbaNativeTimingHost *native_timing_default_host(void) {return &default_host;}
int32_t native_timing_set_host(const VbaNativeTimingHost *next) {
    if(!next){host=default_host;return 0;}
    if(!next->counter || !next->frequency || !next->local || !next->sleep)return 5;
    host=*next;return 0;
}
static int32_t performance(uintptr_t address,int frequency) {
    int64_t value=0;
    int32_t error=address?(frequency?host.frequency(host.context,&value):host.counter(host.context,&value)):87;
    if(!error && frequency && value<=0)error=87;
    if(error){vbvrt_declare_error_restore(error);return 0;}
    memcpy((void *)(uintptr_t)address,&value,sizeof(value));return 1;
}
int32_t vbv_performance_counter(uintptr_t address) {return performance(address,0);}
int32_t vbv_performance_frequency(uintptr_t address) {return performance(address,1);}
int32_t vbv_local_system_time(uintptr_t address) {
    if(!address)return 5;
    VbaSystemTime value={0};int32_t error=host.local(host.context,&value);
    if(!error)memcpy((void *)(uintptr_t)address,&value,sizeof(value));
    return error;
}
int32_t vbv_sleep(uint32_t milliseconds) {return host.sleep(host.context,milliseconds);}
int32_t vbv_memory_lstrlen_a(uintptr_t address) {
    return address?(int32_t)strlen((const char *)(uintptr_t)address):0;
}
