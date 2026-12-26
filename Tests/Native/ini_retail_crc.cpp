// The INI CRC as retail Generals 1.08 computes it (Common/NativeINIRetailCRC.h,
// batches 52b, 52c): nativeINIRetailLineText and the whole path through
// INI::readLine's native shadow (ini-retail-crc-start, ini-retail-crc-line),
// against the original Generals reader, the one before upstream's 9be5485a4
// (#2143), copied below as the oracle.
//
//   1. fixed lines: each detail of the original reader alone (tab, vertical
//      tab, form feed and carriage return as spaces; other control characters
//      and bytes above 127 kept; a NUL ends the line; the comment cut; the
//      newline as one space; the last line without a newline);
//   2. fixed files through INI::load, against CRCs of lines written out by
//      hand (a line longer than the reader's 1028 bytes, split where both
//      readers split it; CR LF; an Xfer that is not the INI CRC's);
//   3. random files, the oracle against nativeINIRetailLineText over the
//      pieces the merged reader reads, and through INI::load: every block name
//      is taken (a block parser that reads nothing), so any bytes load and
//      every line reaches the CRC.
// The Steam data's value (0x772766FB, the retail replays') is pinned by
// lan_test.py's "builds"; it holds only the newline, the comment cut and CR.
//
//   native_ini_retail_crc_test [RANDOM_FILES [RANDOM_TEXTS]]
#include "Headless/headless_startup.h"

#include "Common/INI.h"
#include "Common/NativeINIRetailCRC.h"
#include "Common/XferCRC.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{
int s_failures = 0;
int s_checks = 0;

void check(bool ok, const std::string &what)
{
	++s_checks;
	if (!ok)
	{
		++s_failures;
		std::printf("FAIL %s\n", what.c_str());
	}
}

std::string shown(const std::string &text)
{
	std::string out;
	char hex[8];
	for (unsigned char c : text)
	{
		if (c >= 32 && c < 127 && c != '\\')
			out += char(c);
		else
		{
			std::snprintf(hex, sizeof(hex), "\\x%02X", c);
			out += hex;
		}
	}
	return out;
}

// ---- the oracle: Generals' INI::readLine before 9be5485a4 (git show 9be5485a4^:Generals/Code/GameEngine/
// Source/Common/INI/INI.cpp, INI::readLine and its CRC), the loop verbatim but for its two calls: the file's
// read(), one byte, from a string here, and isspace of a char, which VC6 takes from a table indexed by the
// (signed) char: a byte above 127 reads before the table, where no space bit is (NativeINIRetailCRC.cpp keeps
// such bytes; none is in the retail data's INI lines). Its two DEBUG_ASSERTCRASHes are left out.
struct OriginalReader
{
	explicit OriginalReader(const std::string &data) : m_data(data) {}

	struct File
	{
		const std::string &data;
		size_t at;
		Int read(char *to, Int)
		{
			if (at >= data.size())
				return 0;
			*to = data[at++];
			return 1;
		}
	};
	static int isspace(char c) { return (unsigned char)c < 128 && std::isspace((unsigned char)c); }

	const std::string &m_data;
	File m_fileObject{ m_data, 0 };
	File *m_file = &m_fileObject;
	Bool m_endOfFile = FALSE;
	char m_buffer[INI_MAX_CHARS_PER_LINE];
	Int m_lineNum = 0;
	Bool m_unterminated = FALSE;	///< the buffer holds no terminator: the original's strlen ran past it

