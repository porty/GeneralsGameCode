// Production file-system layer test: FileSystem, StdLocalFileSystem and BIGFileSystem
// over synthetic fixtures written here (no retail assets). Allocator setup and
// subsystem order follow WinMain and GameEngine::init; see headless_startup.h.
#include "Headless/headless_startup.h"

#include "Common/ArchiveFileSystem.h"
#include "Common/FileSystem.h"
#include "Common/LocalFileSystem.h"
#include "Common/file.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)

static const char kGameData[] = "GameData\r\n  Gravity = -1.0\r\n  MaxCameraHeight = 310.0\r\nEnd\r\n";
static const char kTank[] = "Object TestTank\r\n  BuildCost = 900\r\nEnd\r\n";
static const char kOverridden[] = "; archive copy\r\n";
static const char kLoose[] = "; loose copy wins\n";

static std::string readAll(File *file)
{
	CHECK(file != nullptr);
	const Int size = file->size();
	CHECK(size >= 0);
	std::string data(size, '\0');
	CHECK(file->read(&data[0], size) == size);
	file->close();
	return data;
}

int main()
{
	headless::Startup startup;
	startup.initMemory();
	{
	headless::Fixture fixture("startup_filesystem");
	fixture.writeBig("Test.big", {
		{ "Data\\INI\\GameData.ini", kGameData },
		{ "Data\\INI\\Object\\Tank.ini", kTank },
		{ "Data\\INI\\Override.ini", kOverridden },
	});
	fixture.writeFile("data/ini/override.ini", kLoose); // lower case on disk on purpose
	fixture.writeFile("Maps/Nested/Deeper/Deep.map", kLoose);

	startup.initFileSystems();

	// Archived files resolve with either separator and any case.
	CHECK(TheFileSystem->doesFileExist("Data\\INI\\GameData.ini"));
	CHECK(TheFileSystem->doesFileExist("data/ini/object/TANK.ini"));
	CHECK(!TheFileSystem->doesFileExist("Data\\INI\\Missing.ini"));
	CHECK(TheFileSystem->openFile("Data\\INI\\Missing.ini", File::READ) == nullptr);

	CHECK(readAll(TheFileSystem->openFile("Data\\INI\\GameData.ini", File::READ | File::BINARY)) == kGameData);
	CHECK(readAll(TheFileSystem->openFile("Data\\INI\\Object\\Tank.ini", File::READ | File::BINARY)) == kTank);

	// A loose file shadows the archived copy, found through a Windows-style,
	// differently cased path (StdLocalFileSystem case folding).
	CHECK(readAll(TheFileSystem->openFile("Data\\INI\\Override.ini", File::READ | File::BINARY)) == kLoose);

	// Line-oriented INI reading through the archive (what INI::load does per line).
	{
		File *file = TheFileSystem->openFile("Data\\INI\\GameData.ini", File::READ | File::TEXT);
		CHECK(file != nullptr);
		char line[128];
		file->nextLine(line, sizeof(line));
		CHECK(std::strncmp(line, "GameData", 8) == 0);
		AsciiString token;
		CHECK(file->scanString(token) && token.compare("Gravity") == 0);
		CHECK(file->scanString(token) && token.compare("=") == 0);
		Real gravity = 0.0f;
		CHECK(file->scanReal(gravity) && gravity == -1.0f);
		file->close();
	}

	// Seek and position inside an archived file.
	{
		File *file = TheFileSystem->openFile("Data\\INI\\Object\\Tank.ini", File::READ | File::BINARY);
		CHECK(file != nullptr);
		CHECK(file->seek(7, File::START) == 7);
		char word[8] = {};
		CHECK(file->read(word, 4) == 4 && std::strcmp(word, "Test") == 0);
		CHECK(file->position() == 11);
		file->close();
	}

	// Directory listing merges loose files and the archive.
	{
		FilenameList files;
		TheFileSystem->getFileListInDirectory("Data\\INI\\", "*.ini", files, TRUE);
		Int found = 0;
		for (FilenameListIter it = files.begin(); it != files.end(); ++it)
			if (it->endsWithNoCase("gamedata.ini") || it->endsWithNoCase("tank.ini") || it->endsWithNoCase("override.ini"))
				++found;
		CHECK(found >= 3);
	}
	// Loose files are listed as Win32LocalFileSystem lists them: the directory as
	// given (backslashes) and the path below it, at any depth (MapCache matches
	// the "name\name.map" tail).
	{
		FilenameList files;
		TheFileSystem->getFileListInDirectory("Maps\\", "*.map", files, TRUE);
		CHECK(files.size() == 1 && *files.begin() == "Maps\\Nested\\Deeper\\Deep.map");
	}

	// File info for an archived file reports its stored size.
	{
		FileInfo info;
		CHECK(TheFileSystem->getFileInfo("Data\\INI\\GameData.ini", &info));
		CHECK(info.sizeHigh == 0 && info.sizeLow == sizeof(kGameData) - 1);
	}

	// Writing goes to the local file system and creates directories.
	{
		File *file = TheFileSystem->openFile("Save\\Options.ini", File::WRITE | File::CREATE | File::TEXT);
		CHECK(file != nullptr);
		CHECK(file->write("Resolution = 800 600\n", 21) == 21);
		file->close();
		CHECK(readAll(TheFileSystem->openFile("Save\\Options.ini", File::READ | File::BINARY)) == "Resolution = 800 600\n");
	}

	startup.shutdownFileSystems();
	}
	startup.shutdownMemory();
	std::puts("startup filesystem: ok");
	return 0;
}
