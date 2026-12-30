// The save game's file natively (NativeSaveFile.cpp and NativeFileReplace.cpp,
// batches 48b and 48c), both games: a save is written to a new file beside it,
// NAME.sav.part, and takes the save's name only once it is whole on the disk
// and closed. Here through a real XferSave: what an earlier run or another
// program left at that name (a link to the save itself, which opening emptied;
// a folder; a file that cannot be written or read; another process's, locked),
// a second game (a forked one) that saves at the two moments where the part
// was without its lock, a write, fclose, fsync, rename, fchmod, flock or fcntl that
// fails (--wrap), the permissions and the link of the save that was there, and
// the names a new save takes. Also the Win32 file calls' paths
// (Utility/native_path.h): '\\' separates, and DeleteFile refuses a folder.
// Through the menus: w3d_saveload.cpp's errors kind.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"
#include "Common/AsciiString.h"
#include "Common/GameMemory.h"
#include "Common/NativeFileReplace.h"
#include "Common/XferSave.h"
#include "Headless/headless_startup.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <exception>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

extern Bool rtsNativeSaveNameTaken(const AsciiString &path);
extern void rtsNativeSaveOpen(XferSave &xfer, const AsciiString &path);
extern Bool rtsNativeSaveClose(XferSave &xfer, Bool written);

namespace
{
// The errno each call fails with (0: it does not fail), and what another game
// does in the meantime, once: right after the next fclose, right before the
// next flock.
int s_failClose = 0, s_failRename = 0, s_failSync = 0, s_failMode = 0, s_failLock = 0, s_failDup = 0;
std::function<void()> s_afterClose, s_beforeLock;

void once(std::function<void()> &what)
{
	if (what)
	{
		const std::function<void()> now = std::move(what);
		what = nullptr;
		now();
	}
}

int failed(int error)
{
	errno = error;
	return -1;
}
}
#if defined(__APPLE__)
// (batch 53) Apple's ld has no --wrap; the program's own definition of a C
// library function is the one its static code calls (two-level namespace: the
// libraries keep theirs), and RTLD_NEXT finds the library's.
#include <dlfcn.h>
#include <cstdarg>
template <typename Function>
Function *libraryFunction(Function *, const char *name)
{
	static Function *const found = reinterpret_cast<Function *>(dlsym(RTLD_NEXT, name));
	return found;
}
#define __real_fclose(...) libraryFunction(fclose, "fclose")(__VA_ARGS__)
#define __real_rename(...) libraryFunction(rename, "rename")(__VA_ARGS__)
#define __real_fsync(...) libraryFunction(fsync, "fsync")(__VA_ARGS__)
#define __real_fchmod(...) libraryFunction(fchmod, "fchmod")(__VA_ARGS__)
#define __real_flock(...) libraryFunction(flock, "flock")(__VA_ARGS__)
#define __wrap_fclose fclose
#define __wrap_rename rename
#define __wrap_fsync fsync
#define __wrap_fchmod fchmod
#define __wrap_flock flock
#else
extern "C" int __real_fclose(FILE *file);
extern "C" int __real_rename(const char *from, const char *to);
extern "C" int __real_fsync(int fd);
extern "C" int __real_fchmod(int fd, mode_t mode);
extern "C" int __real_flock(int fd, int how);
// (The C library calls it fcntl64 where file offsets have 64 bits.)
extern "C" int __real_fcntl(int fd, int what, long value);
#endif
extern "C" int __wrap_fclose(FILE *file)
{
	const int result = __real_fclose(file);
	once(s_afterClose);
	return s_failClose ? failed(s_failClose) : result;	// (NFS says EDQUOT at the close)
}
extern "C" int __wrap_rename(const char *from, const char *to)
{
	return s_failRename ? failed(s_failRename) : __real_rename(from, to);
}
extern "C" int __wrap_fsync(int fd)
{
	return s_failSync ? failed(s_failSync) : __real_fsync(fd);
}
extern "C" int __wrap_fchmod(int fd, mode_t mode)
{
	return s_failMode ? failed(s_failMode) : __real_fchmod(fd, mode);
}
extern "C" int __wrap_flock(int fd, int how)
{
	once(s_beforeLock);
	return s_failLock ? failed(s_failLock) : __real_flock(fd, how);
}
#if defined(__APPLE__)
extern "C" int fcntl(int fd, int what, ...)
{
	typedef int Fcntl(int, int, ...);
	Fcntl *const library = libraryFunction(static_cast<Fcntl *>(nullptr), "fcntl");
	va_list args;
	va_start(args, what);
	int result;
	// The third argument by the command: none, an int or a pointer.
	switch (what)
	{
	case F_GETFD: case F_GETFL: case F_GETOWN: case F_GETNOSIGPIPE:
		result = library(fd, what);
		break;
	case F_DUPFD: case F_DUPFD_CLOEXEC: case F_SETFD: case F_SETFL: case F_SETOWN: case F_SETNOSIGPIPE: case F_RDAHEAD: case F_NOCACHE: case F_FULLFSYNC:
	{
		const int value = what == F_FULLFSYNC ? 0 : va_arg(args, int);	// (F_FULLFSYNC's is ignored and mostly not given)
		result = s_failDup && what == F_DUPFD_CLOEXEC ? failed(s_failDup) : library(fd, what, value);
		break;
	}
	default:	// (the locks', F_GETPATH's, F_PREALLOCATE's: pointers)
		result = library(fd, what, va_arg(args, void *));
		break;
	}
	va_end(args);
	return result;
}
#else
extern "C" int __wrap_fcntl(int fd, int what, long value)
{
	return s_failDup && what == F_DUPFD_CLOEXEC ? failed(s_failDup) : __real_fcntl(fd, what, value);
}
extern "C" int __wrap_fcntl64(int fd, int what, long value)
{
	return __wrap_fcntl(fd, what, value);
}
#endif

