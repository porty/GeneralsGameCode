// Native headless Zero Hour engine driver (milestone driver, not a playable game).
//
// Runs WinMain's startup and the production GameEngine::init (GameMain's
// CreateGameEngine and init) over the whole native engine library with the
// headless device layer (Core/GameEngineDevice, HeadlessDevice/), then the production teardown. It
// reports how far init gets: the subsystems GameEngine::init created, in its
// order, and the assertion or crash that stopped it.
//
//   native_headless_engine [--root DIR] [--frames N]
//       write a synthetic data fixture to DIR (no retail assets) and run the
//       engine there (-headless -setCwd DIR, its own user data folder);
//       --frames runs N GameEngine::update frames after init. Exits 0 only if
//       GameEngine::init created all its subsystems in order, the frames ran,
//       the engine shut down, and the assertions (debug builds) were exactly
//       the expected ones (kExpectedAssertions; none in release builds). A
//       crash ends the process early with a non-zero status.
//   native_headless_engine --map [--root DIR] [--frames N]
//       as above with a synthetic map (Maps/NativeTest/NativeTest.map, written
//       in the DataChunk format: a 16x16 height ramp with a border, blend tile
//       data with one cliff cell, the world dict, two sides and two teams,
//       objects, two linked waypoints and the global lighting), started as
//       GameEngine::init starts a -file map; after the frames the map's terrain
//       logic, objects, sides and waypoints are checked against the file.
//   native_headless_engine --data DIR [--root HOME] [--skirmish MAP] [--frames N]
//       the engine over a retail install in DIR (no fixture; -setCwd DIR, which
//       is only read; user data in HOME, a temporary directory by default). The
//       assertions allowed are those the retail data itself raises in a debug
//       build (kRetailAssertions); the run prints the INI CRC and data counts.
//       --skirmish starts MAP (an archive path such as "Maps\\Tournament
//       Desert\\Tournament Desert.map") as the skirmish menu does: the local
//       player (America, start position 1) against a brutal AI (China, start
//       position 2), a fixed seed, no shell map. Every logic CRC the game
//       computes (each REPLAY_CRC_INTERVAL frames; the replay records them too)
//       is printed, then the final state.
//   native_headless_engine --data DIR [--root HOME] --replay FILE
//       plays FILE (a .rep) back headless as -replay does (ReplaySimulation's
//       in-process loop: TheRecorder->simulateReplay, then GameLogic updates
//       until the playback ends), printing every logic CRC GameLogic computes;
//       the recorder compares each with the CRC the replay recorded. Exits 0
//       only if the playback ran to its end with no CRC mismatch.
//   The driver deletes nothing it did not create: --root DIR (default: the
//   temporary directory) is a parent, and each run works in a new
//   DIR/run-XXXXXX (removed afterwards only when --root was not given). With
//   --data, a --root inside the install or containing it is refused before
//   anything is created, and the engine runs in an overlay of the install
//   (DIR/run-XXXXXX/install: clones or copies of its files, links only for BIG
//   and BIK archives), so nothing the engine writes to its working directory
//   reaches the install; the overlay is removed after the run.
//   Options with --data: --seed N (the skirmish's seed, default 12345);
//   --ai-vs-ai (the local player observes, two brutal AIs, China and GLA,
//   play); --ai-factions F0,F1 (with --ai-vs-ai: the two AIs' player
//   templates instead, FactionAmerica, FactionChinaNukeGeneral, ...; an
//   unknown name fails the run); --third-ai FACTION (a third player, a
//   brutal AI at start position 3: a map with three start positions; batch
//   46d, a player eliminated while the game goes on); --maps DIR (copies DIR's contents into the user data's Maps folder
//   first, for replays recorded on custom maps); --continue-after-mismatch (a
//   replay plays to its end after a CRC mismatch, which is reported, not
//   failed: for looking at a recording that parts; no test uses it for the
//   Windows recordings, which must play clean since batch 54; a playback that
//   stops early after the mismatch is reported, not failed).
//   --dump-objects-at FRAME: with --replay, every object (ID, template, owner,
//   position) after logic frame FRAME, the state whose CRC the driver labels
//   "crc: frame FRAME" (Tests/Native/tools/replay_object_check.py), and its
//   terrain alignment's inputs and transform ("align:" lines, bit patterns).
//   FRAME is a number >= 0; a playback that ends before it fails the run.
//   RTS_REPLAY_CRC_EVERY_FRAME=1: with --replay, the logic CRC recomputed
//   after every logic frame, "crc-every: frame N 0x...", for comparing a
//   playback frame by frame between builds (batch 45: arm64 and x86-64).
//   With --skirmish, the "crc: frame N" lines are also written to
//   RUN_DIRECTORY/crc.txt (the summary lines say "crc-file:" and
//   "crc-reference:": "^crc:" still selects exactly the CRC lines, which
//   retail_coverage.sh compares between runs); --crc-reference PATH (a crc.txt, or a directory:
//   the newest crc.txt below it, as the headless skirmish test leaves) fails
//   the run when any of this run's CRC lines differs from that run's for the
//   same frame, when a frame of this run is not in it, or when fewer than 3
//   were compared (the W3D client's logic against the headless engine's:
//   rendering must not change the simulation; batch 37b).
//   --allow-assertion TEXT=COUNT: with --data, exactly so many assertions with
//     TEXT (assertion builds; another number fails).
//   --asset-baseline FILE: with --data, the asset errors the retail data is
//   known to raise (retail.sh passes Tests/Native/retail_asset_errors_<game>.txt);
//   any other fails the run (RTS_ASSET_BASELINE_RECORD=1: printed, not judged).
//   --damaged "KIND:CASES[:SEED[:ONLY]],...": after init, the readers of maps,
//       map.ini and map.str, MapCache.ini, replays and saves over damaged files
//       (damaged_files.h; batch 50), over the fixture or with --data the install.
//   native_headless_engine --run [game options]
//       the prepared process (the engine reads its command line at startup).
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Reference/xfer_crc_inputs.h"
#include "save_load.h"
#include "chunk_writer.h"
#include "damaged_files.h"
#if defined(RTS_NATIVE_W3D_CLIENT)
#include "W3DNativeDevice/W3DNativeClient.h"
#include "WW3D2/assetstatus.h"
#include "w3d_frame.h"
#else
#include "HeadlessDevice/HeadlessW3D.h"
#endif
#include "WW3D2/hanim.h"

#include "../user_mode_emulator.h"
#include "Common/ActionManager.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/BuildAssistant.h"
#include "Common/CommandLine.h"
#include "Common/CRCDebug.h"
// The game's version, as its Main/CMakeLists.txt writes it for WinMain (the
// Main directory of the build: gameengine.cmake, rts_native_game_version).
#include "BuildVersion.h"
#include "GeneratedVersion.h"
#include "Common/CriticalSection.h"
#include "Common/DamageFX.h"
#include "Common/DrawModule.h"
#include "Common/FramePacer.h"
#include "Common/FunctionLexicon.h"
#include "Common/GameAudio.h"
#include "Common/GameEngine.h"
#include "Common/GameLOD.h"
#include "Common/GameState.h"
#include "Common/GameStateMap.h"
#include "Common/GlobalData.h"
#include "Common/LocalFileSystem.h"
#include "Common/MessageStream.h"
#include "Common/ModuleFactory.h"
#include "Common/MultiplayerSettings.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Radar.h"
#include "Common/RandomValue.h"
#include "Common/Recorder.h"
#include "Common/Science.h"
#include "Common/SpecialPower.h"
#include "Common/XferCRC.h"
#include "Common/Team.h"
#include "Common/TerrainTypes.h"
#include "Common/ThingFactory.h"
#include "Common/Upgrade.h"
#include "Common/version.h"
#include "GameClient/FXList.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameText.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/MetaEvent.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/TerrainRoads.h"
#include "GameClient/Water.h"
#include "GameLogic/AI.h"
#include "GameLogic/Armor.h"
#include "GameLogic/CaveSystem.h"
#include "GameLogic/CrateSystem.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/DeliverPayloadAIUpdate.h"
#include "GameLogic/Module/UpdateModule.h"
#include "GameClient/Drawable.h"
#include "GameLogic/Locomotor.h"
#include "GameLogic/TerrainLogic.h"
#include "Common/MapObject.h"
#include "Common/MapReaderWriterInfo.h"
#include "Common/Player.h"
#include "Common/ThingTemplate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Object.h"
#include "Common/WorldHeightMap.h"
#include "GameClient/TerrainVisual.h"
#include "GameLogic/ObjectCreationList.h"
#include "GameLogic/RankInfo.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/VictoryConditions.h"
#include "GameLogic/Weapon.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/GameSpy/GameResultsThread.h"
#include "GameClient/MapUtil.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#if defined(__GLIBC__) || defined(__APPLE__)
#include <execinfo.h>
#define RTS_HAVE_BACKTRACE 1
#endif
#include <unistd.h>
#include <pwd.h>
#include <dirent.h>
#include <cerrno>
#include <strings.h>
#if defined(__linux__)
#include <linux/fs.h>
#include <linux/nsfs.h>
#include <sys/ioctl.h>
#elif defined(__APPLE__)
#include <sys/clonefile.h>
#endif
#include <vector>

extern char **environ;

