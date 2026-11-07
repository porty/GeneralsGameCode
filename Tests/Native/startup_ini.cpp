// Production INI reader test (Core Common/INI/INI.cpp) over synthetic INI files
// written here: line handling (comments, CR/LF, whitespace, over-long lines, no
// trailing newline), block dispatch, field parsers, directory loading order,
// archive files and error paths. No retail assets.
//
// The block table is this test's own findINIBlockParse (the engine's is
// INIBlockTable.cpp), so dispatch is exercised with synthetic block types.
#include "Headless/headless_startup.h"

#include "Common/FileSystem.h"
#include "Common/GameCommon.h"
#include "Common/INI.h"
#include "Common/INIException.h"
#include "Lib/BaseType.h"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)

namespace {

struct TestBlock
{
	AsciiString name;
	Int intValue = 0;
	UnsignedInt unsignedValue = 0;
	Real realValue = 0;
	Bool boolValue = FALSE;
	AsciiString text;
	AsciiString quoted;
	RGBColor color = { 0, 0, 0 };
	Coord3D position = { 0, 0, 0 };
	Real percent = 0;
	Int index = -1;
	Int lookup = -1;
	UnsignedInt bits = 0;
	UnsignedInt wideBits = 0;
	std::vector<AsciiString> list;
	UnsignedByte byteValue = 0; // parseUnsignedByte stores through Byte*
	Short shortValue = 0;
	UnsignedShort unsignedShortValue = 0;
	Real positive = 0;
	VeterancyLevelFlags veterancy = 0;
};

const char *const kIndexNames[] = { "Zero", "One", "Two", nullptr };
const LookupListRec kLookup[] = { { "Low", 10 }, { "High", 99 }, { nullptr, 0 } };
const char *const kBitNames[] = { "A", "B", "C", "D", nullptr };
// 34 names: the last two have no bit in a 32-bit field.
const char *const kWideBitNames[] = {
	"N0", "N1", "N2", "N3", "N4", "N5", "N6", "N7", "N8", "N9", "N10", "N11", "N12", "N13", "N14", "N15", "N16",
	"N17", "N18", "N19", "N20", "N21", "N22", "N23", "N24", "N25", "N26", "N27", "N28", "N29", "N30", "N31",
	"N32", "N33", nullptr };

const FieldParse kTestFields[] =
{
	{ "Int",           INI::parseInt,                nullptr,     offsetof(TestBlock, intValue) },
	{ "Unsigned",      INI::parseUnsignedInt,        nullptr,     offsetof(TestBlock, unsignedValue) },
	{ "Real",          INI::parseReal,               nullptr,     offsetof(TestBlock, realValue) },
	{ "Bool",          INI::parseBool,               nullptr,     offsetof(TestBlock, boolValue) },
	{ "Text",          INI::parseAsciiString,        nullptr,     offsetof(TestBlock, text) },
	{ "Quoted",        INI::parseQuotedAsciiString,  nullptr,     offsetof(TestBlock, quoted) },
	{ "Color",         INI::parseRGBColor,           nullptr,     offsetof(TestBlock, color) },
	{ "Position",      INI::parseCoord3D,            nullptr,     offsetof(TestBlock, position) },
	{ "Percent",       INI::parsePercentToReal,      nullptr,     offsetof(TestBlock, percent) },
	{ "Index",         INI::parseIndexList,          kIndexNames, offsetof(TestBlock, index) },
	{ "Lookup",        INI::parseLookupList,         kLookup,     offsetof(TestBlock, lookup) },
	{ "Bits",          INI::parseBitString32,        kBitNames,   offsetof(TestBlock, bits) },
	{ "WideBits",      INI::parseBitString32,        kWideBitNames, offsetof(TestBlock, wideBits) },
	{ "List",          INI::parseAsciiStringVector,  nullptr,     offsetof(TestBlock, list) },
	{ "Byte",          INI::parseUnsignedByte,       nullptr,     offsetof(TestBlock, byteValue) },
	{ "Short",         INI::parseShort,              nullptr,     offsetof(TestBlock, shortValue) },
	{ "UnsignedShort", INI::parseUnsignedShort,      nullptr,     offsetof(TestBlock, unsignedShortValue) },
	{ "Positive",      INI::parsePositiveNonZeroReal, nullptr,    offsetof(TestBlock, positive) },
	{ "Veterancy",     INI::parseVeterancyLevelFlags, nullptr,    offsetof(TestBlock, veterancy) },
	{ nullptr,         nullptr,                      nullptr,     0 }
};

std::vector<TestBlock> s_blocks;
std::vector<std::string> s_order; // file-order record of "Marker" blocks
int s_crashes = 0;

void parseTestBlock(INI *ini)
{
	s_blocks.push_back(TestBlock());
	s_blocks.back().name = ini->getNextToken();
	ini->initFromINI(&s_blocks.back(), kTestFields);
}

// "Marker <name>" on one line, no body: records load order across files.
void parseMarkerBlock(INI *ini)
{
	s_order.push_back(ini->getNextToken());
}

void countCrash(const char *message)
{
	++s_crashes;
	std::fprintf(stderr, "(expected) %s\n", message);
}

void reset()
{
	s_blocks.clear();
	s_order.clear();
	s_crashes = 0;
}

void load(const char *path)
{
	INI ini;
	ini.load(path, INI_LOAD_OVERWRITE, nullptr);
}

enum Failure { kNone, kErrorCode, kINIException };

Failure loadExpectingFailure(const char *path, std::string *message = nullptr)
{
	try
	{
		load(path);
	}
	catch (INIException &e)
	{
		if (message != nullptr && e.mFailureMessage != nullptr)
			*message = e.mFailureMessage;
		return kINIException;
	}
	catch (...)
	{
		return kErrorCode;
	}
	return kNone;
}

bool near(Real a, Real b) { return std::fabs(a - b) < 1e-5f; }

} // namespace

