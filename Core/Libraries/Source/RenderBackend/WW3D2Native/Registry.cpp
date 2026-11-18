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
// registry is the process's own: keys (paths, '\\'-separated, compared
// without case, as Windows') holding typed values (DWORD, string, binary;
// value names compared without case, enumerated in creation order), with
// registry.cpp's semantics call by call: a value of another type reads as
// the default, a string longer than the caller's buffer reads as the
// default, floats are stored as DWORDs of their bits, nothing changes while
// Set_Read_Only(true), Get_Bin copies only into a buffer large enough.
// Wide strings and narrow strings are the same REG_SZ values (narrow
// characters are Latin-1; a wide character above 0xff reads narrow as '?').
//
// Backing file: when RTS_REGISTRY_INI names a file, the registry is loaded
// from it at first use and the whole registry written back after every
// change, in the format Save_Registry / Load_Registry use (an INI file: a
// section per key path, entries DWORD_name, STRING_name, BIN_name as a
// uuencoded block). Without it the registry lives as long as the process,
// which keeps tests deterministic. Compiled into z_ww3d2 / g_ww3d2 natively
// (WW3D2Native.cmake); DX8Wrapper stores the render device settings here.

#include "WWLib/always.h"
#include "WWLib/INI.h"
#include "WWLib/inisup.h"
#include "WWLib/RAWFILE.h"
#include "WWLib/registry.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

bool RegistryClass::IsLocked = false;

namespace
{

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
	std::vector<Value> values;
};

std::mutex g_mutex;
std::map<std::string, RegKey> g_keys;	// by lowercase path
std::map<int, std::string> g_handles;	// open RegistryClass keys
int g_nextHandle = 1;
bool g_loaded = false;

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

RegKey *keyOf(int handle)
{
	const auto h = g_handles.find(handle);
	if (h == g_handles.end())
		return nullptr;
	const auto k = g_keys.find(h->second);
	return k == g_keys.end() ? nullptr : &k->second;
}

Value *find(RegKey *key, const char *name)
{
	if (!key)
		return nullptr;
	const std::string n = lower(name ? name : "");
	for (Value &v : key->values)
		if (lower(v.name) == n)
			return &v;
	return nullptr;
}

Value &put(RegKey &key, const char *name)
{
	if (Value *v = find(&key, name))
		return *v;
	key.values.push_back(Value());
	key.values.back().name = name ? name : "";
	return key.values.back();
}

RegKey &createKey(const std::string &path)
{
	RegKey &k = g_keys[lower(path)];
	if (k.path.empty())
		k.path = path;
	return k;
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

void setString(Value &v, const std::wstring &text)
{
	v.type = Type::String;
	v.text = text;
	v.data.clear();
}

// --- The backing file (RTS_REGISTRY_INI) -----------------------------------

const char *backingFile()
{
	const char *f = std::getenv("RTS_REGISTRY_INI");
	return f && *f ? f : nullptr;
}

void saveTo(INIClass &ini, const RegKey &k)
{
	for (const Value &v : k.values)
	{
		switch (v.type)
		{
		case Type::Dword:
		{
			uint32_t x = 0;
			std::memcpy(&x, v.data.data(), 4);
			ini.Put_Int(k.path.c_str(), ("DWORD_" + v.name).c_str(), int(x));
			break;
		}
		case Type::String:
			ini.Put_String(k.path.c_str(), ("STRING_" + v.name).c_str(), narrow(v.text).c_str());
			break;
		case Type::Binary:
			if (!v.data.empty())
				ini.Put_UUBlock(k.path.c_str(), ("BIN_" + v.name).c_str(), v.data.data(), int(v.data.size()));
			break;
		}
	}
}

/// Loads INI's sections whose names start with OLDPATH under NEWPATH
/// (Load_Registry's rule); the caller holds the lock.
void loadFrom(INIClass &ini, const char *oldPath, const char *newPath)
{
	const size_t oldLen = std::strlen(oldPath);
	for (INISection *section = ini.Get_Section_List().First(); section != nullptr; section = section->Next_Valid())
	{
		std::string path = newPath;
		const char *cut = std::strstr(section->Section, oldPath);
		if (cut)
			path += cut + oldLen;
		RegKey &key = createKey(normalize(path.c_str()));
		for (int index = 0;; ++index)
		{
			const char *entry = ini.Get_Entry(section->Section, index);
			if (!entry)
				break;
			if (std::strncmp(entry, "BIN_", 4) == 0)
			{
				std::vector<uint8_t> buffer(8192);
				const int len = ini.Get_UUBlock(section->Section, entry, buffer.data(), int(buffer.size()));
				Value &v = put(key, entry + 4);
				v.type = Type::Binary;
				v.data.assign(buffer.begin(), buffer.begin() + std::max(len, 0));
			}
			else if (std::strncmp(entry, "DWORD_", 6) == 0)
			{
				const int x = ini.Get_Int(section->Section, entry, 0);
				Value &v = put(key, entry + 6);
				v.type = Type::Dword;
				v.data.resize(4);
				std::memcpy(v.data.data(), &x, 4);
			}
			else if (std::strncmp(entry, "STRING_", 7) == 0)
			{
				char text[1024];
				ini.Get_String(section->Section, entry, "", text, sizeof(text));
				setString(put(key, entry + 7), widen(text));
			}
		}
	}
}

void loadBackingFile()
{
	if (g_loaded)
		return;
	g_loaded = true;
	const char *file = backingFile();
	if (!file)
		return;
	RawFileClass raw(file);
	if (!raw.Is_Available())
		return;
	INIClass ini;
	ini.Load(raw);
	loadFrom(ini, "", "");
}

void saveBackingFile()
{
	const char *file = backingFile();
	if (!file)
		return;
	INIClass ini;
	for (const auto &k : g_keys)
		saveTo(ini, k.second);
	RawFileClass raw(file);
	ini.Save(raw);
}

/// The lock, with the backing file loaded.
struct Lock
{
	std::lock_guard<std::mutex> guard{ g_mutex };
	Lock() { loadBackingFile(); }
};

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
		if (!create || IsLocked)
			return;
		createKey(path);
		saveBackingFile();
	}
	Key = g_nextHandle++;
	g_handles[Key] = id;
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
	if (!k)
		return;
	Value &v = put(*k, name);
	v.type = Type::Dword;
	v.text.clear();
	v.data.resize(4);
	std::memcpy(v.data.data(), &value, 4);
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
		if (int(s.size() + 1) <= buffer_size)
			std::memcpy(buffer, s.c_str(), s.size() + 1);
		return;
	}
	// RegQueryValueEx fails (ERROR_MORE_DATA) for a buffer too small.
	if (int(v->data.size()) <= buffer_size)
		std::memcpy(buffer, v->data.data(), v->data.size());
}

