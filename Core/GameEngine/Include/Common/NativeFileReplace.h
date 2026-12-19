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

// FILE: NativeFileReplace.h //////////////////////////////////////////////////////////////////////
// A file written whole or not at all, native builds only (batch 48c; until then NativeSaveFile.cpp's
// own): the save games and the user's map cache.
////////////////////////////////////////////////////////////////////////////////////////////////////
#pragma once

#ifndef _WIN32

#include <stdio.h>
#include <string>

/// Writes the file PATH at a new file beside it, PATH.part, which takes its place once it is whole
/// on the disk and closed. close() must be called for each open() that gave a file.
class NativeFileReplace
{
public:
	/// The file to write, or null when there can be none or when the file that is there cannot be
	/// written. SWEEP: what earlier runs left for other files of the folder goes too, all that is
	/// named "*SWEEP.part" (the save folder's ".sav").
	FILE *open( const char *path, const char *sweep = nullptr );

	/// Closes it: it becomes PATH when WRITTEN and when nothing failed, and is removed otherwise.
	/// Returns whether PATH is the new file.
	bool close( bool written );

private:
	FILE *m_file = nullptr;
	std::string m_target;	///< PATH, or where a link of that name leads
	std::string m_part;		///< the file it is written at
};

/// Removes the file PATH if it is a regular file that begins with START (no link is followed and
/// no pipe waited for).
void nativeRemoveFileStarting( const char *path, const char *start );

#endif
