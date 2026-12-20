// Native headless Zero Hour entry point (milestone driver, not a playable game).
//
// Runs WinMain's startup and GameEngine::init in production order for the
// subsystems the native closure supports, then tears down in ~GameEngine and
// WinMain order. Steps this driver does not run (native_headless_engine runs the
// whole GameEngine::init) are reported, not faked.
//
//   native_headless_main [--root DIR] [game options]
//       start in DIR (the production -setCwd DIR; default: the executable's
//       directory, as on Windows) and load GlobalData from its Zero Hour INI data
//   native_headless_main --selftest [game options]
//       the same over a synthetic BIG/loose fixture, checking the loaded values
//   --hold-instance (with either form)
//       the launcher holds the client instance (the instance lock) while the
//       game runs, so the game is a second concurrent client: it bails out, or,
//       as a multi-instance client (-replay), runs as instance 2
//   --pool-report FILE (with either form)
//       before shutdown, write the production memory pool usage report
//       (FILE.csv: per pool peak and unused initial KB at this build's object
//       sizes). Needs the game memory allocator with MEMORYPOOL_DEBUG, so not
//       RTS_BUILD_OPTION_ASAN builds, which use the null allocator.
//
// Game options are the production command line (-win, -noaudio, -xres 800,
// -setCwd DIR, -useCwd, ...), parsed by CommandLine.cpp in its two production
// phases. The engine reads the command line (and the environment, for the user
// data folder) when the process starts: GameDebugInit parses it from the first
// allocation, which can precede main. So this entry is a launcher: it prepares
// the game command line (always -headless, as a headless process has no window;
// -setCwd for --root and the self-test fixture; the fixture's environment) and
// runs itself with it, adding --run, which unknown-option parsing ignores:
//   native_headless_main --run [--selftest] [--pool-report FILE] [game options]
//       the prepared process: the command line is used as given.
#include "Headless/headless_startup.h"
#include "Reference/xfer_crc_inputs.h"

#include "Common/AcademyStats.h"
#include "Common/AudioEventInfo.h"
#include "Common/AudioEventRTS.h"
#include "Common/AudioManagerDummy.h"
#include "Common/AudioSettings.h"
#include "Common/CommandLine.h"
#include "Common/MiscAudio.h"
#include "Common/FramePacer.h"
#include "Common/GameMemory.h"
#include "Common/FileSystem.h"
#include "Common/FunctionLexicon.h"
#include "Common/GameLOD.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/ModuleFactory.h"
#include "Common/MultiplayerSettings.h"
#include "Common/INIException.h"
#include "Common/RandomValue.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Team.h"
#include "Common/Science.h"
#include "Common/TerrainTypes.h"
#include "Common/Upgrade.h"
#include "GameClient/ClientInstance.h"
#include "GameClient/GameText.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/Snow.h"
#include "GameClient/TerrainRoads.h"
#include "GameLogic/RankInfo.h"
#include "GameLogic/SidesList.h"
#include "GameClient/Water.h"
#include "Common/version.h"
#include "Common/file.h"
#include "rtsdebug/debug.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

