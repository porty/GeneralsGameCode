// Native headless Zero Hour engine driver (milestone driver, not a playable game).
//
// Runs WinMain's startup and the production GameEngine::init (GameMain's
// CreateGameEngine and init) over the whole native engine library with the
// headless device layer (Headless/device/), then the production teardown. It
// reports how far init gets: the subsystems GameEngine::init created, in its
// order, and the assertion or crash that stopped it.
//
//   native_headless_engine [--root DIR] [--frames N]
//       write a synthetic data fixture to DIR (no retail assets) and run the
//       engine there (-headless -setCwd DIR, its own user data folder);
//       --frames runs N GameEngine::update frames after init. Exits 0 only if
//       GameEngine::init created all its subsystems in order, the frames ran,
//       the engine shut down, and the assertions (debug builds) were exactly
//       the expected ones (kExpectedAssertions; none in release builds). A
//       crash ends the process early with a non-zero status.
//   native_headless_engine --map [--root DIR] [--frames N]
//       as above with a synthetic map (Maps/NativeTest/NativeTest.map, written
//       in the DataChunk format: a 16x16 height ramp with a border, blend tile
//       data with one cliff cell, the world dict, two sides and two teams,
//       objects, two linked waypoints and the global lighting), started as
//       GameEngine::init starts a -file map; after the frames the map's terrain
//       logic, objects, sides and waypoints are checked against the file.
//   native_headless_engine --data DIR [--root HOME] [--skirmish MAP] [--frames N]
//       the engine over a retail install in DIR (no fixture; -setCwd DIR, which
//       is only read; user data in HOME, a temporary directory by default). The
//       assertions allowed are those the retail data itself raises in a debug
//       build (kRetailAssertions); the run prints the INI CRC and data counts.
//       --skirmish starts MAP (an archive path such as "Maps\\Tournament
//       Desert\\Tournament Desert.map") as the skirmish menu does: the local
//       player (America, start position 1) against a brutal AI (China, start
//       position 2), a fixed seed, no shell map. Every logic CRC the game
//       computes (each REPLAY_CRC_INTERVAL frames; the replay records them too)
//       is printed, then the final state.
//   native_headless_engine --data DIR [--root HOME] --replay FILE
//       plays FILE (a .rep) back headless as -replay does (ReplaySimulation's
//       in-process loop: TheRecorder->simulateReplay, then GameLogic updates
//       until the playback ends), printing every logic CRC GameLogic computes;
//       the recorder compares each with the CRC the replay recorded. Exits 0
//       only if the playback ran to its end with no CRC mismatch.
//   The driver deletes nothing it did not create: --root DIR (default: the
//   temporary directory) is a parent, and each run works in a new
//   DIR/run-XXXXXX (removed afterwards only when --root was not given). With
//   --data, a --root inside the install or containing it is refused before
//   anything is created, and the engine runs in an overlay of the install
//   (DIR/run-XXXXXX/install: clones or copies of its files, links only for BIG
//   and BIK archives), so nothing the engine writes to its working directory
//   reaches the install; the overlay is removed after the run.
//   native_headless_engine --run [game options]
//       the prepared process (the engine reads its command line at startup).
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Reference/xfer_crc_inputs.h"

#include "Common/ActionManager.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/BuildAssistant.h"
#include "Common/CommandLine.h"
#include "Common/CRCDebug.h"
#include "Common/CriticalSection.h"
#include "Common/DamageFX.h"
#include "Common/FramePacer.h"
#include "Common/FunctionLexicon.h"
#include "Common/GameAudio.h"
#include "Common/GameEngine.h"
#include "Common/GameLOD.h"
#include "Common/GameState.h"
#include "Common/GameStateMap.h"
#include "Common/GlobalData.h"
#include "Common/LocalFileSystem.h"
#include "Common/MessageStream.h"
#include "Common/ModuleFactory.h"
#include "Common/MultiplayerSettings.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Radar.h"
#include "Common/RandomValue.h"
#include "Common/Recorder.h"
#include "Common/Science.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "Common/TerrainTypes.h"
#include "Common/ThingFactory.h"
#include "Common/Upgrade.h"
#include "Common/version.h"
#include "GameClient/FXList.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameText.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/MetaEvent.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/TerrainRoads.h"
#include "GameClient/Water.h"
#include "GameLogic/AI.h"
#include "GameLogic/Armor.h"
#include "GameLogic/CaveSystem.h"
#include "GameLogic/CrateSystem.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Locomotor.h"
#include "GameLogic/TerrainLogic.h"
#include "Common/MapObject.h"
#include "Common/MapReaderWriterInfo.h"
#include "Common/Player.h"
#include "Common/ThingTemplate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Object.h"
#include "Common/WorldHeightMap.h"
#include "GameClient/TerrainVisual.h"
#include "GameLogic/ObjectCreationList.h"
#include "GameLogic/RankInfo.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/VictoryConditions.h"
#include "GameLogic/Weapon.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/GameSpy/GameResultsThread.h"
#include "GameClient/MapUtil.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__linux__)
#include <linux/fs.h>
#include <sys/ioctl.h>
#elif defined(__APPLE__)
#include <sys/clonefile.h>
#endif
#include <vector>

extern char **environ;

