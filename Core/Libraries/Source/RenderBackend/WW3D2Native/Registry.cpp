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

// RegistryClass (WWLib/registry.h) natively: WWLib's registry.cpp is
// Windows-only (the Win32 registry under HKEY_LOCAL_MACHINE). Here the
// registry is the process's own, with the Win32 registry's rules as
// registry.cpp sees them, call by call:
//   - keys are '\\'-separated paths compared without case (ASCII); creating
//     a key creates its parents (RegCreateKeyEx), so a parent exists; the
//     root ("") always exists; a path component longer than 255 characters
//     is refused (the key is not valid);
//   - values are typed (REG_DWORD, REG_SZ, REG_BINARY), names compared
//     without case, enumerated in creation order; a value of another type
//     reads as the default; a string longer than the caller's buffer reads as
//     the default (ERROR_MORE_DATA); floats are DWORDs of their bits; Get_Bin
//     copies only into a buffer large enough;
//   - nothing changes while Set_Read_Only(true) (writes, deletes, trees,
//     Load_Registry);
//   - narrow and wide strings are the same REG_SZ values: narrow characters
//     are Latin-1, a wide character above 0xff reads narrow as '?' (the A
//     API's code page conversion); key and value names are narrow (Latin-1);
//   - limits: value names up to 16383 characters, values up to 1 MiB (a
//     larger write is refused, as RegSetValueEx would fail).
//
// Persistence: when RTS_REGISTRY_FILE names a file, the registry is loaded
// from it at first use and the whole registry is written back after every
// change, in this file's own format (below), by a new file in the same
// directory renamed over the old one: an interrupted write leaves the old
// file, and a symbolic link at the path is never followed. A file this code
// cannot read (another format, a later version, a symbolic link, not a
// regular file, larger than 64 MiB, a malformed line) is never written: the
// registry then lives in memory only and says so once on stderr. Without
// RTS_REGISTRY_FILE the registry lives as long as the process, which keeps
// tests deterministic. DX8Wrapper keeps the render device settings here,
// W3DDisplay reads one value.
//
// The file format (version 1), one record per line, fields separated by
// one space, every field escaped so that it holds no space, control
// character or byte above 0x7e:
//   RTS native registry 1
//   K <key path>
//   D <value name> <8 hex digits>        a REG_DWORD of the last K
//   S <value name> <string>              a REG_SZ
//   B <value name> <2 hex digits a byte>  a REG_BINARY
// Escapes: a character from '!' to '~' other than '%' stands for itself;
// any other code up to 0xff is '%' and two hex digits; a wide character
// above 0xff (strings only) is "%u" and eight hex digits. An empty field is
// empty (an empty string, the unnamed default value). Every key is listed
// once, with or without values, in increasing order of its lowercase path
// (so parents before children; the root, an empty path, only when it holds
// values). A zero-length file reads as an empty registry (`touch` enables
// the file). A new file is created with mode 0600; a replaced one keeps its
// mode. Writing the whole registry after every change costs time linear in
// its size per change: right for the handful of values the engine keeps,
// not for bulk use.
//
// Save_Registry / Load_Registry exchange registry.cpp's INI format (a
// section per key, DWORD_ / STRING_ / BIN_ entries) through WWLib's
// INIClass, with its limits: Save_Registry writes only what Load_Registry
// reads back unchanged (no ';', line break, leading or trailing space or
// character above 0xff in a string, strings of 1 to 1023 characters, names
// and key paths without '=', ';', '[', ']' or line breaks, lines up to 4000
// bytes) and names each value it leaves out on stderr; it writes the file
// as the backing file is written (a new file renamed over it, a symbolic
// link at the path refused). Compiled into z_ww3d2 / g_ww3d2 natively
// (WW3D2Native.cmake).

#include <windows.h>

#include "WWLib/always.h"
#include "WWLib/INI.h"
#include "WWLib/inisup.h"
#include "WWLib/PIPE.h"
#include "WWLib/registry.h"
#include "WWLib/XSTRAW.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

bool RegistryClass::IsLocked = false;

