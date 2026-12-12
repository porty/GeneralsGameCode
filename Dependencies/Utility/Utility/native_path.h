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

// The engine's paths use '\\' between their parts; for the Win32 calls given
// one natively it is a separator (batch 48b: DeleteFile did this, _access,
// GetFileAttributes and CreateDirectory took it as part of a name).
#pragma once

#ifndef _WIN32

#include <errno.h>
#include <stddef.h>

struct RtsNativePath
{
	char path[4096];	///< PATH with '/' for each '\\'; empty when it does not fit
	bool fits;

	explicit RtsNativePath(const char *given) : fits(true)
	{
		size_t i = 0;
		for (; given && given[i] != '\0' && i + 1 < sizeof(path); ++i)
			path[i] = given[i] == '\\' ? '/' : given[i];
		path[i] = '\0';
		if (given && given[i] != '\0')
		{
			path[0] = '\0';
			fits = false;
			errno = ENAMETOOLONG;
		}
	}
};

#endif // !_WIN32