namespace {

// GameEngine::init's subsystems in its order (GeneralsMD GameEngine.cpp).
struct Subsystem { const char *name; const void *const *pointer; };
#define RTS_SUBSYSTEM(x) { #x, reinterpret_cast<const void *const *>(&x) }
const Subsystem kInitOrder[] = {
	RTS_SUBSYSTEM(TheFileSystem), RTS_SUBSYSTEM(TheNameKeyGenerator), RTS_SUBSYSTEM(TheCommandList),
	RTS_SUBSYSTEM(TheLocalFileSystem), RTS_SUBSYSTEM(TheArchiveFileSystem), RTS_SUBSYSTEM(TheWritableGlobalData),
	RTS_SUBSYSTEM(TheGameLODManager), RTS_SUBSYSTEM(TheGameText), RTS_SUBSYSTEM(TheScienceStore),
	RTS_SUBSYSTEM(TheMultiplayerSettings), RTS_SUBSYSTEM(TheTerrainTypes), RTS_SUBSYSTEM(TheTerrainRoads),
	RTS_SUBSYSTEM(TheGlobalLanguageData), RTS_SUBSYSTEM(TheAudio), RTS_SUBSYSTEM(TheFunctionLexicon),
	RTS_SUBSYSTEM(TheModuleFactory), RTS_SUBSYSTEM(TheMessageStream), RTS_SUBSYSTEM(TheSidesList),
	RTS_SUBSYSTEM(TheCaveSystem), RTS_SUBSYSTEM(TheRankInfoStore), RTS_SUBSYSTEM(ThePlayerTemplateStore),
	RTS_SUBSYSTEM(TheParticleSystemManager), RTS_SUBSYSTEM(TheFXListStore), RTS_SUBSYSTEM(TheWeaponStore),
	RTS_SUBSYSTEM(TheObjectCreationListStore), RTS_SUBSYSTEM(TheLocomotorStore), RTS_SUBSYSTEM(TheSpecialPowerStore),
	RTS_SUBSYSTEM(TheDamageFXStore), RTS_SUBSYSTEM(TheArmorStore), RTS_SUBSYSTEM(TheBuildAssistant),
	RTS_SUBSYSTEM(TheThingFactory), RTS_SUBSYSTEM(TheUpgradeCenter), RTS_SUBSYSTEM(TheGameClient),
	RTS_SUBSYSTEM(TheAI), RTS_SUBSYSTEM(TheGameLogic), RTS_SUBSYSTEM(TheTeamFactory),
	RTS_SUBSYSTEM(TheCrateSystem), RTS_SUBSYSTEM(ThePlayerList), RTS_SUBSYSTEM(TheRecorder),
	RTS_SUBSYSTEM(TheRadar), RTS_SUBSYSTEM(TheVictoryConditions), RTS_SUBSYSTEM(TheMetaMap),
	RTS_SUBSYSTEM(TheActionManager), RTS_SUBSYSTEM(TheGameStateMap), RTS_SUBSYSTEM(TheGameState),
	RTS_SUBSYSTEM(TheGameResultsQueue),
};
#undef RTS_SUBSYSTEM

void reportSubsystems()
{
	int created = 0;
	const char *last = nullptr;
	const char *next = nullptr;
	for (const Subsystem &s : kInitOrder)
	{
		if (*s.pointer != nullptr && next == nullptr)
			++created, last = s.name;
		else if (next == nullptr)
			next = s.name;
	}
	std::printf("engine: %d of %d GameEngine::init subsystems created in order", created, int(sizeof(kInitOrder) / sizeof(kInitOrder[0])));
	if (last != nullptr)
		std::printf("; last: %s", last);
	if (next != nullptr)
		std::printf("; next: %s", next);
	std::printf("\n");
	std::fflush(stdout);
}

int countCreated()
{
	int created = 0;
	for (const Subsystem &s : kInitOrder)
	{
		if (*s.pointer == nullptr)
			break;
		++created;
	}
	return created;
}

// The assertions a debug build (DEBUG_CRASHING) is expected to report over the
// synthetic data, by message, with their exact count. Anything else, or another
// count, fails the run. Release builds compile no assertions: none expected.
struct ExpectedAssertion { const char *message; int count; int seen; };
ExpectedAssertion kExpectedAssertions[] = {
	// ControlBar.cpp setControlCommand, from ControlBar::init: with -headless,
	// GameClient::init creates the engine's GameWindowManagerDummy on every
	// platform (not the device's window manager), whose windows are not buttons,
	// so a Windows -headless run asserts here the same 6 times, and once more
	// when a game starts (ControlBarSchemeManager::setControlBarSchemeByPlayer,
	// counted by kGameStartAssertions). Not caused by the synthetic data or the
	// native port.
	{ "setControlCommand: Window is not a button", 6, 0 },
};
const int kGameStartAssertions = 1;
// Over retail data (--data), the assertions the data raises in a debug build,
// any number of times: the control bar's (above) and PartitionData::doSmallFill
// for objects with GeometryIsSmall and a radius above half a partition cell
// (retail crates, MOAB, nukes: GeometryMajorRadius 12), which a Windows debug
// build reports the same way.
const char *const kRetailAssertions[] = {
	"setControlCommand: Window is not a button",
	"object is too large to use a 'small' geometry",
	// Zero Hour's SkirmishScripts.scb names a "Tech Center" template (241 times) that
	// no retail object definition has; ThingFactory::findTemplate asserts each time.
	"Failed to find thing template Tech Center",
	// RecorderClass::playbackFile on a replay another build recorded (version
	// strings, executable CRC): always so for a Windows replay played natively.
	"EXE is different",
	// Object::doCommandButton (AI scripts, the brutal AI here) for an upgrade the
	// object already has or that does not apply: the switch breaks out to this.
	"WARNING: Script doCommandButton for button",
#if RTS_GENERALS
	// Generals' ParticleSys field table compiles out the X and Y rotations
	// (PARTICLE_USE_XY_ROTATION), which retail ParticleSystem.ini still sets.
	"Unknown field 'AngleX' in block 'ParticleSystem'",
	"Unknown field 'AngleY' in block 'ParticleSystem'",
	"Unknown field 'AngularRateX' in block 'ParticleSystem'",
	"Unknown field 'AngularRateY' in block 'ParticleSystem'",
	// INICommandButton's check for Options = NEED_SPECIAL_POWER_SCIENCE, which
	// retail Generals' CommandButton.ini leaves out on 23 buttons.
	"but the button also requires Options = NEED_SPECIAL_POWER_SCIENCE",
	// Generals' startNewGame skips the load screen's init under -headless (Zero
	// Hour does not) and then updates it: MultiPlayerLoadScreen::processProgress
	// finds no slot mapping. Windows -headless behaves the same.
	"was passed in for Player",
	// A Generals AI team template names the generic script "China Apply Anti Tank
	// Attack Priority1"; SkirmishScripts.scb defines it without the "1".
	"We attempted to find a generic script, but couldn't. ('China Apply Anti Tank Attack Priority1')",
#endif
};
// Known gaps of the native headless engine (not the data), allowed over retail
// data but counted and reported, as they make the simulation differ from the
// Windows client's:
// Weapon::calcProjectileLaunchPosition (and NeutronMissileUpdate) take the launch
// bone from the drawable's W3D model; the null draw modules have no models, so
// projectiles start at the launcher's origin. Windows -headless loads the models.
const char *const kNativeGapAssertions[] = {
	"ProjectileLaunchPos",
};
int s_nativeGapAssertions = 0;
bool s_retail = false;
#ifdef DEBUG_CRASHING
const bool kAssertionsCompiled = true;
#else
const bool kAssertionsCompiled = false;
#endif

int s_assertions = 0;
int s_unexpectedAssertions = 0;
bool s_inInit = false;

// Every DEBUG_CRASH and release crash reaches this handler first. An assertion
// (DEBUG_CRASHING builds) is logged and counted, and the engine continues; a
// release crash then ends the process (_exit), so the report is written here.
void crashHandler(const char *message)
{
	const bool assertion = std::strncmp(message, "ASSERTION FAILURE", 17) == 0;
	if (assertion)
	{
		++s_assertions;
		bool expected = false;
		if (s_retail)
		{
			for (const char *e : kRetailAssertions)
				expected = expected || std::strstr(message, e) != nullptr;
			for (const char *e : kNativeGapAssertions)
				if (!expected && std::strstr(message, e) != nullptr)
					expected = true, ++s_nativeGapAssertions;
		}
		else
		for (ExpectedAssertion &e : kExpectedAssertions)
		{
			if (std::strstr(message, e.message) != nullptr)
			{
				++e.seen;
				expected = true;
				break;
			}
		}
		if (!expected)
			++s_unexpectedAssertions;
	}
	std::printf("engine: %s %s GameEngine::init: %s\n", assertion ? "assertion" : "crash",
		s_inInit ? "during" : "after", message);
	if (!assertion)
		reportSubsystems();
}

// The synthetic data: the INI CRC reference's inputs plus what the startup
// stages after them read. Missing optional data stays missing.
const char kGameLOD[] =
	"StaticGameLOD Low\r\n  MaxParticleCount = 1234\r\nEnd\r\n"
	"DynamicGameLOD Low\r\n  MinimumFPS = 10\r\nEnd\r\n";
const char kGameLODPresets[] = "LODPreset Low P3 800 TNT2 128\r\n";
const char kLanguage[] =
	"Language\r\n  UnicodeFontName = \"Arial Unicode MS\"\r\n  DefaultWindowFont = \"Times New Roman\" 12 Yes\r\nEnd\r\n";
const char kAudioSettings[] =
	"AudioSettings\r\n  AudioRoot = Data\\Audio\r\n  SoundsFolder = Sounds\r\n  SoundsExtension = wav\r\nEnd\r\n";
const char kMiscAudio[] = "MiscAudio\r\nEnd\r\n";
const char kWeapon[] =
	"Weapon NativeGun\r\n"
	"  PrimaryDamage = 10.0\r\n"
	"  PrimaryDamageRadius = 0.0\r\n"
	"  AttackRange = 100.0\r\n"
	"  DamageType = ARMOR_PIERCING\r\n"
	"  DeathType = NORMAL\r\n"
	"  WeaponSpeed = 999999.0\r\n"
	"  DelayBetweenShots = 1000\r\n"
	"  ClipSize = 0\r\n"
	"End\r\n"
	// PhysicsBehavior's crash weapons, which retail data defines.
	"Weapon VehicleCrashesIntoBuildingWeapon\r\n"
	"  PrimaryDamage = 50.0\r\n"
	"  DamageType = CRUSH\r\n"
	"End\r\n"
	"Weapon VehicleCrashesIntoNonBuildingWeapon\r\n"
	"  PrimaryDamage = 50.0\r\n"
	"  DamageType = CRUSH\r\n"
	"End\r\n";
const char kArmor[] =
	"Armor NativeArmor\r\n"
	"  Armor = DEFAULT 100%\r\n"
	"End\r\n";
const char kLocomotor[] =
	"Locomotor NativeWheels\r\n"
	"  Surfaces = GROUND\r\n"
	"  Speed = 30\r\n"
	"  SpeedDamaged = 20\r\n"
	"  TurnRate = 90\r\n"
	"  Acceleration = 50\r\n"
	"  Braking = 50\r\n"
	"  MinTurnSpeed = 10\r\n"
	"  ZAxisBehavior = NO_Z_MOTIVE_FORCE\r\n"
	"  Appearance = FOUR_WHEELS\r\n"
	"End\r\n";
const char kObjects[] =
	"Object NativeTestObject\r\n"
	"  Side = Native\r\n"
	"  EditorSorting = VEHICLE\r\n"
	"  KindOf = SELECTABLE CAN_ATTACK VEHICLE\r\n"
	"  Draw = W3DTankDraw ModuleTag_01\r\n"
	"    OkToChangeModelColor = Yes\r\n"
	"    DefaultConditionState\r\n"
	"      Model = NVTank\r\n"
	"    End\r\n"
	"    ConditionState = REALLYDAMAGED\r\n"
	"      Model = NVTank_D\r\n"
	"    End\r\n"
	"    TreadAnimationRate = 2.0\r\n"
	"  End\r\n"
	"  Body = ActiveBody ModuleTag_02\r\n"
	"    MaxHealth = 300.0\r\n"
	"    InitialHealth = 300.0\r\n"
	"  End\r\n"
	"  WeaponSet\r\n"
	"    Conditions = None\r\n"
	"    Weapon = PRIMARY NativeGun\r\n"
	"  End\r\n"
	"  ArmorSet\r\n"
	"    Conditions = None\r\n"
	"    Armor = NativeArmor\r\n"
	"  End\r\n"
	"  Behavior = AIUpdateInterface ModuleTag_03\r\n"
	"  End\r\n"
	"  Locomotor = SET_NORMAL NativeWheels\r\n"
	"  Behavior = PhysicsBehavior ModuleTag_04\r\n"
	"    Mass = 50.0\r\n"
	"  End\r\n"
	"  Geometry = BOX\r\n"
	"  GeometryMajorRadius = 10.0\r\n"
	"  GeometryMinorRadius = 5.0\r\n"
	"  GeometryHeight = 8.0\r\n"
	"  GeometryIsSmall = No\r\n"
	"End\r\n"
	"Object NativeTestProp\r\n"
	"  EditorSorting = MISC_MAN_MADE\r\n"
	"  Draw = W3DModelDraw ModuleTag_01\r\n"
	"    DefaultConditionState\r\n"
	"      Model = NVProp\r\n"
	"    End\r\n"
	"  End\r\n"
	"  Body = ImmortalBody ModuleTag_02\r\n"
	"    MaxHealth = 1.0\r\n"
	"  End\r\n"
	"  WeaponSet\r\n"
	"    Conditions = None\r\n"
	"  End\r\n"
	"  ArmorSet\r\n"
	"    Conditions = None\r\n"
	"    Armor = NativeArmor\r\n"
	"  End\r\n"
	"  Geometry = CYLINDER\r\n"
	"  GeometryMajorRadius = 3.0\r\n"
	"  GeometryHeight = 4.0\r\n"
	"  GeometryIsSmall = No\r\n"
	"End\r\n";

void writeFile(const std::filesystem::path &root, const std::string &name, const std::string &data)
{
	const std::filesystem::path path = root / name;
	std::filesystem::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary).write(data.data(), (std::streamsize)data.size());
}

