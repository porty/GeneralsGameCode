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
//   native_headless_engine --run [game options]
//       the prepared process (the engine reads its command line at startup).
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Reference/xfer_crc_inputs.h"

#include "Common/ActionManager.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/BuildAssistant.h"
#include "Common/CommandLine.h"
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
#include "GameLogic/ObjectCreationList.h"
#include "GameLogic/RankInfo.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/VictoryConditions.h"
#include "GameLogic/Weapon.h"
#include "GameNetwork/GameSpy/GameResultsThread.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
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
	// so a Windows -headless run asserts here the same 6 times. Not caused by
	// the synthetic data or the native port.
	{ "setControlCommand: Window is not a button", 6, 0 },
};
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
	std::filesystem::remove_all(root);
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
	for (const char *name : { "Default/FXList", "FXList", "Weapon", "Default/ObjectCreationList",
		"ObjectCreationList", "Locomotor", "Default/SpecialPower", "SpecialPower", "DamageFX", "Armor",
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
	// The thing factory needs one object: ThingFactory::reset (the end of init)
	// reads the first template's ID, as retail data always has templates.
	writeFile(root, "Data/INI/Object.ini", "Object NativeTestObject\r\nEnd\r\n");
}

int launch(const char *self, const std::string &root, const std::vector<std::string> &extra)
{
	std::vector<std::string> args = { self, "--run", "-headless", "-setCwd", root };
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

CriticalSection critSec1, critSec2, critSec3, critSec4;

} // namespace

int main(int argc, char **argv)
{
	bool run = false;
	int frames = 0;
	std::string root;
	std::vector<std::string> extra;
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--run") == 0)
			run = true;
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
		if (root.empty())
			root = (std::filesystem::temp_directory_path() / "native_headless_engine").string();
		writeFixture(root);
		return launch(argv[0], std::filesystem::absolute(root).string(), extra);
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
	reportSubsystems();
	const int subsystems = int(sizeof(kInitOrder) / sizeof(kInitOrder[0]));
	const int created = countCreated();
	for (int frame = 0; frame < frames; ++frame)
		TheGameEngine->update();
	if (frames > 0)
		std::printf("engine: %d GameEngine::update frame(s) ran\n", frames);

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
	if (s_unexpectedAssertions != 0)
	{
		std::printf("engine: FAIL: %d unexpected assertion(s)\n", s_unexpectedAssertions);
		++failures;
	}
	for (const ExpectedAssertion &e : kExpectedAssertions)
	{
		const int want = kAssertionsCompiled ? e.count : 0;
		if (e.seen != want)
		{
			std::printf("engine: FAIL: '%s' asserted %d time(s), expected %d\n", e.message, e.seen, want);
			++failures;
		}
	}
	if (failures != 0)
		return 1;
	std::printf("engine: PASS: %d of %d subsystems, %d expected assertion(s) (%s build)\n",
		created, subsystems, s_assertions, kAssertionsCompiled ? "assertion" : "release");
	return 0;
}