namespace {

const char kGameDataPath[] = "Data\\INI\\Default\\GameData.ini";
// Synthetic data (shared with the Windows INI CRC reference): defaults in
// Default\GameData.ini, then an override of one value in GameData.ini, as the
// retail data is split.
using xfer_crc_inputs::kDefaultGameData;
using xfer_crc_inputs::kGameDataOverride;
// Tests/Native/Reference/xfer_crc_windows.txt, "startup": the INI CRC the
// original code computes over GameData, Water, Weather, Science, Multiplayer,
// Terrain, Roads, Rank, PlayerTemplate and Upgrade
// (xfer_crc_inputs::kStartupSequence).
const UnsignedInt kSelfTestINICRC = 0x1D59F5DF;
// GameLOD.ini is required (and not in the INI CRC); its Low level is selected by
// the user's Options.ini. ReallyLowMHz and DynamicGameLOD come from the same file.
const char kGameLOD[] =
	"StaticGameLOD Low\r\n"
	"  MaxParticleCount = 1234\r\n"
	"  UseShadowVolumes = No\r\n"
	"  TextureReductionFactor = 2\r\n"
	"End\r\n"
	"StaticGameLOD High\r\n"
	"  MaxParticleCount = 5000\r\n"
	"End\r\n"
	"DynamicGameLOD Low\r\n"
	"  MinimumFPS = 10\r\n"
	"  SlowDeathScale = 0.5\r\n"
	"End\r\n"
	"ReallyLowMHz = 300\r\n";
const char kGameLODPresets[] =
	"LODPreset Low P3 800 TNT2 128\r\n"
	"BenchProfile P4 2200 1.0 1.0 1.0\r\n";
const char kOptions[] = "StaticGameLOD = Low\n";
// Data\<language>\Language.ini (GetRegistryLanguage: "english" without a registry).
const char kLanguage[] =
	"Language\r\n"
	"  UnicodeFontName = \"Arial Unicode MS\"\r\n"
	"  LocalFontFile = NativeTest.ttf\r\n"
	"  MilitaryCaptionSpeed = 2\r\n"
	"  DefaultWindowFont = \"Times New Roman\" 12 Yes\r\n"
	"End\r\n";

// The audio INI AudioManager::init loads (not CRC'd). Each path must resolve.
const char kAudioSettings[] =
	"AudioSettings\r\n"
	"  AudioRoot = Data\\Audio\r\n"
	"  SoundsFolder = Sounds\r\n"
	"  SoundsExtension = wav\r\n"
	"  SampleCount2D = 6\r\n"
	"  SampleCount3D = 24\r\n"
	"  MinSampleVolume = 5%\r\n"
	"  Default3DSpeakerType = \"2 Speakers\"\r\n"
	"End\r\n";
const char kDefaultMusic[] =
	"MusicTrack DefaultMusicTrack\r\n"
	"  Volume = 80%\r\n"
	"End\r\n";
const char kMusic[] =
	"MusicTrack NativeTrack\r\n"
	"  Filename = NativeTrack.mp3\r\n"
	"End\r\n";
const char kDefaultSoundEffects[] =
	"AudioEvent DefaultSoundEffect\r\n"
	"  Priority = NORMAL\r\n"
	"  Volume = 100%\r\n"
	"  Type = WORLD EVERYONE\r\n"
	"End\r\n";
const char kSoundEffects[] =
	"AudioEvent NativeClick\r\n"
	"  Sounds = click1 click2\r\n"
	"  Control = RANDOM\r\n"
	"  Type = UI EVERYONE\r\n"
	"  Priority = HIGH\r\n"
	"  Volume = 70%\r\n"
	"  Limit = 2\r\n"
	"End\r\n"
	"AudioEvent NativePlayerOnly\r\n"
	"  Sounds = mine\r\n"
	"  Type = WORLD PLAYER\r\n"
	"End\r\n";
const char kDefaultSpeech[] = "; no default dialog\r\n";
const char kSpeech[] =
	"DialogEvent NativeSpeech\r\n"
	"  Filename = NativeSpeech.wav\r\n"
	"  Type = UI EVERYONE\r\n"
	"End\r\n";
const char kDefaultVoice[] = "; no default voice\r\n";
const char kVoice[] =
	"AudioEvent NativeVoice\r\n"
	"  Sounds = voice1\r\n"
	"  Type = UI VOICE EVERYONE\r\n"
	"  Delay = 10 20\r\n"
	"  PitchShift = -10 10\r\n"
	"End\r\n";
const char kMiscAudio[] =
	"MiscAudio\r\n"
	"  GUIClickSound = NativeClick\r\n"
	"End\r\n";

// A compiled string table (data\<language>\Generals.csf): little-endian Int
// fields and UTF-16LE strings with every unit bitwise inverted.
struct CsfEntry
{
	const char *label;
	std::u16string text;
	const char *wave; // nullptr: a plain string
};

void appendInt(std::string &out, Int value)
{
	for (int shift = 0; shift < 32; shift += 8)
		out.push_back(char(UnsignedInt(value) >> shift));
}

Int fourCC(const char (&id)[5])
{
	return Int((UnsignedInt(UnsignedByte(id[0])) << 24) | (UnsignedInt(UnsignedByte(id[1])) << 16)
		| (UnsignedInt(UnsignedByte(id[2])) << 8) | UnsignedByte(id[3]));
}

std::string makeCsf(const std::vector<CsfEntry> &entries)
{
	std::string out;
	appendInt(out, fourCC("CSF "));
	appendInt(out, 3); // version
	appendInt(out, Int(entries.size())); // labels
	appendInt(out, Int(entries.size())); // strings
	appendInt(out, 0); // skip
	appendInt(out, 0); // language: US
	for (const CsfEntry &entry : entries)
	{
		appendInt(out, fourCC("LBL "));
		appendInt(out, 1);
		appendInt(out, Int(std::strlen(entry.label)));
		out += entry.label;
		appendInt(out, fourCC(entry.wave ? "STRW" : "STR "));
		appendInt(out, Int(entry.text.size()));
		for (char16_t unit : entry.text)
		{
			out.push_back(char(~unit & 0xFF));
			out.push_back(char((~unit >> 8) & 0xFF));
		}
		if (entry.wave)
		{
			appendInt(out, Int(std::strlen(entry.wave)));
			out += entry.wave;
		}
	}
	return out;
}

// U+1F600 is a surrogate pair in the file; a stored 0 unit ends a string.
const std::vector<CsfEntry> kStrings =
{
	{ "GUI:NativeHello", u"H\u00e9llo \U0001F600", nullptr },
	{ "GUI:NativeTruncated", std::u16string(u"Ab") + char16_t(0) + u"c", nullptr },
	{ "SCIENCE:NativeTest", u"Native Science", "native.wav" },
	{ "UPGRADE:NativeArmor", u"Native Armor", nullptr },
	// Longer than MAX_UITEXT_LENGTH units, within the text buffer (twice that).
	{ "GUI:NativeLong", std::u16string(15000, u'x') + u"!", nullptr },
};

int s_step = 0;

// Assertions after the startup parse: every DEBUG_CRASH reaches this handler
// (natively a headless process otherwise auto-ignores them), and the run fails
// if any was not expected. A check that exercises an assertion on purpose runs
// inside expectAssert, which requires exactly that assertion in DEBUG_CRASHING
// builds (none in builds without assertions).
std::vector<std::string> s_unexpectedAsserts;
const char *s_expectedAssert = nullptr;
int s_expectedAssertHits = 0;

void recordAssert(const char *message)
{
	if (s_expectedAssert != nullptr && std::strstr(message, s_expectedAssert) != nullptr)
	{
		++s_expectedAssertHits;
		return;
	}
	s_unexpectedAsserts.push_back(message);
	std::fprintf(stderr, "unexpected assertion: %s\n", message);
}

template <typename Check>
bool expectAssert(const char *text, Check check)
{
	s_expectedAssert = text;
	s_expectedAssertHits = 0;
	const bool result = check();
	s_expectedAssert = nullptr;
#ifdef DEBUG_CRASHING
	const int expectedHits = 1;
#else
	const int expectedHits = 0;
#endif
	if (s_expectedAssertHits != expectedHits)
	{
		std::fprintf(stderr, "expected assertion '%s' fired %d time(s), not %d\n", text, s_expectedAssertHits, expectedHits);
		return false;
	}
	return result;
}

void step(const char *what, const char *status)
{
	std::printf("[%2d] %-58s %s\n", ++s_step, what, status);
}

// Counts the INI files the merged (loose + archive) file system lists under Data\INI.
Int countIniFiles()
{
	FilenameList files;
	TheFileSystem->getFileListInDirectory("Data\\INI\\", "*.ini", files, TRUE);
	return Int(files.size());
}

bool near(Real a, Real b) { return std::fabs(a - b) < 1e-4f; }

// The fixture's values reached TheGlobalData through INI.cpp and GlobalData.cpp,
// and the command line was applied in both phases.
bool selfTestChecks(UnsignedInt startSeconds, UnsignedInt endSeconds)
{
	bool ok = true;
	auto expect = [&ok](bool condition, const char *what)
	{
		if (!condition)
		{
			std::fprintf(stderr, "selftest: %s\n", what);
			ok = false;
		}
	};
	expect(TheGlobalData != nullptr, "TheGlobalData exists");
	if (TheGlobalData == nullptr)
		return false;
	expect(near(TheGlobalData->m_gravity, -1.0f / 900.0f), "Gravity from Default\\GameData.ini (per frame^2)");
	expect(near(TheGlobalData->m_maxCameraHeight, 400.0f), "MaxCameraHeight overridden by GameData.ini");
	expect(TheGlobalData->m_useFpsLimit == TRUE, "UseFPSLimit");
	expect(TheGlobalData->m_framesPerSecondLimit == 30, "FramesPerSecondLimit");
	expect(TheGlobalData->m_headless == TRUE, "-headless (startup phase)");
	expect(TheGlobalData->m_windowed == TRUE, "-win (startup phase)");
	expect(TheGlobalData->m_xResolution == 1024, "-xres 1024 (engine-init phase, after INI)");
	expect(CommandLine::wasCommandLineArgumentParsed(0), "first argument consumed");
	expect(countIniFiles() == 32, "32 INI files in the merged file system");
	expect(TheGlobalData->m_iniCRC == kSelfTestINICRC, "INI CRC equals the Windows reference");
	// InitRandom() seeds from the low 32 bits of the time (as with a 32-bit time_t).
	expect(GetGameLogicRandomSeed() - startSeconds <= endSeconds - startSeconds, "InitRandom seeded from the time");
	expect(TheCommandList != nullptr && TheCommandList->getFirstMessage() == nullptr, "TheCommandList, empty");
	// A message for the local player passes the (translator-free) stream to the command list.
	expect(TheMessageStream != nullptr && TheMessageStream->isReadyForMessages(), "TheMessageStream, ready");
	if (TheMessageStream != nullptr && ThePlayerList != nullptr)
	{
		GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_CLEAR_GAME_DATA);
		msg->appendWideCharArgument(L'\u00e9');
		TheMessageStream->propagateMessages();
		const GameMessage *received = TheCommandList->getFirstMessage();
		expect(received == msg && received->getPlayerIndex() == 0 && received->getArgument(0)->wChar == L'\u00e9',
			"a message reaches TheCommandList");
		TheCommandList->reset();
	}
	expect(TheGameLODManager != nullptr, "TheGameLODManager");
	if (TheGameLODManager != nullptr)
	{
		expect(TheGameLODManager->getStaticLODLevel() == STATIC_GAME_LOD_LOW, "static LOD Low from Options.ini");
		expect(TheGameLODManager->getLevelTextureReduction(STATIC_GAME_LOD_LOW) == 2, "GameLOD.ini TextureReductionFactor");
	}
	expect(TheGlobalData->m_maxParticleCount == 1234, "GameLOD.ini Low MaxParticleCount applied to GlobalData");
	expect(TheGlobalData->m_useShadowVolumes == FALSE, "GameLOD.ini Low UseShadowVolumes applied to GlobalData");