std::string emptyCsf()
{
	std::string out;
	const UnsignedInt fields[] = { 0x43534620u /* "CSF " */, 3, 0, 0, 0, 0 };
	for (UnsignedInt v : fields)
		for (int shift = 0; shift < 32; shift += 8)
			out.push_back(char(v >> shift));
	return out;
}

void writeFixture(const std::filesystem::path &root)
{
	for (const xfer_crc_inputs::IniFile &file : xfer_crc_inputs::kIniFiles)
		writeFile(root, std::string("Data/INI/") + file.name, std::string(file.data, file.size));
	writeFile(root, "Data/INI/GameLOD.ini", kGameLOD);
	writeFile(root, "Data/INI/GameLODPresets.ini", kGameLODPresets);
	writeFile(root, "Data/English/Generals.csf", emptyCsf());
	writeFile(root, "Data/INI/AudioSettings.ini", kAudioSettings);
	writeFile(root, "Data/INI/MiscAudio.ini", kMiscAudio);
	for (const char *name : { "Music", "SoundEffects", "Speech", "Voice" })
	{
		writeFile(root, std::string("Data/INI/Default/") + name + ".ini", "; synthetic\r\n");
		writeFile(root, std::string("Data/INI/") + name + ".ini", "; synthetic\r\n");
	}
	writeFile(root, "Data/INI/GameDataDebug.ini", "GameData\r\nEnd\r\n");
	// What GameEngine::init loads after GameLOD, present and empty unless noted:
	// the template stores, AI, crates, the client's INI (draw groups, 2D
	// animations, header templates, window transitions, shell and control bar
	// schemes, in-game UI, command buttons and sets, challenge mode, videos,
	// campaigns, EVA) and the command map. These were found by running init
	// until it stopped at the next missing file.
	for (const char *name : { "Default/FXList", "FXList", "Default/ObjectCreationList",
		"ObjectCreationList", "Default/SpecialPower", "SpecialPower", "DamageFX",
		"Default/Object", "Default/AIData", "AIData", "Default/Crate", "Crate", "ParticleSystem",
		"DrawGroupInfo", "Animation2D", "WindowTransitions", "Default/ShellMenuScheme", "ShellMenuScheme",
		"InGameUI", "Default/CommandButton", "CommandButton", "CommandSet", "Default/ControlBarScheme",
		"ChallengeMode", "Default/Video", "Video", "Campaign", "Eva", "CommandMap", "CommandMapDebug" })
		writeFile(root, std::string("Data/INI/") + name + ".ini", "; synthetic\r\n");
	for (const char *name : { "HeaderTemplate", "CommandMap" })
		writeFile(root, std::string("Data/english/") + name + ".ini", "; synthetic\r\n");
	writeFile(root, "Data/english/Language.ini", kLanguage);
	// One control bar scheme, as retail data always has: without it
	// ControlBarSchemeManager::init asserts that the list it just read is empty.
	writeFile(root, "Data/INI/ControlBarScheme.ini",
		"ControlBarScheme NativeTest8x6\r\n  ScreenCreationRes X:800 Y:600\r\n  Side Observer\r\nEnd\r\n");
	// Retail-like objects: a vehicle with a W3D draw module (the headless module
	// factory registers null draw modules under the W3D names), a body, a weapon,
	// an armor set, a locomotor, AI and physics; and a prop with only a draw
	// module. ThingFactory::reset (the end of init) also needs at least one.
	writeFile(root, "Data/INI/Weapon.ini", kWeapon);
	writeFile(root, "Data/INI/Armor.ini", kArmor);
	writeFile(root, "Data/INI/Locomotor.ini", kLocomotor);
	writeFile(root, "Data/INI/Object.ini", kObjects);
}

