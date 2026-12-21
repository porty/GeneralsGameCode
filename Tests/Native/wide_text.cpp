// Wide text where the engine assumed Windows' 2-byte WideChar (batch 39b; the
// review of batch 39): natively wchar_t is 4 bytes.
//
// - UnicodeString::nextToken copied a token's characters as len * 2 bytes:
//   natively half of each token (the language filter's words, the chat's
//   commands). A native shadow copies len * sizeof(WideChar).
// - LocalFile's generic wide-character transfers (readWideChar, writeChar,
//   writeFormat of a WideChar format) moved native 4-byte characters: the
//   Windows bytes of "AB" (41 00 42 00) read as one character 0x00420041, and
//   a written character took 4 bytes. A native shadow reads and writes UTF-16
//   units (Windows' bytes) and decodes / encodes surrogate pairs as the
//   engine's other boundaries do (LegacyUnicode.h): one native character per
//   code point.
// - UnicodeString::format (and InGameUI's messages) handed formats written for
//   MSVC's wide printf to the C library's: %s of a wide argument printed one
//   character. A native shadow rewrote the conversions first (39b); since
//   batch 39c (its review) it formats them as MSVC's does (rtsNativeVswprintf):
//   a narrow argument's bytes from 0x80 as MSVC's C locale converts them
//   (zero-extended: glibc refused them, format(L"%hs", "caf\xE9.map") left
//   the string as it was), %lS / %wS wide (39b made them narrow), a NULL
//   string "(null)" as MSVC's, also for LocalFile::writeFormat of a WideChar
//   format (39b wrote 2 bytes for writeFormat(L"%s", L"Hello"), Windows 10).
//
// - AsciiString::translate (Wide_To_Utf8, utf8_native.cpp) took each native
//   character as a whole code point: a character above U+FFFF held as two
//   elements, a high and a low surrogate (as text read unit by unit from
//   Windows' bytes holds it), became two U+FFFD. Since batch 51b (the review
//   of batch 51) the pair is one character, as Windows' UTF-16 converter takes
//   it; a lone or reversed surrogate is still U+FFFD.
//
// Every expectation is Windows' bytes or Windows' tokens.
#include "Headless/headless_startup.h"

#include "Common/AsciiString.h"
#include "Common/FileSystem.h"
#include "Common/LocalFileSystem.h"
#include "Common/UnicodeString.h"
#include "Common/file.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

std::string units(const UnicodeString &s)
{
	std::string out;
	for (Int i = 0; i < s.getLength(); ++i)
	{
		char b[16];
		std::snprintf(b, sizeof(b), "%s%X", i ? " " : "", unsigned(s.getCharAt(i)));
		out += b;
	}
	return "[" + out + "]";
}

std::string hex(const std::string &bytes)
{
	std::string out;
	for (unsigned char c : bytes)
	{
		char b[4];
		std::snprintf(b, sizeof(b), "%02X", c);
		out += out.empty() ? b : std::string(" ") + b;
	}
	return out;
}

void tokens()
{
	UnicodeString line(L"ABCD  efghij\tK");
	UnicodeString tok;
	std::vector<std::wstring> got;
	while (line.nextToken(&tok))
		got.push_back(std::wstring(tok.str()));
	check(got.size() == 3 && got[0] == L"ABCD" && got[1] == L"efghij" && got[2] == L"K",
		"nextToken splits \"ABCD  efghij\\tK\" into ABCD, efghij, K (" + std::to_string(got.size()) + " token(s)"
			+ (got.empty() ? std::string() : ", the first " + units(UnicodeString(got[0].c_str()))) + ")");
	UnicodeString chat(L"/me waves");
	UnicodeString command;
	const bool split = chat.nextToken(&command, L" ");
	check(split && command == UnicodeString(L"/me") && chat == UnicodeString(L" waves"),
		"nextToken with a separator: \"/me\", the rest \" waves\" (" + units(command) + ")");
	// A character above U+FFFF is one native character, kept whole.
	UnicodeString wide(L"\U0001F600x y");
	const bool first = wide.nextToken(&tok);
	check(first && tok.getLength() == 2 && unsigned(tok.getCharAt(0)) == 0x1F600 && tok.getCharAt(1) == L'x',
		"nextToken keeps U+1F600 whole (" + units(tok) + ")");
}

