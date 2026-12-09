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
// docs/headless-milestone.md, batches 25, 27 and 44). Native builds, and
// Windows builds configured with RTS_DEBUG_CRC_WORD_DUMP (the engine's
// CMakeLists adds it then); XferCRC.cpp holds the rest.
#ifdef _WIN32
#include "PreRTS.h"
#else
#include "Precompiled/PreRTSPortable.h"
#endif
#include "Common/CRCWordDump.h"

#include <errno.h>
#include <fcntl.h>
#include <map>
#include <stdlib.h>
#include <string.h>
#include <string>
#ifdef _WIN32
#include <io.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif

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
	// By hand: VC6 has no strtoull.
	if (text[0] < '0' || text[0] > '9')
		return false;
	UnsignedInt value = 0;
	for (const char *c = text; *c != '\0'; ++c)
	{
		if (*c < '0' || *c > '9')
			return false;
		const UnsignedInt digit = UnsignedInt(*c - '0');
		if (value > (0xFFFFFFFFu - digit) / 10u)
			return false;
		value = value * 10u + digit;
	}
	last = value;
	return true;
}

// RTS_CRC_DUMP_FROM (batch 44): the first frame dumped; 0 when unset or not
// a frame number.
UnsignedInt firstFrame()
{
	const char *text = ::getenv("RTS_CRC_DUMP_FROM");
	UnsignedInt first = 0;
	if (text == nullptr || !parseLastFrame(text, first))
		return 0;
	return first;
}

// A new file at NAME, never an existing one: whatever has the name (a stale
// dump, or a symbolic or hard link planted there) is unlinked, which removes
// the name and not what a link points to, and the file is created with
// O_EXCL | O_NOFOLLOW, so the open fails, rather than writing through a link,
// if anything is put there again in between. Prints one line and returns null
// when it cannot be created.
FILE *createFile(const char *name, const char *mode)
{
#ifdef _WIN32
	// Windows (RTS_DEBUG_CRC_WORD_DUMP): the same with the CRT's calls; there
	// is no O_NOFOLLOW (a diagnostic build run by hand, not by the driver).
	if (::_unlink(name) != 0 && errno != ENOENT)
	{
		::fprintf(stderr, "crc dump: FAIL: cannot remove the existing %s: %s; not dumped\n", name, ::strerror(errno));
		return nullptr;
	}
	const int fd = ::_open(name, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
	if (::unlink(name) != 0 && errno != ENOENT)
	{
		::fprintf(stderr, "crc dump: FAIL: cannot remove the existing %s: %s; not dumped\n", name, ::strerror(errno));
		return nullptr;
	}
	const int fd = ::open(name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
#endif
	if (fd < 0)
	{
		::fprintf(stderr, "crc dump: FAIL: cannot create %s: %s; not dumped\n", name, ::strerror(errno));
		return nullptr;
	}
#ifdef _WIN32
	FILE *file = ::_fdopen(fd, mode);
#else
	FILE *file = ::fdopen(fd, mode);
#endif
	if (file == nullptr)
	{
		::fprintf(stderr, "crc dump: FAIL: cannot open %s: %s; not dumped\n", name, ::strerror(errno));
#ifdef _WIN32
		::_close(fd);
#else
		::close(fd);
#endif
	}
	return file;
}
}

namespace CRCWordDump
{
	bool everyFrame(UnsignedInt frame)
	{
		const char *every = ::getenv("RTS_CRC_DUMP_EVERY_FRAME");
		const char *lastText = ::getenv("RTS_CRC_DUMP_FRAME");
		UnsignedInt last = 0;
		if (every == nullptr || strcmp(every, "1") != 0 || lastText == nullptr || !parseLastFrame(lastText, last))
			return false;
		return frame <= last && frame >= firstFrame();
	}

	bool openFiles(UnsignedInt frame, FILE *&words, FILE *&marks)
	{
		words = marks = nullptr;
		const char *prefix = ::getenv("RTS_CRC_DUMP_PREFIX");
		const char *lastText = ::getenv("RTS_CRC_DUMP_FRAME");
		if (prefix == nullptr || lastText == nullptr)
			return false;
		UnsignedInt last = 0;
		if (!parseLastFrame(lastText, last))
		{
			if (!s_refused || s_refusedFrame != lastText)
				::fprintf(stderr, "crc dump: FAIL: RTS_CRC_DUMP_FRAME must be a frame number (0 to 4294967295), not '%s'; "
					"nothing dumped\n", lastText);
			s_refused = true;
			s_refusedFrame = lastText;
			return false;
		}
		if (frame > last || frame < firstFrame())
			return false;
		const unsigned dump = ++s_dumpsOfFrame[frame];
		char name[2048], suffix[32];
		if (dump == 1)
			::snprintf(suffix, sizeof(suffix), ".f%u", frame);
		else
			::snprintf(suffix, sizeof(suffix), ".f%u.%u", frame, dump);
		const int length = ::snprintf(name, sizeof(name), "%s%s.words", prefix, suffix);
		if (length < 0 || size_t(length) >= sizeof(name))
		{
			::fprintf(stderr, "crc dump: FAIL: RTS_CRC_DUMP_PREFIX is too long; not dumped\n");
			return false;
		}
		words = createFile(name, "wb");
		if (words == nullptr)
			return false;
		::snprintf(name, sizeof(name), "%s%s.ctx", prefix, suffix);
		marks = createFile(name, "w");
		if (marks == nullptr)
		{
			::fclose(words);
			words = nullptr;
			::snprintf(name, sizeof(name), "%s%s.words", prefix, suffix);
#ifdef _WIN32
			::_unlink(name);
#else
			::unlink(name);
#endif
			return false;
		}
		return true;
	}
}
