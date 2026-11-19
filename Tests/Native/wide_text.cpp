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
//   character. A native shadow rewrites the conversions first.
//
// Every expectation is Windows' bytes or Windows' tokens.
#include "Headless/headless_startup.h"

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
		localFile();
	}
	std::printf("%s: %d failure(s)\n", s_failures ? "FAIL" : "PASS", s_failures);
	return s_failures ? 1 : 0;
}