namespace {

// GameEngine::init's subsystems in its order (GeneralsMD GameEngine.cpp).
struct Subsystem { const char *name; const void *const *pointer; };
#define RTS_SUBSYSTEM(x) { #x, reinterpret_cast<const void *const *>(&x) }
const Subsystem kInitOrder[] = {
	RTS_SUBSYSTEM(TheFileSystem), RTS_SUBSYSTEM(TheNameKeyGenerator), RTS_SUBSYSTEM(TheCommandList),
	RTS_SUBSYSTEM(TheLocalFileSystem), RTS_SUBSYSTEM(TheArchiveFileSystem), RTS_SUBSYSTEM(TheWritableGlobalData),
	RTS_SUBSYSTEM(TheGameLODManager), RTS_SUBSYSTEM(TheGameText), RTS_SUBSYSTEM(TheScienceStore),
	RTS_SUBSYSTEM(TheMultiplayerSettings), RTS_SUBSYSTEM(TheTerrainTypes), RTS_SUBSYSTEM(TheTerrainRoads),
	RTS_SUBSYSTEM(TheGlobalLanguageData), RTS_SUBSYSTEM(TheAudio), RTS_SUBSYSTEM(TheFunctionLexicon),
	RTS_SUBSYSTEM(TheModuleFactory), RTS_SUBSYSTEM(TheMessageStream), RTS_SUBSYSTEM(TheSidesList),
	RTS_SUBSYSTEM(TheCaveSystem), RTS_SUBSYSTEM(TheRankInfoStore), RTS_SUBSYSTEM(ThePlayerTemplateStore),
	RTS_SUBSYSTEM(TheParticleSystemManager), RTS_SUBSYSTEM(TheFXListStore), RTS_SUBSYSTEM(TheWeaponStore),
	RTS_SUBSYSTEM(TheObjectCreationListStore), RTS_SUBSYSTEM(TheLocomotorStore), RTS_SUBSYSTEM(TheSpecialPowerStore),
	RTS_SUBSYSTEM(TheDamageFXStore), RTS_SUBSYSTEM(TheArmorStore), RTS_SUBSYSTEM(TheBuildAssistant),
	RTS_SUBSYSTEM(TheThingFactory), RTS_SUBSYSTEM(TheUpgradeCenter), RTS_SUBSYSTEM(TheGameClient),
	RTS_SUBSYSTEM(TheAI), RTS_SUBSYSTEM(TheGameLogic), RTS_SUBSYSTEM(TheTeamFactory),
	RTS_SUBSYSTEM(TheCrateSystem), RTS_SUBSYSTEM(ThePlayerList), RTS_SUBSYSTEM(TheRecorder),
	RTS_SUBSYSTEM(TheRadar), RTS_SUBSYSTEM(TheVictoryConditions), RTS_SUBSYSTEM(TheMetaMap),
	RTS_SUBSYSTEM(TheActionManager), RTS_SUBSYSTEM(TheGameStateMap), RTS_SUBSYSTEM(TheGameState),
	RTS_SUBSYSTEM(TheGameResultsQueue),
};
#undef RTS_SUBSYSTEM

void reportSubsystems()
{
	int created = 0;
	const char *last = nullptr;
	const char *next = nullptr;
	for (const Subsystem &s : kInitOrder)
	{
		if (*s.pointer != nullptr && next == nullptr)
			++created, last = s.name;
		else if (next == nullptr)
			next = s.name;
	}
	std::printf("engine: %d of %d GameEngine::init subsystems created in order", created, int(sizeof(kInitOrder) / sizeof(kInitOrder[0])));
	if (last != nullptr)
		std::printf("; last: %s", last);
	if (next != nullptr)
		std::printf("; next: %s", next);
	std::printf("\n");
	std::fflush(stdout);
}

int countCreated()
{
	int created = 0;
	for (const Subsystem &s : kInitOrder)
	{
		if (*s.pointer == nullptr)
			break;
		++created;
	}
	return created;
}

// The assertions a debug build (DEBUG_CRASHING) is expected to report over the
// synthetic data, by message, with their exact count. Anything else, or another
// count, fails the run. Release builds compile no assertions: none expected.
struct ExpectedAssertion { const char *message; int count; int seen; };
ExpectedAssertion kExpectedAssertions[] = {
	// ControlBar.cpp setControlCommand, from ControlBar::init: with -headless,
	// GameClient::init creates the engine's GameWindowManagerDummy on every
	// platform (not the device's window manager), whose windows are not buttons,
	// so a Windows -headless run asserts here the same 6 times, and once more
	// when a game starts (ControlBarSchemeManager::setControlBarSchemeByPlayer,
	// counted by kGameStartAssertions). Not caused by the synthetic data or the
	// native port.
	{ "setControlCommand: Window is not a button", 6, 0 },
};
const int kGameStartAssertions = 1;
// Over retail data (--data), the assertions the data raises in a debug build,
// any number of times: the control bar's (above) and PartitionData::doSmallFill
// for objects with GeometryIsSmall and a radius above half a partition cell
// (retail crates, MOAB, nukes: GeometryMajorRadius 12), which a Windows debug
// build reports the same way.
const char *const kRetailAssertions[] = {
	"setControlCommand: Window is not a button",
	"object is too large to use a 'small' geometry",
	// Zero Hour's SkirmishScripts.scb names a "Tech Center" template (241 times) that
	// no retail object definition has; ThingFactory::findTemplate asserts each time.
	"Failed to find thing template Tech Center",
	// The same file's scripts give an upgrade's name where a template's goes.
	"Failed to find thing template Supply Lines - Buildings",
	// PartitionManager's collisions with an object sent to a place that is no finite
	// number (Data/zh_far_orders.rep, batch 50b): a Windows debug build's too.
	"Hmm, this should not be possible.",
	// RecorderClass::playbackFile on a replay another build recorded (version
	// strings, executable CRC): always so for a Windows replay played natively.
	"EXE is different",
	// Object::doCommandButton (AI scripts, the brutal AI here) for an upgrade the
	// object already has or that does not apply: the switch breaks out to this.
	"WARNING: Script doCommandButton for button",
	// ModuleFactory::newModule's interface check for Zero Hour's LeafletDropBehavior
	// (EMPUpdate.h, batch 46e: the scenario tests in a debug tree): the module
	// returns a die interface (getDie) but keeps UpdateModule's interface mask
	// (MODULEINTERFACE_UPDATE only), so each Leaflet Drop object created asserts.
	// Upstream code; a Windows debug build asserts the same.
	"getInterfaceMask bad for MODULE_DIE (LeafletDropBehavior)",
	// W3DModelDraw's state choice (SparseMatchFinder::findBestInfoSlow, the headless
	// W3DModelDraw's too) for a structure's rubble while it is still awaiting
	// construction: the retail ConditionStates of ChinaBunker, AmericaCommandCenter,
	// ... match it equally well twice. The first match is used, as on Windows.
	"ambiguous model match in findBestInfoSlow",
	// W3DModelDraw's asset checks (the headless W3DModelDraw makes the same): bones
	// and animations the INI names that the retail .w3d files lack (infantry
	// skeletons without the MUZZLEFX bones their weapon states name, AVLaserTnk_D1
	// without TURRET, CBNRetal04_G.W3D without an animation chunk), and models
	// missing from it ("Model ... not found": ZBRprBay_NS, a snowy night state of
	// a GLA repair bay, has no .w3d file). These patterns only admit the kind:
	// each distinct message is also checked against the committed list of those
	// the retail data raises (--asset-baseline; retail.sh passes
	// Tests/Native/retail_asset_errors_<game>.txt), so a new one fails the run.
	"*** ASSET ERROR: public bone",
	"*** ASSET ERROR: No fx bone named",
	"*** ASSET ERROR: TurretBone",
	"*** ASSET ERROR: animation",
	"*** ASSET ERROR: Model",
	// The W3D client's W3DModelDraw (batch 38: the shell maps' units; the
	// headless W3DModelDraw does not check sub-objects): sub-objects the INI
	// names that the retail models lack (GLAVehicleCombatBike's bombbike,
	// Lazr_AmericaTankCrusader's turretfx01, GLARocketBuggyFullDebris's turret
	// and turretup01), and LaserUpdate's start bone the retail Chinook model
	// lacks (AirF_AmericaVehicleChinook's WeaponA01). Data, as on Windows.
	"*** ASSET ERROR: SubObject",
	"is expecting to find a bone WeaponA01 but can't",
	// --ai-vs-ai: the local player observes. Player::initFromDict finds no
	// skirmish side for the observer's side and makes it a non-skirmish player,
	// and the load screen meets the observer's template; Windows debug builds
	// assert the same for an observer in a skirmish.
	"Could not find skirmish player for side Observer",
	"Unexpected player template",
	// Dark Night's map scripts name a GLA skirmish team; with China and America
	// in the game PlayerList::validateTeam finds none (map data).
	"no team or player named teamSkirmishGLA could be found",
	// OpenContain::addToContain calls redeployOccupants before onContaining loads
	// the garrison points when RETAIL_COMPATIBLE_CRC is set (the retail order), so
	// a building's first occupant asserts in GarrisonContain::trackTargets. Windows
	// debug builds of the retail compatible game assert the same.
	"garrisonPoints are not inited",
#if RTS_GENERALS
	// Generals' ParticleSys field table compiles out the X and Y rotations
	// (PARTICLE_USE_XY_ROTATION), which retail ParticleSystem.ini still sets.
	"Unknown field 'AngleX' in block 'ParticleSystem'",
	"Unknown field 'AngleY' in block 'ParticleSystem'",
	"Unknown field 'AngularRateX' in block 'ParticleSystem'",
	"Unknown field 'AngularRateY' in block 'ParticleSystem'",
	// INICommandButton's check for Options = NEED_SPECIAL_POWER_SCIENCE, which
	// retail Generals' CommandButton.ini leaves out on 23 buttons.
	"but the button also requires Options = NEED_SPECIAL_POWER_SCIENCE",
	// Generals' startNewGame skips the load screen's init under -headless (Zero
	// Hour does not) and then updates it: MultiPlayerLoadScreen::processProgress
	// finds no slot mapping. Windows -headless behaves the same.
	"was passed in for Player",
	// Generals AI team templates name the generic scripts "China Apply Anti Tank
	// Attack Priority0" and "...1"; SkirmishScripts.scb defines it without the
	// digit (the 0 seen by the W3D client's skirmish from the menus, batch 39).
	"We attempted to find a generic script, but couldn't. ('China Apply Anti Tank Attack Priority1')",
	"We attempted to find a generic script, but couldn't. ('China Apply Anti Tank Attack Priority0')",
	// AudioManager::shouldPlayLocally: Speech.ini's CameraRadioChatter (played by
	// the USA campaign's first mission) has "Type = ui" and no player
	// restriction (batch 39, the W3D client's campaign start).
	"No player restrictions specified for 'CameraRadioChatter'",
#endif
};
// The main menu's shell maps (the driver's init mode with the W3D client,
// batch 38; checkMenu) raise two assertions besides the data's above, both
// retail engine logic (traced in the review of batch 38; a Windows debug
// build raises them the same way), and leaving a match for them a third
// (batch 39), each allowed in menu runs only when the
// engine's state at the assertion is the one traced (shellMapPin), counted
// and reported per logic frame; any other occurrence fails the run:
// - Drawable::validatePos's exact comparison for the Patriot's assisted
//   targeting laser (PatriotBinaryDataStream): AssistedTargetingUpdate makes
//   the laser object at the requesting Patriot, LaserUpdate moves its
//   drawable to the laser's parent, the assisting Patriot. Pinned: a laser
//   object at one Patriot battery whose drawable stands at another.
// - StateMachine's re-entrancy guard (checkfortransitionsnum >= 20, which
//   returns STATE_FAILURE: game logic in every build, the assertion only
//   reports it): an immobile unit (isMobile() false) attacking a target out
//   of range loops aim -> chase -> pursue (computePath fails and returns
//   success for an immobile unit) -> approach (success: canPursue) -> aim.
//   Pinned: the unit whose update raised it (GameLogic's current update
//   module) is immobile and attacking; each unit and frame reported.
// - W3DShroud::init's check (batch 39: leaving a match for the shell map,
//   checkMatch): after the game's terrain reset the tactical view's update
//   changes the terrain draw size once more (W3DView::updateTerrain calling
//   setTerrainDrawSize, an upstream tweak of 31/12/2025, "Increases visible
//   terrain area when lowering the camera pitch": the shroud reset and
//   initialized again for the old map), and the shell map's load then
//   initializes it without a reset (its fog buffers of the first
//   initialization leak: Data/w3d_match.lsan.supp). Shared code, nothing
//   native in the sequence; not compared with a Windows debug build. Pinned
//   (batch 39b, after the review): the message of W3DShroud.cpp's init
//   exactly (its ReAcquireResources' "ReAcquire of existing shroud texture"
//   is another site and not allowed), raised while the shell map loads (game
//   mode GAME_SHELL), at most once for each match checkMatch left.
// DeliveringState::onExit's check (DeliverPayloadAIUpdate.cpp, both games): a
// cargo plane's state machine torn down with the map while the plane waits for
// its doors to open (a 15-frame delay) asserts that it dropped nothing. The
// W3D client runs a number of logic frames before a map ends that depends on
// wall-clock pacing, so whether a plane is then within its door delay depends
// on the machine's load (batch 46c's Clang ASan run). Upstream engine logic; a
// Windows debug build asserts the same. Allowed only while the map is torn
// down: GameLogic::clearGameData (a map's end), or a load replacing the game
// in progress (saveload::inGameStateCall; a run ending, or a save loaded,
// inside a plane's door delay, both seen in batch 46d's check). Counted and
// reported; anywhere else it fails the run (batch 46d).
const char *const kTeardownDoorsAssertion = "Not enough time for the doors to open to drop anything!";
int s_teardownDoorsAssertions = 0;
// StateMachine::xfer for a machine with no current state (batch 46d): Zero
// Hour's heal while saving ("currentState was null on xfer, trying to heal")
// and, loading such a save, internalGetState's check of the INVALID_STATE_ID
// (999999) it wrote ("using state 999999"; Generals saves the same since the
// native statemachine patches). Reached by upstream logic: AIUpdateInterface::
// joinTeam (AIPlayer's start of a finished reinforcement) clears the machine
// and sets no state when no other member of the team has an AI. A Windows
// debug build asserts the same. Allowed only within GameState's save or load
// (saveload::inGameStateCall; since batch 46e also the driver's copy of a save
// that maps its values, which writes GameState's blocks again), counted and
// reported; anywhere else they fail.
const char *const kNoCurrentStateAssertions[] = {
	"currentState was null on xfer, trying to heal",
	"using state 999999",
};
int s_noCurrentStateAssertions = 0;
// StateMachine::updateStateMachine for the same machine (batch 46e): once
// joinTeam leaves an AI machine without a state, every update of the unit
// asserts "State machine has no current state" (about a thousand in a few
// hundred frames), in any game, saved or not. Allowed only when the update
// module GameLogic is running is an AI update whose machine has no current
// state, of a unit the driver's jointeam order was given (statelessAiUpdating),
// counted and reported; anywhere else it fails.
const char *const kStatelessUpdateAssertion = "State machine has no current state";
int s_statelessUpdateAssertions = 0;
// Generals' DeliverPayloadAIUpdate's DeliveringState approach (batch 46e, the
// scenario tests in a debug tree): the Artillery Barrage's delivery unit's AI
// goes idle before it is close enough to its target, and Generals asserts
// "hmm, bailed from moveto state early" and orders the move again (Zero
// Hour's copy returns first when the AI is idle: "something outside us has
// told us to IDLE"). Upstream logic in any game, saved or not; a Windows
// debug build of Generals asserts the same. Allowed only when the update
// module GameLogic is running is a DeliverPayloadAIUpdate whose AI is idle
// (idleDeliveryUpdating), counted and reported; anywhere else it fails.
const char *const kIdleDeliveryAssertion = "hmm, bailed from moveto state early";
int s_idleDeliveryAssertions = 0;
// Weapon::calcProjectileLaunchPosition for a launcher whose retail draw data
// names no launch bone for the weapon's slot (batch 46e, the scenario tests in
// a debug tree): Generals' and Zero Hour's GLAInfantryAngryMobMolotov02 throws
// its PRIMARY weapon (GLAAngryMobMolotovCocktailProjectileWeapon) but its
// W3DModelDraw names only a SECONDARY WeaponFireFXBone, so no state has a
// PRIMARY barrel and every throw asserts "ProjectileLaunchPos 0 0 not found!"
// and launches from the object's origin. The data, not a model the headless
// loader missed (kNativeGapAssertions); a Windows debug build asserts the same.
// Allowed only when the update module GameLogic is running belongs to one of
// these templates (bonelessLauncherUpdating), counted and reported; anywhere
// else the assertion stays a native gap.
const char *const kBonelessLaunchAssertion = "ProjectileLaunchPos 0 0 not found!";
const char *const kBonelessLaunchers[] = { "GLAInfantryAngryMobMolotov02" };
int s_bonelessLaunchAssertions = 0;
// StateMachine's re-entrancy guard for Generals' tunnel network guard (batch
// 46e, the driver's guardtn on rebels still walking into their tunnel; AI
// scripts give the order the same way): within the order
// (privateGuardTunnelNetwork's setState) the machine runs inner -> outer ->
// pick up crate -> return (AIEnterState) -> inner, each ending at once, until
// the guard fails it. Upstream logic, saved or not; Zero Hour's copy (whose
// return state also succeeds for a unit already inside, jba 8/24/2003) does
// not loop in the same scenario. Allowed only while the driver's order runs
// (saveload::scriptTunnelGuardOrder), counted and reported.
const char *const kTunnelGuardLoopAssertion = "checkfortransitionsnum is > 20";
int s_tunnelGuardLoopAssertions = 0;
const char *const kShellMapAssertions[] = {
	"Drawable/Object position mismatch! 'PatriotBinaryDataStream'",
	"checkfortransitionsnum is > 20",
	"ReAcquire of existing shroud textures",
};
// GameLogic::m_curUpdateModule (private: the update module GameLogic::update
// is running, whose object's state machine raised the assertion), read
// through an explicit instantiation (which, unlike any other use, may name a
// private member).
struct CurUpdateModuleTag
{
	typedef UpdateModulePtr GameLogic::*type;
	friend type curUpdateModuleMember(CurUpdateModuleTag);
};
template <typename Tag, typename Tag::type Member> struct PrivateMember
{
	friend typename Tag::type curUpdateModuleMember(Tag) { return Member; }
};
template struct PrivateMember<CurUpdateModuleTag, &GameLogic::m_curUpdateModule>;
// ObjectModule::getObject (protected), named through a derived class.
struct ModuleOwner : ObjectModule
{
	static const Object *of(const ObjectModule *module)
	{
		const Object *(ObjectModule::*get)() const = &ModuleOwner::getObject;
		return (module->*get)();
	}
};
// Whether GameLogic is running an AI update whose state machine has no
// current state (kStatelessUpdateAssertion's cause), of a unit the driver's
// jointeam order was given (saveload::scriptJoinedTeam; batch 46f: any other
// stateless AI machine still fails).
bool statelessAiUpdating()
{
	if (TheGameLogic == nullptr)
		return false;
	UpdateModulePtr current = TheGameLogic->*curUpdateModuleMember(CurUpdateModuleTag());
	const AIUpdateInterface *ai = current ? dynamic_cast<const AIUpdateInterface *>(current) : nullptr;
	return ai != nullptr && ai->getCurrentStateID() == INVALID_STATE_ID && saveload::scriptJoinedTeam(ModuleOwner::of(current));
}
// Whether GameLogic is running a DeliverPayloadAIUpdate whose AI is idle
// (kIdleDeliveryAssertion's cause).
bool idleDeliveryUpdating()
{
	if (TheGameLogic == nullptr)
		return false;
	UpdateModulePtr current = TheGameLogic->*curUpdateModuleMember(CurUpdateModuleTag());
	const DeliverPayloadAIUpdate *ai = current ? dynamic_cast<const DeliverPayloadAIUpdate *>(current) : nullptr;
	return ai != nullptr && ai->getAIStateType() == AI_IDLE;
}
// Whether GameLogic is running an update module of an object whose retail
// draw data names no PRIMARY launch bone (kBonelessLaunchAssertion's cause).
bool bonelessLauncherUpdating()
{
	if (TheGameLogic == nullptr)
		return false;
	UpdateModulePtr current = TheGameLogic->*curUpdateModuleMember(CurUpdateModuleTag());
	const Object *obj = current ? ModuleOwner::of(current) : nullptr;
	if (obj == nullptr || obj->getTemplate() == nullptr)
		return false;
	for (const char *name : kBonelessLaunchers)
		if (obj->getTemplate()->getName() == name)
			return true;
	return false;
}
bool s_menuRun = false;
#if defined(RTS_NATIVE_W3D_CLIENT)
// w3dframe::allowAssertion's (batch 43b): a test's deliberate failure that
// the engine asserts on in assertion builds (a refused device reset).
std::vector<std::pair<std::string, int>> s_allowedAssertions;	// (the text, how many more)
int s_allowedSeen = 0;
#endif
int s_shellMapAssertions = 0;
int s_shellMapPatriot = 0, s_shellMapStateMachine = 0, s_shellMapShroud = 0;
std::map<UnsignedInt, int> s_shellMapFrames;	///< logic frame -> allowed assertions there
std::map<std::string, int> s_shellMapLoopers;	///< "template id N" -> its state machine loops

#if defined(RTS_NATIVE_W3D_CLIENT)
/// The shroud pin's decision (batch 39b's conditions, a function since 39c
/// so that each is tested, shroudPinSelfTest): MESSAGE (the assertion's,
/// "ASSERTION FAILURE: " stripped when present) is W3DShroud::init's exactly,
/// raised while a map loads (LOADING) in game mode GAME_SHELL, with fewer
/// than LEFT (the matches checkMatch left) allowed before (ALLOWED).
bool shroudPinAllows(const char *message, bool loading, GameMode mode, int allowed, int left)
{
	const char *text = std::strstr(message, "ASSERTION FAILURE: ");
	text = text ? text + std::strlen("ASSERTION FAILURE: ") : message;
	return std::strcmp(text, kShellMapAssertions[2]) == 0 && loading && mode == GAME_SHELL && allowed < left;
}

/// shroudPinAllows against the states it must allow and refuse, one
/// condition changed at a time (batch 39c, the review of 39b: the self-tests
/// of 39b refused only what the batch 39 pin refused too, so none failed on
/// it; no run raises the message in the other states). Failures counted.
int shroudPinSelfTest()
{
	struct Case
	{
		const char *message;
		bool loading;
		GameMode mode;
		int allowed, left;
		bool allow;
		const char *what;
	};
	const std::string exact = std::string("ASSERTION FAILURE: ") + kShellMapAssertions[2];
	const std::string longer = exact + " (and more)";
	const Case cases[] = {
		{ exact.c_str(), true, GAME_SHELL, 0, 1, true, "W3DShroud::init's message, the shell map loading, the first of one match left" },
		{ kShellMapAssertions[2], true, GAME_SHELL, 1, 2, true, "the message without the prefix, the second of two matches left" },
		{ longer.c_str(), true, GAME_SHELL, 0, 1, false, "the message with more after it (the pin is exact, not a substring)" },
		{ "ASSERTION FAILURE: ReAcquire of existing shroud texture", true, GAME_SHELL, 0, 1, false,
			"ReAcquireResources' message (another site)" },
		{ exact.c_str(), false, GAME_SHELL, 0, 1, false, "outside a map's load" },
		{ exact.c_str(), true, GAME_SKIRMISH, 0, 1, false, "a skirmish's map loading, not the shell map's" },
		{ exact.c_str(), true, GAME_SINGLE_PLAYER, 0, 1, false, "a mission's map loading" },
		{ exact.c_str(), true, GAME_SHELL, 1, 1, false, "a second one for one match left" },
		{ exact.c_str(), true, GAME_SHELL, 0, 0, false, "no match left" },
	};
	int failures = 0;
	for (const Case &c : cases)
	{
		const bool got = shroudPinAllows(c.message, c.loading, c.mode, c.allowed, c.left);
		std::printf("engine: %s the shroud pin %s: %s\n", got == c.allow ? "ok   " : "FAIL:", c.allow ? "allows" : "refuses", c.what);
		failures += got == c.allow ? 0 : 1;
	}
	return failures;
}

bool samePos(const Coord3D &a, const Coord3D &b)
{
	return a.x == b.x && a.y == b.y && a.z == b.z;
}

/// Whether a shell-map assertion is the traced one (kShellMapAssertions):
/// the engine's state at the assertion checked, reported either way.
bool shellMapPin(const char *message)
{
	if (!TheGameLogic)
		return false;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if (std::strstr(message, kShellMapAssertions[0]))
	{
		// A laser at one Patriot whose drawable stands at another.
		std::vector<const Object *> patriots, lasers;
		for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
		{
			const std::string name = o->getTemplate()->getName().str();
			if (name == "PatriotBinaryDataStream")
				lasers.push_back(o);
			else if (name.find("PatriotBattery") != std::string::npos)
				patriots.push_back(o);
		}
		int traced = 0;
		for (const Object *laser : lasers)
		{
			const Drawable *d = laser->getDrawable();
			if (!d || samePos(*d->getPosition(), *laser->getPosition()))
				continue;
			const Object *at = nullptr, *drawnAt = nullptr;
			for (const Object *p : patriots)
			{
				if (samePos(*p->getPosition(), *laser->getPosition()))
					at = p;
				if (samePos(*p->getPosition(), *d->getPosition()))
					drawnAt = p;
			}
			if (at && drawnAt && at != drawnAt)
				++traced;
			else
				std::printf("engine: shell map: frame %u: laser %u at (%.2f, %.2f), drawn at (%.2f, %.2f): not at two Patriots\n", frame,
					laser->getID(), laser->getPosition()->x, laser->getPosition()->y, d->getPosition()->x, d->getPosition()->y);
		}
		if (traced == 0)
			return false;
		++s_shellMapPatriot;
		++s_shellMapFrames[frame];
		return true;
	}
	if (std::strstr(message, kShellMapAssertions[1]))
	{
		// The unit whose update raised it: immobile and attacking.
		// (Its object: the one among whose behaviour modules it is.)
		UpdateModulePtr current = TheGameLogic->*curUpdateModuleMember(CurUpdateModuleTag());
		const BehaviorModule *module = current ? dynamic_cast<const BehaviorModule *>(current) : nullptr;
		const Object *o = nullptr;
		for (Object *candidate = module ? TheGameLogic->getFirstObject() : nullptr; candidate && !o; candidate = candidate->getNextObject())
			for (BehaviorModule **b = candidate->getBehaviorModules(); b && *b; ++b)
				if (*b == module)
				{
					o = candidate;
					break;
				}
		const AIUpdateInterface *ai = o ? o->getAI() : nullptr;
		const bool traced = o && !o->isMobile() && ai && ai->isAttacking();
		const std::string who = o ? std::string(o->getTemplate()->getName().str()) + " id " + std::to_string(unsigned(o->getID())) : "no unit";
		if (!traced)
		{
			std::printf("engine: shell map: frame %u: a state machine loop not traced: %s (mobile %d, attacking %d)\n", frame, who.c_str(),
				o ? int(o->isMobile()) : -1, ai ? int(ai->isAttacking()) : -1);
			return false;
		}
		++s_shellMapStateMachine;
		++s_shellMapFrames[frame];
		++s_shellMapLoopers[who];
		return true;
	}
	if (std::strstr(message, kShellMapAssertions[2]))
	{
		// The shroud initialized twice: W3DShroud::init's message exactly, only
		// while the shell map loads after a match was left (checkMatch), once
		// per match left.
		const char *text = std::strstr(message, "ASSERTION FAILURE: ");
		text = text ? text + std::strlen("ASSERTION FAILURE: ") : message;
		const int left = w3dframe::matchesLeft() + w3dframe::saveLoadMatchesLeft();
		if (!shroudPinAllows(message, TheGameLogic->isLoadingMap(), TheGameLogic->getGameMode(), s_shellMapShroud, left))
		{
			std::printf("engine: shell map: frame %u: the shroud assertion not traced: \"%s\" (loading a map %d, game mode %d, "
				"%d allowed before for %d match(es) left)\n", frame, text, int(TheGameLogic->isLoadingMap()),
				int(TheGameLogic->getGameMode()), s_shellMapShroud, left);
			return false;
		}
		++s_shellMapShroud;
		return true;
	}
	return false;
}
#endif

bool s_versionOk = false;	///< TheVersion is the game's (BuildVersion.h)

// Known gaps of the native headless engine (not the data), allowed over retail
// data but counted and reported, as they make the simulation differ from the
// Windows client's: logic reading W3D model bones that did not load (Weapon's
// projectile launch position, ParkingPlaceBehavior's parking bones). Since batch
// 14 the headless W3DModelDraw loads the models' bones (HeadlessDevice/
// HeadlessW3D.h), so a run over retail data should report none; one that does
// names a model or bone the headless loader missed.
const char *const kNativeGapAssertions[] = {
	"ProjectileLaunchPos",
	"Could not get bone!",
};
const int kNativeGapCount = int(sizeof(kNativeGapAssertions) / sizeof(kNativeGapAssertions[0]));
int s_nativeGapAssertions = 0;
bool s_afterMismatch = false;			///< a replay's simulation has left the recorded game
int s_assertionsAfterMismatch = 0;
int s_nativeGapSeen[kNativeGapCount] = {};
bool s_retail = false;
// --asset-baseline FILE: the asset errors (above) and model names without a
// prototype the retail data is known to raise, one per line; any other fails.
std::string s_assetBaseline;
std::vector<std::string> s_assetErrors;	///< distinct, in first-seen order

void recordAssetError(const std::string &error)
{
	if (std::find(s_assetErrors.begin(), s_assetErrors.end(), error) == s_assetErrors.end())
		s_assetErrors.push_back(error);
}
#ifdef DEBUG_CRASHING
const bool kAssertionsCompiled = true;
#else
const bool kAssertionsCompiled = false;
#endif

int s_assertions = 0;
int s_unexpectedAssertions = 0;
std::map<std::string, int> s_unexpectedTexts;	///< how often each (the self-tests' too), listed when the run fails
std::vector<std::string> s_unexpectedOrder;
bool s_inInit = false;
// --allow-assertion (batch 49): the retail data's own in one recorded game.
struct PinnedAssertion
{
	std::string text;
	int count, seen;
};
std::vector<PinnedAssertion> s_pinnedAssertions;

// Every DEBUG_CRASH and release crash reaches this handler first. An assertion
// (DEBUG_CRASHING builds) is logged and counted, and the engine continues; a
// release crash then ends the process (_exit), so the report is written here.
void crashHandler(const char *message)
{
	const bool assertion = std::strncmp(message, "ASSERTION FAILURE", 17) == 0;
#ifdef RTS_HAVE_BACKTRACE
	// RTS_ASSERT_BACKTRACE=substring: the call stack of matching assertions.
	if (const char *wanted = std::getenv("RTS_ASSERT_BACKTRACE"))
	{
		if (std::strstr(message, wanted) != nullptr)
		{
			void *frames[64];
			const int count = backtrace(frames, 64);
			backtrace_symbols_fd(frames, count, 1);
		}
	}
#endif
#if !defined(RTS_NATIVE_W3D_CLIENT)
	// The damaged files' cases: an assertion may tell of the damage; counted there.
	if (assertion && damaged::assertion(message))
		return;
#endif
	if (assertion)
	{
		++s_assertions;
		bool expected = false;
		if (s_afterMismatch)
		{
			// The simulation no longer follows the recorded game, so the recorded
			// commands meet other states; these are counted, not judged.
			expected = true;
			++s_assertionsAfterMismatch;
		}
		else if (s_retail)
		{
			for (const char *e : kRetailAssertions)
				expected = expected || std::strstr(message, e) != nullptr;
			for (PinnedAssertion &pin : s_pinnedAssertions)
				if (!expected && std::strstr(message, pin.text.c_str()) != nullptr)
					expected = ++pin.seen <= pin.count;
#if defined(RTS_NATIVE_W3D_CLIENT)
			if (!expected && s_menuRun && shellMapPin(message))
				expected = true, ++s_shellMapAssertions;
			for (auto &allowed : s_allowedAssertions)
				if (!expected && allowed.second > 0 && std::strstr(message, allowed.first.c_str()) != nullptr)
					expected = true, --allowed.second, ++s_allowedSeen;
#endif
			if (!expected && std::strstr(message, kTeardownDoorsAssertion) != nullptr && TheGameLogic != nullptr &&
				(TheGameLogic->isClearingGameData() || saveload::inGameStateCall()))
				expected = true, ++s_teardownDoorsAssertions;
			for (const char *e : kNoCurrentStateAssertions)
				if (!expected && std::strstr(message, e) != nullptr && saveload::inGameStateCall())
					expected = true, ++s_noCurrentStateAssertions;
			if (!expected && std::strstr(message, kStatelessUpdateAssertion) != nullptr && statelessAiUpdating())
				expected = true, ++s_statelessUpdateAssertions;
			if (!expected && std::strstr(message, kIdleDeliveryAssertion) != nullptr && idleDeliveryUpdating())
				expected = true, ++s_idleDeliveryAssertions;
			if (!expected && std::strstr(message, kBonelessLaunchAssertion) != nullptr && bonelessLauncherUpdating())
				expected = true, ++s_bonelessLaunchAssertions;
			if (!expected && std::strstr(message, kTunnelGuardLoopAssertion) != nullptr && saveload::scriptTunnelGuardOrder() != nullptr)
				expected = true, ++s_tunnelGuardLoopAssertions;
			for (int g = 0; g < kNativeGapCount && !expected; ++g)
				if (std::strstr(message, kNativeGapAssertions[g]) != nullptr)
					++s_nativeGapSeen[g];
			for (const char *e : kNativeGapAssertions)
				if (!expected && std::strstr(message, e) != nullptr)
					expected = true, ++s_nativeGapAssertions;
		}
		else
		for (ExpectedAssertion &e : kExpectedAssertions)
		{
			if (std::strstr(message, e.message) != nullptr)
			{
				++e.seen;
				expected = true;
				break;
			}
		}
		if (!expected && ++s_unexpectedTexts[message] == 1)
			s_unexpectedOrder.push_back(message);
		if (!expected)
			++s_unexpectedAssertions;
	}
	std::printf("engine: %s %s GameEngine::init: %s\n", assertion ? "assertion" : "crash",
		s_inInit ? "during" : "after", message);
	if (!assertion)
		reportSubsystems();
}

// The synthetic data: the INI CRC reference's inputs plus what the startup
// stages after them read. Missing optional data stays missing.
const char kGameLOD[] =
	"StaticGameLOD Low\r\n  MaxParticleCount = 1234\r\nEnd\r\n"
	"DynamicGameLOD Low\r\n  MinimumFPS = 10\r\nEnd\r\n";
const char kGameLODPresets[] = "LODPreset Low P3 800 TNT2 128\r\n";
const char kLanguage[] =
	"Language\r\n  UnicodeFontName = \"Arial Unicode MS\"\r\n  DefaultWindowFont = \"Times New Roman\" 12 Yes\r\nEnd\r\n";
const char kAudioSettings[] =
	"AudioSettings\r\n  AudioRoot = Data\\Audio\r\n  SoundsFolder = Sounds\r\n  SoundsExtension = wav\r\nEnd\r\n";
const char kMiscAudio[] = "MiscAudio\r\nEnd\r\n";
const char kWeapon[] =
	"Weapon NativeGun\r\n"
	"  PrimaryDamage = 10.0\r\n"
	"  PrimaryDamageRadius = 0.0\r\n"
	"  AttackRange = 100.0\r\n"
	"  DamageType = ARMOR_PIERCING\r\n"
	"  DeathType = NORMAL\r\n"
	"  WeaponSpeed = 999999.0\r\n"
	"  DelayBetweenShots = 1000\r\n"
	"  ClipSize = 0\r\n"
	"End\r\n"
	// PhysicsBehavior's crash weapons, which retail data defines.
	"Weapon VehicleCrashesIntoBuildingWeapon\r\n"
	"  PrimaryDamage = 50.0\r\n"
	"  DamageType = CRUSH\r\n"
	"End\r\n"
	"Weapon VehicleCrashesIntoNonBuildingWeapon\r\n"
	"  PrimaryDamage = 50.0\r\n"
	"  DamageType = CRUSH\r\n"
	"End\r\n";
const char kArmor[] =
	"Armor NativeArmor\r\n"
	"  Armor = DEFAULT 100%\r\n"
	"End\r\n";
const char kLocomotor[] =
	"Locomotor NativeWheels\r\n"
	"  Surfaces = GROUND\r\n"
	"  Speed = 30\r\n"
	"  SpeedDamaged = 20\r\n"
	"  TurnRate = 90\r\n"
	"  Acceleration = 50\r\n"
	"  Braking = 50\r\n"
	"  MinTurnSpeed = 10\r\n"
	"  ZAxisBehavior = NO_Z_MOTIVE_FORCE\r\n"
	"  Appearance = FOUR_WHEELS\r\n"
	"End\r\n";
const char kObjects[] =
	// Scale: ThingTemplate's constructor leaves m_assetScale to the allocator's
	// zeroed memory, so an object without it has scale 0, and W3DModelDraw (and the
	// headless one) scales its bones to the origin. Retail objects set it.
	"Object NativeTestObject\r\n"
	"  Side = Native\r\n"
	"  Scale = 1.0\r\n"
	"  EditorSorting = VEHICLE\r\n"
	"  KindOf = SELECTABLE CAN_ATTACK VEHICLE\r\n"
	"  Draw = W3DTankDraw ModuleTag_01\r\n"
	"    OkToChangeModelColor = Yes\r\n"
	"    DefaultConditionState\r\n"
	"      Model = NVTank\r\n"
	"      Turret = Turret\r\n"
	"      WeaponFireFXBone = PRIMARY WeaponA\r\n"
	"      WeaponLaunchBone = PRIMARY WeaponA\r\n"
	"    End\r\n"
	"    ConditionState = REALLYDAMAGED\r\n"
	"      Model = NVTank_D\r\n"
	"    End\r\n"
	"    ExtraPublicBone = TurretBox\r\n"
	"    TreadAnimationRate = 2.0\r\n"
	"  End\r\n"
	"  Body = ActiveBody ModuleTag_02\r\n"
	"    MaxHealth = 300.0\r\n"
	"    InitialHealth = 300.0\r\n"
	"  End\r\n"
	"  WeaponSet\r\n"
	"    Conditions = None\r\n"
	"    Weapon = PRIMARY NativeGun\r\n"
	"  End\r\n"
	"  ArmorSet\r\n"
	"    Conditions = None\r\n"
	"    Armor = NativeArmor\r\n"
	"  End\r\n"
	"  Behavior = AIUpdateInterface ModuleTag_03\r\n"
	"  End\r\n"
	"  Locomotor = SET_NORMAL NativeWheels\r\n"
	"  Behavior = PhysicsBehavior ModuleTag_04\r\n"
	"    Mass = 50.0\r\n"
	"  End\r\n"
	"  Geometry = BOX\r\n"
	"  GeometryMajorRadius = 10.0\r\n"
	"  GeometryMinorRadius = 5.0\r\n"
	"  GeometryHeight = 8.0\r\n"
	"  GeometryIsSmall = No\r\n"
	"End\r\n"
	// W3DModelDraw's state progression: MOVING (two barrels) is reached from the
	// default state (one) through a transition state (one), whose ONCE animation
	// must complete first (checkMap).
	"Object NativeTestTransition\r\n"
	"  EditorSorting = VEHICLE\r\n"
	"  Scale = 1.0\r\n"
	"  KindOf = VEHICLE\r\n"
	"  Draw = W3DModelDraw ModuleTag_01\r\n"
	"    DefaultConditionState\r\n"
	"      Model = NVTank\r\n"
	"      WeaponFireFXBone = PRIMARY WeaponA\r\n"
	"      WeaponLaunchBone = PRIMARY WeaponA\r\n"
	"      TransitionKey = TRANS_Still\r\n"
	"    End\r\n"
	"    ConditionState = MOVING\r\n"
	"      Model = NVTank2\r\n"
	"      WeaponFireFXBone = PRIMARY WeaponA\r\n"
	"      WeaponLaunchBone = PRIMARY WeaponA\r\n"
	"      TransitionKey = TRANS_Moving\r\n"
	"    End\r\n"
	"    TransitionState = TRANS_Still TRANS_Moving\r\n"
	"      Model = NVTank\r\n"
	"      Animation = NVTank.NVTurn\r\n"
	"      AnimationMode = ONCE\r\n"
	"      WeaponFireFXBone = PRIMARY WeaponA\r\n"
	"      WeaponLaunchBone = PRIMARY WeaponA\r\n"
	"    End\r\n"
	"  End\r\n"
	"  Body = ImmortalBody ModuleTag_02\r\n"
	"    MaxHealth = 1.0\r\n"
	"  End\r\n"
	"  WeaponSet\r\n"
	"    Conditions = None\r\n"
	"  End\r\n"
	"  ArmorSet\r\n"
	"    Conditions = None\r\n"
	"    Armor = NativeArmor\r\n"
	"  End\r\n"
	"  Geometry = CYLINDER\r\n"
	"  GeometryMajorRadius = 3.0\r\n"
	"  GeometryHeight = 4.0\r\n"
	"  GeometryIsSmall = No\r\n"
	"End\r\n"
	"Object NativeTestProp\r\n"
	"  EditorSorting = MISC_MAN_MADE\r\n"
	"  Scale = 1.0\r\n"
	"  Draw = W3DModelDraw ModuleTag_01\r\n"
	"    DefaultConditionState\r\n"
	"      Model = NVProp\r\n"
	"    End\r\n"
	"  End\r\n"
	"  Body = ImmortalBody ModuleTag_02\r\n"
	"    MaxHealth = 1.0\r\n"
	"  End\r\n"
	"  WeaponSet\r\n"
	"    Conditions = None\r\n"
	"  End\r\n"
	"  ArmorSet\r\n"
	"    Conditions = None\r\n"
	"    Armor = NativeArmor\r\n"
	"  End\r\n"
	"  Geometry = CYLINDER\r\n"
	"  GeometryMajorRadius = 3.0\r\n"
	"  GeometryHeight = 4.0\r\n"
	"  GeometryIsSmall = No\r\n"
	"End\r\n";

void writeFile(const std::filesystem::path &root, const std::string &name, const std::string &data)
{
	const std::filesystem::path path = root / name;
	std::filesystem::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary).write(data.data(), (std::streamsize)data.size());
}

