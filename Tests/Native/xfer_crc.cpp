// Production XferCRC, Xfer typed members and the INI line CRC against the Windows
// reference: Reference/xfer_crc_windows.txt is the output of the original EA code
// (Reference/xfer_crc_capture.cpp, i686 MinGW under Wine) over the synthetic
// inputs in Reference/xfer_crc_inputs.h. This test prints the same report from
// the production code and compares it line by line.
//
//   native_xfer_crc_test REFERENCE.txt
#include "Headless/headless_startup.h"
#include "Reference/xfer_crc_inputs.h"

#include "Common/INI.h"
#include "Common/Upgrade.h"
#include "Common/XferCRC.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace xfer_crc_inputs;

namespace {

std::vector<std::string> s_report;

void report(const char *format, ...)
{
	char line[256];
	va_list args;
	va_start(args, format);
	std::vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	s_report.push_back(line);
}

// Every field the synthetic INI files use, parsed into a sink: the CRC covers the
// lines INI::load reads, whatever the blocks are.
AsciiString s_sink;
const FieldParse kSinkFields[] =
{
	{ "Gravity",              INI::parseAsciiString, nullptr, 0 },
	{ "MaxCameraHeight",      INI::parseAsciiString, nullptr, 0 },
	{ "UseFPSLimit",          INI::parseAsciiString, nullptr, 0 },
	{ "FramesPerSecondLimit", INI::parseAsciiString, nullptr, 0 },
	{ "Value",                INI::parseAsciiString, nullptr, 0 },
	{ "Text",                 INI::parseAsciiString, nullptr, 0 },
	{ "SkyTexture",           INI::parseAsciiString, nullptr, 0 },
	{ "WaterRepeatCount",     INI::parseAsciiString, nullptr, 0 },
	{ "UScrollPerMS",         INI::parseAsciiString, nullptr, 0 },
	{ "TransparentWaterDepth", INI::parseAsciiString, nullptr, 0 },
	{ "StandingWaterColor",   INI::parseAsciiString, nullptr, 0 },
	{ "DiffuseColor",         INI::parseAsciiString, nullptr, 0 },
	{ "SnowEnabled",          INI::parseAsciiString, nullptr, 0 },
	{ "SnowBoxDimensions",    INI::parseAsciiString, nullptr, 0 },
	{ "SciencePurchasePointCost", INI::parseAsciiString, nullptr, 0 },
	{ "IsGrantable",          INI::parseAsciiString, nullptr, 0 },
	{ "DisplayName",          INI::parseAsciiString, nullptr, 0 },
	{ "PrerequisiteSciences", INI::parseAsciiString, nullptr, 0 },
	{ "StartCountdownTimer",  INI::parseAsciiString, nullptr, 0 },
	{ "MaxBeaconsPerPlayer",  INI::parseAsciiString, nullptr, 0 },
	{ "UseShroud",            INI::parseAsciiString, nullptr, 0 },
	{ "ShowRandomColor",      INI::parseAsciiString, nullptr, 0 },
	{ "RGBColor",             INI::parseAsciiString, nullptr, 0 },
	{ "RGBNightColor",        INI::parseAsciiString, nullptr, 0 },
	{ "TooltipName",          INI::parseAsciiString, nullptr, 0 },
	{ "Default",              INI::parseAsciiString, nullptr, 0 },
	{ "Texture",              INI::parseAsciiString, nullptr, 0 },
	{ "Class",                INI::parseAsciiString, nullptr, 0 },
	{ "BlendEdges",           INI::parseAsciiString, nullptr, 0 },
	{ "RestrictConstruction", INI::parseAsciiString, nullptr, 0 },
	{ "RoadWidth",            INI::parseAsciiString, nullptr, 0 },
	{ "RoadWidthInTexture",   INI::parseAsciiString, nullptr, 0 },
	{ "BridgeScale",          INI::parseAsciiString, nullptr, 0 },
	{ "RadarColor",           INI::parseAsciiString, nullptr, 0 },
	{ "BridgeModelName",      INI::parseAsciiString, nullptr, 0 },
	{ "NumFXPerType",         INI::parseAsciiString, nullptr, 0 },
	{ "TowerObjectNameFromLeft", INI::parseAsciiString, nullptr, 0 },
	{ "TransitionToOCL",      INI::parseAsciiString, nullptr, 0 },
	{ "RankName",            INI::parseAsciiString, nullptr, 0 },
	{ "SkillPointsNeeded",   INI::parseAsciiString, nullptr, 0 },
	{ "SciencePurchasePointsGranted", INI::parseAsciiString, nullptr, 0 },
	{ "SciencesGranted",     INI::parseAsciiString, nullptr, 0 },
	{ "Side",                INI::parseAsciiString, nullptr, 0 },
	{ "BaseSide",            INI::parseAsciiString, nullptr, 0 },
	{ "PlayableSide",        INI::parseAsciiString, nullptr, 0 },
	{ "StartMoney",          INI::parseAsciiString, nullptr, 0 },
	{ "PreferredColor",      INI::parseAsciiString, nullptr, 0 },
	{ "IntrinsicSciences",   INI::parseAsciiString, nullptr, 0 },
	{ "ProductionCostChange", INI::parseAsciiString, nullptr, 0 },
	{ "ProductionVeterancyLevel", INI::parseAsciiString, nullptr, 0 },
	{ "IsObserver",          INI::parseAsciiString, nullptr, 0 },
	{ "StartingBuilding",    INI::parseAsciiString, nullptr, 0 },
	{ "BuildTime",           INI::parseAsciiString, nullptr, 0 },
	{ "Type",                INI::parseAsciiString, nullptr, 0 },
	{ "BuildCost",           INI::parseAsciiString, nullptr, 0 },
	{ "ResearchSound",       INI::parseAsciiString, nullptr, 0 },
	{ "AcademyClassify",     INI::parseAsciiString, nullptr, 0 },
	{ nullptr,                nullptr,               nullptr, 0 }
};

void parseSinkBlock(INI *ini)
{
	ini->initFromINI(&s_sink, kSinkFields);
}

void loadIni(XferCRC &crc, const IniFile &file)
{
	AsciiString path("Data\\INI\\");
	path.concat(file.name);
	INI ini;
	ini.load(path, INI_LOAD_OVERWRITE, &crc);
}

} // namespace

