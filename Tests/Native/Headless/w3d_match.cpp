// The native W3D client from the main menu into a match and out again, end
// to end (w3d_frame.h, checkMatch; batch 39, reworked in 39b after its
// review): only synthetic SDL events pushed into the hidden window's queue
// (SDL_PushEvent) at the positions of the engine's own window objects
// (GameWindow screen rectangles, the objects' projected positions), as a
// player's clicks: SOLO PLAY, SKIRMISH, the skirmish setup (the factions,
// the start positions, the seed), START, the map loaded, the local dozer
// selected, a structure ordered from its command card and placed on the
// ground, built, a unit trained, a unit moved, logic frames played, then the
// control bar's OPTIONS, EXIT GAME, the confirmation, the score screen's OK,
// the setup's BACK and the main menu's EXIT GAME. The batch 39 report ("could
// not get into a game": Generals died of SIGSEGV after the menus) was
// reproduced by it.
//
// What each action proves (39b): a structure is a NEW object (an ID that did
// not exist before the click) of the template ordered, built by the dozer
// (its builder), whose construction completes; a unit is queued at the
// factory (its production queue) and comes out as a new object it produced
// (its producer); a move starts from a stationary unit and approaches the
// ground point the click names. Before every click on a unit, the point is
// checked to pick that unit (the view's own pickDrawable). Objects are held
// by ID across simulation updates and looked up again; one that disappears
// fails. A click refused (its window not shown) is a failure.
//
// Environment (each test pins every one, set or unset: w3d_display.cmake):
//   RTS_W3D_MATCH=skirmish|campaign  the match (the driver's init mode)
//   RTS_W3D_MATCH_LOGIC_FRAMES=N  logic frames in all (default 5400 / 1800)
//   RTS_W3D_MATCH_FACTIONS=HUMAN,AI  USA, China or GLA each (the setup's
//                               faction boxes); unset: the setup's (random)
//   RTS_W3D_MATCH_STARTS=H,A    the start positions (the map's start buttons)
//   RTS_W3D_MATCH_SEED=N        the game's seed (unset: the setup's tick count)
//   RTS_W3D_MATCH_DROP=select|place|train|move  that click not pushed (a
//                               mutant the test must fail; with
//                               RTS_W3D_MATCH_STOP_ON_FAILURE=1 the check
//                               stops at the first failure); faction: the
//                               human's faction box picks another faction
//                               after the setup's check (batch 39c)
//   RTS_W3D_MATCH_LOCKSTEP=1    every click with logic paused, at a logic
//                               frame the simulation alone decides (the
//                               first at RTS_W3D_MATCH_FIRST_FRAME, default
//                               60), waits bounded in logic frames: the
//                               logic CRCs do not depend on the client's
//                               frames (w3d_match_det.sh)
//   RTS_W3D_MATCH_CLIENT_FRAMES=K  lockstep: K more client frames, logic
//                               paused, after each logic frame (another
//                               rendering schedule)
//   RTS_W3D_MATCH_CRC_FILE=PATH  the logic CRCs (frame and value per line)
//                               and the commands' logic frames written there
//   RTS_W3D_MATCH_WINDOW=WxH    the window made that size (the back buffer
//                               stretched over it)
//   RTS_W3D_MATCH_DISPLAY_CHANGES=1  the display changed during the match
//                               (batch 43): full screen at logic frame 150,
//                               1024 x 768 and back at 450, windowed at 750
//                               (w3d_match_det.sh: the CRCs unchanged)
//   RTS_W3D_MATCH_DETAIL=NAME   the static detail level the run must have
//                               (batch 41b: High; with the driver's detail
//                               hooks, w3d_frame.h applyDetailHooks)
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "w3d_frame.h"
#include "W3DNativeDevice/W3DNativeClient.h"
#include "SDL3Device/GameClient/SDL3Window.h"

#include "Common/CRCDebug.h"
#include "Common/GameEngine.h"
#include "Common/GameLOD.h"
#include "Common/GlobalData.h"
#include "Common/LegacyUnicode.h"
#include "Common/MapObject.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/ThingTemplate.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/Drawable.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Shell.h"
#include "GameClient/View.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Object.h"
#include "GameNetwork/GameInfo.h"
#if defined(RTS_HAVE_FFMPEG_VIDEO)
#include "GameClient/CampaignManager.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameText.h"
#include "NativeVideoDevice/NativeVideoPlayer.h"
#endif

#include <SDL3/SDL.h>