std::string emptyCsf()
{
	std::string out;
	const UnsignedInt fields[] = { 0x43534620u /* "CSF " */, 3, 0, 0, 0, 0 };
	for (UnsignedInt v : fields)
		for (int shift = 0; shift < 32; shift += 8)
			out.push_back(char(v >> shift));
	return out;
}

// The game's texts with one text in them (its UTF-16 units are stored
// inverted). Without any the game has no texts at all, a map's own included.
std::string oneTextCsf()
{
	const std::string label = "GUI:NativeText", text = "Native text";
	std::string out;
	const auto number = [&out](UnsignedInt v) {
		for (int shift = 0; shift < 32; shift += 8)
			out.push_back(char(v >> shift));
	};
	for (UnsignedInt v : { 0x43534620u /* "CSF " */, 3u, 1u, 1u, 0u, 0u, 0x4C424C20u /* "LBL " */, 1u, UnsignedInt(label.size()) })
		number(v);
	out += label;
	number(0x53545220u /* "STR " */);
	number(UnsignedInt(text.size()));
	for (char c : text)
		out.push_back(char(~c)), out.push_back(char(0xFF));
	return out;
}

// A .w3d file (little-endian chunks): a hierarchy of three pivots (the root,
// TURRET at (1, 0, 2) turned 90 degrees about z, WEAPONA01 at (3, 0, 0.5) on
// the turret), an HLod NAME on it whose one sub-object, the collision box
// NAME.TURRETBOX, sits on the turret, and that box. Without hierarchy: a mesh
// header alone (a render object without bones). With two barrels a fourth
// pivot, WEAPONA02 at (3, 1, 0.5) on the turret.
struct W3DWriter
{
	std::string out;
	void u32(UnsignedInt v) { for (int i = 0; i < 4; ++i) out.push_back(char(v >> (8 * i))); }
	void f32(float f) { UnsignedInt v; std::memcpy(&v, &f, 4); u32(v); }
	void name(const std::string &n, size_t size) { std::string f = n; f.resize(size, '\0'); out += f; }
	void chunk(UnsignedInt id, const std::string &body, bool container)
	{
		u32(id);
		u32(UnsignedInt(body.size()) | (container ? 0x80000000u : 0u));
		out += body;
	}
};

std::string syntheticW3D(const std::string &modelName, bool hierarchy, int barrels = 1)
{
	W3DWriter file;
	if (!hierarchy)
	{
		W3DWriter header;
		header.u32(0x00040002); header.u32(0);
		header.name(modelName, 16); header.name("", 16);
		for (int i = 0; i < 9; ++i) header.u32(0);
		for (int i = 0; i < 10; ++i) header.f32(0.0f);
		W3DWriter mesh;
		mesh.chunk(0x1F, header.out, false);			// W3D_CHUNK_MESH_HEADER3
		file.chunk(0x0, mesh.out, true);					// W3D_CHUNK_MESH
		return file.out;
	}
	W3DWriter header;
	header.u32(0x00040001); header.name(modelName, 16); header.u32(barrels == 2 ? 4 : 3);
	header.f32(0); header.f32(0); header.f32(0);
	W3DWriter pivots;
	auto pivot = [&pivots](const char *n, UnsignedInt parent, float x, float y, float z, float qz, float qw) {
		pivots.name(n, 16); pivots.u32(parent);
		pivots.f32(x); pivots.f32(y); pivots.f32(z);
		pivots.f32(0); pivots.f32(0); pivots.f32(0);
		pivots.f32(0); pivots.f32(0); pivots.f32(qz); pivots.f32(qw);
	};
	pivot("RootTransform", 0xffffffffu, 0, 0, 0, 0, 1);
	pivot("TURRET", 0, 1, 0, 2, 0.70710678f, 0.70710678f);
	pivot("WEAPONA01", 1, 3, 0, 0.5f, 0, 1);
	if (barrels == 2)
		pivot("WEAPONA02", 1, 3, 1, 0.5f, 0, 1);
	W3DWriter tree;
	tree.chunk(0x101, header.out, false);					// W3D_CHUNK_HIERARCHY_HEADER
	tree.chunk(0x102, pivots.out, false);					// W3D_CHUNK_PIVOTS
	file.chunk(0x100, tree.out, true);						// W3D_CHUNK_HIERARCHY

	const std::string boxName = modelName + ".TURRETBOX";
	W3DWriter hlodHeader;
	hlodHeader.u32(0x00010000); hlodHeader.u32(1); hlodHeader.name(modelName, 16); hlodHeader.name(modelName, 16);
	W3DWriter arrayHeader;
	arrayHeader.u32(1); arrayHeader.f32(0.0f);
	W3DWriter sub;
	sub.u32(1); sub.name(boxName, 32);
	W3DWriter lod;
	lod.chunk(0x703, arrayHeader.out, false);			// W3D_CHUNK_HLOD_SUB_OBJECT_ARRAY_HEADER
	lod.chunk(0x704, sub.out, false);							// W3D_CHUNK_HLOD_SUB_OBJECT
	W3DWriter hlod;
	hlod.chunk(0x701, hlodHeader.out, false);			// W3D_CHUNK_HLOD_HEADER
	hlod.chunk(0x702, lod.out, true);							// W3D_CHUNK_HLOD_LOD_ARRAY
	file.chunk(0x700, hlod.out, true);						// W3D_CHUNK_HLOD

	W3DWriter box;
	box.u32(0x00010000); box.u32(0); box.name(boxName, 32); box.u32(0);
	for (int i = 0; i < 6; ++i) box.f32(1.0f);
	file.chunk(0x740, box.out, false);						// W3D_CHUNK_BOX
	return file.out;
}

// A bridge model for W3DBridge::load's section search: pivots A, B, C at x =
// 1, 2, 3, and an HLod NVBRIDGE whose sub-objects, in order, are the boxes
// NVBRIDGE.BRIDGE_LEFT (on A), NVBRIDGE.BRIDGE_LEFT01 (on B) and
// NVBRIDGE.BRIDGE_LEFTX (on C).
std::string syntheticBridgeW3D()
{
	W3DWriter file;
	W3DWriter header;
	header.u32(0x00040001); header.name("NVBRIDGE", 16); header.u32(4);
	header.f32(0); header.f32(0); header.f32(0);
	W3DWriter pivots;
	auto pivot = [&pivots](const char *n, UnsignedInt parent, float x) {
		pivots.name(n, 16); pivots.u32(parent);
		pivots.f32(x); pivots.f32(0); pivots.f32(0);
		pivots.f32(0); pivots.f32(0); pivots.f32(0);
		pivots.f32(0); pivots.f32(0); pivots.f32(0); pivots.f32(1);
	};
	pivot("RootTransform", 0xffffffffu, 0);
	pivot("A", 0, 1);
	pivot("B", 0, 2);
	pivot("C", 0, 3);
	W3DWriter tree;
	tree.chunk(0x101, header.out, false);
	tree.chunk(0x102, pivots.out, false);
	file.chunk(0x100, tree.out, true);
	const char *const names[] = { "NVBRIDGE.BRIDGE_LEFT", "NVBRIDGE.BRIDGE_LEFT01", "NVBRIDGE.BRIDGE_LEFTX" };
	W3DWriter hlodHeader;
	hlodHeader.u32(0x00010000); hlodHeader.u32(1); hlodHeader.name("NVBRIDGE", 16); hlodHeader.name("NVBRIDGE", 16);
	W3DWriter arrayHeader;
	arrayHeader.u32(3); arrayHeader.f32(0.0f);
	W3DWriter lod;
	lod.chunk(0x703, arrayHeader.out, false);
	for (int i = 0; i < 3; ++i)
	{
		W3DWriter sub;
		sub.u32(UnsignedInt(i + 1)); sub.name(names[i], 32);
		lod.chunk(0x704, sub.out, false);
	}
	W3DWriter hlod;
	hlod.chunk(0x701, hlodHeader.out, false);
	hlod.chunk(0x702, lod.out, true);
	file.chunk(0x700, hlod.out, true);
	for (const char *n : names)
	{
		W3DWriter box;
		box.u32(0x00010000); box.u32(0); box.name(n, 32); box.u32(0);
		for (int i = 0; i < 6; ++i) box.f32(1.0f);
		file.chunk(0x740, box.out, false);
	}
	return file.out;
}

// A .w3d file with one animation (W3D_CHUNK_ANIMATION: its header only, no
// channels) of HIERARCHY, named HIERARCHY.NAME once loaded.
std::string syntheticAnimation(const std::string &name, const std::string &hierarchy, UnsignedInt frames, UnsignedInt rate)
{
	W3DWriter header;
	header.u32(0x00040001); header.name(name, 16); header.name(hierarchy, 16); header.u32(frames); header.u32(rate);
	W3DWriter anim;
	anim.chunk(0x201, header.out, false);					// W3D_CHUNK_ANIMATION_HEADER
	W3DWriter file;
	file.chunk(0x200, anim.out, true);						// W3D_CHUNK_ANIMATION
	return file.out;
}

void writeFixture(const std::filesystem::path &root)
{
	// The models the synthetic objects name, as W3DFileSystem finds them.
	writeFile(root, "Art/W3D/nvtank.w3d", syntheticW3D("NVTANK", true));
	writeFile(root, "Art/W3D/nvtank_d.w3d", syntheticW3D("NVTANK_D", true));
	writeFile(root, "Art/W3D/nvprop.w3d", syntheticW3D("NVPROP", false));
	writeFile(root, "Art/W3D/nvtank2.w3d", syntheticW3D("NVTANK2", true, 2));
	writeFile(root, "Art/W3D/nvturn.w3d", syntheticAnimation("NVTURN", "NVTANK", 10, 30));
	writeFile(root, "Art/W3D/nvbridge.w3d", syntheticBridgeW3D());
	for (const xfer_crc_inputs::IniFile &file : xfer_crc_inputs::kIniFiles)
		writeFile(root, std::string("Data/INI/") + file.name, std::string(file.data, file.size));
	writeFile(root, "Data/INI/GameLOD.ini", kGameLOD);
	writeFile(root, "Data/INI/GameLODPresets.ini", kGameLODPresets);
	writeFile(root, "Data/English/Generals.csf", emptyCsf());
	writeFile(root, "Data/INI/AudioSettings.ini", kAudioSettings);
	writeFile(root, "Data/INI/MiscAudio.ini", kMiscAudio);
	for (const char *name : { "Music", "SoundEffects", "Speech", "Voice" })
	{
		writeFile(root, std::string("Data/INI/Default/") + name + ".ini", "; synthetic\r\n");
		writeFile(root, std::string("Data/INI/") + name + ".ini", "; synthetic\r\n");
	}
	writeFile(root, "Data/INI/GameDataDebug.ini", "GameData\r\nEnd\r\n");
	// What GameEngine::init loads after GameLOD, present and empty unless noted:
	// the template stores, AI, crates, the client's INI (draw groups, 2D
	// animations, header templates, window transitions, shell and control bar
	// schemes, in-game UI, command buttons and sets, challenge mode, videos,
	// campaigns, EVA) and the command map. These were found by running init
	// until it stopped at the next missing file.
	for (const char *name : { "Default/FXList", "FXList", "Default/ObjectCreationList",
		"ObjectCreationList", "Default/SpecialPower", "SpecialPower", "DamageFX",
		"Default/Object", "Default/AIData", "AIData", "Default/Crate", "Crate", "ParticleSystem",
		"DrawGroupInfo", "Animation2D", "WindowTransitions", "Default/ShellMenuScheme", "ShellMenuScheme",
		"InGameUI", "Default/CommandButton", "CommandButton", "CommandSet", "Default/ControlBarScheme",
		"ChallengeMode", "Default/Video", "Video", "Campaign", "Eva", "CommandMap", "CommandMapDebug" })
		writeFile(root, std::string("Data/INI/") + name + ".ini", "; synthetic\r\n");
	for (const char *name : { "HeaderTemplate", "CommandMap" })
		writeFile(root, std::string("Data/english/") + name + ".ini", "; synthetic\r\n");
	writeFile(root, "Data/english/Language.ini", kLanguage);
	// One control bar scheme, as retail data always has: without it
	// ControlBarSchemeManager::init asserts that the list it just read is empty.
	writeFile(root, "Data/INI/ControlBarScheme.ini",
		"ControlBarScheme NativeTest8x6\r\n  ScreenCreationRes X:800 Y:600\r\n  Side Observer\r\nEnd\r\n");
	// Retail-like objects: a vehicle with a W3D draw module (the headless module
	// factory registers null draw modules under the W3D names), a body, a weapon,
	// an armor set, a locomotor, AI and physics; and a prop with only a draw
	// module. ThingFactory::reset (the end of init) also needs at least one.
	writeFile(root, "Data/INI/Weapon.ini", kWeapon);
	writeFile(root, "Data/INI/Armor.ini", kArmor);
	writeFile(root, "Data/INI/Locomotor.ini", kLocomotor);
	writeFile(root, "Data/INI/Object.ini", kObjects);
}

// The damaged files' fixture (damaged_files.h): what a skirmish needs besides,
// for a replay to damage: the factions startSkirmish names and their building.
void writeSkirmishFixture(const std::filesystem::path &root)
{
	std::string factions;
	for (const xfer_crc_inputs::IniFile &file : xfer_crc_inputs::kIniFiles)
		if (std::strcmp(file.name, "PlayerTemplate.ini") == 0)
			factions.assign(file.data, file.size);
	for (const char *name : { "America", "China" })
		factions += std::string("PlayerTemplate Faction") + name + "\r\n  Side = " + name + "\r\n  BaseSide = " + name +
			"\r\n  PlayableSide = Yes\r\n  StartMoney = 10000\r\n  PreferredColor = R:0 G:255 B:0\r\n"
			"  StartingBuilding = NativeCommandCenter\r\n  StartingUnit0 = NativeTestObject\r\nEnd\r\n";
	writeFile(root, "Data/INI/PlayerTemplate.ini", factions);
	writeFile(root, "Data/INI/DamageFX.ini", "DamageFX NativeDamageFX\r\n  ThrottleTime = DEFAULT 100\r\nEnd\r\n");
	// What the game looks up by name: a rally point's check of the way to it.
	std::string human = kLocomotor;
	human.replace(human.find("NativeWheels"), std::strlen("NativeWheels"), "BasicHumanLocomotor");
	writeFile(root, "Data/INI/Locomotor.ini", std::string(kLocomotor) + human);
	writeFile(root, "Data/INI/Object.ini", std::string(kObjects) +
		"Object NativeCommandCenter\r\n"
		"  Side = Native\r\n"
		"  EditorSorting = STRUCTURE\r\n"
		"  Scale = 1.0\r\n"
		"  KindOf = SELECTABLE STRUCTURE IMMOBILE COMMANDCENTER MP_COUNT_FOR_VICTORY SCORE\r\n"
		"  ArmorSet\r\n"
		"    Conditions = None\r\n"
		"    Armor = NativeArmor\r\n"
		"    DamageFX = NativeDamageFX\r\n"
		"  End\r\n"
		"  Draw = W3DModelDraw ModuleTag_01\r\n"
		"    DefaultConditionState\r\n"
		"      Model = NVProp\r\n"
		"    End\r\n"
		"  End\r\n"
		"  Body = StructureBody ModuleTag_02\r\n"
		"    MaxHealth = 1000.0\r\n"
		"    InitialHealth = 1000.0\r\n"
		"  End\r\n"
		"  Geometry = BOX\r\n"
		"  GeometryMajorRadius = 15.0\r\n"
		"  GeometryMinorRadius = 15.0\r\n"
		"  GeometryHeight = 10.0\r\n"
		"  GeometryIsSmall = No\r\n"
		"End\r\n");
}

// The synthetic map. Heights rise 2 per vertex along x (10 + 2x), so the
// ground height is exact anywhere inside: (10 + 2 * (x / MAP_XY_FACTOR + border)) *
// MAP_HEIGHT_SCALE. Cell (8, 8) of the bordered grid is flagged as a cliff.
// The terrain is NativeGrass but for a NativeCliff patch (bordered x 10-13,
// y 2-4: not symmetric, so swapped coordinates find grass).
const int kMapSize = 16;
const int kMapBorder = 2;
const int kCliffCell = 8;
int mapHeightSample(int x, int /*y*/) { return 10 + 2 * x; }

// FULL (the damaged files' base, damaged_files.h): also a name, a trigger area
// and a water area, start positions, and SCRIPTS, the chunks in the first
// player's script list.
std::string syntheticMap(bool full = false, const std::function<void(ChunkWriter &)> &scripts = {})
{
	ChunkWriter w;
	const int dataSize = kMapSize * kMapSize;
	w.openChunk("HeightMapData", K_HEIGHT_MAP_VERSION_4);
	w.i32(kMapSize);
	w.i32(kMapSize);
	w.i32(kMapBorder);
	w.i32(1);
	w.i32(kMapSize - 2 * kMapBorder);
	w.i32(kMapSize - 2 * kMapBorder);
	w.i32(dataSize);
	for (int y = 0; y < kMapSize; ++y)
		for (int x = 0; x < kMapSize; ++x)
			w.byte(int8_t(mapHeightSample(x, y)));
	w.closeChunk();

	w.openChunk("BlendTileData", K_BLEND_TILE_VERSION_8);
	w.i32(dataSize);
	std::vector<int16_t> tiles(dataSize, 0);
	for (int y = 2; y <= 4; ++y)
		for (int x = 10; x <= 13; ++x)
			tiles[y * kMapSize + x] = 1 << 2; // tile 1 (four grid cells to a tile): NativeCliff's
	w.bytes(tiles.data(), tiles.size() * sizeof(int16_t));
	const std::vector<int16_t> zeros(dataSize, 0);
	for (int array = 0; array < 3; ++array) // blends, extra blends, cliff info
		w.bytes(zeros.data(), zeros.size() * sizeof(int16_t));
	const int flipStateWidth = (kMapSize + 7) / 8;
	std::vector<uint8_t> cliffs(kMapSize * flipStateWidth, 0);
	cliffs[kCliffCell * flipStateWidth + (kCliffCell >> 3)] |= uint8_t(1 << (kCliffCell & 7));
	w.bytes(cliffs.data(), cliffs.size());
	w.i32(2); // bitmap tiles
	w.i32(1); // blended tiles (the implied transparent one)
	w.i32(1); // cliff infos (the default one)
	w.i32(2); // texture classes: first tile, tiles, width, legacy, name
	w.i32(0); w.i32(1); w.i32(1); w.i32(0); w.string("NativeGrass");
	w.i32(1); w.i32(1); w.i32(1); w.i32(0); w.string("NativeCliff");
	w.i32(0); // edge tiles
	w.i32(0); // edge texture classes
	w.closeChunk();

	w.openChunk("WorldInfo", K_WORLDDICT_VERSION_1);
	if (full)
		w.dict({ ChunkWriter::integer("weather", 0), ChunkWriter::wide("mapName", "Native Test") });
	else
		w.dict({ ChunkWriter::integer("weather", 0) });
	w.closeChunk();

	w.openChunk("SidesList", 3 /* K_SIDES_DATA_VERSION_3 */);
	w.i32(2);
	w.dict({ ChunkWriter::text("playerName", ""), ChunkWriter::boolean("playerIsHuman", false),
		ChunkWriter::wide("playerDisplayName", "Neutral"), ChunkWriter::text("playerFaction", ""),
		ChunkWriter::text("playerAllies", ""), ChunkWriter::text("playerEnemies", "") });
	w.i32(0); // build list
	w.dict({ ChunkWriter::text("playerName", "ThePlayer"), ChunkWriter::boolean("playerIsHuman", true),
		ChunkWriter::wide("playerDisplayName", "The Player"), ChunkWriter::text("playerFaction", "FactionNative"),
		ChunkWriter::text("playerAllies", ""), ChunkWriter::text("playerEnemies", "") });
	w.i32(0);
	w.i32(2); // teams
	w.dict({ ChunkWriter::text("teamName", "team"), ChunkWriter::text("teamOwner", ""),
		ChunkWriter::boolean("teamIsSingleton", true) });
	w.dict({ ChunkWriter::text("teamName", "teamThePlayer"), ChunkWriter::text("teamOwner", "ThePlayer"),
		ChunkWriter::boolean("teamIsSingleton", true) });
	if (full)
	{
		w.openChunk("PlayerScriptsList", 1);
		for (int side = 0; side < 2; ++side)
		{
			w.openChunk("ScriptList", 1);
			if (side == 1 && scripts)
				scripts(w);
			w.closeChunk();
		}
		w.closeChunk();
	}
	w.closeChunk();

	w.openChunk("ObjectsList", K_OBJECTS_VERSION_3);
	struct Placed { float x, y; const char *name; std::vector<ChunkWriter::Value> dict; };
	std::vector<Placed> objects = {
		{ 35.0f, 40.0f, "NativeTestObject", { ChunkWriter::text("originalOwner", "teamThePlayer") } },
		{ 55.0f, 45.0f, "NativeTestProp", { ChunkWriter::text("originalOwner", "team") } },
		{ 20.0f, 20.0f, "*Waypoints/Waypoint",
			{ ChunkWriter::integer("waypointID", 1), ChunkWriter::text("waypointName", "NativeWaypointA") } },
		{ 80.0f, 60.0f, "*Waypoints/Waypoint",
			{ ChunkWriter::integer("waypointID", 2), ChunkWriter::text("waypointName", "NativeWaypointB") } },
	};
	if (full)
	{
		objects.push_back({ 30.0f, 70.0f, "*Waypoints/Waypoint",
			{ ChunkWriter::integer("waypointID", 3), ChunkWriter::text("waypointName", "Player_1_Start") } });
		objects.push_back({ 90.0f, 30.0f, "*Waypoints/Waypoint",
			{ ChunkWriter::integer("waypointID", 4), ChunkWriter::text("waypointName", "Player_2_Start") } });
		objects.push_back({ 60.0f, 60.0f, "*Waypoints/Waypoint",
			{ ChunkWriter::integer("waypointID", 5), ChunkWriter::text("waypointName", "InitialCameraPosition") } });
		objects.push_back({ 45.0f, 60.0f, "NativeTestObject", { ChunkWriter::text("originalOwner", "teamThePlayer"),
			ChunkWriter::text("objectName", "NativeUnit"), ChunkWriter::integer("objectInitialHealth", 50),
			ChunkWriter::integer("objectVeterancy", 1), ChunkWriter::boolean("objectSelectable", true) } });
	}
	for (const Placed &o : objects)
	{
		w.openChunk("Object", K_OBJECTS_VERSION_3);
		w.real(o.x);
		w.real(o.y);
		w.real(0.0f);
		w.real(0.0f); // angle
		w.i32(0); // flags
		w.string(o.name);
		w.dict(o.dict);
		w.closeChunk();
	}
	w.closeChunk();

	w.openChunk("WaypointsList", K_WAYPOINTS_VERSION_1);
	w.i32(1);
	w.i32(1);
	w.i32(2);
	w.closeChunk();

	w.openChunk("GlobalLighting", K_LIGHTING_VERSION_3);
	w.i32(TIME_OF_DAY_AFTERNOON);
	for (int t = 0; t < 4; ++t)
		for (int light = 0; light < 6; ++light) // terrain, object, 2 more object, 2 more terrain
			for (int v = 0; v < 9; ++v)
				w.real(v == 8 ? -1.0f : 0.5f);
	w.i32(0x7f000000); // shadow color
	w.closeChunk();
	if (full)
	{
#if RTS_GENERALS && RETAIL_COMPATIBLE_DATA
		const bool layers = false; // as the game writes them: a retail Generals misreads version 4
		w.openChunk("PolygonTriggers", K_TRIGGERS_VERSION_3);
#else
		const bool layers = true;
		w.openChunk("PolygonTriggers", K_TRIGGERS_VERSION_4);
#endif
		w.i32(2);
		for (int t = 0; t < 2; ++t)
		{
			w.string(t == 0 ? "NativeArea" : "NativeWater");
			if (layers)
				w.string("");
			w.i32(t + 1);
			w.byte(int8_t(t)); // a water area
			w.byte(0);
			w.i32(0);
			w.i32(4);
			const int corners[4][2] = { { 10, 10 }, { 50, 10 }, { 50, 50 }, { 10, 50 } };
			for (const int (&corner)[2] : corners)
				w.i32(corner[0] + 50 * t), w.i32(corner[1]), w.i32(7);
		}
		w.closeChunk();
	}
	return w.file();
}

