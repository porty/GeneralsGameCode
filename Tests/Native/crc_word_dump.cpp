// The CRC word dump's files (Common/CRCWordDump.h, CRCWordDump.cpp;
// docs/headless-milestone.md, batch 27), through the production XferCRC and
// the dump's hooks, without the driver (whose own checks and clean-up
// crc_dump_links_test.sh covers):
//  - a symbolic link, a dangling one and a hard link planted at a dump's name
//    are replaced, never written through (their targets keep their contents,
//    and a dangling link's target is not created);
//  - a second dump of the same frame goes to <prefix>.f<frame>.2, the first
//    is kept, and each .ctx ends with its own CRC;
//  - RTS_CRC_DUMP_FRAME is a plain frame number: -1, 5x, " 5", "+5", "" and
//    a value past 2^32 - 1 dump nothing and say so on stderr;
//  - a dump that cannot be created (its directory missing) says so on stderr.
//
//   native_crc_word_dump_test SCRATCH
#include "Headless/headless_startup.h"

#include "Common/CRCWordDump.h"
#include "Common/XferCRC.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace {

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

std::string readFile(const std::string &path)
{
	std::ifstream in(path, std::ios::binary);
	std::stringstream s;
	s << in.rdbuf();
	return s.str();
}

void writeFile(const std::string &path, const std::string &text)
{
	std::ofstream(path, std::ios::binary) << text;
}

bool exists(const std::string &path)
{
	struct stat st;
	return lstat(path.c_str(), &st) == 0;
}

// A regular file (not a link) with one name.
bool plainFile(const std::string &path)
{
	struct stat st;
	return lstat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_nlink == 1;
}

// stderr into a file while F runs; what was written.
template <class F> std::string captureStderr(const std::string &file, F f)
{
	std::fflush(stderr);
	const int saved = dup(2);
	const int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
	dup2(fd, 2);
	close(fd);
	f();
	std::fflush(stderr);
	dup2(saved, 2);
	close(saved);
	return readFile(file);
}

// One logic CRC of FRAME as GameLogic::getCRC makes it: the XferCRC opened,
// the dump begun, COUNT words added, the CRC read and the dump ended. Returns
// the CRC (getCRC's byte order, as "end crc" prints it).
UnsignedInt oneCRC(UnsignedInt frame, int count)
{
	XferCRC xfer;
	xfer.open("crc_word_dump_test");
	CRC_DUMP_BEGIN(true, frame, &xfer)
	for (int i = 0; i < count; ++i)
	{
		UnsignedInt word = 0x9E3779B9u * UnsignedInt(i + 1) + frame;
		xfer.xferUnsignedInt(&word);
	}
	const UnsignedInt crc = xfer.getCRC(); CRC_DUMP_END(crc)
	xfer.close();
	return crc;
}

bool endsWithCRC(const std::string &ctx, UnsignedInt crc)
{
	char line[64];
	std::snprintf(line, sizeof(line), " end crc %08X\n", crc);
	return ctx.size() >= std::strlen(line) && ctx.compare(ctx.size() - std::strlen(line), std::string::npos, line) == 0;
}

} // namespace