#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace w3dframe
{

namespace
{

int s_failures = 0;
int s_matchesLeft = 0;
std::string s_drop;					///< RTS_W3D_MATCH_DROP
bool s_lockstep = false;			///< RTS_W3D_MATCH_LOCKSTEP
int s_clientFramesPerLogic = 0;		///< RTS_W3D_MATCH_CLIENT_FRAMES
bool s_paused = false;				///< logic paused by this test (lockstep)
FILE *s_crcFile = nullptr;			///< RTS_W3D_MATCH_CRC_FILE
bool s_recording = false;			///< the CRCs of the skirmish's played part (not the shell map's, not leaving)
UnsignedInt s_lastCrcFrame = ~0u;
std::chrono::steady_clock::time_point s_lastClick;
int s_lastClickX = -1000, s_lastClickY = -1000;

void check(bool ok, const std::string &what)
{
	std::printf("match: %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	std::fflush(stdout);
	if (!ok)
		++s_failures;
}

void note(const std::string &what)
{
	std::printf("match: %s\n", what.c_str());
	std::fflush(stdout);
}

std::string fmt(const char *format, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *format, ...)
{
	char buf[1024];
	va_list args;
	va_start(args, format);
	std::vsnprintf(buf, sizeof(buf), format, args);
	va_end(args);
	return buf;
}

std::string envString(const char *name)
{
	const char *v = std::getenv(name);
	return v ? std::string(v) : std::string();
}

bool inSkirmish();

/// The logic's CRC of each REPLAY_CRC_INTERVAL frame, as the replay records
/// it (the driver's skirmish mode prints the same), into the CRC file: the
/// skirmish's, until the test leaves it (the in-game menu's frames depend on
/// the wall clock).
void recordCrc()
{
	if (!s_crcFile || !s_recording || !inSkirmish())
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if (frame > 0 && (frame - 1) % REPLAY_CRC_INTERVAL == 0 && frame - 1 != s_lastCrcFrame)
	{
		s_lastCrcFrame = frame - 1;
		std::fprintf(s_crcFile, "crc: frame %u 0x%08X\n", frame - 1, TheGameLogic->getCRC(CRC_CACHED));
		std::fflush(s_crcFile);
	}
}

/// A command's logic frame, in the CRC file too (the deterministic runs must
/// agree on them).
void commandAt(const std::string &what)
{
	const UnsignedInt frame = TheGameLogic ? TheGameLogic->getFrame() : 0;
	note(fmt("command at logic frame %u: %s", frame, what.c_str()));
	if (s_crcFile)
	{
		std::fprintf(s_crcFile, "command: frame %u %s\n", frame, what.c_str());
		std::fflush(s_crcFile);
	}
}

/// The skirmish being played (not the shell map behind the menus, not a load).
bool inSkirmish()
{
	return TheGameLogic && TheGameLogic->isInGame() && TheGameLogic->getGameMode() == GAME_SKIRMISH && !TheGameLogic->isLoadingMap();
}

void setPaused(bool paused)
{
	if (inSkirmish() && paused != s_paused)
	{
		TheGameLogic->setGamePaused(paused ? TRUE : FALSE, FALSE, FALSE);
		s_paused = paused;
	}
}

/// RTS_W3D_MATCH_DISPLAY_CHANGES=1 (batch 43): the display changed in the
/// match when logic reaches a frame of the list (after that frame's update,
/// by Display::setDisplayMode, as the options path calls it): full screen at
/// the match's resolution (the back buffer stretched over the display), a
/// round trip through 1024 x 768 and back, windowed again; the logic CRCs
/// must not change (resolution and full screen are the client's alone).
bool s_displayChanges = false;
int s_displayStep = 0;

void displayChanges()
{
	static const UnsignedInt kAt[] = { 150, 450, 451, 750 };
	if (!s_displayChanges || !inSkirmish() || !TheDisplay || s_displayStep >= int(sizeof(kAt) / sizeof(kAt[0]))
		|| TheGameLogic->getFrame() < kAt[s_displayStep])
		return;
	const UnsignedInt w = TheDisplay->getWidth(), h = TheDisplay->getHeight(), bits = TheDisplay->getBitDepth();
	Bool ok = FALSE;
	const char *what = "";
	// (Batch 43b) What each change must reach, not only its answer: the size,
	// full screen or not, the engine's display, the device and the window
	// agreeing.
	UnsignedInt ew = w, eh = h;
	bool full = true;
	switch (s_displayStep)
	{
	case 0: ok = TheDisplay->setDisplayMode(w, h, bits, FALSE), what = "full screen"; break;
	case 1: ok = TheDisplay->setDisplayMode(1024, 768, bits, FALSE), what = "1024 x 768", ew = 1024, eh = 768; break;
	case 2: ok = TheDisplay->setDisplayMode(800, 600, bits, FALSE), what = "800 x 600 again", ew = 800, eh = 600; break;
	default: ok = TheDisplay->setDisplayMode(w, h, bits, TRUE), what = "windowed", full = false; break;
	}
	const w3dnative::DisplayState d = w3dnative::displayState();
	std::vector<uint8_t> rgba;
	int bw = 0, bh = 0;
	w3dnative::readBackBuffer(rgba, bw, bh);
	const UnsignedInt nowW = TheDisplay->getWidth(), nowH = TheDisplay->getHeight();
	const bool windowedFlag = TheDisplay->getWindowed() != FALSE;
	const bool reached = ok != FALSE && nowW == ew && nowH == eh && bw == int(ew) && bh == int(eh) && d.fullscreen == full && d.sdlFullscreen == full
		&& windowedFlag == !full && d.deviceWindowed == !full;
	check(reached, fmt("display change %d at logic frame %u: %s (now %u x %u, the back buffer %d x %d, the engine's display %s, the device %s, the window "
					   "%s, %d x %d pixels; the tactical view %d x %d)",
		s_displayStep + 1, TheGameLogic->getFrame(), what, nowW, nowH, bw, bh, windowedFlag ? "windowed" : "full screen",
		d.deviceWindowed ? "windowed" : "full screen", d.state.c_str(), d.pixelWidth, d.pixelHeight, TheTacticalView ? int(TheTacticalView->getWidth()) : -1,
		TheTacticalView ? int(TheTacticalView->getHeight()) : -1));
	++s_displayStep;
}

/// Engine frames (GameEngine::update: the client reads the queued input,
/// then the pump fills it; logic runs when the game does). Lockstep with K
/// client frames per logic frame: after each logic frame, K more client
/// frames with logic paused.
void frames(int n)
{
	for (int i = 0; i < n; ++i)
	{
		const UnsignedInt before = TheGameLogic ? TheGameLogic->getFrame() : 0;
		TheGameEngine->update();
		recordCrc();
		displayChanges();
		if (s_lockstep && s_clientFramesPerLogic > 0 && !s_paused && inSkirmish() && TheGameLogic->getFrame() != before)
		{
			setPaused(true);
			for (int k = 0; k < s_clientFramesPerLogic; ++k)
				TheGameEngine->update();
			setPaused(false);
		}
	}
}

template <typename Cond> bool framesUntilSeconds(Cond cond, double seconds, int *taken = nullptr)
{
	const auto start = std::chrono::steady_clock::now();
	const double limit = seconds * w3dframe::testTimeScale();
	int n = 0;
	while (!cond() && !TheGameEngine->getQuitting()
		&& std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < limit)
		frames(1), ++n;
	if (taken)
		*taken = n;
	return cond();
}

/// Logic runs until COND holds (checked after every engine frame, so at the
/// first logic frame it holds) or LOGIC_FRAMES more logic frames passed (or
/// SECONDS, a guard); lockstep: logic paused there. Whether COND holds.
template <typename Cond> bool logicUntil(Cond cond, UnsignedInt logicFrames, double seconds, UnsignedInt *taken = nullptr)
{
	const UnsignedInt start = TheGameLogic->getFrame();
	setPaused(false);
	framesUntilSeconds([&] { return cond() || TheGameLogic->getFrame() - start >= logicFrames || !TheGameLogic->isInGame(); },
		seconds);
	if (s_lockstep)
		setPaused(true);
	if (taken)
		*taken = TheGameLogic->getFrame() - start;
	return cond();
}

/// Lockstep: logic paused here (the next clicks then reach logic together,
/// at this frame); otherwise nothing (logic runs on while the player clicks).
void clickPhase()
{
	if (s_lockstep)
		setPaused(true);
}

SDL_WindowID windowId()
{
	SDL3Window *w = w3dnative::inputWindow();
	return w && w->getWindow() ? SDL_GetWindowID(w->getWindow()) : 0;
}

void pushFocus()
{
	SDL_Event e = {};
	e.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
	e.window.windowID = windowId();
	SDL_PushEvent(&e);
}

/// The engine's pixel (X, Y) (the back buffer's) in the window's coordinates:
/// the GL device stretches the back buffer over the window's pixels (a
/// stored resolution larger than the window), SDL's coordinates are those
/// pixels over the display's density. The pixel's centre, so that the
/// engine's mouse (SDL3Mouse: floored) lands on it.
void toWindow(float &x, float &y)
{
	SDL3Window *w = w3dnative::inputWindow();
	if (!w || !w->getWindow() || !TheDisplay)
		return;
	int pw = 0, ph = 0;
	SDL_GetWindowSizeInPixels(w->getWindow(), &pw, &ph);
	const float density = SDL_GetWindowPixelDensity(w->getWindow());
	const float bw = float(TheDisplay->getWidth()), bh = float(TheDisplay->getHeight());
	if (pw > 0 && ph > 0 && bw > 0 && bh > 0)
	{
		x = (std::floor(x) + 0.5f) * float(pw) / bw;
		y = (std::floor(y) + 0.5f) * float(ph) / bh;
	}
	if (density > 0.0f)
		x /= density, y /= density;
}

void pushMotion(float x, float y)
{
	toWindow(x, y);
	SDL_Event e = {};
	e.type = SDL_EVENT_MOUSE_MOTION;
	e.motion.windowID = windowId();
	e.motion.x = x;
	e.motion.y = y;
	SDL_PushEvent(&e);
}

void pushButton(Uint8 button, bool down, float x, float y)
{
	toWindow(x, y);
	SDL_Event e = {};
	e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	e.button.windowID = windowId();
	e.button.button = button;
	e.button.down = down;
	e.button.clicks = 1;
	e.button.x = x;
	e.button.y = y;
	SDL_PushEvent(&e);
}

void clickAt(int x, int y, Uint8 button = SDL_BUTTON_LEFT)
{
	// Never two clicks at one place within the engine's double-click time (a
	// double click on a unit selects all of its kind: wall-clock dependent).
	if (std::abs(x - s_lastClickX) < 16 && std::abs(y - s_lastClickY) < 16)
		framesUntilSeconds([] { return std::chrono::steady_clock::now() - s_lastClick > std::chrono::milliseconds(700); }, 2.0);
	pushMotion(float(x), float(y));
	frames(2);
	pushButton(button, true, float(x), float(y));
	pushButton(button, false, float(x), float(y));
	frames(2);
	s_lastClick = std::chrono::steady_clock::now();
	s_lastClickX = x, s_lastClickY = y;
}

/// A click the RTS_W3D_MATCH_DROP mutant TAG leaves out (reported).
void clickUnlessDropped(const char *tag, int x, int y)
{
	if (!s_drop.empty() && s_drop == tag)
	{
		note(fmt("RTS_W3D_MATCH_DROP=%s: the click at (%d, %d) is not pushed (a mutant)", tag, x, y));
		return;
	}
	clickAt(x, y);
}

bool settled();

GameWindow *windowNamed(const char *name)
{
	return TheWindowManager->winGetWindowFromId(nullptr, (Int)TheNameKeyGenerator->nameToKey(name));
}

bool shown(GameWindow *window)
{
	if (!window)
		return false;
	for (GameWindow *w = window; w; w = w->winGetParent())
		if (w->winIsHidden())
			return false;
	return true;
}

bool shownNamed(const char *name)
{
	return shown(windowNamed(name));
}

ICoord2D centreOf(GameWindow *window)
{
	Int x = 0, y = 0, w = 0, h = 0;
	window->winGetScreenPosition(&x, &y);
	window->winGetSize(&w, &h);
	ICoord2D c = { x + w / 2, y + h / 2 };
	return c;
}

/// Engine frames until WINDOW lies inside the screen and has stopped moving
/// (the control bar slides in from below after a map loads); its centre
/// then.
ICoord2D onScreenCentre(GameWindow *window)
{
	const int width = TheDisplay->getWidth(), height = TheDisplay->getHeight();
	Int lastX = -1, lastY = -1, still = 0;
	framesUntilSeconds([&] {
		Int x = 0, y = 0, w = 0, h = 0;
		window->winGetScreenPosition(&x, &y);
		window->winGetSize(&w, &h);
		still = x == lastX && y == lastY ? still + 1 : 0;
		lastX = x, lastY = y;
		return x >= 0 && y >= 0 && x + w <= width && y + h <= height && still >= 5;
	}, 30.0);
	return centreOf(window);
}

/// A left click at the centre of the window NAME (looked up now), hovered
/// first until the menus' transitions end (hovering a faction button starts
/// its logo's; a click meanwhile is ignored, as for a player). Not shown:
/// no click, false, and (unless QUIET: the caller tries another) a failure.
bool clickNamed(const char *name, bool quiet = false)
{
	GameWindow *w = windowNamed(name);
	if (!shown(w))
	{
		if (quiet)
			note(fmt("(the window %s is not shown)", name));
		else
			check(false, fmt("the window %s is shown for its click", name));
		return false;
	}
	const ICoord2D c = centreOf(w);
	note(fmt("click on %s at (%d, %d)", name, c.x, c.y));
	pushMotion(float(c.x), float(c.y));
	frames(2);
	framesUntilSeconds([] { return settled(); }, 5.0);
	clickAt(c.x, c.y);
	return true;
}

/// The first of FIRST and SECOND shown clicked; neither shown: a failure.
bool clickEither(const char *first, const char *second)
{
	if (clickNamed(first, true) || clickNamed(second, true))
		return true;
	check(false, fmt("%s or %s is shown for its click", first, second));
	return false;
}

bool settled()
{
	return TheShell && TheShell->isAnimFinished() && (!TheTransitionHandler || TheTransitionHandler->isFinished());
}

std::string topScreen()
{
	WindowLayout *top = TheShell ? TheShell->top() : nullptr;
	return top ? std::string(top->getFilename().str()) : std::string("(none)");
}

Player *localPlayer()
{
	return ThePlayerList ? ThePlayerList->getLocalPlayer() : nullptr;
}

Object *byId(ObjectID id)
{
	return id != INVALID_ID && TheGameLogic ? TheGameLogic->findObjectByID(id) : nullptr;
}

std::string nameOf(const Object *obj)
{
	return obj ? fmt("%s %u", obj->getTemplate()->getName().str(), unsigned(obj->getID())) : std::string("none");
}

ObjectID localObject(KindOfType kind, ObjectID besides = INVALID_ID)
{
	Player *local = localPlayer();
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		if (obj->getID() != besides && obj->isKindOf(kind) && obj->getControllingPlayer() == local && obj->getDrawable()
			&& !obj->isEffectivelyDead())
			return obj->getID();
	return INVALID_ID;
}

int countLocal(KindOfType kind)
{
	int n = 0;
	Player *local = localPlayer();
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		if (obj->isKindOf(kind) && obj->getControllingPlayer() == local && !obj->isEffectivelyDead())
			++n;
	return n;
}

std::set<ObjectID> objectIds()
{
	std::set<ObjectID> ids;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		ids.insert(obj->getID());
	return ids;
}

bool screenOf(const Object *obj, ICoord2D &screen)
{
	Coord3D p = *obj->getPosition();
	p.z += obj->getGeometryInfo().getMaxHeightAbovePosition() * 0.5f;
	return TheTacticalView->worldToScreen(&p, &screen);
}

/// The commands of the command card shown now.
struct CardButton
{
	GameWindow *window;
	const CommandButton *command;
};

std::vector<CardButton> commandCard()
{
	std::vector<CardButton> card;
	for (int i = 1; i <= MAX_COMMANDS_PER_SET; ++i)
	{
		GameWindow *w = windowNamed(fmt("ControlBar.wnd:ButtonCommand%02d", i).c_str());
		if (!shown(w))
			continue;
		const CommandButton *command = static_cast<const CommandButton *>(GadgetButtonGetData(w));
		if (command)
			card.push_back({ w, command });
	}
	return card;
}

std::string cardText(const std::vector<CardButton> &card)
{
	std::string s;
	for (const CardButton &b : card)
		s += std::string(s.empty() ? "" : " ") + b.command->getName().str() + (b.window->winGetEnabled() ? "" : "(off)");
	return s.empty() ? "(empty)" : s;
}

/// The command card once it holds a command of TYPE (the control bar
/// switches to a new selection's context on a later frame).
std::vector<CardButton> cardWith(GUICommandType type)
{
	std::vector<CardButton> card;
	framesUntilSeconds([&] {
		card = commandCard();
		for (const CardButton &b : card)
			if (b.command->getCommandType() == type)
				return true;
		return false;
	}, 10.0);
	return card;
}

bool selectedAlone(const Object *obj)
{
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	return obj && TheInGameUI->getSelectCount() == 1 && selected->size() == 1 && selected->front() == obj->getDrawable();
}

/// The camera's look-at point moved onto OBJ (a radar-free jump: the view's
/// own lookAt, as a double click on a unit's portrait does).
void lookAt(const Object *obj)
{
	if (obj)
		TheTacticalView->lookAt(obj->getPosition());
	frames(2);
}

/// A screen point where the view picks OBJ (its own pickDrawable, what a
/// click there selects): its projected centre, else points around it.
bool pickPoint(const Object *obj, ICoord2D &at)
{
	ICoord2D centre = { 0, 0 };
	if (!obj || !obj->getDrawable() || !screenOf(obj, centre))
		return false;
	static const int offsets[][2] = { { 0, 0 }, { 0, 4 }, { 0, -4 }, { 4, 0 }, { -4, 0 }, { 0, 8 }, { 0, -8 }, { 6, 6 }, { -6, 6 },
		{ 6, -6 }, { -6, -6 }, { 0, 12 }, { 10, 0 }, { -10, 0 } };
	for (const auto &o : offsets)
	{
		ICoord2D p = { centre.x + o[0], centre.y + o[1] };
		if (TheTacticalView->pickDrawable(&p, FALSE, PICK_TYPE_SELECTABLE) == obj->getDrawable())
		{
			at = p;
			return true;
		}
	}
	return false;
}

/// A left click that selects the unit ID alone (WHAT names it), at a point
/// checked to pick it first. False (reported) when the unit is gone, no
/// point picks it, or it is not selected alone afterwards.
bool selectUnit(ObjectID id, const char *what, const char *dropTag = "")
{
	Object *obj = byId(id);
	check(obj != nullptr && !obj->isEffectivelyDead(), fmt("%s (%u) still exists to be selected", what, unsigned(id)));
	if (!obj || obj->isEffectivelyDead())
		return false;
	lookAt(obj);
	obj = byId(id);
	ICoord2D at = { -1, -1 };
	const bool picked = obj && pickPoint(obj, at);
	check(picked, fmt("a point on screen picks %s, %s (pickDrawable at (%d, %d))", what, nameOf(obj).c_str(), at.x, at.y));
	if (!picked)
		return false;
	clickUnlessDropped(dropTag, at.x, at.y);
	obj = byId(id);
	const bool alone = selectedAlone(obj);
	check(alone, fmt("a left click on %s selects it alone (selected: %d)", what, int(TheInGameUI->getSelectCount())));
	return alone;
}

/// Logic frames played (the client drawn meanwhile); false when the game
/// left or the engine quit first.
bool playLogic(UnsignedInt n, double seconds)
{
	const UnsignedInt until = TheGameLogic->getFrame() + n;
	setPaused(false);
	return framesUntilSeconds([&] { return TheGameLogic->getFrame() >= until || !TheGameLogic->isInGame(); }, seconds)
		&& TheGameLogic->isInGame();
}

/// RTS_W3D_MATCH_FACTIONS's NAME as a player template name.
std::string factionTemplate(const std::string &name)
{
	if (name == "USA")
		return "FactionAmerica";
	if (name == "China")
		return "FactionChina";
	if (name == "GLA")
		return "FactionGLA";
	return std::string();
}

std::vector<std::string> splitComma(const std::string &s)
{
	std::vector<std::string> parts;
	size_t start = 0;
	while (start <= s.size())
	{
		const size_t comma = s.find(',', start);
		parts.push_back(s.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
		if (comma == std::string::npos)
			break;
		start = comma + 1;
	}
	return parts;
}

/// The skirmish setup's choices (39b: the faction and the start position were
/// the setup's random ones, by its tick count seed: GLA failed at one start):
/// each slot's faction picked in its faction box (the box's own selection,
/// which sends the menu GCM_SELECTED as a pick in its list does), the start
/// positions by clicks on the map's start buttons, the seed set. False
/// (reported) when one is not taken.
bool chooseSetup()
{
	const std::string factions = envString("RTS_W3D_MATCH_FACTIONS");
	if (!factions.empty())
	{
		const std::vector<std::string> names = splitComma(factions);
		for (size_t slotIndex = 0; slotIndex < names.size() && slotIndex < 2; ++slotIndex)
		{
			const std::string wanted = factionTemplate(names[slotIndex]);
			check(!wanted.empty(), "RTS_W3D_MATCH_FACTIONS names USA, China or GLA: " + names[slotIndex]);
			GameWindow *combo = windowNamed(fmt("SkirmishGameOptionsMenu.wnd:ComboBoxPlayerTemplate%d", int(slotIndex)).c_str());
			check(shown(combo), fmt("slot %d's faction box is shown", int(slotIndex)));
			if (wanted.empty() || !shown(combo))
				return false;
			Int position = -1, templateIndex = -1;
			for (Int i = 0; i < GadgetComboBoxGetLength(combo) && position < 0; ++i)
			{
				const Int data = Int(intptr_t(GadgetComboBoxGetItemData(combo, i)));
				const PlayerTemplate *pt = data >= 0 ? ThePlayerTemplateStore->getNthPlayerTemplate(data) : nullptr;
				if (pt && wanted == pt->getName().str())
					position = i, templateIndex = data;
			}
			check(position >= 0, fmt("slot %d's faction box lists %s", int(slotIndex), wanted.c_str()));
			if (position < 0)
				return false;
			GadgetComboBoxSetSelectedPos(combo, position);
			frames(4);
			const GameSlot *slot = TheSkirmishGameInfo->getConstSlot(Int(slotIndex));
			check(slot && slot->getPlayerTemplate() == templateIndex,
				fmt("slot %d plays %s (the faction box's pick, template %d)", int(slotIndex), names[slotIndex].c_str(), int(templateIndex)));
			if (!slot || slot->getPlayerTemplate() != templateIndex)
				return false;
		}
	}
	if (s_drop == "faction" && !factions.empty())
	{
		// The mutant: after the slot's check, the human's faction box picks
		// another faction (the game must not start as the requested one).
		GameWindow *combo = windowNamed("SkirmishGameOptionsMenu.wnd:ComboBoxPlayerTemplate0");
		const std::string wanted = factionTemplate(splitComma(factions)[0]);
		for (Int i = 0; combo && i < GadgetComboBoxGetLength(combo); ++i)
		{
			const Int data = Int(intptr_t(GadgetComboBoxGetItemData(combo, i)));
			const PlayerTemplate *pt = data >= 0 ? ThePlayerTemplateStore->getNthPlayerTemplate(data) : nullptr;
			const std::string name = pt ? pt->getName().str() : "";
			if (name != wanted && (name == "FactionAmerica" || name == "FactionChina" || name == "FactionGLA"))
			{
				note(fmt("RTS_W3D_MATCH_DROP=faction: slot 0's faction box picks %s instead (a mutant)", name.c_str()));
				GadgetComboBoxSetSelectedPos(combo, i);
				frames(4);
				break;
			}
		}
	}
	const std::string starts = envString("RTS_W3D_MATCH_STARTS");
	if (!starts.empty())
	{
		const std::vector<std::string> positions = splitComma(starts);
		for (size_t slotIndex = 0; slotIndex < positions.size() && slotIndex < 2; ++slotIndex)
		{
			const int position = std::atoi(positions[slotIndex].c_str());
			// An empty start goes to the first slot without one (the human's,
			// then the AI's): SkirmishGameOptionsMenu's handler.
			if (!clickNamed(fmt("SkirmishGameOptionsMenu.wnd:ButtonMapStartPosition%d", position).c_str()))
				return false;
			frames(4);
			const GameSlot *slot = TheSkirmishGameInfo->getConstSlot(Int(slotIndex));
			check(slot && slot->getStartPos() == position, fmt("slot %d starts at position %d (a click on the map's start button; it has %d)",
				int(slotIndex), position, slot ? int(slot->getStartPos()) : -9));
			if (!slot || slot->getStartPos() != position)
				return false;
		}
	}
	const std::string seed = envString("RTS_W3D_MATCH_SEED");
	if (!seed.empty())
	{
		TheSkirmishGameInfo->setSeed(Int(std::strtol(seed.c_str(), nullptr, 10)));
		check(TheSkirmishGameInfo->getSeed() == Int(std::strtol(seed.c_str(), nullptr, 10)), "the game's seed is " + seed);
	}
	return true;
}

/// From the main menu into the skirmish setup and START. False on a failure
/// (reported).
bool startSkirmish(int &waited)
{
	if (!clickNamed("MainMenu.wnd:ButtonSinglePlayer"))
		return false;
	const bool solo = framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonSkirmish") && settled(); }, 120.0, &waited);
	check(solo, fmt("SOLO PLAY shows SKIRMISH (%d frame(s))", waited));
	if (!solo || !clickNamed("MainMenu.wnd:ButtonSkirmish"))
		return false;
	const bool setup = framesUntilSeconds([] { return shownNamed("SkirmishGameOptionsMenu.wnd:ButtonStart") && settled(); }, 120.0, &waited);
	check(setup, fmt("SKIRMISH shows the skirmish setup, %s on top (%d frame(s))", topScreen().c_str(), waited));
	if (!setup)
		return false;
	frames(10);
	// A character above U+FFFF typed into the player's name (SDL's text input:
	// UTF-8) reaches the entry as one native character (39b: the form a name
	// read from a file or the network decodes to, LegacyUnicode::decode; batch
	// 39 delivered Windows' surrogate pair), and is drawn (as U+FFFD: the
	// font's Unicode table is 16-bit; batch 39: the client crashed there).
	GameWindow *entry = windowNamed("SkirmishGameOptionsMenu.wnd:TextEntryPlayerName");
	check(shown(entry), "the setup's player name entry is shown");
	if (!shown(entry))
		return false;
	{
		const UnicodeString original = GadgetTextEntryGetText(entry);
		if (!clickNamed("SkirmishGameOptionsMenu.wnd:TextEntryPlayerName"))
			return false;
		const auto erase = [] {
			for (int i = 0; i < 24; ++i)
			{
				SDL_Event key = {};
				key.type = SDL_EVENT_KEY_DOWN;
				key.key.windowID = windowId();
				key.key.scancode = SDL_SCANCODE_BACKSPACE;
				key.key.key = SDLK_BACKSPACE;
				key.key.down = true;
				SDL_PushEvent(&key);
				key.type = SDL_EVENT_KEY_UP;
				key.key.down = false;
				SDL_PushEvent(&key);
				frames(1);
			}
		};
		static std::string s_typed;	// SDL's text events point at it until taken
		const auto type = [](const std::string &utf8) {
			s_typed = utf8;
			SDL_Event text = {};
			text.type = SDL_EVENT_TEXT_INPUT;
			text.text.windowID = windowId();
			text.text.text = s_typed.c_str();
			SDL_PushEvent(&text);
			frames(4);
		};
		erase();
		type("A\xF0\x9F\x98\x80");	// "A" and U+1F600
		const UnicodeString typed = GadgetTextEntryGetText(entry);
		std::string units;
		for (Int i = 0; i < typed.getLength(); ++i)
			units += fmt("%s%04X", i ? " " : "", unsigned(typed.getCharAt(i)));
		// The same name as a file or the network holds it: Windows' UTF-16
		// bytes, decoded.
		const unsigned char windowsBytes[] = { 0x41, 0x00, 0x3D, 0xD8, 0x00, 0xDE };
		std::vector<WideChar> fromFile;
		LegacyUnicode::decode(windowsBytes, 3, fromFile);
		std::vector<unsigned char> toFile;
		LegacyUnicode::encode(typed.str(), unsigned(typed.getLength()), toFile);
		check(typed == UnicodeString(fromFile.data()) && toFile == std::vector<unsigned char>(windowsBytes, windowsBytes + sizeof(windowsBytes)),
			fmt("U+1F600 typed into the player's name is one character, the name read from Windows' bytes (41 00 3D D8 00 DE), "
				"and writes them back (the entry holds %s)", units.c_str()));
		GadgetTextEntrySetText(entry, UnicodeString(L"B\U0001F600"));
		frames(4);
		check(!TheGameEngine->getQuitting(), "a name holding U+1F600 is drawn (the font did not crash)");
		// The original name typed again (the entry's edits are what the
		// setup takes into the player's slot).
		std::string ascii;
		for (Int i = 0; i < original.getLength(); ++i)
			if (original.getCharAt(i) >= 32 && original.getCharAt(i) < 127)
				ascii += char(original.getCharAt(i));
		erase();
		type(ascii.empty() ? std::string("Player") : ascii);
		// Typing stops at the entry's room (MAXLEN less the terminator: 11
		// characters; the default name, the machine's, can be longer: a
		// container's 12-character host name, batch 45).
		const EntryData *entryData = static_cast<const EntryData *>(entry->winGetUserData());
		const Int room = entryData ? entryData->maxTextLen - 1 : 0;
		const Int expected = std::min<Int>(Int(ascii.empty() ? 6 : ascii.size()), room);
		check(GadgetTextEntryGetText(entry).getLength() == expected,
			fmt("the player's name typed back (%d of %d character(s); the entry holds %d)", GadgetTextEntryGetText(entry).getLength(),
				Int(ascii.empty() ? 6 : ascii.size()), room));
	}
	if (!chooseSetup())
		return false;
	savePng("w3d_match_setup.png", [] {
		std::vector<uint8_t> rgba;
		int w = 0, h = 0;
		w3dnative::readBackBuffer(rgba, w, h);
		return rgba;
	}(), TheDisplay->getWidth(), TheDisplay->getHeight());
	if (TheSkirmishGameInfo)
	{
		std::string slots;
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			const GameSlot *slot = TheSkirmishGameInfo->getConstSlot(i);
			if (slot && slot->isOccupied())
			{
				const PlayerTemplate *pt = slot->getPlayerTemplate() >= 0 ? ThePlayerTemplateStore->getNthPlayerTemplate(slot->getPlayerTemplate())
																		   : nullptr;
				slots += fmt(" [%d: state %d, template %d (%s), team %d, start %d]", i, int(slot->getState()), slot->getPlayerTemplate(),
					pt ? pt->getName().str() : "random", slot->getTeamNumber(), slot->getStartPos());
			}
		}
		note(fmt("the skirmish setup: map \"%s\", seed %d, %d player(s):%s; %d map(s) in the map cache", TheSkirmishGameInfo->getMap().str(),
			TheSkirmishGameInfo->getSeed(), TheSkirmishGameInfo->getNumPlayers(), slots.c_str(), TheMapCache ? int(TheMapCache->size()) : -1));
	}
	if (!clickNamed("SkirmishGameOptionsMenu.wnd:ButtonStart"))
		return false;
	// Lockstep: logic paused at its first frame (the control bar slides in
	// on the client's time meanwhile), so the first click's frame is the
	// one RTS_W3D_MATCH_FIRST_FRAME names, not the wall clock's.
	const bool loaded = framesUntilSeconds([] {
		if (s_lockstep && inSkirmish() && TheGameLogic->getFrame() >= 1)
			setPaused(true);
		return TheGameLogic->isInGame() && TheGameLogic->getGameMode() == GAME_SKIRMISH && !TheGameLogic->isLoadingMap()
			&& shownNamed("ControlBar.wnd:ControlBarParent");
	}, 600.0, &waited);
	check(loaded, fmt("START loads the map: a skirmish (game mode %d, loading %d), the control bar shown (%d frame(s))",
		int(TheGameLogic->getGameMode()), int(TheGameLogic->isLoadingMap()), waited));
	return loaded;
}

/// The construction a dozer's card offers: an enabled, affordable one,
/// preferring a power plant (no prerequisites anywhere), then a barracks.
const CardButton *chooseConstruction(const std::vector<CardButton> &card, Player *local)
{
	const CardButton *build = nullptr;
	int rank = -1;
	for (const CardButton &b : card)
		if (b.command->getCommandType() == GUI_COMMAND_DOZER_CONSTRUCT && b.window->winGetEnabled() && b.command->getThingTemplate()
			&& local->canAffordBuild(b.command->getThingTemplate()))
		{
			const std::string name = b.command->getThingTemplate()->getName().str();
			const int r = name.find("PowerPlant") != std::string::npos || name.find("Reactor") != std::string::npos ? 2
				: name.find("Barracks") != std::string::npos ? 1 : 0;
			if (r > rank)
				build = &b, rank = r;
		}
	return build;
}

/// The logic frames an object has stood still for, from observations made
/// after every engine frame: an engine frame without a logic frame adds
/// nothing (batch 39c, the review of 39b: the count was of engine frames,
/// and the logic is paced apart from the client's frames, FramePacer, so 15
/// engine frames could pass within one logic frame and a moving unit count
/// as standing still).
struct StillCount
{
	UnsignedInt frame = ~0u;
	Real x = 0, y = 0;
	int still = 0;

	void observe(UnsignedInt logicFrame, Real px, Real py)
	{
		const bool same = frame != ~0u && px == x && py == y;
		if (!same)
			still = 0;
		else if (logicFrame != frame)
			++still;
		frame = logicFrame, x = px, y = py;
	}
};

/// StillCount against observations it must refuse or accept (no engine; a
/// count of engine frames fails the first two).
void checkStillCount()
{
	StillCount one;
	for (int i = 0; i < 40; ++i)
		one.observe(100, 5, 5);
	check(one.still == 0, fmt("the stillness count: 40 engine frames within one logic frame count no logic frame (%d)", one.still));
	StillCount moving;
	int most = 0;
	for (UnsignedInt f = 100; f < 160; ++f)
		for (int i = 0; i < 20; ++i)
		{
			moving.observe(f, Real(f), 5);
			most = moving.still > most ? moving.still : most;
		}
	check(most == 0, fmt("the stillness count: a unit moving every logic frame, 20 engine frames each, is never still (%d at most)", most));
	StillCount standing;
	for (UnsignedInt f = 100; f <= 115; ++f)
		for (int i = 0; i < 3; ++i)
			standing.observe(f, 5, 5);
	check(standing.still == 15, fmt("the stillness count: 16 logic frames at one point are 15 still (%d)", standing.still));
}

/// Whether OBJ stays where it is for 15 logic frames.
bool stationary(ObjectID id)
{
	Object *obj = byId(id);
	if (!obj)
		return false;
	StillCount count;
	count.observe(TheGameLogic->getFrame(), obj->getPosition()->x, obj->getPosition()->y);
	const UnsignedInt start = TheGameLogic->getFrame();
	logicUntil([&] {
		Object *o = byId(id);
		if (!o)
			return true;
		count.observe(TheGameLogic->getFrame(), o->getPosition()->x, o->getPosition()->y);
		return count.still >= 15;
	}, 600, 120.0);
	note(fmt("stationary: %d logic frame(s) still at logic frame %u (from %u)", count.still, TheGameLogic->getFrame(), start));
	return byId(id) && count.still >= 15;
}

/// In the match: the dozer selected and ordered to build a structure from
/// its command card, placed on the ground near the base; built; a unit
/// trained; a unit moved. All by clicks; every result proved to be the
/// click's (the file's header).
bool playSkirmish(int &waited)
{
	Player *local = localPlayer();
	note(fmt("in the game: local player of %s, logic frame %u, money %u, %d structure(s), %d unit(s)",
		local && local->getPlayerTemplate() ? local->getPlayerTemplate()->getName().str() : "?",
		TheGameLogic->getFrame(), local ? local->getMoney()->countMoney() : 0, countLocal(KINDOF_STRUCTURE), countLocal(KINDOF_INFANTRY)
			+ countLocal(KINDOF_VEHICLE)));
	// The factions requested are the ones playing (batch 39c, the review of
	// 39b: the slots were checked before START only): the local player's
	// template and the computer player's.
	const std::string factions = envString("RTS_W3D_MATCH_FACTIONS");
	if (!factions.empty())
	{
		const std::vector<std::string> names = splitComma(factions);
		const std::string wanted = factionTemplate(names[0]);
		const std::string playing = local && local->getPlayerTemplate() ? local->getPlayerTemplate()->getName().str() : "?";
		check(playing == wanted, fmt("the game's local player plays %s (%s; its template %s)", names[0].c_str(), wanted.c_str(), playing.c_str()));
		if (playing != wanted)
			return false;
		if (names.size() > 1)
		{
			const std::string aiWanted = factionTemplate(names[1]);
			// (The computer players of a playable side: the map's civilians are
			// a computer player too.)
			std::string ai, all;
			int computers = 0;
			for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
			{
				Player *p = ThePlayerList->getNthPlayer(i);
				const PlayerTemplate *pt = p ? p->getPlayerTemplate() : nullptr;
				if (p && p != local && p->getPlayerType() == PLAYER_COMPUTER && pt)
				{
					all += std::string(all.empty() ? "" : ", ") + pt->getName().str() + (pt->isPlayableSide() ? "" : " (not playable)");
					if (pt->isPlayableSide())
						ai = pt->getName().str(), ++computers;
				}
			}
			check(computers == 1 && ai == aiWanted, fmt("the game's computer player plays %s (%d of a playable side; the computer players: %s)",
				names[1].c_str(), computers, all.c_str()));
			if (computers != 1 || ai != aiWanted)
				return false;
		}
	}
	checkStillCount();
	pushFocus();
	frames(2);
	// Let the control bar slide in.
	framesUntilSeconds([] { return settled(); }, 30.0);
	frames(30);
	if (s_lockstep)
	{
		const UnsignedInt first = UnsignedInt(std::strtoul(envString("RTS_W3D_MATCH_FIRST_FRAME").empty() ? "60"
			: envString("RTS_W3D_MATCH_FIRST_FRAME").c_str(), nullptr, 10));
		check(TheGameLogic->getFrame() <= first, fmt("lockstep: logic paused at frame %u, before the first command's %u",
			TheGameLogic->getFrame(), first));
		logicUntil([&] { return TheGameLogic->getFrame() >= first; }, first + 1, 600.0);
	}

	// The dozer (or worker) selected; the construction ordered and placed.
	clickPhase();
	const ObjectID dozerId = localObject(KINDOF_DOZER);
	check(dozerId != INVALID_ID, "the local player has a dozer (or worker)");
	if (dozerId == INVALID_ID)
		return false;
	commandAt("select " + nameOf(byId(dozerId)));
	if (!selectUnit(dozerId, "the dozer", "select"))
		return false;
	std::vector<CardButton> card = cardWith(GUI_COMMAND_DOZER_CONSTRUCT);
	note(fmt("the dozer's command card: %s", cardText(card).c_str()));
	const CardButton *build = chooseConstruction(card, local);
	check(build != nullptr, "the dozer's command card has an enabled, affordable construction");
	if (!build)
		return false;
	const ThingTemplate *what = build->command->getThingTemplate();
	const std::set<ObjectID> before = objectIds();
	{
		const ICoord2D c = onScreenCentre(build->window);
		note(fmt("click on the command %s (%s) at (%d, %d)", build->command->getName().str(), what->getName().str(), c.x, c.y));
		clickAt(c.x, c.y);
	}
	check(TheInGameUI->getPendingPlaceType() == what, fmt("the construction button starts its placement (pending %s)",
		TheInGameUI->getPendingPlaceType() ? TheInGameUI->getPendingPlaceType()->getName().str() : "none"));
	// Placed on the ground: candidate points around the dozer, on screen,
	// until a new structure of that template exists, built by the dozer.
	const int width = TheDisplay->getWidth(), height = TheDisplay->getHeight();
	const auto newStructure = [&]() -> Object * {
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (before.count(obj->getID()) == 0 && obj->getTemplate()->isEquivalentTo(what) && obj->getControllingPlayer() == local)
				return obj;
		return nullptr;
	};
	ICoord2D dozerAt = { width / 2, height / 3 };
	if (Object *dozer = byId(dozerId))
		screenOf(dozer, dozerAt);
	const int offsets[][2] = { { 150, 0 }, { -150, 0 }, { 0, 110 }, { 0, -110 }, { 150, 110 }, { -150, -110 }, { 220, -60 }, { -220, 60 },
		{ 250, 0 }, { -250, 0 } };
	for (const auto &o : offsets)
	{
		// (Offsets of an 800 x 600 screen, scaled to the resolution.)
		const int x = dozerAt.x + o[0] * width / 800, y = dozerAt.y + o[1] * height / 600;
		if (x < 20 || y < 20 || x > width - 20 || y > height * 3 / 4)
			continue;
		clickPhase();
		if (!TheInGameUI->getPendingPlaceType())
		{
			if (!selectUnit(dozerId, "the dozer"))
				return false;
			const ICoord2D c = onScreenCentre(build->window);
			clickAt(c.x, c.y);
		}
		commandAt(fmt("place %s at (%d, %d)", what->getName().str(), x, y));
		clickUnlessDropped("place", x, y);
		logicUntil([&] { return newStructure() != nullptr; }, 8, 30.0);
		if (newStructure())
			break;
	}
	Object *placed = newStructure();
	check(placed != nullptr && placed->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION),
		fmt("a click on the ground places a new %s, under construction (%s)", what->getName().str(), nameOf(placed).c_str()));
	savePng("w3d_match_placed.png", [] {
		std::vector<uint8_t> rgba;
		int w = 0, h = 0;
		w3dnative::readBackBuffer(rgba, w, h);
		return rgba;
	}(), width, height);
	if (!placed)
		return false;
	check(placed->getBuilderID() == dozerId, fmt("the dozer (%u) builds it (its builder: %u)", unsigned(dozerId), unsigned(placed->getBuilderID())));
	const ObjectID placedId = placed->getID();
	// Built: the construction finishes (the dozer walks there first).
	UnsignedInt took = 0;
	const bool built = logicUntil([&] {
		Object *o = byId(placedId);
		return !o || !o->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION);
	}, 20000, 900.0, &took) && byId(placedId) != nullptr;
	check(built, fmt("its construction completes (%u logic frames, logic frame %u; the structure %s)", took, TheGameLogic->getFrame(),
		byId(placedId) ? "exists" : "is gone"));
	if (!built)
		return false;

	// A unit trained at the command centre: its first enabled, affordable
	// unit button; queued there, and out as a new object it produced.
	const ObjectID factoryId = localObject(KINDOF_COMMANDCENTER);
	check(factoryId != INVALID_ID, "the local player has a command centre");
	if (factoryId == INVALID_ID)
		return false;
	clickPhase();
	commandAt("select " + nameOf(byId(factoryId)));
	if (!selectUnit(factoryId, "the command centre"))
		return false;
	card = cardWith(GUI_COMMAND_UNIT_BUILD);
	note(fmt("the command centre's command card: %s", cardText(card).c_str()));
	const CardButton *unit = nullptr;
	for (const CardButton &b : card)
		if (b.command->getCommandType() == GUI_COMMAND_UNIT_BUILD && b.window->winGetEnabled() && b.command->getThingTemplate()
			&& local->canAffordBuild(b.command->getThingTemplate()))
		{
			unit = &b;
			break;
		}
	check(unit != nullptr, "the command centre's card has an enabled, affordable unit");
	if (!unit)
		return false;
	const ThingTemplate *unitType = unit->command->getThingTemplate();
	const auto queued = [&]() -> UnsignedInt {
		Object *factory = byId(factoryId);
		ProductionUpdateInterface *pu = factory ? factory->getProductionUpdateInterface() : nullptr;
		return pu ? pu->countUnitTypeInQueue(unitType) : 0;
	};
	const UnsignedInt queuedBefore = queued();
	const std::set<ObjectID> beforeUnit = objectIds();
	const auto newUnit = [&]() -> Object * {
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (beforeUnit.count(obj->getID()) == 0 && obj->getTemplate()->isEquivalentTo(unitType) && obj->getProducerID() == factoryId)
				return obj;
		return nullptr;
	};
	{
		const ICoord2D c = onScreenCentre(unit->window);
		commandAt(fmt("train %s", unitType->getName().str()));
		note(fmt("click on the command %s (%s) at (%d, %d)", unit->command->getName().str(), unitType->getName().str(), c.x, c.y));
		clickUnlessDropped("train", c.x, c.y);
	}
	UnsignedInt queueTook = 0;
	const bool isQueued = logicUntil([&] { return queued() > queuedBefore || newUnit() != nullptr; }, 8, 30.0, &queueTook);
	check(isQueued, fmt("the click queues a %s at the command centre (in its queue: %u before, %u now; %u logic frames)",
		unitType->getName().str(), queuedBefore, queued(), queueTook));
	if (!isQueued)
		return false;
	UnsignedInt trainTook = 0;
	const bool trained = logicUntil([&] { return newUnit() != nullptr; }, 20000, 900.0, &trainTook);
	const ObjectID trainedId = trained ? newUnit()->getID() : INVALID_ID;
	check(trained, fmt("the command centre produces a new %s (%s, its producer the command centre %u; %u logic frames)",
		unitType->getName().str(), nameOf(byId(trainedId)).c_str(), unsigned(factoryId), trainTook));
	if (!trained)
		return false;

	// The dozer moved by a click on the ground (selected; the classic mouse:
	// a left click on the ground moves): stationary first, then on its way
	// to the clicked point.
	const bool still = stationary(dozerId);
	check(still, fmt("the dozer (%u) stands still before its move order", unsigned(dozerId)));
	if (!still)
		return false;
	clickPhase();
	commandAt("select " + nameOf(byId(dozerId)));
	if (!selectUnit(dozerId, "the dozer"))
		return false;
	Object *mover = byId(dozerId);
	const Coord3D from = *mover->getPosition();
	// A ground point 150 world units away, in the first of eight directions
	// that lies well inside the screen with nothing selectable on it (a click
	// on a structure would not move the dozer); the click's point on the
	// ground the destination.
	ICoord2D target = { -1, -1 };
	Coord3D destination = from;
	for (int k = 0; k < 8 && target.x < 0; ++k)
	{
		Coord3D p = from;
		p.x += Real(150.0 * std::cos(k * 0.785398));
		p.y += Real(150.0 * std::sin(k * 0.785398));
		ICoord2D s = { 0, 0 };
		Coord3D ground = p;
		if (TheTacticalView->worldToScreen(&p, &s) && s.x > 60 && s.x < width - 60 && s.y > 60 && s.y < height * 2 / 3
			&& TheTacticalView->pickDrawable(&s, FALSE, PICK_TYPE_SELECTABLE) == nullptr && TheTacticalView->screenToTerrain(&s, &ground))
			target = s, destination = ground;
	}
	check(target.x >= 0, fmt("a ground point near the dozer is on screen (%d, %d)", target.x, target.y));
	if (target.x < 0)
		return false;
	const double startDistance = std::hypot(double(destination.x - from.x), double(destination.y - from.y));
	commandAt(fmt("move the dozer to (%.0f, %.0f)", double(destination.x), double(destination.y)));
	note(fmt("move the dozer: a click on the ground at (%d, %d), the point (%.1f, %.1f), %.0f world units away", target.x, target.y,
		double(destination.x), double(destination.y), startDistance));
	clickUnlessDropped("move", target.x, target.y);
	// On its way within 150 logic frames, then there (within 40 world units
	// of the clicked point; the path may bend around a structure) within 900.
	logicUntil([] { return false; }, 150, 120.0);
	mover = byId(dozerId);
	check(mover != nullptr, fmt("the dozer (%u) still exists after its move order", unsigned(dozerId)));
	if (!mover)
		return false;
	const Coord3D early = *mover->getPosition();
	const double moved = std::hypot(double(early.x - from.x), double(early.y - from.y));
	const auto remaining = [&] {
		Object *o = byId(dozerId);
		return o ? std::hypot(double(destination.x - o->getPosition()->x), double(destination.y - o->getPosition()->y)) : 1e9;
	};
	UnsignedInt arriveTook = 0;
	logicUntil([&] { return remaining() < 40.0; }, 900, 300.0, &arriveTook);
	const double left = remaining();
	check(moved > 30.0 && left < 40.0,
		fmt("the dozer moves toward the clicked point and reaches it (%.0f world units in the first 150 logic frames; %.0f of %.0f left "
			"after %u more)", moved, left, startDistance, arriveTook));
	setPaused(false);
	return true;
}

void pushKey(SDL_Scancode scancode, bool down)
{
	SDL_Event e = {};
	e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	e.key.windowID = windowId();
	e.key.scancode = scancode;
	e.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
	e.key.down = down;
	SDL_PushEvent(&e);
}

/// Out of the match by the control bar's OPTIONS (or ESC while the bar is
/// hidden: a mission's opening cinematic), EXIT GAME and its confirmation;
/// then the score screen's OK (a skirmish's: back to the skirmish setup,
/// whose BACK returns to the main menu) or the main menu directly.
bool leaveMatch(int &waited)
{
	setPaused(false);
	if (shownNamed("ControlBar.wnd:ButtonOptions"))
	{
		if (!clickNamed("ControlBar.wnd:ButtonOptions"))
			return false;
	}
	else
	{
		note("the control bar is hidden: ESC");
		pushKey(SDL_SCANCODE_ESCAPE, true);
		frames(2);
		pushKey(SDL_SCANCODE_ESCAPE, false);
	}
	const bool menu = framesUntilSeconds([] { return shownNamed("QuitMenu.wnd:ButtonExit") || shownNamed("QuitNoSave.wnd:ButtonExit"); },
		60.0, &waited);
	check(menu, fmt("OPTIONS shows the in-game menu (%d frame(s))", waited));
	if (!menu)
		return false;
	frames(10);
	if (!clickEither("QuitMenu.wnd:ButtonExit", "QuitNoSave.wnd:ButtonExit"))
		return false;
	const bool confirm = framesUntilSeconds([] { return shownNamed("QuitMessageBox.wnd:ButtonYes") || shownNamed("MessageBox.wnd:ButtonYes"); },
		60.0, &waited);
	check(confirm, fmt("EXIT GAME asks for a confirmation (%d frame(s))", waited));
	if (!confirm)
		return false;
	frames(5);
	if (!clickEither("QuitMessageBox.wnd:ButtonYes", "MessageBox.wnd:ButtonYes"))
		return false;
	++s_matchesLeft;
	const auto mainMenu = [] { return shownNamed("MainMenu.wnd:ButtonExit") && settled(); };
	const auto scoreScreen = [] { return (shownNamed("ScoreScreen.wnd:ButtonContinue") || shownNamed("ScoreScreen.wnd:ButtonOk")) && settled(); };
	const bool left = framesUntilSeconds([&] { return scoreScreen() || mainMenu(); }, 300.0, &waited);
	check(left, fmt("YES leaves the game: the score screen or the main menu (%s on top; game mode %d; %d frame(s))", topScreen().c_str(),
		int(TheGameLogic->getGameMode()), waited));
	if (!left)
		return false;
	if (scoreScreen())
	{
		frames(10);
		if (!clickEither("ScoreScreen.wnd:ButtonOk", "ScoreScreen.wnd:ButtonContinue"))
			return false;
		const auto setup = [] { return shownNamed("SkirmishGameOptionsMenu.wnd:ButtonBack") && settled(); };
		const bool next = framesUntilSeconds([&] { return setup() || mainMenu(); }, 300.0, &waited);
		check(next, fmt("the score screen's OK returns to the skirmish setup or the main menu (%s on top; %d frame(s))", topScreen().c_str(),
			waited));
		if (!next)
			return false;
		if (setup())
		{
			frames(10);
			if (!clickNamed("SkirmishGameOptionsMenu.wnd:ButtonBack"))
				return false;
		}
	}
	const bool main = framesUntilSeconds(mainMenu, 300.0, &waited);
	check(main, fmt("the main menu again (%s on top; %d frame(s))", topScreen().c_str(), waited));
	return main;
}

#if defined(RTS_HAVE_FFMPEG_VIDEO)
// (batch 42b) The campaign's loading screen (LoadScreen.cpp's
// SinglePlayerLoadScreen::init: its blocking loop over the mission's movie)
// watched from inside the loop: the native player's frame observer runs
// after every frameNext() of the movie. A few passes are made slow (150 ms:
// the frame before each of Generals' moveWindows triggers), so a player that
// skips late frames (batch 42's) would skip a trigger; every frame number is
// checked, and in Generals the windows moveWindows shows and hides at its
// frames (251 the location, 356 the objectives, 434 / 459, 464 / 492, 497 /
// 524 the cameos, one objective character a frame from 357 to 730).
struct LoadMovieWatch
{
	bool active = false;
	std::string title;			///< the first stream stepping every frame
	std::vector<int> indices;	///< frameIndex() after each frameNext
	int slowPasses = 0;
	std::vector<std::string> problems;
	int windowChecks = 0;
};
LoadMovieWatch s_loadWatch;

const int kSlowBefore[] = { 250, 254, 355, 433, 458, 463, 491, 496, 523 };

bool loadWindowShown(const char *name)
{
	GameWindow *w = windowNamed(name);
	return w && !w->winIsHidden();
}

void watchLoadMovie(NativeVideoStream &stream, Int index, void *)
{
	LoadMovieWatch &w = s_loadWatch;
	if (!w.active)
		return;
	if (w.title.empty())
	{
		const std::vector<NativeVideoRecord> &h = NativeVideoPlayer::history();
		if (h.empty() || !h.back().exact)
			return;
		w.title = stream.title().str();
	}
	if (w.title != stream.title().str())
		return;
	w.indices.push_back(index);
	for (int k : kSlowBefore)
		if (index == k)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(150));
			++w.slowPasses;
		}