// A DataChunk file writer (DataChunkOutput's format without the engine): the
// "CkMp" table of chunk and key names, then the chunks (id, version, size, data).
class ChunkWriter
{
public:
	void openChunk(const char *name, unsigned short version)
	{
		u32(id(name));
		raw(&version, 2);
		m_open.push_back(m_body.size());
		i32(0);
	}
	void closeChunk()
	{
		const size_t at = m_open.back();
		m_open.pop_back();
		const int32_t size = int32_t(m_body.size() - at - 4);
		std::memcpy(&m_body[at], &size, 4);
	}
	void i32(int32_t v) { raw(&v, 4); }
	void u32(uint32_t v) { raw(&v, 4); }
	void real(float v) { raw(&v, 4); }
	void byte(int8_t v) { raw(&v, 1); }
	void bytes(const void *data, size_t n) { raw(data, n); }
	void string(const std::string &v)
	{
		const uint16_t n = uint16_t(v.size());
		raw(&n, 2);
		raw(v.data(), v.size());
	}
	// A Dict: pairs of (key name id << 8 | type, value); Dict::DataType values.
	struct Value { std::string key; int type; int32_t i; float r; std::string s; };
	static Value boolean(const char *k, bool v) { return { k, 0, v ? 1 : 0, 0, "" }; }
	static Value integer(const char *k, int32_t v) { return { k, 1, v, 0, "" }; }
	static Value text(const char *k, const char *v) { return { k, 3, 0, 0, v }; }
	static Value wide(const char *k, const char *v) { return { k, 4, 0, 0, v }; }
	void dict(const std::vector<Value> &values)
	{
		const uint16_t n = uint16_t(values.size());
		raw(&n, 2);
		for (const Value &v : values)
		{
			i32(int32_t((id(v.key) << 8) | uint32_t(v.type)));
			switch (v.type)
			{
			case 0: byte(int8_t(v.i)); break;
			case 1: i32(v.i); break;
			case 2: real(v.r); break;
			case 3: string(v.s); break;
			default:
			{
				// UTF-16 units of an ASCII text
				const uint16_t len = uint16_t(v.s.size());
				raw(&len, 2);
				for (char c : v.s)
				{
					const uint16_t unit = uint16_t(c);
					raw(&unit, 2);
				}
			}
			}
		}
	}
	std::string file() const
	{
		std::string out("CkMp", 4);
		const int32_t count = int32_t(m_names.size());
		out.append(reinterpret_cast<const char *>(&count), 4);
		for (size_t i = 0; i < m_names.size(); ++i)
		{
			out.push_back(char(m_names[i].size()));
			out += m_names[i];
			const uint32_t entry = uint32_t(i + 1);
			out.append(reinterpret_cast<const char *>(&entry), 4);
		}
		return out + m_body;
	}

private:
	uint32_t id(const std::string &name)
	{
		for (size_t i = 0; i < m_names.size(); ++i)
			if (m_names[i] == name)
				return uint32_t(i + 1);
		m_names.push_back(name);
		return uint32_t(m_names.size());
	}
	void raw(const void *data, size_t n) { m_body.append(static_cast<const char *>(data), n); }
	std::string m_body;
	std::vector<std::string> m_names;
	std::vector<size_t> m_open;
};

// The synthetic map. Heights rise 2 per vertex along x (10 + 2x), so the
// ground height is exact anywhere inside: (10 + 2 * (x / MAP_XY_FACTOR + border)) *
// MAP_HEIGHT_SCALE. Cell (8, 8) of the bordered grid is flagged as a cliff.
const int kMapSize = 16;
const int kMapBorder = 2;
const int kCliffCell = 8;
int mapHeightSample(int x, int /*y*/) { return 10 + 2 * x; }

