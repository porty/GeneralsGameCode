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
	// TheFileSystem, TheNameKeyGenerator, TheLocalFileSystem, TheArchiveFileSystem.
	void initFileSystems();
	// GameEngine::init: TheWritableGlobalData from Data\INI\Default\GameData and
	// Data\INI\GameData, parseCustomDefinition, (RTS_DEBUG) GameDataDebug,
	// parseCommandLineForEngineInit and loadMods. The INI CRC is not computed:
	// XferCRC needs Xfer.cpp. Throws what the INI reader throws.
	void initGlobalData();
	// ~GameEngine order: reset, shutdownAll, then the non-subsystem singletons.
	void shutdownFileSystems();
	// WinMain: shutdownMemoryManager, then clear the critical sections.
	void shutdownMemory();

private:
	bool m_memory;
	bool m_engine;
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

} // namespace headless