#if RTS_GENERALS
	// The state after moveWindows(index - 1).
	struct Expect
	{
		int at;
		const char *window;
		bool shown;
	};
	static const Expect expects[] = {
		{ 252, "SinglePlayerLoadScreen.wnd:StaticTextCameoText3", true }, { 357, "SinglePlayerLoadScreen.wnd:ObjectivesWin", true },
		{ 435, "SinglePlayerLoadScreen.wnd:StaticTextCameoText0", true }, { 460, "SinglePlayerLoadScreen.wnd:StaticTextCameoText0", false },
		{ 465, "SinglePlayerLoadScreen.wnd:StaticTextCameoText1", true }, { 493, "SinglePlayerLoadScreen.wnd:StaticTextCameoText1", false },
		{ 498, "SinglePlayerLoadScreen.wnd:StaticTextCameoText2", true }, { 525, "SinglePlayerLoadScreen.wnd:StaticTextCameoText2", false },
	};
	for (const Expect &e : expects)
		if (index == e.at)
		{
			++w.windowChecks;
			if (loadWindowShown(e.window) != e.shown)
				w.problems.push_back(fmt("at frame %d %s is %s", index, e.window, e.shown ? "hidden" : "shown"));
		}
	if (index == 731)
	{
		// One character a frame from 357 to 730: min(the objectives' length, 374).
		const Mission *mission = TheCampaignManager ? TheCampaignManager->getCurrentMission() : nullptr;
		int total = 0, typed = 0;
		for (int i = 0; mission && i < MAX_OBJECTIVE_LINES; ++i)
		{
			const UnicodeString line = mission->m_missionObjectivesLabel[i].isNotEmpty() ? TheGameText->fetch(mission->m_missionObjectivesLabel[i])
																						  : UnicodeString::TheEmptyString;
			if (line.isEmpty())
				break;
			total += line.getLength();
		}
		for (int i = 0; i < MAX_OBJECTIVE_LINES; ++i)
		{
			GameWindow *lineWindow = windowNamed(fmt("SinglePlayerLoadScreen.wnd:StaticTextLine%d", i).c_str());
			if (lineWindow)
				typed += GadgetStaticTextGetText(lineWindow).getLength();
		}
		++w.windowChecks;
		if (total == 0 || typed != std::min(total, 374))
			w.problems.push_back(fmt("at frame 731 %d objective characters typed, %d expected (of %d)", typed, std::min(total, 374), total));
	}