std::string syntheticMap()
{
	ChunkWriter w;
	const int dataSize = kMapSize * kMapSize;
	w.openChunk("HeightMapData", K_HEIGHT_MAP_VERSION_4);
	w.i32(kMapSize);
	w.i32(kMapSize);
	w.i32(kMapBorder);
	w.i32(1);
	w.i32(kMapSize - 2 * kMapBorder);
	w.i32(kMapSize - 2 * kMapBorder);
	w.i32(dataSize);
	for (int y = 0; y < kMapSize; ++y)
		for (int x = 0; x < kMapSize; ++x)
			w.byte(int8_t(mapHeightSample(x, y)));
	w.closeChunk();

	w.openChunk("BlendTileData", K_BLEND_TILE_VERSION_8);
	w.i32(dataSize);
	const std::vector<int16_t> zeros(dataSize, 0);
	for (int array = 0; array < 4; ++array) // tiles, blends, extra blends, cliff info
		w.bytes(zeros.data(), zeros.size() * sizeof(int16_t));
	const int flipStateWidth = (kMapSize + 7) / 8;
	std::vector<uint8_t> cliffs(kMapSize * flipStateWidth, 0);
	cliffs[kCliffCell * flipStateWidth + (kCliffCell >> 3)] |= uint8_t(1 << (kCliffCell & 7));
	w.bytes(cliffs.data(), cliffs.size());
	w.i32(1); // bitmap tiles
	w.i32(1); // blended tiles (the implied transparent one)
	w.i32(1); // cliff infos (the default one)
	w.i32(1); // texture classes
	w.i32(0); w.i32(1); w.i32(1); w.i32(0); w.string("NativeGrass");
	w.i32(0); // edge tiles
	w.i32(0); // edge texture classes
	w.closeChunk();

	w.openChunk("WorldInfo", K_WORLDDICT_VERSION_1);
	w.dict({ ChunkWriter::integer("weather", 0) });
	w.closeChunk();

	w.openChunk("SidesList", 3 /* K_SIDES_DATA_VERSION_3 */);
	w.i32(2);
	w.dict({ ChunkWriter::text("playerName", ""), ChunkWriter::boolean("playerIsHuman", false),
		ChunkWriter::wide("playerDisplayName", "Neutral"), ChunkWriter::text("playerFaction", ""),
		ChunkWriter::text("playerAllies", ""), ChunkWriter::text("playerEnemies", "") });
	w.i32(0); // build list
	w.dict({ ChunkWriter::text("playerName", "ThePlayer"), ChunkWriter::boolean("playerIsHuman", true),
		ChunkWriter::wide("playerDisplayName", "The Player"), ChunkWriter::text("playerFaction", "FactionNative"),
		ChunkWriter::text("playerAllies", ""), ChunkWriter::text("playerEnemies", "") });
	w.i32(0);
	w.i32(2); // teams
	w.dict({ ChunkWriter::text("teamName", "team"), ChunkWriter::text("teamOwner", ""),
		ChunkWriter::boolean("teamIsSingleton", true) });
	w.dict({ ChunkWriter::text("teamName", "teamThePlayer"), ChunkWriter::text("teamOwner", "ThePlayer"),
		ChunkWriter::boolean("teamIsSingleton", true) });
	w.closeChunk();

	w.openChunk("ObjectsList", K_OBJECTS_VERSION_3);
	struct Placed { float x, y; const char *name; std::vector<ChunkWriter::Value> dict; };
	const Placed objects[] = {
		{ 35.0f, 40.0f, "NativeTestObject", { ChunkWriter::text("originalOwner", "teamThePlayer") } },
		{ 55.0f, 45.0f, "NativeTestProp", { ChunkWriter::text("originalOwner", "team") } },
		{ 20.0f, 20.0f, "*Waypoints/Waypoint",
			{ ChunkWriter::integer("waypointID", 1), ChunkWriter::text("waypointName", "NativeWaypointA") } },
		{ 80.0f, 60.0f, "*Waypoints/Waypoint",
			{ ChunkWriter::integer("waypointID", 2), ChunkWriter::text("waypointName", "NativeWaypointB") } },
	};
	for (const Placed &o : objects)
	{
		w.openChunk("Object", K_OBJECTS_VERSION_3);
		w.real(o.x);
		w.real(o.y);
		w.real(0.0f);
		w.real(0.0f); // angle
		w.i32(0); // flags
		w.string(o.name);
		w.dict(o.dict);
		w.closeChunk();
	}
	w.closeChunk();

	w.openChunk("WaypointsList", K_WAYPOINTS_VERSION_1);
	w.i32(1);
	w.i32(1);
	w.i32(2);
	w.closeChunk();

	w.openChunk("GlobalLighting", K_LIGHTING_VERSION_3);
	w.i32(TIME_OF_DAY_AFTERNOON);
	for (int t = 0; t < 4; ++t)
		for (int light = 0; light < 6; ++light) // terrain, object, 2 more object, 2 more terrain
			for (int v = 0; v < 9; ++v)
				w.real(v == 8 ? -1.0f : 0.5f);
	w.i32(0x7f000000); // shadow color
	w.closeChunk();
	return w.file();
}

// After the frames of a --map run: the started game against the file.
int checkMap()
{
	int failures = 0;
	auto check = [&failures](bool ok, const char *what) {
		std::printf("map: %s %s\n", ok ? "ok  " : "FAIL", what);
		if (!ok)
			++failures;
	};
	check(TheGameLogic != nullptr && TheGameLogic->isInGame(), "GameLogic is in a game");
	check(TheTerrainLogic != nullptr && TheTerrainLogic->getSourceFilename().endsWithNoCase("NativeTest.map"),
		"the terrain logic loaded the map");
	if (TheTerrainLogic == nullptr)
		return failures;
	Region3D extent;
	TheTerrainLogic->getExtent(&extent);
	const Real playable = (kMapSize - 2 * kMapBorder) * MAP_XY_FACTOR;
	check(extent.hi.x == playable && extent.hi.y == playable, "extent is the playable boundary");
	check(extent.lo.z == mapHeightSample(0, 0) * MAP_HEIGHT_SCALE
		&& extent.hi.z == mapHeightSample(kMapSize - 1, 0) * MAP_HEIGHT_SCALE, "extent z is the height range");
	const Real xs[] = { 35.0f, 12.5f, 71.25f };
	const Real ys[] = { 40.0f, 77.0f, 13.0f };
	bool heights = true;
	for (int i = 0; i < 3; ++i)
	{
		Coord3D normal;
		const Real h = TheTerrainLogic->getGroundHeight(xs[i], ys[i], &normal);
		const Real want = (10.0f + 2.0f * (xs[i] / MAP_XY_FACTOR + kMapBorder)) * MAP_HEIGHT_SCALE;
		std::printf("map: ground height at (%g, %g) = %g (expected %g), normal (%.3f, %.3f, %.3f)\n",
			xs[i], ys[i], h, want, normal.x, normal.y, normal.z);
		heights = heights && std::fabs(h - want) < 1e-3f && normal.x < 0.0f && normal.z > 0.0f;
	}
	check(heights, "ground heights and normals follow the ramp");
	const Real cliffX = (kCliffCell - kMapBorder) * MAP_XY_FACTOR + 1.0f;
	check(TheTerrainLogic->isCliffCell(cliffX, cliffX) && !TheTerrainLogic->isCliffCell(cliffX + MAP_XY_FACTOR, cliffX),
		"the flagged cell, and only it, is a cliff");
	Coord3D low = { 5.0f, 50.0f, 0.0f };
	Coord3D high = { 105.0f, 50.0f, 0.0f };
	check(!TheTerrainLogic->isClearLineOfSight(low, high), "the ramp blocks a line of sight along the ground");
	low.z = high.z = 200.0f;
	check(TheTerrainLogic->isClearLineOfSight(low, high), "a line of sight above the ramp is clear");
	int mapObjects = 0, waypoints = 0;
	for (MapObject *o = MapObject::getFirstMapObject(); o; o = o->getNext())
	{
		++mapObjects;
		if (o->isWaypoint())
			++waypoints;
	}
	std::printf("map: %d map objects, %d waypoints\n", mapObjects, waypoints);
	check(mapObjects == 4 && waypoints == 2, "the map's object list");
	Waypoint *a = TheTerrainLogic->getWaypointByName("NativeWaypointA");
	Waypoint *b = TheTerrainLogic->getWaypointByName("NativeWaypointB");
	check(a != nullptr && b != nullptr && a->getNumLinks() == 1 && a->getLink(0) == b, "waypoints and their link");
	std::printf("map: %d sides, %d players\n", TheSidesList ? TheSidesList->getNumSides() : -1,
		ThePlayerList ? ThePlayerList->getPlayerCount() : -1);
	check(TheSidesList != nullptr && TheSidesList->getNumSides() >= 2, "the map's sides");
	Player *player = ThePlayerList ? ThePlayerList->findPlayerWithNameKey(NAMEKEY("ThePlayer")) : nullptr;
	check(player != nullptr, "the map's human player exists");
	// The map's objects were spawned through the thing factory, with the null
	// draw modules for their W3D draw modules, and sit on the terrain.
	int vehicles = 0, props = 0;
	bool placed = true, owned = true, drawn = true;
	for (Object *obj = TheGameLogic ? TheGameLogic->getFirstObject() : nullptr; obj; obj = obj->getNextObject())
	{
		const AsciiString &name = obj->getTemplate()->getName();
		const bool vehicle = name == "NativeTestObject";
		if (!vehicle && name != "NativeTestProp")
			continue;
		++(vehicle ? vehicles : props);
		const Coord3D *pos = obj->getPosition();
		const Real ground = TheTerrainLogic->getGroundHeight(pos->x, pos->y);
		std::printf("map: object %s at (%g, %g, %g), ground %g, owner %s, health %g\n", name.str(), pos->x, pos->y,
			pos->z, ground, obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerNameKey() ==
			NAMEKEY("ThePlayer") ? "ThePlayer" : "other" : "none",
			obj->getBodyModule() ? obj->getBodyModule()->getHealth() : -1.0f);
		placed = placed && std::fabs(pos->z - ground) < 0.01f;
		if (vehicle)
			owned = owned && obj->getControllingPlayer() == player;
		drawn = drawn && obj->getDrawable() != nullptr;
	}
	check(vehicles == 1 && props == 1, "one vehicle and one prop were spawned from the map");
	check(placed, "spawned objects stand on the ground");
	check(owned, "the vehicle belongs to the human player (its team)");
	check(drawn, "spawned objects have drawables (null W3D draw modules)");
	return failures;
}

