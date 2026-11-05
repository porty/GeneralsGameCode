// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameLogic/ScriptEngine.h"

#include <cstdlib>

// GeneralsMD GameLogic/ScriptEngine/ScriptEngine.cpp. See game_logic.cpp.
ScriptEngine *TheScriptEngine = nullptr;

Bool ScriptEngine::isTimeFast()
{
	DEBUG_CRASH(("ScriptEngine is not ported natively"));
	std::abort();
}

void ScriptEngine::AppendDebugMessage(const AsciiString &, Bool)
{
	DEBUG_CRASH(("ScriptEngine is not ported natively"));
	std::abort();
}

void ScriptEngine::notifyOfTeamDestruction(Team *)
{
	DEBUG_CRASH(("ScriptEngine is not ported natively"));
	std::abort();
}
