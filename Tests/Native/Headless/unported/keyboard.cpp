// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameClient/Keyboard.h"

#include <cstdlib>

// Core GameClient/Input/Keyboard.cpp (client input). Debug.cpp resets the keys
// after an ignored crash when a keyboard exists; a headless process has none.
Keyboard *TheKeyboard = nullptr;

void Keyboard::resetKeys()
{
	DEBUG_CRASH(("Keyboard is not ported natively"));
	std::abort();
}