	// Water and weather INI (the morning set from Default\Water, the night one from Water).
	expect(WaterSettings[TIME_OF_DAY_MORNING].m_skyTextureFile == "TSMorningSky.tga"
		&& WaterSettings[TIME_OF_DAY_MORNING].m_waterRepeatCount == 4, "WaterSet Morning");
	expect(WaterSettings[TIME_OF_DAY_NIGHT].m_waterDiffuseColor.alpha == 4, "WaterSet Night");
	expect(TheWaterTransparency != nullptr && near(TheWaterTransparency->m_transparentWaterDepth, 3.5f), "WaterTransparency");
	expect(TheWeatherSetting != nullptr && TheWeatherSetting->m_snowEnabled && near(TheWeatherSetting->m_snowBoxDimensions, 200.0f), "Weather");

	// The CSF string table: UTF-16 decoded to native wide characters.
	expect(TheGameText != nullptr, "TheGameText");
	if (TheGameText != nullptr)
	{
		Bool exists = FALSE;
		expect(TheGameText->fetch("GUI:NativeHello", &exists) == UnicodeString(L"H\u00e9llo \U0001F600") && exists,
			"CSF string with a surrogate pair");
		expect(TheGameText->fetch("GUI:NativeTruncated") == UnicodeString(L"Ab"), "CSF string ends at a stored 0 unit");
		const UnicodeString longText = TheGameText->fetch("GUI:NativeLong");
		expect(longText.getLength() == 15001 && longText.getCharAt(15000) == L'!', "a CSF string of 15001 units loads whole");
		TheGameText->fetch("GUI:NativeMissing", &exists);
		expect(!exists, "missing CSF label");
	}

	// The science store, its display name translated through the CSF table.
	expect(TheScienceStore != nullptr, "TheScienceStore");
	if (TheScienceStore != nullptr)
	{
		const ScienceType test = TheScienceStore->getScienceFromInternalName("SCIENCE_NativeTest");
		const ScienceType followUp = TheScienceStore->getScienceFromInternalName("SCIENCE_NativeFollowUp");
		UnicodeString name, description;
		expect(test != SCIENCE_INVALID && followUp != SCIENCE_INVALID, "sciences from Default\\Science and Science");
		expect(TheScienceStore->getNameAndDescription(test, name, description) && name == UnicodeString(L"Native Science"),
			"science display name from the CSF table");
		expect(TheScienceStore->isScienceGrantable(test) && TheScienceStore->getSciencePurchaseCost(followUp) == 2,
			"science fields");
	}

