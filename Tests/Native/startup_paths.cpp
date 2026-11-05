// Native path handling in the production startup units: the per-user instance
// lock (ClientInstance.cpp), the recursively created user data folder
// (GlobalData.cpp) and Windows-style -mod paths (CommandLine.cpp).
#include "Headless/headless_startup.h"

#include "Common/CommandLine.h"
#include "Common/GlobalData.h"
#include "GameClient/ClientInstance.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

// This executable plays the ported dx8wrapper.cpp: it defines that owner's globals
// itself, so the linker must not pull Headless/unported/dx8wrapper.cpp from
// native_unported_owners (a duplicate definition would fail the link).
bool DX8Wrapper_IsWindowed = true;
Int DX8Wrapper_PreserveFPU = 0;

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)

static bool isDirectory(const std::string &path)
{
	struct stat st;
	return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static bool isFile(const std::string &path)
{
	struct stat st;
	return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

// The engine reads the environment and command line when the process starts
// (GameDebugInit initializes the client instance and GlobalData from the first
// allocation in DEBUG_LOGGING builds), and ClientInstance initializes once per
// process, so each case runs in a new process of this executable.
static int runCase(const std::string &which, const std::string &root, int argc, char **argv)
{
	headless::Startup startup;
	startup.initMemory();
	const std::string uid = std::to_string(static_cast<unsigned long>(::getuid()));
	const std::string name = rts::ClientInstance::getFirstInstanceName();
	int result = 0;
	if (which == "xdg")
	{
		const std::string path = rts::ClientInstance::getLockFilePath(name.c_str());
		if (path != root + "/run/" + name + ".lock") result = 1;
		else if (!rts::ClientInstance::initialize() || !isFile(path)) result = 2;
	}
	else if (which == "tmpdir")
	{
		const std::string path = rts::ClientInstance::getLockFilePath(name.c_str());
		if (path != root + "/tmp/" + name + "-" + uid + ".lock") result = 1;
		else if (!rts::ClientInstance::initialize() || !isFile(path)) result = 2;
	}
	else if (which == "held")
	{
		// The launching process holds the first instance's lock.
		if (rts::ClientInstance::isMultiInstance())
			result = rts::ClientInstance::initialize() && rts::ClientInstance::getInstanceIndex() == 1 ? 0 : 2;
		else
			result = rts::ClientInstance::initialize() ? 3 : 0;
	}
	else if (which == "missing")
	{
		result = rts::ClientInstance::initialize() ? 1 : 0;
	}
	else if (which == "userdata")
	{
		// GlobalData creates every missing parent of the user data folder.
		// Linux uses $XDG_DATA_HOME, macOS $HOME/Library/Application Support.
		const std::string dataHome = root + "/home/nested/";
		startup.parseCommandLineForStartup(argc, argv); // -setCwd ROOT -mod Mods\Test
		const std::string userData = TheGlobalData->getPath_UserData().str();
		CHECK(userData.compare(0, dataHome.size(), dataHome) == 0);
		CHECK(isDirectory(userData));

		// -mod with Windows separators names <user data>/Mods/Test natively.
		CHECK(::mkdir((userData + "Mods").c_str(), 0700) == 0);
		CHECK(::mkdir((userData + "Mods/Test").c_str(), 0700) == 0);
		startup.initFileSystems();
		CommandLine::parseCommandLineForEngineInit();
		CHECK(std::string(TheGlobalData->m_modDir.str()) == userData + "Mods/Test/");
		CHECK(TheGlobalData->m_modBIG.isEmpty());
		startup.shutdownFileSystems();
	}
	else
	{
		result = 100;
	}
	return result;
}

static int inChild(const std::string &which, const std::string &root,
	const std::vector<std::pair<std::string, std::string> > &environment,
	const std::vector<std::string> &gameArgs = std::vector<std::string>())
{
	std::vector<std::string> args = { "--case", which, root };
	args.insert(args.end(), gameArgs.begin(), gameArgs.end());
	return headless::runSelf(args, environment);
}

int main(int argc, char **argv)
{
	if (argc >= 4 && std::string(argv[1]) == "--case")
		return runCase(argv[2], argv[3], argc, argv);

	headless::Fixture fixture("startup_paths");
	const std::string root = fixture.root();
	const std::string name = rts::ClientInstance::getFirstInstanceName();

	// Instance lock: $XDG_RUNTIME_DIR when set (already private to the user)...
	CHECK(::mkdir((root + "/run").c_str(), 0700) == 0);
	CHECK(inChild("xdg", root, { { "XDG_RUNTIME_DIR", root + "/run" } }) == 0);
	// ...otherwise $TMPDIR (or /tmp) with the user id in the file name. A relative
	// XDG_RUNTIME_DIR is ignored, as the XDG specification requires.
	CHECK(::mkdir((root + "/tmp").c_str(), 0700) == 0);
	CHECK(inChild("tmpdir", root, { { "XDG_RUNTIME_DIR", "relative/run" }, { "TMPDIR", root + "/tmp/" } }) == 0);
	// A held lock refuses a second single-instance client; an unusable directory
	// fails with a message on stderr instead of silently.
	{
		const int other = ::open((root + "/run/" + name + ".lock").c_str(), O_RDWR | O_CREAT, 0600);
		CHECK(other >= 0 && ::flock(other, LOCK_EX | LOCK_NB) == 0);
		CHECK(inChild("held", root, { { "XDG_RUNTIME_DIR", root + "/run" } }) == 0);
		::close(other);
	}
	CHECK(inChild("missing", root, { { "XDG_RUNTIME_DIR", root + "/missing" } }) == 0);

	CHECK(!isDirectory(root + "/home"));
	CHECK(inChild("userdata", root,
		{ { "XDG_DATA_HOME", root + "/home/nested/share" }, { "HOME", root + "/home/nested" } },
		{ "-setCwd", root, "-mod", "Mods\\Test" }) == 0);

	std::puts("startup_paths passed");
	return 0;
}