void RegistryClass::Set_Bin(const char *name, const void *buffer, int buffer_size)
{
	Lock lock;
	if (IsLocked || !buffer || buffer_size <= 0)
		return;
	RegKey *k = keyOf(Key);
	if (!k)
		return;
	Value &v = put(*k, name);
	v.type = Type::Binary;
	v.text.clear();
	const uint8_t *p = static_cast<const uint8_t *>(buffer);
	v.data.assign(p, p + buffer_size);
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
	if (v && v->type == Type::String && int((s = narrow(v->text)).size() + 1) <= value_size)
	{
		std::memcpy(value, s.c_str(), s.size() + 1);
		return value;
	}
	if (default_string == nullptr)
		*value = 0;
	else
	{
		// registry.cpp asserts the default fits; the copy is bounded here.
		std::strncpy(value, default_string, size_t(value_size));
		if (value_size > 0)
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
	if (!k)
		return;
	setString(put(*k, name), widen(value));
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
	if (!k)
		return;
	setString(put(*k, narrow(name ? name : L"").c_str()), value);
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
	const std::string n = lower(name ? name : "");
	const auto it = std::find_if(k->values.begin(), k->values.end(), [&](const Value &v) { return lower(v.name) == n; });
	if (it != k->values.end())
	{
		k->values.erase(it);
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
		saveBackingFile();
	}
}

void RegistryClass::Delete_Registry_Tree(char *path)
{
	Lock lock;
	if (IsLocked)
		return;
	const std::string id = lower(normalize(path));
	for (auto it = g_keys.begin(); it != g_keys.end();)
		if (it->first == id || it->first.compare(0, id.size() + 1, id + "\\") == 0)
			it = g_keys.erase(it);
		else
			++it;
	saveBackingFile();
}

void RegistryClass::Load_Registry(const char *filename, char *old_path, char *new_path)
{
	Lock lock;
	if (IsLocked)
		return;
	RawFileClass file(filename);
	INIClass ini;
	ini.Load(file);
	loadFrom(ini, old_path, new_path);
	saveBackingFile();
}

void RegistryClass::Save_Registry(const char *filename, char *path)
{
	Lock lock;
	const std::string id = lower(normalize(path));
	INIClass ini;
	for (const auto &k : g_keys)
		if (k.first == id || k.first.compare(0, id.size() + 1, id + "\\") == 0)
			saveTo(ini, k.second);
	RawFileClass file(filename);
	ini.Save(file);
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
