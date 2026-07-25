/* wchar.h -- shim that adds the POSIX wcwidth() declaration missing
   from the MinGW CRT. */

#ifndef WIN32_SHIM_WCHAR_H
#define WIN32_SHIM_WCHAR_H

#include_next <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

int wcwidth( wchar_t ucs );

#ifdef __cplusplus
}
#endif

#endif
