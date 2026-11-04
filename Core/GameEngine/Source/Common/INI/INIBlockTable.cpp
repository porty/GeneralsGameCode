/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: INIBlockTable.cpp ////////////////////////////////////////////////////////////////////////
// Desc:   The INI block types and their parsers, split out of INI.cpp
///////////////////////////////////////////////////////////////////////////////////////////////////
//
// TheSuperHackers @build The table names a block parser in nearly every engine
// subsystem, so it lives apart from the INI reader in INI.cpp. Builds that link
// the whole engine link this unit and get the original table, in the original
// order; a build that links only part of the engine (the native headless slice)
// supplies its own findINIBlockParse over the blocks it has ported.

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/INI.h"
#include "GameLogic/ScriptEngine.h"

//-------------------------------------------------------------------------------------------------
/** This is the table of data types we can have in INI files.  To add a new data type
	* block make a new entry in this table and add an appropriate parsing function */
//-------------------------------------------------------------------------------------------------
extern void parseReallyLowMHz( INI* ini);		// yeah, so sue me (srj)
struct BlockParse
{
	const char *token;
	INIBlockParse parse;
};
static const BlockParse theTypeTable[] =
{
	{ "AIData",                         INI::parseAIDataDefinition },
	{ "Animation",                      INI::parseAnim2DDefinition },
	{ "Armor",                          INI::parseArmorDefinition },
	{ "AudioEvent",                     INI::parseAudioEventDefinition },
	{ "AudioSettings",                  INI::parseAudioSettingsDefinition },
	{ "BenchProfile",                   INI::parseBenchProfile },
	{ "Bridge",                         INI::parseTerrainBridgeDefinition },
	{ "Campaign",                       INI::parseCampaignDefinition },
	{ "ChallengeGenerals",              INI::parseChallengeModeDefinition },
	{ "CommandButton",                  INI::parseCommandButtonDefinition },
	{ "CommandMap",                     INI::parseMetaMapDefinition },
	{ "CommandSet",                     INI::parseCommandSetDefinition },
	{ "ControlBarResizer",              INI::parseControlBarResizerDefinition },
	{ "ControlBarScheme",               INI::parseControlBarSchemeDefinition },
	{ "CrateData",                      INI::parseCrateTemplateDefinition },
	{ "Credits",                        INI::parseCredits },
	{ "DamageFX",                       INI::parseDamageFXDefinition },
	{ "DialogEvent",                    INI::parseDialogDefinition },
	{ "DrawGroupInfo",                  INI::parseDrawGroupNumberDefinition },
	{ "DynamicGameLOD",                 INI::parseDynamicGameLODDefinition },
	{ "EvaEvent",                       INI::parseEvaEvent },
	{ "FXList",                         INI::parseFXListDefinition },
	{ "GameData",                       INI::parseGameDataDefinition },
	{ "HeaderTemplate",                 INI::parseHeaderTemplateDefinition },
	{ "InGameUI",                       INI::parseInGameUIDefinition },
	{ "LODPreset",                      INI::parseLODPreset },
	{ "Language",                       INI::parseLanguageDefinition },
	{ "Locomotor",                      INI::parseLocomotorTemplateDefinition },
	{ "MapCache",                       INI::parseMapCacheDefinition },
	{ "MapData",                        INI::parseMapDataDefinition },
	{ "MappedImage",                    INI::parseMappedImageDefinition },
	{ "MiscAudio",                      INI::parseMiscAudio },
	{ "Mouse",                          INI::parseMouseDefinition },
	{ "MouseCursor",                    INI::parseMouseCursorDefinition },
	{ "MultiplayerColor",               INI::parseMultiplayerColorDefinition },
	{ "MultiplayerSettings",            INI::parseMultiplayerSettingsDefinition },
	{ "MultiplayerStartingMoneyChoice", INI::parseMultiplayerStartingMoneyChoiceDefinition },
	{ "MusicTrack",                     INI::parseMusicTrackDefinition },
	{ "Object",                         INI::parseObjectDefinition },
	{ "ObjectCreationList",             INI::parseObjectCreationListDefinition },
	{ "ObjectReskin",                   INI::parseObjectReskinDefinition },
	{ "OnlineChatColors",               INI::parseOnlineChatColorDefinition },
	{ "ParticleSystem",                 INI::parseParticleSystemDefinition },
	{ "PlayerTemplate",                 INI::parsePlayerTemplateDefinition },
	{ "Rank",                           INI::parseRankDefinition },
	{ "ReallyLowMHz",                   parseReallyLowMHz },
	{ "Road",                           INI::parseTerrainRoadDefinition },
	{ "Science",                        INI::parseScienceDefinition },
	{ "ScriptAction",                   ScriptEngine::parseScriptAction },
	{ "ScriptCondition",                ScriptEngine::parseScriptCondition },
	{ "ShellMenuScheme",                INI::parseShellMenuSchemeDefinition },
	{ "SpecialPower",                   INI::parseSpecialPowerDefinition },
	{ "StaticGameLOD",                  INI::parseStaticGameLODDefinition },
	{ "Terrain",                        INI::parseTerrainDefinition },
	{ "Upgrade",                        INI::parseUpgradeDefinition },
	{ "Video",                          INI::parseVideoDefinition },
	{ "WaterSet",                       INI::parseWaterSettingDefinition },
	{ "WaterTransparency",              INI::parseWaterTransparencyDefinition },
	{ "Weapon",                         INI::parseWeaponTemplateDefinition },
	{ "Weather",                        INI::parseWeatherDefinition },
	{ "WebpageURL",                     INI::parseWebpageURLDefinition },
	{ "WindowTransition",               INI::parseWindowTransitions },
};

//-------------------------------------------------------------------------------------------------
INIBlockParse findINIBlockParse(const char* token)
{
	for (size_t i = 0; i < ARRAY_SIZE(theTypeTable); ++i)
	{
		if (strcmp(theTypeTable[i].token, token) == 0)
		{
			return theTypeTable[i].parse;
		}
	}

	return nullptr;
}
