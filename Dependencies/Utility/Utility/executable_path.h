/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 TheSuperHackers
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

// Full path of the running executable, per OS.
#pragma once

#include <stddef.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

// Writes the NUL-terminated executable path into buffer. Returns false, leaving
// buffer empty, when the path is unavailable or does not fit.
inline bool getExecutablePath(char *buffer, size_t size)
{
	if (buffer == NULL || size == 0)
		return false;
	buffer[0] = 0;
#if defined(_WIN32)
	const DWORD length = GetModuleFileNameA(NULL, buffer, (DWORD)size);
	if (length == 0 || length >= size)
	{
		buffer[0] = 0;
		return false;
	}
	return true;
#elif defined(__APPLE__)
	// _NSGetExecutablePath may return a path with symlinks or ".."; it reports the
	// size it needs when the first buffer is too small, and realpath allocates.
	char stackRaw[PATH_MAX];
	char *raw = stackRaw;
	uint32_t rawSize = sizeof(stackRaw);
	if (_NSGetExecutablePath(raw, &rawSize) != 0)
	{
		raw = (char *)malloc(rawSize);
		if (raw == NULL || _NSGetExecutablePath(raw, &rawSize) != 0)
		{
			free(raw);
			return false;
		}
	}
	char *resolved = realpath(raw, NULL);
	const char *path = resolved != NULL ? resolved : raw;
	const size_t length = strlen(path);
	const bool fits = length < size;
	if (fits)
		memcpy(buffer, path, length + 1);
	free(resolved);
	if (raw != stackRaw)
		free(raw);
	return fits;
#elif defined(__linux__)
	const ssize_t length = readlink("/proc/self/exe", buffer, size - 1);
	if (length <= 0 || (size_t)length >= size - 1)
	{
		buffer[0] = 0;
		return false;
	}
	buffer[length] = 0;
	return true;
#else
	#error "getExecutablePath: add an implementation for this operating system"
#endif
}