namespace
{

constexpr size_t kMaxValueBytes = size_t(1) << 20;	///< a value's data (a string: 2 bytes a character, with the terminator)
constexpr size_t kMaxValueName = 16383;			///< RegSetValueEx's limit
constexpr size_t kMaxKeyComponent = 255;		///< RegCreateKeyEx's limit
constexpr size_t kMaxFileBytes = size_t(64) << 20;	///< the backing file and Load_Registry's file
constexpr const char *kHeader = "RTS native registry 1";

enum class Type { Dword, String, Binary };

struct Value
{
	std::string name;
	Type type = Type::Dword;
	std::vector<uint8_t> data;	///< DWORD: 4 bytes; Binary: as given; String: unused
	std::wstring text;			///< String values
};

struct RegKey
{
	std::string path;	///< as first created
	uint64_t generation = 0;	///< a handle opened before a delete does not reach a key made again
	std::vector<Value> values;
	std::unordered_map<std::string, size_t> index;	///< lowercase name -> values[]
};

struct Handle
{
	std::string id;
	uint64_t generation;
};

std::mutex g_mutex;
std::map<std::string, RegKey> g_keys;	// by lowercase path; "" is the root
std::map<int, Handle> g_handles;		// open RegistryClass keys
int g_nextHandle = 1;
uint64_t g_nextGeneration = 1;

enum class Backing { Unloaded, None, File, Refused };
Backing g_backing = Backing::Unloaded;
std::string g_backingPath;

std::string lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
	return s;
}

/// A key path without leading, trailing or doubled separators.
std::string normalize(const char *path)
{
	std::string out;
	for (const char *p = path ? path : ""; *p; ++p)
	{
		const char c = *p == '/' ? '\\' : *p;
		if (c == '\\' && (out.empty() || out.back() == '\\'))
			continue;
		out += c;
	}
	while (!out.empty() && out.back() == '\\')
		out.pop_back();
	return out;
}

bool validPath(const std::string &path)
{
	size_t run = 0;
	for (char c : path)
	{
		run = c == '\\' ? 0 : run + 1;
		if (run > kMaxKeyComponent)
			return false;
	}
	return true;
}

void reindex(RegKey &key)
{
	key.index.clear();
	for (size_t i = 0; i < key.values.size(); ++i)
		key.index.emplace(lower(key.values[i].name), i);
}

RegKey &rootKey()
{
	RegKey &root = g_keys[std::string()];
	if (root.generation == 0)
		root.generation = g_nextGeneration++;
	return root;
}

RegKey *keyOf(int handle)
{
	const auto h = g_handles.find(handle);
	if (h == g_handles.end())
		return nullptr;
	const auto k = g_keys.find(h->second.id);
	return k == g_keys.end() || k->second.generation != h->second.generation ? nullptr : &k->second;
}

Value *find(RegKey *key, const char *name)
{
	if (!key)
		return nullptr;
	const auto i = key->index.find(lower(name ? name : ""));
	return i == key->index.end() ? nullptr : &key->values[i->second];
}

/// The value NAME of KEY, made (untyped) when missing; nullptr for a name
/// the registry refuses.
Value *put(RegKey &key, const char *name)
{
	const std::string n = name ? name : "";
	if (n.size() > kMaxValueName)
		return nullptr;
	if (Value *v = find(&key, n.c_str()))
		return v;
	key.index.emplace(lower(n), key.values.size());
	key.values.push_back(Value());
	key.values.back().name = n;
	return &key.values.back();
}

/// The key PATH (normalized) and its parents, made when missing.
RegKey &createKey(const std::string &path)
{
	rootKey();
	size_t at = 0;
	for (;;)
	{
		const size_t sep = path.find('\\', at);
		const std::string part = path.substr(0, sep);
		if (!part.empty())
		{
			RegKey &k = g_keys[lower(part)];
			if (k.generation == 0)
			{
				k.path = part;
				k.generation = g_nextGeneration++;
			}
		}
		if (sep == std::string::npos)
			break;
		at = sep + 1;
	}
	return g_keys[lower(path)];
}

