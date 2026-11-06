#pragma once
// Native headless startup sequence: the parts of WinMain and GameEngine::init that
// the native closure supports today, in their production order, plus the reverse
// teardown from ~GameEngine and WinMain. It owns no replacement subsystems: every
// object it creates is a production class. See docs/headless-milestone.md.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include <string>
#include <utility>
#include <vector>

class XferCRC;

namespace headless {

// One startup/shutdown cycle. Steps must be called in declaration order; the
// destructor runs whatever shutdown is still pending.
class Startup
{
public:
	Startup();
	~Startup();

	// WinMain: critical sections, then initMemoryManager (production pool tables).
	void initMemory();
	// WinMain: CommandLine::parseCommandLineForStartup over these arguments
	// (argv[0] is the executable). Creates TheWritableGlobalData and applies the
	// working directory (-setCwd/-useCwd, otherwise the executable's directory).
	void parseCommandLineForStartup(int argc, char **argv);
	// GameEngine::init up to the archive file system: TheSubsystemList,
	// InitRandom (seeded from the time), TheFileSystem, TheNameKeyGenerator,
	// TheCommandList, the INI CRC (XferCRC "lightCRC"),
	// TheLocalFileSystem, TheArchiveFileSystem.
	void initFileSystems();
	// GameEngine::init: TheWritableGlobalData from Data\INI\Default\GameData and
	// Data\INI\GameData (both into the INI CRC), parseCustomDefinition,
	// (RTS_DEBUG) GameDataDebug (not in the CRC), parseCommandLineForEngineInit and
	// loadMods. Throws what the INI reader throws.
	void initGlobalData();
	// GameEngine::init: TheGameLODManager (Data\INI\GameLOD and GameLODPresets,
	// both required, then the static detail from the user's Options.ini). The
	// executable's INI block table must list the GameLOD blocks.
	void initGameLOD();
	// GameEngine::init after the LOD manager, in order (each requires the steps
	// above): Data\INI\[Default\]Water and Weather into the INI CRC; TheGameText
	// (data\<language>\Generals.csf, or data\Generals.str); TheScienceStore
	// (Default\Science, Science, into the INI CRC); TheMultiplayerSettings,
	// TheTerrainTypes and TheTerrainRoads (Default\ and plain Multiplayer, Terrain
	// and Roads, into the INI CRC); TheGlobalLanguageData
	// (Data\<language>\Language, then parseCustomDefinition). The block table
	// must list WaterSet, WaterTransparency, Weather, Science, the Multiplayer*,
	// Terrain, Road and Bridge blocks and Language.
	void initWaterWeather();
	void initGameText();
	void initScienceStore();
	void initMultiplayerTerrainRoads();
	void initGlobalLanguage();
	// GameEngine::init's TheAudio: createAudioManager(headless) is the device-free
	// AudioManagerDummy natively (Windows: MilesAudioManagerDummy). AudioManager::init
	// loads AudioSettings, [Default\]Music, SoundEffects, Speech, Voice and MiscAudio
	// (not CRC'd). Then, with RETAIL_COMPATIBLE_CRC, syncNameKeyID as production does.
	void initAudio();
	// GameEngine::init after TheAudio: TheFunctionLexicon and TheModuleFactory,
	// the production lookup and factory with the engine's registries
	// (FunctionLexiconTables.cpp, ModuleFactory::init).
	void initFunctionLexiconAndModuleFactory();
	// GameEngine::init after TheModuleFactory: TheMessageStream (createMessageStream:
	// the engine's stream; translators are attached by the client), then
	// TheSidesList, the map's side and team lists (empty until a map loads).
	// TheCaveSystem is not created by this helper (native_headless_engine runs it).
	void initMessageStream();
	void initSidesList();
	// GameEngine::init after TheCaveSystem: TheRankInfoStore (Data\INI\Rank) and
	// ThePlayerTemplateStore ([Default\]PlayerTemplate), both into the INI CRC.
	void initRankAndPlayerTemplates();
	// GameEngine::init's TheUpgradeCenter ([Default\]Upgrade, into the INI CRC).
	// Production loads the particle system, FX, weapon, OCL, locomotor, special
	// power, damage FX, armor and object stores before it; this helper does not
	// (native_headless_engine runs them), so the INI CRC here covers the files it
	// loads, in production order.
	void initUpgradeCenter();
	// GameEngine::init after TheGameClient, TheAI and TheGameLogic (not created
	// here): TheTeamFactory, then (after TheCrateSystem) ThePlayerList, whose
	// constructor creates every player slot and makes the neutral player local.
	void initTeamsAndPlayers();
	// End of GameEngine::init: TheAudio on/off from GlobalData's audio options.
	void applyAudioOptions();
	// The INI CRC that INI loads after initFileSystems feed, as GameEngine::init
	// passes its XferCRC to the CRC'd subsystems and INI files.
	XferCRC *iniCRC() const { return m_xferCRC; }
	// End of GameEngine::init: close the INI CRC and store it in
	// TheWritableGlobalData->m_iniCRC. Returns the value.
	UnsignedInt finishINICRC();
	// ~GameEngine order: reset, shutdownAll, then the non-subsystem singletons.
	void shutdownFileSystems();
	// WinMain: shutdownMemoryManager, then clear the critical sections.
	void shutdownMemory();

private:
	bool m_memory;
	bool m_engine;
	XferCRC *m_xferCRC;
	std::vector<std::string> m_arguments;
	std::vector<char *> m_argv;
};

// A scratch directory that becomes the working directory, as the game's install
// root does. Restores the previous working directory and deletes the tree.
class Fixture
{
public:
	explicit Fixture(const char *tag);
	~Fixture();

	const std::string &root() const { return m_root; }
	void writeFile(const std::string &relativePath, const std::string &data) const;
	// Writes a BIG archive ("BIGF") holding the given (archive path, contents) entries.
	void writeBig(const std::string &relativePath,
		const std::vector<std::pair<std::string, std::string> > &entries) const;

private:
	std::string m_root;
	std::string m_previous;
};

// Runs this executable again with the given arguments (argv[1..]) and extra
// environment variables, and returns its exit status (-1 if it could not run or
// did not exit). The engine reads the command line and environment when the
// process starts (GameDebugInit can run before main), so a harness that needs
// different ones prepares them and starts a new process, as a launcher would.
int runSelf(const std::vector<std::string> &args,
	const std::vector<std::pair<std::string, std::string> > &environment);

} // namespace headless
