// Save and load in the native engines (batch 46): the driver's check mode
// (engine_main.cpp: --save-at, --load-save, --campaign).
//
// --save-at FRAME with --skirmish MAP or --campaign NAME, and --frames END:
//   the game runs to logic frame FRAME (FRAME frames done), the logic CRC is
//   taken (CRC_RECALC) and the game saved through GameState::saveGame
//   ("first.sav", the in-game save menu's call); the game runs on to END with
//   the CRC after every logic frame (the uninterrupted reference). Then, in
//   the same process:
//     1. the in-game load (the save menu's load while in a game: loadGame),
//        a save at once ("reload.sav", compared block by block with
//        first.sav: the round trip), and the game run to END again, each
//        frame's CRC compared with the reference;
//     2. the game left as the quit menu leaves it (MSG_CLEAR_GAME_DATA), then
//        the main menu's load (prepareNewGame, loadGame), and the game run to
//        END again, compared the same way, with
//     3. a second save ("second.sav") halfway to END in that loaded game,
//        which the uninterrupted game did not make: the frames after it must
//        still be the reference's (a save changes nothing); then the second
//        save's in-game load, a save at once ("reload2.sav", its round
//        trip), run to END and compared (two saves in a row).
//   A load whose native block's restore reports a problem
//   (rtsNativeLastLoadProblems) fails the check.
//   The reference CRCs are written to RUN_DIR/saveload_crc.txt and the save
//   files stay in the user data's Save folder of the run directory.
// --load-save FILE --frames END [--saveload-reference CRC_FILE]: a fresh
//   process loads FILE (the driver copies it into the run's Save folder first;
//   a save from another build, Windows' among them) as the main menu does, and
//   runs it to END, comparing each frame's CRC with CRC_FILE when given (a
//   saveload_crc.txt), and saves it at once ("loaded.sav", block by block
//   against FILE).
// --saveload-script "FRAME ACTION ARGS;..." with --save-at: actions run after
//   their frames (save_load_script.cpp lists them: objects made, orders given,
//   powers fired), for a scenario the AI does not reach. Those at or after the
//   save run in each game that reaches them, the loaded ones too.
// --second-save-after N with --save-at: the second save (3. above) N frames
//   after the first rather than halfway to END.
// --campaign NAME [--mission N]: a campaign's mission as the main menu starts
//   one (CampaignManager::setCampaign, MSG_NEW_GAME single player, normal
//   difficulty), without the menu.
#pragma once

#include <string>
#include <vector>

namespace saveload
{

struct Options
{
	unsigned saveAt = 0;			///< --save-at FRAME (0: off)
	unsigned endFrame = 0;			///< --frames (the logic frame both runs end at)
	std::string loadFile;			///< --load-save FILE (the leaf in the run's Save folder, in the engine's process)
	std::string reference;			///< --saveload-reference FILE
	std::string campaign;			///< --campaign NAME
	int mission = 0;				///< --mission N (0: the campaign's first)
	std::string script;				///< --saveload-script "FRAME ACTION ARGS;..." (save_load_script.cpp)
	unsigned secondAfter = 0;		///< --second-save-after N: the second save N frames after the first (0: halfway to END)
	bool windowsLayout = false;		///< --windows-layout-save: also windows-layout.sav at --save-at, written as a Windows build lays it out (batch 51e)
};

/// One --saveload-script action: run once the game has done logic frame
/// FRAME (after a save at FRAME). An action at or after --save-at runs in each
/// game that reaches its frame: the uninterrupted one and each loaded one.
struct ScriptAction
{
	unsigned frame;
	std::string text;	///< "FRAME ACTION ARGS"
};
/// The script's actions by frame (one frame's in their order); false (and a
/// FAIL line) when one has no frame.
bool parseScript(const std::string &script, std::vector<ScriptAction> &out);
/// Runs one action as if within the logic update; false (and a FAIL line) when it cannot.
bool runScriptAction(const ScriptAction &action);
/// The objects the script made, one line each (state at WHEN).
void sayScriptObjects(const char *when);
/// How many objects the script made (#0 to #N-1); a loaded game's later
/// actions number theirs from what the game had made at its save.
size_t scriptMadeCount();
/// Whether the check is within GameState::saveGame or loadGame, or the copy of
/// a save that maps its values (the engine's assertion hook pins some
/// assertions to them).
bool inGameStateCall();
/// The unit the script is ordering to guard its tunnel network (guardtn),
/// while the order runs; null otherwise.
const Object *scriptTunnelGuardOrder();
/// The script action "trains" (train_checks.cpp): each of the railroad's native
/// guards on cars put together by hand; false (and a FAIL line) if one fails.
bool trainChecks();
/// Whether the script's jointeam order was given to OBJ (by its ID, which a
/// load keeps) in this process.
bool scriptJoinedTeam(const Object *obj);
void scriptForgetMadeAfter(size_t count);

/// Queues a campaign mission's start as the main menu's campaign buttons do.
bool startCampaign(const Options &options);
/// The check of --save-at (the game started already: a skirmish or campaign
/// start queued). Returns the failures.
int runSaveAt(const Options &options);
/// The check of --load-save. Returns the failures.
int runLoadSave(const Options &options);

}
