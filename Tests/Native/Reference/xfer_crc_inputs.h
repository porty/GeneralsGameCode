// Synthetic inputs for the INI/XferCRC reference: compiled into the Windows
// reference capture (original EA code, i686 MinGW, C++98) and into the native
// tests that run the production code over the same data. No retail assets.
#ifndef RTS_XFER_CRC_INPUTS_H
#define RTS_XFER_CRC_INPUTS_H

namespace xfer_crc_inputs {

// native_headless_main --selftest: Data\INI\Default\GameData.ini (in INIZH.big),
// then the loose Data\INI\GameData.ini override, in GameEngine::init order.
static const char kDefaultGameData[] =
	"; synthetic default game data\r\n"
	"GameData\r\n"
	"  Gravity = -1.0\r\n"
	"  MaxCameraHeight = 310.0\r\n"
	"  UseFPSLimit = Yes\r\n"
	"  FramesPerSecondLimit = 30\r\n"
	"End\r\n";
static const char kGameDataOverride[] =
	"GameData\r\n"
	"  MaxCameraHeight = 400.0\r\n"
	"End\r\n";

// The rest of the CRC'd startup INI in GameEngine::init order: water, weather
// (one Weather and one WaterTransparency block in all: a second one throws) and
// the science store, whose display names translate through the CSF string table.
static const char kDefaultWater[] =
	"WaterSet Morning\r\n"
	"  SkyTexture = TSMorningSky.tga\r\n"
	"  WaterRepeatCount = 4\r\n"
	"  UScrollPerMS = 0.0005\r\n"
	"End\r\n"
	"WaterTransparency\r\n"
	"  TransparentWaterDepth = 3.5\r\n"
	"  StandingWaterColor = R:10 G:20 B:30\r\n"
	"End\r\n";
static const char kWater[] =
	"WaterSet Night\r\n"
	"  DiffuseColor = R:1 G:2 B:3 A:4\r\n"
	"End\r\n";
static const char kDefaultWeather[] = "; the Weather block is in Weather.ini\r\n";
static const char kWeather[] =
	"Weather\r\n"
	"  SnowEnabled = Yes\r\n"
	"  SnowBoxDimensions = 200.0\r\n"
	"End\r\n";
static const char kDefaultScience[] =
	"Science SCIENCE_NativeTest\r\n"
	"  SciencePurchasePointCost = 1\r\n"
	"  IsGrantable = Yes\r\n"
	"  DisplayName = SCIENCE:NativeTest\r\n"
	"End\r\n";
static const char kScience[] =
	"Science SCIENCE_NativeFollowUp\r\n"
	"  PrerequisiteSciences = SCIENCE_NativeTest\r\n"
	"  SciencePurchasePointCost = 2\r\n"
	"End\r\n";

// The multiplayer settings, terrain types and roads, CRC'd after the science store
// (GameEngine::init): Default\ then the plain file for each.
static const char kDefaultMultiplayer[] =
	"MultiplayerSettings\r\n"
	"  StartCountdownTimer = 5\r\n"
	"  MaxBeaconsPerPlayer = 4\r\n"
	"  UseShroud = Yes\r\n"
	"  ShowRandomColor = No\r\n"
	"End\r\n"
	"MultiplayerColor ColorGold\r\n"
	"  RGBColor = R:255 G:200 B:0\r\n"
	"  RGBNightColor = R:128 G:100 B:0\r\n"
	"  TooltipName = Color:Gold\r\n"
	"End\r\n"
	"MultiplayerStartingMoneyChoice\r\n"
	"  Value = 5000\r\n"
	"End\r\n";
static const char kMultiplayer[] =
	"MultiplayerColor ColorBlue\r\n"
	"  RGBColor = R:0 G:0 B:255\r\n"
	"  RGBNightColor = R:0 G:0 B:128\r\n"
	"  TooltipName = Color:Blue\r\n"
	"End\r\n"
	"MultiplayerStartingMoneyChoice\r\n"
	"  Value = 10000\r\n"
	"  Default = Yes\r\n"
	"End\r\n";
static const char kDefaultTerrain[] =
	"Terrain NativeGrass\r\n"
	"  Texture = TNGrass.tga\r\n"
	"  Class = GRASS\r\n"
	"  BlendEdges = No\r\n"
	"End\r\n";
static const char kTerrain[] =
	"Terrain NativeCliff\r\n"
	"  Texture = TNCliff.tga\r\n"
	"  Class = CLIFF\r\n"
	"  RestrictConstruction = Yes\r\n"
	"End\r\n";
static const char kDefaultRoads[] =
	"Road NativeRoad\r\n"
	"  Texture = TRNative.tga\r\n"
	"  RoadWidth = 35.0\r\n"
	"  RoadWidthInTexture = 0.8\r\n"
	"End\r\n";
static const char kRoads[] =
	"Bridge NativeBridge\r\n"
	"  BridgeScale = 1.5\r\n"
	"  RadarColor = R:10 G:20 B:30\r\n"
	"  BridgeModelName = NBridge\r\n"
	"  Texture = NBridge.tga\r\n"
	"  NumFXPerType = 2\r\n"
	"  TowerObjectNameFromLeft = NativeTower\r\n"
	"  TransitionToOCL = Transition:Damage ToState:DAMAGED EffectNum:1 OCL:OCL_NativeDebris\r\n"
	"End\r\n";

// The template stores GameEngine::init CRCs after the audio: Rank (no default
// file), PlayerTemplate, then (after the stores the headless slice does not
// load) Upgrade. Display names translate through the CSF string table.
static const char kRank[] =
	"Rank 1\r\n"
	"  RankName = GUI:NativeHello\r\n"
	"  SkillPointsNeeded = 0\r\n"
	"  SciencePurchasePointsGranted = 1\r\n"
	"End\r\n"
	"Rank 2\r\n"
	"  SkillPointsNeeded = 200\r\n"
	"  SciencesGranted = SCIENCE_NativeTest\r\n"
	"  SciencePurchasePointsGranted = 2\r\n"
	"End\r\n";
static const char kDefaultPlayerTemplate[] =
	"PlayerTemplate FactionNative\r\n"
	"  Side = Native\r\n"
	"  BaseSide = Native\r\n"
	"  PlayableSide = Yes\r\n"
	"  StartMoney = 10000\r\n"
	"  PreferredColor = R:0 G:0 B:255\r\n"
	"  IntrinsicSciences = SCIENCE_NativeTest\r\n"
	"  ProductionCostChange = NativeTank 50%\r\n"
	"  ProductionVeterancyLevel = NativeTank VETERAN\r\n"
	"End\r\n";
static const char kPlayerTemplate[] =
	"PlayerTemplate FactionObserver\r\n"
	"  Side = Observer\r\n"
	"  IsObserver = Yes\r\n"
	"End\r\n"
	"PlayerTemplate FactionNative\r\n"
	"  StartingBuilding = NativeCommandCenter\r\n"
	"End\r\n";
static const char kDefaultUpgrade[] =
	"Upgrade DefaultUpgrade\r\n"
	"  BuildTime = 10.0\r\n"
	"End\r\n";
static const char kUpgrade[] =
	"Upgrade Upgrade_NativeArmor\r\n"
	"  DisplayName = UPGRADE:NativeArmor\r\n"
	"  Type = PLAYER\r\n"
	"  BuildCost = 800\r\n"
	"  ResearchSound = NativeClick\r\n"
	"  AcademyClassify = ACT_UPGRADE_RADAR\r\n"
	"End\r\n"
	"Upgrade Upgrade_NativeObject\r\n"
	"  Type = OBJECT\r\n"
	"  BuildTime = 5.0\r\n"
	"End\r\n";

// Line handling that reaches the CRC: comments (whole line and trailing, with
// text after the ';'), blank lines, CR/LF and LF endings, control characters
// turned into spaces, lengths of every residue mod 4, no trailing newline.
static const char kLines[] =
	"; leading comment line\r\n"
	"\r\n"
	"Test First ; trailing comment\r\n"
	"  Value = 1\r\n"
	"  Value = 22\n"
	"  Value = 333\x0b\r\n"
	"  Text = abc\r\n"
	"  Text = a;b\r\n"
	"End\r\n"
	"\n"
	"Test Second\n"
	"  Value=-7\n"
	"End"; // no trailing newline

struct IniFile { const char *name; const char *data; unsigned size; };
// sizeof - 1: the INI file contents without the literal's terminator.
static const IniFile kIniFiles[] =
{
	{ "Default/GameData.ini", kDefaultGameData, sizeof(kDefaultGameData) - 1 },
	{ "GameData.ini", kGameDataOverride, sizeof(kGameDataOverride) - 1 },
	{ "Lines.ini", kLines, sizeof(kLines) - 1 },
	{ "Default/Water.ini", kDefaultWater, sizeof(kDefaultWater) - 1 },
	{ "Water.ini", kWater, sizeof(kWater) - 1 },
	{ "Default/Weather.ini", kDefaultWeather, sizeof(kDefaultWeather) - 1 },
	{ "Weather.ini", kWeather, sizeof(kWeather) - 1 },
	{ "Default/Science.ini", kDefaultScience, sizeof(kDefaultScience) - 1 },
	{ "Science.ini", kScience, sizeof(kScience) - 1 },
	{ "Default/Multiplayer.ini", kDefaultMultiplayer, sizeof(kDefaultMultiplayer) - 1 },
	{ "Multiplayer.ini", kMultiplayer, sizeof(kMultiplayer) - 1 },
	{ "Default/Terrain.ini", kDefaultTerrain, sizeof(kDefaultTerrain) - 1 },
	{ "Terrain.ini", kTerrain, sizeof(kTerrain) - 1 },
	{ "Default/Roads.ini", kDefaultRoads, sizeof(kDefaultRoads) - 1 },
	{ "Roads.ini", kRoads, sizeof(kRoads) - 1 },
	{ "Rank.ini", kRank, sizeof(kRank) - 1 },
	{ "Default/PlayerTemplate.ini", kDefaultPlayerTemplate, sizeof(kDefaultPlayerTemplate) - 1 },
	{ "PlayerTemplate.ini", kPlayerTemplate, sizeof(kPlayerTemplate) - 1 },
	{ "Default/Upgrade.ini", kDefaultUpgrade, sizeof(kDefaultUpgrade) - 1 },
	{ "Upgrade.ini", kUpgrade, sizeof(kUpgrade) - 1 },
};
// native_headless_main --selftest's INI CRC: kIniFiles in this order (GlobalData,
// water, weather, science, multiplayer, terrain, roads, rank, player templates,
// upgrades; GameLOD, the language and the audio are not CRC'd).
static const unsigned kStartupSequence[] = { 0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19 };

// Raw xferUser buffers: bytes 0x01.. of every length 0..9 (all tails mod 4).
static const unsigned kRawMaxLength = 9;

// Typed values hashed by Xfer's typed members.
static const int kInts[] = { 0, 1, -1, 0x12345678, (int)0x80000000 };
static const unsigned kUnsignedInts[] = { 0u, 0xFFFFFFFFu, 0xDEADBEEFu };
static const float kReals[] = { 0.0f, 1.5f, -0.1f, 30.0f };
static const unsigned short kUnsignedShorts[] = { 0, 1, 0xFFFF };
// Bits set in a Zero Hour upgrade mask (128 bits originally, 16 bytes CRC'd).
static const int kUpgradeBits[] = { 0, 5, 31, 32, 63, 64, 100, 127 };

} // namespace xfer_crc_inputs

#endif