	// Multiplayer settings, terrain types and roads (Default\ then the plain file).
	expect(TheMultiplayerSettings != nullptr, "TheMultiplayerSettings");
	if (TheMultiplayerSettings != nullptr)
	{
		expect(TheMultiplayerSettings->getStartCountdownTimerSeconds() == 5
			&& TheMultiplayerSettings->getMaxBeaconsPerPlayer() == 4
			&& TheMultiplayerSettings->showRandomColor() == FALSE, "MultiplayerSettings fields");
		expect(TheMultiplayerSettings->getNumColors() == 2, "two MultiplayerColor blocks");
		const MultiplayerColorDefinition *blue = TheMultiplayerSettings->findMultiplayerColorDefinitionByName("Color:Blue");
		expect(blue != nullptr && blue->getColor() == Color(0xFF0000FF) && blue->getNightColor() == Color(0xFF000080),
			"MultiplayerColor colors (opaque ARGB)");
		expect(TheMultiplayerSettings->getStartingMoneyList().size() == 2
			&& TheMultiplayerSettings->getDefaultStartingMoney().countMoney() == 10000, "starting money choices, default");
	}
	expect(TheTerrainTypes != nullptr, "TheTerrainTypes");
	if (TheTerrainTypes != nullptr)
	{
		TerrainType *grass = TheTerrainTypes->findTerrain("NativeGrass");
		TerrainType *cliff = TheTerrainTypes->findTerrain("NativeCliff");
		expect(grass != nullptr && grass->getTexture() == "TNGrass.tga" && grass->getClass() == TERRAIN_GRASS,
			"Terrain from Default\\Terrain");
		expect(cliff != nullptr && cliff->getClass() == TERRAIN_CLIFF && cliff->getRestrictConstruction(),
			"Terrain from Terrain");
	}
	expect(TheTerrainRoads != nullptr, "TheTerrainRoads");
	if (TheTerrainRoads != nullptr)
	{
		TerrainRoadType *road = TheTerrainRoads->findRoad("NativeRoad");
		TerrainRoadType *bridge = TheTerrainRoads->findBridge("NativeBridge");
		expect(road != nullptr && !road->isBridge() && near(road->getRoadWidth(), 35.0f), "Road");
		expect(bridge != nullptr && bridge->isBridge() && near(bridge->getBridgeScale(), 1.5f)
			&& bridge->getNumFXPerType() == 2 && bridge->getTowerObjectName(BRIDGE_TOWER_FROM_LEFT) == "NativeTower"
			&& bridge->getDamageToOCLString(BODY_DAMAGED, 0) == "OCL_NativeDebris", "Bridge with a transition OCL");
	}

	// TheAudio: the audio INI reached the production AudioManager, and the headless
	// manager accepts add/remove requests and discards them on update.
	AudioManagerDummy *audio = dynamic_cast<AudioManagerDummy *>(TheAudio);
	expect(audio != nullptr, "TheAudio is the headless AudioManagerDummy");
	if (audio != nullptr)
	{
		const AudioSettings *settings = audio->getAudioSettings();
		expect(settings->m_sampleCount2D == 6 && settings->m_sampleCount3D == 24 && near(settings->m_minVolume, 0.05f),
			"AudioSettings");
		const AudioEventInfo *click = audio->findAudioEventInfo("NativeClick");
		expect(click != nullptr && click->m_soundType == AT_SoundEffect && click->m_priority == AP_HIGH
			&& click->m_sounds.size() == 2 && click->m_limit == 2 && BitIsSet(click->m_control, AC_RANDOM)
			&& BitIsSet(click->m_type, ST_UI | ST_EVERYONE) && near(click->m_volume, 0.7f), "AudioEvent NativeClick");
		const AudioEventInfo *track = audio->findAudioEventInfo("NativeTrack");
		expect(track != nullptr && track->m_soundType == AT_Music && near(track->m_volume, 0.8f)
			&& track->m_filename == "NativeTrack.mp3", "MusicTrack from the DefaultMusicTrack");
		const AudioEventInfo *speech = audio->findAudioEventInfo("NativeSpeech");
		expect(speech != nullptr && speech->m_soundType == AT_Streaming, "DialogEvent");
		const AudioEventInfo *voice = audio->findAudioEventInfo("NativeVoice");
		expect(voice != nullptr && voice->m_delayMin == 10 && voice->m_delayMax == 20
			&& near(voice->m_pitchShiftMin, 0.9f) && near(voice->m_pitchShiftMax, 1.1f), "Voice AudioEvent delay and pitch");
		expect(audio->getMiscAudio()->m_guiClickSound.getEventName() == "NativeClick", "MiscAudio GUIClickSound");
		AudioEventRTS clickEvent("NativeClick");
		expect(audio->isValidAudioEvent(&clickEvent), "NativeClick is a valid event");

		const UnsignedInt plays = audio->getDiscardedRequestCount(AR_Play);
		const UnsignedInt stops = audio->getDiscardedRequestCount(AR_Stop);
		const AudioHandle clickHandle = audio->addAudioEvent(&clickEvent);
		AudioEventRTS trackEvent("NativeTrack");
		const AudioHandle trackHandle = audio->addAudioEvent(&trackEvent);
		expect(clickHandle >= AHSV_FirstHandle && trackHandle > clickHandle, "sound and music events get handles");
		AudioEventRTS playerEvent("NativePlayerOnly");
		// (ThePlayerList exists: GameEngine::init made it after the audio.)
		// Deliberate: AudioManager::addAudioEvent asserts on a player sound without
		// an owning player, then treats it as not local.
		expect(expectAssert("expects an owning player", [&] { return audio->addAudioEvent(&playerEvent) == AHSV_NotForLocal; }),
			"a player sound without an owning player is not local");
		AudioEventRTS noSound("NoSound");
		expect(audio->addAudioEvent(&noSound) == AHSV_NoSound, "NoSound");
		audio->removeAudioEvent(clickHandle);
		expect(audio->getPendingRequestCount() == 3, "two play requests and one stop request pending");
		audio->update();
		expect(audio->getPendingRequestCount() == 0 && audio->getDiscardedRequestCount(AR_Play) == plays + 2
			&& audio->getDiscardedRequestCount(AR_Stop) == stops + 1, "update discards the requests");
		// Even the local (neutral) player's own sound is not local before a game: the
		// production decision needs the local player's default team.
		playerEvent.setPlayerIndex(ThePlayerList->getLocalPlayer()->getPlayerIndex());
		// Deliberate: Player::getDefaultTeam asserts before a game creates the teams.
		expect(expectAssert("default team is null", [&] { return audio->addAudioEvent(&playerEvent) == AHSV_NotForLocal; }),
			"no local sound without a default team");
		audio->setOn(FALSE, AudioAffect_Sound);
		expect(audio->addAudioEvent(&clickEvent) == AHSV_NoSound && audio->getPendingRequestCount() == 0,
			"sounds switched off");
		audio->setOn(TRUE, AudioAffect_Sound);
	}

