#ifdef _WIN32
#define COBJMACROS
#endif
#include "declare.h"
#include "callbacks.h"
#include "internal.h"
#include <stdlib.h>
#include <string.h>

static _Thread_local int32_t last_dll_error;
int32_t vbvrt_declare_last_error(void){return last_dll_error;}
void vbvrt_declare_error_restore(int32_t error){last_dll_error=error;}

int32_t vbv_callback_bind(intptr_t *out,void *entry,_Atomic(uintptr_t) *owner){
 if(!out || !entry || !owner)return 5;
 atomic_store(owner,1);
 *out=(intptr_t)entry;return 0;
}
int32_t vbv_callback_invoke(const _Atomic(uintptr_t) *owner,VbaCallbackCall call,void *out,void **arguments){
#ifdef _WIN32
 DWORD system_error=GetLastError();
#endif
 if(!owner || !atomic_load(owner) || !call){
#ifdef _WIN32
  SetLastError(system_error);
#endif
  return 5;
 }
 int32_t dll_error=last_dll_error;
 VbaErrState saved=vbvrt_err_save();int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
 int32_t status=call(error,out,arguments);
 vbvrt_err_restore(saved);vbv_invocation_error_pop(previous);last_dll_error=dll_error;
#ifdef _WIN32
 SetLastError(system_error);
#endif
 return status;
}
#ifndef _WIN32
int32_t vbv_declare_begin_cached(void **activation,VbaDeclareCall *storage,VbaDeclareSite *site){
 (void)activation;(void)storage;(void)site;return 453;
}
int32_t vbv_declare_resolve(void *activation,void **function,const uint16_t *lib,const char *entry,uint64_t count){
 (void)activation;(void)function;(void)lib;(void)entry;(void)count;return 453;
}
uint32_t vbv_declare_codepage(void *activation){(void)activation;return 0;}
void vbv_declare_capture_error(void *activation){(void)activation;}
void vbv_declare_finish(void **activation){if(activation)*activation=NULL;}
void vbv_declare_clear(void){last_dll_error=0;}
#else
typedef struct Export {struct Export *next;FARPROC address;char name[];} Export;
typedef struct Library {
    struct Library *next;
    HMODULE module;
    _Atomic(size_t) references;
    Export *exports;
    uint16_t name[];
} Library;
typedef VbaDeclareCall DeclareCall;
static Library *libraries;
static uint64_t library_generation;
/* The project cache is shared by Declare calls from callback worker threads.
   Loader callbacks can reenter it on the same thread, so use a recursive lock. */