/// UnicodeString::format with formats written for MSVC's wide printf (the
/// engine's own and the string tables'): %s and %c take wide arguments, %S
/// and %C narrow ones. The C library's vswprintf reads %s as narrow: a wide
/// argument printed its first character (its UTF-32 bytes as a narrow string).
void formats()
{
	UnicodeString s;
	s.format(L"%s|%S|%c|%C|%ls|%hs|%d%%|%5.2s|%-4s|%I64d|%ws", L"wide", "narrow", L'W', 'n', L"l", "h", 7, L"abc", L"x",
		(long long)1 << 40, L"w");
	check(s == UnicodeString(L"wide|narrow|W|n|l|h|7%|   ab|x   |1099511627776|w"),
		"format reads %s %c as wide, %S %C %hs as narrow, %I64d as 64-bit, as MSVC's wide printf (" + units(s) + ")");
	// A string table's format with %s (as the superweapon timer's "%s %d:%d").
	UnicodeString timer;
	timer.format(UnicodeString(L"%s %d:%02d"), UnicodeString(L"Particle Cannon").str(), 2, 5);
	check(timer == UnicodeString(L"Particle Cannon 2:05"), "a timer label %s %d:%02d (" + units(timer) + ")");
}

/// MSVC's wide printf for every string and character conversion and length
/// (batch 39c; MSVC's C locale: a narrow byte zero-extended, U+0000-U+00FF),
/// NULL strings, widths and precisions, and numbers among them. Each
/// expectation is the units Windows' format gives.
void narrowFormats()
{
	const auto expect = [](const UnicodeString &got, const std::wstring &want, const std::string &what) {
		check(std::wstring(got.str()) == want, what + " (" + units(got) + ", Windows " + units(UnicodeString(want.c_str())) + ")");
	};
	{
		// LANAPI.cpp / LANAPICallbacks.cpp's map name, GameState.cpp's save label.
		UnicodeString s(L"unchanged");
		s.format(L"%hs", "caf\xE9.map");
		expect(s, L"caf\u00E9.map", "%hs of a byte from 0x80 (the map's leaf name): the Latin-1 character, not a failed format");
		UnicodeString label(L"unchanged");
		label.format(L"%S", "\x80\x9F\xA0\xFF");
		expect(label, L"\u0080\u009F\u00A0\u00FF", "%S of bytes 80 9F A0 FF: U+0080 U+009F U+00A0 U+00FF (the C locale's, not cp1252's)");
	}
	{
		UnicodeString s;
		s.format(L"%s|%ls|%ws|%hs|%S|%hS|%lS|%wS", L"w\u00E9", L"l\u00E9", L"W\u00E9", "h\xE9", "S\xE9", "hS\xE9", L"lS\u00E9", L"wS\u00E9");
		expect(s, L"w\u00E9|l\u00E9|W\u00E9|h\u00E9|S\u00E9|hS\u00E9|lS\u00E9|wS\u00E9",
			"%s %ls %ws wide, %hs %S %hS narrow, %lS %wS wide (39b: 'w' and 'l' for the last two)");
	}
	{
		UnicodeString s;
		s.format(L"%c|%lc|%wc|%hc|%C|%hC|%lC|%wC", L'\u263A', L'\u263A', L'\u263A', 0xE9, 0xE9, 0xE9, L'\u263A', L'\u263A');
		expect(s, L"\u263A|\u263A|\u263A|\u00E9|\u00E9|\u00E9|\u263A|\u263A", "%c %lc %wc %lC %wC wide, %hc %C %hC narrow (a byte from 0x80)");
	}
	{
		UnicodeString s;
		s.format(L"%s|%hs|%S|%ls|%.3s|%.3hs|%8S|", static_cast<const WideChar *>(nullptr), static_cast<const char *>(nullptr),
			static_cast<const char *>(nullptr), static_cast<const WideChar *>(nullptr), static_cast<const WideChar *>(nullptr),
			static_cast<const char *>(nullptr), static_cast<const char *>(nullptr));
		expect(s, L"(null)|(null)|(null)|(null)|(nu|(nu|  (null)|", "a NULL string is MSVC's \"(null)\", cut by a precision, padded by a width");
	}
	{
		UnicodeString s;
		s.format(L"[%5hs|%-5S|%05s|%.2hs|%*s|%-*hs|%.*S]", "\xE9", "ab", L"ab", "\xE9\xE8\xE7", 4, L"x", 3, "y", 1, "\xFFz");
		expect(s, L"[    \u00E9|ab   |000ab|\u00E9\u00E8|   x|y  |\u00FF]",
			"widths, precisions (bytes of a narrow string), '*', and MSVC's zero padding of a string");
	}
	{
		UnicodeString s;
		s.format(L"%d %hs %5d|%-4u|%05d|%x %X %o|%+d|% d|%#x|%.2f|%I64d %hs %I64u|%hd|%c%%", -42, "m\xE9", 7, 3u, -12, 255u, 255u, 8u, 5, 5,
			255u, 3.14159, -((long long)1 << 40), "\xB0", (unsigned long long)1 << 63, 70000, L'\u00E9');
		expect(s, L"-42 m\u00E9     7|3   |-0012|ff FF 10|+5| 5|0xff|3.14|-1099511627776 \u00B0 9223372036854775808|4464|\u00E9%",
			"numbers among narrow and wide strings (%d %u %x %X %o, flags, %.2f, %I64d / %I64u, %hd)");
	}
}

