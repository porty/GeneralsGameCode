// The native engine driver's writer of map files (engine_main.cpp's synthetic
// maps, damaged_files.cpp's scripts).
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// A DataChunk file writer (DataChunkOutput's format without the engine): the
// "CkMp" table of chunk and key names, then the chunks (id, version, size, data).
class ChunkWriter
{
public:
	void openChunk(const char *name, unsigned short version)
	{
		u32(id(name));
		raw(&version, 2);
		m_open.push_back(m_body.size());
		i32(0);
	}
	void closeChunk()
	{
		const size_t at = m_open.back();
		m_open.pop_back();
		const int32_t size = int32_t(m_body.size() - at - 4);
		std::memcpy(&m_body[at], &size, 4);
	}
	void i32(int32_t v) { raw(&v, 4); }
	void u32(uint32_t v) { raw(&v, 4); }
	void real(float v) { raw(&v, 4); }
	void byte(int8_t v) { raw(&v, 1); }
	void bytes(const void *data, size_t n) { raw(data, n); }
	void string(const std::string &v)
	{
		const uint16_t n = uint16_t(v.size());
		raw(&n, 2);
		raw(v.data(), v.size());
	}
	// A Dict: pairs of (key name id << 8 | type, value); Dict::DataType values.
	struct Value { std::string key; int type; int32_t i; float r; std::string s; };
	static Value boolean(const char *k, bool v) { return { k, 0, v ? 1 : 0, 0, "" }; }
	static Value integer(const char *k, int32_t v) { return { k, 1, v, 0, "" }; }
	static Value text(const char *k, const char *v) { return { k, 3, 0, 0, v }; }
	static Value wide(const char *k, const char *v) { return { k, 4, 0, 0, v }; }
	/// A script condition's or action's name (DataChunkInput::readNameKey).
	void nameKey(const std::string &key) { i32(int32_t((id(key) << 8) | 3u)); }
	void dict(const std::vector<Value> &values)
	{
		const uint16_t n = uint16_t(values.size());
		raw(&n, 2);
		for (const Value &v : values)
		{
			i32(int32_t((id(v.key) << 8) | uint32_t(v.type)));
			switch (v.type)
			{
			case 0: byte(int8_t(v.i)); break;
			case 1: i32(v.i); break;
			case 2: real(v.r); break;
			case 3: string(v.s); break;
			default:
			{
				// UTF-16 units of an ASCII text
				const uint16_t len = uint16_t(v.s.size());
				raw(&len, 2);
				for (char c : v.s)
				{
					const uint16_t unit = uint16_t(c);
					raw(&unit, 2);
				}
			}
			}
		}
	}
	std::string file() const
	{
		std::string out("CkMp", 4);
		const int32_t count = int32_t(m_names.size());
		out.append(reinterpret_cast<const char *>(&count), 4);
		for (size_t i = 0; i < m_names.size(); ++i)
		{
			out.push_back(char(m_names[i].size()));
			out += m_names[i];
			const uint32_t entry = uint32_t(i + 1);
			out.append(reinterpret_cast<const char *>(&entry), 4);
		}
		return out + m_body;
	}

private:
	uint32_t id(const std::string &name)
	{
		for (size_t i = 0; i < m_names.size(); ++i)
			if (m_names[i] == name)
				return uint32_t(i + 1);
		m_names.push_back(name);
		return uint32_t(m_names.size());
	}
	void raw(const void *data, size_t n) { m_body.append(static_cast<const char *>(data), n); }
	std::string m_body;
	std::vector<std::string> m_names;
	std::vector<size_t> m_open;
};
