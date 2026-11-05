// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameLogic/VictoryConditions.h"

// GeneralsMD GameLogic/System/VictoryConditions.cpp. Player asks it whether a
// player has lost, only when it exists.
VictoryConditionsInterface *TheVictoryConditions = nullptr;
