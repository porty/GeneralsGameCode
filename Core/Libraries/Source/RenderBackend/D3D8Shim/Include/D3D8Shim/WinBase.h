/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// The kernel32 string and file names (a winbase.h subset) and the MSVC C
// runtime names the renderer's units use, for native builds: implemented
// here, inline, with their Windows semantics (lstrcpyn copies at most
// MAXLENGTH - 1 characters and always terminates; lstrcmpi compares without
// case; GetFileAttributes answers INVALID_FILE_ATTRIBUTES for a missing
// path). A '\\' in a path is a separator (batch 48b: Utility/native_path.h), as
// the engine's own file layer has it; these are the renderer's few direct calls.

#pragma once

#include "D3D8Shim/Win32.h"
#include "Utility/native_path.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <ctime>
#include <unistd.h>

#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define FILE_ATTRIBUTE_READONLY 0x00000001
#define FILE_ATTRIBUTE_DIRECTORY 0x00000010
#define FILE_ATTRIBUTE_NORMAL 0x00000080

inline LPSTR lstrcpyA(LPSTR dst, LPCSTR src) { return std::strcpy(dst, src); }
inline LPSTR lstrcpynA(LPSTR dst, LPCSTR src, int maxLength)
{
	if (maxLength <= 0)
		return dst;
	int i = 0;
	for (; i < maxLength - 1 && src[i]; ++i)
		dst[i] = src[i];
	dst[i] = '\0';
	return dst;
}
inline LPSTR lstrcatA(LPSTR dst, LPCSTR src) { return std::strcat(dst, src); }
inline int lstrlenA(LPCSTR s) { return s ? int(std::strlen(s)) : 0; }
inline int lstrcmpA(LPCSTR a, LPCSTR b) { return std::strcmp(a, b); }
inline int lstrcmpiA(LPCSTR a, LPCSTR b) { return strcasecmp(a, b); }
#define lstrcpy lstrcpyA
#define lstrcpyn lstrcpynA
#define lstrcat lstrcatA
#define lstrlen lstrlenA
#define lstrcmp lstrcmpA
#define lstrcmpi lstrcmpiA

/// NUMBER * NUMERATOR / DENOMINATOR in 64 bits, rounded half away from zero
/// as Windows' MulDiv; -1 for a zero denominator or a result beyond 32 bits.
inline int MulDiv(int number, int numerator, int denominator)
{
	if (denominator == 0)
		return -1;
	int64_t p = int64_t(number) * numerator, d = denominator;
	if (d < 0)
		p = -p, d = -d;
	const int64_t q = p >= 0 ? (p + d / 2) / d : -((-p + d / 2) / d);
	return (q > INT32_MAX || q < INT32_MIN) ? -1 : int(q);
}

inline DWORD GetFileAttributesA(LPCSTR path)
{
	struct stat st;
	const RtsNativePath native(path);
	if (!path || !native.fits || stat(native.path, &st) != 0)
		return INVALID_FILE_ATTRIBUTES;
	DWORD attributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : 0;
	if (access(native.path, W_OK) != 0)
		attributes |= FILE_ATTRIBUTE_READONLY;
	return attributes ? attributes : FILE_ATTRIBUTE_NORMAL;
}
#define GetFileAttributes GetFileAttributesA

/// The current directory into BUFFER (BUFFERLENGTH characters with the
/// terminator): its length without the terminator, or the length needed with
/// it when BUFFER is too small, 0 on failure.
inline DWORD GetCurrentDirectoryA(DWORD bufferLength, LPSTR buffer)
{
	char path[4096];
	if (!getcwd(path, sizeof(path)))
		return 0;
	const size_t n = std::strlen(path);
	if (!buffer || bufferLength <= n)
		return DWORD(n + 1);
	std::memcpy(buffer, path, n + 1);
	return DWORD(n);
}
#define GetCurrentDirectory GetCurrentDirectoryA

