#ifndef MINGW_SQLITE_COMPAT_H
#define MINGW_SQLITE_COMPAT_H

/*
 * MinGW.org GCC 6.3.0 ships libkernel32.a with GetTickCount64,
 * but its older winbase.h omits the prototype. Declare it here
 * so the official unmodified SQLite3 amalgamation compiles cleanly.
 */
#include <windows.h>
WINBASEAPI ULONGLONG WINAPI GetTickCount64(void);

#endif /* MINGW_SQLITE_COMPAT_H */