/// The keys at ID and below it (ID itself, then "ID\\..."), in map order.
template <typename F>
void forTree(const std::string &id, F f)
{
	if (id.empty())
	{
		for (auto &k : g_keys)
			f(k);
		return;
	}
	const auto self = g_keys.find(id);
	if (self != g_keys.end())
		f(*self);
	const std::string prefix = id + "\\";
	for (auto it = g_keys.lower_bound(prefix); it != g_keys.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it)
		f(*it);
}

std::string narrow(const std::wstring &w)
{
	std::string s;
	for (wchar_t c : w)
		s += c >= 0 && c <= 0xff ? char(c) : '?';
	return s;
}

std::wstring widen(const char *s)
{
	std::wstring w;
	for (; s && *s; ++s)
		w += wchar_t(static_cast<unsigned char>(*s));
	return w;
}

bool setString(Value *v, const std::wstring &text)
{
	if (!v || (text.size() + 1) * 2 > kMaxValueBytes)
		return false;
	v->type = Type::String;
	v->text = text;
	v->data.clear();
	return true;
}

// --- Files: written by a new file renamed over the old one ------------------

void warn(const char *what, const std::string &path)
{
	std::fprintf(stderr, "RegistryClass: %s: %s\n", what, path.c_str());
}

/// Writes TEXT to PATH: a new file in PATH's directory (created exclusively,
/// so never through a link; mode 0600, or the mode of the file it
/// replaces), flushed, then renamed over PATH (which replaces a directory
/// entry and never follows a link there). PATH being a symbolic link or
/// anything but a regular file is refused.
bool writeFile(const std::string &path, const std::string &text)
{
	struct stat st;
	const bool existed = ::lstat(path.c_str(), &st) == 0;
	if (existed && !S_ISREG(st.st_mode))
	{
		warn("not a regular file, not written", path);
		return false;
	}
	std::string tmp = path + ".XXXXXX";
	const int fd = ::mkstemp(&tmp[0]);
	if (fd < 0)
	{
		warn("cannot create a file beside", path);
		return false;
	}
	// mkstemp's mode is 0600; a file replaced keeps its mode.
	bool ok = !existed || ::fchmod(fd, st.st_mode & 07777) == 0;
	for (size_t at = 0; ok && at < text.size();)
	{
		const ssize_t n = ::write(fd, text.data() + at, text.size() - at);
		if (n < 0 && errno == EINTR)
			continue;
		ok = n > 0;
		at += ok ? size_t(n) : 0;
	}
	ok = ok && ::fsync(fd) == 0;
	ok = ::close(fd) == 0 && ok;
	if (!ok || ::rename(tmp.c_str(), path.c_str()) != 0)
	{
		::unlink(tmp.c_str());
		warn("write failed, the file is unchanged", path);
		return false;
	}
	return true;
}

enum class Read { Ok, Missing, Refused };

/// Reads a regular file of at most kMaxFileBytes; a symbolic link (when
/// NOFOLLOW) or anything else is refused.
Read readFile(const std::string &path, bool nofollow, std::string &text)
{
	const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | (nofollow ? O_NOFOLLOW : 0));
	if (fd < 0)
		return errno == ENOENT ? Read::Missing : Read::Refused;
	struct stat st;
	if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || uint64_t(st.st_size) > kMaxFileBytes)
	{
		::close(fd);
		return Read::Refused;
	}
	text.clear();
	char buffer[65536];
	for (;;)
	{
		const ssize_t n = ::read(fd, buffer, sizeof(buffer));
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
		{
			::close(fd);
			return n == 0 && text.size() <= kMaxFileBytes ? Read::Ok : Read::Refused;
		}
		text.append(buffer, size_t(n));
		if (text.size() > kMaxFileBytes)
		{
			::close(fd);
			return Read::Refused;
		}
	}
}

// --- The backing file's format ----------------------------------------------

const char kHex[] = "0123456789abcdef";

void escapeCode(std::string &out, uint32_t c)
{
	if (c > 0x20 && c < 0x7f && c != '%')
		out += char(c);
	else if (c <= 0xff)
	{
		out += '%';
		out += kHex[c >> 4];
		out += kHex[c & 15];
	}
	else
	{
		out += "%u";
		for (int shift = 28; shift >= 0; shift -= 4)
			out += kHex[(c >> shift) & 15];
	}
}

