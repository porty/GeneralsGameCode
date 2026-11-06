#include "headless_startup.h"

#include "Common/ArchiveFileSystem.h"
#include "Common/AudioManagerDummy.h"
#include "Common/BIGFileSystem.h"
#include "Common/CommandLine.h"
#include "Common/CriticalSection.h"
#include "Common/FileSystem.h"
#include "Common/FunctionLexicon.h"
#include "Common/GameMemory.h"
#include "Common/GameLOD.h"
#include "Common/GlobalData.h"
#include "Common/INI.h"
#include "Common/LocalFileSystem.h"
#include "Common/MessageStream.h"
#include "Common/ModuleFactory.h"
#include "Common/MultiplayerSettings.h"
#include "Common/NameKeyGenerator.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/RandomValue.h"
#include "Common/Science.h"
#include "Common/SubsystemInterface.h"
#include "Common/Team.h"
#include "Common/TerrainTypes.h"
#include "Common/Upgrade.h"
#include "Common/XferCRC.h"
#include "GameClient/GameText.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/Snow.h"
#include "GameClient/TerrainRoads.h"
#include "GameLogic/RankInfo.h"
#include "GameLogic/SidesList.h"
#include "GameClient/Water.h"
#include "StdDevice/Common/StdLocalFileSystem.h"

#include "Utility/executable_path.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sys/wait.h>
#include <unistd.h>

