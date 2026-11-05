// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameClient/GameText.h"

// Core GameClient/GameText.cpp (-UseCSF).
Bool g_useStringFile = TRUE;

// INI::parseAndTranslateLabel (INIStoreFields.cpp) translates through it; only
// block parsers that are not in the native block table call that field parser.
GameTextInterface *TheGameText = nullptr;