void escape(std::string &out, const std::string &s)
{
	for (unsigned char c : s)
		escapeCode(out, c);
}

void escape(std::string &out, const std::wstring &s)
{
	for (wchar_t c : s)
		escapeCode(out, uint32_t(c));
}

int hexDigit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	return -1;
}

bool hexNumber(const char *p, int digits, uint32_t &out)
{
	out = 0;
	for (int i = 0; i < digits; ++i)
	{
		const int d = hexDigit(p[i]);
		if (d < 0)
			return false;
		out = out << 4 | uint32_t(d);
	}
	return true;
}

/// Undoes escape(): false for anything escape() never writes.
bool unescape(const std::string &field, std::wstring &out, bool wide)
{
	out.clear();
	for (size_t i = 0; i < field.size();)
	{
		const char c = field[i];
		if (c != '%')
		{
			if (c <= 0x20 || c >= 0x7f)
				return false;
			out += wchar_t(c);
			++i;
			continue;
		}
		uint32_t code = 0;
		if (wide && i + 1 < field.size() && field[i + 1] == 'u')
		{
			if (i + 10 > field.size() || !hexNumber(&field[i + 2], 8, code) || code <= 0xff)
				return false;
			i += 10;
		}
		else
		{
			if (i + 3 > field.size() || !hexNumber(&field[i + 1], 2, code) || (code > 0x20 && code < 0x7f && code != '%'))
				return false;
			i += 3;
		}
		out += wchar_t(code);
	}
	return true;
}

bool unescapeNarrow(const std::string &field, std::string &out)
{
	std::wstring w;
	if (!unescape(field, w, false))
		return false;
	out.assign(w.begin(), w.end());
	return true;
}

std::string serialize()
{
	std::string out = kHeader;
	out += '\n';
	for (const auto &k : g_keys)
	{
		if (k.first.empty() && k.second.values.empty())
			continue;	// the root: listed when it holds values
		out += "K ";
		escape(out, k.second.path);
		out += '\n';
		for (const Value &v : k.second.values)
		{
			switch (v.type)
			{
			case Type::Dword:
			{
				uint32_t x = 0;
				std::memcpy(&x, v.data.data(), 4);
				out += "D ";
				escape(out, v.name);
				out += ' ';
				for (int shift = 28; shift >= 0; shift -= 4)
					out += kHex[(x >> shift) & 15];
				break;
			}
			case Type::String:
				out += "S ";
				escape(out, v.name);
				out += ' ';
				escape(out, v.text);
				break;
			case Type::Binary:
				out += "B ";
				escape(out, v.name);
				out += ' ';
				for (uint8_t b : v.data)
				{
					out += kHex[b >> 4];
					out += kHex[b & 15];
				}
				break;
			}
			out += '\n';
		}
	}
	return out;
}

