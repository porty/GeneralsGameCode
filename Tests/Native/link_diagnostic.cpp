// This executable diagnoses the production link closure; it is not a game entry.
#include "Common/GameEngine.h"
#include "GameLogic/GameLogic.h"

// Volatile member pointers retain actual non-inline production methods even with
// section garbage collection. Never invoke startup without the owning lifecycle.
int main()
{
    void (GameEngine::* volatile engineStep)() = &GameEngine::update;
    void (GameLogic::* volatile logicStep)() = &GameLogic::update;
    return engineStep == nullptr || logicStep == nullptr;
}