namespace
{
namespace fs = std::filesystem;
int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}
/// The test before its text, which says what is there after it.
#define CHECK(ok, ...) do { const bool good = (ok); check(good, __VA_ARGS__); } while (0)

std::string read(const fs::path &p)
{
	std::ifstream in(p, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void write(const fs::path &p, const std::string &text)
{
	std::ofstream(p, std::ios::binary | std::ios::trunc) << text;
}

std::string files(const fs::path &folder)
{
	std::vector<std::string> names;
	for (const auto &e : fs::directory_iterator(folder))
		names.push_back(e.path().filename().string());
	std::sort(names.begin(), names.end());
	std::string all;
	for (const std::string &n : names)
		all += (all.empty() ? "" : " ") + n;
	return all;
}

mode_t mode(const fs::path &p)
{
	struct stat info = {};
	return stat(p.c_str(), &info) == 0 ? info.st_mode & 07777 : 0;
}

int openFiles()
{
	int n = 0;
#if defined(__APPLE__)
	const char *const list = "/dev/fd";
#else
	const char *const list = "/proc/self/fd";
#endif
	for (const auto &e : fs::directory_iterator(list))
		(void)e, ++n;
	return n;
}

enum Outcome { NOT_OPENED, NOT_MADE, MADE };

/// A save of TEXT at PATH, as GameState::saveGame makes one.
Outcome save(const fs::path &path, std::string text, bool writesFail = false)
{
	XferSave xfer;
	try
	{
		rtsNativeSaveOpen(xfer, path.c_str());
	}
	catch (...)
	{
		return NOT_OPENED;
	}
	xfer.xferUser(&text[0], Int(text.size()));
	return rtsNativeSaveClose(xfer, writesFail ? FALSE : TRUE) ? MADE : NOT_MADE;
}

/// Another game, a process of its own, that saves at PATH: it writes TEXT and
/// stays there, unfinished, until end() (it gives the save up then), or only
/// saves another file (FINISHES).
class OtherGame
{
public:
	OtherGame(const fs::path &path, const std::string &text, bool finishes = false)
	{
		int ready[2] = {};
		if (pipe(ready) != 0 || pipe(m_go) != 0 || (m_pid = fork()) < 0)
			throw std::runtime_error("no second process");
		if (m_pid == 0)
		{
			s_afterClose = s_beforeLock = nullptr;
			close(m_go[1]);
			char c = 'n';
			XferSave xfer;
			try
			{
				rtsNativeSaveOpen(xfer, path.c_str());
				std::string mine = text;
				xfer.xferUser(&mine[0], Int(mine.size()));
				c = 'y';
			}
			catch (...)
			{
			}
			if (c == 'y' && finishes && !rtsNativeSaveClose(xfer, TRUE))
				c = 'n';
			(void)!::write(ready[1], &c, 1);
			if (c == 'y' && !finishes)
			{
				(void)!::read(m_go[0], &c, 1);
				rtsNativeSaveClose(xfer, FALSE);
			}
			_exit(0);
		}
		close(ready[1]);
		close(m_go[0]);
		char c = 'n';
		(void)!::read(ready[0], &c, 1);
		close(ready[0]);
		CHECK(c == 'y', "another game saves at " + path.filename().string());
		if (finishes)
			end();
	}
	~OtherGame() { end(); }
	void end()
	{
		if (m_pid <= 0)
			return;
		close(m_go[1]);
		waitpid(m_pid, nullptr, 0);
		m_pid = 0;
	}

private:
	int m_go[2] = {};
	pid_t m_pid = 0;
};

void saves(const fs::path &dir)
{
	const fs::path file = dir / "00000000.sav", part = dir / "00000000.sav.part";
	const bool root = geteuid() == 0;
	const int open0 = openFiles();
	CHECK(save(file, "first") == MADE && read(file) == "first" && files(dir) == "00000000.sav", "a new save (" + files(dir) + ")");
	umask(022);
	fs::remove(file);
	save(file, "first");
	CHECK(mode(file) == 0644, "a new save has the user's default permissions");

	CHECK(save(file, "second", true) == NOT_MADE && read(file) == "first" && files(dir) == "00000000.sav", "a failed write: the save that was there");
	// A failure at the very end: no save, the one that was there, nothing left.
	const auto fails = [&](int &call, int error, const char *what) {
		call = error;
		const Outcome made = save(file, "second");
		call = 0;
		CHECK(made == NOT_MADE && read(file) == "first" && files(dir) == "00000000.sav", std::string("a failed ") + what + " is no save (" + files(dir) + ")");
	};
	fails(s_failClose, EDQUOT, "close");
	fails(s_failSync, EIO, "fsync");
	fails(s_failRename, EACCES, "rename");
	// What some file systems just do not have: a save all the same.
	const auto lacks = [&](int &call, int error, const char *what) {
		call = error;
		const Outcome made = save(file, std::string("without ") + what);
		call = 0;
		CHECK(made == MADE && read(file) == std::string("without ") + what && files(dir) == "00000000.sav",
			std::string("a file system without ") + what + " (" + strerror(error) + "): saved over the old save");
	};
	for (const int error : { EINVAL, ENOSYS, ENOTSUP })
		lacks(s_failSync, error, "fsync");
	for (const int error : { ENOSYS, EPERM, ENOTSUP })
		lacks(s_failMode, error, "permissions");
	for (const int error : { ENOSYS, ENOLCK, ENOTSUP })
		lacks(s_failLock, error, "locks");
	save(file, "first");

	// A link there is neither followed nor removed: the next name is taken.
	fs::create_symlink("00000000.sav", part);
	CHECK(save(file, "second", true) == NOT_MADE && read(file) == "first", "a link to the save where the save is written: not emptied by a failed save");
	CHECK(save(file, "second") == MADE && read(file) == "second" && fs::symlink_status(file).type() == fs::file_type::regular && files(dir) == "00000000.sav 00000000.sav.part",
		"the same, saved (" + files(dir) + ")");
	fs::remove(part);
	write(dir / "other", "other's");
	fs::create_symlink("other", part);
	CHECK(save(file, "third") == MADE && read(file) == "third" && read(dir / "other") == "other's" && fs::is_symlink(part), "a link to another file there: both untouched");
	fs::remove(part);
	fs::remove(dir / "other");

	fs::create_directory(part);
	CHECK(save(file, "fourth") == MADE && read(file) == "fourth" && files(dir) == "00000000.sav 00000000.sav.part", "a folder there: another name meanwhile (" + files(dir) + ")");
	fs::remove(part);
	write(part, "left");
	chmod(part.c_str(), 0400);
	CHECK(save(file, "fifth") == MADE && read(file) == "fifth" && files(dir) == "00000000.sav", "a file there that cannot be written: gone (" + files(dir) + ")");

	// Those of other saves go too, but for one a running game writes.
	write(dir / "00000007.sav.part", "left");
	write(dir / "00000008.sav.part3", "left");
	write(dir / "00000009.sav.part", "being written");
	write(dir / "my.sav.partial", "mine");
	const int busy = open((dir / "00000009.sav.part").c_str(), O_RDWR | O_CLOEXEC);
	flock(busy, LOCK_EX);
	CHECK(save(file, "sixth") == MADE && files(dir) == "00000000.sav 00000009.sav.part my.sav.partial", "earlier runs' files gone, a locked one and others' kept (" + files(dir) + ")");
	close(busy);
	fs::remove(dir / "my.sav.partial");
	save(file, "sixth");
	CHECK(files(dir) == "00000000.sav", "its game ended: that one gone too (" + files(dir) + ")");
	{
		XferSave one;
		rtsNativeSaveOpen(one, file.c_str());
		CHECK(mode(part) == mode(file), "a save being written has the old one's permissions");
		OtherGame(dir / "00000001.sav", "another", true);
		CHECK(read(dir / "00000001.sav") == "another" && fs::exists(part), "another game's save leaves it alone");
		rtsNativeSaveClose(one, FALSE);
		fs::remove(dir / "00000001.sav");
		CHECK(files(dir) == "00000000.sav", "given up, it is gone (" + files(dir) + ")");
	}

	// (Batch 48c.) Two games that save the same file at once. The part was
	// without its lock from fclose to the rename: the other game removed it,
	// took its name, and its unfinished save was renamed into place.
	{
		std::unique_ptr<OtherGame> other;
		s_afterClose = [&] { other = std::make_unique<OtherGame>(file, "unfinished"); };
		CHECK(save(file, "whole") == MADE && read(file) == "whole", "another game saves before the rename: the whole save takes the name (\"" + read(file) + "\")");
		CHECK(files(dir) == "00000000.sav 00000000.sav.part1", "and the other one has a file of its own (" + files(dir) + ")");
	}
	CHECK(read(file) == "whole" && files(dir) == "00000000.sav", "the other one given up: the save stays (" + files(dir) + ")");
	// And from its creation to its lock.
	{
		std::unique_ptr<OtherGame> other;
		s_beforeLock = [&] { other = std::make_unique<OtherGame>(file, "unfinished"); };
		CHECK(save(file, "whole again") == MADE && read(file) == "whole again", "another game saves before the lock: still the whole save (\"" + read(file) + "\")");
		CHECK(files(dir) == "00000000.sav 00000000.sav.part", "and the other one's file is left to it (" + files(dir) + ")");
	}
	CHECK(read(file) == "whole again" && files(dir) == "00000000.sav", "the other one given up: the save stays (" + files(dir) + ")");
	{
		s_beforeLock = [&] { OtherGame(dir / "00000001.sav", "another", true); };
		CHECK(save(file, "whole") == MADE && read(file) == "whole" && files(dir) == "00000000.sav 00000001.sav", "another save's cleanup before the lock (" + files(dir) + ")");
		fs::remove(dir / "00000001.sav");
	}
	// An earlier run's part that another game removes, and takes the name of,
	// between this game's cleanup opening it and its lock: the name is the
	// other one's now.
	{
		std::ofstream(part) << "left";
		std::unique_ptr<OtherGame> other;
		s_beforeLock = [&] { fs::remove(part); other = std::make_unique<OtherGame>(file, "unfinished"); };
		CHECK(save(file, "whole") == MADE && read(file) == "whole" && files(dir) == "00000000.sav 00000000.sav.part", "a part that became another game's during the cleanup is left to it (" + files(dir) + ")");
	}
	// The other game's cleanup has the lock just then: the next name.
	{
		std::vector<std::string> seen;
		s_beforeLock = [&] { s_failLock = EWOULDBLOCK; s_beforeLock = [&] { s_failLock = 0; seen.push_back(files(dir)); }; };
		CHECK(save(file, "seventh") == MADE && read(file) == "seventh" && seen.size() == 1 && seen[0] == "00000000.sav 00000000.sav.part 00000000.sav.part1", "a part another game has just locked is left to it");
		fs::remove(part);
	}

	// Only a part whose lock this game gets is removed: not one it cannot open
	// or lock.
	{
		const fs::path theirs = dir / "00000009.sav.part";
		write(theirs, "being written");
		const int held = open(theirs.c_str(), O_RDWR | O_CLOEXEC);
		flock(held, LOCK_EX);
		chmod(theirs.c_str(), 0200);
		save(file, "seventh");
		CHECK(fs::exists(theirs), "a part being written that cannot be read is left alone");
		close(held);
		save(file, "seventh");
		CHECK(!fs::exists(theirs), "its game ended: gone");
		if (!root)
		{
			write(theirs, "left");
			chmod(theirs.c_str(), 0);
			save(file, "seventh");
			CHECK(fs::exists(theirs), "a part that cannot be opened at all is left alone");
			fs::remove(theirs);
		}
		write(theirs, "left");
		s_failLock = ENOLCK;
		save(file, "seventh");
		s_failLock = 0;
		CHECK(fs::exists(theirs), "where there are no locks no new part is removed");
		// (Batch 50b.) Nor was any ever: after 100 of them the save had no name
		// left for its own. One that no one wrote to for a day is no one's.
		const auto age = [](const fs::path &p, int hours) { fs::last_write_time(p, fs::file_time_type::clock::now() - std::chrono::hours(hours)); };
		for (const int hours : { 23, 25, -23, -25 })
		{
			write(theirs, "left");
			age(theirs, hours);
			s_failLock = ENOLCK;
			save(file, "seventh");
			s_failLock = 0;
			CHECK(fs::exists(theirs) == (std::abs(hours) < 24), "without locks a part of " + std::to_string(hours) + " hours ago is " + (std::abs(hours) < 24 ? "kept" : "gone"));
			fs::remove(theirs);
		}
		for (const int error : { ENOSYS, EOPNOTSUPP, EWOULDBLOCK })
		{
			write(theirs, "left");
			age(theirs, 25);
			s_failLock = error;
			save(file, "seventh");
			s_failLock = 0;
			CHECK(fs::exists(theirs) == (error == EWOULDBLOCK), std::string("an old part, flock says ") + std::strerror(error));
			fs::remove(theirs);
		}
		for (int i = 0; i < 100; ++i)
		{
			const fs::path left = part.string() + (i ? std::to_string(i) : "");
			write(left, "left");
			age(left, i % 2 ? 48 : 1);
		}
		s_failLock = ENOLCK;
		CHECK(save(file, "after 100") == MADE && read(file) == "after 100", "100 parts left without locks: the old ones make room");
		const int left = int(std::distance(fs::directory_iterator(dir), fs::directory_iterator())) - 1;
		CHECK(left == 50, "the 50 new ones stay (" + std::to_string(left) + ")");
		s_failLock = 0;
		CHECK(save(file, "seventh") == MADE && files(dir) == "00000000.sav", "with locks again all go (" + files(dir) + ")");
		// The part of a game that stopped for a day, gone in the meantime.
		{
			XferSave one;
			s_failLock = ENOLCK;
			rtsNativeSaveOpen(one, file.c_str());
			fs::remove(part);
			write(part, "another's");
			CHECK(!rtsNativeSaveClose(one, TRUE) && read(file) == "seventh" && read(part) == "another's", "a part that was taken away: another's under its name does not become the save");
			s_failLock = 0;
			fs::remove(part);
		}
	}
	// (Batch 50b.) No second descriptor, which keeps the lock until the part has
	// the save's name: the save fails, and the part goes while it is locked. It
	// was renamed without a lock, with another game's file under its name.
	{
		const int held = openFiles();
		bool gone = false;
		s_failDup = EMFILE;
		s_afterClose = [&] { gone = !fs::exists(part); };
		CHECK(save(file, "unlocked") == NOT_MADE && read(file) == "seventh" && files(dir) == "00000000.sav", "no descriptor for the lock: not saved, the save as it was (" + files(dir) + ")");
		CHECK(gone, "and its part was removed under the lock");
		std::unique_ptr<OtherGame> other;
		s_afterClose = [&] { other = std::make_unique<OtherGame>(file, "unfinished"); };
		CHECK(save(file, "unlocked") == NOT_MADE && read(file) == "seventh" && files(dir) == "00000000.sav 00000000.sav.part", "another game's part since then is left to it (" + files(dir) + ")");
		other.reset();
		s_failDup = 0;
		CHECK(openFiles() == held && save(file, "seventh") == MADE, "with descriptors again it saves");
	}

	for (const mode_t m : { 0600, 0640, 0664 })
	{
		chmod(file.c_str(), m);
		char what[64];
		std::snprintf(what, sizeof(what), "a save of mode %o keeps it", unsigned(m));
		CHECK(save(file, "seventh") == MADE && mode(file) == m, what);
	}
	if (!root)
	{
		chmod(file.c_str(), 0400);
		CHECK(save(file, "eighth") == NOT_OPENED && read(file) == "seventh" && files(dir) == "00000000.sav", "a save that cannot be written is refused");
		chmod(file.c_str(), 0644);
		chmod(dir.c_str(), 0500);
		CHECK(save(file, "eighth") == NOT_OPENED && read(file) == "seventh", "a folder that cannot be written: refused, the save as it was");
		chmod(dir.c_str(), 0755);
	}

	// A save that is a link: its target is written, and the link stays.
	const fs::path away = dir / "away", link = dir / "00000002.sav";
	fs::create_directory(away);
	write(away / "kept.sav", "far");
	chmod((away / "kept.sav").c_str(), 0600);
	fs::create_symlink("away/kept.sav", link);
	CHECK(save(link, "further", true) == NOT_MADE && read(link) == "far" && files(away) == "kept.sav", "a linked save, a failed write: the target as it was");
	CHECK(save(link, "further") == MADE && fs::is_symlink(link) && read(away / "kept.sav") == "further" && mode(away / "kept.sav") == 0600 && files(away) == "kept.sav",
		"a linked save: its target written, the link kept");
	// The folder the link leads to is the user's, not the game's: only what
	// this save left there goes. In the save folder every save's does.
	write(away / "kept.sav.part", "left");
	write(away / "kept.sav.part12", "left");
	write(away / "theirs.sav.part", "theirs");
	write(away / "unkept.sav.part", "theirs");
	write(dir / "00000007.sav.part", "left");
	CHECK(save(link, "further") == MADE && files(away) == "kept.sav theirs.sav.part unkept.sav.part" && !fs::exists(dir / "00000007.sav.part"),
		"a linked save removes its own earlier parts only (" + files(away) + ")");
	fs::remove(away / "theirs.sav.part");
	fs::remove(away / "unkept.sav.part");
	fs::remove(away / "kept.sav");
	CHECK(save(link, "nowhere") == NOT_OPENED && fs::is_symlink(link) && files(away).empty(), "a link that leads nowhere is refused");
	CHECK(rtsNativeSaveNameTaken(link.c_str()) && rtsNativeSaveNameTaken(away.c_str()) && rtsNativeSaveNameTaken(file.c_str())
		&& !rtsNativeSaveNameTaken((dir / "00000003.sav").c_str()), "a new save takes no name a link, a folder or a save has");
	CHECK(save(away, "a folder") == NOT_OPENED, "a folder is no save");
	CHECK(save(dir / "none" / "00000000.sav", "no folder") == NOT_OPENED, "no folder for the save: refused");
	CHECK(openFiles() == open0, "no file left open");
}

/// The map cache's file (NativeShadow's MapUtil.cpp, batch 48c): the same
/// writing, and the removal of the one that had the wrong name.
void cacheFile(const fs::path &dir)
{
	const fs::path file = dir / "MapCache.ini";
	const auto replace = [&](const char *text, bool written) {
		NativeFileReplace cache;
		FILE *const fp = cache.open(file.c_str());
		if (fp != nullptr)
			std::fputs(text, fp);
		return cache.close(written) && fp != nullptr;
	};
	write(dir / "another.sav.part", "theirs");
	CHECK(replace("one", true) && read(file) == "one" && !replace("two", false) && read(file) == "one" && replace("three", true) && read(file) == "three"
		&& files(dir) == "MapCache.ini another.sav.part", "a map cache written whole or not at all (" + files(dir) + ")");
	{
		// (A game that ended while it wrote: the cache that was there.)
		NativeFileReplace cache;
		std::fputs("cut sh", cache.open(file.c_str()));
		CHECK(read(file) == "three", "while it is written, the old one");
		cache.close(false);
	}

	const char start[] = "; FILE: ";
	const fs::path wrong = dir / "Maps\\MapCache.ini";
	const auto left = [&] {
		nativeRemoveFileStarting(wrong.c_str(), start);
		return fs::exists(fs::symlink_status(wrong));
	};
	write(wrong, "; FILE: the game's");
	CHECK(!left(), "the misnamed cache goes");
	write(wrong, "; FILES of the user's");
	CHECK(left(), "a file that begins otherwise stays");
	write(wrong, "; FI");
	CHECK(left(), "a shorter one too");
	fs::remove(wrong);
	write(dir / "real", "; FILE: the game's");
	fs::create_symlink("real", wrong);
	CHECK(left() && fs::exists(dir / "real"), "a link is not followed, and stays");
	fs::remove(wrong);
	(void)!mkfifo(wrong.c_str(), 0600);
	CHECK(left(), "a pipe is not waited for, and stays");
	fs::remove(wrong);
	fs::create_directory(wrong);
	CHECK(left(), "a folder stays");
	fs::remove(wrong);
	CHECK(!left(), "nothing there");
}

/// The Win32 file calls' paths, as the engine writes them.
void paths(const fs::path &dir)
{
	fs::create_directories(dir / "Maps" / "Empty");
	write(dir / "Maps" / "a.txt", "a");
	const std::string maps = dir.string() + "\\Maps";
	CHECK(!DeleteFile((maps + "\\Empty").c_str()) && fs::is_directory(dir / "Maps" / "Empty"), "DeleteFile refuses an empty folder");
	CHECK(DeleteFile((maps + "\\a.txt").c_str()) && !fs::exists(dir / "Maps" / "a.txt"), "DeleteFile takes '\\' as a separator");
	CHECK(!DeleteFile((maps + "\\a.txt").c_str()) && !DeleteFile(std::string(5000, 'a').c_str()), "DeleteFile: no such file");
}

/// PART of the test, or a FAIL line that says what stopped it.
void run(const char *part, const std::function<void()> &what)
{
	try
	{
		what();
	}
	catch (const std::exception &e)
	{
		CHECK(false, std::string(part) + " stopped: " + e.what());
	}
	catch (...)
	{
		CHECK(false, std::string(part) + " stopped by an engine exception");
	}
	s_failClose = s_failRename = s_failSync = s_failMode = s_failLock = 0;
	s_afterClose = s_beforeLock = nullptr;
}
}

int main()
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);	// (the second game is a fork)
	char name[] = "save_file.XXXXXX";
	if (mkdtemp(name) == nullptr)
	{
		std::printf("save_file: FAIL: no folder\n");
		return 1;
	}
	const fs::path dir = fs::absolute(name);
	{
		headless::Startup startup;	// (XferSave and AsciiString: the engine's pools)
		startup.initMemory();
		run("the saves", [&] { saves(dir); });
	}
	run("the map cache", [&] {
		fs::create_directory(dir / "cache");
		cacheFile(dir / "cache");
	});
	run("the paths", [&] { paths(dir); });
	std::error_code ec;
	if (s_failures == 0)
		fs::remove_all(dir, ec);
	std::printf("%s\n", s_failures ? "save_file: FAIL" : "save_file: PASS");
	return s_failures ? 1 : 0;
}