INIBlockParse findINIBlockParse(const char *token)
{
	static const char *const kBlocks[] = { "Test", "GameData", "WaterSet", "WaterTransparency", "Weather", "Science",
		"MultiplayerSettings", "MultiplayerColor", "MultiplayerStartingMoneyChoice", "Terrain", "Road", "Bridge",
		"Rank", "PlayerTemplate", "Upgrade" };
	for (const char *block : kBlocks)
		if (std::strcmp(token, block) == 0)
			return parseSinkBlock;
	return nullptr;
}

int main(int argc, char **argv)
{
	if (argc != 2)
	{
		std::fprintf(stderr, "usage: %s REFERENCE.txt\n", argv[0]);
		return 2;
	}

	headless::Startup startup;
	startup.initMemory();
	{
		headless::Fixture fixture("xfer_crc");
		for (const IniFile &file : kIniFiles)
			fixture.writeFile(std::string("Data/INI/") + file.name, std::string(file.data, file.size));
		startup.initFileSystems();

		for (unsigned length = 0; length <= kRawMaxLength; ++length)
		{
			// Odd offset: INI hashes its line buffer and strings at any alignment.
			unsigned char storage[17];
			unsigned char *bytes = storage + 1;
			for (unsigned i = 0; i < length; ++i)
				bytes[i] = UnsignedByte(i + 1);
			XferCRC crc;
			crc.xferUser(bytes, Int(length));
			report("raw %u %08X", length, crc.getCRC());
		}
		for (int value : kInts)
		{
			XferCRC crc; Int v = value; crc.xferInt(&v);
			report("int %d %08X", value, crc.getCRC());
		}
		for (unsigned value : kUnsignedInts)
		{
			XferCRC crc; UnsignedInt v = value; crc.xferUnsignedInt(&v);
			report("unsigned %u %08X", value, crc.getCRC());
		}
		for (size_t i = 0; i < ARRAY_SIZE(kReals); ++i)
		{
			XferCRC crc; Real v = kReals[i]; crc.xferReal(&v);
			report("real %d %08X", int(i), crc.getCRC());
		}
		for (unsigned short value : kUnsignedShorts)
		{
			XferCRC crc; UnsignedShort v = value; crc.xferUnsignedShort(&v);
			report("ushort %u %08X", unsigned(value), crc.getCRC());
		}
		{
			XferCRC crc; Int64 v = 0x0123456789ABCDEFLL; crc.xferInt64(&v);
			report("int64 0123456789ABCDEF %08X", crc.getCRC());
		}
		{
			XferCRC crc; AsciiString s("GameData"); crc.xferAsciiString(&s);
			report("ascii GameData %08X", crc.getCRC());
		}
		{
			XferCRC crc;
			for (int value : kInts) { Int v = value; crc.xferInt(&v); }
			for (float value : kReals) { Real v = value; crc.xferReal(&v); }
			unsigned char bytes[] = { 0xFF, 0x80, 0x7F };
			crc.xferUser(bytes, 3);
			report("sequence %08X", crc.getCRC());
		}
		{
			// RETAIL_COMPATIBLE_CRC hashes the first 16 bytes of the 512-bit mask, the
			// size of the original 128-bit one, whatever the bitset's word size.
			XferCRC crc; UpgradeMaskType mask;
			for (int bit : kUpgradeBits)
				mask.set(bit);
			crc.xferUpgradeMask(&mask);
			report("upgrademask %08X", crc.getCRC());
		}
		for (const IniFile &file : kIniFiles)
		{
			XferCRC crc;
			loadIni(crc, file);
			report("ini %s %08X", file.name, crc.getCRC());
		}
		{
			XferCRC crc;
			loadIni(crc, kIniFiles[0]);
			loadIni(crc, kIniFiles[1]);
			report("gamedata %08X", crc.getCRC());
		}
		{
			XferCRC crc;
			for (unsigned index : kStartupSequence)
				loadIni(crc, kIniFiles[index]);
			report("startup %08X", crc.getCRC());
		}
		s_sink.clear(); // engine-allocated: release before the allocator shuts down
		startup.shutdownFileSystems();
	}
	startup.shutdownMemory();

	std::ifstream in(argv[1]);
	std::vector<std::string> reference;
	for (std::string line; std::getline(in, line);)
		if (line.compare(0, 1, "#") != 0) // provenance header
			reference.push_back(line);
	bool ok = !reference.empty() && reference.size() == s_report.size();
	for (size_t i = 0; i < s_report.size(); ++i)
	{
		const char *expected = i < reference.size() ? reference[i].c_str() : "(missing)";
		if (s_report[i] != expected)
		{
			std::fprintf(stderr, "mismatch: native '%s', Windows reference '%s'\n", s_report[i].c_str(), expected);
			ok = false;
		}
	}
	std::printf("%zu values compared with %s: %s\n", s_report.size(), argv[1], ok ? "match" : "MISMATCH");
	return ok ? 0 : 1;
}
