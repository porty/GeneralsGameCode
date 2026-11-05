// Native GameDebugInit: the engine-side hook that GameMemory's initMemoryManager
// calls to connect the debug utilities (Lib/Debug.cpp) to the application.
//
// The production definition lives in Core Common/System/Debug.cpp next to
// ReleaseCrash, and wires queries into the DX8 window (DX8Wrapper_IsWindowed,
// ApplicationHWnd), the keyboard/mouse and the client instance log name, none of
// which a headless native process has. This keeps the parts that apply:
// - DebugInit(flags) as production does;
// - no ignore-asserts query: production ignores every assert when the game is
//   not windowed, which would make headless runs silent. Native asserts follow
//   RTS_ASSERT_POLICY (abort by default) instead;
// - no log file: messages go to the console, as production does before
//   DebugOpenLogFile, so parallel tests do not share a log next to the binary.
// Delete this file when Debug.cpp joins the native build. Debug.cpp itself
// compiles natively once its window, message-box and dbghelp stack-dump calls
// are behind _WIN32 and RTS_ENABLE_CRASHDUMP is Windows-only, but in DEBUG_LOGGING
// builds its GameDebugInit calls CommandLine::parseCommandLineForStartup from
// initMemoryManager, i.e. from the first allocation (often before main). On
// Windows __argv is valid then; natively CommandLine only sees arguments after
// main calls CommandLine::setProcessArguments, so that early parse would lock in
// an empty command line. That needs OS-provided arguments first (/proc/self/
// cmdline or an init_array hook on Linux, _NSGetArgv on macOS).
//
// The allocator side of that call (GameDebugInit allocates while
// initMemoryManager is still running) is covered by Tests/Memory/DebugW3D.cpp.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/Debug.h"

#ifdef ALLOW_DEBUG_UTILS
void GameDebugInit(int flags)
{
	// just quietly allow multiple calls to this, so that static ctors can call it.
	if (DebugGetFlags() != 0)
		return;
	DebugInit(flags);
}
#endif