/// Parses the backing file into KEYS; false for anything serialize() never
/// writes (then nothing of it is used).
bool parse(const std::string &text, std::map<std::string, RegKey> &keys)
{
	if (text.empty())
		return true;
	size_t at = 0;
	auto line = [&](std::string &out) {
		const size_t end = text.find('\n', at);
		if (end == std::string::npos)
			return false;	// every line ends with a newline
		out.assign(text, at, end - at);
		at = end + 1;
		return true;
	};
	std::string l;
	if (!line(l) || l != kHeader)
		return false;
	RegKey *key = nullptr;
	std::string last;	// keys are listed once each, in increasing order of their lowercase paths
	while (at < text.size())
	{
		if (!line(l) || l.size() < 2 || l[1] != ' ')
			return false;
		const size_t sep = l.find(' ', 2);
		if (l[0] == 'K')
		{
			std::string path;
			if (sep != std::string::npos || !unescapeNarrow(l.substr(2), path) || normalize(path.c_str()) != path || !validPath(path))
				return false;
			const std::string id = lower(path);
			if (key && id <= last)
				return false;	// listed twice, or out of order
			last = id;
			RegKey &k = keys[id];
			k.path = path;
			key = &k;
			continue;
		}
		if (!key || sep == std::string::npos)
			return false;
		std::string name;
		if (!unescapeNarrow(l.substr(2, sep - 2), name) || name.size() > kMaxValueName || key->index.count(lower(name)))
			return false;
		const std::string field = l.substr(sep + 1);
		Value v;
		v.name = name;
		if (l[0] == 'D')
		{
			uint32_t x = 0;
			if (field.size() != 8 || !hexNumber(field.data(), 8, x))
				return false;
			v.type = Type::Dword;
			v.data.resize(4);
			std::memcpy(v.data.data(), &x, 4);
		}
		else if (l[0] == 'S')
		{
			if (!unescape(field, v.text, true) || (v.text.size() + 1) * 2 > kMaxValueBytes)
				return false;
			v.type = Type::String;
		}
		else if (l[0] == 'B')
		{
			if (field.size() % 2 != 0 || field.empty() || field.size() / 2 > kMaxValueBytes)
				return false;
			v.type = Type::Binary;
			v.data.resize(field.size() / 2);
			for (size_t i = 0; i < v.data.size(); ++i)
			{
				uint32_t b = 0;
				if (!hexNumber(&field[2 * i], 2, b))
					return false;
				v.data[i] = uint8_t(b);
			}
		}
		else
			return false;
		key->index.emplace(lower(name), key->values.size());
		key->values.push_back(std::move(v));
	}
	return true;
}

void loadBackingFile()
{
	if (g_backing != Backing::Unloaded)
		return;
	rootKey();
	const char *file = std::getenv("RTS_REGISTRY_FILE");
	if (!file || !*file)
	{
		g_backing = Backing::None;
		return;
	}
	g_backingPath = file;
	std::string text;
	const Read r = readFile(g_backingPath, true, text);
	std::map<std::string, RegKey> keys;
	if (r == Read::Refused || (r == Read::Ok && !parse(text, keys)))
	{
		g_backing = Backing::Refused;
		warn("RTS_REGISTRY_FILE is not a registry file this build reads (or a link, or not a regular file);"
			" the registry is kept in memory and the file is not written", g_backingPath);
		return;
	}
	g_backing = Backing::File;
	for (auto &k : keys)
	{
		RegKey &made = createKey(k.second.path);
		made.values = std::move(k.second.values);
		reindex(made);
	}
}

void saveBackingFile()
{
	if (g_backing != Backing::File)
		return;
	const std::string text = serialize();
	if (text.size() > kMaxFileBytes)
	{
		warn("the registry exceeds 64 MiB; not written", g_backingPath);
		return;
	}
	writeFile(g_backingPath, text);
}

/// The lock, with the backing file loaded.
struct Lock
{
	std::lock_guard<std::mutex> guard{ g_mutex };
	Lock() { loadBackingFile(); }
};

// --- Save_Registry / Load_Registry: registry.cpp's INI format ---------------

/// Collects INIClass::Save's output.
class StringPipe : public Pipe
{
public:
	std::string text;
	int Put(void const *source, int slen) override
	{
		if (source && slen > 0)
			text.append(static_cast<const char *>(source), size_t(slen));
		return slen;
	}
};

/// What INIClass reads back unchanged in a section name or an entry name.
bool iniName(const std::string &s)
{
	if (!s.empty() && (std::isspace(static_cast<unsigned char>(s.front())) || std::isspace(static_cast<unsigned char>(s.back()))))
		return false;
	for (unsigned char c : s)
		if (c < 0x20 || c == 0x7f || c == '=' || c == ';' || c == '[' || c == ']')
			return false;
	return true;
}

constexpr size_t kIniLine = 4000;	///< INIClass reads lines of up to 4096 bytes (MAX_LINE_LENGTH)