std::string readBytes(const char *path)
{
	std::string data;
	if (FILE *f = std::fopen(path, "rb"))
	{
		char b[256];
		size_t n;
		while ((n = std::fread(b, 1, sizeof(b), f)) > 0)
			data.append(b, n);
		std::fclose(f);
	}
	return data;
}

void localFile()
{
	// Windows' bytes: "AB", U+1F600 as a surrogate pair, a lone high surrogate
	// before 'C' (kept as a unit), a final odd byte (no character).
	const std::string windows("\x41\x00\x42\x00\x3D\xD8\x00\xDE\x3D\xD8\x43\x00\x7A", 13);
	if (FILE *f = std::fopen("wide_in.txt", "wb"))
	{
		std::fwrite(windows.data(), 1, windows.size(), f);
		std::fclose(f);
	}
	File *in = TheLocalFileSystem->openFile("./wide_in.txt", File::READ | File::BINARY);
	check(in != nullptr, "the Windows-format file opens");
	if (in)
	{
		std::vector<Int> got;
		for (int i = 0; i < 8; ++i)
		{
			const Int c = in->readWideChar();
			got.push_back(c);
			if (c == Int(WEOF))
				break;
		}
		in->close();
		std::string shown;
		for (Int c : got)
		{
			char b[16];
			std::snprintf(b, sizeof(b), "%s%X", shown.empty() ? "" : " ", unsigned(c));
			shown += b;
		}
		check(got.size() == 6 && got[0] == L'A' && got[1] == L'B' && got[2] == 0x1F600 && got[3] == 0xD83D && got[4] == L'C'
				&& got[5] == Int(WEOF),
			"readWideChar reads UTF-16 units: A, B, U+1F600 (a pair), the lone D83D, C, then WEOF at the odd byte (" + shown + ")");
	}
	File *out = TheLocalFileSystem->openFile("./wide_out.txt", File::WRITE | File::CREATE | File::BINARY);
	check(out != nullptr, "a file opens for writing");
	if (out)
	{
		const WideChar a = L'A', smile = WideChar(0x1F600);
		const Int ra = out->writeChar(&a);
		const Int rs = out->writeChar(&smile);
		const Int rf = out->writeFormat(L"N%dZ", 42);
		out->close();
		const std::string bytes = readBytes("wide_out.txt");
		check(ra == L'A' && rs == 0x1F600, "writeChar returns the character written");
		check(rf == 8, "writeFormat returns the bytes written, 2 per UTF-16 unit (" + std::to_string(rf) + ")");
		check(bytes == std::string("\x41\x00\x3D\xD8\x00\xDE\x4E\x00\x34\x00\x32\x00\x5A\x00", 14),
			"writeChar and writeFormat write Windows' bytes: 41 00, 3D D8 00 DE, then \"N42Z\" as UTF-16 (" + hex(bytes) + ")");
	}
	// writeFormat of MSVC's wide formats (batch 39c: the format went to the
	// C library unconverted; "%s" of L"Hello" wrote 2 bytes, Windows 10).
	File *formats = TheLocalFileSystem->openFile("./wide_formats.txt", File::WRITE | File::CREATE | File::BINARY);
	check(formats != nullptr, "a file opens for writing (formats)");
	if (formats)
	{
		const Int r1 = formats->writeFormat(L"%s", L"Hello");
		const Int r2 = formats->writeFormat(L"%ls|%c|%d|%hs|%S|%lS", L"\u00E9", L'\U0001F600', -7, "\xE9", "n", L"w");
		formats->close();
		const std::string bytes = readBytes("wide_formats.txt");
		check(r1 == 10, "writeFormat(L\"%s\", L\"Hello\") writes 10 bytes, as Windows (" + std::to_string(r1) + ")");
		check(r2 == 26, "writeFormat(L\"%ls|%c|%d|%hs|%S|%lS\", ...) writes 13 UTF-16 units, 26 bytes (" + std::to_string(r2) + ")");
		check(bytes == std::string("H\0e\0l\0l\0o\0" "\xE9\0|\0\x3D\xD8\x00\xDE|\0-\0" "7\0|\0\xE9\0|\0n\0|\0w\0", 36),
			"their bytes: \"Hello\", then e-acute | U+1F600 (a pair) | -7 | e-acute | n | w as UTF-16 (" + hex(bytes) + ")");
	}
}

