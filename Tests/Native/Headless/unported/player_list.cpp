// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/PlayerList.h"

// GeneralsMD Common/RTS/PlayerList.cpp (simulation). MessageStream.cpp names it:
// GameMessage's constructor reads the local player, so no message can be created
// natively until the player list is ported.
PlayerList *ThePlayerList = nullptr;