	// The rank, player template and upgrade stores.
	expect(TheRankInfoStore != nullptr, "TheRankInfoStore");
	if (TheRankInfoStore != nullptr)
	{
		const RankInfo *rank1 = TheRankInfoStore->getRankInfo(1);
		const RankInfo *rank2 = TheRankInfoStore->getRankInfo(2);
		expect(TheRankInfoStore->getRankLevelCount() == 2 && rank1 != nullptr && rank2 != nullptr, "two ranks");
		if (rank1 != nullptr && rank2 != nullptr)
		{
			expect(rank1->m_rankName == UnicodeString(L"H\u00e9llo \U0001F600") && rank1->m_sciencePurchasePointsGranted == 1,
				"rank 1 name translated through the CSF table");
			expect(rank2->m_skillPointsNeeded == 200 && rank2->m_sciencesGranted.size() == 1
				&& rank2->m_sciencesGranted[0] == TheScienceStore->getScienceFromInternalName("SCIENCE_NativeTest"),
				"rank 2 sciences granted");
		}
	}
	expect(ThePlayerTemplateStore != nullptr, "ThePlayerTemplateStore");
	if (ThePlayerTemplateStore != nullptr)
	{
		const PlayerTemplate *native = ThePlayerTemplateStore->findPlayerTemplate(NAMEKEY("FactionNative"));
		const PlayerTemplate *observer = ThePlayerTemplateStore->findPlayerTemplate(NAMEKEY("FactionObserver"));
		expect(ThePlayerTemplateStore->getPlayerTemplateCount() == 2 && native != nullptr && observer != nullptr,
			"two player templates (FactionNative extended by PlayerTemplate.ini)");
		if (native != nullptr && observer != nullptr)
		{
			expect(native->getSide() == "Native" && native->isPlayableSide() && native->getMoney()->countMoney() == 10000
				&& native->getStartingBuilding() == "NativeCommandCenter" && native->getIntrinsicSciences().size() == 1,
				"FactionNative fields");
			expect(native->getProductionCostChanges().size() == 1 && native->getProductionVeterancyLevels().size() == 1
				&& native->getProductionVeterancyLevels().begin()->second == LEVEL_VETERAN, "FactionNative production changes");
			expect(observer->isObserver() && ThePlayerTemplateStore->getTemplateNumByName("FactionObserver") == 1,
				"FactionObserver");
		}
	}
	expect(TheUpgradeCenter != nullptr, "TheUpgradeCenter");
	if (TheUpgradeCenter != nullptr)
	{
		const UpgradeTemplate *armor = TheUpgradeCenter->findUpgrade("Upgrade_NativeArmor");
		const UpgradeTemplate *object = TheUpgradeCenter->findUpgrade("Upgrade_NativeObject");
		expect(armor != nullptr && object != nullptr, "upgrades from Default\\Upgrade and Upgrade");
		if (armor != nullptr && object != nullptr)
		{
			expect(armor->getUpgradeType() == UPGRADE_TYPE_PLAYER && object->getUpgradeType() == UPGRADE_TYPE_OBJECT
				&& armor->getAcademyClassificationType() == ACT_UPGRADE_RADAR
				&& armor->getResearchCompleteSound()->getEventName() == "NativeClick", "upgrade fields");
			// (Build time and cost are only read per player: calcTimeToBuild/calcCostToBuild.)
			// Each template has its own mask bit (DefaultUpgrade takes the first).
			UpgradeMaskType both = armor->getUpgradeMask();
			both.set(object->getUpgradeMask());
			expect(!armor->getUpgradeMask().testForAny(object->getUpgradeMask()) && both.testForAll(armor->getUpgradeMask()),
				"distinct upgrade mask bits");
			UnicodeString name = TheGameText->fetch(armor->getDisplayNameLabel());
			expect(name == UnicodeString(L"Native Armor"), "upgrade display name label");
		}
	}

	// The function lexicon and module factory with the engine's registries
	// (FunctionLexiconTables.cpp, ModuleFactory::init's module classes).
	expect(TheFunctionLexicon != nullptr && TheFunctionLexicon->validate()
		&& TheFunctionLexicon->gameWinSystemFunc(NAMEKEY("GameWinDefaultSystem")) != nullptr,
		"TheFunctionLexicon, the engine's window callbacks");
	// Deliberate: findModuleInterfaceMask asserts on a module name it does not know.
	expect(TheModuleFactory != nullptr
		&& TheModuleFactory->findModuleInterfaceMask("AutoHealBehavior", MODULETYPE_BEHAVIOR) != 0
		&& expectAssert("Module name 'NoSuchBehavior' not found",
			[] { return TheModuleFactory->findModuleInterfaceMask("NoSuchBehavior", MODULETYPE_BEHAVIOR) == 0; }),
		"TheModuleFactory, the engine's module classes");

