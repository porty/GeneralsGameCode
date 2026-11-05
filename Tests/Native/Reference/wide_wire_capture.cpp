// Windows reference for the WideChar wire formats: the bytes the original code
// writes with the 2-byte Windows wchar_t for chat text (NetPacketStructs
// write/readStringWithoutNull and the 255 unit count), WIDECHAR GameMessage
// arguments (NetPacketStructs and the replay recorder: sizeof(WideChar) each)
// and replay header strings (writeFormat(L"%s") then writeChar(L"\0")). Built
// with i686 MinGW (C++98) and run under Wine by reference.sh; its output is
// wide_wire_windows.txt, which native_wide_char_wire compares with the native
// WideCharWire.h encoding of the same text.
//
// Lines starting with "windows:" check, on Windows only, that WideCharWire.h
// writes exactly the original bytes (the native test skips them).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

typedef wchar_t WideChar;
#include "Common/WideCharWire.h"
#include "wide_wire_inputs.h"

using namespace wide_wire_inputs;

typedef std::vector<unsigned char> Bytes;

static std::wstring text(const unsigned short *units, unsigned count)
{
	std::wstring s;
	for (unsigned i = 0; i < count; ++i)
		s += static_cast<wchar_t>(units[i]);
	return s;
}

static std::string hex(const Bytes &bytes)
{
	std::string out;
	char buf[3];
	for (size_t i = 0; i < bytes.size(); ++i)
	{
		std::sprintf(buf, "%02X", bytes[i]);
		out += buf;
	}
	return out.empty() ? std::string("-") : out;
}

// Original NetPacketChatCommandData::copyBytes: the length byte, then
// writeStringWithoutNull's memcpy of min(length, 255) WideChars.
static Bytes originalChat(const std::wstring &s)
{
	const size_t textLength = s.size() < 255 ? s.size() : 255;
	Bytes out(1, static_cast<unsigned char>(textLength));
	const unsigned char *raw = reinterpret_cast<const unsigned char *>(s.c_str());
	out.insert(out.end(), raw, raw + textLength * sizeof(WideChar));
	return out;
}

static Bytes newChat(const std::wstring &s)
{
	const unsigned units = WideCharWire::unitCount(s.c_str(), static_cast<unsigned>(s.size()));
	const unsigned textLength = units < 255 ? units : 255;
	Bytes text;
	WideCharWire::encode(s.c_str(), static_cast<unsigned>(s.size()), textLength, text);
	Bytes out(1, static_cast<unsigned char>(textLength));
	out.insert(out.end(), text.begin(), text.end());
	return out;
}

// Original beacon text: one WIDECHAR argument per character and a 0 argument,
// each written as sizeof(WideChar) bytes (network writePrimitive, replay write).
static Bytes originalArgs(const std::wstring &s)
{
	Bytes out;
	for (size_t i = 0; i <= s.size(); ++i)
	{
		const WideChar c = i < s.size() ? s[i] : L'\0';
		const unsigned char *raw = reinterpret_cast<const unsigned char *>(&c);
		out.insert(out.end(), raw, raw + sizeof(c));
	}
	return out;
}

static Bytes newArgs(const std::wstring &s)
{
	std::vector<WideCharWire::Unit> units;
	WideCharWire::appendUnits(s.c_str(), static_cast<unsigned>(s.size()), units);
	units.push_back(WideCharWire::toUnit(L'\0'));
	Bytes out;
	for (size_t i = 0; i < units.size(); ++i)
	{
		const unsigned char *raw = reinterpret_cast<const unsigned char *>(&units[i]);
		out.insert(out.end(), raw, raw + sizeof(units[i]));
	}
	return out;
}

// Original replay header string: writeFormat(L"%s") then writeChar(L"\0").
static Bytes originalHeader(const std::wstring &s)
{
	const unsigned char *raw = reinterpret_cast<const unsigned char *>(s.c_str());
	return Bytes(raw, raw + (s.size() + 1) * sizeof(WideChar));
}

static Bytes newHeader(const std::wstring &s)
{
	Bytes out;
	WideCharWire::encode(s.c_str(), static_cast<unsigned>(s.size()), static_cast<unsigned>(s.size()) * 2, out);
	out.push_back(0);
	out.push_back(0);
	return out;
}

static void report(const char *name, const std::wstring &s)
{
	const Bytes chat = originalChat(s), args = originalArgs(s), header = originalHeader(s);
	std::printf("chat %s %s\n", name, hex(chat).c_str());
	std::printf("args %s %s\n", name, hex(args).c_str());
	std::printf("header %s %s\n", name, hex(header).c_str());
	std::printf("windows: %s %s %s %s\n", name, chat == newChat(s) ? "same" : "DIFFERENT",
		args == newArgs(s) ? "same" : "DIFFERENT", header == newHeader(s) ? "same" : "DIFFERENT");
}

int main()
{
	std::printf("sizeof(WideChar) %u\n", unsigned(sizeof(WideChar)));
	report("hello", text(kHello, sizeof(kHello) / sizeof(kHello[0])));
	report("accent", text(kAccentEmoji, sizeof(kAccentEmoji) / sizeof(kAccentEmoji[0])));
	report("beacon", text(kBeacon, sizeof(kBeacon) / sizeof(kBeacon[0])));
	report("long", std::wstring(kLongCount, L'a'));
	std::wstring cut(kCutPrefix, L'a');
	cut += static_cast<wchar_t>(0xD83D);
	cut += static_cast<wchar_t>(0xDE00);
	report("cut", cut);
	report("empty", std::wstring());
	return 0;
}