	/// One readLine; what it hands the CRC (strlen of its buffer).
	std::string readLine()
	{
		Bool isComment = FALSE;

		// if we've reached end of file we'll just keep returning empty string in our buffer
		if( m_endOfFile )
		{
			m_buffer[ 0 ] = '\0';
		}
		else
		{
			// read up till the newline character or until out of space
			Int i = 0;
			Bool done = FALSE;
			while( !done )
			{

				// read character
				m_endOfFile = (m_file->read(m_buffer + i, 1) == 0);

				// check for end of file
				if( m_endOfFile )
				{

					done = TRUE;
					m_buffer[ i ] = '\0';

				}

				// check for new line
				if( m_buffer[ i ] == '\n' )
					done = TRUE;

				// make all whitespace characters actual spaces
				if( isspace( m_buffer[ i ] ) )
					m_buffer[ i ] = ' ';

				// if this is a semicolon, that represents the start of a comment
				if( m_buffer[ i ] == ';' )
					isComment = TRUE;

				// if we've set the comment flag, just insert terminators in the place of each character read
				if( isComment == TRUE )
					m_buffer[ i ] = '\0';

				//
				// when we've become done, as the last thing just set the current index position + 1
				// to the string terminator
				//
				if( done == TRUE && i + 1 < INI_MAX_CHARS_PER_LINE )
					m_buffer[ i + 1 ] = '\0';

				// increase our buffer index, but watch out for the max
				if( ++i == INI_MAX_CHARS_PER_LINE )
					done = TRUE;

			}

			// increase our line count
			m_lineNum++;
		}

		const size_t length = strnlen(m_buffer, sizeof(m_buffer));
		m_unterminated = length == sizeof(m_buffer);
		return std::string(m_buffer, length);
	}
};

/// The original reader's lines of DATA, read as INI::load reads (until the end of the file); UNTERMINATED set when
/// one has no terminator (its CRC is undefined).
std::vector<std::string> originalLines(const std::string &data, bool &unterminated, size_t *consumed = nullptr)
{
	OriginalReader reader(data);
	std::vector<std::string> lines;
	unterminated = false;
	while (!reader.m_endOfFile)
	{
		lines.push_back(reader.readLine());
		unterminated = unterminated || reader.m_unterminated;
		if (consumed != nullptr)
			consumed[lines.size() - 1] = reader.m_file->at;
	}
	return lines;
}

/// The pieces of DATA each call of the merged INI::readLine reads (Core's INI.cpp): up to
/// INI_MAX_CHARS_PER_LINE bytes, through a newline, or to the end.
std::vector<std::string> mergedPieces(const std::string &data)
{
	std::vector<std::string> pieces;
	size_t at = 0;
	bool end = false;
	while (!end)
	{
		const size_t start = at;
		for (Int n = 0; n < INI_MAX_CHARS_PER_LINE; ++n)
		{
			if (at == data.size())
			{
				end = true;
				break;
			}
			if (data[at++] == '\n')
				break;
		}
		pieces.push_back(data.substr(start, at - start));
	}
	return pieces;
}

std::string retailText(const std::string &raw)
{
	std::vector<char> out(raw.size() + 1);
	const Int n = nativeINIRetailLineText(raw.data(), Int(raw.size()), out.data());
	return std::string(out.data(), n > 0 ? size_t(n) : 0);
}

UnsignedInt crcOf(const std::vector<std::string> &lines)
{
	XferCRC crc;
	crc.open("expected");
	for (const std::string &line : lines)
		crc.xferUser(const_cast<char *>(line.data()), Int(line.size()));
	crc.close();
	return crc.getCRC();
}

// ---- INI::load over files of any bytes
void readNothing(INI *)
{
}

// Assertions of the reader that the files here meet on purpose (debug builds): counted, the run goes on.
int s_assertions = 0;
void countAssertion(const char *message)
{
	if (std::strstr(message, "tab characters are not allowed") != nullptr || std::strstr(message, "Buffer too small") != nullptr
		|| std::strstr(message, "EOF at the beginning") != nullptr)
	{
		++s_assertions;
		return;
	}
	std::printf("FAIL unexpected assertion: %s\n", message);
	++s_failures;
}

