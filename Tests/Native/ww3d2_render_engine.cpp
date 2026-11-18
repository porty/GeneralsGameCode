// The engine side of native_ww3d2_render_test (ww3d2_render_engine.h).
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Headless/headless_startup.h"

#include "Common/ArchiveFileSystem.h"
#include "Common/CriticalSection.h"
#include "W3DDevice/GameClient/W3DFileSystem.h"

#include "ww3d2_render_engine.h"

#include <memory>
#include <vector>

namespace
{

// Never destroyed: its destructor shuts the memory manager down (below).
headless::Startup *s_startup = nullptr;

} // namespace

namespace ww3d2_render
{

bool engineInit(const std::string &overlay, const std::string &base)
{
	s_startup = new headless::Startup;
	s_startup->initMemory();
	std::vector<std::string> args = { "native_ww3d2_render_test", "-setCwd", overlay };
	std::vector<char *> argv;
	for (std::string &a : args)
		argv.push_back(&a[0]);
	s_startup->parseCommandLineForStartup(int(argv.size()), argv.data());
	s_startup->initFileSystems();
	if (!base.empty())
		TheArchiveFileSystem->loadArchiveFilesFromDirectory((base + "/").c_str(), "*.big");
	// GameEngine's W3D file factory (W3DGameEngine creates it with the display).
	TheW3DFileSystem = NEW W3DFileSystem;
	return TheFileSystem != nullptr && TheW3DFileSystem != nullptr;
}

void engineShutdown()
{
	delete TheW3DFileSystem;
	TheW3DFileSystem = nullptr;
	// The file systems only: the memory manager stays up until the process
	// exits. WW3D2's static object pools (AutoPoolClass allocators, e.g. the
	// scene's MultiListNodeClass) give their blocks back with the global
	// operator delete during static destruction, which the engine routes to
	// TheDynamicMemoryAllocator; after shutdownMemoryManager that is null.
	// (WinMain shuts the manager down only when it was not initialized before
	// main; the native harness's is initialized in main.)
	if (s_startup)
		s_startup->shutdownFileSystems();
	// headless::Startup's critical sections are static objects of its unit,
	// destroyed during static destruction possibly before those WW3D2 static
	// objects free memory: the allocator runs without them from here on (the
	// renderer's loader thread has stopped: WW3D::Shutdown), as
	// Startup::shutdownMemory leaves them.
	TheAsciiStringCriticalSection = nullptr;
	TheUnicodeStringCriticalSection = nullptr;
	TheDmaCriticalSection = nullptr;
	TheMemoryPoolCriticalSection = nullptr;
}

} // namespace ww3d2_render
