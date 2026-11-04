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
// Delete this file when Debug.cpp joins the native build.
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
