// The globals GeneralsMD/Code/Main/WinMain.cpp defines for the engine, with the
// game's values: the debug log prefix (Debug.cpp; WorldBuilder uses "WB_") and
// the string table paths (GameText.cpp). A native entry point other than the
// game would define its own, as WorldBuilder does on Windows.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

const char *gAppPrefix = ""; /// So WB can have a different log file name.
const Char *g_strFile = "data\\Generals.str";
const Char *g_csfFile = "data\\%s\\Generals.csf";
