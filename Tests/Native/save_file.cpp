// The save game's file natively (NativeSaveFile.cpp, batch 48b), both games:
// a save is written to a new file beside it, NAME.sav.part, and takes the
// save's name only once it is whole on the disk and closed. Here through a
// real XferSave: what an earlier run or another program left at that name (a
// link to the save itself, which opening emptied; a folder; a file that
// cannot be written; another process's, locked), a failed write and a failed
// fclose (--wrap=fclose), the permissions and the link of the save that was
// there, and the names a new save takes. Also the Win32 file calls' paths
// (Utility/native_path.h): '\\' separates, and DeleteFile refuses a folder.
// Through the menus: w3d_saveload.cpp's errors kind.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"
#include "Common/AsciiString.h"
#include "Common/GameMemory.h"
#include "Common/XferSave.h"
#include "Headless/headless_startup.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

extern Bool rtsNativeSaveNameTaken(const AsciiString &path);
extern void rtsNativeSaveOpen(XferSave &xfer, const AsciiString &path);
extern Bool rtsNativeSaveClose(XferSave &xfer, Bool written);

namespace
{
bool s_failClose = false;
}
extern "C" int __real_fclose(FILE *file);
extern "C" int __wrap_fclose(FILE *file)
{
	const int result = __real_fclose(file);
	if (!s_failClose)
		return result;
	errno = EDQUOT;	// (NFS says so at the close)
	return EOF;
}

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
	for (const auto &e : fs::directory_iterator("/proc/self/fd"))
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