#if RTS_GENERALS && RETAIL_COMPATIBLE_CRC
namespace
{
/// Batch 51d: an area the misread made past the end of the file keeps its
/// repeated last point once with a count (PolygonTrigger's m_repeats). Each
/// such area of the map against a copy with every point made: what the game
/// asks of an area (the points, their count, validity, radius, center, and
/// whether points are inside), and the edits (TerrainLogic::setWaterHeight's
/// heights, a point set, added, inserted, deleted) on both. One line:
/// "areas: compact N, checks K, differ D" (retail_v4_maps.sh wants D = 0).
struct AreaCompare
{
	long long checks = 0, differ = 0;
	char first[200] = "";
	void check(bool same, const char *what, Int area)
	{
		++checks;
		if (!same && differ++ == 0)
			std::snprintf(first, sizeof(first), "area %d: %s", area, what);
	}
};

PolygonTrigger *copyArea(const PolygonTrigger &from, bool expanded)
{
	PolygonTrigger *to = newInstance(PolygonTrigger)(16);
	const Int n = expanded ? from.getNumPoints() : from.getStoredPointsNative();
	for (Int i = 0; i < n; ++i)
		to->addPoint(*from.getPoint(i));
	if (!expanded)
		to->setRepeatsNative(from.getRepeatsNative());
	return to;
}

bool samePoint(const ICoord3D &a, const ICoord3D &b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

void compareAreas(const PolygonTrigger &c, const PolygonTrigger &e, Int area, const char *step, AreaCompare &out)
{
	char what[160];
	std::snprintf(what, sizeof(what), "%s: the number of points", step);
	out.check(c.getNumPoints() == e.getNumPoints(), what, area);
	const Int n = e.getNumPoints();
	bool points = true;
	for (Int i = -2; i < n + 2 && points; ++i)
		points = samePoint(*c.getPoint(i), *e.getPoint(i));
	std::snprintf(what, sizeof(what), "%s: a point", step);
	out.check(points, what, area);
	std::snprintf(what, sizeof(what), "%s: isValid", step);
	out.check(c.isValid() == e.isValid(), what, area);
	const Real rc = c.getRadius(), re = e.getRadius();
	std::snprintf(what, sizeof(what), "%s: the radius", step);
	out.check(std::memcmp(&rc, &re, sizeof(rc)) == 0, what, area);
	Coord3D cc, ce;
	c.getCenterPoint(&cc);
	e.getCenterPoint(&ce);
	std::snprintf(what, sizeof(what), "%s: the center", step);
	out.check(std::memcmp(&cc, &ce, sizeof(cc)) == 0, what, area);
	// Points to test: each stored point and its neighbours, the corners of the
	// points' box and past them, and points across the box (an LCG).
	std::vector<ICoord3D> probes;
	ICoord3D lo = *c.getPoint(0), hi = lo;
	for (Int i = 0; i < c.getStoredPointsNative() && i < 12; ++i)
	{
		const ICoord3D p = *c.getPoint(i);
		for (int d = 0; d < 5; ++d)
		{
			ICoord3D q = p;
			q.x += d == 1 ? 1 : d == 2 ? -1 : 0;
			q.y += d == 3 ? 1 : d == 4 ? -1 : 0;
			probes.push_back(q);
		}
	}
	for (Int i = 0; i < c.getStoredPointsNative(); ++i)
	{
		const ICoord3D p = *c.getPoint(i);
		lo.x = std::min(lo.x, p.x), lo.y = std::min(lo.y, p.y), hi.x = std::max(hi.x, p.x), hi.y = std::max(hi.y, p.y);
	}
	for (Int k = 0; k < 4; ++k)
		for (Int d = -1; d <= 1; ++d)
		{
			ICoord3D q = { (k & 1 ? hi.x : lo.x) + d, (k & 2 ? hi.y : lo.y) + d, 0 };
			probes.push_back(q);
		}
	UnsignedInt seed = 0x51D0u + UnsignedInt(area);
	const long long w = (long long)hi.x - lo.x + 3, h = (long long)hi.y - lo.y + 3;
	for (int k = 0; k < 24; ++k)
	{
		seed = seed * 1103515245u + 12345u;
		const long long rx = (long long)(seed >> 8) % w;
		seed = seed * 1103515245u + 12345u;
		const long long ry = (long long)(seed >> 8) % h;
		ICoord3D q = { Int(lo.x - 1 + rx), Int(lo.y - 1 + ry), 0 };
		probes.push_back(q);
	}
	bool inside = true;
	for (ICoord3D &q : probes)
	{
		ICoord3D q2 = q;
		inside = inside && c.pointInTrigger(q) == e.pointInTrigger(q2);
	}
	std::snprintf(what, sizeof(what), "%s: pointInTrigger", step);
	out.check(inside, what, area);
}

void checkCompactAreas()
{
	AreaCompare out;
	Int index = 0, compact = 0;
	for (PolygonTrigger *t = PolygonTrigger::getFirstPolygonTrigger(); t; t = t->getNext(), ++index)
	{
		if (t->getRepeatsNative() <= 0)
			continue;
		++compact;
		PolygonTrigger *e = copyArea(*t, true);
		compareAreas(*t, *e, index, "as read", out);
		deleteInstance(e);
		// The edits, each on a fresh pair.
		for (int edit = 0; edit < 7; ++edit)
		{
			PolygonTrigger *c = copyArea(*t, false);
			e = copyArea(*t, true);
			const Int n = e->getNumPoints();
			const ICoord3D last = *e->getPoint(n - 1);
			ICoord3D other = last;
			other.x += 5;
			const char *step = "";
			switch (edit)
			{
			case 0:	// TerrainLogic::setWaterHeight's loop, and the shadow's
				step = "the heights set";
				c->setAllHeightsNative(77);
				for (Int i = 0; i < n; ++i)
				{
					ICoord3D p = *e->getPoint(i);
					p.z = 77;
					e->setPoint(p, i);
				}
				break;
			case 1: step = "the last point set to itself"; c->setPoint(last, n - 1); e->setPoint(last, n - 1); break;
			case 2:
			{
				step = "a repeat set to itself";
				const Int m = c->getStoredPointsNative() + (n - c->getStoredPointsNative()) / 2;
				c->setPoint(last, m);
				e->setPoint(last, m);
				break;
			}
			case 3: step = "a repeat set to another point"; c->setPoint(other, n - 3); e->setPoint(other, n - 3); break;
			case 4: step = "a point added"; c->addPoint(other); e->addPoint(other); break;
			case 5: step = "a point inserted"; c->insertPoint(other, 1); e->insertPoint(other, 1); break;
			case 6: step = "a point deleted"; c->deletePoint(n - 2); e->deletePoint(n - 2); break;
			}
			compareAreas(*c, *e, index, step, out);
			deleteInstance(c);
			deleteInstance(e);
		}
	}
	std::printf("areas: compact %d, checks %lld, differ %lld%s%s\n", compact, out.checks, out.differ, out.differ ? ", the first: " : "", out.first);
}
}
#endif

/// RTS_PRINT_TRIGGER_AREAS: after a playback, and (batch 51d) in a skirmish
/// once the map is loaded (batch 51e: its first logic frame; a map without two
/// start positions ends there).
void printTriggerAreas()
{
	// The map's trigger areas (batch 51c, native_retail_generals_v4_maps),
	// one line each, as the VC6 build's logging overlay of PolygonTrigger.cpp
	// writes them (docs/handoff.md, batch 51c): the name's bytes, the head,
	// the first three points, and the last point with the index where the
	// run of points equal to it starts and the point before that run.
	Int index = 0;
	for (PolygonTrigger *t = PolygonTrigger::getFirstPolygonTrigger(); t; t = t->getNext(), ++index)
	{
		const AsciiString &name = t->getTriggerName();
		std::printf("area %d namelen %d name", index, name.getLength());
		for (Int b = 0; b < name.getLength() && b < 12; ++b)
			std::printf(" %02X", (unsigned char)name.str()[b]);
		std::printf(" id 0x%08X water %d river %d riverStart 0x%08X points %d", (unsigned)t->getID(), t->isWaterArea() ? 1 : 0,
			t->isRiver() ? 1 : 0, (unsigned)t->getRiverStart(), t->getNumPoints());
		const Int n = t->getNumPoints();
		for (Int q = 0; q < n && q < 3; ++q)
			std::printf(" p%d=(%d,%d,%d)", q, t->getPoint(q)->x, t->getPoint(q)->y, t->getPoint(q)->z);
		if (n > 0)
		{
			const ICoord3D last = *t->getPoint(n - 1);
			Int from = n - 1;
			while (from > 0 && t->getPoint(from - 1)->x == last.x && t->getPoint(from - 1)->y == last.y && t->getPoint(from - 1)->z == last.z)
				--from;
			std::printf(" last=(0x%08X,0x%08X,0x%08X) from %d", (unsigned)last.x, (unsigned)last.y, (unsigned)last.z, from);
			if (from > 0)
			{
				const ICoord3D *before = t->getPoint(from - 1);
				std::printf(" before=(0x%08X,0x%08X,0x%08X)", (unsigned)before->x, (unsigned)before->y, (unsigned)before->z);
			}
		}
		std::printf("\n");
	}
#if RTS_GENERALS && RETAIL_COMPATIBLE_CRC
	checkCompactAreas();
#endif
}

#if defined(RTS_NATIVE_W3D_CLIENT)
// The W3D client's driver runs retail data only (the synthetic map's checks
// read the headless model bones).
int checkMap()
{
	std::printf("map: FAIL: --map is the headless driver's\n");
	return 1;
}
#else
// After the frames of a --map run: the started game against the file.
int checkMap()
{
	int failures = 0;
	auto check = [&failures](bool ok, const char *what) {
		std::printf("map: %s %s\n", ok ? "ok  " : "FAIL", what);
		if (!ok)
			++failures;
	};
	check(TheGameLogic != nullptr && TheGameLogic->isInGame(), "GameLogic is in a game");
	check(TheTerrainLogic != nullptr && TheTerrainLogic->getSourceFilename().endsWithNoCase("NativeTest.map"),
		"the terrain logic loaded the map");
	if (TheTerrainLogic == nullptr)
		return failures;
	// Map names in saves, replays and on the network: the Windows game's, whatever this platform's separator.
	const AsciiString official = TheGameState->realMapPathToPortableMapPath("maps/foo/foo.map");
	AsciiString userMap;
	userMap.format("%s/Foo/Foo.map", TheMapCache->getUserMapDir().str());
	const AsciiString own = TheGameState->realMapPathToPortableMapPath(userMap);
	userMap.format("%s/foo/foo.map", TheMapCache->getUserMapDir().str());
	std::printf("map: portable names '%s' and '%s'\n", official.str(), own.str());
	check(official == "maps\\foo\\foo.map" && own == "userdata\\maps\\foo\\foo.map", "portable map names have backslashes only");
	const AsciiString officialBack = TheGameState->portableMapPathToRealMapPath(official);
	const AsciiString ownBack = TheGameState->portableMapPathToRealMapPath(own);
	std::printf("map: and back '%s' and '%s'\n", officialBack.str(), ownBack.str());
	check(officialBack == "Maps/foo/foo.map" && ownBack == userMap, "and back, the map cache's separators");
	Region3D extent;
	TheTerrainLogic->getExtent(&extent);
	const Real playable = (kMapSize - 2 * kMapBorder) * MAP_XY_FACTOR;
	check(extent.hi.x == playable && extent.hi.y == playable, "extent is the playable boundary");
	check(extent.lo.z == mapHeightSample(0, 0) * MAP_HEIGHT_SCALE
		&& extent.hi.z == mapHeightSample(kMapSize - 1, 0) * MAP_HEIGHT_SCALE, "extent z is the height range");
	const Real xs[] = { 35.0f, 12.5f, 71.25f };
	const Real ys[] = { 40.0f, 77.0f, 13.0f };
	bool heights = true;
	for (int i = 0; i < 3; ++i)
	{
		Coord3D normal;
		const Real h = TheTerrainLogic->getGroundHeight(xs[i], ys[i], &normal);
		const Real want = (10.0f + 2.0f * (xs[i] / MAP_XY_FACTOR + kMapBorder)) * MAP_HEIGHT_SCALE;
		std::printf("map: ground height at (%g, %g) = %g (expected %g), normal (%.3f, %.3f, %.3f)\n",
			xs[i], ys[i], h, want, normal.x, normal.y, normal.z);
		heights = heights && std::fabs(h - want) < 1e-3f && normal.x < 0.0f && normal.z > 0.0f;
	}
	check(heights, "ground heights and normals follow the ramp");
	const Real cliffX = (kCliffCell - kMapBorder) * MAP_XY_FACTOR + 1.0f;
	check(TheTerrainLogic->isCliffCell(cliffX, cliffX) && !TheTerrainLogic->isCliffCell(cliffX + MAP_XY_FACTOR, cliffX),
		"the flagged cell, and only it, is a cliff");
	Coord3D low = { 5.0f, 50.0f, 0.0f };
	Coord3D high = { 105.0f, 50.0f, 0.0f };
	check(!TheTerrainLogic->isClearLineOfSight(low, high), "the ramp blocks a line of sight along the ground");
	low.z = high.z = 200.0f;
	check(TheTerrainLogic->isClearLineOfSight(low, high), "a line of sight above the ramp is clear");
	int mapObjects = 0, waypoints = 0;
	for (MapObject *o = MapObject::getFirstMapObject(); o; o = o->getNext())
	{
		++mapObjects;
		if (o->isWaypoint())
			++waypoints;
	}
	std::printf("map: %d map objects, %d waypoints\n", mapObjects, waypoints);
	check(mapObjects == 4 && waypoints == 2, "the map's object list");
	Waypoint *a = TheTerrainLogic->getWaypointByName("NativeWaypointA");
	Waypoint *b = TheTerrainLogic->getWaypointByName("NativeWaypointB");
	check(a != nullptr && b != nullptr && a->getNumLinks() == 1 && a->getLink(0) == b, "waypoints and their link");
	std::printf("map: %d sides, %d players\n", TheSidesList ? TheSidesList->getNumSides() : -1,
		ThePlayerList ? ThePlayerList->getPlayerCount() : -1);
	check(TheSidesList != nullptr && TheSidesList->getNumSides() >= 2, "the map's sides");
	Player *player = ThePlayerList ? ThePlayerList->findPlayerWithNameKey(NAMEKEY("ThePlayer")) : nullptr;
	check(player != nullptr, "the map's human player exists");
	// The map's objects were spawned through the thing factory, with the null
	// draw modules for their W3D draw modules, and sit on the terrain.
	int vehicles = 0, props = 0;
	bool placed = true, owned = true, drawn = true;
	for (Object *obj = TheGameLogic ? TheGameLogic->getFirstObject() : nullptr; obj; obj = obj->getNextObject())
	{
		const AsciiString &name = obj->getTemplate()->getName();
		const bool vehicle = name == "NativeTestObject";
		if (!vehicle && name != "NativeTestProp")
			continue;
		++(vehicle ? vehicles : props);
		const Coord3D *pos = obj->getPosition();
		const Real ground = TheTerrainLogic->getGroundHeight(pos->x, pos->y);
		std::printf("map: object %s at (%g, %g, %g), ground %g, owner %s, health %g\n", name.str(), pos->x, pos->y,
			pos->z, ground, obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerNameKey() ==
			NAMEKEY("ThePlayer") ? "ThePlayer" : "other" : "none",
			obj->getBodyModule() ? obj->getBodyModule()->getHealth() : -1.0f);
		placed = placed && std::fabs(pos->z - ground) < 0.01f;
		if (vehicle)
			owned = owned && obj->getControllingPlayer() == player;
		drawn = drawn && obj->getDrawable() != nullptr;
	}
	check(vehicles == 1 && props == 1, "one vehicle and one prop were spawned from the map");
	check(placed, "spawned objects stand on the ground");
	check(owned, "the vehicle belongs to the human player (its team)");
	check(drawn, "spawned objects have drawables");

	// The headless W3DModelDraw reads the bones of the fixture's models: the
	// launch bone through the turret, the turret pivot, a public bone found as
	// a sub-object (on the turret bone), and no bones for a bare mesh.
	auto near3 = [](const Coord3D &c, Real x, Real y, Real z) {
		return std::fabs(c.x - x) < 1e-4f && std::fabs(c.y - y) < 1e-4f && std::fabs(c.z - z) < 1e-4f;
	};
	bool launch = false, turret = false, subObject = false, mesh = false;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		const Drawable *draw = obj->getDrawable();
		if (draw == nullptr)
			continue;
		if (obj->getTemplate()->getName() == "NativeTestObject")
		{
			Matrix3D m(true);
			Coord3D rot = { -1, -1, -1 }, pitch = { -1, -1, -1 };
			if (draw->getProjectileLaunchOffset(PRIMARY_WEAPON, 0, &m, TURRET_MAIN, &rot, &pitch))
			{
				const Vector3 t = m.Get_Translation();
				const Coord3D c = { t.X, t.Y, t.Z };
				std::printf("map: launch bone (%g, %g, %g), turret pivot (%g, %g, %g), %d barrel(s)\n",
					c.x, c.y, c.z, rot.x, rot.y, rot.z, draw->getBarrelCount(PRIMARY_WEAPON));
				launch = near3(c, 1.0f, 3.0f, 2.5f) && draw->getBarrelCount(PRIMARY_WEAPON) == 1;
				turret = near3(rot, 1.0f, 0.0f, 2.0f) && near3(pitch, 0.0f, 0.0f, 0.0f);
			}
			Coord3D box;
			subObject = draw->getPristineBonePositions("TurretBox", 0, &box, nullptr, 1) == 1 && near3(box, 1.0f, 0.0f, 2.0f);
		}
		else if (obj->getTemplate()->getName() == "NativeTestProp")
		{
			Matrix3D m(true);
			Coord3D pos;
			mesh = !draw->getProjectileLaunchOffset(PRIMARY_WEAPON, 0, &m, TURRET_INVALID, nullptr, nullptr)
				&& draw->getPristineBonePositions("TurretBox", 0, &pos, nullptr, 1) == 0;
		}
	}
	check(launch, "the tank's launch bone is WEAPONA01 through the turret at (1, 3, 2.5), one barrel");
	check(turret, "the turret pivot is the TURRET bone at (1, 0, 2)");
	check(subObject, "a public bone without a pivot is found as the sub-object on the turret bone");
	check(mesh, "a bare mesh has no bones");

	// W3DModelDraw::doDrawModule's progression (the headless port): MOVING goes
	// through the transition state, whose model holds until its animation (10
	// frames at 30 per second) completes by the logic time, not while the object
	// is unpowered (the animation pauses); then the queued
	// state's model, which has a second barrel bone (WEAPONA02), is current. The
	// barrels are counted from the current model's bones: getBarrelCount reads
	// the state's barrel cache, which only a logic update fills
	// (isValidTimeToCalcLogicStuff), and this check runs between updates.
	bool transition = false;
	if (const ThingTemplate *tmpl = TheThingFactory->findTemplate("NativeTestTransition"))
	{
		Object *vehicleObj = nullptr;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (obj->getTemplate()->getName() == "NativeTestObject")
				vehicleObj = obj;
		Object *obj = vehicleObj ? TheThingFactory->newObject(tmpl, vehicleObj->getTeam()) : nullptr;
		Drawable *draw = obj ? obj->getDrawable() : nullptr;
		DrawModule **modules = draw ? draw->getDrawModules() : nullptr;
		DrawModule *module = modules ? modules[0] : nullptr;
		ObjectDrawInterface *odi = module ? module->getObjectDrawInterface() : nullptr;
		if (odi)
		{
			auto barrels = [odi]() {
				Coord3D pos[8];
				return odi->getCurrentBonePositions("WeaponA", 1, pos, nullptr, 8);
			};
			// doDrawModule checks for completion before the frame's animation
			// progress (Windows renders after it), so a completion shows one call later.
			auto draw2 = [module, draw]() {
				module->doDrawModule(draw->getTransformMatrix());
				module->doDrawModule(draw->getTransformMatrix());
			};
			const Real start = headless::w3d::logicTime();
			const int before = barrels();
			ModelConditionFlags moving;
			moving.set(MODELCONDITION_MOVING);
			odi->replaceModelConditionState(moving);
			const int during = barrels();
			// Unpowered (AnimationsRequirePower, the default): the animation pauses.
			obj->setScriptStatus(OBJECT_STATUS_SCRIPT_UNPOWERED, TRUE);
			headless::w3d::setLogicTime(start + 1000.0f);
			draw2();
			const int unpowered = barrels();
			obj->setScriptStatus(OBJECT_STATUS_SCRIPT_UNPOWERED, FALSE);
			draw2();	// resumes at this time; nothing has elapsed since
			const int resumed = barrels();
			headless::w3d::setLogicTime(start + 1100.0f);	// 3 of the 10 frames
			draw2();
			const int early = barrels();
			headless::w3d::setLogicTime(start + 2000.0f);
			draw2();
			const int after = barrels();
			headless::w3d::setLogicTime(start);
			std::printf("map: transition: %d barrel bone(s), %d in the transition state, %d unpowered after 1000 ms, "
				"%d when powered again, %d 100 ms later, %d 1000 ms later\n", before, during, unpowered, resumed, early, after);
			transition = before == 1 && during == 1 && unpowered == 1 && resumed == 1 && early == 1 && after == 2;
		}
		if (obj)
			TheGameLogic->destroyObject(obj);
	}
	check(transition, "a transition state's barrels hold until its animation completes, then the queued state's");

	// Animatable3DObjClass::Compute_Current_Frame's modes (w3d::Model::
	// progressAnimation) on the 10-frame, 30 per second animation: ONCE stops on
	// the last frame (complete), LOOP wraps, the backward modes run down (ONCE
	// complete at 0), PINGPONG turns, the frame rate multiplier scales, MANUAL
	// stays.
	bool modes = false;
	{
		std::unique_ptr<headless::w3d::Model> model = headless::w3d::Model::create("NVTANK", 1.0f);
		HAnimClass *anim = headless::w3d::getAnimation("NVTANK.NVTURN");
		if (model && anim)
		{
			const Real start = headless::w3d::logicTime();
			auto frameAfter = [&](Int mode, Real from, Real multiplier, const std::vector<Real> &steps, Bool *complete) {
				headless::w3d::setLogicTime(start);
				model->setAnimation(anim, from, mode);
				model->setAnimationFrameRateMultiplier(multiplier);
				for (Real ms : steps)
				{
					headless::w3d::setLogicTime(start + ms);
					model->progressAnimation();
				}
				Real frame = 0;
				Int numFrames = 0, m = 0;
				model->peekAnimation(frame, numFrames, m);
				if (complete)
					*complete = model->isAnimationComplete();
				return frame;
			};
			auto near = [](Real a, Real b) { return std::fabs(a - b) < 1e-3f; };
			Bool onceDone = false, onceEarly = true, loopDone = true, backDone = false;
			const Real once1 = frameAfter(2, 0, 1, { 100 }, &onceEarly);
			const Real once2 = frameAfter(2, 0, 1, { 100, 1000 }, &onceDone);
			const Real loop = frameAfter(1, 0, 1, { 400 }, &loopDone);
			const Real back1 = frameAfter(5, 9, 1, { 100 }, nullptr);
			const Real back2 = frameAfter(5, 9, 1, { 1000 }, &backDone);
			const Real loopBack = frameAfter(4, 9, 1, { 400 }, nullptr);
			const Real pingpong = frameAfter(3, 0, 1, { 400, 500 }, nullptr);
			const Real fast = frameAfter(2, 0, 2, { 100 }, nullptr);
			const Real manual = frameAfter(0, 4, 1, { 1000 }, nullptr);
			headless::w3d::setLogicTime(start);
			model->setAnimation(nullptr, 0, 0);
			anim->Release_Ref();
			std::printf("map: animation modes: once %g, %g%s; loop %g; once backwards %g, %g%s; loop backwards %g; "
				"pingpong %g; x2 %g; manual %g\n", once1, once2, onceDone ? " (complete)" : "", loop, back1, back2,
				backDone ? " (complete)" : "", loopBack, pingpong, fast, manual);
			modes = near(once1, 3) && !onceEarly && near(once2, 9) && onceDone && near(loop, 3) && !loopDone &&
				near(back1, 6) && near(back2, 0) && backDone && near(loopBack, 6) && near(pingpong, 3) &&
				near(fast, 6) && near(manual, 4);
		}
		else if (anim)
			anim->Release_Ref();
	}
	check(modes, "the model animation progresses by the logic time in every mode as Compute_Current_Frame does");

	// setAnimationLoopDuration (W3DModelDraw::setCurAnimDurationInMsec): the
	// transition's 333 ms animation made to last 3 logic frames (100 ms)
	// completes after 150 ms.
	bool duration = false;
	if (const ThingTemplate *tmpl = TheThingFactory->findTemplate("NativeTestTransition"))
	{
		Object *vehicleObj = nullptr;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (obj->getTemplate()->getName() == "NativeTestObject")
				vehicleObj = obj;
		Object *obj = vehicleObj ? TheThingFactory->newObject(tmpl, vehicleObj->getTeam()) : nullptr;
		Drawable *draw = obj ? obj->getDrawable() : nullptr;
		DrawModule **modules = draw ? draw->getDrawModules() : nullptr;
		DrawModule *module = modules ? modules[0] : nullptr;
		ObjectDrawInterface *odi = module ? module->getObjectDrawInterface() : nullptr;
		if (odi)
		{
			Coord3D pos[8];
			const Real start = headless::w3d::logicTime();
			ModelConditionFlags moving;
			moving.set(MODELCONDITION_MOVING);
			odi->replaceModelConditionState(moving);
			odi->setAnimationLoopDuration(3);
			headless::w3d::setLogicTime(start + 150.0f);
			module->doDrawModule(draw->getTransformMatrix());
			module->doDrawModule(draw->getTransformMatrix());
			const int after = odi->getCurrentBonePositions("WeaponA", 1, pos, nullptr, 8);
			headless::w3d::setLogicTime(start);
			std::printf("map: a 3-frame loop duration: %d barrel bone(s) after 150 ms\n", after);
			duration = after == 2;
		}
		if (obj)
			TheGameLogic->destroyObject(obj);
	}
	check(duration, "setAnimationLoopDuration paces the transition's animation (complete after 150 ms of 100)");

	// W3DBridge::load's left section: the prefix is the last match's name, so
	// BRIDGE_LEFT01 (pivot B) is taken after BRIDGE_LEFT, and BRIDGE_LEFTX, which
	// starts with BRIDGE_LEFT but not with BRIDGE_LEFT01, is not.
	bool bridgeSection = false;
	if (std::unique_ptr<headless::w3d::Model> bridge = headless::w3d::Model::create("NVBRIDGE", 1.0f))
	{
		std::string left = "NVBRIDGE.BRIDGE_LEFT";
		Matrix3D mtx(true);
		const Bool matched = headless::w3d::matchSubObjectPrefix(*bridge, left, mtx);
		std::printf("map: bridge left section %s at x = %g\n", left.c_str(), mtx.Get_X_Translation());
		bridgeSection = matched && left == "NVBRIDGE.BRIDGE_LEFT01" && std::fabs(mtx.Get_X_Translation() - 2.0f) < 1e-5f;
	}
	check(bridgeSection, "the bridge's left section is found with the prefix growing per match, as W3DBridgeBuffer does");

