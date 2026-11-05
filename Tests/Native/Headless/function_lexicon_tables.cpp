// FunctionLexicon::init for the native headless engine. The engine's init
// (FunctionLexiconTables.cpp) loads the game window and layout callback tables,
// which name every GUI callback of the window system; a headless process has no
// window system, so this one loads no tables and keeps the production lookup and
// validation (FunctionLexicon.cpp). A device lexicon loads its own tables before
// calling it, as W3DFunctionLexicon::init does. Add a table here, in the engine
// table's form, when its callbacks are ported.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/FunctionLexicon.h"

void FunctionLexicon::init()
{
	validate();
}