int launch(const char *self, const std::string &cwd, const std::string &root, const std::vector<std::string> &extra)
{
	std::vector<std::string> args = { self, "--run", "-headless", "-setCwd", cwd };
	args.insert(args.end(), extra.begin(), extra.end());
	std::vector<char *> argv;
	for (std::string &a : args)
		argv.push_back(&a[0]);
	argv.push_back(nullptr);
	setenv("XDG_DATA_HOME", root.c_str(), 1);
	setenv("HOME", root.c_str(), 1);
	const pid_t pid = fork();
	if (pid == 0)
	{
		execv(self, argv.data());
		_exit(127);
	}
	int status = 0;
	if (pid < 0 || waitpid(pid, &status, 0) != pid)
		return 2;
	return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

// What the retail data loaded: the INI CRC GameEngine::init computed and counts.
void reportRetailData()
{
	int things = 0;
	for (const ThingTemplate *t = TheThingFactory ? TheThingFactory->firstTemplate() : nullptr; t; t = t->friend_getNextTemplate())
		++things;
	std::printf("retail: INI CRC 0x%08X, %d object templates, %d player templates, %d maps in the map cache\n",
		TheGlobalData->m_iniCRC, things, ThePlayerTemplateStore ? ThePlayerTemplateStore->getPlayerTemplateCount() : -1,
		TheMapCache ? int(TheMapCache->size()) : -1);
}

const Int kSkirmishSeed = 12345;

// SkirmishGameOptionsMenu's start (skirmish setup, then reallyDoStart) without
// the menu: two slots (the idle local player and a brutal AI, which attacks it,
// so combat and deaths run), fixed factions, start positions and seed.
bool startSkirmish(const AsciiString &map)
{
	const MapMetaData *md = TheMapCache ? TheMapCache->findMap(map) : nullptr;
	if (md == nullptr)
	{
		std::printf("skirmish: FAIL: map %s is not in the map cache\n", map.str());
		return false;
	}
	TheSkirmishGameInfo = NEW SkirmishGameInfo;
	TheSkirmishGameInfo->init();
	TheSkirmishGameInfo->clearSlotList();
	TheSkirmishGameInfo->reset();
	TheSkirmishGameInfo->setLocalIP(TheSkirmishGameInfo->getSlot(0)->getIP());
	TheSkirmishGameInfo->enterGame();
	const char *const factions[] = { "FactionAmerica", "FactionChina" };
	for (Int i = 0; i < 2; ++i)
	{
		GameSlot slot;
		slot.setName(i == 0 ? UnicodeString(L"Native") : UnicodeString(L"AI"));
		slot.setState(i == 0 ? SLOT_PLAYER : SLOT_BRUTAL_AI, i == 0 ? UnicodeString(L"Native") : UnicodeString::TheEmptyString);
		slot.setColor(i);
		slot.setPlayerTemplate(ThePlayerTemplateStore->getTemplateNumByName(factions[i]));
		slot.setStartPos(i);
		slot.setTeamNumber(-1);
		TheSkirmishGameInfo->setSlot(i, slot);
	}
	TheSkirmishGameInfo->setSeed(kSkirmishSeed);
	// The starting cash stays GameInfo::reset's TheGlobalData->m_defaultStartingCash
	// (GameData.ini's DefaultStartingCash): Generals' multiplayer.ini has no
	// default MultiplayerStartingMoneyChoice, Zero Hour's default is the same 10000.
	TheSkirmishGameInfo->setMap(map);
	TheSkirmishGameInfo->setMapCRC(md->m_CRC);
	TheSkirmishGameInfo->setMapSize(md->m_filesize);
	std::printf("skirmish: %s (%s, %d players), seed %d\n", map.str(), md->m_isMultiplayer ? "multiplayer" : "solo",
		md->m_numPlayers, kSkirmishSeed);

	// reallyDoStart
	TheWritableGlobalData->m_mapName = TheSkirmishGameInfo->getMap();
	TheSkirmishGameInfo->startGame(0);
	InitRandom(TheSkirmishGameInfo->getSeed());
	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_NEW_GAME);
	msg->appendIntegerArgument(GAME_SKIRMISH);
	msg->appendIntegerArgument(DIFFICULTY_NORMAL);
	msg->appendIntegerArgument(0);
	msg->appendIntegerArgument(TheGlobalData->m_framesPerSecondLimit);
	return true;
}

// The skirmish after its frames.
int checkSkirmish()
{
	int failures = 0;
	auto check = [&failures](bool ok, const char *what) {
		std::printf("skirmish: %s %s\n", ok ? "ok  " : "FAIL", what);
		if (!ok)
			++failures;
	};
	check(TheGameLogic->isInGame() && TheGameLogic->getGameMode() == GAME_SKIRMISH, "GameLogic is in a skirmish");
	int objects = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		++objects;
	std::printf("skirmish: frame %u, %d objects, logic CRC 0x%08X\n", TheGameLogic->getFrame(), objects,
		TheGameLogic->getCRC(CRC_RECALC));
	int players = 0;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer(i);
		if (!p->isPlayableSide())
			continue;
		++players;
		int owned = 0;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			owned += obj->getControllingPlayer() == p;
		std::printf("skirmish: player %ls (%s): %d objects, $%u\n", p->getPlayerDisplayName().str(),
			p->getPlayerTemplate() ? p->getPlayerTemplate()->getName().str() : "?", owned, p->getMoney()->countMoney());
	}
	check(players == 2, "two playable players");
	check(objects > 0, "the map's objects were spawned");
	return failures;
}