	// The terrain visual's answers the logic reads (batch 40), as W3DTerrainVisual
	// gives them: the tile under a point names its terrain type (BuildAssistant's
	// RestrictConstruction check); the raw heights are the logic height map's,
	// addressed without the border; setRawMapHeight only lowers; the ground the
	// terrain logic reports follows (TerrainLogic::flattenTerrain under a new
	// structure, createCraterInTerrain). Last: the height is put back directly.
	if (TheTerrainVisual != nullptr && TheTerrainVisual->getLogicHeightMap() != nullptr)
	{
		TerrainType *tile = TheTerrainVisual->getTerrainTile(35.0f, 40.0f);
		TerrainType *patch = TheTerrainVisual->getTerrainTile(95.0f, 15.0f);
		TerrainType *mirror = TheTerrainVisual->getTerrainTile(15.0f, 95.0f);
		auto tileName = [](TerrainType *t) { return t ? t->getName().str() : "none"; };
		std::printf("map: terrain tiles at (35, 40): %s, (95, 15): %s, (15, 95): %s\n", tileName(tile),
			tileName(patch), tileName(mirror));
		check(tile != nullptr && tile == TheTerrainTypes->findTerrain("NativeGrass")
			&& patch != nullptr && patch == TheTerrainTypes->findTerrain("NativeCliff") && mirror == tile,
			"the terrain visual names the map's terrain type under a point");
		const ICoord2D grid = { 3, 4 };
		const Real gx = grid.x * MAP_XY_FACTOR, gy = grid.y * MAP_XY_FACTOR;
		const Int sample = mapHeightSample(grid.x + kMapBorder, grid.y + kMapBorder);
		const Int raw = TheTerrainVisual->getRawMapHeight(&grid);
		TheTerrainVisual->setRawMapHeight(&grid, sample + 10);
		const Int raised = TheTerrainVisual->getRawMapHeight(&grid);
		TheTerrainVisual->setRawMapHeight(&grid, 4);
		const Int lowered = TheTerrainVisual->getRawMapHeight(&grid);
		const Real ground = TheTerrainLogic->getGroundHeight(gx, gy);
		std::printf("map: raw height at grid (%d, %d): %d (expected %d), %d after raising to %d, %d after lowering to 4, "
			"ground %g\n", grid.x, grid.y, raw, sample, raised, sample + 10, lowered, ground);
		check(raw == sample, "getRawMapHeight reads the logic height map without the border");
		check(raised == sample && lowered == 4, "setRawMapHeight lowers a height and never raises one");
		check(ground == 4 * MAP_HEIGHT_SCALE, "the terrain logic's ground follows a lowered raw height");
		TheTerrainVisual->getLogicHeightMap()->setRawHeight(grid.x + kMapBorder, grid.y + kMapBorder, sample);
	}
	else
		check(false, "the terrain visual has a logic height map");
	return failures;
}
#endif

// The environment variables the engine (or its libraries) take paths from:
// the user data (GlobalData: HOME, XDG_DATA_HOME), the instance lock
// (ClientInstance: XDG_RUNTIME_DIR, else TMPDIR), temporary files and the
// other XDG directories. launch() points every one into the run directory;
// --run refuses to start unless they all lie there.
const char *const kPathEnvironment[] = {
	"HOME", "XDG_DATA_HOME", "XDG_RUNTIME_DIR", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME",
	"TMPDIR", "TMP", "TEMP", "TEMPDIR",
};
const char kRunDirEnvironment[] = "RTS_HEADLESS_RUN_DIR";	///< set by launch(): the run directory
const char kCwdEnvironment[] = "RTS_HEADLESS_CWD";			///< set by launch(): the -setCwd it passes

// Runs ARGS (argv[0] a path), in the directory CWD when given, and returns its
// exit status (2 if it cannot run).
int runProcess(std::vector<std::string> args, const std::string &cwd = std::string())
{
	std::vector<char *> argv;
	for (std::string &a : args)
		argv.push_back(&a[0]);
	argv.push_back(nullptr);
	const pid_t pid = fork();
	if (pid == 0)
	{
		if (!cwd.empty() && chdir(cwd.c_str()) != 0)
			_exit(126);
		execv(argv[0], argv.data());
		_exit(127);
	}
	int status = 0;
	if (pid < 0 || waitpid(pid, &status, 0) != pid)
		return 2;
	return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

// OS isolation (Linux, bubblewrap): the engine process sees the whole file
// system read-only except WRITABLE (the checked --root), so the installs and
// Steam's tree cannot be written through any path outside WRITABLE, whatever
// the engine or a bug in the path guards does. What it does not cover: a file
// inside WRITABLE that is a hard link to a file outside it (the same inode,
// writable through the writable mount). Inside the isolation such a link
// cannot be made (link() across the mounts fails with EXDEV), and the run
// directory is new, with an install overlay of clones and copies, not hard
// links; but a hard link planted in --root before the run would be writable.
// The driver writes only in its run directory, and the one engine output
// named from outside it, the CRC word dump, is created new and never through
// a link (CRCWordDump.cpp; removeOldCrcDumps). The path guards are advisory;
// this is the guarantee where it is available. Verified before each run: the driver makes a directory of its own
// outside WRITABLE (mkdtemp in the temporary directory, /var/tmp, /tmp or the
// account's home, whichever is outside WRITABLE), which it can write, and asks,
// inside the same isolation, whether that directory and PROBE (the install,
// when given) are writable and WRITABLE is (access(), which writes nothing):
// "writable outside, read-only inside", answered with an exit status only the
// check script gives, so a bwrap that runs nothing, or runs the command without
// isolating it, does not pass. Off with RTS_HEADLESS_ISOLATION=off; required
// (no run without it) with RTS_HEADLESS_ISOLATION=require. Empty when not used.
// Called before launch() points TMPDIR and the others into the run directory.
#if defined(__linux__)
/// Whether this process's network namespace belongs to its own user
/// namespace, and that is not the machine's first: made with it (unshare
/// --user --net), so never the host's network (batch 49). The host's own
/// belongs to the first user namespace, which an unprivileged process in a
/// new one cannot name (ioctl_ns(2): EPERM).
bool privateNetwork()
{
	struct stat net = {}, user = {}, owner = {};
	const int fd = open("/proc/self/ns/net", O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return false;
	const int ownerFd = ioctl(fd, NS_GET_USERNS);
	close(fd);
	if (ownerFd < 0)
		return false;
	const bool known = fstat(ownerFd, &owner) == 0 && stat("/proc/self/ns/user", &user) == 0;
	close(ownerFd);
	if (!known || owner.st_ino != user.st_ino || owner.st_dev != user.st_dev)
		return false;
	// (The first user namespace maps every ID to itself: 0 0 4294967295.)
	std::ifstream map("/proc/self/uid_map");
	unsigned long long inside = 0, outside = 0, count = 0;
	return bool(map >> inside >> outside >> count) && count < 4294967295ull;
}
#endif

std::vector<std::string> isolationPrefix(const std::string &writable, const std::string &probe)
{
	const char *mode = std::getenv("RTS_HEADLESS_ISOLATION");
	const bool off = mode && std::strcmp(mode, "off") == 0;
	const bool require = mode && std::strcmp(mode, "require") == 0;
	std::vector<std::string> prefix;
#if defined(__linux__)
	// bwrap from PATH, as CMake's find_program and the retail scripts find it.
	std::string bwrap;
	if (const char *path = std::getenv("PATH"))
	{
		std::string dirs(path);
		size_t start = 0;
		while (bwrap.empty() && start <= dirs.size())
		{
			const size_t end = dirs.find(':', start);
			const std::string dir = dirs.substr(start, end == std::string::npos ? std::string::npos : end - start);
			const std::string candidate = (dir.empty() ? std::string(".") : dir) + "/bwrap";
			if (!dir.empty() && dir[0] == '/' && access(candidate.c_str(), X_OK) == 0)
				bwrap = candidate;
			if (end == std::string::npos)
				break;
			start = end + 1;
		}
	}
	// A directory of the driver's own outside WRITABLE, writable from here.
	std::string own;
	if (!off && !bwrap.empty())
	{
		std::vector<std::string> bases;
		std::error_code ec;
		const std::filesystem::path tmp = std::filesystem::temp_directory_path(ec);
		if (!ec)
			bases.push_back(tmp.string());
		bases.push_back("/var/tmp");
		bases.push_back("/tmp");
		if (const passwd *pw = getpwuid(getuid()))
			if (pw->pw_dir && pw->pw_dir[0] == '/')
				bases.push_back(pw->pw_dir);
		const std::filesystem::path w(writable);
		for (const std::string &base : bases)
		{
			std::string templ = base + "/rts-isolation-probe.XXXXXX";
			if (!mkdtemp(&templ[0]))
				continue;
			std::error_code ec2;
			const std::filesystem::path made = std::filesystem::canonical(templ, ec2);
			bool inside = true;	// within WRITABLE (whole components)?
			if (!ec2)
			{
				auto mi = made.begin();
				for (auto wi = w.begin(); wi != w.end() && inside; ++wi, ++mi)
					inside = mi != made.end() && *mi == *wi;
			}
			if (!ec2 && !inside && access(made.c_str(), W_OK) == 0)
			{
				own = made.string();
				break;
			}
			rmdir(templ.c_str());
		}
		if (own.empty())
			std::printf("engine: WARNING: no directory of the driver's own outside %s to verify the isolation with\n",
				writable.c_str());
	}
	if (!off && !bwrap.empty() && !own.empty())
	{
		prefix = { bwrap, "--ro-bind", "/", "/", "--dev", "/dev", "--proc", "/proc", "--bind", writable, writable,
			"--die-with-parent", "--unshare-net", "--" };
		// RTS_HEADLESS_NETWORK=private (batch 49): the network namespace this
		// process is in, when it is a private one; another is refused.
		if (const char *network = std::getenv("RTS_HEADLESS_NETWORK"))
		{
			if (std::strcmp(network, "private") != 0 || !privateNetwork())
			{
				std::printf("engine: FAIL: RTS_HEADLESS_NETWORK=%s: not in a private network namespace\n", network);
				rmdir(own.c_str());
				return { std::string() };	// refuse to run
			}
			prefix.erase(std::find(prefix.begin(), prefix.end(), "--unshare-net"));
			std::printf("engine: network: the private namespace the driver was started in\n");
		}
#if defined(RTS_NATIVE_W3D_CLIENT)
		// A hardware GL driver (RTS_W3D_ANY_DRIVER; w3d_frame.h) needs the GPU's
		// device nodes in the box's minimal /dev (the DRM render nodes, NVIDIA's).
		if (std::getenv("RTS_W3D_ANY_DRIVER"))
			for (const char *node : { "/dev/dri", "/dev/nvidiactl", "/dev/nvidia0", "/dev/nvidia1", "/dev/nvidia-modeset", "/dev/nvidia-uvm",
					"/dev/nvidia-uvm-tools", "/dev/nvidia-caps" })
				if (access(node, F_OK) == 0)
					prefix.insert(prefix.end() - 3, { "--dev-bind", node, node });
#endif
		// Exit 73 only when every probe is read-only and WRITABLE is writable.
		std::vector<std::string> check = prefix;
		for (const char *a : { "/bin/sh", "-c",
				"w=$1; shift; test -w \"$w\" || exit 4; for p in \"$@\"; do test -w \"$p\" && exit 3; done; exit 73", "sh" })
			check.push_back(a);
		check.push_back(writable);
		check.push_back(own);
		if (!probe.empty())
			check.push_back(probe);
		const int rc = runProcess(check);
		rmdir(own.c_str());
		if (rc == 73)
		{
			std::printf("engine: isolation: bwrap: the file system is read-only except %s (checked: %s%s%s not writable)\n",
				writable.c_str(), own.c_str(), probe.empty() ? "" : " and ", probe.c_str());
			return prefix;
		}
		std::printf("engine: WARNING: bwrap isolation did not verify (status %d); running without it\n", rc);
		prefix.clear();
	}
	else if (!off && bwrap.empty())
		std::printf("engine: WARNING: no bwrap found; the installs are protected by path checks only\n");
#endif
	if (off)
		std::printf("engine: WARNING: isolation off (RTS_HEADLESS_ISOLATION=off); path checks only\n");
	else if (require)
	{
		std::printf("engine: FAIL: RTS_HEADLESS_ISOLATION=require and no verified isolation\n");
		prefix = { std::string() };	// a marker: refuse to run
	}
	return prefix;
}

// The engine's mode, the first option after --run: headless, or (the native
// W3D client, batch 37) windowed in the shim's GL window.
#if defined(RTS_NATIVE_W3D_CLIENT)
const char kModeFlag[] = "-win";
#else
const char kModeFlag[] = "-headless";
#endif

int launch(const char *self, const std::string &runDir, const std::string &cwd, const std::string &home,
	const std::vector<std::string> &extra, const std::filesystem::path &writableRoot, const std::filesystem::path &install)
{
	// The executable by an absolute path: the engine starts in another directory.
	std::error_code ec0;
	std::string selfPath = std::filesystem::absolute(self, ec0).string();
#if defined(__linux__)
	{
		std::error_code ec1;
		const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", ec1);
		if (!ec1)
			selfPath = exe.string();
	}
#endif
	std::vector<std::string> args = { selfPath, "--run", kModeFlag, "-setCwd", cwd };
#if defined(RTS_NATIVE_W3D_CLIENT)
	// No intro (the logo movie, The Super Hackers' screen, which -headless
	// skips too): the frames drawn are the game's; but for the intro's own
	// tests (batch 42, RTS_W3D_INTRO: w3d_frame.h's checkIntro).
	if (!std::getenv("RTS_W3D_INTRO"))
		args.push_back("-nologo");
	// RTS_W3D_LAN (batch 49; w3d_lan.cpp): several clients at once, so
	// without the shell map's battle behind the menus.
	if (std::getenv("RTS_W3D_LAN") && !std::getenv("RTS_W3D_LAN_SHELLMAP"))
		args.push_back("-noshellmap");
	// RTS_W3D_DISPLAY (batch 43; w3d_display_modes.cpp): the menus without
	// the shell map (a still background: the frames compare with a grid),
	// full screen for the kinds that start so.
	if (const char *display = std::getenv("RTS_W3D_DISPLAY"))
	{
		args.push_back("-noshellmap");
		if (std::strcmp(display, "fullscreen") == 0 || std::strcmp(display, "refused") == 0 || std::strcmp(display, "transitions") == 0
			|| std::strcmp(display, "stored_fullscreen") == 0)
			args.push_back("-fullscreen");
	}
#endif
	args.insert(args.end(), extra.begin(), extra.end());
	const std::string runtime = runDir + "/runtime", tmp = runDir + "/tmp";
	std::error_code ec;
	std::filesystem::create_directories(runtime, ec);
	std::filesystem::create_directories(tmp, ec);
	// Decided (and verified) before the environment points into the run directory.
	std::vector<std::string> prefix = isolationPrefix(writableRoot.string(), install.string());
	for (const char *name : kPathEnvironment)
	{
		const std::string &value = (std::strcmp(name, "HOME") == 0 || std::strcmp(name, "XDG_DATA_HOME") == 0) ? home
			: std::strcmp(name, "XDG_RUNTIME_DIR") == 0 ? runtime : tmp;
		setenv(name, value.c_str(), 1);
	}
	setenv(kRunDirEnvironment, runDir.c_str(), 1);
	setenv(kCwdEnvironment, cwd.c_str(), 1);
	if (prefix.size() == 1 && prefix[0].empty())
		return 2;
	prefix.insert(prefix.end(), args.begin(), args.end());
	// Started in its working directory: the debug log, opened before the command
	// line's -setCwd applies, lands there and not in the caller's directory.
	return runProcess(prefix, cwd);
}

/// A bit set in a logic CRC (a Strategy Center's battle plan; batch 49): the
/// Windows build hashes the first sizeof( this ) bytes of it, four, so bits 32
/// and up do not count and the lower ones do. Returns the failures.
int checkBitSetCRC()
{
	const auto crcOf = [](KindOfMaskType mask) {
		XferCRC xfer;
		xfer.open("bit set");
		mask.xfer(&xfer);
		xfer.close();
		return xfer.getCRC();
	};
	KindOfMaskType none, low, high;
	low.set(31);
	high.set(32);
	high.set(63);
	if (crcOf(high) == crcOf(none) && crcOf(low) != crcOf(none))
		return 0;
	std::printf("engine: FAIL: a bit set's logic CRC is not of its first 4 bytes, as the Windows build's: none 0x%08X, bit 31 0x%08X, bits 32 and 63 0x%08X\n",
		crcOf(none), crcOf(low), crcOf(high));
	return 1;
}

// What the retail data loaded: the INI CRC GameEngine::init computed and counts.
void reportRetailData()
{
	int things = 0;
	for (const ThingTemplate *t = TheThingFactory ? TheThingFactory->firstTemplate() : nullptr; t; t = t->friend_getNextTemplate())
		++things;
	std::printf("retail: INI CRC 0x%08X, %d object templates, %d player templates, %d maps in the map cache\n",
		TheGlobalData->m_iniCRC, things, ThePlayerTemplateStore ? ThePlayerTemplateStore->getPlayerTemplateCount() : -1,
		TheMapCache ? int(TheMapCache->size()) : -1);
}

const Int kSkirmishSeed = 12345;
Int s_skirmishSeed = kSkirmishSeed;	///< --seed
bool s_aiVsAi = false;					///< --ai-vs-ai
std::string s_aiFactions[2] = { "FactionChina", "FactionGLA" };	///< --ai-factions
std::string s_thirdAi;					///< --third-ai FACTION (batch 46d: a third player, a brutal AI)
bool s_continueAfterMismatch = false;	///< --continue-after-mismatch
Int s_dumpObjectsAt = -1;				///< --dump-objects-at FRAME (replays)
bool s_crcEveryFrame = false;				///< RTS_REPLAY_CRC_EVERY_FRAME=1 (the replay's "crc-every:" lines)
std::string s_crcReference;				///< --crc-reference FILE (resolved by the outer driver)
std::vector<std::pair<UnsignedInt, UnsignedInt>> s_crcLines;	///< a skirmish's "crc: frame N" lines (frame, CRC)

/// The skirmish's CRC lines as RUN_DIR/crc.txt, and against --crc-reference.
/// Returns the failures.
int finishCrcs()
{
	int failures = 0;
	const char *runDir = std::getenv("RTS_HEADLESS_RUN_DIR");
	if (runDir)
	{
		const std::string path = std::string(runDir) + "/crc.txt";
		FILE *f = std::fopen(path.c_str(), "wx");
		bool ok = f != nullptr;
		for (size_t i = 0; f && i < s_crcLines.size(); ++i)
			ok = std::fprintf(f, "crc: frame %u 0x%08X\n", s_crcLines[i].first, s_crcLines[i].second) > 0 && ok;
		ok = f && std::fclose(f) == 0 && ok;
		std::printf("crc-file: %zu line(s) written to %s%s\n", s_crcLines.size(), path.c_str(), ok ? "" : " (FAILED to write)");
		if (!ok)
			++failures;
	}
	if (s_crcReference.empty())
		return failures;
	std::map<UnsignedInt, UnsignedInt> reference;
	{
		FILE *f = std::fopen(s_crcReference.c_str(), "r");
		unsigned frame = 0, crc = 0;
		while (f && std::fscanf(f, " crc: frame %u 0x%x", &frame, &crc) == 2)
			reference[frame] = crc;
		if (f)
			std::fclose(f);
	}
	int compared = 0, differing = 0, missing = 0;
	for (const auto &line : s_crcLines)
	{
		const auto it = reference.find(line.first);
		if (it == reference.end())
		{
			std::printf("crc-reference: FAIL: frame %u (0x%08X) is not in the reference %s\n", line.first, line.second, s_crcReference.c_str());
			++missing;
		}
		else if (it->second != line.second)
		{
			std::printf("crc-reference: FAIL: frame %u: 0x%08X, the reference 0x%08X\n", line.first, line.second, it->second);
			++differing;
		}
		else
			++compared;
	}
	std::printf("crc-reference: %d of %zu line(s) equal the reference's (%zu lines, %s), %d differ, %d missing\n", compared, s_crcLines.size(),
		reference.size(), s_crcReference.c_str(), differing, missing);
	if (differing != 0 || missing != 0 || compared < 3)
	{
		std::printf("crc-reference: FAIL: the logic CRCs are not the reference run's (at least 3 compared, none differing)\n");
		++failures;
	}
	return failures;
}

// SkirmishGameOptionsMenu's start (skirmish setup, then reallyDoStart) without
// the menu: two slots (the idle local player and a brutal AI, which attacks it,
// so combat and deaths run), fixed factions, start positions and seed.
bool startSkirmish(const AsciiString &given)
{
	// A map in the user data's Maps folder (--maps) by its portable name,
	// "UserData\\Maps\\NAME\\NAME.map" (batch 51b), as replays and saves name it.
	AsciiString map = given;
	if (TheGameState && given.startsWithNoCase("UserData\\Maps\\"))
		map = TheGameState->portableMapPathToRealMapPath(given);
	const MapMetaData *md = TheMapCache ? TheMapCache->findMap(map) : nullptr;
	if (md == nullptr)
	{
		std::printf("skirmish: FAIL: map %s is not in the map cache\n", map.str());
		return false;
	}
	TheSkirmishGameInfo = NEW SkirmishGameInfo;
	TheSkirmishGameInfo->init();
	TheSkirmishGameInfo->clearSlotList();
	TheSkirmishGameInfo->reset();
	TheSkirmishGameInfo->setLocalIP(TheSkirmishGameInfo->getSlot(0)->getIP());
	TheSkirmishGameInfo->enterGame();
	if (!s_aiVsAi)
	{
		const char *const factions[] = { "FactionAmerica", "FactionChina" };
		for (Int i = 0; i < 2; ++i)
		{
			GameSlot slot;
			slot.setName(i == 0 ? UnicodeString(L"Native") : UnicodeString(L"AI"));
			slot.setState(i == 0 ? SLOT_PLAYER : SLOT_BRUTAL_AI, i == 0 ? UnicodeString(L"Native") : UnicodeString::TheEmptyString);
			slot.setColor(i);
			slot.setPlayerTemplate(ThePlayerTemplateStore->getTemplateNumByName(factions[i]));
			slot.setStartPos(i);
			slot.setTeamNumber(-1);
			TheSkirmishGameInfo->setSlot(i, slot);
		}
	}
	else
	{
		// --ai-vs-ai: the local player observes (SkirmishGameOptionsMenu's
		// observer choice) and two brutal AIs (China, GLA) play each other.
		GameSlot observer;
		observer.setName(UnicodeString(L"Native"));
		observer.setState(SLOT_PLAYER, UnicodeString(L"Native"));
		observer.setColor(-1);
		observer.setPlayerTemplate(PLAYERTEMPLATE_OBSERVER);
		observer.setStartPos(-1);
		observer.setTeamNumber(-1);
		TheSkirmishGameInfo->setSlot(0, observer);
		for (Int i = 0; i < 2; ++i)
		{
			const Int faction = ThePlayerTemplateStore->getTemplateNumByName(AsciiString(s_aiFactions[i].c_str()));
			if (faction < 0)
			{
				std::printf("engine: FAIL: --ai-factions: no player template %s\n", s_aiFactions[i].c_str());
				return false;
			}
			GameSlot slot;
			slot.setName(UnicodeString(L"AI"));
			slot.setState(SLOT_BRUTAL_AI, UnicodeString::TheEmptyString);
			slot.setColor(i);
			slot.setPlayerTemplate(faction);
			slot.setStartPos(i);
			slot.setTeamNumber(-1);
			TheSkirmishGameInfo->setSlot(i + 1, slot);
		}
	}
	// --third-ai FACTION (batch 46d): a third player, a brutal AI at the next
	// slot and start position (a map with three start positions or more), so
	// a player can be eliminated while the game goes on (VictoryConditions).
	if (!s_thirdAi.empty())
	{
		const Int faction = ThePlayerTemplateStore->getTemplateNumByName(AsciiString(s_thirdAi.c_str()));
		if (faction < 0)
		{
			std::printf("engine: FAIL: --third-ai: no player template %s\n", s_thirdAi.c_str());
			return false;
		}
		if (md->m_numPlayers < 3)
		{
			std::printf("engine: FAIL: --third-ai: %s has %d start positions\n", map.str(), md->m_numPlayers);
			return false;
		}
		GameSlot slot;
		slot.setName(UnicodeString(L"AI"));
		slot.setState(SLOT_BRUTAL_AI, UnicodeString::TheEmptyString);
		slot.setColor(2);
		slot.setPlayerTemplate(faction);
		slot.setStartPos(2);
		slot.setTeamNumber(-1);
		TheSkirmishGameInfo->setSlot(s_aiVsAi ? 3 : 2, slot);
	}
	TheSkirmishGameInfo->setSeed(s_skirmishSeed);
	// The starting cash stays GameInfo::reset's TheGlobalData->m_defaultStartingCash
	// (GameData.ini's DefaultStartingCash): Generals' multiplayer.ini has no
	// default MultiplayerStartingMoneyChoice, Zero Hour's default is the same 10000.
	TheSkirmishGameInfo->setMap(map);
	TheSkirmishGameInfo->setMapCRC(md->m_CRC);
	TheSkirmishGameInfo->setMapSize(md->m_filesize);
	std::printf("skirmish: %s (%s, %d players), seed %d\n", map.str(), md->m_isMultiplayer ? "multiplayer" : "solo",
		md->m_numPlayers, s_skirmishSeed);

	// reallyDoStart
	TheWritableGlobalData->m_mapName = TheSkirmishGameInfo->getMap();
	TheSkirmishGameInfo->startGame(0);
	InitRandom(TheSkirmishGameInfo->getSeed());
	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_NEW_GAME);
	msg->appendIntegerArgument(GAME_SKIRMISH);
	msg->appendIntegerArgument(DIFFICULTY_NORMAL);
	msg->appendIntegerArgument(0);
	msg->appendIntegerArgument(TheGlobalData->m_framesPerSecondLimit);
	return true;
}

// The skirmish after its frames.
int checkSkirmish()
{
	int failures = 0;
	auto check = [&failures](bool ok, const char *what) {
		std::printf("skirmish: %s %s\n", ok ? "ok  " : "FAIL", what);
		if (!ok)
			++failures;
	};
	check(TheGameLogic->isInGame() && TheGameLogic->getGameMode() == GAME_SKIRMISH, "GameLogic is in a skirmish");
	int objects = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		++objects;
	std::printf("skirmish: frame %u, %d objects, logic CRC 0x%08X\n", TheGameLogic->getFrame(), objects,
		TheGameLogic->getCRC(CRC_RECALC));
	int players = 0;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer(i);
		if (!p->isPlayableSide())
			continue;
		++players;
		int owned = 0;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			owned += obj->getControllingPlayer() == p;
		std::printf("skirmish: player %ls (%s): %d objects, $%u\n", p->getPlayerDisplayName().str(),
			p->getPlayerTemplate() ? p->getPlayerTemplate()->getName().str() : "?", owned, p->getMoney()->countMoney());
	}
	check(players == (s_thirdAi.empty() ? 2 : 3), s_thirdAi.empty() ? "two playable players" : "three playable players");
	check(objects > 0, "the map's objects were spawned");
	return failures;
}