	// The sides list (empty: no map is loaded) and the player list, whose
	// constructor made the neutral player local; no team exists before a game.
	expect(TheSidesList != nullptr && TheSidesList->getNumSides() == 0 && TheSidesList->getNumTeams() == 0,
		"TheSidesList, empty");
	expect(TheTeamFactory != nullptr && TheTeamFactory->findTeam("team") == nullptr, "TheTeamFactory, no teams");
	expect(ThePlayerList != nullptr && ThePlayerList->getPlayerCount() == 1
		&& ThePlayerList->getLocalPlayer() == ThePlayerList->getNeutralPlayer()
		&& ThePlayerList->getNeutralPlayer()->getPlayerIndex() == 0, "ThePlayerList: the neutral player is local");

	// GlobalLanguage from Data\English\Language.ini.
	expect(TheGlobalLanguageData != nullptr, "TheGlobalLanguageData");
	if (TheGlobalLanguageData != nullptr)
	{
		expect(TheGlobalLanguageData->m_unicodeFontName == "Arial Unicode MS", "Language UnicodeFontName");
		expect(TheGlobalLanguageData->m_militaryCaptionSpeed == 2, "Language MilitaryCaptionSpeed");
		expect(TheGlobalLanguageData->m_defaultWindowFont.name == "Times New Roman"
			&& TheGlobalLanguageData->m_defaultWindowFont.size == 12 && TheGlobalLanguageData->m_defaultWindowFont.bold,
			"Language DefaultWindowFont");
		expect(TheGlobalLanguageData->m_localFonts.size() == 1, "Language LocalFontFile (listed, not registered natively)");
	}
	return ok;
}

// Runs one GameEngine::init stage; INI errors are reported, not fatal to teardown.
template <typename Stage>
bool runStage(const char *what, Stage stage)
{
	try
	{
		stage();
		step(what, "ok");
		return true;
	}
	catch (INIException &e)
	{
		std::fprintf(stderr, "%s: %s\n", what, e.mFailureMessage ? e.mFailureMessage : "INI error");
	}
	catch (...)
	{
		std::fprintf(stderr, "%s: failed\n", what);
	}
	step(what, "failed");
	return false;
}

int usage(const char *argv0)
{
	std::fprintf(stderr, "usage: %s [--selftest | --root DIR | --run] [--hold-instance] [--pool-report FILE] [game options]\n", argv0);
	return 2;
}

} // namespace

