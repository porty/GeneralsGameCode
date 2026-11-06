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

// System information the engine reads through Win32 for logs, replay headers and
// LAN names, for native (non-Windows) builds: memory status, the computer name
// and the user name. Include it only where the Win32 call is used, natively.
#pragma once

#ifndef _WIN32

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/sysinfo.h>
#endif

// GlobalMemoryStatus: the fields the engine logs. Values are bytes, saturated to
// 32 bits as the Win32 MEMORYSTATUS of a 32-bit process; zero where unknown.
struct MEMORYSTATUS
{
	uint32_t dwLength;
	uint32_t dwMemoryLoad;
	uint32_t dwTotalPhys;
	uint32_t dwAvailPhys;
	uint32_t dwTotalPageFile;
	uint32_t dwAvailPageFile;
	uint32_t dwTotalVirtual;
	uint32_t dwAvailVirtual;
};

inline uint32_t memoryStatusSaturate(uint64_t bytes)
{
	return bytes > UINT32_MAX ? UINT32_MAX : (uint32_t)bytes;
}

inline void GlobalMemoryStatus(MEMORYSTATUS *status)
{
	memset(status, 0, sizeof(*status));
	status->dwLength = sizeof(*status);
#if defined(__linux__)
	struct sysinfo info;
	if (sysinfo(&info) == 0)
	{
		const uint64_t unit = info.mem_unit ? info.mem_unit : 1;
		status->dwTotalPhys = memoryStatusSaturate(info.totalram * unit);
		status->dwAvailPhys = memoryStatusSaturate(info.freeram * unit);
		status->dwTotalPageFile = memoryStatusSaturate(info.totalswap * unit);
		status->dwAvailPageFile = memoryStatusSaturate(info.freeswap * unit);
		status->dwTotalVirtual = status->dwTotalPhys;
		status->dwAvailVirtual = status->dwAvailPhys;
		if (info.totalram != 0)
			status->dwMemoryLoad = (uint32_t)(100 - (uint64_t)info.freeram * 100 / info.totalram);
	}
#endif
}

#ifndef MAX_COMPUTERNAME_LENGTH
#define MAX_COMPUTERNAME_LENGTH 15
#endif
#ifndef UNLEN
#define UNLEN 256
#endif

// Copies text into buffer (size in characters, including the terminator) as the
// Win32 name functions do: on success *size is the length without the
// terminator and the result nonzero; when it does not fit, *size is the length
// needed with the terminator and the result zero.
inline int systemInfoCopyName(const char *text, char *buffer, unsigned long *size)
{
	const size_t length = strlen(text);
	if (buffer == NULL || length + 1 > *size)
	{
		*size = (unsigned long)(length + 1);
		return 0;
	}
	memcpy(buffer, text, length + 1);
	*size = (unsigned long)length;
	return 1;
}

// GetComputerName: the host name, cut at the first dot. Windows limits NetBIOS
// names to MAX_COMPUTERNAME_LENGTH, so a longer host name fails as there.
template <typename SizeType>
inline int GetComputerName(char *buffer, SizeType *size)
{
	char host[256];
	if (gethostname(host, sizeof(host)) != 0)
		return 0;
	host[sizeof(host) - 1] = '\0';
	if (char *dot = strchr(host, '.'))
		*dot = '\0';
	unsigned long n = (unsigned long)*size;
	const int ok = systemInfoCopyName(host, buffer, &n);
	*size = (SizeType)n;
	return ok;
}
#define GetComputerNameA GetComputerName

// GetUserName: the login name ($USER, then getlogin). Unlike GetComputerName the
// Win32 call counts the terminator in *size on success.
template <typename SizeType>
inline int GetUserName(char *buffer, SizeType *size)
{
	const char *name = getenv("USER");
	if (name == NULL || *name == '\0')
		name = getlogin();
	if (name == NULL)
		return 0;
	unsigned long n = (unsigned long)*size;
	const int ok = systemInfoCopyName(name, buffer, &n);
	*size = (SizeType)(ok ? n + 1 : n);
	return ok;
}
#define GetUserNameA GetUserName

#endif // !_WIN32