// GameData.ini's UserDataLeafName in the retail data.
#if RTS_GENERALS
const char *const kUserDataLeaf = "Command and Conquer Generals Data";
#else
const char *const kUserDataLeaf = "Command and Conquer Generals Zero Hour Data";
#endif

// ReplaySimulation::simulateReplaysInThisProcess for one file, printing the CRCs.
int playReplay(const AsciiString &file, UnsignedInt frameLimit)
{
	std::printf("replay: %s\n", file.str());
	if (!TheRecorder->simulateReplay(file))
	{
		std::printf("replay: FAIL: cannot open the replay\n");
		return 1;
	}
	const UnsignedInt frames = TheRecorder->getPlaybackFrameCount();
	int crcs = 0;
	UnsignedInt firstMismatch = 0;
	bool dumpedObjects = false;
	while (TheRecorder->isPlaybackInProgress())
	{
		if (frameLimit != 0 && TheGameLogic->getFrame() >= frameLimit)
			break;
		TheGameLogic->UPDATE();
		// After the update getFrame() is one more than the logic frame that ran
		// (the CRC printed below as "crc: frame N" is that of getFrame() - 1).
		if (s_dumpObjectsAt >= 0 && TheGameLogic->getFrame() == UnsignedInt(s_dumpObjectsAt) + 1)
		{
			dumpedObjects = true;
			std::printf("objects: after logic frame %d\n", s_dumpObjectsAt);
			// The objects as they are after this frame, for replay_object_check.py.
			for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			{
				const Player *owner = obj->getControllingPlayer();
				std::printf("object: %u %s owner %d pos %.2f %.2f\n", (unsigned)obj->getID(), obj->getTemplate()->getName().str(),
					owner ? owner->getPlayerIndex() : -1, obj->getPosition()->x, obj->getPosition()->y);
				// The terrain alignment's inputs and result (batch 22): the ground height
				// and normal at the position, the normal's length, the angle, and the
				// transform, as float bit patterns.
				Coord3D normal = { 0, 0, 0 };
				const Coord3D *p = obj->getPosition();
				const Real ground = TheTerrainLogic->getLayerHeight(p->x, p->y, obj->getLayer(), &normal);
				const Real length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
				const Real angle = obj->getOrientation();
				auto bits = [](Real v) { UnsignedInt u; std::memcpy(&u, &v, 4); return u; };
				std::printf("align: %u %s slope %d ground %08X normal %08X %08X %08X length %08X angle %08X mtx",
					(unsigned)obj->getID(), obj->getTemplate()->getName().str(), obj->isKindOf(KINDOF_STICK_TO_TERRAIN_SLOPE) ? 1 : 0,
					bits(ground), bits(normal.x), bits(normal.y), bits(normal.z), bits(length), bits(angle));
				const Matrix3D *m = obj->getTransformMatrix();
				for (int r = 0; r < 3; ++r)
					for (int c = 0; c < 4; ++c)
						std::printf(" %08X", bits((*m)[r][c]));
				std::printf("\n");
			}
		}
		if (firstMismatch == 0 && TheRecorder->sawCRCMismatch())
		{
			firstMismatch = TheGameLogic->getFrame();
			s_afterMismatch = s_continueAfterMismatch;
		}
		if (TheGameLogic->getFrame() > 0 && (TheGameLogic->getFrame() - 1) % REPLAY_CRC_INTERVAL == 0)
		{
			++crcs;
			std::printf("crc: frame %u 0x%08X\n", TheGameLogic->getFrame() - 1, TheGameLogic->getCRC(CRC_CACHED));
		}
		// RTS_REPLAY_CRC_EVERY_FRAME=1: the logic CRC recomputed after every
		// logic frame ("crc-every: frame N 0x..."), to compare a playback
		// frame by frame between builds (batch 45: arm64 against x86-64). The
		// recomputation only reads the objects (as the recorder's own checks do).
		if (s_crcEveryFrame && TheGameLogic->getFrame() > 0)
			std::printf("crc-every: frame %u 0x%08X\n", TheGameLogic->getFrame() - 1, TheGameLogic->getCRC(CRC_RECALC));
		if (TheRecorder->sawCRCMismatch() && !s_continueAfterMismatch)
			break;
	}
	const Bool mismatch = TheRecorder->sawCRCMismatch();
	std::printf("replay: played %u of %u frames, %d logic CRCs computed, %s\n", TheGameLogic->getFrame(), frames, crcs,
		mismatch ? "CRC MISMATCH" : "no CRC mismatch");
	if (mismatch)
		std::printf("replay: first CRC mismatch seen at logic frame %u%s\n", firstMismatch,
			s_continueAfterMismatch ? " (played on; assertions after it are counted, not judged)" : "");
	if (s_assertionsAfterMismatch != 0)
		std::printf("replay: %d assertion(s) after the mismatch\n", s_assertionsAfterMismatch);
	if (std::getenv("RTS_PRINT_TRIGGER_AREAS"))
		printTriggerAreas();
	if (s_dumpObjectsAt >= 0 && !dumpedObjects)
	{
		std::printf("replay: FAIL: --dump-objects-at %d: the playback ended after logic frame %d; nothing dumped\n",
			s_dumpObjectsAt, int(TheGameLogic->getFrame()) - 1);
		return 1;
	}
	const UnsignedInt last = frameLimit != 0 && frameLimit < frames ? frameLimit : frames;
	if (s_continueAfterMismatch)
	{
		// CRCs are only reported. A playback that stops early fails, unless it
		// stopped after a mismatch: the simulation then follows another game,
		// which may end (or leave the recorded players' commands) sooner.
		if (TheGameLogic->getFrame() + 1 >= last)
			return 0;
		if (mismatch)
		{
			std::printf("replay: the playback stopped at frame %u, %u frame(s) before the recording's end, after the mismatch (not failed)\n",
				TheGameLogic->getFrame(), last - TheGameLogic->getFrame());
			return 0;
		}
		return 1;
	}
	return mismatch || TheGameLogic->getFrame() + 1 < last ? 1 : 0;
}

// The driver never deletes a directory it did not create. --root names a parent:
// each run gets a fresh directory below it (run-XXXXXX), which holds the user
// data (HOME) and, for retail runs, the install overlay the engine runs in.
namespace fs = std::filesystem;

// Whether a is b or lies below it (whole path components).
bool pathWithin(const fs::path &a, const fs::path &b)
{
	auto ai = a.begin();
	for (auto bi = b.begin(); bi != b.end(); ++bi, ++ai)
		if (ai == a.end() || *ai != *bi)
			return false;
	return true;
}

// The canonical form of a path for the guards below: false (refused) when it
// cannot be resolved, or when ".." follows a component that does not exist
// (A/missing/../link would name A/link without resolving the link).
bool guardedCanonical(const fs::path &p, fs::path &out)
{
	std::error_code ec;
	const fs::path abs = fs::absolute(p, ec);
	if (ec)
		return false;
	fs::path prefix;
	bool missing = false;
	for (const fs::path &part : abs)
	{
		if (missing && part == "..")
			return false;
		prefix /= part;
		if (!missing && !fs::exists(prefix, ec))
		{
			// A dangling link is not a missing component: creating "through" it
			// would create its target.
			if (fs::is_symlink(fs::symlink_status(prefix, ec)))
				return false;
			missing = true;
		}
	}
	out = fs::weakly_canonical(abs, ec);
	if (ec)
		return false;
	if (!out.has_filename() && out.has_parent_path() && out != out.root_path())
		out = out.parent_path();
	return true;
}

// The paths nothing the driver writes may lie in or contain: Steam's tree and
// both games' installs, under the account's home (getpwuid, whatever $HOME
// says) and under $HOME, the RTS_RETAIL_* overrides, and EXTRA (--data).
std::vector<fs::path> protectedPaths(const fs::path &extra)
{
	std::vector<fs::path> homes;
	if (const passwd *pw = getpwuid(getuid()))
		if (pw->pw_dir && pw->pw_dir[0] == '/')
			homes.push_back(pw->pw_dir);
	if (const char *home = std::getenv("HOME"))
		if (home[0] == '/')
			homes.push_back(home);
	std::vector<fs::path> candidates;
	for (const fs::path &home : homes)
	{
		const fs::path steam = home / ".local/share/Steam";
		candidates.push_back(steam);
		candidates.push_back(home / ".steam");
		candidates.push_back(steam / "steamapps/common/Command & Conquer Generals - Zero Hour");
		candidates.push_back(steam / "steamapps/common/Command and Conquer Generals");
	}
	for (const char *name : { "RTS_RETAIL_ZH_DIR", "RTS_RETAIL_GENERALS_DIR" })
		if (const char *dir = std::getenv(name))
			if (dir[0] != '\0')
				candidates.push_back(dir);
	if (!extra.empty())
		candidates.push_back(extra);
	std::vector<fs::path> result;
	for (const fs::path &c : candidates)
	{
		std::error_code ec;
		fs::path canonical;
		if (fs::exists(c, ec) && guardedCanonical(c, canonical))
			result.push_back(canonical);
	}
	return result;
}

// Why CANONICAL may not hold the driver's files, or null: it is "/", lies in or
// contains a protected path, or has a "steamapps" component (any Steam library).
// Whether the existing directory B is A or one of A's existing ancestors, by
// identity (device and inode), so that a bind mount or other alias of B is
// seen as B whatever its path.
bool identityWithin(const fs::path &a, const fs::path &b)
{
	struct stat sb;
	if (stat(b.c_str(), &sb) != 0)
		return false;
	for (fs::path p = a;; p = p.parent_path())
	{
		struct stat sp;
		if (stat(p.c_str(), &sp) == 0 && sp.st_dev == sb.st_dev && sp.st_ino == sb.st_ino)
			return true;
		if (p == p.root_path() || p.empty())
			return false;
	}
}

// Where a canonical path physically is: the device of the mount that covers it
// and the path inside that file system (the mount's root, field 4 of
// /proc/self/mountinfo, joined with the rest), so that a bind mount of a
// directory anywhere inside a protected tree is seen as inside it. Linux only;
// elsewhere (and when mountinfo cannot be read) the path itself.
struct PhysicalPath
{
	std::string device;
	fs::path path;
};

std::string unescapeMountinfo(const std::string &field)
{
	std::string out;
	for (size_t i = 0; i < field.size(); ++i)
	{
		if (field[i] == '\\' && i + 3 < field.size())
		{
			out.push_back(char(std::stoi(field.substr(i + 1, 3), nullptr, 8)));
			i += 3;
		}
		else
			out.push_back(field[i]);
	}
	return out;
}

PhysicalPath physicalPath(const fs::path &canonical)
{
	PhysicalPath result = { std::string(), canonical };
#if defined(__linux__)
	std::ifstream in("/proc/self/mountinfo");
	size_t bestLength = 0;
	bool found = false;
	for (std::string line; std::getline(in, line);)
	{
		std::istringstream fields(line);
		std::string id, parent, device, root, mountPoint;
		if (!(fields >> id >> parent >> device >> root >> mountPoint))
			continue;
		const fs::path point(unescapeMountinfo(mountPoint));
		if (!pathWithin(canonical, point))
			continue;
		const size_t length = std::distance(point.begin(), point.end());
		if (found && length < bestLength)
			continue;
		bestLength = length;
		found = true;
		fs::path physical(unescapeMountinfo(root));
		for (auto it = std::next(canonical.begin(), length); it != canonical.end(); ++it)
			physical /= *it;
		result.device = device;
		result.path = physical.lexically_normal();
	}
#endif
	return result;
}

// Whether A and B are on the same file system and one lies inside the other physically.
bool physicallyOverlap(const fs::path &a, const fs::path &b)
{
	const PhysicalPath pa = physicalPath(a), pb = physicalPath(b);
	return pa.device == pb.device && (pathWithin(pa.path, pb.path) || pathWithin(pb.path, pa.path));
}

const char *protectedReason(const fs::path &canonical, const std::vector<fs::path> &protectedList, fs::path &which)
{
	if (canonical == canonical.root_path() || identityWithin(fs::path("/"), canonical))
		return "the file system root";
	for (const fs::path &part : canonical)
		if (strcasecmp(part.c_str(), "steamapps") == 0)
			return "a Steam library (a steamapps component)";
	for (const fs::path &p : protectedList)
	{
		// By path, and by identity: the candidate (or an ancestor) is the
		// protected directory, or the protected directory (or an ancestor of
		// it) is the candidate.
		if (pathWithin(canonical, p) || pathWithin(p, canonical) || identityWithin(canonical, p) ||
				identityWithin(p, canonical) || physicallyOverlap(canonical, p))
		{
			which = p;
			return "an install or Steam's tree";
		}
	}
	return nullptr;
}