#endif
}

void startLoadWatch()
{
	s_loadWatch = LoadMovieWatch();
	s_loadWatch.active = true;
	NativeVideoStream::setFrameObserver(watchLoadMovie, nullptr);
}

void checkLoadWatch()
{
	NativeVideoStream::setFrameObserver(nullptr, nullptr);
	LoadMovieWatch &w = s_loadWatch;
	w.active = false;
	const NativeVideoRecord *record = nullptr;
	for (const NativeVideoRecord &r : NativeVideoPlayer::history())
		if (r.opened && r.title == w.title)
			record = &r;
	check(record != nullptr && record->exact, fmt("the campaign's loading movie (%s) steps every frame (opened during the loading screen)",
		w.title.empty() ? "none seen" : w.title.c_str()));
	if (!record)
		return;
	bool every = int(w.indices.size()) == record->frameCount - 1;
	for (size_t i = 0; every && i < w.indices.size(); ++i)
		every = w.indices[i] == int(i) + 1;
	check(every && record->closed && record->stats.skipped == 0 && w.slowPasses == int(sizeof(kSlowBefore) / sizeof(kSlowBefore[0])),
		fmt("the loading screen's loop was given every frame number of %s once, in order, with %d slow passes (%zu of %d; closed %d at %d, "
			"%d skipped, %d sound hold(s))", w.title.c_str(), w.slowPasses, w.indices.size(), record->frameCount - 1, int(record->closed),
			record->lastIndex, record->stats.skipped, record->stats.holds));
#if RTS_GENERALS
	std::string problems;
	for (const std::string &p : w.problems)
		problems += "; " + p;
	check(w.problems.empty() && w.windowChecks == 9, fmt("moveWindows showed and hid its windows at their frames (location 251, objectives 356, "
		"the cameos 434-459, 464-492, 497-524, the objectives typed whole by 730; %d checks)%s", w.windowChecks, problems.c_str()));
#endif
}
#endif

