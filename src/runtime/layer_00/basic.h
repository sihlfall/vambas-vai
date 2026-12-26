#ifndef _BASIC_H_
#define _BASIC_H_
#include <stdint.h>

#if defined(__GNUC__)
#define VBA_INTERNAL __attribute__((visibility("hidden")))
#else
#define VBA_INTERNAL
#endif

enum {
    VBA_ERR_CODE_OVERFLOW = 6
};

struct ExpectedUInt8 {
    uint16_t err_code;
    uint8_t value;
};

struct ExpectedInt32 {
    uint16_t err_code;
    int32_t value;
};

struct ExpectedInt64 {
    uint16_t err_code;
    int64_t value;
};

struct ExpectedDouble {
    uint16_t err_code;
    /* Keep swiftcall's scalar fields in registers on x86 as well as x64. */
    _Alignas(8) double value;
};

struct ExpectedSingle {
    uint16_t err_code;
    float value;
};

#endif