/// Appends V to INI's section PATH when Load_Registry reads it back
/// unchanged; false when it does not.
bool saveToIni(INIClass &ini, const std::string &path, const Value &v)
{
	if (!iniName(v.name))
		return false;
	switch (v.type)
	{
	case Type::Dword:
	{
		uint32_t x = 0;
		std::memcpy(&x, v.data.data(), 4);
		return ini.Put_Int(path.c_str(), ("DWORD_" + v.name).c_str(), int(x));
	}
	case Type::String:
	{
		// Load_Registry reads 1023 characters; INIClass drops empty values,
		// strips spaces at either end and cuts at ';'.
		if (v.text.empty() || v.text.size() > 1023 || v.name.size() + 8 + v.text.size() > kIniLine)
			return false;
		for (wchar_t c : v.text)
			if (c > 0xff || c < 0x20 || c == 0x7f || c == ';')
				return false;
		if (std::iswspace(wint_t(v.text.front())) || std::iswspace(wint_t(v.text.back())))
			return false;
		return ini.Put_String(path.c_str(), ("STRING_" + v.name).c_str(), narrow(v.text).c_str());
	}
	case Type::Binary:
		// Base64 on one line; Load_Registry decodes into 8192 bytes.
		if (v.data.empty() || v.name.size() + 5 + (v.data.size() + 2) / 3 * 4 > kIniLine)
			return false;
		return ini.Put_UUBlock(path.c_str(), ("BIN_" + v.name).c_str(), v.data.data(), int(v.data.size()));
	}
	return false;
}

/// Load_Registry's rule: INI's sections whose names contain OLDPATH, under
/// NEWPATH; the caller holds the lock.
void loadFromIni(INIClass &ini, const char *oldPath, const char *newPath)
{
	const size_t oldLen = std::strlen(oldPath);
	List<INISection *> &sections = ini.Get_Section_List();
	// An INI with no section: the list's first node is its end sentinel.
	for (INISection *section = sections.First(); section != nullptr && section->Is_Valid(); section = section->Next_Valid())
	{
		std::string path = newPath;
		const char *cut = std::strstr(section->Section, oldPath);
		if (cut)
			path += cut + oldLen;
		const std::string normal = normalize(path.c_str());
		if (!validPath(normal))
			continue;
		RegKey &key = createKey(normal);
		for (int index = 0;; ++index)
		{
			const char *entry = ini.Get_Entry(section->Section, index);
			if (!entry)
				break;
			if (std::strncmp(entry, "BIN_", 4) == 0)
			{
				std::vector<uint8_t> buffer(8192);	// registry.cpp's
				const int len = ini.Get_UUBlock(section->Section, entry, buffer.data(), int(buffer.size()));
				Value *v = len > 0 ? put(key, entry + 4) : nullptr;
				if (v)
				{
					v->type = Type::Binary;
					v->text.clear();
					v->data.assign(buffer.begin(), buffer.begin() + len);
				}
			}
			else if (std::strncmp(entry, "DWORD_", 6) == 0)
			{
				const int x = ini.Get_Int(section->Section, entry, 0);
				if (Value *v = put(key, entry + 6))
				{
					v->type = Type::Dword;
					v->text.clear();
					v->data.resize(4);
					std::memcpy(v->data.data(), &x, 4);
				}
			}
			else if (std::strncmp(entry, "STRING_", 7) == 0)
			{
				char text[1024];	// registry.cpp's
				ini.Get_String(section->Section, entry, "", text, sizeof(text));
				setString(put(key, entry + 7), widen(text));
			}
			// registry.cpp asserts on any other entry; skipped here.
		}
	}
}

} // namespace

bool RegistryClass::Exists(const char *sub_key)
{
	Lock lock;
	return g_keys.count(lower(normalize(sub_key))) == 1;
}

RegistryClass::RegistryClass(const char *sub_key, bool create) : Key(0), IsValid(false)
{
	Lock lock;
	const std::string path = normalize(sub_key);
	const std::string id = lower(path);
	if (g_keys.count(id) == 0)
	{
		if (!create || IsLocked || !validPath(path))
			return;
		createKey(path);
		saveBackingFile();
	}
	Key = g_nextHandle++;
	g_handles[Key] = Handle{ id, g_keys[id].generation };
	IsValid = true;
}