/// From the main menu into the USA campaign's first mission at the medium
/// difficulty: SOLO PLAY, USA, MEDIUM. (No briefing movie natively: no Bink.)
bool startCampaign(int &waited)
{
	if (!clickNamed("MainMenu.wnd:ButtonSinglePlayer"))
		return false;
	const bool solo = framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonUSA") && settled(); }, 120.0, &waited);
	check(solo, fmt("SOLO PLAY shows the USA campaign (%d frame(s))", waited));
	if (!solo || !clickNamed("MainMenu.wnd:ButtonUSA"))
		return false;
	// (Not "settled": the group's type-text transition of "Select Difficulty"
	// reports finished only for a text of 30 characters or more, so the
	// handler never finishes here; the buttons take clicks meanwhile.)
	const bool difficulty = framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonMedium"); }, 120.0, &waited);
	check(difficulty, fmt("USA shows the difficulty buttons (%d frame(s))", waited));
#if defined(RTS_HAVE_FFMPEG_VIDEO)
	startLoadWatch();
#endif
	if (!difficulty || !clickNamed("MainMenu.wnd:ButtonMedium"))
		return false;
	const bool loaded = framesUntilSeconds([] {
		return TheGameLogic->isInGame() && TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER && !TheGameLogic->isLoadingMap()
			&& TheGameLogic->getFrame() > 0;
	}, 900.0, &waited);
	check(loaded, fmt("MEDIUM loads the campaign's first mission \"%s\" (game mode %d, loading %d; %d frame(s))",
		TheGlobalData->m_mapName.str(), int(TheGameLogic->getGameMode()), int(TheGameLogic->isLoadingMap()), waited));
#if defined(RTS_HAVE_FFMPEG_VIDEO)
	checkLoadWatch();
#endif
	return loaded;
}

