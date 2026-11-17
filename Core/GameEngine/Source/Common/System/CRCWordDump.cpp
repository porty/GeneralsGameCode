/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

// CRCWordDump.cpp: the files of the native CRC word dump (Common/CRCWordDump.h;
// docs/headless-milestone.md, batches 25 and 27). Native builds only (the
// engine's CMakeLists adds it when not WIN32); XferCRC.cpp holds the rest.
#include "Precompiled/PreRTSPortable.h"
#include "Common/CRCWordDump.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <string>
#include <unistd.h>

namespace
{
// How many dumps each frame has had in this process: a second logic CRC of
// the same frame goes to <prefix>.f<frame>.2, not over the first (debug
// builds compute one at frame 0 in DeepCRCSanityCheck::reset, GameEngine.cpp,
// after a game's objects are gone: it overwrote the game's frame-0 dump).
std::map<UnsignedInt, unsigned> s_dumpsOfFrame;

// One message per distinct refused RTS_CRC_DUMP_FRAME, not one per CRC.
bool s_refused = false;
std::string s_refusedFrame;

// RTS_CRC_DUMP_FRAME as a frame number: decimal digits only, at most
// 4294967295. Anything else (-1, 5x, " 5", "") is refused.
bool parseLastFrame(const char *text, UnsignedInt &last)
{
	if (text[0] < '0' || text[0] > '9')
		return false;
	char *end = nullptr;
	errno = 0;
	const unsigned long long value = std::strtoull(text, &end, 10);
	if (*end != '\0' || errno != 0 || value > 0xFFFFFFFFull)
		return false;
	last = static_cast<UnsignedInt>(value);
	return true;
}

// A new file at NAME, never an existing one: whatever has the name (a stale
// dump, or a symbolic or hard link planted there) is unlinked, which removes
// the name and not what a link points to, and the file is created with
// O_EXCL | O_NOFOLLOW, so the open fails, rather than writing through a link,
// if anything is put there again in between. Prints one line and returns null
// when it cannot be created.
FILE *createFile(const char *name, const char *mode)
{
	if (::unlink(name) != 0 && errno != ENOENT)
	{
		std::fprintf(stderr, "crc dump: FAIL: cannot remove the existing %s: %s; not dumped\n", name, std::strerror(errno));
		return nullptr;
	}
	const int fd = ::open(name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (fd < 0)
	{
		std::fprintf(stderr, "crc dump: FAIL: cannot create %s: %s; not dumped\n", name, std::strerror(errno));
		return nullptr;
	}
	FILE *file = ::fdopen(fd, mode);
	if (file == nullptr)
	{
		std::fprintf(stderr, "crc dump: FAIL: cannot open %s: %s; not dumped\n", name, std::strerror(errno));
		::close(fd);
	}
	return file;
}
}

namespace CRCWordDump
{
	bool openFiles(UnsignedInt frame, FILE *&words, FILE *&marks)
	{
		words = marks = nullptr;
		const char *prefix = std::getenv("RTS_CRC_DUMP_PREFIX");
		const char *lastText = std::getenv("RTS_CRC_DUMP_FRAME");
		if (prefix == nullptr || lastText == nullptr)
			return false;
		UnsignedInt last = 0;
		if (!parseLastFrame(lastText, last))
		{
			if (!s_refused || s_refusedFrame != lastText)
				std::fprintf(stderr, "crc dump: FAIL: RTS_CRC_DUMP_FRAME must be a frame number (0 to 4294967295), not '%s'; "
					"nothing dumped\n", lastText);
			s_refused = true;
			s_refusedFrame = lastText;
			return false;
		}
		if (frame > last)
			return false;
		const unsigned dump = ++s_dumpsOfFrame[frame];
		char name[2048], suffix[32];
		if (dump == 1)
			std::snprintf(suffix, sizeof(suffix), ".f%u", frame);
		else
			std::snprintf(suffix, sizeof(suffix), ".f%u.%u", frame, dump);
		const int length = std::snprintf(name, sizeof(name), "%s%s.words", prefix, suffix);
		if (length < 0 || size_t(length) >= sizeof(name))
		{
			std::fprintf(stderr, "crc dump: FAIL: RTS_CRC_DUMP_PREFIX is too long; not dumped\n");
			return false;
		}
		words = createFile(name, "wb");
		if (words == nullptr)
			return false;
		std::snprintf(name, sizeof(name), "%s%s.ctx", prefix, suffix);
		marks = createFile(name, "w");
		if (marks == nullptr)
		{
			std::fclose(words);
			words = nullptr;
			std::snprintf(name, sizeof(name), "%s%s.words", prefix, suffix);
			::unlink(name);
			return false;
		}
		return true;
	}
}
