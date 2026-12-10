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
//        END again, compared the same way.
//   The reference CRCs are written to RUN_DIR/saveload_crc.txt and the save
//   files stay in the user data's Save folder of the run directory.
// --load-save FILE --frames END [--saveload-reference CRC_FILE]: a fresh
//   process loads FILE (the driver copies it into the run's Save folder first;
//   a save from another build, Windows' among them) as the main menu does, and
//   runs it to END, comparing each frame's CRC with CRC_FILE when given (a
//   saveload_crc.txt), and saves it at once ("loaded.sav", block by block
//   against FILE).
// --campaign NAME [--mission N]: a campaign's mission as the main menu starts
//   one (CampaignManager::setCampaign, MSG_NEW_GAME single player, normal
//   difficulty), without the menu.
#pragma once

#include <string>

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
};

/// Queues a campaign mission's start as the main menu's campaign buttons do.
bool startCampaign(const Options &options);
/// The check of --save-at (the game started already: a skirmish or campaign
/// start queued). Returns the failures.
int runSaveAt(const Options &options);
/// The check of --load-save. Returns the failures.
int runLoadSave(const Options &options);

}