RegistryClass::~RegistryClass()
{
	if (IsValid)
	{
		Lock lock;
		g_handles.erase(Key);
		IsValid = false;
	}
}

int RegistryClass::Get_Int(const char *name, int def_value)
{
	Lock lock;
	const Value *v = find(keyOf(Key), name);
	if (!v || v->type != Type::Dword)
		return def_value;
	int x = 0;
	std::memcpy(&x, v->data.data(), 4);
	return x;
}

void RegistryClass::Set_Int(const char *name, int value)
{
	Lock lock;
	if (IsLocked)
		return;
	RegKey *k = keyOf(Key);
	Value *v = k ? put(*k, name) : nullptr;
	if (!v)
		return;
	v->type = Type::Dword;
	v->text.clear();
	v->data.resize(4);
	std::memcpy(v->data.data(), &value, 4);
	saveBackingFile();
}

bool RegistryClass::Get_Bool(const char *name, bool def_value)
{
	return Get_Int(name, def_value) != 0;
}

void RegistryClass::Set_Bool(const char *name, bool value)
{
	Set_Int(name, value ? 1 : 0);
}

float RegistryClass::Get_Float(const char *name, float def_value)
{
	Lock lock;
	const Value *v = find(keyOf(Key), name);
	if (!v || v->type != Type::Dword)
		return def_value;
	float x = 0;
	std::memcpy(&x, v->data.data(), 4);
	return x;
}

void RegistryClass::Set_Float(const char *name, float value)
{
	int bits = 0;
	std::memcpy(&bits, &value, 4);
	Set_Int(name, bits);
}

int RegistryClass::Get_Bin_Size(const char *name)
{
	Lock lock;
	const Value *v = find(keyOf(Key), name);
	if (!v)
		return 0;
	// A string's size is its narrow bytes and the terminator (the A API's).
	return v->type == Type::String ? int(v->text.size() + 1) : int(v->data.size());
}

void RegistryClass::Get_Bin(const char *name, void *buffer, int buffer_size)
{
	Lock lock;
	const Value *v = find(keyOf(Key), name);
	if (!v || !buffer || buffer_size <= 0)
		return;
	if (v->type == Type::String)
	{
		const std::string s = narrow(v->text);
		if (s.size() + 1 <= size_t(buffer_size))
			std::memcpy(buffer, s.c_str(), s.size() + 1);
		return;
	}
	// RegQueryValueEx fails (ERROR_MORE_DATA) for a buffer too small.
	if (v->data.size() <= size_t(buffer_size))
		std::memcpy(buffer, v->data.data(), v->data.size());
}

void RegistryClass::Set_Bin(const char *name, const void *buffer, int buffer_size)
{
	Lock lock;
	if (IsLocked || !buffer || buffer_size <= 0 || size_t(buffer_size) > kMaxValueBytes)
		return;
	RegKey *k = keyOf(Key);
	Value *v = k ? put(*k, name) : nullptr;
	if (!v)
		return;
	v->type = Type::Binary;
	v->text.clear();
	const uint8_t *p = static_cast<const uint8_t *>(buffer);
	v->data.assign(p, p + buffer_size);
	saveBackingFile();
}

void RegistryClass::Get_String(const char *name, StringClass &string, const char *default_string)
{
	string = (default_string == nullptr) ? "" : default_string;
	Lock lock;
	const Value *v = find(keyOf(Key), name);
	if (v && v->type == Type::String)
		string = narrow(v->text).c_str();
}

char *RegistryClass::Get_String(const char *name, char *value, int value_size, const char *default_string)
{
	Lock lock;
	const Value *v = find(keyOf(Key), name);
	std::string s;
	if (v && v->type == Type::String && value_size > 0 && (s = narrow(v->text)).size() + 1 <= size_t(value_size))
	{
		std::memcpy(value, s.c_str(), s.size() + 1);
		return value;
	}
	if (value_size <= 0)
		return value;
	if (default_string == nullptr)
		*value = 0;
	else
	{
		// registry.cpp asserts the default fits; the copy is bounded here.
		std::strncpy(value, default_string, size_t(value_size));
		value[value_size - 1] = 0;
	}
	return value;
}