/// The retail INI CRC of the file NAME (written under Data/INI before the file system started) loaded alone.
/// OTHER: a file loaded with another Xfer in between, which must not count.
UnsignedInt loadRetailCRC(const std::string &name, const char *other = nullptr)
{
	XferCRC crc;
	crc.open("INI");
	nativeINIRetailBegin(&crc);
	INI ini;
	try
	{
		ini.load(AsciiString(("Data\\INI\\" + name).c_str()), INI_LOAD_OVERWRITE, &crc);
		if (other != nullptr)
		{
			XferCRC another;
			another.open("another");
			INI ini2;
			ini2.load(AsciiString((std::string("Data\\INI\\") + other).c_str()), INI_LOAD_OVERWRITE, &another);
			another.close();
		}
	}
	catch (...)
	{
		check(false, "INI::load of " + name + " threw");
	}
	nativeINIRetailEnd();
	crc.close();
	return nativeINIRetailCRC();
}

unsigned long long s_rng = 0x9E3779B97F4A7C15ull;
unsigned next()
{
	s_rng ^= s_rng << 13;
	s_rng ^= s_rng >> 7;
	s_rng ^= s_rng << 17;
	return unsigned(s_rng >> 11);
}

/// A random file: the bytes each detail is about, often; long lines (comments or not) now and then.
std::string randomFile()
{
	static const char special[] = { '\n', '\n', '\n', '\r', ';', '\t', '\v', '\f', 0, 0x01, 0x1a, 0x1f, 0x7f, ' ', '=' };
	std::string d;
	const unsigned kind = next() % 8;
	const size_t length = kind == 0 ? next() % 4 : kind < 5 ? next() % 300 : 900 + next() % 2400;
	for (size_t i = 0; i < length; ++i)
	{
		const unsigned r = next() % 100;
		if (kind >= 5 && r < 96)
			d += r < 3 ? ';' : char('a' + next() % 26);	// long lines
		else if (r < 45)
			d += special[next() % sizeof(special)];
		else if (r < 60)
			d += char(128 + next() % 128);
		else
			d += char(32 + next() % 95);
	}
	if (kind >= 6 && next() % 2)
	{
		// a line of 1025 to 1031 bytes before its newline (or none), a comment in it now and then
		const size_t n = 1025 + next() % 7;
		std::string line(n, 'x');
		if (next() % 2)
			line[next() % n] = ';';
		d = line + (next() % 3 ? "\n" : "") + (next() % 2 ? "y\n" : "");
	}
	return d;
}

struct Fixed
{
	const char *what;
	std::string raw;		///< what one call of the merged readLine read
	std::string original;	///< the original reader's line
};

} // namespace

INIBlockParse findINIBlockParse(const char *)
{
	return readNothing;
}

