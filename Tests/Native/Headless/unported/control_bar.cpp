// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameClient/ControlBar.h"

// GeneralsMD GameClient/GUI/ControlBar/ControlBar.cpp (GUI). AudioManager names
// it for the observed player once a player list exists.
ControlBar *TheControlBar = nullptr;

#include <cstdlib>

// Player marks the command bar dirty and looks up command sets only when the
// control bar exists or for objects (none natively).

void ControlBar::markUIDirty()
{
	DEBUG_CRASH(("ControlBar is not ported natively"));
	std::abort();
}

const CommandSet *ControlBar::findCommandSet(const AsciiString &)
{
	DEBUG_CRASH(("ControlBar is not ported natively"));
	std::abort();
}

const CommandButton *CommandSet::getCommandButton(Int) const
{
	DEBUG_CRASH(("ControlBar is not ported natively"));
	std::abort();
}
