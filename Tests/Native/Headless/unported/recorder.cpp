// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/CRCDebug.h"

// GeneralsMD Common/Recorder.cpp (-ReplayCRCInterval).
Int REPLAY_CRC_INTERVAL = 100;

#include "Common/Recorder.h"

#include <cstdlib>

// The replay recorder itself. MessageStream's debug-command filter (RTS_DEBUG)
// asks it about multiplayer recording, only once TheGameLogic exists.
RecorderClass *TheRecorder = nullptr;

Bool RecorderClass::isMultiplayer()
{
	DEBUG_CRASH(("RecorderClass is not ported natively"));
	std::abort();
}

RecorderModeType RecorderClass::getMode()
{
	DEBUG_CRASH(("RecorderClass is not ported natively"));
	std::abort();
}
