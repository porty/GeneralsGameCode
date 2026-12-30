// The native W3D client's driver (engine_main.cpp built with
// RTS_NATIVE_W3D_CLIENT, batch 37; review fixes batch 37b): the application
// window before the engine, and the drawn frame checked after its frames.
// Compiled like the game engine.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../user_mode_emulator.h"

#include <string>

namespace w3dnative
{
struct DeviceReport;
}

namespace w3dframe
{

/// What is wrong with a device report of frames drawn whole (checkFrame's
/// verdict: draws refused, unsupported or lost, GL errors, debug messages,
/// shader logs, failed programs, device counts); empty: nothing.
std::vector<std::string> deviceProblems(const w3dnative::DeviceReport &r);

/// The shim's GL window as ApplicationHWnd (hidden; SDL's offscreen driver
/// and Mesa's llvmpipe through EGL, over the environment's, unless
/// RTS_W3D_ANY_DRIVER is set; "frame: video driver NAME" printed). False
/// (WHY) without a GL window or context: the run skips (77). Also installs
/// the engine's window-service hook that keeps one frame of the map's
/// loading screen (a negative fixture of the frame check).
bool createWindow(std::string &why);
void destroyWindow();

/// After the game's frames: logic paused (the logic frame, and so the CRCs,
/// stay those of the frames run), the client updated until the control bar
/// has slid in (its animation reports finished: AnimateWindowManager), at
/// most RTS_W3D_UI_WAIT_SECONDS of real time (default 120) and
/// RTS_W3D_UI_WAIT_FRAMES updates (default 20000), then one more frame.
/// Returns the failures (the bar never appearing is one).
/// RTS_W3D_FRAME_HIDE_CONTROL_BAR=1 hides the bar first (a negative run: it
/// must fail).
int settleUi();
/// RTS_W3D_TEST_TIME_SCALE (default 1; below 1 is 1): the factor on the W3D
/// tests' guards of real time (settleUi's limit, the drivers'
/// framesUntilSeconds but the movie driver's), for a tree run under an
/// emulator (batch 45: RTS_NATIVE_TEST_TIMEOUT_SCALE sets it). Not on the
/// movie checks, which time playback against the real clock.
double testTimeScale();
/// The user-mode emulator running this process (batch 45; ../user_mode_emulator.h).
using ::userModeEmulator;
/// Logic resumed (after checkFrame).
void resumeLogic();

/// RTS_W3D_MINIMIZE_AT=N (the driver's frames loop, engine frame N of a
/// skirmish): SDL_EVENT_WINDOW_MINIMIZED pushed and pumped, one engine update run;
/// the window-service hook pushes SDL_EVENT_WINDOW_RESTORED after 30
/// service passes in the minimised state. checkMinimize (after the frames):
/// the passes were seen, the window restored, and logic did not advance
/// during them (Win32GameEngine::update's wait while iconic, single player).
/// The skirmish's CRC lines, compared with the headless run's afterwards,
/// show the simulation unchanged. Returns the failures.
void armMinimize();
int checkMinimize();

/// The back buffer of the last frame W3DDisplay drew: written as
/// RUN_DIRECTORY/w3d_frame.png and checked: what the GL device did (every
/// draw issued, none refused, unsupported, lost or failed; no GL error;
/// Direct3DCreate8's adapter device 16 x 16) and the image against a
/// reference grid of per-cell means (RTS_W3D_FRAME_REFERENCE, a file of
/// Tests/Native/Data), with the HUD clock masked. Permanent self-tests: the
/// device-report verdict rejects a fixture per counter, and the image check
/// rejects transformed frames (gradient, R/B swap, inverted, mirrored,
/// upside down, noise, the control bar replaced by terrain rows, the UI
/// missing) and the loading screen's frame. Returns the failures.
int checkFrame();

/// Input end to end (w3d_input.cpp; run with logic paused, after
/// checkFrame): synthetic SDL events pushed into the window's queue reach the
/// engine through its own event loop: focus, motion, a left click on the
/// local dozer (selected, the command card's construction buttons, the
/// frame's command card region redrawn), a right click deselecting, a radar
/// click moving the camera, the wheel zooming, the right arrow scrolling,
/// SDL's text input reaching the chat's text entry as GWM_IME_CHAR (a key
/// typed: one character; backspace edits), a
/// resize reaching the HWND, focus lost ignoring motion. Returns the failures.
int checkInput();

/// The cursor (w3d_input.cpp; after checkInput): the native W3D mouse
/// decoded every .ANI file Mouse.ini names; on SDL's offscreen driver it
/// draws the cursor into the frame: over the ground, a unit, the ground with
/// the dozer selected and the control bar, the engine's cursor (NORMAL /
/// ARROW, SELECTING, MOVETO, ARROW) is drawn with its hot spot on the pushed
/// mouse position, its opaque pixels found in the frame there (not with the
/// mouse away); hidden when invisible; in the OS display SDL's cursor is that
/// file's. Returns the failures.
int checkCursor();

/// The main menu (w3d_input.cpp; the driver's init mode: the shell map
/// on): after the frames, the shell active with MainMenu.wnd on top and the
/// shell map's game behind it, its buttons shown; the mouse over OPTIONS
/// highlights it (state and pixels); SOLO PLAY shows its group and BACK
/// returns; OPTIONS pushes the options screen and its BACK pops it; EXIT GAME
/// quits the engine. Frames written as w3d_menu*.png. Returns the failures.
int checkMenu();

/// The detail level's test hooks (batch 41b; before the engine's init): with
/// RTS_W3D_TEST_GPU_RENDERER the shim's adapter names that renderer (a GPU's:
/// the native detail level's High branch runs on llvmpipe), with
/// RTS_W3D_TEST_CPU_MHZ that clock replaces the one cpudetect measured.
/// Neither is read by the client: the hooks are the test driver's.
/// (On macOS, batch 53, the tests' OpenGL is the machine's GPU: unless
/// RTS_W3D_ANY_DRIVER the adapter names a software rasterizer there without
/// the variable, so that the tests run at the detail level llvmpipe gives,
/// which the reference grids were recorded at.)
void applyDetailHooks();

/// The renderer the hooks name, or null (the variable's, or macOS' stand-in).
const char *detailRenderer();

/// A back buffer coordinate in SDL's window units, as SDL's mouse events have
/// them (batch 53: on a Retina display two pixels a unit; elsewhere the same).
float windowUnits(float pixels);

/// The detail level a new install gets on many CPUs (batch 41c, the review of
/// 41b; the driver's init mode with RTS_W3D_DETAIL_SWEEP, after its frames):
/// for each entry of LIST ("VENDOR:SIGNATURE:CLASS,...", CLASS cpudetect's
/// expected one: P3, P4, K7 or XX) the CPU classed again under that
/// signature (the cpudetect shadow's test hook), then for clocks of 0 to
/// 2400 MHz and the measured one, on a GPU's renderer and on llvmpipe, a new
/// GameLODManager's recommendation (its own init over the retail INI files,
/// Options.ini without a level): High on the GPU, Low on llvmpipe, the clock
/// at least 3000 MHz and not "really low". The real CPU and the hooks the
/// environment set afterwards. Returns the failures.
int checkDetailSweep(const char *list);

/// From the main menu into a match and out again (w3d_match.cpp; the
/// driver's init mode with RTS_W3D_MATCH=skirmish, batch 39), by pushed SDL
/// events at the engine's window objects: SOLO PLAY, SKIRMISH, START (human
/// vs. the setup's AI), the map loaded; the dozer selected, a structure
/// ordered from its command card, placed and built, a unit trained, the
/// dozer moved; RTS_W3D_MATCH_LOGIC_FRAMES logic frames in all (default
/// 5400: three minutes of game time); the GL device's report clean; OPTIONS,
/// EXIT GAME, YES, the score screen's OK, the skirmish setup's BACK, the
/// main menu's EXIT GAME. Batch 39b: the setup's factions, start positions
/// and seed from RTS_W3D_MATCH_FACTIONS / _STARTS / _SEED, each action proved
/// by the objects it made, a lockstep mode for deterministic logic
/// (w3d_match.cpp's header lists the variables). Returns the failures.
int checkMatch(const char *kind);

/// One client of a network game (w3d_lan.cpp; the driver's init mode with
/// RTS_W3D_LAN=FD, batch 49): the engine's frames, and the commands that
/// arrive on the socket FD between them (Tests/Native/lan_test.py sends
/// them), until "done". Returns the failures.
int checkLan(const char *fd);

/// Save and load through the menus (w3d_saveload.cpp; the driver's init
/// mode with RTS_W3D_SAVELOAD=KIND, batch 48). Returns the failures. KIND:
///   skirmish  the empty list, a skirmish, a save by ESC and SAVE/LOAD at
///             frame RTS_W3D_SAVELOAD_AT (300), loaded in the game and from
///             the main menu and compared with the game that went on for
///             RTS_W3D_SAVELOAD_AFTER (600) frames; overwrite, delete, the
///             lists; RESTART of the loaded game. RTS_W3D_SAVELOAD_SCRIPT:
///             orders and objects (save_load.h's script). A chain of
///             finished particle systems and scorch marks are in the save;
///   campaign  the first mission: no SAVE/LOAD in its cinematic, a save and
///             a load within it, won: the mission's own save, the next
///             mission, paused while its script moves the camera, that
///             save loaded, won again with the Save folder read-only;
///   menu      a new process whose Save folder is a copy of RTS_W3D_SAVES
///             (w3d_saveload.sh fills it): the main menu's list must be
///             RTS_W3D_SAVELOAD_LIST (file names, sorted), damaged saves are
///             refused and leave no file open, the saves of both kinds above
///             loaded;
///   errors    a full disk (also for a loaded game, whose map comes from the
///             Save folder), a read-only or missing Save folder, a read-only
///             save, what an earlier run left under the unfinished file's
///             name: reported, the saves that were there untouched.
///   replay    a skirmish, its replay kept under a name on the score screen,
///             overwritten, listed, played (the same CRCs) and deleted;
///   maps      the cache of the user's own maps (Maps/MapCache.ini).
/// The dates in the lists are checked for the environment's locale (LC_ALL).
int checkSaveLoad(const char *kind);
/// matchesLeft, of checkSaveLoad.
int saveLoadMatchesLeft();

/// The intro (w3d_movie.cpp, batch 42; the driver's init mode with
/// RTS_W3D_INTRO=MODE, no -nologo): the engine's own sequence through the
/// native video player from its first frame: the EA logo movie opened (720 x
/// 486, 96 frames), a frame of it drawn full screen in its aspect, then The
/// Super Hackers' screen, the sizzle movie, then the main menu. MODE play:
/// both movies to their last frames by themselves, in their real-time
/// lengths; skip: a click does not skip the logo, ESC does, ESC skips the
/// sizzle movie (with RTS_NATIVE_AUDIO=openal their sound on OpenAL movie
/// channels, gone afterwards); damaged: the overlay's logo cut in half and
/// its sizzle movie not Bink: the logo plays what it holds and the sizzle
/// movie is refused, the menu follows. Returns the failures.
int checkIntro(const char *mode);

/// Movies in the shell (w3d_movie.cpp, batch 42; RTS_W3D_MOVIE=window,
/// RTS_W3D_MOVIE_GRID the reference grid, Data/w3d_movie_grid_<game>.txt):
/// a window over the main menu plays the grid's movie through the engine's
/// WindowVideoManager to its last frame (WINDOW_PLAY_MOVIE_SHOW_LAST_FRAME);
/// the window's cells against the grid of ffmpeg's decode (the grid itself
/// rejects the frame with red and blue swapped and a black window); then a
/// title Video.ini lacks, a missing file, a file that is not Bink, a cut copy
/// and a noisy copy (in the overlay): nothing plays or the movie ends, the
/// loading screens' loop ends, the menu stays. Returns the failures.
int checkMovies();

/// The matches checkMatch left by the in-game menu's EXIT GAME so far (the
/// shell map's shroud assertion is allowed once for each: engine_main.cpp).
int matchesLeft();

/// RGBA (W x H) against a reference grid file (w3d_frame.cpp's format:
/// size, grid, tolerances, masks, cells), the observed grid written as
/// RUN_DIRECTORY/NAME_grid.txt (recording a reference is copying it);
/// returns the failures (batch 43: the menus at a new resolution).
int checkAgainstGrid(const char *referencePath, const std::string &name, const std::vector<uint8_t> &rgba, int w, int h);

/// The display modes (w3d_display_modes.cpp; the driver's init mode with
/// RTS_W3D_DISPLAY=KIND, batch 43): the options menu's resolution list,
/// a resolution changed at run time through it (OPTIONS, the resolution box,
/// ACCEPT, the confirmation) and its persistence in Options.ini, windowed and
/// full screen, a refusing platform, a stored resolution replaced. The
/// file's header lists the kinds and variables. Returns the failures.
int checkDisplay(const char *kind);

/// The next COUNT assertions whose message contains TEXT are expected (a
/// test's deliberate failure the engine asserts on in assertion builds:
/// batch 43b, a refused device reset's DX8Wrapper::Log_DX8_ErrorCode);
/// allowedAssertionsSeen counts those taken since. engine_main.cpp.
void allowAssertion(const char *text, int count);
/// Another expected beside allowAssertion's (batch 48).
void alsoAllowAssertion(const char *text, int count);
int allowedAssertionsSeen();
/// Whether DEBUG_CRASH assertions are compiled in (DEBUG_CRASHING).
bool assertionsCompiled();

/// RGBA rows written as RUN_DIRECTORY/NAME (a PNG; the directory the
/// driver's RTS_HEADLESS_RUN_DIR names). False when not written.
bool savePng(const std::string &name, const std::vector<uint8_t> &rgba, int w, int h);

/// WinMain's WM_CLOSE through SDL: no quit request so far; then an
/// SDL_EVENT_QUIT pushed and the engine's serviceWindowsOS run: the engine
/// asks to quit (MSG_META_DEMO_INSTANT_QUIT, or quitting outside a match).
/// Returns the failures. Run last (the engine is told to quit).
int checkQuit();

/// A screenshot taken (W3DScreenshot saves it on a thread of its own, through
/// the shim's CreateThread) just before the teardown; after destroyWindow:
/// that thread was joined (none left) and the file written. Each returns the
/// failures.
int startScreenshot();
int checkScreenshotJoined();

} // namespace w3dframe