// ReplaySimulation::simulateReplaysInThisProcess for one file, printing the CRCs.
int playReplay(const AsciiString &file)
{
	std::printf("replay: %s\n", file.str());
	if (!TheRecorder->simulateReplay(file))
	{
		std::printf("replay: FAIL: cannot open the replay\n");
		return 1;
	}
	const UnsignedInt frames = TheRecorder->getPlaybackFrameCount();
	int crcs = 0;
	while (TheRecorder->isPlaybackInProgress())
	{
		TheGameLogic->UPDATE();
		if (TheGameLogic->getFrame() > 0 && (TheGameLogic->getFrame() - 1) % REPLAY_CRC_INTERVAL == 0)
		{
			++crcs;
			std::printf("crc: frame %u 0x%08X\n", TheGameLogic->getFrame() - 1, TheGameLogic->getCRC(CRC_CACHED));
		}
		if (TheRecorder->sawCRCMismatch())
			break;
	}
	const Bool mismatch = TheRecorder->sawCRCMismatch();
	std::printf("replay: played %u of %u frames, %d logic CRCs computed, %s\n", TheGameLogic->getFrame(), frames, crcs,
		mismatch ? "CRC MISMATCH" : "no CRC mismatch");
	return mismatch || TheGameLogic->getFrame() + 1 < frames ? 1 : 0;
}

// The driver never deletes a directory it did not create. --root names a parent:
// each run gets a fresh directory below it (run-XXXXXX), which holds the user
// data (HOME) and, for retail runs, the install overlay the engine runs in.
namespace fs = std::filesystem;

// The canonical form of a path that may not exist yet, without a trailing separator.
fs::path canonicalOf(const fs::path &p)
{
	std::error_code ec;
	fs::path c = fs::weakly_canonical(fs::absolute(p), ec);
	if (ec)
		c = fs::absolute(p).lexically_normal();
	if (!c.has_filename() && c.has_parent_path() && c != c.root_path())
		c = c.parent_path();
	return c;
}

// Whether a is b or lies below it (whole path components).
bool pathWithin(const fs::path &a, const fs::path &b)
{
	auto ai = a.begin();
	for (auto bi = b.begin(); bi != b.end(); ++bi, ++ai)
		if (ai == a.end() || *ai != *bi)
			return false;
	return true;
}

fs::path makeRunDirectory(const fs::path &parent)
{
	std::error_code ec;
	fs::create_directories(parent, ec);
	std::string pattern = (parent / "run-XXXXXX").string();
	if (mkdtemp(&pattern[0]) == nullptr)
		return fs::path();
	return fs::path(pattern);
}

// A copy-on-write clone of a file (no data copied), where the file system has them.
bool cloneFile(const fs::path &from, const fs::path &to)
{
#if defined(__linux__) && defined(FICLONE)
	const int in = open(from.c_str(), O_RDONLY);
	if (in < 0)
		return false;
	const int out = open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
	bool ok = out >= 0 && ioctl(out, FICLONE, in) == 0;
	if (out >= 0)
		close(out);
	close(in);
	if (!ok && out >= 0)
		unlink(to.c_str());
	return ok;
#elif defined(__APPLE__)
	return clonefile(from.c_str(), to.c_str(), 0) == 0;
#else
	(void)from;
	(void)to;
	return false;
#endif
}

// The install as the engine's working directory without the engine being able to
// write into it (the engine writes some files to its working directory with plain
// stdio, -logAssets's PreloadedAssets.txt for one): real directories, and each
// file a copy-on-write clone, else a copy; only archives and videos (BIG and BIK,
// which nothing opens for writing) may be symbolic links to the install when the
// file system cannot clone, to keep the overlay small. New files land in the overlay.
bool makeInstallOverlay(const fs::path &install, const fs::path &overlay, int &clones, int &copies, int &links)
{
	std::error_code ec;
	clones = copies = links = 0;
	fs::create_directories(overlay, ec);
	for (fs::recursive_directory_iterator it(install, ec), end; !ec && it != end; it.increment(ec))
	{
		const fs::path rel = it->path().lexically_relative(install);
		const fs::path dest = overlay / rel;
		if (it->is_directory())
		{
			fs::create_directories(dest, ec);
			continue;
		}
		if (!it->is_regular_file())
			continue;
		if (cloneFile(it->path(), dest))
		{
			++clones;
			continue;
		}
		const std::string ext = it->path().extension().string();
		if (stricmp(ext.c_str(), ".big") == 0 || stricmp(ext.c_str(), ".bik") == 0)
		{
			fs::create_symlink(it->path(), dest, ec);
			++links;
		}
		else
		{
			fs::copy_file(it->path(), dest, ec);
			++copies;
		}
		if (ec)
			return false;
	}
	return !ec;
}

CriticalSection critSec1, critSec2, critSec3, critSec4;

} // namespace