static INIT_ONCE library_lock_once=INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION library_lock;
static BOOL CALLBACK initialize_library_lock(PINIT_ONCE once,PVOID parameter,PVOID *context){
 (void)once;(void)parameter;(void)context;InitializeCriticalSection(&library_lock);return TRUE;
}
static void lock_libraries(void){
 InitOnceExecuteOnce(&library_lock_once,initialize_library_lock,NULL,NULL);EnterCriticalSection(&library_lock);
}
static void release_library(Library *library) {
    if (
        !library ||
        atomic_fetch_sub_explicit(&library->references, 1, memory_order_acq_rel) != 1
    ) return;
    /* The cache and every resolved activation own a reference. Only the last
       release can unload code and reenter; warm finishes need no lock/guard. */
    VbaErrState saved = vbvrt_err_save();
    int32_t dll_error = last_dll_error;
    int32_t error[4] = {0};
    void *previous = vbv_invocation_error_push(error);
    /* Keep the library-lock/Windows-loader-lock order used by resolution.
       A DLL detach callback may resolve another Declare on this thread. */
    lock_libraries();
    Export *entry = library->exports;
    while (entry) {
        Export *next = entry->next;
        free(entry);
        entry = next;
    }
    HMODULE module = library->module;
    free(library);
    if (module) FreeLibrary(module);
    LeaveCriticalSection(&library_lock);
    vbvrt_err_restore(saved);
    vbv_invocation_error_pop(previous);
    last_dll_error = dll_error;
}
static int32_t resolve(
    DeclareCall *call, const uint16_t *lib, const char *entry,
    const char *name, FARPROC *address
) {
    Library *library = libraries;
    for (; library; library = library->next) {
        if (!wcscmp((const WCHAR *)lib, (const WCHAR *)library->name)) break;
    }
    int fresh = library == NULL;
    uint64_t generation = library_generation;
    if (fresh) {
        size_t length = wcslen((const WCHAR *)lib);
        if (length > (SIZE_MAX - sizeof(Library)) / sizeof(uint16_t) - 1) return 7;
        library = malloc(sizeof(*library) + (length + 1) * sizeof(uint16_t));
        if (!library) return 7;
        *library = (Library){.references = 1};
        memcpy(library->name, lib, (length + 1) * sizeof(uint16_t));
        call->library = library;
        library->module = LoadLibraryW((const WCHAR *)lib);
        if (!library->module) {
            DWORD error = GetLastError();
            call->last_error = (int32_t)error;
            return error == ERROR_MOD_NOT_FOUND || error == ERROR_FILE_NOT_FOUND ||
                error == ERROR_PATH_NOT_FOUND ? 53 : 48;
        }
    } else {
        atomic_fetch_add_explicit(&library->references, 1, memory_order_relaxed);
        call->library = library;
    }
    for (Export *cached = library->exports; cached; cached = cached->next) {
        if (!strcmp(entry, cached->name)) {
            *address = cached->address;
            return 0;
        }
    }
    FARPROC found = GetProcAddress(library->module, name);
    if (!found) {
        call->last_error = (int32_t)GetLastError();
        return 453;
    }
    size_t length = strlen(entry);
    if (length > SIZE_MAX - sizeof(Export) - 1) return 7;
    Export *cached = malloc(sizeof(*cached) + length + 1);
    if (!cached) return 7;
    *cached = (Export){.next = library->exports, .address = found};
    memcpy(cached->name, entry, length + 1);
    library->exports = cached;
    /* A reentrant clear retires the old generation. Its active calls keep their
       entries alive, but cannot republish them into the new project cache. */
    if (fresh && generation == library_generation) {
        atomic_fetch_add_explicit(&library->references, 1, memory_order_relaxed);
        library->next = libraries;
        libraries = library;
    }
    *address = found;
    return 0;
}
void vbv_declare_clear(void){
 lock_libraries();
 Library *list=libraries;libraries=NULL;library_generation++;
 VbaErrState saved=vbvrt_err_save();int32_t error[4]={0};void *previous=vbv_invocation_error_push(error);
 while(list){Library *next=list->next;list->next=NULL;release_library(list);list=next;}
 vbvrt_err_restore(saved);vbv_invocation_error_pop(previous);last_dll_error=0;
 LeaveCriticalSection(&library_lock);
}
void vbv_declare_capture_error(void *activation){
 DWORD error=GetLastError();DeclareCall *call=activation;call->last_error=(int32_t)error;last_dll_error=(int32_t)error;
}
void vbv_declare_finish(void **activation) {
    if (!activation || !*activation) return;
    DeclareCall *call = *activation;
    *activation = NULL;
    int32_t captured = call->last_error;
    release_library(call->library);
    last_dll_error = captured;
}
static int32_t export_name(const char *entry,const char **name){
 *name=entry;
 if(*entry!='#')return 0;
 unsigned ordinal=0;const char *digit=entry+1;if(!*digit)return 5;
 for(;*digit;digit++){if(*digit<'0' || *digit>'9' || ordinal>6553)return 5;ordinal=ordinal*10+(unsigned)(*digit-'0');if(ordinal>65535)return 5;}
 if(!ordinal)return 5;*name=MAKEINTRESOURCEA(ordinal);return 0;
}
int32_t vbv_declare_begin_cached(
    void **activation, VbaDeclareCall *storage, VbaDeclareSite *site
) {
    if (!activation || !storage || !site) return 5;
    uint32_t codepage = atomic_load_explicit(&site->codepage, memory_order_relaxed);
    if (!codepage) {
        codepage = GetACP();
        atomic_store_explicit(&site->codepage, codepage, memory_order_relaxed);
    }
    *storage = (DeclareCall){
        .site = site, .codepage = codepage, .last_error = last_dll_error
    };
    *activation = storage;
    return 0;
}
uint32_t vbv_declare_codepage(void *activation){return ((DeclareCall*)activation)->codepage;}
int32_t vbv_declare_resolve(
    void *activation, void **function, const uint16_t *lib,
    const char *entry, uint64_t count
) {
    if (!activation || !function || !lib || !*lib || !entry || !*entry) return 5;
    (void)count;
    DeclareCall *call = activation;
    if (call->library) return 5;
    lock_libraries();
    VbaDeclareSite *site = call->site;
    uint64_t generation = library_generation;
    if (site->generation == generation && site->library) {
        Library *library = site->library;
        atomic_fetch_add_explicit(&library->references, 1, memory_order_relaxed);
        call->library = library;
        void *address = site->function;
        LeaveCriticalSection(&library_lock);
        *function = address;
        return 0;
    }

    /* Only a cold lookup can invoke application code through the loader. */
    VbaErrState saved = vbvrt_err_save();
    int32_t error[4] = {0};
    void *previous = vbv_invocation_error_push(error);
    const char *name = NULL;
    FARPROC address = NULL;
    int32_t status = export_name(entry, &name);
    if (!status) status = resolve(call, lib, entry, name, &address);
    /* Loader callbacks may clear the project or resolve this site recursively.
       Only publish a successful entry still owned by the current generation. */
    if (!status && generation == library_generation) {
        site->generation = generation;
        site->library = call->library;
        site->function = (void *)address;
    }
    LeaveCriticalSection(&library_lock);
    vbvrt_err_restore(saved);
    vbv_invocation_error_pop(previous);
    if (status) return status;
    *function = (void *)address;
    return 0;
}
#endif
