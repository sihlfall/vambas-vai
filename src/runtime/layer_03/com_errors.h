#ifndef VBA_COM_ERRORS_H
#define VBA_COM_ERRORS_H
#ifdef _WIN32
#include <stdint.h>
#include <windows.h>
#include <oleauto.h>

/* Snapshot native Err into fresh zeroed EXCEPINFO storage. The caller owns its
   BSTRs. Returns DISP_E_EXCEPTION, or E_OUTOFMEMORY on preparation failure. */
HRESULT com_exception_info(EXCEPINFO *out,int32_t status);
/* On success, moves an owned native exception into a fresh IErrorInfo reference and
   zeros the exception. On allocation failure, leaves the exception owned by
   the caller and the output NULL. Returns S_OK or E_OUTOFMEMORY. */
HRESULT com_error_info_take(IErrorInfo **out,EXCEPINFO *exception,REFIID iid);
/* Produce an owned IErrorInfo snapshot and, when requested, an independent
   EXCEPINFO copy. Returns DISP_E_EXCEPTION or a preparation failure; fresh
   *info remains NULL on failure. */
HRESULT com_exception_snapshot(EXCEPINFO *out,IErrorInfo **info,int32_t status,REFIID iid);
/* These helpers never publish thread error info. Callers choose their HRESULT
   policy and call SetErrorInfo only after foreign cleanup, before restoring
   the caller's native Err/provenance state. */
#endif
#endif
