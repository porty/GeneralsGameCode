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

// <io.h> (the MSVC low-level I/O header) for native builds of the renderer:
// FramGrab.cpp includes it for _access; the POSIX equivalents are
// <unistd.h> and <fcntl.h>.

#pragma once

#include "Utility/native_path.h"
#include <fcntl.h>
#include <unistd.h>

/// _access(PATH, MODE): 0 when PATH exists (MODE 0) or allows MODE (2
/// write, 4 read, 6 both: the POSIX W_OK / R_OK bits), else -1. A '\\' is a
/// separator.
inline int _access(const char *path, int mode)
{
	const RtsNativePath native(path);
	return native.fits ? access(native.path, mode & (R_OK | W_OK)) : -1;
}
