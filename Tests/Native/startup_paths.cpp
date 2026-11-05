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

// ClientInstance initializes once per process, so each case runs in a child.
template<class F> static int inChild(F body)
{
	std::fflush(nullptr);
	const pid_t child = fork();
	if (child < 0) return -1;
	if (child == 0) _exit(body());
	int status = 0;
	return waitpid(child, &status, 0) == child && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int main()
{
	headless::Startup startup;
	startup.initMemory();
	{
	headless::Fixture fixture("startup_paths");
	const std::string root = fixture.root();
	const std::string uid = std::to_string(static_cast<unsigned long>(::getuid()));
	const std::string name = rts::ClientInstance::getFirstInstanceName();

	// Instance lock: $XDG_RUNTIME_DIR when set (already private to the user)...
	CHECK(::mkdir((root + "/run").c_str(), 0700) == 0);
	CHECK(inChild([&] {
		setenv("XDG_RUNTIME_DIR", (root + "/run").c_str(), 1);
		const std::string path = rts::ClientInstance::getLockFilePath(name.c_str());
		if (path != root + "/run/" + name + ".lock") return 1;
		if (!rts::ClientInstance::initialize() || !isFile(path)) return 2;
		return 0;
	}) == 0);
	// ...otherwise $TMPDIR (or /tmp) with the user id in the file name. A relative
	// XDG_RUNTIME_DIR is ignored, as the XDG specification requires.
	CHECK(::mkdir((root + "/tmp").c_str(), 0700) == 0);
	CHECK(inChild([&] {
		setenv("XDG_RUNTIME_DIR", "relative/run", 1);
		setenv("TMPDIR", (root + "/tmp/").c_str(), 1);
		const std::string path = rts::ClientInstance::getLockFilePath(name.c_str());
		if (path != root + "/tmp/" + name + "-" + uid + ".lock") return 1;
		if (!rts::ClientInstance::initialize() || !isFile(path)) return 2;
		return 0;
	}) == 0);
	// A held lock refuses a second single-instance client; an unusable directory
	// fails with a message on stderr instead of silently.
	CHECK(inChild([&] {
		setenv("XDG_RUNTIME_DIR", (root + "/run").c_str(), 1);
		// Another client's lock: a separate open file description conflicts.
		const int other = ::open(rts::ClientInstance::getLockFilePath(name.c_str()).c_str(), O_RDWR);
		if (other < 0 || ::flock(other, LOCK_EX | LOCK_NB) != 0) return 1;
		if (rts::ClientInstance::isMultiInstance())
			return rts::ClientInstance::initialize() && rts::ClientInstance::getInstanceIndex() == 1 ? 0 : 2;
		return rts::ClientInstance::initialize() ? 3 : 0;
	}) == 0);
	CHECK(inChild([&] {
		setenv("XDG_RUNTIME_DIR", (root + "/missing").c_str(), 1);
		return rts::ClientInstance::initialize() ? 1 : 0;
	}) == 0);

	// GlobalData creates every missing parent of the user data folder.
	// Linux uses $XDG_DATA_HOME, macOS $HOME/Library/Application Support.
	const std::string dataHome = root + "/home/nested/";
	setenv("XDG_DATA_HOME", (dataHome + "share").c_str(), 1);
	setenv("HOME", (root + "/home/nested").c_str(), 1);
	CHECK(!isDirectory(root + "/home"));
	std::string modArg = "Mods\\Test";
	std::vector<std::string> args = { "startup_paths", "-setCwd", root, "-mod", modArg };
	std::vector<char *> argv;
	for (std::string &arg : args) argv.push_back(&arg[0]);
	startup.parseCommandLineForStartup(int(argv.size()), &argv[0]);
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
	std::puts("startup_paths passed");
	return 0;
}