void saves(const fs::path &dir)
{
	const fs::path file = dir / "00000000.sav", part = dir / "00000000.sav.part";
	const bool root = geteuid() == 0;
	const int open0 = openFiles();
	check(save(file, "first") == MADE && read(file) == "first" && files(dir) == "00000000.sav", "a new save (" + files(dir) + ")");
	umask(022);
	fs::remove(file);
	save(file, "first");
	check(mode(file) == 0644, "a new save has the user's default permissions");

	check(save(file, "second", true) == NOT_MADE && read(file) == "first" && files(dir) == "00000000.sav", "a failed write: the save that was there");
	s_failClose = true;
	const Outcome closed = save(file, "second");
	s_failClose = false;
	check(closed == NOT_MADE && read(file) == "first" && files(dir) == "00000000.sav", "a failed close is no save: the one that was there (" + files(dir) + ")");

	fs::create_symlink("00000000.sav", part);
	check(save(file, "second", true) == NOT_MADE && read(file) == "first", "a link to the save where the save is written: not emptied by a failed save");
	fs::create_symlink("00000000.sav", part);
	check(save(file, "second") == MADE && read(file) == "second" && fs::symlink_status(file).type() == fs::file_type::regular && files(dir) == "00000000.sav",
		"the same, saved (" + files(dir) + ")");
	write(dir / "other", "other's");
	fs::create_symlink("other", part);
	check(save(file, "third") == MADE && read(file) == "third" && read(dir / "other") == "other's", "a link to another file there: that file untouched");
	fs::remove(dir / "other");

	fs::create_directory(part);
	check(save(file, "fourth") == MADE && read(file) == "fourth" && files(dir) == "00000000.sav 00000000.sav.part", "a folder there: another name meanwhile (" + files(dir) + ")");
	fs::remove(part);
	write(part, "left");
	chmod(part.c_str(), 0400);
	check(save(file, "fifth") == MADE && read(file) == "fifth" && files(dir) == "00000000.sav", "a file there that cannot be written: gone (" + files(dir) + ")");

	// Those of other saves go too, but for one a running game writes.
	write(dir / "00000007.sav.part", "left");
	write(dir / "00000008.sav.part3", "left");
	write(dir / "00000009.sav.part", "being written");
	write(dir / "my.sav.partial", "mine");
	const int busy = open((dir / "00000009.sav.part").c_str(), O_RDWR | O_CLOEXEC);
	flock(busy, LOCK_EX);
	check(save(file, "sixth") == MADE && files(dir) == "00000000.sav 00000009.sav.part my.sav.partial", "earlier runs' files gone, a locked one and others' kept (" + files(dir) + ")");
	close(busy);
	fs::remove(dir / "my.sav.partial");
	save(file, "sixth");
	check(files(dir) == "00000000.sav", "its game ended: that one gone too (" + files(dir) + ")");
	{
		XferSave one;
		rtsNativeSaveOpen(one, file.c_str());
		check(mode(part) == mode(file) && save(dir / "00000001.sav", "another") == MADE && fs::exists(part), "a save being written is not removed by another");
		rtsNativeSaveClose(one, FALSE);
		fs::remove(dir / "00000001.sav");
	}

	for (const mode_t m : { 0600, 0640, 0664 })
	{
		chmod(file.c_str(), m);
		char what[64];
		std::snprintf(what, sizeof(what), "a save of mode %o keeps it", unsigned(m));
		check(save(file, "seventh") == MADE && mode(file) == m, what);
	}
	if (!root)
	{
		chmod(file.c_str(), 0400);
		check(save(file, "eighth") == NOT_OPENED && read(file) == "seventh" && files(dir) == "00000000.sav", "a save that cannot be written is refused");
		chmod(file.c_str(), 0644);
		chmod(dir.c_str(), 0500);
		check(save(file, "eighth") == NOT_OPENED && read(file) == "seventh", "a folder that cannot be written: refused, the save as it was");
		chmod(dir.c_str(), 0755);
	}

	// A save that is a link: its target is written, and the link stays.
	const fs::path away = dir / "away", link = dir / "00000002.sav";
	fs::create_directory(away);
	write(away / "kept.sav", "far");
	chmod((away / "kept.sav").c_str(), 0600);
	fs::create_symlink("away/kept.sav", link);
	check(save(link, "further", true) == NOT_MADE && read(link) == "far" && files(away) == "kept.sav", "a linked save, a failed write: the target as it was");
	check(save(link, "further") == MADE && fs::is_symlink(link) && read(away / "kept.sav") == "further" && mode(away / "kept.sav") == 0600 && files(away) == "kept.sav",
		"a linked save: its target written, the link kept");
	fs::remove(away / "kept.sav");
	check(save(link, "nowhere") == NOT_OPENED && fs::is_symlink(link) && files(away).empty(), "a link that leads nowhere is refused");
	check(rtsNativeSaveNameTaken(link.c_str()) && rtsNativeSaveNameTaken(away.c_str()) && rtsNativeSaveNameTaken(file.c_str())
		&& !rtsNativeSaveNameTaken((dir / "00000003.sav").c_str()), "a new save takes no name a link, a folder or a save has");
	check(save(away, "a folder") == NOT_OPENED, "a folder is no save");
	check(save(dir / "none" / "00000000.sav", "no folder") == NOT_OPENED, "no folder for the save: refused");
	check(openFiles() == open0, "no file left open");
}

/// The Win32 file calls' paths, as the engine writes them.
void paths(const fs::path &dir)
{
	fs::create_directories(dir / "Maps" / "Empty");
	write(dir / "Maps" / "a.txt", "a");
	const std::string maps = dir.string() + "\\Maps";
	check(!DeleteFile((maps + "\\Empty").c_str()) && fs::is_directory(dir / "Maps" / "Empty"), "DeleteFile refuses an empty folder");
	check(DeleteFile((maps + "\\a.txt").c_str()) && !fs::exists(dir / "Maps" / "a.txt"), "DeleteFile takes '\\' as a separator");
	check(!DeleteFile((maps + "\\a.txt").c_str()) && !DeleteFile(std::string(5000, 'a').c_str()), "DeleteFile: no such file");
}
}

int main()
{
	char name[] = "save_file.XXXXXX";
	if (mkdtemp(name) == nullptr)
		return 2;
	const fs::path dir = fs::absolute(name);
	{
		headless::Startup startup;	// (XferSave and AsciiString: the engine's pools)
		startup.initMemory();
		saves(dir);
	}
	paths(dir);
	std::error_code ec;
	if (s_failures == 0)
		fs::remove_all(dir, ec);
	std::printf("%s\n", s_failures ? "save_file: FAIL" : "save_file: PASS");
	return s_failures ? 1 : 0;
}