// A directory opened component by component from "/" without following links
// (O_NOFOLLOW at every step), the missing ones created (0700) when CREATE is
// set: the descriptor stays the directory that was checked, whatever is
// swapped in at its path afterwards. -1 on failure.
int openPinnedDirectory(const fs::path &canonical, bool create)
{
	int fd = open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	for (const fs::path &part : canonical.relative_path())
	{
		if (fd < 0)
			return -1;
		int next = openat(fd, part.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		if (next < 0 && errno == ENOENT && create && mkdirat(fd, part.c_str(), 0700) == 0)
			next = openat(fd, part.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		close(fd);
		fd = next;
	}
	return fd;
}

// Removes the directory NAME below the directory DIRFD and everything in it,
// through descriptors only: links are removed, never followed; nothing on
// another file system or owned by another user is entered or removed.
bool removeTreeAt(int atFd, const char *name, const struct stat *expected = nullptr)
{
	struct stat st;
	if (fstatat(atFd, name, &st, AT_SYMLINK_NOFOLLOW) != 0)
		return errno == ENOENT;
	if (st.st_uid != getuid())
		return false;
	// The caller's identity for the top entry (the run directory as created).
	if (expected != nullptr && (st.st_dev != expected->st_dev || st.st_ino != expected->st_ino))
		return false;
	if (!S_ISDIR(st.st_mode))
		return unlinkat(atFd, name, 0) == 0;
	struct stat parentSt;
	if (fstat(atFd, &parentSt) != 0 || parentSt.st_dev != st.st_dev)
		return false;
	const int fd = openat(atFd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return false;
	// The directory opened must be the one examined (not swapped meanwhile).
	struct stat opened;
	if (fstat(fd, &opened) != 0 || opened.st_dev != st.st_dev || opened.st_ino != st.st_ino)
	{
		close(fd);
		return false;
	}
	DIR *dir = fdopendir(fd);
	if (dir == nullptr)
	{
		close(fd);
		return false;
	}
	bool ok = true;
	std::vector<std::string> entries;
	while (dirent *e = readdir(dir))
		if (std::strcmp(e->d_name, ".") != 0 && std::strcmp(e->d_name, "..") != 0)
			entries.push_back(e->d_name);
	for (const std::string &e : entries)
		ok = removeTreeAt(dirfd(dir), e.c_str()) && ok;
	closedir(dir);
	return unlinkat(atFd, name, AT_REMOVEDIR) == 0 && ok;
}

// The first symbolic link, or file with more than one name (a hard link),
// below DIRECTORY (not followed into links), or false when there is none or
// DIRECTORY does not exist. The engine writes the debug options' files
// (-saveStats, -SaveDebugCRCPerFrame) with plain fopen, which would write
// through either.
bool findLinkBelow(const fs::path &directory, fs::path &found)
{
	std::error_code ec;
	if (!fs::is_directory(fs::symlink_status(directory, ec)))
		return false;
	for (fs::recursive_directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec))
	{
		const fs::file_status st = it->symlink_status(ec);
		if (fs::is_symlink(st) || (fs::is_regular_file(st) && fs::hard_link_count(it->path(), ec) > 1))
		{
			found = it->path();
			return true;
		}
	}
	return false;
}

// Whether NAME is one of the CRC word dump's files for the prefix BASE
// (Common/CRCWordDump.h): BASE.f<frame>.words or .ctx, or BASE.f<frame>.<k>.*.
bool isCrcDumpName(const std::string &name, const std::string &base)
{
	if (name.compare(0, base.size() + 2, base + ".f") != 0)
		return false;
	size_t i = base.size() + 2;
	for (int part = 0; part < 2; ++part)
	{
		const size_t digits = i;
		while (i < name.size() && name[i] >= '0' && name[i] <= '9')
			++i;
		if (i == digits)
			return false;
		const std::string rest = name.substr(i);
		if (rest == ".words" || rest == ".ctx")
			return true;
		if (part == 1 || rest.empty() || rest[0] != '.')
			return false;
		++i;
	}
	return false;
}

// Removes the old dumps of the prefix BASE from DIRECTORY (canonical, checked
// to lie inside --root): opened without following a link and required to be
// the account's own; each name unlinked through its descriptor, so a link
// planted at a dump name is removed, not followed. False (the run refused)
// when the directory cannot be opened so, or a name cannot be removed (a
// directory with a dump's name).
bool removeOldCrcDumps(const fs::path &directory, const std::string &base, int &removed)
{
	const int fd = open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return false;
	struct stat st, byPath;
	if (fstat(fd, &st) != 0 || st.st_uid != getuid() || stat(directory.c_str(), &byPath) != 0 || byPath.st_dev != st.st_dev ||
			byPath.st_ino != st.st_ino)
	{
		close(fd);
		return false;
	}
	DIR *dir = fdopendir(fd);
	if (dir == nullptr)
	{
		close(fd);
		return false;
	}
	std::vector<std::string> names;
	while (dirent *e = readdir(dir))
		if (isCrcDumpName(e->d_name, base))
			names.push_back(e->d_name);
	bool ok = true;
	for (const std::string &name : names)
	{
		if (unlinkat(dirfd(dir), name.c_str(), 0) == 0)
			++removed;
		else if (errno != ENOENT)
			ok = false;
	}
	closedir(dir);
	return ok;
}

// The run directory: made below the (checked, canonical) PARENT through a
// descriptor of PARENT opened without following links (missing components
// created that way too), so a link swapped into PARENT's path does not move
// it; created exclusively (mkdirat, 0700, a random run-XXXXXX name), and
// checked again by path and identity before use. Removed (remove) through the
// same descriptor.
struct RunDirectory
{
	fs::path path;
	int parentFd = -1;
	std::string name;
	dev_t device = 0;	///< the run directory's identity at creation
	ino_t inode = 0;

	// Whether NAME below the parent descriptor is still the directory created.
	bool unchanged() const
	{
		struct stat st;
		return parentFd >= 0 && fstatat(parentFd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISDIR(st.st_mode) &&
			st.st_dev == device && st.st_ino == inode;
	}

	bool remove(const char *sub = nullptr) const
	{
		if (!unchanged())
		{
			std::printf("engine: WARNING: the run directory %s is no longer the one created; left as it is\n", path.c_str());
			return false;
		}
		struct stat identity = {};
		identity.st_dev = device;
		identity.st_ino = inode;
		if (sub == nullptr)
			return removeTreeAt(parentFd, name.c_str(), &identity);
		// The run directory through a descriptor checked to be the one created;
		// SUB is then removed relative to that descriptor, whatever is renamed
		// into the parent meanwhile.
		const int fd = openat(parentFd, name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		if (fd < 0)
			return false;
		struct stat opened;
		if (fstat(fd, &opened) != 0 || opened.st_dev != device || opened.st_ino != inode)
		{
			close(fd);
			std::printf("engine: WARNING: the run directory %s is no longer the one created; left as it is\n", path.c_str());
			return false;
		}
		const bool ok = removeTreeAt(fd, sub);
		close(fd);
		return ok;
	}
};

bool makeRunDirectory(const fs::path &canonicalParent, const std::vector<fs::path> &protectedList, RunDirectory &out)
{
	const int parentFd = openPinnedDirectory(canonicalParent, true);
	if (parentFd < 0)
		return false;
	struct stat pinned, byPath;
	if (fstat(parentFd, &pinned) != 0 || stat(canonicalParent.c_str(), &byPath) != 0 || pinned.st_dev != byPath.st_dev ||
			pinned.st_ino != byPath.st_ino)
	{
		close(parentFd);
		return false;
	}
	static const char kChars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
	std::string name;
	for (int attempt = 0; attempt < 100; ++attempt)
	{
		name = "run-";
		unsigned char random[6];
		std::ifstream("/dev/urandom", std::ios::binary).read(reinterpret_cast<char *>(random), sizeof(random));
		for (unsigned char r : random)
			name.push_back(kChars[r % (sizeof(kChars) - 1)]);
		if (mkdirat(parentFd, name.c_str(), 0700) == 0)
			break;
		if (errno != EEXIST)
		{
			close(parentFd);
			return false;
		}
		name.clear();
	}
	fs::path created, which;
	struct stat st;
	if (name.empty() || fstatat(parentFd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISDIR(st.st_mode) ||
			st.st_uid != getuid() || !guardedCanonical(canonicalParent / name, created) ||
			created.parent_path() != canonicalParent || protectedReason(created, protectedList, which) != nullptr)
	{
		if (!name.empty())
			unlinkat(parentFd, name.c_str(), AT_REMOVEDIR);
		close(parentFd);
		return false;
	}
	out.path = created;
	out.parentFd = parentFd;
	out.name = name;
	out.device = st.st_dev;
	out.inode = st.st_ino;
	return true;
}

// A copy-on-write clone of a file (no data copied), where the file system has them.
bool cloneFile(const fs::path &from, const fs::path &to)
{
#if defined(__linux__) && defined(FICLONE)
	const int in = open(from.c_str(), O_RDONLY);
	if (in < 0)
		return false;
	const int out = open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
	bool ok = out >= 0 && ioctl(out, FICLONE, in) == 0;
	if (out >= 0)
		close(out);
	close(in);
	if (!ok && out >= 0)
		unlink(to.c_str());
	return ok;
#elif defined(__APPLE__)
	return clonefile(from.c_str(), to.c_str(), 0) == 0;
#else
	(void)from;
	(void)to;
	return false;
#endif
}

// The install as the engine's working directory without the engine being able to
// write into it (the engine writes some files to its working directory with plain
// stdio, -logAssets's PreloadedAssets.txt for one): real directories, and each
// file a copy-on-write clone, else a copy; only archives and videos (BIG and BIK,
// which nothing opens for writing) may be symbolic links to the install when the
// file system cannot clone, to keep the overlay small. New files land in the overlay.
bool makeInstallOverlay(const fs::path &install, const fs::path &overlay, int &clones, int &copies, int &links)
{
	std::error_code ec;
	clones = copies = links = 0;
	fs::create_directories(overlay, ec);
	for (fs::recursive_directory_iterator it(install, ec), end; !ec && it != end; it.increment(ec))
	{
		const fs::path rel = it->path().lexically_relative(install);
		const fs::path dest = overlay / rel;
		if (it->is_directory())
		{
			fs::create_directories(dest, ec);
			continue;
		}
		if (!it->is_regular_file())
			continue;
		if (cloneFile(it->path(), dest))
		{
			++clones;
			continue;
		}
		const std::string ext = it->path().extension().string();
		if (stricmp(ext.c_str(), ".big") == 0 || stricmp(ext.c_str(), ".bik") == 0)
		{
			fs::create_symlink(it->path(), dest, ec);
			++links;
		}
		else
		{
			fs::copy_file(it->path(), dest, ec);
			++copies;
		}
		if (ec)
			return false;
	}
	return !ec;
}

CriticalSection critSec1, critSec2, critSec3, critSec4;

} // namespace

/// PATH if it is a file; else the newest crc.txt below the directory PATH
/// (empty: none).
std::string newestCrcFile(const std::string &path)
{
	std::error_code ec;
	if (fs::is_regular_file(path, ec))
		return fs::absolute(path, ec).string();
	std::string newest;
	fs::file_time_type when;
	for (fs::recursive_directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec))
		if (it->path().filename() == "crc.txt" && it->is_regular_file(ec))
		{
			const fs::file_time_type t = it->last_write_time(ec);
			if (newest.empty() || t > when)
				newest = fs::absolute(it->path(), ec).string(), when = t;
		}
	return newest;
}

#if defined(RTS_NATIVE_W3D_CLIENT)
namespace w3dframe
{

void alsoAllowAssertion(const char *text, int count)
{
	s_allowedAssertions.emplace_back(text, count);
}

void allowAssertion(const char *text, int count)
{
	s_allowedAssertions.clear();
	s_allowedSeen = 0;
	if (text)
		alsoAllowAssertion(text, count);
}

int allowedAssertionsSeen()
{
	return s_allowedSeen;
}

bool assertionsCompiled()
{
	return kAssertionsCompiled;
}

} // namespace w3dframe
#endif

int main(int argc, char **argv)
{
	// Line buffered: a crash in the exit-time destructors must not lose the report.
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	if (const char *every = std::getenv("RTS_REPLAY_CRC_EVERY_FRAME"))
		s_crcEveryFrame = std::strcmp(every, "1") == 0;	// inherited by the --run process (launch(), bwrap)
	bool run = false;
	bool map = false;
	int frames = 0;
	std::string root;
	std::string data;
	std::string skirmish;
	std::string replay;
	std::string maps;
	std::vector<std::string> extra;
	std::string damagedFiles;	// --damaged (damaged_files.h)
	saveload::Options saveLoad;	// --save-at, --load-save, --saveload-reference, --campaign, --mission (save_load.h)
	for (int i = 1; i < argc; ++i)
	{
#if defined(RTS_NATIVE_W3D_CLIENT)
		// --pin-self-test: the shroud pin's conditions alone (no engine, no
		// data; release builds too), batch 39c.
		if (std::strcmp(argv[i], "--pin-self-test") == 0)
		{
			const int failures = shroudPinSelfTest();
			std::printf("engine: %s the shroud pin's self-test (%d failure(s))\n", failures ? "FAIL:" : "PASS", failures);
			std::fflush(stdout);
			std::_Exit(failures ? 1 : 0);	// (no engine was made: not its static destructors)
		}
#endif
		if (std::strcmp(argv[i], "--run") == 0)
			run = true;
		else if (std::strcmp(argv[i], "--map") == 0)
			map = true, extra.push_back(argv[i]);
		else if (std::strcmp(argv[i], "--retail") == 0)
			s_retail = true, extra.push_back(argv[i]);
		else if (std::strcmp(argv[i], "--data") == 0 && i + 1 < argc)
			data = argv[++i];
		else if (std::strcmp(argv[i], "--replay") == 0 && i + 1 < argc)
			replay = argv[i + 1], extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--skirmish") == 0 && i + 1 < argc)
			skirmish = argv[i + 1], extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
			frames = std::atoi(argv[i + 1]), extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--root") == 0 && i + 1 < argc)
			root = argv[++i];
		else if (std::strcmp(argv[i], "--maps") == 0 && i + 1 < argc)
			maps = argv[++i];
		else if (std::strcmp(argv[i], "--save-at") == 0 && i + 1 < argc)
			saveLoad.saveAt = unsigned(std::strtoul(argv[i + 1], nullptr, 10)), extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--load-save") == 0 && i + 1 < argc)
			saveLoad.loadFile = argv[++i];	// the outer driver copies it; the engine's process gets the leaf
		else if (std::strcmp(argv[i], "--saveload-reference") == 0 && i + 1 < argc)
		{
			std::error_code ec;
			saveLoad.reference = run ? std::string(argv[i + 1]) : fs::absolute(argv[i + 1], ec).string();
			extra.push_back(argv[i]), extra.push_back(saveLoad.reference), ++i;
		}
		else if (std::strcmp(argv[i], "--campaign") == 0 && i + 1 < argc)
			saveLoad.campaign = argv[i + 1], extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--saveload-script") == 0 && i + 1 < argc)
			saveLoad.script = argv[i + 1], extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--windows-layout-save") == 0)
			saveLoad.windowsLayout = true, extra.push_back(argv[i]);
		else if (std::strcmp(argv[i], "--second-save-after") == 0 && i + 1 < argc)
			saveLoad.secondAfter = unsigned(std::strtoul(argv[i + 1], nullptr, 10)), extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--damaged") == 0 && i + 1 < argc)
			damagedFiles = argv[i + 1], extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--mission") == 0 && i + 1 < argc)
			saveLoad.mission = std::atoi(argv[i + 1]), extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--seed") == 0 && i + 1 < argc)
			s_skirmishSeed = std::atoi(argv[i + 1]), extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--ai-vs-ai") == 0)
			s_aiVsAi = true, extra.push_back(argv[i]);
		else if (std::strcmp(argv[i], "--ai-factions") == 0 && i + 1 < argc)
		{
			const std::string both = argv[i + 1];
			const std::string::size_type comma = both.find(',');
			if (comma == std::string::npos || comma == 0 || comma + 1 == both.size() || both.find(',', comma + 1) != std::string::npos)
			{
				std::printf("engine: FAIL: --ai-factions needs two player templates, F0,F1 (given: %s)\n", argv[i + 1]);
				return 2;
			}
			s_aiFactions[0] = both.substr(0, comma), s_aiFactions[1] = both.substr(comma + 1);
			extra.push_back(argv[i]), extra.push_back(argv[++i]);
		}
		else if (std::strcmp(argv[i], "--third-ai") == 0 && i + 1 < argc)
			s_thirdAi = argv[i + 1], extra.push_back(argv[i]), extra.push_back(argv[++i]);
		else if (std::strcmp(argv[i], "--continue-after-mismatch") == 0)
			s_continueAfterMismatch = true, extra.push_back(argv[i]);
		else if (std::strcmp(argv[i], "--dump-objects-at") == 0)
		{
			// A logic frame number (>= 0); anything else, or nothing (the option
			// last), is refused, not read as 0 or ignored.
			if (i + 1 >= argc)
			{
				std::printf("engine: FAIL: --dump-objects-at needs a logic frame number (0 or more), none given\n");
				return 2;
			}
			char *end = nullptr;
			errno = 0;
			const long value = std::strtol(argv[i + 1], &end, 10);
			if (end == argv[i + 1] || *end != '\0' || errno != 0 || value < 0 || value > 0x7fffffff)
			{
				std::printf("engine: FAIL: --dump-objects-at needs a logic frame number (0 or more), not '%s'\n", argv[i + 1]);
				return 2;
			}
			s_dumpObjectsAt = Int(value), extra.push_back(argv[i]), extra.push_back(argv[++i]);
		}
		else if (std::strcmp(argv[i], "--crc-reference") == 0 && i + 1 < argc)
		{
			// The outer driver resolves it (a directory: its newest crc.txt) to
			// an absolute file before the engine runs in another directory.
			if (run)
				s_crcReference = argv[++i];
			else
			{
				s_crcReference = newestCrcFile(argv[++i]);
				if (s_crcReference.empty())
				{
					std::printf("engine: FAIL: --crc-reference %s: no crc.txt there (did the headless skirmish test run?)\n", argv[i]);
					return 2;
				}
			}
			extra.push_back("--crc-reference"), extra.push_back(s_crcReference);
		}
		else if (std::strcmp(argv[i], "--asset-baseline") == 0 && i + 1 < argc)
		{
			// Absolute: the engine process runs in another directory.
			std::error_code ec;
			s_assetBaseline = run ? std::string(argv[i + 1]) : fs::absolute(argv[i + 1], ec).string();
			extra.push_back(argv[i]), extra.push_back(s_assetBaseline), ++i;
		}
		else if (std::strcmp(argv[i], "--allow-assertion") == 0 && i + 1 < argc)
		{
			const std::string pin = argv[i + 1];
			const size_t at = pin.rfind('=');
			const int count = at == std::string::npos ? 0 : std::atoi(pin.c_str() + at + 1);
			if (at == 0 || count <= 0)
			{
				std::printf("engine: FAIL: --allow-assertion needs TEXT=COUNT, not '%s'\n", argv[i + 1]);
				return 2;
			}
			s_pinnedAssertions.push_back({ pin.substr(0, at), count, 0 });
			extra.push_back(argv[i]), extra.push_back(argv[++i]);
		}
		else if (run)
			continue; // game options, parsed by CommandLine
		else
			extra.push_back(argv[i]);
	}

	if (!run)
	{
#if defined(RTS_NATIVE_W3D_CLIENT)
		// The launching process loads no asset: its WW3D2 asset report (debug
		// builds write asset_report.txt to the working directory at exit,
		// AssetStatusClass) is off; the engine's process writes its own in
		// its run directory.
		AssetStatusClass::Peek_Instance()->Enable_Reporting(false);
#endif
		if (s_dumpObjectsAt >= 0 && replay.empty())
		{
			std::printf("engine: FAIL: --dump-objects-at needs --replay\n");
			return 2;
		}
		// The engine runs in its run directory (or the install overlay), set by the
		// -setCwd the driver passes first; a caller's -setCwd or -useCwd (parsed
		// later, CommandLine.cpp parseSetCwd/parseUseCwd) would move it, into the
		// install for one, where the engine writes some files. Refused, matched as
		// CommandLine matches options (without case).
		for (const std::string &option : extra)
		{
			if (stricmp(option.c_str(), "-setCwd") == 0 || stricmp(option.c_str(), "-useCwd") == 0)
			{
				std::printf("engine: FAIL: %s is not accepted: the driver sets the working directory\n", option.c_str());
				return 2;
			}
		}
		// Checked before anything is created: retail data is only read, so the
		// run's directory may neither lie inside the install nor contain it.
		const bool ownRoot = root.empty();
		fs::path parent;
		if (!guardedCanonical(ownRoot ? fs::temp_directory_path() : fs::path(root), parent))
		{
			std::printf("engine: FAIL: --root %s cannot be resolved safely (\"..\" after a missing component?); refusing to run\n",
				root.c_str());
			return 2;
		}
		fs::path install;
		if (!data.empty())
		{
			std::error_code ec;
			install = fs::canonical(data, ec);
			if (ec || !fs::is_directory(install))
			{
				std::printf("engine: FAIL: --data %s is not a directory\n", data.c_str());
				return 2;
			}
			if (pathWithin(parent, install) || pathWithin(install, parent))
			{
				std::printf("engine: FAIL: --root %s and --data %s overlap; refusing to run\n", parent.c_str(), install.c_str());
				return 2;
			}
		}
		// Nor may it overlap Steam's tree or either game's install (the account's,
		// $HOME's, RTS_RETAIL_ZH_DIR / RTS_RETAIL_GENERALS_DIR), whichever --data
		// names, or lie in any Steam library.
		const std::vector<fs::path> protectedList = protectedPaths(install);
		{
			fs::path which;
			if (const char *why = protectedReason(parent, protectedList, which))
			{
				std::printf("engine: FAIL: --root %s overlaps %s %s (protected); refusing to run\n", parent.c_str(), why,
					which.c_str());
				return 2;
			}
		}
		// Options that write files under a directory they name (debug builds'
		// -saveStats DIR, -saveAllStats DIR, -SaveDebugCRCPerFrame DIR) must name
		// one inside --root that holds no symbolic or hard link (the engine's
		// plain fopen would write through one, and under the isolation a hard
		// link inside --root is writable: see isolationPrefix); the engine
		// writes nowhere else.
		for (size_t i = 0; i < extra.size(); ++i)
		{
			const char *opt = extra[i].c_str();
			if (stricmp(opt, "-saveStats") != 0 && stricmp(opt, "-saveAllStats") != 0 && stricmp(opt, "-SaveDebugCRCPerFrame") != 0)
				continue;
			fs::path target, which;
			if (i + 1 >= extra.size() || !fs::path(extra[i + 1]).is_absolute() || !guardedCanonical(extra[i + 1], target) ||
					!pathWithin(target, parent) ||
					protectedReason(target, protectedList, which) != nullptr)
			{
				std::printf("engine: FAIL: %s needs an absolute directory inside --root %s; refusing\n", opt, parent.c_str());
				return 2;
			}
			fs::path link;
			if (findLinkBelow(target, link))
			{
				std::printf("engine: FAIL: %s's directory holds a link the engine would write through (%s); refusing\n", opt,
					link.c_str());
				return 2;
			}
		}
		// The same for the CRC word dump (Common/CRCWordDump.h, batches 25 and
		// 27), which the engine writes to RTS_CRC_DUMP_PREFIX.f<frame>[.<k>].
		// {words,ctx}: the two variables go together, RTS_CRC_DUMP_FRAME is a
		// frame number, and the prefix's directory is an absolute one that
		// exists inside --root (links resolved: one linked out of --root is
		// refused) and is the account's own. Its old dumps of this prefix are
		// removed before the run (removeOldCrcDumps), and the engine creates
		// each file new, never through a link (CRCWordDump.cpp), so a link
		// planted at a dump name inside --root (a symbolic one, or a hard link
		// to a file elsewhere on the same file system, which bwrap's read-only
		// mounts do not cover) is not written through. The engine inherits the
		// variables through launch() and bwrap.
		const char *dumpPrefix = std::getenv("RTS_CRC_DUMP_PREFIX");
		const char *dumpFrame = std::getenv("RTS_CRC_DUMP_FRAME");
		fs::path dumpDirectory;
		if (dumpPrefix != nullptr || dumpFrame != nullptr)
		{
			if (dumpPrefix == nullptr || dumpFrame == nullptr)
			{
				std::printf("engine: FAIL: RTS_CRC_DUMP_PREFIX and RTS_CRC_DUMP_FRAME go together (only %s is set); refusing\n",
					dumpPrefix != nullptr ? "RTS_CRC_DUMP_PREFIX" : "RTS_CRC_DUMP_FRAME");
				return 2;
			}
			char *end = nullptr;
			errno = 0;
			const unsigned long long last = std::strtoull(dumpFrame, &end, 10);
			if (dumpFrame[0] < '0' || dumpFrame[0] > '9' || *end != '\0' || errno != 0 || last > 0xFFFFFFFFull)
			{
				std::printf("engine: FAIL: RTS_CRC_DUMP_FRAME needs a logic frame number (0 to 4294967295), not '%s'; refusing\n",
					dumpFrame);
				return 2;
			}
			const fs::path prefixPath(dumpPrefix);
			fs::path which;
			if (!prefixPath.is_absolute() || prefixPath.filename().empty() ||
					!guardedCanonical(prefixPath.parent_path(), dumpDirectory) || !pathWithin(dumpDirectory, parent) ||
					protectedReason(dumpDirectory, protectedList, which) != nullptr)
			{
				std::printf("engine: FAIL: RTS_CRC_DUMP_PREFIX needs an absolute path in a directory inside --root %s (it is '%s'); refusing\n",
					parent.c_str(), dumpPrefix);
				return 2;
			}
			std::error_code ec;
			struct stat st;
			if (!fs::is_directory(dumpDirectory, ec) || stat(dumpDirectory.c_str(), &st) != 0 || st.st_uid != getuid())
			{
				std::printf("engine: FAIL: RTS_CRC_DUMP_PREFIX's directory %s does not exist or is not the account's own "
					"(the driver does not create it); refusing\n", dumpDirectory.c_str());
				return 2;
			}
		}
		if (!dumpDirectory.empty())
		{
			int removed = 0;
			if (!removeOldCrcDumps(dumpDirectory, fs::path(dumpPrefix).filename().string(), removed))
			{
				std::printf("engine: FAIL: cannot remove the old CRC dumps of %s; refusing\n", dumpPrefix);
				return 2;
			}
			std::printf("engine: CRC dump: %s.f<frame>, frames 0 to %s (%d old file(s) removed)\n", dumpPrefix, dumpFrame, removed);
		}
		RunDirectory run;
		if (!makeRunDirectory(parent, protectedList, run))
		{
			std::printf("engine: FAIL: cannot create a run directory in %s\n", parent.c_str());
			return 2;
		}
		const fs::path runDir = run.path;
		std::printf("engine: run directory %s\n", runDir.c_str());
		int status;
		if (!install.empty())
		{
			const fs::path overlay = runDir / "install";
			int clones = 0, copies = 0, links = 0;
			if (!makeInstallOverlay(install, overlay, clones, copies, links))
			{
				std::printf("engine: FAIL: cannot mirror %s into %s\n", install.c_str(), overlay.c_str());
				status = 2;
			}
			else
			{
				std::printf("engine: install overlay: %d clone(s), %d copies, %d archive link(s)\n", clones, copies, links);
				const fs::path home = runDir / "home";
				fs::create_directories(home);
				if (!maps.empty())
				{
					// User maps (a replay's custom maps) in the user data's Maps folder.
					const fs::path userMaps = home / kUserDataLeaf / "Maps";
					std::error_code ec;
					fs::create_directories(userMaps, ec);
					fs::copy(maps, userMaps, fs::copy_options::recursive, ec);
					if (ec)
						std::printf("engine: FAIL: cannot copy the maps in %s: %s\n", maps.c_str(), ec.message().c_str());
				}
				// RTS_W3D_OPTIONS_INI: the text of the user's Options.ini before the
				// run (batch 39: a stored resolution larger than the window).
				if (const char *options = std::getenv("RTS_W3D_OPTIONS_INI"))
				{
					std::error_code ec;
					fs::create_directories(home / kUserDataLeaf, ec);
					std::ofstream out(home / kUserDataLeaf / "Options.ini", std::ios::binary);
					out << options;
					if (!out)
						std::printf("engine: FAIL: cannot write Options.ini in %s\n", (home / kUserDataLeaf).c_str());
				}
				// RTS_W3D_USER_DATA: a directory whose contents are the user
				// data before the run (batch 49: Network.ini, Maps, what
				// another run left).
				if (const char *userData = std::getenv("RTS_W3D_USER_DATA"))
				{
					std::error_code ec;
					fs::create_directories(home / kUserDataLeaf, ec);
					fs::copy(userData, home / kUserDataLeaf, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
					if (ec)
					{
						std::printf("engine: FAIL: cannot copy the user data in %s: %s\n", userData, ec.message().c_str());
						return 2;
					}
				}
				// RTS_W3D_SAVES: a directory copied as the user data's Save
				// folder (batch 48: the saves of another process).
				if (const char *saved = std::getenv("RTS_W3D_SAVES"))
				{
					std::error_code ec;
					fs::create_directories(home / kUserDataLeaf, ec);
					fs::copy(saved, home / kUserDataLeaf / "Save", fs::copy_options::recursive, ec);
					if (ec)
					{
						std::printf("engine: FAIL: cannot copy the saves in %s: %s\n", saved, ec.message().c_str());
						return 2;
					}
				}
				// --load-save FILE: the file in the user data's Save folder, by
				// its leaf name for the engine's process (save_load.h).
				if (!saveLoad.loadFile.empty())
				{
					const fs::path saves = home / kUserDataLeaf / "Save";
					const fs::path leaf = fs::path(saveLoad.loadFile).filename();
					std::error_code ec;
					fs::create_directories(saves, ec);
					fs::copy_file(saveLoad.loadFile, saves / leaf, ec);
					if (ec)
					{
						std::printf("engine: FAIL: cannot copy the save %s: %s\n", saveLoad.loadFile.c_str(), ec.message().c_str());
						return 2;
					}
					extra.push_back("--load-save"), extra.push_back(leaf.string());
				}
				extra.push_back("--retail");
				if (!skirmish.empty() || !replay.empty() || !saveLoad.campaign.empty() || !saveLoad.loadFile.empty() ||
						!damagedFiles.empty())
					extra.push_back("-noshellmap");
				status = launch(argv[0], runDir.string(), overlay.string(), home.string(), extra, parent, install);
			}
			// The overlay is the driver's own; removed through the run directory's
			// descriptor (links removed, not followed).
			run.remove("install");
		}
		else
		{
			writeFixture(runDir);
			if (!damagedFiles.empty())
			{
				writeSkirmishFixture(runDir);
				writeFile(runDir, "Data/english/Generals.csf", oneTextCsf());
#if RTS_GENERALS
				// The player's folder apart from the game's, as retail data has it: a
				// development build writes the map cache of the game's own at each start.
				std::ofstream(runDir / "Data/INI/GameData.ini", std::ios::binary | std::ios::app)
					<< "GameData\r\n  UserDataLeafName = \"" << kUserDataLeaf << "\"\r\nEnd\r\n";
#endif
			}
			if (map)
				writeFile(runDir, "Maps/NativeTest/NativeTest.map", syntheticMap());
			status = launch(argv[0], runDir.string(), runDir.string(), runDir.string(), extra, parent, fs::path());
		}
		if (ownRoot)
			run.remove();
		close(run.parentFd);
		return status;
	}

	// --run is the driver's own second step: it must have come from launch()
	// (its run directory and working directory in the environment, as the
	// -setCwd right after -headless), with every path the engine takes from
	// the environment inside that run directory and no other -setCwd/-useCwd.
	// The environment can be forged, so the run directory is also checked here
	// on its own: a driver run directory (run-XXXXXX) that is not protected
	// (protectedPaths, from the account's home, not $HOME), and on Linux the
	// parent process is this same executable.
	{
		const char *runDirEnv = std::getenv(kRunDirEnvironment);
		const char *cwdEnv = std::getenv(kCwdEnvironment);
		const char *problem = nullptr;
		fs::path runPath, cwdPath, which;
		const std::vector<fs::path> protectedList = protectedPaths(fs::path());
		if (runDirEnv == nullptr || cwdEnv == nullptr)
			problem = "not started by the driver (no run directory in the environment)";
		else if (!guardedCanonical(runDirEnv, runPath) || !guardedCanonical(cwdEnv, cwdPath))
			problem = "the run or working directory cannot be resolved safely";
		else if (const char *why = protectedReason(runPath, protectedList, which))
		{
			std::printf("engine: FAIL: --run refused: the run directory %s is protected (%s %s)\n", runPath.c_str(), why,
				which.c_str());
			return 2;
		}
		else if (runPath.filename().string().rfind("run-", 0) != 0 || !fs::is_directory(runPath))
			problem = "the run directory is not a driver run directory (run-XXXXXX)";
		else if (argc < 5 || std::strcmp(argv[2], kModeFlag) != 0 || std::strcmp(argv[3], "-setCwd") != 0 ||
				std::strcmp(argv[4], cwdEnv) != 0)
			problem = "the command line does not start with the driver's mode flag and -setCwd";
		else if (!pathWithin(cwdPath, runPath))
			problem = "the working directory is not in the run directory";
#if defined(__linux__)
		if (problem == nullptr)
		{
			// The driver as the parent, or (under the driver's bwrap) as an ancestor
			// within three steps. /proc/<pid>/exe of a process in the parent user
			// namespace is not readable from inside bwrap's, /proc/<pid>/comm is: an
			// ancestor counts by its exe where readable, else by its comm equal to
			// this process's, and then only if every existing protected path is
			// read-only here (EROFS), as under the driver's isolation. This guards
			// against accidents (running --run by hand), not against a same-user
			// adversary: comm can be set by anyone (PR_SET_NAME, /proc/self/comm) and
			// is cut to 15 characters (native_headless_engine_generals matches too).
			// Under binfmt_misc emulation (qemu-user: an arm64 build tested on an
			// x86-64 host, batch 45) another process's exe is the interpreter, not
			// the program; such an ancestor counts when its memory maps hold this
			// executable (/proc/<pid>/maps, readable where exe is), and only when
			// this process runs under an emulator too (batch 45b: natively an
			// ancestor that maps the executable without running it, a debugger
			// or a reader of it, is no driver).
			auto readLine = [](const std::string &path) {
				std::ifstream in(path);
				std::string line;
				std::getline(in, line);
				return line;
			};
			std::error_code ec1;
			const fs::path self = fs::read_symlink("/proc/self/exe", ec1);
			const std::string selfComm = readLine("/proc/self/comm");
			const bool emulated = !userModeEmulator().empty();
			bool byExe = false, byComm = false;
			pid_t pid = getppid();
			for (int depth = 0; depth < 3 && pid > 1 && !ec1 && !byExe; ++depth)
			{
				std::error_code ec2;
				const fs::path exe = fs::read_symlink("/proc/" + std::to_string(pid) + "/exe", ec2);
				if (!ec2)
				{
					byExe = exe == self;
					if (!byExe && emulated)
					{
						std::ifstream maps("/proc/" + std::to_string(pid) + "/maps");
						for (std::string row; !byExe && std::getline(maps, row);)
						{
							// address perms offset dev inode path
							std::istringstream fields(row);
							std::string skip, path;
							fields >> skip >> skip >> skip >> skip >> skip >> std::ws;
							std::getline(fields, path);
							byExe = !path.empty() && fs::path(path) == self;
						}
					}
				}
				else if (!selfComm.empty() && readLine("/proc/" + std::to_string(pid) + "/comm") == selfComm)
					byComm = true;
				const std::string statLine = readLine("/proc/" + std::to_string(pid) + "/stat");
				const size_t close = statLine.rfind(')');
				pid_t parent = 0;
				if (close != std::string::npos)
					std::sscanf(statLine.c_str() + close + 1, " %*c %d", &parent);
				pid = parent;
			}
			bool protectedReadOnly = byComm;
			for (const fs::path &p : protectedList)
				if (protectedReadOnly && !(access(p.c_str(), W_OK) != 0 && errno == EROFS))
					protectedReadOnly = false;
			if (!byExe && !(byComm && protectedReadOnly))
				problem = "the parent process is not the driver (this executable)";
		}
#endif
		for (int i = 5; problem == nullptr && i < argc; ++i)
			if (stricmp(argv[i], "-setCwd") == 0 || stricmp(argv[i], "-useCwd") == 0)
				problem = "-setCwd/-useCwd are not accepted: the driver sets the working directory";
		for (const char *name : kPathEnvironment)
		{
			const char *value = std::getenv(name);
			fs::path valuePath;
			if (problem == nullptr && (value == nullptr || value[0] != '/' || !guardedCanonical(value, valuePath) ||
					!pathWithin(valuePath, runPath)))
				problem = "an environment path (HOME, XDG_*, TMPDIR, TMP, TEMP) is not in the run directory";
		}
		if (problem != nullptr)
		{
			std::printf("engine: FAIL: --run refused: %s\n", problem);
			return 2;
		}
	}
	// Test hook for the isolation (native_headless_isolation): try to create the
	// file RTS_ISOLATION_TEST_WRITE names, only in a directory that holds a
	// .rts_isolation_test marker (a test's fake install), and report.
	if (const char *target = std::getenv("RTS_ISOLATION_TEST_WRITE"))
	{
		const fs::path t(target);
		std::error_code ec;
		if (fs::exists(t.parent_path() / ".rts_isolation_test", ec))
		{
			const int fd = open(target, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
			const int error = errno;
			if (fd >= 0)
				close(fd);
			std::printf("engine: isolation test: creating %s: %s\n", target, fd >= 0 ? "created" : std::strerror(error));
			return 0;
		}
	}

	// WinMain: critical sections, the memory manager, the startup command line.
	TheAsciiStringCriticalSection = &critSec1;
	TheUnicodeStringCriticalSection = &critSec2;
	TheDmaCriticalSection = &critSec3;
	TheMemoryPoolCriticalSection = &critSec4;
	initMemoryManager();
	CommandLine::parseCommandLineForStartup();
	// WinMain's version info: the game's (BuildVersion.h, GeneratedVersion.h).
	TheVersion = NEW Version;
	TheVersion->setVersion(VERSION_MAJOR, VERSION_MINOR, VERSION_BUILDNUM, VERSION_LOCALBUILDNUM, AsciiString(VERSION_BUILDUSER),
		AsciiString(VERSION_BUILDLOC), AsciiString(__TIME__), AsciiString(__DATE__));
	DebugSetCrashHandler(crashHandler);

#if defined(RTS_NATIVE_W3D_CLIENT)
	// WinMain's initializeAppWindows: the application window, the shim's SDL3
	// / OpenGL window, hidden, on SDL's offscreen driver with Mesa's llvmpipe
	// through EGL unless the environment chose (w3d_frame.h).
	{
		std::string why;
		if (!w3dframe::createWindow(why))
		{
			std::printf("engine: SKIP: no GL window: %s\n", why.c_str());
			// WinMain's teardown of what was set up so far (without it the
			// exit-time destructors abort: the skip became a failure, 134).
			delete TheVersion;
			TheVersion = nullptr;
			DebugSetCrashHandler(nullptr);
			shutdownMemoryManager();
			TheAsciiStringCriticalSection = nullptr;
			TheUnicodeStringCriticalSection = nullptr;
			TheDmaCriticalSection = nullptr;
			TheMemoryPoolCriticalSection = nullptr;
			return 77;
		}
	}
	// The detail level's test hooks (batch 41b; w3d_frame.h).
	w3dframe::applyDetailHooks();
	// The movie tests (batch 42) need the native video player.
	if ((std::getenv("RTS_W3D_INTRO") || std::getenv("RTS_W3D_MOVIE")) && !w3dnative::hasMoviePlayer())
	{
		std::printf("engine: SKIP: the movie tests need a build with RTS_BUILD_FFMPEG_VIDEO (no movie player)\n");
		w3dframe::destroyWindow();
		delete TheVersion;
		TheVersion = nullptr;
		DebugSetCrashHandler(nullptr);
		shutdownMemoryManager();
		TheAsciiStringCriticalSection = nullptr;
		TheUnicodeStringCriticalSection = nullptr;
		TheDmaCriticalSection = nullptr;
		TheMemoryPoolCriticalSection = nullptr;
		return 77;
	}
#endif
	// GameMain: the frame pacer, CreateGameEngine (the headless engine), init.
	TheFramePacer = new FramePacer();
	TheGameEngine = CreateGameEngine();
	s_inInit = true;
	TheGameEngine->init();
	s_inInit = false;
	std::printf("engine: GameEngine::init returned (%d assertion(s))\n", s_assertions);
	// The version WinMain sets (the game's Main/CMakeLists.txt writes
	// BuildVersion.h: Zero Hour 1.4.601, Generals 1.8.601 outside VC6): the
	// replay header and the executable CRC carry it (review of batch 38).
	s_versionOk = TheVersion && TheVersion->getVersionNumber() == ((UnsignedInt(VERSION_MAJOR) << 16) | UnsignedInt(VERSION_MINOR));
	std::printf("engine: version %s, number 0x%08X (the game's %d.%d.%d): %s\n", TheVersion ? TheVersion->getAsciiVersion().str() : "none",
		TheVersion ? TheVersion->getVersionNumber() : 0u, VERSION_MAJOR, VERSION_MINOR, VERSION_BUILDNUM, s_versionOk ? "ok" : "FAIL");
	if (map)
	{
		// What GameEngine::init does for "-file Maps\\NativeTest.map" (a debug-only
		// option, so release builds start the map here the same way): no shell
		// map or intro, the pending file, and a single player MSG_NEW_GAME that
		// the first frame's GameLogic::update turns into startNewGame.
		TheWritableGlobalData->m_shellMapOn = FALSE;
		TheWritableGlobalData->m_playIntro = FALSE;
		TheWritableGlobalData->m_pendingFile = "Maps\\NativeTest\\NativeTest.map";
		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
		msg->appendIntegerArgument(DIFFICULTY_NORMAL);
		msg->appendIntegerArgument(0);
		InitRandom(0);
	}
	reportSubsystems();
	const int subsystems = int(sizeof(kInitOrder) / sizeof(kInitOrder[0]));
	const int created = countCreated();
	if (s_retail)
		reportRetailData();
	int skirmishFailures = checkBitSetCRC();
	if (!skirmish.empty() && !startSkirmish(AsciiString(skirmish.c_str())))
		++skirmishFailures;
	// The save and load checks (batch 46, save_load.h) run the engine's frames themselves.
	const bool saveLoadMode = saveLoad.saveAt != 0 || !saveLoad.loadFile.empty();
	saveLoad.endFrame = unsigned(frames);
	int saveLoadFailures = 0;
	if (!saveLoad.campaign.empty() && !saveload::startCampaign(saveLoad))
		++saveLoadFailures;
	bool skirmishStarted = false, areasPrinted = false;
	UnsignedInt skirmishEnded = 0; // the last logic frame, once the game has ended
	// With --replay, --frames limits the playback instead.
#if defined(RTS_NATIVE_W3D_CLIENT)
	// The intro's tests (batch 42) run the engine's frames themselves from the first.
	const char *introMode = skirmish.empty() && replay.empty() && !map ? std::getenv("RTS_W3D_INTRO") : nullptr;
	const int engineFrames = replay.empty() && !introMode && !saveLoadMode ? frames : 0;
#else
	const int engineFrames = replay.empty() && !saveLoadMode ? frames : 0;
#endif
#if defined(RTS_NATIVE_W3D_CLIENT)
	// The W3D client's init mode: the shell map behind the main menu.
	s_menuRun = skirmish.empty() && replay.empty() && !map && !saveLoadMode && saveLoad.campaign.empty();
#endif
#if defined(RTS_NATIVE_W3D_CLIENT)
	// RTS_W3D_MINIMIZE_AT=N: the window minimised at engine frame N of a
	// skirmish (w3d_frame.h, armMinimize).
	const int minimizeAt = std::getenv("RTS_W3D_MINIMIZE_AT") ? std::atoi(std::getenv("RTS_W3D_MINIMIZE_AT")) : -1;
#endif
	for (int frame = 0; frame < engineFrames; ++frame)
	{
		const UnsignedInt logicFrame = TheGameLogic->getFrame();
#if defined(RTS_NATIVE_W3D_CLIENT)
		if (frame == minimizeAt && !skirmish.empty())
			w3dframe::armMinimize();	// the engine update of this frame, the wait inside it
		else
#endif
		TheGameEngine->update();
		// The brutal AI may win: the game then ends (VictoryConditions) and the
		// client leaves it; the frames stop there.
		if (!skirmish.empty())
		{
			if (TheGameLogic->isInGame() && TheGameLogic->getGameMode() == GAME_SKIRMISH)
			{
				// Batch 51e: the game is in before its map is: the areas exist
				// once the logic has run its first frame (51d printed none).
				if (!areasPrinted && TheGameLogic->getFrame() > 0 && !TheGameLogic->isLoadingMap() && std::getenv("RTS_PRINT_TRIGGER_AREAS"))
					printTriggerAreas(), areasPrinted = true;
				skirmishStarted = true;
			}
			else if (skirmishStarted)
			{
				skirmishEnded = logicFrame;
				std::printf("skirmish: the game ended after logic frame %u (GameEngine::update %d)\n", logicFrame, frame + 1);
				break;
			}
		}
		// The CRC GameLogic::update computed this frame (solo games: every
		// REPLAY_CRC_INTERVAL frames), as the replay records it.
		if (!skirmish.empty() && TheGameLogic->isInGame() && TheGameLogic->getFrame() > 0
			&& (TheGameLogic->getFrame() - 1) % REPLAY_CRC_INTERVAL == 0)
		{
			std::printf("crc: frame %u 0x%08X\n", TheGameLogic->getFrame() - 1, TheGameLogic->getCRC(CRC_CACHED));
			if (s_crcLines.empty() || s_crcLines.back().first != TheGameLogic->getFrame() - 1)
				s_crcLines.emplace_back(TheGameLogic->getFrame() - 1, TheGameLogic->getCRC(CRC_CACHED));
		}
	}
	if (engineFrames > 0)
		std::printf("engine: %d GameEngine::update frame(s) ran\n", engineFrames);
#if defined(RTS_NATIVE_W3D_CLIENT)
	// The frame the client drew last, in the game (before the skirmish's
	// checks leave it), once the control bar has slid in (logic paused
	// meanwhile): written as a PNG into the run directory and checked
	// against the reference grid (w3d_frame.h), with what the GL device did.
	int frameFailures = 0;
	if ((engineFrames > 0 || introMode) && skirmish.empty() && replay.empty())
	{
		if (const char *sweep = std::getenv("RTS_W3D_DETAIL_SWEEP"))
			frameFailures += w3dframe::checkDetailSweep(sweep);	// init mode: the detail level over many CPUs (batch 41c)
		else if (const char *display = std::getenv("RTS_W3D_DISPLAY"))
			frameFailures += w3dframe::checkDisplay(display);	// init mode: display modes and full screen (batch 43)
		else if (introMode)
			frameFailures += w3dframe::checkIntro(introMode);	// init mode with the intro: its movies to the main menu
		else if (std::getenv("RTS_W3D_MOVIE"))
			frameFailures += w3dframe::checkMovies();	// init mode: a movie in a window, missing and damaged movies
		else if (const char *match = std::getenv("RTS_W3D_MATCH"))
			frameFailures += w3dframe::checkMatch(match);	// init mode: from the main menu into a match
		else if (const char *lan = std::getenv("RTS_W3D_LAN"))
			frameFailures += w3dframe::checkLan(lan);	// init mode: one client of a network game (batch 49)
		else if (const char *saves = std::getenv("RTS_W3D_SAVELOAD"))
			frameFailures += w3dframe::checkSaveLoad(saves);	// init mode: save and load through the menus (batch 48)
		else
			frameFailures += w3dframe::checkMenu();	// init mode: the shell map and the main menu
		// The pins' self-test: the state machine's assertion raised outside
		// any unit's update is not the traced loop, so it is not allowed
		// (batch 38 allowed the message anywhere). Not counted afterwards.
		if (kAssertionsCompiled)
		{
			const int assertions = s_assertions, unexpected = s_unexpectedAssertions;
			crashHandler("ASSERTION FAILURE: checkfortransitionsnum is > 20 (the driver's self-test: outside any unit's update)");
			const bool refused = s_unexpectedAssertions == unexpected + 1;
			s_assertions = assertions;
			s_unexpectedAssertions = unexpected;
			std::printf("engine: %s the shell map pins refuse the state machine's assertion outside any unit's update\n", refused ? "ok   " : "FAIL:");
			frameFailures += refused ? 0 : 1;
			// The shroud's pin (batch 39b): W3DShroud.cpp's other site, and the
			// init's own message outside the shell map's load, are refused
			// through the handler; each condition alone: shroudPinSelfTest
			// (--pin-self-test, native_w3d_engine_pin_selftest).
			for (const char *other : { "ASSERTION FAILURE: ReAcquire of existing shroud texture",
					 "ASSERTION FAILURE: ReAcquire of existing shroud textures" })
			{
				const int before = s_unexpectedAssertions, shroud = s_shellMapShroud;
				crashHandler(other);
				const bool no = s_unexpectedAssertions == before + 1 && s_shellMapShroud == shroud;
				s_assertions = assertions;
				s_unexpectedAssertions = unexpected;
				std::printf("engine: %s the shell map pins refuse \"%s\" (the driver's self-test: outside the shell map's load)\n",
					no ? "ok   " : "FAIL:", other);
				frameFailures += no ? 0 : 1;
			}
		}
		if (s_shellMapAssertions != 0)
		{
			std::string frames;
			for (const auto &f : s_shellMapFrames)
				frames += " " + std::to_string(f.first) + (f.second > 1 ? "x" + std::to_string(f.second) : "");
			std::string loopers;
			for (const auto &l : s_shellMapLoopers)
				loopers += std::string(loopers.empty() ? "" : ", ") + l.first + " (" + std::to_string(l.second) + ")";
			std::printf("engine: %d shell map assertion(s), each the traced retail logic (kShellMapAssertions): %d of the Patriot's laser, "
				"%d of an immobile attacker's state machine (%s), %d of the shroud's second initialization; logic frames:%s\n",
				s_shellMapAssertions, s_shellMapPatriot, s_shellMapStateMachine, loopers.empty() ? "none" : loopers.c_str(), s_shellMapShroud,
				frames.c_str());
		}
	}
	else if (engineFrames > 0)
	{
		frameFailures += w3dframe::checkMinimize();
		frameFailures += w3dframe::settleUi();
		frameFailures += w3dframe::checkFrame();
		frameFailures += w3dframe::checkInput();
		frameFailures += w3dframe::checkCursor();
		w3dframe::resumeLogic();
	}
#endif
	if (saveLoadFailures == 0 && saveLoad.saveAt != 0)
		saveLoadFailures += saveload::runSaveAt(saveLoad);
	else if (saveLoadFailures == 0 && !saveLoad.loadFile.empty())
		saveLoadFailures += saveload::runLoadSave(saveLoad);
	int damagedFailures = 0;
	if (!damagedFiles.empty())
	{
#if defined(RTS_NATIVE_W3D_CLIENT)
		std::printf("engine: FAIL: --damaged is the headless driver's\n");
		++damagedFailures;
#else
		damagedFailures = damaged::run(damagedFiles, s_retail,
			[](const std::function<void(ChunkWriter &)> &scripts) { return syntheticMap(true, scripts); }, startSkirmish);
#endif
	}
	const int crcFailures = skirmish.empty() ? 0 : finishCrcs();
	int replayFailures = 0;
	if (!replay.empty())
		replayFailures = playReplay(AsciiString(replay.c_str()), UnsignedInt(frames));
	const int mapFailures = map ? checkMap() : 0;
	if (!skirmish.empty() && skirmishFailures == 0)
	{
		if (skirmishEnded == 0)
		{
		if (s_retail && std::getenv("RTS_PRINT_LAUNCH_BONES") && TheGameLogic)
		{
			// The pristine primary launch offset (the cached bones the game used) of
			// one object per template, for a cross-check against the .w3d files.
			std::vector<std::string> seen;
			for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			{
				const Drawable *draw = obj->getDrawable();
				const std::string name = obj->getTemplate()->getName().str();
				if (!draw || std::find(seen.begin(), seen.end(), name) != seen.end())
					continue;
				Matrix3D m(true);
				if (draw->getProjectileLaunchOffset(PRIMARY_WEAPON, 0, &m, TURRET_INVALID, nullptr, nullptr))
				{
					seen.push_back(name);
					const Vector3 t = m.Get_Translation();
					std::printf("bones: %s primary launch offset (%.6f, %.6f, %.6f), scale %g\n", name.c_str(), t.X, t.Y, t.Z, draw->getScale());
				}
			}
		}
			skirmishFailures = checkSkirmish();
			// Leave the game as the menus do, so the recorder finishes the replay
			// (its header gets the end time and frame count).
			TheMessageStream->appendMessage(GameMessage::MSG_CLEAR_GAME_DATA);
			TheGameEngine->update();
		}
		std::printf("skirmish: game cleared (%s), replay in %s\n", TheGameLogic->isInGame() ? "still in game" : "out of the game",
			TheRecorder->getReplayDir().str());
	}

#if defined(RTS_NATIVE_W3D_CLIENT)
	// Last, the engine still there: a screenshot's saving thread started, and
	// an SDL quit is WinMain's WM_CLOSE.
	if (engineFrames > 0 && !skirmish.empty())
	{
		frameFailures += w3dframe::startScreenshot();
		frameFailures += w3dframe::checkQuit();
	}
#endif
#if !defined(RTS_NATIVE_W3D_CLIENT)
	const int frameFailures = 0;
	if (s_retail && headless::w3d::isInitialized())
	{
		// The model data the headless W3DModelDraw loaded for logic's bone queries.
		const headless::w3d::Stats &w3d = headless::w3d::stats();
		std::printf("w3d: %d file(s) loaded, %d model(s) created, %d model name(s) without a prototype, "
			"%d sub-object bone lookup(s) past LOD 0\n", w3d.filesLoaded, w3d.modelsCreated, w3d.modelsMissing,
			w3d.subObjectLodIndexBeyondLod0);
		// The asset errors, collected by the headless W3D registry in every build
		// and before and after a replay's mismatch alike (not from assertions).
		for (const std::string &error : w3d.assetErrors)
			recordAssetError(error);
		for (const std::string &name : w3d.missingNames)
			recordAssetError("model name without a prototype: " + name);
	}
#endif

	// GameMain and WinMain teardown.
	delete TheFramePacer;
	TheFramePacer = nullptr;
	delete TheGameEngine;
	TheGameEngine = nullptr;
	delete TheVersion;
	TheVersion = nullptr;
#if defined(RTS_NATIVE_W3D_CLIENT)
	w3dframe::destroyWindow();
	// Joined there, before the memory manager goes (the thread allocates).
	if (engineFrames > 0 && !skirmish.empty())
		frameFailures += w3dframe::checkScreenshotJoined();
#endif
	DebugSetCrashHandler(nullptr);
	// WaterSettings[] is a static array whose strings the water INI filled: release
	// them while the allocator exists (their destructors run at exit, after
	// shutdownMemoryManager, and would free into a deleted allocator).
	for (Int i = 0; i < TIME_OF_DAY_COUNT; ++i)
		WaterSettings[i] = WaterSetting();
	shutdownMemoryManager();
	// WinMain clears the critical sections last: strings destroyed at exit (static
	// tables) must not lock these objects once they are gone.
	TheAsciiStringCriticalSection = nullptr;
	TheUnicodeStringCriticalSection = nullptr;
	TheDmaCriticalSection = nullptr;
	TheMemoryPoolCriticalSection = nullptr;
	std::printf("engine: shut down\n");

	// The verdict: every subsystem, and exactly the expected assertions.
	int failures = 0;
	if (!s_versionOk)
	{
		std::printf("engine: FAIL: the version is not the game's (BuildVersion.h)\n");
		++failures;
	}
	if (created != subsystems)
	{
		std::printf("engine: FAIL: %d of %d subsystems created\n", created, subsystems);
		++failures;
	}
	if (replayFailures != 0)
	{
		std::printf("engine: FAIL: the replay did not play back cleanly\n");
		++failures;
	}
	if (skirmishFailures != 0)
	{
		std::printf("engine: FAIL: %d skirmish check(s)\n", skirmishFailures);
		++failures;
	}
	if (mapFailures != 0)
	{
		std::printf("engine: FAIL: %d map check(s)\n", mapFailures);
		++failures;
	}
	if (frameFailures != 0)
	{
		std::printf("engine: FAIL: %d frame check(s)\n", frameFailures);
		++failures;
	}
	if (crcFailures != 0)
	{
		std::printf("engine: FAIL: %d CRC check(s)\n", crcFailures);
		++failures;
	}
	if (damagedFailures != 0)
	{
		std::printf("engine: FAIL: %d damaged file check(s)\n", damagedFailures);
		++failures;
	}
	if (saveLoadFailures != 0)
	{
		std::printf("engine: FAIL: %d save and load check(s)\n", saveLoadFailures);
		++failures;
	}
	if (s_unexpectedAssertions != 0)
	{
		std::printf("engine: FAIL: %d unexpected assertion(s)\n", s_unexpectedAssertions);
		for (size_t i = 0; i < s_unexpectedOrder.size() && i < 20; ++i)
			std::printf("engine: unexpected (%d, the self-tests' with them): %s\n", s_unexpectedTexts[s_unexpectedOrder[i]], s_unexpectedOrder[i].c_str());
		++failures;
	}
	for (const PinnedAssertion &pin : s_pinnedAssertions)
	{
		const bool right = pin.seen == (kAssertionsCompiled ? pin.count : 0);
		std::printf("engine: %s%d assertion(s) with \"%s\" (--allow-assertion: %d%s)\n", right ? "" : "FAIL: ", pin.seen, pin.text.c_str(),
			pin.count, kAssertionsCompiled ? "" : "; none is compiled in");
		failures += right ? 0 : 1;
	}
	if (s_teardownDoorsAssertions != 0)
		std::printf("engine: %d cargo plane door assertion(s) while the map was torn down (allowed: kTeardownDoorsAssertion)\n",
			s_teardownDoorsAssertions);
	if (s_noCurrentStateAssertions != 0)
		std::printf("engine: %d assertion(s) for a state machine with no current state while saving or loading "
			"(allowed: kNoCurrentStateAssertions)\n", s_noCurrentStateAssertions);
	if (s_statelessUpdateAssertions != 0)
		std::printf("engine: %d assertion(s) for an AI update whose state machine has no current state "
			"(allowed: kStatelessUpdateAssertion)\n", s_statelessUpdateAssertions);
	if (s_idleDeliveryAssertions != 0)
		std::printf("engine: %d assertion(s) for a payload delivery whose AI went idle on the way (allowed: kIdleDeliveryAssertion)\n",
			s_idleDeliveryAssertions);
	if (s_tunnelGuardLoopAssertions != 0)
		std::printf("engine: %d assertion(s) for a state machine loop of a unit ordered to guard its tunnel network "
			"(allowed: the driver's guardtn)\n", s_tunnelGuardLoopAssertions);
	if (s_bonelessLaunchAssertions != 0)
		std::printf("engine: %d assertion(s) for a launcher whose retail draw data names no launch bone (allowed: kBonelessLaunchAssertion)\n",
			s_bonelessLaunchAssertions);
	if (s_nativeGapAssertions != 0)
	{
		// The model bones load natively since batch 14: a gap is a regression.
		std::printf("engine: FAIL: %d native gap assertion(s) (KNOWN GAP above)\n", s_nativeGapAssertions);
		++failures;
	}
	if (s_retail)
	{
		// Each asset error, for comparing with (or re-deriving) the baseline:
		//   grep -h '^engine: asset error: ' LOGS | sed 's/^engine: asset error: //' | sort -u
		std::vector<std::string> baseline;
		bool baselineRead = false;
		if (!s_assetBaseline.empty())
		{
			std::ifstream in(s_assetBaseline);
			baselineRead = bool(in);
			for (std::string line; std::getline(in, line);)
			{
				while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
					line.pop_back();
				if (!line.empty() && line[0] != '#')
					baseline.push_back(line);
			}
			if (!baselineRead)
			{
				std::printf("engine: FAIL: cannot read the asset baseline %s\n", s_assetBaseline.c_str());
				++failures;
			}
		}
		// RTS_ASSET_BASELINE_RECORD=1 (exactly): print them without judging, to
		// re-derive the baseline. Otherwise a retail run needs a baseline.
		const char *recordEnv = std::getenv("RTS_ASSET_BASELINE_RECORD");
		// A damaged map shows other models than the game's maps do: not judged.
		const bool record = (recordEnv != nullptr && std::strcmp(recordEnv, "1") == 0) || !damagedFiles.empty();
		if (!record && s_assetBaseline.empty())
		{
			std::printf("engine: FAIL: a retail run needs --asset-baseline (or RTS_ASSET_BASELINE_RECORD=1)\n");
			++failures;
		}
		int unlisted = 0;
		for (const std::string &error : s_assetErrors)
		{
			const bool listed = std::find(baseline.begin(), baseline.end(), error) != baseline.end();
			std::printf("engine: asset error: %s\n", error.c_str());
			if (baselineRead && !listed && !record)
			{
				std::printf("engine: FAIL: asset error not in the baseline: %s\n", error.c_str());
				++unlisted;
			}
		}
		if (unlisted != 0)
			++failures;
		std::printf("engine: %d distinct asset error(s)%s\n", int(s_assetErrors.size()),
			record ? " (recorded, not judged)" : baselineRead ? (unlisted ? ", some not in the baseline" : ", all in the baseline") : " (no baseline)");
	}
	for (const ExpectedAssertion &e : kExpectedAssertions)
	{
		if (s_retail)
			break;
		const int want = kAssertionsCompiled ? e.count + (map ? kGameStartAssertions : 0) : 0;
		if (e.seen != want)
		{
			std::printf("engine: FAIL: '%s' asserted %d time(s), expected %d\n", e.message, e.seen, want);
			++failures;
		}
	}
	if (s_nativeGapAssertions != 0)
	{
		std::printf("engine: KNOWN GAP: %d assertion(s) from native gaps (logic reading W3D model bones that did not load); "
			"the simulation differs from the Windows client's there\n", s_nativeGapAssertions);
		for (int g = 0; g < kNativeGapCount; ++g)
			if (s_nativeGapSeen[g] != 0)
				std::printf("engine: KNOWN GAP:   %d x '%s'\n", s_nativeGapSeen[g], kNativeGapAssertions[g]);
	}
	if (failures != 0)
		return 1;
	std::printf("engine: PASS: %d of %d subsystems, %d expected assertion(s) (%s build)\n",
		created, subsystems, s_assertions, kAssertionsCompiled ? "assertion" : "release");
	return 0;
}
