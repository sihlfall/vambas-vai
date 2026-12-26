#ifndef VBA_TESTING_H
#define VBA_TESTING_H
#include "objects.h"
/* Private virtual-library handles. They are never exposed as Automation COM
   pointers. The test protocol and registration table are framework-neutral. */
typedef VbaObjectArg VbaTestArg;
typedef struct {int32_t number,procedure,statement,offset;} VbaTestError;
typedef int32_t (*VbaTestProc)(VbaTestError *);
typedef struct {const char *id;VbaTestProc invoke;int32_t ignored;} VbaTestEntry;
typedef struct {const char *id;VbaTestProc initialize,cleanup,before,after;int32_t count;const VbaTestEntry *tests;} VbaTestSuite;
_Static_assert(sizeof(VbaTestArg)==VBA_ABI_LAYOUT(24,12,12) && offsetof(VbaTestArg,value)==VBA_ABI_LAYOUT(16,8,8),"test argument layout");
_Static_assert(sizeof(VbaTestEntry)==VBA_ABI_LAYOUT(24,12,12) && offsetof(VbaTestEntry,ignored)==VBA_ABI_LAYOUT(16,8,8),"test entry layout");
_Static_assert(sizeof(VbaTestSuite)==VBA_ABI_LAYOUT(56,28,28) && offsetof(VbaTestSuite,tests)==VBA_ABI_LAYOUT(48,24,24),"test suite layout");
_Static_assert(sizeof(VbaTestError)==16,"test error layout");
int32_t vbv_test_assert(
    VbaObject *receiver, int32_t method, int32_t count, const VbaTestArg *args, int32_t procedure,
    int32_t statement, int32_t offset, const VbaLocale *conversion_locale
);
/* Internal runner entry; the higher vbv_test_main wrapper performs host startup. */
VBA_INTERNAL int32_t vbvrt_test_run(int32_t argc, char **argv, int32_t count, const VbaTestSuite *suites);
#endif
