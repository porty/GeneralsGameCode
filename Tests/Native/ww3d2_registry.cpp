// The native RegistryClass (Core/Libraries/Source/RenderBackend/WW3D2Native/
// Registry.cpp) across process lifetimes: each phase runs in a process of its
// own (this program run again with "phase NAME DIR"), the backing file named
// by RTS_REGISTRY_FILE, so that what one lifetime writes is what the next one
// reads (docs/headless-milestone.md, batch 35b). Also the hostile backing
// files (empty, comments, a directory, junk, a link), the atomic rewrite,
// the load time of a large file, Save_Registry / Load_Registry's INI, and the
// rules of registry.cpp that the batch 35 review's mutants showed unchecked.
//
//   native_ww3d2_registry_test DIR   (DIR: a new directory for files)

#include <windows.h>

#include "WWLib/registry.h"
#include "WWLib/wwstring.h"
#include "WWLib/widestring.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

#include <dirent.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace
{

int s_failures = 0;
const char *s_self = nullptr;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

std::string readAll(const std::string &path)
{
	std::string text;
	if (FILE *f = std::fopen(path.c_str(), "rb"))
	{
		char b[65536];
		size_t n;
		while ((n = std::fread(b, 1, sizeof(b), f)) > 0)
			text.append(b, n);
		std::fclose(f);
	}
	return text;
}

void writeAll(const std::string &path, const std::string &text)
{
	FILE *f = std::fopen(path.c_str(), "wb");
	if (!f)
	{
		check(false, "cannot write " + path);
		return;
	}
	std::fwrite(text.data(), 1, text.size(), f);
	std::fclose(f);
}

std::vector<std::string> listDir(const std::string &dir)
{
	std::vector<std::string> names;
	if (DIR *d = ::opendir(dir.c_str()))
	{
		while (dirent *e = ::readdir(d))
			if (std::strcmp(e->d_name, ".") != 0 && std::strcmp(e->d_name, "..") != 0)
				names.push_back(e->d_name);
		::closedir(d);
	}
	return names;
}

/// Runs this program's phase NAME in a process of its own with
/// RTS_REGISTRY_FILE set to FILE (unset when empty); true when it passed.
bool phase(const char *name, const std::string &dir, const std::string &file)
{
	if (file.empty())
		::unsetenv("RTS_REGISTRY_FILE");
	else
		::setenv("RTS_REGISTRY_FILE", file.c_str(), 1);
	std::fflush(stdout);
	char *argv[] = { const_cast<char *>(s_self), const_cast<char *>("phase"), const_cast<char *>(name), const_cast<char *>(dir.c_str()), nullptr };
	pid_t pid = 0;
	if (::posix_spawn(&pid, s_self, nullptr, nullptr, argv, environ) != 0)
	{
		check(false, std::string("spawn phase ") + name);
		return false;
	}
	int status = 0;
	while (::waitpid(pid, &status, 0) < 0)
		;
	::unsetenv("RTS_REGISTRY_FILE");
	const bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
	check(ok, std::string("phase ") + name + (WIFSIGNALED(status) ? " (killed by signal " + std::to_string(WTERMSIG(status)) + ")" : ""));
	return ok;
}

// --- What one lifetime writes and the next reads ------------------------------

const char *const kFidelity = "SOFTWARE\\Native Registry Test\\Fidelity";
const char *const kOddKey = "SOFTWARE\\Native Registry Test\\Odd ;=[]%\tKey";
const char *const kNoValues = "SOFTWARE\\Native Registry Test\\NoValues\\Leaf";
const char *const kNested = "SOFTWARE\\EA\\Test";
const char *const kInject = "a\n[K2]\nDWORD_Admin=1";
const char *const kOddName = "na me=;[x]\n%";
const wchar_t *const kWide = L"日本 ☺ %u0041 \U0001F600";

std::string longString()
{
	std::string s;
	for (int i = 0; i < 5000; ++i)
		s += char(0x20 + i % 95);	// every printable character, ' ' and '%' among them
	return s;
}

std::vector<uint8_t> blob(size_t n)
{
	std::vector<uint8_t> b(n);
	for (size_t i = 0; i < n; ++i)
		b[i] = uint8_t(i * 7 + 3);
	return b;
}

void writeFidelity()
{
	RegistryClass r(kFidelity);
	check(r.Is_Valid(), "create the key");
	r.Set_String("Semicolon", "NVIDIA GeForce; RTX = fast");
	r.Set_String("Spaces", "  padded  ");
	r.Set_String("Empty", "");
	r.Set_String("Long", longString().c_str());
	r.Set_String("Inject", kInject);
	r.Set_String("Latin1", "caf\xe9");
	r.Set_String(L"Wide", kWide);
	const std::vector<uint8_t> b = blob(9000);
	r.Set_Bin("Bin9000", b.data(), int(b.size()));
	r.Set_Int("Neg", -1);
	r.Set_Float("Gamma", 1.25f);
	r.Set_Int(kOddName, 5);
	r.Set_String("", "default");
	RegistryClass odd(kOddKey);
	odd.Set_Int("x", 7);
	RegistryClass empty(kNoValues);
	RegistryClass nested(kNested);
	nested.Set_Int("v", 1);
	check(empty.Is_Valid() && nested.Is_Valid(), "keys made");
	check(RegistryClass::Exists("SOFTWARE\\EA") && RegistryClass::Exists("software") && RegistryClass::Exists("SOFTWARE\\Native Registry Test\\NoValues"),
		"a key's parents exist (RegCreateKeyEx makes them)");
}

void readFidelity(bool expectPresent)
{
	if (!expectPresent)
	{
		check(!RegistryClass::Exists(kFidelity) && !RegistryClass::Exists(kNoValues) && !RegistryClass::Exists(kNested)
				&& !RegistryClass::Exists("SOFTWARE\\Native Registry Test"),
			"after the deletes: nothing of it in the next lifetime");
		return;
	}
	check(RegistryClass::Exists(kFidelity), "the key exists in the next lifetime");
	RegistryClass r(kFidelity, false);
	StringClass s;
	r.Get_String("Semicolon", s, "?");
	check(std::strcmp(s.str(), "NVIDIA GeForce; RTX = fast") == 0, "a string with ';' and '=' comes back whole");
	r.Get_String("Spaces", s, "?");
	check(std::strcmp(s.str(), "  padded  ") == 0, "leading and trailing spaces are kept");
	r.Get_String("Empty", s, "?");
	check(std::strcmp(s.str(), "") == 0 && r.Get_Bin_Size("Empty") == 1, "an empty string is kept (not the default)");
	r.Get_String("Long", s, "?");
	check(longString() == s.str(), "a 5000-character string comes back whole");
	r.Get_String("Inject", s, "?");
	check(std::strcmp(s.str(), kInject) == 0, "a string with line breaks comes back whole");
	check(!RegistryClass::Exists("K2") && !RegistryClass::Exists("SOFTWARE\\Native Registry Test\\K2"), "a value's line breaks make no key");
	char buf[16];
	check(std::strcmp(r.Get_String("Latin1", buf, sizeof(buf), "?"), "caf\xe9") == 0, "Latin-1");
	WideStringClass w;
	r.Get_String(L"Wide", w, L"?");
	check(std::wcscmp(w.Peek_Buffer(), kWide) == 0, "wide characters above 0xff (and a literal \"%u0041\") come back");
	const std::vector<uint8_t> b = blob(9000);
	std::vector<uint8_t> out(9000);
	check(r.Get_Bin_Size("Bin9000") == 9000, "a 9000-byte binary keeps its size");
	r.Get_Bin("Bin9000", out.data(), int(out.size()));
	check(out == b, "a 9000-byte binary comes back whole");
	check(r.Get_Int("Neg", 0) == -1 && r.Get_Float("Gamma", 0) == 1.25f, "DWORDs: -1, a float's bits");
	check(r.Get_Int(kOddName, 0) == 5, "a value name with ' ', '=', ';', '[', ']', a line break and '%'");
	r.Get_String("", s, "?");
	check(std::strcmp(s.str(), "default") == 0, "the unnamed (default) value");
	DynamicVectorClass<StringClass> list;
	r.Get_Value_List(list);
	const char *order[] = { "Semicolon", "Spaces", "Empty", "Long", "Inject", "Latin1", "Wide", "Bin9000", "Neg", "Gamma", kOddName, "" };
	bool same = list.Count() == 12;
	for (int i = 0; same && i < 12; ++i)
		same = std::strcmp(list[i].str(), order[i]) == 0;
	check(same, "Get_Value_List: the creation order survives");
	RegistryClass odd(kOddKey, false);
	check(odd.Is_Valid() && odd.Get_Int("x", 0) == 7, "a key path with ' ', ';', '=', '[', ']', '%' and a tab");
	check(RegistryClass::Exists(kNoValues), "a key with no values survives");
	check(RegistryClass::Exists("SOFTWARE\\EA") && RegistryClass::Exists("SOFTWARE\\Native Registry Test\\NoValues"), "parents exist in the next lifetime");
	RegistryClass nested(kNested, false);
	check(nested.Get_Int("v", 0) == 1, "the nested key's value");
}

void deleteSome()
{
	{
		RegistryClass r(kNested, false);
		r.Delete_Value("v");	// the last value of its key
	}
	const char *file = std::getenv("RTS_REGISTRY_FILE");
	const std::string text = file ? readAll(file) : std::string();
	check(text.find("K SOFTWARE\\EA\\Test\n") != std::string::npos && text.find("D v ") == std::string::npos,
		"Delete_Value of a key's last value is in the file at once (the key stays)");
	RegistryClass::Delete_Registry_Tree(const_cast<char *>("SOFTWARE\\EA"));
	RegistryClass::Delete_Registry_Tree(const_cast<char *>("SOFTWARE\\Native Registry Test"));
	check(!RegistryClass::Exists(kFidelity), "deleted in this lifetime");
}

// --- The rules registry.cpp has (the review's surviving mutants) --------------

void rules(const std::string &dir)
{
	// Delete_Registry_Tree removes the key and its subkeys, not a sibling
	// whose name starts with the key's.
	{
		RegistryClass a("SOFTWARE\\Rules\\Native Test\\Sub");
		RegistryClass b("SOFTWARE\\Rules\\Native Test2");
		a.Set_Int("x", 1);
		b.Set_Int("x", 2);
	}
	RegistryClass::Delete_Registry_Tree(const_cast<char *>("SOFTWARE\\Rules\\Native Test"));
	check(!RegistryClass::Exists("SOFTWARE\\Rules\\Native Test") && !RegistryClass::Exists("SOFTWARE\\Rules\\Native Test\\Sub"),
		"Delete_Registry_Tree removes the key and its subkeys");
	{
		RegistryClass b("SOFTWARE\\Rules\\Native Test2", false);
		check(b.Is_Valid() && b.Get_Int("x", 0) == 2, "Delete_Registry_Tree leaves a sibling whose name starts with the key's");
	}
	RegistryClass r("SOFTWARE\\Rules\\Values");
	r.Set_String("Device", "Software");	// 8 characters and the terminator
	char exact[9];
	check(std::strcmp(r.Get_String("Device", exact, 9, "no"), "Software") == 0, "Get_String into a buffer of exactly the string and its terminator");
	char shorter[8];
	check(std::strcmp(r.Get_String("Device", shorter, 8, "no"), "no") == 0, "one byte less: the default (ERROR_MORE_DATA)");
	const uint8_t four[4] = { 0x00, 0x00, 0xa0, 0x3f };	// 1.25f's bits, little-endian
	r.Set_Bin("Four", four, 4);
	check(r.Get_Int("Four", 9) == 9, "a 4-byte REG_BINARY read by Get_Int is the default (registry.cpp checks REG_DWORD)");
	check(r.Get_Float("Four", 2.5f) == 2.5f, "a 4-byte REG_BINARY read by Get_Float is the default");
	check(r.Get_Float("Device", 2.5f) == 2.5f, "a string read by Get_Float is the default");
	// Read-only: no write, delete, tree delete or load takes effect.
	RegistryClass::Set_Read_Only(true);
	const uint8_t other[4] = { 9, 9, 9, 9 };
	r.Set_Bin("Four", other, 4);
	r.Set_Bin("NewBin", other, 4);
	uint8_t got[4] = {};
	r.Get_Bin("Four", got, 4);
	check(std::memcmp(got, four, 4) == 0 && r.Get_Bin_Size("NewBin") == 0, "read-only: Set_Bin changes nothing");
	RegistryClass::Delete_Registry_Tree(const_cast<char *>("SOFTWARE\\Rules\\Values"));
	check(RegistryClass::Exists("SOFTWARE\\Rules\\Values"), "read-only: Delete_Registry_Tree changes nothing");
	const std::string ini = dir + "/rules.ini";
	writeAll(ini, "[SOFTWARE\\Loaded]\nDWORD_x=4\n");
	RegistryClass::Load_Registry(ini.c_str(), const_cast<char *>("SOFTWARE"), const_cast<char *>("SOFTWARE"));
	check(!RegistryClass::Exists("SOFTWARE\\Loaded"), "read-only: Load_Registry changes nothing");
	RegistryClass::Set_Read_Only(false);
	RegistryClass::Load_Registry(ini.c_str(), const_cast<char *>("SOFTWARE"), const_cast<char *>("SOFTWARE"));
	check(RegistryClass::Exists("SOFTWARE\\Loaded"), "Load_Registry, writable");
	// A handle on a deleted key does not reach a key made again at its path.
	{
		RegistryClass old("SOFTWARE\\Rules\\Gone");
		RegistryClass::Delete_Registry_Tree(const_cast<char *>("SOFTWARE\\Rules\\Gone"));
		RegistryClass again("SOFTWARE\\Rules\\Gone");
		old.Set_Int("x", 1);
		check(again.Get_Int("x", 0) == 0 && old.Get_Int("x", 3) == 3, "a handle on a deleted key writes nowhere (ERROR_KEY_DELETED)");
	}
	// Limits.
	std::vector<uint8_t> huge((1u << 20) + 1, 1);
	r.Set_Bin("Huge", huge.data(), int(huge.size()));
	check(r.Get_Bin_Size("Huge") == 0, "a value over 1 MiB is refused");
	r.Set_Bin("Max", huge.data(), int(huge.size()) - 1);
	check(r.Get_Bin_Size("Max") == 1 << 20, "a value of 1 MiB is kept");
	const std::string longName(16384, 'n');
	r.Set_Int(longName.c_str(), 1);
	check(r.Get_Int(longName.c_str(), 0) == 0, "a value name over 16383 characters is refused");
	const std::string longKey = "SOFTWARE\\" + std::string(256, 'k');
	{
		RegistryClass k(longKey.c_str());
		check(!k.Is_Valid() && !RegistryClass::Exists(longKey.c_str()), "a key name over 255 characters is refused");
	}
	check(RegistryClass::Exists("") && RegistryClass::Exists("\\"), "the root exists");
}

// --- Save_Registry / Load_Registry (registry.cpp's INI) -----------------------

void exchange(const std::string &dir)
{
	{
		RegistryClass r("SOFTWARE\\Exchange\\Key");
		r.Set_Int("Width", 800);
		r.Set_String("Device", "Software Renderer");
		const std::vector<uint8_t> b = blob(2000);
		r.Set_Bin("Blob", b.data(), int(b.size()));
		r.Set_String("Inject", kInject);
		r.Set_String("Semicolon", "a; b");
		r.Set_String("Spaces", " x ");
		r.Set_String("Empty", "");
		r.Set_String(L"Wide", L"☺");
		const std::vector<uint8_t> big = blob(9000);
		r.Set_Bin("Big", big.data(), int(big.size()));
		r.Set_Int("Bad=Name", 1);
	}
	const std::string ini = dir + "/exchange.ini";
	RegistryClass::Save_Registry(ini.c_str(), const_cast<char *>("SOFTWARE\\Exchange"));
	const std::string text = readAll(ini);
	check(text.find("[SOFTWARE\\Exchange\\Key]") != std::string::npos && text.find("DWORD_Width=800") != std::string::npos
			&& text.find("STRING_Device=Software Renderer") != std::string::npos && text.find("BIN_Blob=") != std::string::npos,
		"Save_Registry: registry.cpp's INI");
	check(text.find("K2") == std::string::npos && text.find("Inject") == std::string::npos && text.find("Semicolon") == std::string::npos
			&& text.find("Spaces") == std::string::npos && text.find("STRING_Empty") == std::string::npos && text.find("Wide") == std::string::npos
			&& text.find("BIN_Big") == std::string::npos && text.find("Bad") == std::string::npos,
		"Save_Registry leaves out what its INI cannot carry (a line break, ';', end spaces, empty, above 0xff, a long line, '=' in a name)");
	RegistryClass::Load_Registry(ini.c_str(), const_cast<char *>("SOFTWARE\\Exchange"), const_cast<char *>("SOFTWARE\\Exchanged"));
	{
		RegistryClass r("SOFTWARE\\Exchanged\\Key", false);
		StringClass s;
		r.Get_String("Device", s, "?");
		std::vector<uint8_t> out(2000);
		r.Get_Bin("Blob", out.data(), 2000);
		check(r.Is_Valid() && r.Get_Int("Width", 0) == 800 && std::strcmp(s.str(), "Software Renderer") == 0 && out == blob(2000),
			"Load_Registry reads back what Save_Registry wrote");
		check(!RegistryClass::Exists("K2") && r.Get_Bin_Size("Inject") == 0, "no key from a value's line breaks");
	}
	// A link at Save_Registry's path is refused; its target is not written.
	const std::string target = dir + "/exchange-target.txt";
	const std::string link = dir + "/exchange-link.ini";
	writeAll(target, "untouched\n");
	::symlink(target.c_str(), link.c_str());
	RegistryClass::Save_Registry(link.c_str(), const_cast<char *>("SOFTWARE\\Exchange"));
	struct stat st;
	check(readAll(target) == "untouched\n" && ::lstat(link.c_str(), &st) == 0 && S_ISLNK(st.st_mode), "Save_Registry refuses a link (the target unchanged)");
	// Files with no section, or no file, load nothing (and do not crash).
	const std::string empty = dir + "/empty.ini";
	const std::string comments = dir + "/comments.ini";
	writeAll(empty, "");
	writeAll(comments, "; only a comment\n\n;another\n");
	RegistryClass::Load_Registry(empty.c_str(), const_cast<char *>(""), const_cast<char *>("SOFTWARE\\FromEmpty"));
	RegistryClass::Load_Registry(comments.c_str(), const_cast<char *>(""), const_cast<char *>("SOFTWARE\\FromComments"));
	RegistryClass::Load_Registry(dir.c_str(), const_cast<char *>(""), const_cast<char *>("SOFTWARE\\FromDirectory"));
	RegistryClass::Load_Registry((dir + "/missing.ini").c_str(), const_cast<char *>(""), const_cast<char *>("SOFTWARE\\FromMissing"));
	check(!RegistryClass::Exists("SOFTWARE\\FromEmpty") && !RegistryClass::Exists("SOFTWARE\\FromComments") && !RegistryClass::Exists("SOFTWARE\\FromDirectory")
			&& !RegistryClass::Exists("SOFTWARE\\FromMissing"),
		"Load_Registry of an empty, comment-only, directory or missing file: nothing");
}

// --- Phases -------------------------------------------------------------------

/// A registry in memory: works, whatever the backing file was.
void inMemory()
{
	RegistryClass r("SOFTWARE\\Native\\Memory");
	r.Set_Int("A", 1);
	check(r.Is_Valid() && r.Get_Int("A", 0) == 1 && RegistryClass::Exists("SOFTWARE\\Native"), "the registry works (in memory)");
}

int runPhase(const std::string &name, const std::string &dir)
{
	if (name == "use")
		inMemory();
	else if (name == "use-unread")
	{
		inMemory();
		check(!RegistryClass::Exists("SOFTWARE\\Linked"), "nothing is read through a link at RTS_REGISTRY_FILE");
	}
	else if (name == "write")
		writeFidelity();
	else if (name == "read")
		readFidelity(true);
	else if (name == "delete")
		deleteSome();
	else if (name == "read-deleted")
		readFidelity(false);
	else if (name == "big")
	{
		const auto start = std::chrono::steady_clock::now();
		RegistryClass r("SOFTWARE\\Big", false);
		const int last = r.Get_Int("v199999", -1);
		const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		std::printf("     200000 values loaded in %.2f s\n", seconds);
		check(r.Is_Valid() && last == 199999 && r.Get_Int("v0", -1) == 0, "200000 values in one key load");
		check(seconds < 30, "and in under 30 s (linear: a hash per key)");
	}
	else if (name == "rules")
		rules(dir);
	else if (name == "exchange")
		exchange(dir);
	else
		check(false, "unknown phase " + name);
	return s_failures == 0 ? 0 : 1;
}

ino_t inode(const std::string &path)
{
	struct stat st;
	return ::lstat(path.c_str(), &st) == 0 ? st.st_ino : 0;
}

void driver(const std::string &dir)
{
	// Hostile backing files: the registry works in memory; the file is not touched.
	const std::string empty = dir + "/empty.reg";
	writeAll(empty, "");
	phase("use", dir, empty);
	check(readAll(empty).rfind("RTS native registry 1\n", 0) == 0 && readAll(empty).find("K SOFTWARE\\Native\\Memory\n") != std::string::npos,
		"an empty backing file is an empty registry: written");
	struct Hostile
	{
		const char *name;
		std::string text;
	};
	std::string junk;
	for (int i = 0; i < 256; ++i)
		junk += char(i);
	const Hostile hostile[] = { { "comments.reg", "; only a comment\n" }, { "junk.reg", junk }, { "ini.reg", "[SOFTWARE\\X]\nDWORD_a=1\n" },
		{ "later.reg", "RTS native registry 2\n" }, { "torn.reg", "RTS native registry 1\nK SOFTWARE\\X\nD a 0000" },
		{ "space.reg", "RTS native registry 1\nK SOFTWARE\\Two words\n" }, { "twice.reg", "RTS native registry 1\nK A\nK a\n" } };
	for (const Hostile &h : hostile)
	{
		const std::string path = dir + "/" + h.name;
		writeAll(path, h.text);
		phase("use", dir, path);
		check(readAll(path) == h.text, std::string("a backing file this build does not read is not written: ") + h.name);
	}
	const std::string asDir = dir + "/directory.reg";
	::mkdir(asDir.c_str(), 0700);
	phase("use", dir, asDir);
	struct stat st;
	check(::stat(asDir.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && listDir(asDir).empty(), "a directory as the backing file: untouched");
	const std::string target = dir + "/target.reg";
	const std::string link = dir + "/link.reg";
	writeAll(target, "RTS native registry 1\nK SOFTWARE\\Linked\n");
	::symlink(target.c_str(), link.c_str());
	phase("use-unread", dir, link);
	check(readAll(target) == "RTS native registry 1\nK SOFTWARE\\Linked\n" && ::lstat(link.c_str(), &st) == 0 && S_ISLNK(st.st_mode),
		"a link as the backing file: neither it nor its target is written");

	// One lifetime writes, the next reads.
	const std::string sub = dir + "/lifetimes";
	::mkdir(sub.c_str(), 0700);
	const std::string file = sub + "/registry.reg";
	phase("write", dir, file);
	const ino_t first = inode(file);
	phase("read", dir, file);
	check(listDir(sub) == std::vector<std::string>{ "registry.reg" }, "no file left beside the backing file");
	phase("delete", dir, file);
	check(inode(file) != first, "the file is replaced by a new one (renamed over it), not rewritten in place");
	phase("read-deleted", dir, file);
	check(readAll(file) == "RTS native registry 1\nK SOFTWARE\n", "the deletes are in the file (the last value and the trees: only SOFTWARE is left)");

	// 200000 values in one key.
	const std::string big = dir + "/big.reg";
	{
		std::string text = "RTS native registry 1\nK SOFTWARE\nK SOFTWARE\\Big\n";
		char line[64];
		for (int i = 0; i < 200000; ++i)
		{
			std::snprintf(line, sizeof(line), "D v%d %08x\n", i, unsigned(i));
			text += line;
		}
		writeAll(big, text);
	}
	phase("big", dir, big);

	// In memory: the rules, and the INI exchange.
	phase("rules", dir, "");
	phase("exchange", dir, "");
}

} // namespace

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	if (argc == 4 && std::strcmp(argv[1], "phase") == 0)
		return runPhase(argv[2], argv[3]);
	if (argc != 2)
	{
		std::printf("usage: native_ww3d2_registry_test DIR\n");
		return 2;
	}
	s_self = argv[0];	// ctest runs it by its full path
	driver(argv[1]);
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