int main(int argc, char **argv)
{
	if (argc < 2)
	{
		std::printf("usage: native_crc_word_dump_test SCRATCH\n");
		return 2;
	}
	headless::Startup startup;
	startup.initMemory();
	char pattern[4096];
	std::snprintf(pattern, sizeof(pattern), "%s/crc_word_dump.XXXXXX", argv[1]);
	if (mkdir(argv[1], 0700) != 0 && errno != EEXIST)
		return 2;
	if (mkdtemp(pattern) == nullptr)
		return 2;
	const std::string scratch = pattern;
	const std::string dir = scratch + "/words", outside = scratch + "/outside";
	mkdir(dir.c_str(), 0700);
	mkdir(outside.c_str(), 0700);
	const std::string prefix = dir + "/crc";
	setenv("RTS_CRC_DUMP_PREFIX", prefix.c_str(), 1);
	setenv("RTS_CRC_DUMP_FRAME", "5", 1);

	// Links planted at frame 0's names: a symbolic link to one file outside,
	// a hard link to another.
	const std::string victimS = outside + "/symlinked", victimH = outside + "/hardlinked";
	const std::string kept = "must not change\n";
	writeFile(victimS, kept);
	writeFile(victimH, kept);
	symlink(victimS.c_str(), (prefix + ".f0.words").c_str());
	link(victimH.c_str(), (prefix + ".f0.ctx").c_str());
	// A dangling link at frame 1's name: creating through it would create its target.
	const std::string dangling = outside + "/created-through-a-link";
	symlink(dangling.c_str(), (prefix + ".f1.words").c_str());

	const UnsignedInt first = oneCRC(0, 100);
	check(readFile(victimS) == kept, "a symbolic link at <prefix>.f0.words is not written through");
	check(readFile(victimH) == kept, "a hard link at <prefix>.f0.ctx is not written through");
	struct stat st;
	check(stat(victimH.c_str(), &st) == 0 && st.st_nlink == 1, "the hard link's name is replaced (its file has one name again)");
	check(plainFile(prefix + ".f0.words") && readFile(prefix + ".f0.words").size() == 400,
		"<prefix>.f0.words is a new file of 100 words");
	check(plainFile(prefix + ".f0.ctx") && endsWithCRC(readFile(prefix + ".f0.ctx"), first), "<prefix>.f0.ctx ends with its CRC");
	oneCRC(1, 10);
	check(!exists(dangling), "a dangling link at <prefix>.f1.words does not create its target");
	check(plainFile(prefix + ".f1.words") && readFile(prefix + ".f1.words").size() == 40, "<prefix>.f1.words is a new file");

	// A second CRC of frame 0 (as a skirmish computes at frame 0): its own files.
	const UnsignedInt second = oneCRC(0, 7);
	check(readFile(prefix + ".f0.words").size() == 400 && endsWithCRC(readFile(prefix + ".f0.ctx"), first),
		"a second dump of frame 0 does not overwrite the first");
	check(plainFile(prefix + ".f0.2.words") && readFile(prefix + ".f0.2.words").size() == 28 &&
		endsWithCRC(readFile(prefix + ".f0.2.ctx"), second), "it is <prefix>.f0.2, ending with its own CRC");
	check(!exists(prefix + ".f6.words") && (oneCRC(6, 3), !exists(prefix + ".f6.words")), "frames past RTS_CRC_DUMP_FRAME are not dumped");

	// RTS_CRC_DUMP_FRAME must be a frame number: each refused value dumps
	// nothing and says so (frame 2 would be dumped under any accepted value).
	const char *refused[] = { "", "-1", "5x", " 5", "+5", "4294967296", "99999999999999999999", "0x10" };
	for (const char *value : refused)
	{
		setenv("RTS_CRC_DUMP_FRAME", value, 1);
		const std::string err = captureStderr(scratch + "/stderr.txt", [] { oneCRC(2, 3); });
		check(!exists(prefix + ".f2.words") && err.find("RTS_CRC_DUMP_FRAME") != std::string::npos,
			std::string("RTS_CRC_DUMP_FRAME='") + value + "' dumps nothing and says so");
	}
	setenv("RTS_CRC_DUMP_FRAME", "4294967295", 1);
	oneCRC(2, 3);
	check(plainFile(prefix + ".f2.words"), "RTS_CRC_DUMP_FRAME=4294967295 (the largest frame) is accepted");

	// A dump that cannot be created says so (its directory is missing).
	const std::string missing = scratch + "/missing/crc";
	setenv("RTS_CRC_DUMP_PREFIX", missing.c_str(), 1);
	const std::string err = captureStderr(scratch + "/stderr.txt", [] { oneCRC(3, 3); });
	check(!CRCWordDump::active() && err.find(missing + ".f3.words") != std::string::npos,
		"a dump that cannot be created is reported on stderr");

	if (s_failures == 0)
	{
		std::string command = "rm -rf '" + scratch + "'";
		if (std::system(command.c_str()) != 0)
			std::printf("could not remove %s\n", scratch.c_str());
	}
	std::printf("crc word dump: %s (%d failure(s))\n", s_failures ? "FAIL" : "PASS", s_failures);
	return s_failures ? 1 : 0;
}
