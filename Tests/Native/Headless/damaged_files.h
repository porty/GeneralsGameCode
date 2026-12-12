// Incomplete and damaged player files in the native engines (batch 50): the
// headless driver's --damaged mode (engine_main.cpp).
//
// --damaged "KIND:CASES[:SEED[:ONLY]],..."
//   Runs CASES deterministic cases of each KIND in one process, over the
//   synthetic fixture or (with --data) a retail install:
//     good     the install's maps as they are, at most CASES: every one must
//              start (the checks refuse none of the game's own).
//     aimed    one value or place of the synthetic map changed in each, with
//              what must come of it: a case per check of the map's readers.
//     map      the bytes of a .map file (plain, and in each compressed form
//              the game reads): cut short, 32-bit fields set to extreme
//              values, bytes changed, pieces doubled or left out. The map list
//              reads it, then a game is started on it.
//     scripts  well-formed maps whose scripts call every condition and action
//              with arguments of the right type and any value.
//     ini      map.ini (a map's own data) and map.str (its texts) beside a
//              good map.
//     cache    the user's MapCache.ini.
//     replay   a recorded game's file: its header and its commands, and
//              commands of every type with any arguments.
//     save     a saved game.
//   A case passes when the engine refuses the file or plays on: no crash,
//   no sanitizer report, no hang (a case has a time limit), no exception
//   out of the engine. After each KIND the good map must play with the
//   CRCs it had before the first case, so a damaged file leaves nothing
//   behind. Assertions (debug builds) within a case are counted, not judged.
//   ONLY runs that one case alone (its input is the one it had in the full
//   run), FROM+ the cases from that one on. RUN_DIR/damaged_case.txt names the
//   case at hand, and its file is left where it was read from, for a crash.
#pragma once

#include "chunk_writer.h"

#include <functional>
#include <string>

class AsciiString;

namespace damaged
{

typedef std::function<void(ChunkWriter &)> ScriptsWriter;
typedef std::function<std::string(const ScriptsWriter &)> MapMaker;

/// Runs SPEC ("KIND:CASES[:SEED[:ONLY]],..."); the failures. MAKE_MAP writes the
/// synthetic map around the given scripts; START_SKIRMISH starts a retail
/// skirmish on a map (the replay's recording).
int run(const std::string &spec, bool retail, const MapMaker &makeMap, bool (*startSkirmish)(const AsciiString &map));

/// Whether the assertion MESSAGE was raised within a case (then counted here).
bool assertion(const char *message);

}