INIBlockParse findINIBlockParse(const char *token)
{
	if (std::strcmp(token, "Test") == 0)
		return parseTestBlock;
	if (std::strcmp(token, "Marker") == 0)
		return parseMarkerBlock;
	return nullptr;
}

int main()
{
	headless::Startup startup;
	startup.initMemory();
	{
	headless::Fixture fixture("startup_ini");

	// Every field type; comments, CR/LF, blank lines, mixed indentation and case of End.
	fixture.writeFile("Data/INI/Fields.ini",
		"; leading comment line\r\n"
		"\r\n"
		"Test First ; trailing comment\r\n"
		"  Int = -42\r\n"
		"  Unsigned = 4000000000\r\n"
		"  Real = 2.5\r\n"
		"  Bool = Yes\r\n"
		"  Text = plain\r\n"
		"  Quoted = \"two words\"\r\n"
		"  Color = R:255 G:128 B:0\r\n"
		"  Position = X:1.5 Y:-2 Z:+3\r\n"
		"  Percent = 25%\r\n"
		"  Index = two\r\n"
		"  Lookup = High\r\n"
		"  Bits = A C\r\n"
		"  WideBits = N0 N31\r\n"
		"  List = x y z\r\n"
		"  Byte = 255\r\n"
		"  Short = -32768\r\n"
		"  UnsignedShort = 65535\r\n"
		"  Positive = 0.125\r\n"
		"  Veterancy = -REGULAR\r\n"
		"end\r\n"
		"Test Second\n"
		"  Int=7\n"
		"  Bits = +B\n"
		"  Bits = -A\n"
		"  Veterancy = NONE +REGULAR +ELITE\n"
		"End"); // no trailing newline

	startup.initFileSystems();

	reset();
	load("Data\\INI\\Fields.ini");
	CHECK(s_blocks.size() == 2);
	{
		const TestBlock &b = s_blocks[0];
		CHECK(b.name.compare("First") == 0);
		CHECK(b.intValue == -42);
		CHECK(b.unsignedValue == 4000000000u);
		CHECK(near(b.realValue, 2.5f));
		CHECK(b.boolValue == TRUE);
		CHECK(b.text.compare("plain") == 0);
		CHECK(b.quoted.compare("two words") == 0);
		CHECK(near(b.color.red, 1.0f) && near(b.color.green, 128 / 255.0f) && near(b.color.blue, 0));
		CHECK(near(b.position.x, 1.5f) && near(b.position.y, -2) && near(b.position.z, 3));
		CHECK(near(b.percent, 0.25f));
		CHECK(b.index == 2);
		CHECK(b.lookup == 99);
		CHECK(b.bits == ((1u << 0) | (1u << 2)));
		CHECK(b.wideBits == 0x80000001u); // the 32nd name is the top bit
		CHECK(b.list.size() == 3 && b.list[2].compare("z") == 0);
		CHECK(b.byteValue == 255 && b.shortValue == -32768 && b.unsignedShortValue == 65535);
		CHECK(near(b.positive, 0.125f));
		// The shipped x86 layout: LEVEL_REGULAR is bit 31 ("1 << (0 - 1)" on x86), the others bits 0-2.
		CHECK(b.veterancy == 0x7fffffffu);
		CHECK(!getVeterancyLevelFlag(b.veterancy, LEVEL_REGULAR) && getVeterancyLevelFlag(b.veterancy, LEVEL_VETERAN));
		CHECK(getVeterancyLevelFlag(VETERANCY_LEVEL_FLAGS_ALL, LEVEL_REGULAR)); // DieModule's default
		const TestBlock &c = s_blocks[1];
		CHECK(c.intValue == 7);
		CHECK(c.bits == (1u << 1)); // +B on 0, then -A
		CHECK(c.veterancy == 0x80000002u);
	}
	CHECK(s_crashes == 0);

	// Directory loading ("Name.ini" first, then "Name\" files, then its
	// subdirectories, each level sorted) is how GlobalData and the stores find
	// their split data; this is the INI equivalent of an include.
	fixture.writeFile("Data/INI/Order.ini", "Marker root\n");
	fixture.writeFile("Data/INI/Order/b.ini", "Marker b\n");
	fixture.writeFile("Data/INI/Order/a.ini", "Marker a\n");
	fixture.writeFile("Data/INI/Order/sub/c.ini", "Marker c\n");
	fixture.writeFile("Data/INI/Order/sub/notini.txt", "Marker never\n");
	reset();
	{
		INI ini;
		CHECK(ini.loadFileDirectory("Data\\INI\\Order", INI_LOAD_OVERWRITE, nullptr) == 4);
	}
	CHECK(s_order.size() == 4);
	CHECK(s_order[0] == "root" && s_order[1] == "a" && s_order[2] == "b" && s_order[3] == "c");
	reset();
	{
		INI ini; // without subdirectories
		CHECK(ini.loadDirectory("Data\\INI\\Order", INI_LOAD_OVERWRITE, nullptr, 0) == 2);
		CHECK(s_order.size() == 2 && s_order[0] == "a" && s_order[1] == "b");
	}
	{
		INI ini; // nothing to load: ExpectFileFound throws
		bool threw = false;
		try { ini.loadFileDirectory("Data\\INI\\Missing", INI_LOAD_OVERWRITE, nullptr); }
		catch (...) { threw = true; }
		CHECK(threw);
		CHECK(ini.loadFileDirectory("Data\\INI\\Missing", INI_LOAD_OVERWRITE, nullptr, INI::LoadFlags_SearchSubDirs) == 0);
	}

	// Archived INI with the same dispatch.
	fixture.writeBig("Ini.big", { { "Data\\INI\\Archived.ini", "Marker fromArchive\r\n" } });
	startup.shutdownFileSystems();
	startup.initFileSystems();
	reset();
	load("Data\\INI\\Archived.ini");
	CHECK(s_order.size() == 1 && s_order[0] == "fromArchive");

#ifdef DEBUG_CRASHING
	// Error paths report through DEBUG_CRASH before they throw; count them instead
	// of applying RTS_ASSERT_POLICY.
	DebugSetCrashHandler(countCrash);
	const int expectCrash = 1;
#else
	const int expectCrash = 0;
#endif

	// Unknown block type: error code, no partial state left open.
	fixture.writeFile("Data/INI/UnknownBlock.ini", "Bogus Thing\nEnd\n");
	reset();
	CHECK(loadExpectingFailure("Data\\INI\\UnknownBlock.ini") == kErrorCode);
	CHECK(s_crashes == expectCrash);

	// Bad field value: the field and block handlers turn it into an INIException
	// that names the file and the line.
	fixture.writeFile("Data/INI/BadValue.ini", "Test Bad\n  Int = notanumber\nEnd\n");
	reset();
	std::string message;
	CHECK(loadExpectingFailure("Data\\INI\\BadValue.ini", &message) == kINIException);
	CHECK(message.find("BadValue.ini") != std::string::npos);
	CHECK(message.find("Test Bad") != std::string::npos);

	// Out-of-range and malformed values for the checked parsers.
	const char *const badValues[] = {
		"Byte = 256", "Byte = -1", "Short = 32768", "UnsignedShort = -1", "Positive = 0",
		"Bool = maybe", "Index = Three", "Lookup = Middle", "Color = R:1 G:2", "Color = R:1 G:2 B:256",
		"Position = X:1 Y:2", "Bits = A +B", "Real = x",
		"WideBits = N32", "WideBits = +N33", "Int = 4294967296", "Unsigned = -4294967296",
	};
	for (size_t i = 0; i < ARRAY_SIZE(badValues); ++i)
	{
		fixture.writeFile("Data/INI/Bad.ini", std::string("Test Bad\n  ") + badValues[i] + "\nEnd\n");
		reset();
		if (loadExpectingFailure("Data\\INI\\Bad.ini") != kINIException)
		{
			std::fprintf(stderr, "value '%s' was accepted\n", badValues[i]);
			CHECK(false);
		}
	}

	// Missing End at end of file.
	fixture.writeFile("Data/INI/NoEnd.ini", "Test Open\n  Int = 1\n");
	reset();
	CHECK(loadExpectingFailure("Data\\INI\\NoEnd.ini") == kINIException);

	// Unknown field: reported, the rest of the block still parses.
	fixture.writeFile("Data/INI/UnknownField.ini", "Test Partial\n  Nope = 1\n  Int = 3\nEnd\n");
	reset();
	load("Data\\INI\\UnknownField.ini");
	CHECK(s_blocks.size() == 1 && s_blocks[0].intValue == 3);
	CHECK(s_crashes == expectCrash);

	// Lines longer than INI_MAX_CHARS_PER_LINE are cut at the limit (reported);
	// the rest of the physical line is read as the next line. Here the remainder
	// is the tail of a comment, so it is blank after comment stripping.
	{
		std::string longLine = "  Text = " + std::string(INI_MAX_CHARS_PER_LINE - 9, 'x');
		longLine += ";" + std::string(600, 'y');
		fixture.writeFile("Data/INI/Long.ini", "Test Long\n" + longLine + "\n  Int = 5\nEnd\n");
		reset();
		load("Data\\INI\\Long.ini");
		CHECK(s_blocks.size() == 1);
		CHECK(s_blocks[0].text.getLength() == INI_MAX_CHARS_PER_LINE - 9);
		CHECK(s_blocks[0].intValue == 5);
		CHECK(s_crashes == expectCrash);
	}

	// Quoted-string edge cases. A lone opening quote followed by a one-character
	// word keeps the legacy result (the word is dropped) but used to read before
	// the start of its buffer; a lone quote at the end of a line is an error.
	{
		fixture.writeFile("Data/INI/Quotes.ini",
			"Test Q1\n  Quoted = \" a\nEnd\n"
			"Test Q2\n  Quoted = \" xy\nEnd\n"
			"Test Q3\n  Quoted = \"a\"\nEnd\n"
			"Test Q4\n  Quoted = unquoted\nEnd\n"
			"Test Q5\n  Text = \"left right\"\nEnd\n"
			"Test Q6\n  Quoted = \"" + std::string(INI_MAX_CHARS_PER_LINE - 14, 'q') + "\"\nEnd\n");
		reset();
		load("Data\\INI\\Quotes.ini");
		CHECK(s_blocks.size() == 6);
		CHECK(s_blocks[0].quoted.isEmpty());
		CHECK(s_blocks[1].quoted.compare(" xy") == 0);
		CHECK(s_blocks[2].quoted.compare("a") == 0);
		CHECK(s_blocks[3].quoted.compare("unquoted") == 0);
		CHECK(s_blocks[4].text.compare("left right") == 0);
		CHECK(s_blocks[5].quoted.getLength() == INI_MAX_CHARS_PER_LINE - 14);
		fixture.writeFile("Data/INI/LoneQuote.ini", "Test Q\n  Quoted = \"\nEnd\n");
		reset();
		CHECK(loadExpectingFailure("Data\\INI\\LoneQuote.ini") == kINIException);
	}

	// Empty and comment-only files are valid and produce nothing.
	fixture.writeFile("Data/INI/Empty.ini", "");
	fixture.writeFile("Data/INI/Comments.ini", ";a\n;b\r\n   ;c");
	reset();
	load("Data\\INI\\Empty.ini");
	load("Data\\INI\\Comments.ini");
	CHECK(s_blocks.empty() && s_order.empty());

	// Missing file.
	reset();
	CHECK(loadExpectingFailure("Data\\INI\\DoesNotExist.ini") == kErrorCode);

#ifdef DEBUG_CRASHING
	DebugSetCrashHandler(nullptr);
#endif

	// Numeric scanners (std::from_chars path): sign handling and suffixes.
	CHECK(INI::scanInt("+5") == 5);
	CHECK(INI::scanInt("12abc") == 12); // like sscanf, trailing text is ignored
	CHECK(INI::scanUnsignedInt("4294967295") == 4294967295u);
	// 32-bit magnitudes convert modulo 2^32 as before; larger ones are invalid
	// (they used to wrap through Int64 or saturate past it).
	CHECK(INI::scanInt("2147483648") == (-2147483647 - 1));
	CHECK(INI::scanInt("4294967295") == -1);
	CHECK(INI::scanInt("-2147483648") == (-2147483647 - 1));
	CHECK(INI::scanUnsignedInt("-1") == 4294967295u);
	CHECK(INI::scanUnsignedInt("-4294967295") == 1u);
	{
		const char *const tooWide[] = { "4294967296", "-4294967296", "99999999999999999999", "-99999999999999999999" };
		for (const char *token : tooWide)
		{
			bool intThrew = false, unsignedThrew = false;
			try { INI::scanInt(token); } catch (...) { intThrew = true; }
			try { INI::scanUnsignedInt(token); } catch (...) { unsignedThrew = true; }
			CHECK(intThrew && unsignedThrew);
		}
	}
	// Real: the same results from std::from_chars and from the sscanf fallback
	// (native_startup_ini_float_fallback builds INI.cpp with the latter, the path
	// libc++ before LLVM 20 takes).
	CHECK(near(INI::scanReal("-0.25"), -0.25f));
	CHECK(near(INI::scanReal("1e3"), 1000.0f));
	CHECK(near(INI::scanReal("+1.5"), 1.5f));
	CHECK(near(INI::scanReal("2.5abc"), 2.5f)); // trailing text is ignored
	CHECK(near(INI::scanReal(".5"), 0.5f));
	CHECK(std::isinf(INI::scanReal("1e40")) && INI::scanReal("1e40") > 0.0f);
	{
		const char *const invalid[] = { "abc", "+-1.0", "-", "." };
		for (const char *token : invalid)
		{
			bool threw = false;
			try { INI::scanReal(token); } catch (...) { threw = true; }
			CHECK(threw);
		}
	}
	{
		bool threw = false;
		try { INI::scanInt("+-1"); } catch (...) { threw = true; }
		CHECK(threw);
	}

	// Declaration and end-of-block helpers used by the map and save loaders.
	{
		char decl[] = "  Object   Tank  ";
		CHECK(INI::isDeclarationOfType("object", "TANK", decl));
		char other[] = "Object Tanks";
		CHECK(!INI::isDeclarationOfType("Object", "Tank", other));
		char end1[] = "  END  ";
		char end2[] = "Ending";
		char end3[] = "End";
		CHECK(INI::isEndOfBlock(end1));
		CHECK(!INI::isEndOfBlock(end2));
		CHECK(!INI::isEndOfBlock(end3)); // requires something after "End" (legacy)
		CHECK(std::strcmp(end1, "  END  ") == 0); // restored
	}

	// Engine strings must be released before the allocator shuts down.
	std::vector<TestBlock>().swap(s_blocks);
	std::vector<std::string>().swap(s_order);
	startup.shutdownFileSystems();
	}
	startup.shutdownMemory();
	std::puts("startup_ini: ok");
	return 0;
}