int main(int argc, char **argv)
{
	bool selftest = false;
	const char *root = nullptr;
	const char *poolReport = nullptr;
	bool run = false;
	bool holdInstance = false;
	std::vector<std::string> gameArgs;
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--selftest") == 0)
			selftest = true;
		else if (std::strcmp(argv[i], "--run") == 0)
			run = true;
		else if (std::strcmp(argv[i], "--hold-instance") == 0)
			holdInstance = true;
		else if (std::strcmp(argv[i], "--root") == 0)
		{
			if (i + 1 >= argc)
				return usage(argv[0]);
			root = argv[++i];
		}
		else if (std::strcmp(argv[i], "--pool-report") == 0)
		{
			if (i + 1 >= argc)
				return usage(argv[0]);
			poolReport = argv[++i];
		}
		else if (std::strncmp(argv[i], "--", 2) == 0)
			return usage(argv[0]);
		else
			gameArgs.push_back(argv[i]); // production options, unknown ones ignored as on Windows
	}
	if ((selftest || run) && root != nullptr)
		return usage(argv[0]);
	if (holdInstance && run)
		return usage(argv[0]);

	if (!run)
	{
		// Launcher: prepare the game command line and environment, then run them.
		std::vector<std::string> childArgs(1, "-headless");
		std::vector<std::pair<std::string, std::string> > environment;
		std::unique_ptr<headless::Fixture> fixture;
		if (selftest)
		{
			// The fixture's root is the game directory (-setCwd); production otherwise
			// switches to the executable's directory, and -useCwd would restore the
			// directory the process started in.
			fixture.reset(new headless::Fixture("headless_main"));
			fixture->writeBig("INIZH.big", {
				{ kGameDataPath, kDefaultGameData },
				{ "Data\\INI\\Default\\Water.ini", xfer_crc_inputs::kDefaultWater },
				{ "Data\\INI\\Default\\Weather.ini", xfer_crc_inputs::kDefaultWeather },
				{ "Data\\INI\\Weather.ini", xfer_crc_inputs::kWeather },
				{ "Data\\INI\\Default\\Science.ini", xfer_crc_inputs::kDefaultScience },
				{ "Data\\INI\\GameLOD.ini", kGameLOD },
				{ "Data\\INI\\Default\\Multiplayer.ini", xfer_crc_inputs::kDefaultMultiplayer },
				{ "Data\\INI\\Default\\Terrain.ini", xfer_crc_inputs::kDefaultTerrain },
				{ "Data\\INI\\Default\\Roads.ini", xfer_crc_inputs::kDefaultRoads },
			});
			fixture->writeFile("Data/INI/AudioSettings.ini", kAudioSettings);
			fixture->writeFile("Data/INI/Default/Music.ini", kDefaultMusic);
			fixture->writeFile("Data/INI/Music.ini", kMusic);
			fixture->writeFile("Data/INI/Default/SoundEffects.ini", kDefaultSoundEffects);
			fixture->writeFile("Data/INI/SoundEffects.ini", kSoundEffects);
			fixture->writeFile("Data/INI/Default/Speech.ini", kDefaultSpeech);
			fixture->writeFile("Data/INI/Speech.ini", kSpeech);
			fixture->writeFile("Data/INI/Default/Voice.ini", kDefaultVoice);
			fixture->writeFile("Data/INI/Voice.ini", kVoice);
			fixture->writeFile("Data/INI/MiscAudio.ini", kMiscAudio);
			fixture->writeFile("Data/INI/Rank.ini", xfer_crc_inputs::kRank);
			fixture->writeFile("Data/INI/Default/PlayerTemplate.ini", xfer_crc_inputs::kDefaultPlayerTemplate);
			fixture->writeFile("Data/INI/PlayerTemplate.ini", xfer_crc_inputs::kPlayerTemplate);
			fixture->writeFile("Data/INI/Default/Upgrade.ini", xfer_crc_inputs::kDefaultUpgrade);
			fixture->writeFile("Data/INI/Upgrade.ini", xfer_crc_inputs::kUpgrade);
			fixture->writeFile("Data/INI/Multiplayer.ini", xfer_crc_inputs::kMultiplayer);
			fixture->writeFile("Data/INI/Terrain.ini", xfer_crc_inputs::kTerrain);
			fixture->writeFile("Data/INI/Roads.ini", xfer_crc_inputs::kRoads);
			fixture->writeFile("Data/INI/Water.ini", xfer_crc_inputs::kWater);
			fixture->writeFile("Data/INI/Science.ini", xfer_crc_inputs::kScience);
			fixture->writeFile("Data/English/Language.ini", kLanguage);
			fixture->writeFile("Data/English/Generals.csf", makeCsf(kStrings));
			fixture->writeFile("Data/INI/GameLODPresets.ini", kGameLODPresets);
			// The user's detail choice, in the user data folder GlobalData names.
			fixture->writeFile("Command and Conquer Generals Zero Hour Data/Options.ini", kOptions);
			// A second (multi-instance) client reads its own options file.
			fixture->writeFile("Command and Conquer Generals Zero Hour Data/Options_Instance02.ini", kOptions);
			fixture->writeFile("Data/INI/GameData.ini", kGameDataOverride);
			// RTS_DEBUG builds also load (and require) GameDataDebug, as GameEngine::init does.
			fixture->writeFile("Data/INI/GameDataDebug.ini", "GameData\r\nEnd\r\n");
			// GlobalData creates its user data folder; keep it inside the fixture.
			environment.push_back(std::make_pair(std::string("XDG_DATA_HOME"), fixture->root()));
			environment.push_back(std::make_pair(std::string("HOME"), fixture->root()));
			const char *const options[] = { "-setCwd", fixture->root().c_str(), "-win", "-xres", "1024" };
			childArgs.insert(childArgs.end(), options, options + ARRAY_SIZE(options));
		}
		else if (root != nullptr)
		{
			childArgs.push_back("-setCwd");
			childArgs.push_back(root);
		}
		childArgs.insert(childArgs.end(), gameArgs.begin(), gameArgs.end());
		childArgs.push_back("--run");
		if (selftest)
			childArgs.push_back("--selftest");
		if (poolReport != nullptr)
		{
			childArgs.push_back("--pool-report");
			childArgs.push_back(poolReport);
		}
		if (holdInstance && !rts::ClientInstance::initialize())
		{
			std::fprintf(stderr, "%s: --hold-instance: the client instance is already held\n", argv[0]);
			return 1;
		}
		// With the game allocator and DEBUG_LOGGING, GameDebugInit took the
		// instance before main (the allocator initializes from the first static
		// allocation); the launcher passes it on to the prepared process.
		if (!holdInstance)
			rts::ClientInstance::release();
		const int status = headless::runSelf(childArgs, environment);
		if (status < 0)
			std::fprintf(stderr, "%s: cannot run the prepared process\n", argv[0]);
		return status < 0 ? 1 : status;
	}

	// WinMain
	Debug::Initialize();
	step("WinMain: Debug::Initialize", "ok");

	const UnsignedInt startSeconds = static_cast<UnsignedInt>(time(nullptr));
	headless::Startup startup;
	startup.initMemory();
	step("WinMain: critical sections, initMemoryManager", "ok");
	// The process's own command line: the one GameDebugInit may already have parsed.
	startup.parseCommandLineForStartup(argc, argv);
	step("WinMain: CommandLine::parseCommandLineForStartup", "ok");
	DebugSetCrashHandler(recordAssert);
	step("WinMain: window, minidump", "skipped (headless)");
	// Set up version info: the values GeneralsMD/Code/Main/CMakeLists.txt writes to
	// BuildVersion.h and GeneratedVersion.h for WinMain.
	TheVersion = NEW Version;
	TheVersion->setVersion(1, 4, 601, 0, AsciiString(""), AsciiString(""),
		AsciiString(__TIME__), AsciiString(__DATE__));
	step("WinMain: TheVersion", "ok");
	// WinMain's instance mutex (natively a per-user lock file): a second
	// single-instance client bails out. Multi-instance clients (the
	// RTS_DEBUG_MULTI_INSTANCE build, or -replay, which also skips the primary
	// instance) take the next free instance. DEBUG_LOGGING builds may already
	// have initialized it from GameDebugInit; this call then returns its result.
	if (!rts::ClientInstance::initialize())
	{
		step("WinMain: client instance", "failed: another instance is running");
		std::fprintf(stderr, "Generals is already running...Bail!\n");
		delete TheVersion;
		TheVersion = nullptr;
		// (WinMain then shuts the memory manager down; GlobalData, made by the
		// command line parse, goes first here so no string outlives the allocator.)
		startup.shutdownFileSystems();
		startup.shutdownMemory();
		return 3;
	}
	step("WinMain: client instance", "ok");
	std::printf("     instance %u%s\n", unsigned(rts::ClientInstance::getInstanceId()),
		rts::ClientInstance::isMultiInstance() ? " (multi-instance)" : "");

	// GameMain
	TheFramePacer = new FramePacer();
	TheFramePacer->enableFramesPerSecondLimit(TRUE);
	step("GameMain: TheFramePacer (TheNetwork stays null)", "ok");

	int exitCode = 1;
	{
		// GameMain -> GameEngine::init
		startup.initFileSystems();
		step("GameEngine::init: TheSubsystemList, TheFileSystem", "ok");
		step("GameEngine::init: InitRandom", "ok");
		step("GameEngine::init: TheNameKeyGenerator", "ok");
		step("GameEngine::init: TheCommandList", "ok");
		step("GameEngine::init: XferCRC (INI CRC)", "ok");
		step("GameEngine::init: TheLocalFileSystem (StdLocalFileSystem)", "ok");
		step("GameEngine::init: TheArchiveFileSystem (BIGFileSystem)", "ok");

		const bool haveGameData = TheFileSystem->doesFileExist(kGameDataPath);
		std::printf("     %d INI file(s) under Data\\INI, %s %s\n", int(countIniFiles()),
			kGameDataPath, haveGameData ? "found" : "missing");

		bool loaded = runStage("GameEngine::init: GlobalData INI, command line, loadMods",
			[&startup] { startup.initGlobalData(); });
		if (loaded)
		{
			std::printf("     user data: '%s'\n", TheGlobalData->getPath_UserData().str());
			loaded = runStage("GameEngine::init: TheGameLODManager", [&startup] { startup.initGameLOD(); });
		}
		if (loaded)
			loaded = runStage("GameEngine::init: Water/Weather INI", [&startup] { startup.initWaterWeather(); });
		if (loaded)
			loaded = runStage("GameEngine::init: TheGameText", [&startup] { startup.initGameText(); });
		if (loaded)
			loaded = runStage("GameEngine::init: TheScienceStore", [&startup] { startup.initScienceStore(); });
		if (loaded)
			loaded = runStage("GameEngine::init: Multiplayer, Terrain, Roads INI", [&startup] { startup.initMultiplayerTerrainRoads(); });
		if (loaded)
			loaded = runStage("GameEngine::init: TheGlobalLanguageData", [&startup] { startup.initGlobalLanguage(); });
		if (loaded)
			loaded = runStage("GameEngine::init: TheAudio (AudioManagerDummy)", [&startup] { startup.initAudio(); });
		if (loaded)
		{
			loaded = runStage("GameEngine::init: TheFunctionLexicon, TheModuleFactory",
				[&startup] { startup.initFunctionLexiconAndModuleFactory(); });
		}
		if (loaded)
		{
			loaded = runStage("GameEngine::init: TheMessageStream, TheSidesList",
				[&startup] { startup.initMessageStream(); startup.initSidesList(); });
		}
		if (loaded)
		{
			step("GameEngine::init: TheCaveSystem", "skipped: see native_headless_engine");
			loaded = runStage("GameEngine::init: TheRankInfoStore, ThePlayerTemplateStore",
				[&startup] { startup.initRankAndPlayerTemplates(); });
		}
		if (loaded)
		{
			step("GameEngine::init: particles, FX..Armor stores, BuildAssistant, ThingFactory", "skipped: see native_headless_engine");
			loaded = runStage("GameEngine::init: TheUpgradeCenter", [&startup] { startup.initUpgradeCenter(); });
		}
		if (loaded)
		{
			step("GameEngine::init: TheGameClient, TheAI, TheGameLogic", "skipped: see native_headless_engine");
			loaded = runStage("GameEngine::init: TheTeamFactory, ThePlayerList (TheCrateSystem skipped)",
				[&startup] { startup.initTeamsAndPlayers(); });
		}
		if (loaded)
		{
			step("GameEngine::init: TheRecorder, TheRadar, TheVictoryConditions, ...", "stop: see native_headless_engine");
			// The end of GameEngine::init closes the INI CRC (over the INI files
			// loaded so far) and applies the INI frame limit to the pacer.
			std::printf("     INI CRC: 0x%08X\n", unsigned(startup.finishINICRC()));
			TheFramePacer->setFramesPerSecondLimit(TheGlobalData->m_framesPerSecondLimit);
			startup.applyAudioOptions();
		}

		if (selftest)
			exitCode = loaded && selfTestChecks(startSeconds, static_cast<UnsignedInt>(time(nullptr))) && TheFramePacer->getActualFramesPerSecondLimit() == 30 ? 0 : 1;
		else
			exitCode = loaded ? 0 : 1;

		if (poolReport != nullptr)
		{
#if !defined(DISABLE_GAMEMEMORY) && defined(MEMORYPOOL_DEBUG)
			// Pools are sized by sizeof at creation, so 64-bit objects make each
			// initial block larger; peak versus initial count shows whether the
			// (32-bit era) counts in GameMemoryInitPools_*.inl still fit.
			TheMemoryPoolFactory->memoryPoolUsageReport(poolReport);
			std::printf("     memory pool usage report: %s.csv\n", poolReport);
#else
			std::printf("     memory pool usage report: unavailable (null allocator or no MEMORYPOOL_DEBUG)\n");
#endif
		}

		// GameMain deletes the pacer, then the engine.
		delete TheFramePacer;
		TheFramePacer = nullptr;
		startup.shutdownFileSystems();
		step("~GameEngine: resetAll, shutdownAll, singletons", "ok");
	}
	delete TheVersion;
	TheVersion = nullptr;
	startup.shutdownMemory();
	step("WinMain: shutdownMemoryManager", "ok");
	DebugSetCrashHandler(nullptr);
	if (!s_unexpectedAsserts.empty())
	{
		std::fprintf(stderr, "%u unexpected assertion(s) after the startup parse\n", unsigned(s_unexpectedAsserts.size()));
		return 1;
	}
	if (exitCode != 0)
		std::fprintf(stderr, selftest ? "selftest failed\n" : "no Zero Hour GameData INI under the start directory\n");
	return exitCode;
}
