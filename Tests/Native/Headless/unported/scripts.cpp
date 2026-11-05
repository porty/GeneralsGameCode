// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameLogic/Scripts.h"

#include <cstdlib>

// GeneralsMD GameLogic/ScriptEngine/Scripts.cpp (map scripts). Player copies the
// skirmish scripts of a side and Team copies team scripts; the native sides
// carry no scripts.
ScriptList *ScriptList::duplicateAndQualify(const AsciiString &, const AsciiString &, const AsciiString &) const
{
	DEBUG_CRASH(("Scripts is not ported natively"));
	std::abort();
}

Script *Script::duplicate() const
{
	DEBUG_CRASH(("Scripts is not ported natively"));
	std::abort();
}