void utf8()
{
	struct Case { std::vector<unsigned> wide; std::string utf8; const char *what; };
	const Case cases[] = {
		{ { 'a', 0xD83D, 0xDE00, 'z' }, "a\xF0\x9F\x98\x80z", "a surrogate pair held as two characters is one, U+1F600" },
		{ { 0xD800, 0xDC00 }, "\xF0\x90\x80\x80", "the first pair, U+10000" },
		{ { 0xDBFF, 0xDFFF }, "\xF4\x8F\xBF\xBF", "the last pair, U+10FFFF" },
		{ { 0x1F600 }, "\xF0\x9F\x98\x80", "U+1F600 held whole" },
		{ { 0xD83D, 0xDE00, 0xD83D, 0xDE00 }, "\xF0\x9F\x98\x80\xF0\x9F\x98\x80", "two pairs" },
		{ { 0xD83D }, "\xEF\xBF\xBD", "a lone high surrogate is U+FFFD" },
		{ { 0xDE00, 'x' }, "\xEF\xBF\xBDx", "a lone low surrogate is U+FFFD" },
		{ { 0xDE00, 0xD83D }, "\xEF\xBF\xBD\xEF\xBF\xBD", "a reversed pair is two U+FFFD" },
		{ { 0xD83D, 0xD83D, 0xDE00 }, "\xEF\xBF\xBD\xF0\x9F\x98\x80", "a high surrogate before a pair" },
		{ { 0xD83D, 0x1F600 }, "\xEF\xBF\xBD\xF0\x9F\x98\x80", "a high surrogate before a whole U+1F600" },
		{ { 0x110000 }, "\xEF\xBF\xBD", "above U+10FFFF is U+FFFD" },
	};
	for (const Case &c : cases)
	{
		std::wstring text;
		for (unsigned u : c.wide)
			text += static_cast<wchar_t>(u);
		AsciiString got;
		got.translate(UnicodeString(text.c_str()));
		std::string hex;
		for (const char *p = got.str(); *p; ++p)
		{
			char b[4];
			std::snprintf(b, sizeof(b), "%02X ", unsigned(static_cast<unsigned char>(*p)));
			hex += b;
		}
		check(std::string(got.str()) == c.utf8, std::string("UTF-8: ") + c.what + " (" + hex + ")");
	}
}

} // namespace

int main()
{
	headless::Startup startup;
	startup.initMemory();
	{
		headless::Fixture fixture("wide_text");
		startup.initFileSystems();
		tokens();
		formats();
		narrowFormats();
		localFile();
		utf8();
	}
	std::printf("%s: %d failure(s)\n", s_failures ? "FAIL" : "PASS", s_failures);
	return s_failures ? 1 : 0;
}
