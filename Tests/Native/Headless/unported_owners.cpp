// Globals whose owning production translation unit is not part of the native
// headless closure yet. Each stays null (or at its owner's initial value), as in
// production before its owner creates it; nothing here substitutes behavior.
// Delete an entry when its owner (named alongside) joins the native build.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/GameAudio.h"
#include "Common/CRCDebug.h"
#include "Common/SubsystemInterface.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"

#include <cstdlib>

SubsystemInterfaceList *TheSubsystemList = nullptr; // GeneralsMD GameEngine.cpp
// Only reached through BIGFileSystem::closeArchiveFile (music archive), which the
// headless slice does not call.
AudioManager *TheAudio = nullptr; // Core Audio/GameAudio.cpp (client audio closure)

// Owned by the DX8 wrapper; CommandLine's -headless clears it as production does.
bool DX8Wrapper_IsWindowed = true; // Core WW3D2/dx8wrapper.cpp
// Set by RTS_DEBUG command-line options; initial values as in their owners.
Int DX8Wrapper_PreserveFPU = 0; // Core WW3D2/dx8wrapper.cpp (-FPUPreserve)
Bool g_useStringFile = TRUE; // Core GameClient/GameText.cpp (-UseCSF)
Int REPLAY_CRC_INTERVAL = 100; // GeneralsMD Common/Recorder.cpp (-ReplayCRCInterval)

// Read by FramePacer, which only calls into them when they exist.
GameLogic *TheGameLogic = nullptr; // GeneralsMD GameLogic/System/GameLogic.cpp
ScriptEngine *TheScriptEngine = nullptr; // GeneralsMD GameLogic/ScriptEngine/ScriptEngine.cpp
View *TheTacticalView = nullptr; // Core GameClient/View.cpp

// Member functions FramePacer calls through the null singletons above. They are
// unreachable while those stay null, and stop the process rather than answer for
// an unported subsystem if that ever changes.
Bool GameLogic::isGamePaused()
{
	DEBUG_CRASH(("GameLogic is not ported natively"));
	std::abort();
}

Bool ScriptEngine::isTimeFast()
{
	DEBUG_CRASH(("ScriptEngine is not ported natively"));
	std::abort();
}
