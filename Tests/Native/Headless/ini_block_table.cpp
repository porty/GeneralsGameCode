// The INI block types the native headless slice can parse. The engine's table is
// INIBlockTable.cpp, which names a parser in nearly every subsystem; this one has
// the same lookup over the subset whose owners are ported. A block type missing
// here is reported as "Unknown block" by INI::load, as an unknown type is in the
// engine. Add an entry, in the engine table's order, when its owner is ported.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/INI.h"

extern void parseReallyLowMHz( INI* ini);		// GameLOD.cpp, as INIBlockTable.cpp declares it

namespace {

struct BlockParse
{
	const char *token;
	INIBlockParse parse;
};

const BlockParse theNativeTypeTable[] =
{
	{ "AudioEvent",                     INI::parseAudioEventDefinition },
	{ "AudioSettings",                  INI::parseAudioSettingsDefinition },
	{ "BenchProfile",                   INI::parseBenchProfile },
	{ "Bridge",                         INI::parseTerrainBridgeDefinition },
	{ "DialogEvent",                    INI::parseDialogDefinition },
	{ "DynamicGameLOD",                 INI::parseDynamicGameLODDefinition },
	{ "GameData",                       INI::parseGameDataDefinition },
	{ "Language",                       INI::parseLanguageDefinition },
	{ "LODPreset",                      INI::parseLODPreset },
	{ "MiscAudio",                      INI::parseMiscAudio },
	{ "MultiplayerColor",               INI::parseMultiplayerColorDefinition },
	{ "MultiplayerSettings",            INI::parseMultiplayerSettingsDefinition },
	{ "MultiplayerStartingMoneyChoice", INI::parseMultiplayerStartingMoneyChoiceDefinition },
	{ "MusicTrack",                     INI::parseMusicTrackDefinition },
	{ "PlayerTemplate",                 INI::parsePlayerTemplateDefinition },
	{ "Rank",                           INI::parseRankDefinition },
	{ "ReallyLowMHz",                   parseReallyLowMHz },
	{ "Road",                           INI::parseTerrainRoadDefinition },
	{ "Science",                        INI::parseScienceDefinition },
	{ "StaticGameLOD",                  INI::parseStaticGameLODDefinition },
	{ "Terrain",                        INI::parseTerrainDefinition },
	{ "Upgrade",                        INI::parseUpgradeDefinition },
	{ "WaterSet",                       INI::parseWaterSettingDefinition },
	{ "WaterTransparency",              INI::parseWaterTransparencyDefinition },
	{ "Weather",                        INI::parseWeatherDefinition },
};

} // namespace

INIBlockParse findINIBlockParse(const char* token)
{
	for (size_t i = 0; i < ARRAY_SIZE(theNativeTypeTable); ++i)
	{
		if (strcmp(theNativeTypeTable[i].token, token) == 0)
		{
			return theNativeTypeTable[i].parse;
		}
	}

	return nullptr;
}
