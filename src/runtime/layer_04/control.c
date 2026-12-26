#include "control.h"
#include "files.h"
#include <stdio.h>
#ifndef __wasm__
#include <signal.h>
#endif
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#endif

void vbv_stop(void) {
#ifdef _WIN32
    DebugBreak();
#elif defined(__wasm__)
    __builtin_trap();
#else
    (void)raise(SIGTRAP);
#endif
}

_Noreturn void vbv_end(void) {
    static int ending;
    if(!ending) {
        ending=1;
        (void)vbv_file_close_all();
        (void)fflush(NULL);
    }
    _Exit(0);
}

int32_t vbv_beep(void) {
#ifdef _WIN32
    return Beep(750,100)?0:5;
#else
    if(fputc('\a',stderr)==EOF||fflush(stderr)==EOF)return 57;
    return 0;
#endif
}