// MSVC C runtime names
/// Null for null, as Microsoft's: a particle emitter without a user string is
/// cloned when the fog of war hides a building that has one (batch 49).
inline char *_strdup(const char *s) { return s ? strdup(s) : nullptr; }
inline char *_strupr(char *s)
{
	for (char *p = s; *p; ++p)
		*p = char(std::toupper(static_cast<unsigned char>(*p)));
	return s;
}
#ifndef strupr
#define strupr _strupr
#endif
inline int _finite(double x) { return std::isfinite(x) ? 1 : 0; }

// The W3D device layer's (batch 35): W3DShaderManager reads shader files into
// process heap memory, W3DScreenshot names files by the local time and hands
// buffers between threads by pointer exchange. Windows semantics: HeapAlloc
// with HEAP_ZERO_MEMORY zeroes, HeapFree of null succeeds; GetLocalTime
// gives the local calendar time to the millisecond (wDayOfWeek 0 = Sunday);
// the pointer exchanges are full barriers returning the previous value.
#define HEAP_ZERO_MEMORY 0x00000008
inline HANDLE GetProcessHeap()
{
	static char heap;	// a handle, never dereferenced
	return &heap;
}
inline LPVOID HeapAlloc(HANDLE heap, DWORD flags, SIZE_T bytes)
{
	if (!heap)
		return nullptr;
	return (flags & HEAP_ZERO_MEMORY) ? std::calloc(1, bytes ? bytes : 1) : std::malloc(bytes ? bytes : 1);
}
inline BOOL HeapFree(HANDLE heap, DWORD, LPVOID memory)
{
	if (!heap)
		return FALSE;
	std::free(memory);
	return TRUE;
}

typedef struct _SYSTEMTIME
{
	WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
} SYSTEMTIME, *PSYSTEMTIME, *LPSYSTEMTIME;
inline void GetLocalTime(LPSYSTEMTIME st)
{
	timeval now = {};
	gettimeofday(&now, nullptr);
	const time_t seconds = now.tv_sec;
	tm local = {};
	localtime_r(&seconds, &local);
	st->wYear = WORD(local.tm_year + 1900);
	st->wMonth = WORD(local.tm_mon + 1);
	st->wDayOfWeek = WORD(local.tm_wday);
	st->wDay = WORD(local.tm_mday);
	st->wHour = WORD(local.tm_hour);
	st->wMinute = WORD(local.tm_min);
	st->wSecond = WORD(local.tm_sec);
	st->wMilliseconds = WORD(now.tv_usec / 1000);
}

inline PVOID InterlockedExchangePointer(PVOID volatile *target, PVOID value)
{
	return __atomic_exchange_n(target, value, __ATOMIC_SEQ_CST);
}
inline PVOID InterlockedCompareExchangePointer(PVOID volatile *destination, PVOID exchange, PVOID comparand)
{
	__atomic_compare_exchange_n(destination, &comparand, exchange, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
	return comparand;
}

// W3DScreenshot writes into a directory it creates (CreateDirectory, inline:
// FALSE when the directory already exists or cannot be made) and saves on a
// thread of its own (CreateThread / CloseHandle: declared only; natively the
// device layer's link names them, docs/renderer-backend-design.md, section 9).
typedef struct _SECURITY_ATTRIBUTES *LPSECURITY_ATTRIBUTES;
typedef DWORD (*LPTHREAD_START_ROUTINE)(LPVOID parameter);
inline BOOL CreateDirectoryA(LPCSTR path, LPSECURITY_ATTRIBUTES)
{
	const RtsNativePath native(path);
	return path && native.fits && mkdir(native.path, 0777) == 0 ? TRUE : FALSE;
}
#define CreateDirectory CreateDirectoryA
HANDLE CreateThread(LPSECURITY_ATTRIBUTES attributes, SIZE_T stackSize, LPTHREAD_START_ROUTINE start, LPVOID parameter,
	DWORD flags, LPDWORD threadId);
BOOL CloseHandle(HANDLE handle);

// W3DDisplay's debug statistics name the executable: defined by Source/Win32.cpp
// over Utility/executable_path.h, for the process's own module (null) only.
// Windows' rule (Vista and later): a buffer too small gets the path truncated
// and terminated, and the call returns SIZE.
DWORD GetModuleFileNameA(HMODULE module, LPSTR buffer, DWORD size);
#define GetModuleFileName GetModuleFileNameA
