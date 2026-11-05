// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameLogic/AI.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "GameLogic/AIPlayer.h"

#include <cstdlib>

// GeneralsMD GameLogic/AI/AI.cpp and AIPlayer.cpp, AISkirmishPlayer.cpp (the AI
// block). Player::setPlayerType gives a computer player an AIPlayer, reading
// TheAI's data; natively only human (and the neutral) players can exist.
AI *TheAI = nullptr;

void AIPlayer::aiPreTeamDestroy(const Team *)
{
	DEBUG_CRASH(("AIPlayer is not ported natively"));
	std::abort();
}

// A constructor cannot be stubbed in C++ without the class's vtable (emitted by
// AIPlayer.cpp with every virtual), so these define the Itanium C++ ABI symbols
// of the complete-object constructors that Player::setPlayerType calls,
// AIPlayer::AIPlayer(Player*) and AISkirmishPlayer::AISkirmishPlayer(Player*).
extern "C" void _ZN8AIPlayerC1EP6Player(void *, Player *)
{
	DEBUG_CRASH(("AIPlayer is not ported natively"));
	std::abort();
}

extern "C" void _ZN16AISkirmishPlayerC1EP6Player(void *, Player *)
{
	DEBUG_CRASH(("AISkirmishPlayer is not ported natively"));
	std::abort();
}