int main(int argc, char **argv)
{
	const int randomFiles = argc > 1 ? std::atoi(argv[1]) : 400;
	const int textCases = argc > 2 ? std::atoi(argv[2]) : 100000;
	using std::string;

	// ---- 1. each detail alone: the expected line written out, and the oracle agreeing with it
	const Fixed fixed[] = {
		{ "the newline as one space", string("Key = Value\n"), string("Key = Value ") },
		{ "an empty line is one space", string("\n"), string(" ") },
		{ "the last line without a newline", string("End"), string("End") },
		{ "nothing at the end", string(""), string("") },
		{ "tab as a space", string("a\tb\n"), string("a b ") },
		{ "vertical tab as a space", string("a\vb\n"), string("a b ") },
		{ "form feed as a space", string("a\fb\n"), string("a b ") },
		{ "carriage return as a space", string("a\rb\n"), string("a b ") },
		{ "CR LF: two spaces", string("x = 1\r\n"), string("x = 1  ") },
		{ "CR at the end, no newline", string("x\r"), string("x ") },
		{ "other control characters kept", string("a\x01" "b\x1a" "c\x1f" "d\x7f" "e\x1b\n"), string("a\x01" "b\x1a" "c\x1f" "d\x7f" "e\x1b ") },
		{ "a NUL ends the line", string("ab\0cd\n", 6), string("ab") },
		{ "a NUL first", string("\0ab\n", 4), string("") },
		{ "bytes above 127 kept", string("n\xe9\xff\x80\xa0\x85m\n"), string("n\xe9\xff\x80\xa0\x85m ") },
		{ "the comment cut, no trailing space", string("x = 1 ; note\n"), string("x = 1 ") },
		{ "a comment line is empty", string("; all of it\n"), string("") },
		{ "a comment after a tab", string("a\t;b\n"), string("a ") },
		{ "a NUL after the comment", string("a;\0b\n", 5), string("a") },
		{ "a comment, no newline", string("v;w"), string("v") },
	};
	for (const Fixed &f : fixed)
	{
		const string native = retailText(f.raw);
		check(native == f.original, string("nativeINIRetailLineText: ") + f.what + ": '" + shown(native) + "', expected '" + shown(f.original) + "'");
		bool unterminated = false;
		const std::vector<string> lines = originalLines(f.raw, unterminated);
		check(!lines.empty() && lines[0] == f.original, string("the original reader: ") + f.what + ": '" + shown(lines.empty() ? "" : lines[0]) + "'");
	}
	{
		// LENGTH bounds what is read: the bytes after it are not looked at (the caller's piece ends there).
		const char raw[] = "abc\ndef";
		char out[16];
		check(nativeINIRetailLineText(raw, 2, out) == 2 && std::memcmp(out, "ab", 2) == 0, "nativeINIRetailLineText reads LENGTH bytes only");
		check(nativeINIRetailLineText(raw, 0, out) == 0, "nativeINIRetailLineText of nothing is nothing");
		// The newline ends the line (the merged reader stops after it; past it nothing is read).
		check(nativeINIRetailLineText(raw, 7, out) == 4 && std::memcmp(out, "abc ", 4) == 0, "nativeINIRetailLineText ends the line at the newline");
	}

	headless::Startup startup;
	startup.initMemory();
	DebugSetCrashHandler(countAssertion);
	{
		headless::Fixture fixture("ini_retail_crc");
		// ---- 2. fixed files: the lines each call hands the CRC, written out
		const string longComment = ";" + string(1026, 'c') + "\t" + "\t;tail\n";	// split after 1028 bytes: ";c...c\t" | "\t;tail\n"
		const string exact = "k = " + string(1024, 'v') + "\n";	// 1028 bytes and its newline: the newline alone next
		struct FixedFile { const char *name; string data; std::vector<string> lines; } files[] = {
			{ "f_lines.ini", string("Test A\r\n  Value = 1\n\tValue\v=\f2\n; comment\n  Text = \xe9\x01;x\nEnd"),
				{ "Test A  ", "  Value = 1 ", " Value = 2 ", "", "  Text = \xe9\x01", "End" } },
			{ "f_nul.ini", string("Test B\n  Value = 3") + string(1, '\0') + "hidden\nEnd\n\n",
				{ "Test B ", "  Value = 3", "End ", " ", "" } },
			{ "f_long.ini", longComment + "End\n",
				{ "", " ", "End ", "" } },
			{ "f_exact.ini", "x\n" + exact + "y",
				{ "x ", "k = " + string(1024, 'v'), " ", "y" } },
		};
		// (f_exact: the original's 1028 bytes have no terminator; its strlen runs into the next member, m_seps, so
		// retail's line is undefined there. Natively the 1028 bytes are the line; the next starts where the
		// original's does, with the newline alone: one space.)
		fixture.writeFile("Data/INI/f_other.ini", "Other\nEnd\n");
		for (const FixedFile &f : files)
			fixture.writeFile(string("Data/INI/") + f.name, f.data);
		std::vector<string> randomData;
		for (int i = 0; i < randomFiles; ++i)
		{
			string d = randomFile();
			bool unterminated = false;
			originalLines(d, unterminated);
			if (unterminated)
				d.insert(d.size() / 2, ";");	// (a run of 1028 bytes with no ';' or NUL: undefined in the original)
			originalLines(d, unterminated);
			if (unterminated)
				d = "Test\n";
			char name[32];
			std::snprintf(name, sizeof(name), "r%04d.ini", i);
			fixture.writeFile(string("Data/INI/") + name, d);
			randomData.push_back(d);
		}
		startup.initFileSystems();

		for (const FixedFile &f : files)
		{
			bool unterminated = false;
			const std::vector<string> original = originalLines(f.data, unterminated);
			const bool exactCase = string(f.name) == "f_exact.ini";
			if (!exactCase)
				check(original == f.lines, string(f.name) + ": the original reader's lines are the ones written out");
			else
				check(original.size() == f.lines.size() && original[2] == " " && original[3] == "y", string(f.name) + ": the original reader splits after 1028 bytes");
			char text[160];
			const UnsignedInt got = loadRetailCRC(f.name);
			std::snprintf(text, sizeof(text), "%s through INI::load: %08X, the lines written out give %08X", f.name, got, crcOf(f.lines));
			check(got == crcOf(f.lines), text);
		}
		{
			// The INI CRC's own Xfer only: a file loaded with another between leaves it as it was.
			const UnsignedInt alone = loadRetailCRC("f_lines.ini");
			const UnsignedInt with = loadRetailCRC("f_lines.ini", "f_other.ini");
			check(alone == with && alone != 0, "a file loaded with another Xfer does not reach the retail INI CRC");
		}

		// ---- 3. random files
		long lines = 0, differ = 0, positions = 0;
		for (size_t i = 0; i < randomData.size(); ++i)
		{
			const string &d = randomData[i];
			bool unterminated = false;
			std::vector<size_t> consumed(d.size() + 2);
			const std::vector<string> original = originalLines(d, unterminated, consumed.data());
			const std::vector<string> pieces = mergedPieces(d);
			if (pieces.size() != original.size())
				++positions;
			size_t at = 0;
			for (size_t k = 0; k < pieces.size() && k < original.size(); ++k)
			{
				at += pieces[k].size();
				if (at != consumed[k])
					++positions;
				++lines;
				if (retailText(pieces[k]) != original[k])
				{
					if (++differ <= 5)
						std::printf("random file %zu line %zu: native '%s', original '%s'\n", i, k, shown(retailText(pieces[k])).c_str(), shown(original[k]).c_str());
				}
			}
			char name[32];
			std::snprintf(name, sizeof(name), "r%04d.ini", int(i));
			const UnsignedInt got = loadRetailCRC(name);
			if (got != crcOf(original))
			{
				char text[160];
				std::snprintf(text, sizeof(text), "random file %s (%zu bytes) through INI::load: %08X, the original reader %08X",
					name, d.size(), got, crcOf(original));
				check(false, text);
			}
		}
		// More random files, in memory only: the line texts and where each line starts.
		for (int i = 0; i < textCases; ++i)
		{
			const string d = randomFile();
			bool unterminated = false;
			std::vector<size_t> consumed(d.size() + 2);
			const std::vector<string> original = originalLines(d, unterminated, consumed.data());
			if (unterminated)
				continue;
			const std::vector<string> pieces = mergedPieces(d);
			if (pieces.size() != original.size())
				++positions;
			size_t at = 0;
			for (size_t k = 0; k < pieces.size() && k < original.size(); ++k)
			{
				at += pieces[k].size();
				positions += at != consumed[k];
				++lines;
				if (retailText(pieces[k]) != original[k] && ++differ <= 5)
					std::printf("random text %d line %zu: native '%s', original '%s'\n", i, k, shown(retailText(pieces[k])).c_str(), shown(original[k]).c_str());
			}
		}
		check(differ == 0, "random files: nativeINIRetailLineText gives the original reader's line for every piece (" + std::to_string(differ) + " of " + std::to_string(lines) + " differ)");
		check(positions == 0, "random files: the merged reader's pieces start where the original reader's lines do (" + std::to_string(positions) + " differ)");
		std::printf("%d random files through INI::load, %d more in memory, %ld lines; %d reader assertions met on purpose\n",
			int(randomData.size()), textCases, lines, s_assertions);
		startup.shutdownFileSystems();
	}
	DebugSetCrashHandler(nullptr);
	startup.shutdownMemory();
	std::printf("%d checks, %d failed: %s\n", s_checks, s_failures, s_failures ? "FAILED" : "ok");
	return s_failures ? 1 : 0;
}
