// Native headless Zero Hour entry point (milestone driver, not a playable game).
//
// Runs WinMain's allocator setup and GameEngine::init in production order for
// the subsystems the native closure supports, then tears down in ~GameEngine and
// WinMain order. Every step that is not ported yet is reported, not faked.
//
//   native_headless_main [--root DIR]   start in DIR (default: working directory),
//                                       exit 0 when Zero Hour INI data resolves
//   native_headless_main --selftest     start over a synthetic BIG/loose fixture
#include "Headless/headless_startup.h"

#include "Common/FileSystem.h"
#include "Common/file.h"
#include "debug/debug.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unistd.h>

namespace {

const char kGameDataPath[] = "Data\\INI\\Default\\GameData.ini";
const char kGameData[] = "GameData\r\n  Gravity = -1.0\r\nEnd\r\n";

int s_step = 0;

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

bool selfTestChecks()
{
	File *file = TheFileSystem->openFile(kGameDataPath, File::READ | File::BINARY);
	if (file == nullptr)
		return false;
	char *data = file->readEntireAndClose();
	const bool same = data != nullptr && std::strncmp(data, kGameData, sizeof(kGameData) - 1) == 0;
	delete[] data;
	return same && countIniFiles() == 2;
}

int usage(const char *argv0)
{
	std::fprintf(stderr, "usage: %s [--selftest | --root DIR]\n", argv0);
	return 2;
}

} // namespace

int main(int argc, char **argv)
{
	bool selftest = false;
	const char *root = nullptr;
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--selftest") == 0)
			selftest = true;
		else if (std::strcmp(argv[i], "--root") == 0 && i + 1 < argc)
			root = argv[++i];
		else
			return usage(argv[0]);
	}
	if (selftest && root != nullptr)
		return usage(argv[0]);
	if (root != nullptr && chdir(root) != 0)
	{
		std::fprintf(stderr, "cannot enter %s\n", root);
		return 2;
	}

	// WinMain
	Debug::Initialize();
	step("WinMain: Debug::Initialize", "ok");

	headless::Startup startup;
	startup.initMemory();
	step("WinMain: critical sections, initMemoryManager", "ok");
	step("WinMain: CommandLine::parseCommandLineForStartup", "not ported (GlobalData, INI)");
	step("WinMain: window, minidump, client instance", "skipped (headless)");
	step("WinMain: TheVersion", "not ported");

	int exitCode = 1;
	{
		std::unique_ptr<headless::Fixture> fixture;
		if (selftest)
		{
			fixture.reset(new headless::Fixture("headless_main"));
			fixture->writeBig("INIZH.big", {
				{ kGameDataPath, kGameData },
				{ "Data\\INI\\Weather.ini", "Weather\r\nEnd\r\n" },
			});
		}

		// GameMain -> GameEngine::init
		startup.initFileSystems();
		step("GameEngine::init: TheSubsystemList, TheFileSystem", "ok");
		step("GameEngine::init: InitRandom", "not ported (RandomValue.cpp)");
		step("GameEngine::init: TheNameKeyGenerator", "ok");
		step("GameEngine::init: TheCommandList, XferCRC", "not ported (MessageStream, Xfer)");
		step("GameEngine::init: TheLocalFileSystem (StdLocalFileSystem)", "ok");
		step("GameEngine::init: TheArchiveFileSystem (BIGFileSystem)", "ok");

		const bool haveGameData = TheFileSystem->doesFileExist(kGameDataPath);
		std::printf("     %d INI file(s) under Data\\INI, %s %s\n", int(countIniFiles()),
			kGameDataPath, haveGameData ? "found" : "missing");
		step("GameEngine::init: TheWritableGlobalData INI", "stop: INI.cpp not ported");

		if (selftest)
			exitCode = selfTestChecks() ? 0 : 1;
		else
			exitCode = haveGameData ? 0 : 1;

		startup.shutdownFileSystems();
		step("~GameEngine: resetAll, shutdownAll, singletons", "ok");
	}
	startup.shutdownMemory();
	step("WinMain: shutdownMemoryManager", "ok");

	if (exitCode != 0)
		std::fprintf(stderr, selftest ? "selftest failed\n" : "no Zero Hour INI data under the start directory\n");
	return exitCode;
}