/// A step that returned false without a failed check is a failure too.
bool failedStep(bool ok, const char *step)
{
	if (!ok && s_failures == 0)
		check(false, fmt("%s stopped without a reported failure", step));
	return !ok;
}

int checkMatchBody(const char *kind)
{
	int waited = 0;
	const int width = TheDisplay ? TheDisplay->getWidth() : 0, height = TheDisplay ? TheDisplay->getHeight() : 0;
	// RTS_W3D_MATCH_WINDOW=WxH: the window made that size (a stored
	// resolution larger than the window: the back buffer stretched over it).
	SDL3Window *sdlWindow = w3dnative::inputWindow();
	if (const char *size = std::getenv("RTS_W3D_MATCH_WINDOW"); size && sdlWindow && sdlWindow->getWindow())
	{
		int ww = 0, wh = 0;
		if (std::sscanf(size, "%dx%d", &ww, &wh) == 2 && ww > 0 && wh > 0)
		{
			const float density = std::max(SDL_GetWindowPixelDensity(sdlWindow->getWindow()), 1.0f);
			SDL_SetWindowSize(sdlWindow->getWindow(), int(float(ww) / density), int(float(wh) / density));
			framesUntilSeconds([&] {
				int cw = 0, ch = 0;
				SDL_SyncWindow(sdlWindow->getWindow());
				SDL_GetWindowSizeInPixels(sdlWindow->getWindow(), &cw, &ch);
				return cw == ww && ch == wh;
			}, 30.0);
			frames(2);
		}
	}
	if (sdlWindow && sdlWindow->getWindow())
	{
		int pw = 0, ph = 0;
		SDL_GetWindowSizeInPixels(sdlWindow->getWindow(), &pw, &ph);
		note(fmt("the engine's resolution %d x %d (the back buffer), the window %d x %d pixels", width, height, pw, ph));
		if (const char *size = std::getenv("RTS_W3D_MATCH_WINDOW"))
			check(fmt("%dx%d", pw, ph) == size && (pw != width || ph != height),
				fmt("the back buffer is stretched over a window of another size (%s)", size));
	}
	// RTS_W3D_MATCH_DETAIL=NAME (batch 41b): the static detail level the run
	// has (GameLOD's name: Low, Medium, High, VeryHigh): the High match a new
	// install on a GPU gets (the shadow volumes and the rest of High's work).
	if (const std::string detail = envString("RTS_W3D_MATCH_DETAIL"); !detail.empty())
	{
		const StaticGameLODLevel level = TheGameLODManager ? TheGameLODManager->getStaticLODLevel() : STATIC_GAME_LOD_UNKNOWN;
		const std::string name = TheGameLODManager && level >= STATIC_GAME_LOD_FIRST && level <= STATIC_GAME_LOD_LAST
			? TheGameLODManager->getStaticGameLODLevelName(level) : "none";
		check(name == detail, fmt("the static detail level is %s (%s; shadow volumes %d, shadow decals %d)", detail.c_str(), name.c_str(),
			int(TheGlobalData->m_useShadowVolumes), int(TheGlobalData->m_useShadowDecals)));
	}
	pushFocus();
	frames(2);
	// The main menu waits hidden for a mouse move of more than 20 pixels.
	pushMotion(float(width) * 0.3f, float(height) * 0.5f);
	frames(2);
	pushMotion(float(width) * 0.3f + 60.0f, float(height) * 0.5f + 40.0f);
	frames(2);
	const bool ready = framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonSinglePlayer") && settled(); }, 300.0, &waited);
	check(ready, fmt("the main menu's buttons are shown (%d frame(s))", waited));
	if (!ready)
		return s_failures;
	const std::string what = kind ? kind : "skirmish";
	if (what != "skirmish" && what != "campaign")
	{
		check(false, "RTS_W3D_MATCH names a known match kind (skirmish, campaign): " + what);
		return s_failures;
	}
	if (failedStep(what == "skirmish" ? startSkirmish(waited) : startCampaign(waited), "starting the match"))
		return s_failures;
	const UnsignedInt startFrame = TheGameLogic->getFrame();
	s_recording = true;
	if (what == "skirmish" && failedStep(playSkirmish(waited), "playing the skirmish"))
	{
		if (std::getenv("RTS_W3D_MATCH_STOP_ON_FAILURE"))
			return s_failures;
	}
	setPaused(false);
	// More logic: a few minutes of game time in all (30 logic frames a second;
	// a mission: its opening).
	const char *env = std::getenv("RTS_W3D_MATCH_LOGIC_FRAMES");
	const UnsignedInt total = env ? UnsignedInt(std::strtoul(env, nullptr, 10)) : what == "skirmish" ? 5400u : 1800u;
	const UnsignedInt played = TheGameLogic->getFrame() - startFrame;
	if (played < total)
	{
		const bool more = playLogic(total - played, 1800.0);
		check(more, fmt("the match plays on to %u logic frames (frame %u; in game %d)", total, TheGameLogic->getFrame() - startFrame,
			int(TheGameLogic->isInGame())));
	}
	{
		std::vector<uint8_t> rgba;
		int w = 0, h = 0;
		w3dnative::readBackBuffer(rgba, w, h);
		savePng("w3d_match_game.png", rgba, w, h);
	}
	note(fmt("after %u logic frames: %d structure(s), %d unit(s), money %u", TheGameLogic->getFrame() - startFrame, countLocal(KINDOF_STRUCTURE),
		countLocal(KINDOF_INFANTRY) + countLocal(KINDOF_VEHICLE), localPlayer() ? localPlayer()->getMoney()->countMoney() : 0));
	{
		const w3dnative::DeviceReport r = w3dnative::deviceReport();
		std::string problems;
		for (const std::string &p : deviceProblems(r))
			problems += (problems.empty() ? "" : "; ") + p;
		check(problems.empty(), fmt("the GL device through the menus and the match: %u frames, %u draws, %u texture uploads, %u GL errors%s%s",
			r.frames, r.draws, r.textures, r.glErrors, problems.empty() ? "" : ": ", problems.c_str()));
	}
	// The fonts the menus and the match loaded (the shim's GDI text: their
	// pixel heights are the cells of Arial's metrics).
	if (TheFontLibrary)
	{
		std::string fonts;
		int count = 0;
		for (GameFont *f = TheFontLibrary->firstFont(); f; f = TheFontLibrary->nextFont(f), ++count)
			fonts += fmt("%s%s %d%s (%d px)", fonts.empty() ? "" : ", ", f->nameString.str(), f->pointSize, f->bold ? " bold" : "", f->height);
		note(fmt("%d font(s) loaded: %s", count, fonts.c_str()));
	}
	s_recording = false;
	if (failedStep(leaveMatch(waited), "leaving the match"))
		return s_failures;
	check(!TheGameEngine->getQuitting(), "the engine is not quitting before EXIT GAME");
	if (!clickNamed("MainMenu.wnd:ButtonExit"))
		return s_failures;
	const bool quitting = framesUntilSeconds([] { return TheGameEngine->getQuitting(); }, 120.0, &waited);
	check(quitting, fmt("the main menu's EXIT GAME quits the engine (%d frame(s))", waited));
	return s_failures;
}

} // namespace

int matchesLeft()
{
	return s_matchesLeft;
}

int checkMatch(const char *kind)
{
	s_failures = 0;
	s_drop = envString("RTS_W3D_MATCH_DROP");
	s_lockstep = !envString("RTS_W3D_MATCH_LOCKSTEP").empty();
	s_clientFramesPerLogic = std::atoi(envString("RTS_W3D_MATCH_CLIENT_FRAMES").c_str());
	s_displayChanges = !envString("RTS_W3D_MATCH_DISPLAY_CHANGES").empty();
	s_displayStep = 0;
	const std::string crcPath = envString("RTS_W3D_MATCH_CRC_FILE");
	if (!crcPath.empty())
	{
		s_crcFile = std::fopen(crcPath.c_str(), "w");
		check(s_crcFile != nullptr, "the CRC file opens: " + crcPath);
	}
	if (s_lockstep)
		note(fmt("lockstep: every click with logic paused; %d client frame(s) more per logic frame", s_clientFramesPerLogic));
	const int failures = checkMatchBody(kind);
	setPaused(false);
	if (s_crcFile)
	{
		std::fclose(s_crcFile);
		s_crcFile = nullptr;
	}
	return failures;
}

} // namespace w3dframe
