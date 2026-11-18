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
// path). Paths are passed through as given (the engine's own file layer maps
// separators; these are the renderer's few direct calls).

#pragma once

#include "D3D8Shim/Win32.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <strings.h>
#include <sys/stat.h>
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
	if (!path || stat(path, &st) != 0)
		return INVALID_FILE_ATTRIBUTES;
	DWORD attributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : 0;
	if (access(path, W_OK) != 0)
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
inline char *_strdup(const char *s) { return strdup(s); }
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