void RegistryClass::Set_String(const char *name, const char *value)
{
	Lock lock;
	if (IsLocked || !value)
		return;
	RegKey *k = keyOf(Key);
	if (k && setString(put(*k, name), widen(value)))
		saveBackingFile();
}

void RegistryClass::Get_String(const WCHAR *name, WideStringClass &string, const WCHAR *default_string)
{
	string = (default_string == nullptr) ? L"" : default_string;
	Lock lock;
	const Value *v = find(keyOf(Key), narrow(name ? name : L"").c_str());
	if (v && v->type == Type::String)
		string = v->text.c_str();
}

void RegistryClass::Set_String(const WCHAR *name, const WCHAR *value)
{
	Lock lock;
	if (IsLocked || !value)
		return;
	RegKey *k = keyOf(Key);
	if (k && setString(put(*k, narrow(name ? name : L"").c_str()), value))
		saveBackingFile();
}

void RegistryClass::Get_Value_List(DynamicVectorClass<StringClass> &list)
{
	Lock lock;
	const RegKey *k = keyOf(Key);
	if (!k)
		return;
	for (const Value &v : k->values)
		list.Add(v.name.c_str());
}

void RegistryClass::Delete_Value(const char *name)
{
	Lock lock;
	if (IsLocked)
		return;
	RegKey *k = keyOf(Key);
	if (!k)
		return;
	const auto i = k->index.find(lower(name ? name : ""));
	if (i != k->index.end())
	{
		k->values.erase(k->values.begin() + std::ptrdiff_t(i->second));
		reindex(*k);
		saveBackingFile();
	}
}

void RegistryClass::Deleta_All_Values()
{
	Lock lock;
	if (IsLocked)
		return;
	RegKey *k = keyOf(Key);
	if (k && !k->values.empty())
	{
		k->values.clear();
		k->index.clear();
		saveBackingFile();
	}
}

void RegistryClass::Delete_Registry_Tree(char *path)
{
	Lock lock;
	if (IsLocked)
		return;
	const std::string id = lower(normalize(path));
	std::vector<std::string> doomed;
	forTree(id, [&](const std::pair<const std::string, RegKey> &k) { doomed.push_back(k.first); });
	for (const std::string &d : doomed)
		g_keys.erase(d);
	rootKey();	// the root is HKEY_LOCAL_MACHINE: it stays
	saveBackingFile();
}

void RegistryClass::Load_Registry(const char *filename, char *old_path, char *new_path)
{
	Lock lock;
	if (IsLocked || !filename || !old_path || !new_path)
		return;
	std::string text;
	// (BufferStraw reads a zero-length buffer as one without an end.)
	if (readFile(filename, false, text) != Read::Ok || text.empty())
		return;
	BufferStraw straw(text.data(), int(text.size()));
	INIClass ini;
	ini.Load(straw);
	loadFromIni(ini, old_path, new_path);
	saveBackingFile();
}

void RegistryClass::Save_Registry(const char *filename, char *path)
{
	Lock lock;
	if (!filename)
		return;
	const std::string id = lower(normalize(path));
	INIClass ini;
	forTree(id, [&](const std::pair<const std::string, RegKey> &k) {
		if (k.second.values.empty())
			return;
		if (!iniName(k.second.path) || k.second.path.size() + 2 > kIniLine)
		{
			warn("Save_Registry: a key path the INI format cannot hold, left out", k.second.path);
			return;
		}
		for (const Value &v : k.second.values)
			if (!saveToIni(ini, k.second.path, v))
				warn("Save_Registry: a value the INI format cannot hold, left out", k.second.path + "\\" + v.name);
	});
	StringPipe out;
	ini.Save(out);
	writeFile(filename, out.text);
}

// Windows-only helpers of registry.cpp's tree walks (private, called by
// nothing else): the native tree walks above need none.
void RegistryClass::Delete_Registry_Values(HKEY)
{
}

void RegistryClass::Save_Registry_Tree(char *, INIClass *)
{
}

void RegistryClass::Save_Registry_Values(HKEY, char *, INIClass *)
{
}
