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

// Win32 file copy and error text for native (non-Windows) builds: CopyFile, and
// GetLastError/FormatMessage over errno for the messages shown after a failed
// copy or delete. Include it only where those calls are used, natively.
// Paths may use '\\' as the engine writes them; it is a separator here.
#pragma once

#ifndef _WIN32

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <wchar.h>

inline std::string fileApiNativePath(const char *path)
{
	std::string native(path ? path : "");
	for (size_t i = 0; i < native.size(); ++i)
		if (native[i] == '\\')
			native[i] = '/';
	return native;
}

// CopyFile: nonzero on success. With failIfExists an existing destination is an
// error (EEXIST), as ERROR_FILE_EXISTS on Windows; otherwise it is replaced.
inline int CopyFile(const char *source, const char *destination, int failIfExists)
{
	FILE *in = fopen(fileApiNativePath(source).c_str(), "rb");
	if (in == NULL)
		return 0;
	FILE *out = fopen(fileApiNativePath(destination).c_str(), failIfExists ? "wbx" : "wb");
	if (out == NULL)
	{
		const int error = errno;
		fclose(in);
		errno = error;
		return 0;
	}
	char buffer[16384];
	size_t n;
	bool ok = true;
	while ((n = fread(buffer, 1, sizeof(buffer), in)) > 0)
	{
		if (fwrite(buffer, 1, n, out) != n)
		{
			ok = false;
			break;
		}
	}
	const int error = errno;
	if (ferror(in))
		ok = false;
	fclose(in);
	if (fclose(out) != 0)
		ok = false;
	if (!ok)
		errno = error ? error : EIO;
	return ok ? 1 : 0;
}
#define CopyFileA CopyFile

// GetLastError: the errno of the failed call before it.
inline unsigned long GetLastError() { return (unsigned long)errno; }

#ifndef FORMAT_MESSAGE_FROM_SYSTEM
#define FORMAT_MESSAGE_FROM_SYSTEM 0x00001000
#endif

// FormatMessage with FORMAT_MESSAGE_FROM_SYSTEM: the system text for an errno
// value. Returns the characters written without the terminator, 0 on failure.
inline unsigned long FormatMessage(unsigned long, const void *, unsigned long error, unsigned long,
	char *buffer, unsigned long size, void *)
{
	if (buffer == NULL || size == 0)
		return 0;
	snprintf(buffer, size, "%s", strerror((int)error));
	return (unsigned long)strlen(buffer);
}
#define FormatMessageA FormatMessage

inline unsigned long FormatMessageW(unsigned long, const void *, unsigned long error, unsigned long,
	wchar_t *buffer, unsigned long size, void *)
{
	if (buffer == NULL || size == 0)
		return 0;
	const char *text = strerror((int)error);
	unsigned long i = 0;
	for (; text[i] != '\0' && i + 1 < size; ++i)
		buffer[i] = (wchar_t)(unsigned char)text[i];
	buffer[i] = L'\0';
	return i;
}

#endif // !_WIN32