int main(int argc, char **argv)
{
	// Line buffered: a crash in the exit-time destructors must not lose the report.
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	bool run = false;
	bool map = false;
	int frames = 0;
	std::string root;
	std::string data;
	std::string skirmish;
	std::string replay;
	std::vector<std::string> extra;
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--run") == 0)
			run = true;
		else if (std::strcmp(argv[i], "--map") == 0)
			map = true, extra.push_back(argv[i]);
		else if (std::strcmp(argv[i], "--retail") == 0)
			s_retail = true, extra.push_back(argv[i]);
		else if (std::strcmp(argv[i], "--data") == 0 && i + 1 < argc)
			data = argv[++i];
		else if (std::strcmp(argv[i], "--replay") == 0 && i + 1 < argc)
			replay = argv[i + 1], extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--skirmish") == 0 && i + 1 < argc)
			skirmish = argv[i + 1], extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
			frames = std::atoi(argv[i + 1]), extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--root") == 0 && i + 1 < argc)
			root = argv[++i];
		else if (run)
			continue; // game options, parsed by CommandLine
		else
			extra.push_back(argv[i]);
	}

	if (!run)
	{
		// Checked before anything is created: retail data is only read, so the
		// run's directory may neither lie inside the install nor contain it.
		const bool ownRoot = root.empty();
		const fs::path parent = ownRoot ? fs::temp_directory_path() : canonicalOf(root);
		fs::path install;
		if (!data.empty())
		{
			std::error_code ec;
			install = fs::canonical(data, ec);
			if (ec || !fs::is_directory(install))
			{
				std::printf("engine: FAIL: --data %s is not a directory\n", data.c_str());
				return 2;
			}
			if (pathWithin(parent, install) || pathWithin(install, parent))
			{
				std::printf("engine: FAIL: --root %s and --data %s overlap; refusing to run\n", parent.c_str(), install.c_str());
				return 2;
			}
		}
		const fs::path runDir = makeRunDirectory(parent);
		if (runDir.empty())
		{
			std::printf("engine: FAIL: cannot create a run directory in %s\n", parent.c_str());
			return 2;
		}
		std::printf("engine: run directory %s\n", runDir.c_str());
		int status;
		if (!install.empty())
		{
			const fs::path overlay = runDir / "install";
			int clones = 0, copies = 0, links = 0;
			if (!makeInstallOverlay(install, overlay, clones, copies, links))
			{
				std::printf("engine: FAIL: cannot mirror %s into %s\n", install.c_str(), overlay.c_str());
				status = 2;
			}
			else
			{
				std::printf("engine: install overlay: %d clone(s), %d copies, %d archive link(s)\n", clones, copies, links);
				const fs::path home = runDir / "home";
				fs::create_directories(home);
				extra.push_back("--retail");
				if (!skirmish.empty() || !replay.empty())
					extra.push_back("-noshellmap");
				status = launch(argv[0], overlay.string(), home.string(), extra);
			}
			// The overlay is the driver's own (remove_all does not follow its links).
			std::error_code ec;
			fs::remove_all(overlay, ec);
		}
		else
		{
			writeFixture(runDir);
			if (map)
				writeFile(runDir, "Maps/NativeTest/NativeTest.map", syntheticMap());
			status = launch(argv[0], runDir.string(), runDir.string(), extra);
		}
		if (ownRoot)
		{
			std::error_code ec;
			fs::remove_all(runDir, ec);
		}
		return status;
	}

	// WinMain: critical sections, the memory manager, the startup command line.
	TheAsciiStringCriticalSection = &critSec1;
	TheUnicodeStringCriticalSection = &critSec2;
	TheDmaCriticalSection = &critSec3;
	TheMemoryPoolCriticalSection = &critSec4;
	initMemoryManager();
	CommandLine::parseCommandLineForStartup();
	TheVersion = NEW Version;
	DebugSetCrashHandler(crashHandler);

	// GameMain: the frame pacer, CreateGameEngine (the headless engine), init.
	TheFramePacer = new FramePacer();
	TheGameEngine = CreateGameEngine();
	s_inInit = true;
	TheGameEngine->init();
	s_inInit = false;
	std::printf("engine: GameEngine::init returned (%d assertion(s))\n", s_assertions);
	if (map)
	{
		// What GameEngine::init does for "-file Maps\\NativeTest.map" (a debug-only
		// option, so release builds start the map here the same way): no shell
		// map or intro, the pending file, and a single player MSG_NEW_GAME that
		// the first frame's GameLogic::update turns into startNewGame.
		TheWritableGlobalData->m_shellMapOn = FALSE;
		TheWritableGlobalData->m_playIntro = FALSE;
		TheWritableGlobalData->m_pendingFile = "Maps\\NativeTest\\NativeTest.map";
		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
		msg->appendIntegerArgument(DIFFICULTY_NORMAL);
		msg->appendIntegerArgument(0);
		InitRandom(0);
	}
	reportSubsystems();
	const int subsystems = int(sizeof(kInitOrder) / sizeof(kInitOrder[0]));
	const int created = countCreated();
	if (s_retail)
		reportRetailData();
	int skirmishFailures = 0;
	if (!skirmish.empty() && !startSkirmish(AsciiString(skirmish.c_str())))
		++skirmishFailures;
	bool skirmishStarted = false;
	UnsignedInt skirmishEnded = 0; // the last logic frame, once the game has ended
	for (int frame = 0; frame < frames; ++frame)
	{
		const UnsignedInt logicFrame = TheGameLogic->getFrame();
		TheGameEngine->update();
		// The brutal AI may win: the game then ends (VictoryConditions) and the
		// client leaves it; the frames stop there.
		if (!skirmish.empty())
		{
			if (TheGameLogic->isInGame() && TheGameLogic->getGameMode() == GAME_SKIRMISH)
				skirmishStarted = true;
			else if (skirmishStarted)
			{
				skirmishEnded = logicFrame;
				std::printf("skirmish: the game ended after logic frame %u (GameEngine::update %d)\n", logicFrame, frame + 1);
				break;
			}
		}
		// The CRC GameLogic::update computed this frame (solo games: every
		// REPLAY_CRC_INTERVAL frames), as the replay records it.
		if (!skirmish.empty() && TheGameLogic->isInGame() && TheGameLogic->getFrame() > 0
			&& (TheGameLogic->getFrame() - 1) % REPLAY_CRC_INTERVAL == 0)
			std::printf("crc: frame %u 0x%08X\n", TheGameLogic->getFrame() - 1, TheGameLogic->getCRC(CRC_CACHED));
	}
	if (frames > 0)
		std::printf("engine: %d GameEngine::update frame(s) ran\n", frames);
	int replayFailures = 0;
	if (!replay.empty())
		replayFailures = playReplay(AsciiString(replay.c_str()));
	const int mapFailures = map ? checkMap() : 0;
	if (!skirmish.empty() && skirmishFailures == 0)
	{
		if (skirmishEnded == 0)
		{
			skirmishFailures = checkSkirmish();
			// Leave the game as the menus do, so the recorder finishes the replay
			// (its header gets the end time and frame count).
			TheMessageStream->appendMessage(GameMessage::MSG_CLEAR_GAME_DATA);
			TheGameEngine->update();
		}
		std::printf("skirmish: game cleared (%s), replay in %s\n", TheGameLogic->isInGame() ? "still in game" : "out of the game",
			TheRecorder->getReplayDir().str());
	}

	// GameMain and WinMain teardown.
	delete TheFramePacer;
	TheFramePacer = nullptr;
	delete TheGameEngine;
	TheGameEngine = nullptr;
	delete TheVersion;
	TheVersion = nullptr;
	DebugSetCrashHandler(nullptr);
	// WaterSettings[] is a static array whose strings the water INI filled: release
	// them while the allocator exists (their destructors run at exit, after
	// shutdownMemoryManager, and would free into a deleted allocator).
	for (Int i = 0; i < TIME_OF_DAY_COUNT; ++i)
		WaterSettings[i] = WaterSetting();
	shutdownMemoryManager();
	// WinMain clears the critical sections last: strings destroyed at exit (static
	// tables) must not lock these objects once they are gone.
	TheAsciiStringCriticalSection = nullptr;
	TheUnicodeStringCriticalSection = nullptr;
	TheDmaCriticalSection = nullptr;
	TheMemoryPoolCriticalSection = nullptr;
	std::printf("engine: shut down\n");

	// The verdict: every subsystem, and exactly the expected assertions.
	int failures = 0;
	if (created != subsystems)
	{
		std::printf("engine: FAIL: %d of %d subsystems created\n", created, subsystems);
		++failures;
	}
	if (replayFailures != 0)
	{
		std::printf("engine: FAIL: the replay did not play back cleanly\n");
		++failures;
	}
	if (skirmishFailures != 0)
	{
		std::printf("engine: FAIL: %d skirmish check(s)\n", skirmishFailures);
		++failures;
	}
	if (mapFailures != 0)
	{
		std::printf("engine: FAIL: %d map check(s)\n", mapFailures);
		++failures;
	}
	if (s_unexpectedAssertions != 0)
	{
		std::printf("engine: FAIL: %d unexpected assertion(s)\n", s_unexpectedAssertions);
		++failures;
	}
	for (const ExpectedAssertion &e : kExpectedAssertions)
	{
		if (s_retail)
			break;
		const int want = kAssertionsCompiled ? e.count + (map ? kGameStartAssertions : 0) : 0;
		if (e.seen != want)
		{
			std::printf("engine: FAIL: '%s' asserted %d time(s), expected %d\n", e.message, e.seen, want);
			++failures;
		}
	}
	if (s_nativeGapAssertions != 0)
		std::printf("engine: KNOWN GAP: %d assertion(s) from native gaps (projectile launch bones without W3D models); "
			"the simulation differs from the Windows client's there\n", s_nativeGapAssertions);
	if (failures != 0)
		return 1;
	std::printf("engine: PASS: %d of %d subsystems, %d expected assertion(s) (%s build)\n",
		created, subsystems, s_assertions, kAssertionsCompiled ? "assertion" : "release");
	return 0;
}
