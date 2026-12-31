// GameFileClass::Set_Name (<game>/.../W3DFileSystem.cpp) with a user data
// folder longer than its _MAX_PATH path buffer (batch 45b).
//
// When a model or texture is in neither the data nor the archives, Set_Name
// tries the user data folder's W3D/, Textures/ and MapPreviews/ with
// sprintf(m_filePath, ...): a user data path near 260 characters wrote past
// m_filePath into m_filename beside it (batch 45: glibc's _FORTIFY_SOURCE
// stopped the arm64 tree's W3D engine on a test's long run directory; on
// x86-64 without it the name was overwritten silently, inside the object,
// where AddressSanitizer does not look). The native shadow
// w3dfilesystem-bounded-path bounds each format to the buffer. Checked: with
// XDG_DATA_HOME so deep that the user data folder is over 300 characters
// (and short enough that an unbounded format would run on into m_filename
// only, not past the object: XDG_DATA_HOME 330 characters, whatever the
// scratch root's length; batch 45c), a missing .tga, .dds and .w3d each keep
// their name (File_Name), their path ends inside the buffer, and they are
// not found.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Headless/headless_startup.h"

#include "Common/GlobalData.h"
#include "W3DDevice/GameClient/W3DFileSystem.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

// The path buffer, which GameFileClass keeps to itself.
class PathProbe : public GameFileClass
{
public:
	const char *path() const { return m_filePath; }
	size_t pathCapacity() const { return sizeof(m_filePath); }
};

} // namespace

int main()
{
	headless::Fixture fixture("w3d_file_paths");
	fixture.writeFile("Data/INI/Default/GameData.ini", "GameData\r\nEnd\r\n");
	fixture.writeFile("Data/INI/GameData.ini", "GameData\r\nEnd\r\n");
	fixture.writeFile("Data/INI/GameDataDebug.ini", "GameData\r\nEnd\r\n");
	// XDG_DATA_HOME (the user data folder's parent, read when GlobalData is
	// made) folders of up to 60 characters below the scratch root, to 330
	// characters in all.
	const size_t kDeep = 330;
	std::string deep = fixture.root();
	for (int i = 0; deep.size() + 2 < kDeep; ++i)
	{
		const size_t left = kDeep - deep.size() - 2;
		// (A folder takes 3 characters or more: not 1 or 2 left over, which would end it short of kDeep.)
		const size_t letters = left > 59 && left - 59 < 3 ? 56 : std::min<size_t>(59, left);
		deep += "/" + std::string(letters, char('a' + i)) + std::to_string(i % 10);
	}
	std::error_code ec;
	std::filesystem::create_directories(deep, ec);
	setenv("XDG_DATA_HOME", deep.c_str(), 1);

	headless::Startup startup;
	startup.initMemory();
	std::vector<std::string> args = { "native_w3d_file_paths_test", "-setCwd", fixture.root() };
	std::vector<char *> argv;
	for (std::string &arg : args)
		argv.push_back(&arg[0]);
	startup.parseCommandLineForStartup(int(argv.size()), argv.data());
	startup.initFileSystems();
	startup.initGlobalData();

	const std::string userData = TheGlobalData->getPath_UserData().str();
	check(userData.size() > 300, "the user data folder is longer than a path buffer (" + std::to_string(userData.size()) + " characters)");
	// The longest path Set_Name formats: the folder, "MapPreviews/" and the name.
	check(deep.size() == kDeep && userData.size() + 40 < 2 * PathProbe().pathCapacity(),
		"... and shorter than the path and name buffers together (an unbounded format would overwrite the name only; XDG_DATA_HOME "
			+ std::to_string(deep.size()) + " characters)");

	for (const char *name : { "missing_texture.tga", "missing_texture.dds", "missing_model.w3d" })
	{
		PathProbe file;
		file.Set_Name(name);
		check(std::strcmp(file.File_Name(), name) == 0,
			std::string(name) + ": Set_Name keeps the name (File_Name: \"" + std::string(file.File_Name()).substr(0, 80) + "\")");
		check(std::memchr(file.path(), 0, file.pathCapacity()) != nullptr, std::string(name) + ": its path ends inside the buffer");
		check(!file.Is_Available(), std::string(name) + ": not found");
	}

	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