namespace headless {

// WinMain: "Necessary to allow memory managers and such to have useful critical sections".
static CriticalSection critSec1, critSec2, critSec3, critSec4;

Startup::Startup() : m_memory(false), m_engine(false), m_xferCRC(nullptr)
{
}

Startup::~Startup()
{
	shutdownFileSystems();
	shutdownMemory();
}

void Startup::initMemory()
{
	TheAsciiStringCriticalSection = &critSec1;
	TheUnicodeStringCriticalSection = &critSec2;
	TheDmaCriticalSection = &critSec3;
	TheMemoryPoolCriticalSection = &critSec4;

	initMemoryManager();
	m_memory = true;
}

void Startup::parseCommandLineForStartup(int argc, char **argv)
{
	DEBUG_ASSERTCRASH(m_memory, ("initMemory must run first"));
	// Keep a private copy: the engine keeps argv for later parsing phases.
	m_arguments.assign(argv, argv + argc);
	m_argv.clear();
	for (size_t i = 0; i < m_arguments.size(); ++i)
		m_argv.push_back(&m_arguments[i][0]);
	m_argv.push_back(nullptr);
	CommandLine::setProcessArguments(argc, &m_argv[0]);
	CommandLine::parseCommandLineForStartup();
}

void Startup::initFileSystems()
{
	DEBUG_ASSERTCRASH(m_memory, ("initMemory must run first"));

	TheSubsystemList = MSGNEW("GameEngineSubsystem") SubsystemInterfaceList;

	// (The engine adds itself to the list here; this helper creates no GameEngine.)
	InitRandom();

	// GameEngine::createFileSystem
	TheFileSystem = MSGNEW("GameEngineSubsystem") FileSystem;

	// not part of the subsystem list, because it should normally never be reset!
	TheNameKeyGenerator = MSGNEW("GameEngineSubsystem") NameKeyGenerator;
	TheNameKeyGenerator->init();

	// not part of the subsystem list, because it should normally never be reset!
	TheCommandList = MSGNEW("GameEngineSubsystem") CommandList;
	TheCommandList->init();

	m_xferCRC = new XferCRC;
	m_xferCRC->open("lightCRC");

	// The native device factories (Win32GameEngine uses Win32LocalFileSystem).
	TheLocalFileSystem = MSGNEW("GameEngineSubsystem") StdLocalFileSystem;
	TheSubsystemList->initSubsystem(TheLocalFileSystem, "TheLocalFileSystem");
	// this MUST come after TheLocalFileSystem creation
	TheArchiveFileSystem = MSGNEW("GameEngineSubsystem") BIGFileSystem;
	TheSubsystemList->initSubsystem(TheArchiveFileSystem, "TheArchiveFileSystem");

	m_engine = true;
}

void Startup::initGlobalData()
{
	DEBUG_ASSERTCRASH(m_engine, ("initFileSystems must run first"));
	DEBUG_ASSERTCRASH(TheWritableGlobalData, ("TheWritableGlobalData expected to be created"));
	TheSubsystemList->initSubsystem(TheWritableGlobalData, "Data\\INI\\Default\\GameData",
		"Data\\INI\\GameData", m_xferCRC, "TheWritableGlobalData");
	TheWritableGlobalData->parseCustomDefinition();

#if defined(RTS_DEBUG)
	// If we're in Debug, load the Debug settings as well.
	INI ini;
	ini.loadFileDirectory("Data\\INI\\GameDataDebug", INI_LOAD_OVERWRITE, nullptr);
#endif

	// special-case: parse command-line parameters after loading global data
	CommandLine::parseCommandLineForEngineInit();

	TheArchiveFileSystem->loadMods();
}

void Startup::initGameLOD()
{
	DEBUG_ASSERTCRASH(m_engine, ("initFileSystems must run first"));
	// doesn't require resets so just create a single instance here.
	TheGameLODManager = MSGNEW("GameEngineSubsystem") GameLODManager;
	TheGameLODManager->init();
}

void Startup::initWaterWeather()
{
	DEBUG_ASSERTCRASH(m_xferCRC != nullptr, ("initFileSystems must run first"));
	// read the water settings from INI (must do prior to initing GameClient, apparently)
	INI ini;
	ini.loadFileDirectory( "Data\\INI\\Default\\Water", INI_LOAD_OVERWRITE, m_xferCRC );
	ini.loadFileDirectory( "Data\\INI\\Water", INI_LOAD_OVERWRITE, m_xferCRC );
	ini.loadFileDirectory( "Data\\INI\\Default\\Weather", INI_LOAD_OVERWRITE, m_xferCRC );
	ini.loadFileDirectory( "Data\\INI\\Weather", INI_LOAD_OVERWRITE, m_xferCRC );
}

void Startup::initGameText()
{
	DEBUG_ASSERTCRASH(m_engine, ("initFileSystems must run first"));
	TheGameText = CreateGameTextInterface();
	TheSubsystemList->initSubsystem(TheGameText, "TheGameText");
}

void Startup::initScienceStore()
{
	DEBUG_ASSERTCRASH(m_xferCRC != nullptr, ("initFileSystems must run first"));
	TheScienceStore = MSGNEW("GameEngineSubsystem") ScienceStore();
	TheSubsystemList->initSubsystem(TheScienceStore, "Data\\INI\\Default\\Science", "Data\\INI\\Science",
		m_xferCRC, "TheScienceStore");
}

void Startup::initMultiplayerTerrainRoads()
{
	DEBUG_ASSERTCRASH(m_xferCRC != nullptr, ("initFileSystems must run first"));
	TheMultiplayerSettings = MSGNEW("GameEngineSubsystem") MultiplayerSettings();
	TheSubsystemList->initSubsystem(TheMultiplayerSettings, "Data\\INI\\Default\\Multiplayer",
		"Data\\INI\\Multiplayer", m_xferCRC, "TheMultiplayerSettings");
	TheTerrainTypes = MSGNEW("GameEngineSubsystem") TerrainTypeCollection();
	TheSubsystemList->initSubsystem(TheTerrainTypes, "Data\\INI\\Default\\Terrain", "Data\\INI\\Terrain",
		m_xferCRC, "TheTerrainTypes");
	TheTerrainRoads = MSGNEW("GameEngineSubsystem") TerrainRoadCollection();
	TheSubsystemList->initSubsystem(TheTerrainRoads, "Data\\INI\\Default\\Roads", "Data\\INI\\Roads",
		m_xferCRC, "TheTerrainRoads");
}

void Startup::initGlobalLanguage()
{
	DEBUG_ASSERTCRASH(m_engine, ("initFileSystems must run first"));
	TheGlobalLanguageData = MSGNEW("GameEngineSubsystem") GlobalLanguage;
	TheSubsystemList->initSubsystem(TheGlobalLanguageData, "TheGlobalLanguageData"); // must be before the game text
	TheGlobalLanguageData->parseCustomDefinition();
}

void Startup::initAudio()
{
	DEBUG_ASSERTCRASH(m_engine, ("initFileSystems must run first"));
	// Win32GameEngine::createAudioManager(dummy): the native engine has no device manager.
	TheAudio = MSGNEW("GameEngineSubsystem") AudioManagerDummy;
	TheSubsystemList->initSubsystem(TheAudio, "TheAudio");

#if RTS_ZEROHOUR && RETAIL_COMPATIBLE_CRC
	TheNameKeyGenerator->syncNameKeyID();
#endif
}

void Startup::initFunctionLexiconAndModuleFactory()
{
	DEBUG_ASSERTCRASH(m_engine, ("initFileSystems must run first"));
	// Win32GameEngine::createFunctionLexicon is the W3D lexicon (its draw tables);
	// the headless engine has no device, so the engine's own.
	TheFunctionLexicon = MSGNEW("GameEngineSubsystem") FunctionLexicon;
	TheSubsystemList->initSubsystem(TheFunctionLexicon, "TheFunctionLexicon");
	TheModuleFactory = MSGNEW("GameEngineSubsystem") ModuleFactory;
	TheSubsystemList->initSubsystem(TheModuleFactory, "TheModuleFactory");
}

void Startup::initMessageStream()
{
	DEBUG_ASSERTCRASH(m_engine, ("initFileSystems must run first"));
	TheMessageStream = MSGNEW("GameEngineSubsystem") MessageStream;
	TheSubsystemList->initSubsystem(TheMessageStream, "TheMessageStream");
}

void Startup::initSidesList()
{
	DEBUG_ASSERTCRASH(m_engine, ("initFileSystems must run first"));
	TheSidesList = MSGNEW("GameEngineSubsystem") SidesList();
	TheSubsystemList->initSubsystem(TheSidesList, "TheSidesList");
}

void Startup::initRankAndPlayerTemplates()
{
	DEBUG_ASSERTCRASH(m_xferCRC != nullptr, ("initFileSystems must run first"));
	TheRankInfoStore = MSGNEW("GameEngineSubsystem") RankInfoStore();
	TheSubsystemList->initSubsystem(TheRankInfoStore, nullptr, "Data\\INI\\Rank", m_xferCRC, "TheRankInfoStore");
	ThePlayerTemplateStore = MSGNEW("GameEngineSubsystem") PlayerTemplateStore();
	TheSubsystemList->initSubsystem(ThePlayerTemplateStore, "Data\\INI\\Default\\PlayerTemplate",
		"Data\\INI\\PlayerTemplate", m_xferCRC, "ThePlayerTemplateStore");
}

void Startup::initUpgradeCenter()
{
	DEBUG_ASSERTCRASH(m_xferCRC != nullptr, ("initFileSystems must run first"));
	TheUpgradeCenter = MSGNEW("GameEngineSubsystem") UpgradeCenter;
	TheSubsystemList->initSubsystem(TheUpgradeCenter, "Data\\INI\\Default\\Upgrade", "Data\\INI\\Upgrade",
		m_xferCRC, "TheUpgradeCenter");
}

void Startup::initTeamsAndPlayers()
{
	DEBUG_ASSERTCRASH(ThePlayerTemplateStore != nullptr, ("initRankAndPlayerTemplates must run first"));
	TheTeamFactory = MSGNEW("GameEngineSubsystem") TeamFactory();
	TheSubsystemList->initSubsystem(TheTeamFactory, "TheTeamFactory");
	ThePlayerList = MSGNEW("GameEngineSubsystem") PlayerList();
	TheSubsystemList->initSubsystem(ThePlayerList, "ThePlayerList");
}

void Startup::applyAudioOptions()
{
	DEBUG_ASSERTCRASH(TheAudio != nullptr, ("initAudio must run first"));
	TheAudio->setOn(TheGlobalData->m_audioOn && TheGlobalData->m_musicOn, AudioAffect_Music);
	TheAudio->setOn(TheGlobalData->m_audioOn && TheGlobalData->m_soundsOn, AudioAffect_Sound);
	TheAudio->setOn(TheGlobalData->m_audioOn && TheGlobalData->m_sounds3DOn, AudioAffect_Sound3D);
	TheAudio->setOn(TheGlobalData->m_audioOn && TheGlobalData->m_speechOn, AudioAffect_Speech);
}

UnsignedInt Startup::finishINICRC()
{
	DEBUG_ASSERTCRASH(m_xferCRC != nullptr, ("initFileSystems must run first"));
	m_xferCRC->close();
	TheWritableGlobalData->m_iniCRC = m_xferCRC->getCRC();
	DEBUG_LOG(("INI CRC is 0x%8.8X", TheGlobalData->m_iniCRC));
	return TheGlobalData->m_iniCRC;
}

void Startup::shutdownFileSystems()
{
	// GameEngine::init's XferCRC is a local of init.
	delete m_xferCRC;
	m_xferCRC = nullptr;
	if (m_engine)
	{
		// ~GameEngine: reset, shutdownAll (reverse order), then the singletons
		// that are not on the subsystem list.
		TheSubsystemList->resetAll();
		TheSubsystemList->shutdownAll();
		delete TheSubsystemList;
		TheSubsystemList = nullptr;
		TheArchiveFileSystem = nullptr;
		TheLocalFileSystem = nullptr;
		TheGameText = nullptr;
		TheScienceStore = nullptr;
		TheMultiplayerSettings = nullptr;
		TheTerrainTypes = nullptr;
		TheTerrainRoads = nullptr;
		TheGlobalLanguageData = nullptr;
		TheAudio = nullptr;
		TheRankInfoStore = nullptr;
		ThePlayerTemplateStore = nullptr;
		TheUpgradeCenter = nullptr;

		// The settings the water and weather INI create; the W3D water renderer and
		// the client's SnowManager delete them in production.
		deleteInstance((WaterTransparencySetting*)TheWaterTransparency.getNonOverloadedPointer());
		TheWaterTransparency = nullptr;
		deleteInstance((WeatherSetting*)TheWeatherSetting.getNonOverloadedPointer());
		TheWeatherSetting = nullptr;
		// WaterSettings[] is a static array: release its strings while the
		// allocator exists (its destructors run at exit, after shutdownMemory).
		for (Int i = 0; i < TIME_OF_DAY_COUNT; ++i)
			WaterSettings[i] = WaterSetting();

		delete TheCommandList;
		TheCommandList = nullptr;

		delete TheNameKeyGenerator;
		TheNameKeyGenerator = nullptr;

		delete TheFileSystem;
		TheFileSystem = nullptr;

		delete TheGameLODManager;
		TheGameLODManager = nullptr;
		m_engine = false;
	}
	// The subsystem list owns TheWritableGlobalData once initGlobalData added it;
	// before that (or if its INI load threw) the startup parse's instance is ours.
	delete TheWritableGlobalData;
	TheWritableGlobalData = nullptr;
}

void Startup::shutdownMemory()
{
	DEBUG_ASSERTCRASH(!m_engine, ("shutdownFileSystems must run first"));
	if (m_memory)
	{
		// The argument copies were allocated by the engine allocator, which a full
		// (not pre-main) initialization shuts down here; release them first.
		CommandLine::setProcessArguments(0, nullptr);
		std::vector<std::string>().swap(m_arguments);
		std::vector<char *>().swap(m_argv);
		shutdownMemoryManager();
		// WinMain clears all four: strings destroyed at exit must not lock these
		// objects once they are gone.
		TheAsciiStringCriticalSection = nullptr;
		TheUnicodeStringCriticalSection = nullptr;
		TheDmaCriticalSection = nullptr;
		TheMemoryPoolCriticalSection = nullptr;
		m_memory = false;
	}
}

//-----------------------------------------------------------------------------

Fixture::Fixture(const char *tag)
{
	namespace fs = std::filesystem;
	std::error_code ec;
	m_previous = fs::current_path(ec).string();
	std::string pattern = (fs::temp_directory_path(ec) / (std::string("rts_") + tag + "_XXXXXX")).string();
	if (char *made = mkdtemp(&pattern[0]))
		m_root = made;
	if (m_root.empty() || (fs::current_path(m_root, ec), ec))
	{
		std::fprintf(stderr, "headless::Fixture: cannot create scratch root for %s\n", tag);
		std::abort();
	}
}

Fixture::~Fixture()
{
	std::error_code ec;
	std::filesystem::current_path(m_previous, ec);
	std::filesystem::remove_all(m_root, ec);
}

void Fixture::writeFile(const std::string &relativePath, const std::string &data) const
{
	const std::filesystem::path path = std::filesystem::path(m_root) / relativePath;
	std::error_code ec;
	std::filesystem::create_directories(path.parent_path(), ec);
	FILE *fp = std::fopen(path.string().c_str(), "wb");
	if (fp == nullptr || std::fwrite(data.data(), 1, data.size(), fp) != data.size())
	{
		std::fprintf(stderr, "headless::Fixture: cannot write %s\n", path.string().c_str());
		std::abort();
	}
	std::fclose(fp);
}

static void appendBigEndian32(std::string &out, uint32_t value)
{
	out.push_back(char(value >> 24));
	out.push_back(char(value >> 16));
	out.push_back(char(value >> 8));
	out.push_back(char(value));
}

void Fixture::writeBig(const std::string &relativePath,
	const std::vector<std::pair<std::string, std::string> > &entries) const
{
	// Layout read by BIGFileSystem::openArchiveFile: 16 byte header, then per
	// entry {offset, size} big endian and a NUL terminated path, then the data.
	uint32_t directorySize = 0;
	for (size_t i = 0; i < entries.size(); ++i)
		directorySize += 8 + uint32_t(entries[i].first.size()) + 1;
	const uint32_t firstData = 16 + directorySize;

	std::string directory, data;
	for (size_t i = 0; i < entries.size(); ++i)
	{
		appendBigEndian32(directory, firstData + uint32_t(data.size()));
		appendBigEndian32(directory, uint32_t(entries[i].second.size()));
		directory += entries[i].first;
		directory.push_back('\0');
		data += entries[i].second;
	}

	const uint32_t total = firstData + uint32_t(data.size());
	std::string big("BIGF");
	for (int shift = 0; shift < 32; shift += 8) // archive size is little endian
		big.push_back(char(total >> shift));
	appendBigEndian32(big, uint32_t(entries.size()));
	appendBigEndian32(big, firstData);
	writeFile(relativePath, big + directory + data);
}

//-----------------------------------------------------------------------------

int runSelf(const std::vector<std::string> &args,
	const std::vector<std::pair<std::string, std::string> > &environment)
{
	// No fixed path limit: grow the buffer until the path fits.
	std::vector<char> path(4096);
	while (!getExecutablePath(&path[0], path.size()))
	{
		if (path.size() >= (1u << 20))
			return -1;
		path.resize(path.size() * 2);
	}
	const char *self = &path[0];
	// Prepared before fork: the child only sets the environment and execs.
	std::vector<std::string> arguments(1, std::string(self));
	arguments.insert(arguments.end(), args.begin(), args.end());
	std::vector<char *> argv;
	for (size_t i = 0; i < arguments.size(); ++i)
		argv.push_back(&arguments[i][0]);
	argv.push_back(nullptr);

	std::fflush(nullptr);
	const pid_t child = fork();
	if (child < 0)
		return -1;
	if (child == 0)
	{
		for (size_t i = 0; i < environment.size(); ++i)
			setenv(environment[i].first.c_str(), environment[i].second.c_str(), 1);
		execv(self, &argv[0]);
		_exit(127);
	}
	int status = 0;
	if (waitpid(child, &status, 0) != child || !WIFEXITED(status))
		return -1;
	return WEXITSTATUS(status);
}

} // namespace headless
