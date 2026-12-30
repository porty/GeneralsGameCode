// Save and load through the in-game menus of the native W3D client, end to
// end (w3d_frame.h, checkSaveLoad; batch 48): only synthetic SDL events
// pushed into the window's queue (as w3d_match.cpp, batch 39) at the
// positions of the engine's own windows, on SDL's offscreen driver. The
// scripted scenarios of batches 46 to 46f call GameState::saveGame and
// loadGame; here the player does: ESC, SAVE/LOAD, a description typed, SAVE,
// LOAD, DELETE, their confirmations, the main menu's LOAD GAME.
//
// What is compared: the logic's CRC after every logic frame of the game that
// went on after its save (the reference) with each loaded game's; the state
// headless runs do not see (the camera, the input, the control bar, the
// radar, the shroud, the control groups, every drawable's model condition,
// opacity and visibility, the particle systems, the timers) just before the
// save and just after the load; the frames drawn (PNG files in the run
// directory, and a grid of cell means).
//
// Kinds and variables: see checkSaveLoad in w3d_frame.h.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include <windows.h>

#include "save_load.h"
#include "w3d_frame.h"
#include "W3DNativeDevice/W3DNativeClient.h"
#include "SDL3Device/GameClient/SDL3Window.h"

#include "Compression.h"

#include "Common/FramePacer.h"
#include "Common/GameAudio.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/FileSystem.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Radar.h"
#include "Common/ThingTemplate.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/Drawable.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Mouse.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/Shell.h"
#include "GameClient/View.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/ScriptActions.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/Scripts.h"
#include "GameLogic/Squad.h"
#include "GameNetwork/GameInfo.h"

#include <SDL3/SDL.h>

#include <fcntl.h>
#include <langinfo.h>
#include <locale.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

// The scorch marks (the shadow's BaseHeightMap.cpp): five numbers each.
extern Bool (*rtsNativeGetScorches)(std::vector<Real> *values);

namespace w3dframe
{

namespace
{

namespace fs = std::filesystem;

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("saves: %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	std::fflush(stdout);
	if (!ok)
		++s_failures;
}

void note(const std::string &what)
{
	std::printf("saves: %s\n", what.c_str());
	std::fflush(stdout);
}

std::string fmt(const char *format, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *format, ...)
{
	char buf[2048];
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

unsigned envNumber(const char *name, unsigned otherwise)
{
	const std::string v = envString(name);
	return v.empty() ? otherwise : unsigned(std::strtoul(v.c_str(), nullptr, 10));
}

/// A wide string as UTF-8 (the engine's WideChar: a code point natively).
std::string utf8(const UnicodeString &s)
{
	std::string out;
	for (Int i = 0; i < s.getLength(); ++i)
	{
		const unsigned c = unsigned(s.getCharAt(i));
		if (c < 0x80)
			out += char(c);
		else if (c < 0x800)
			out += char(0xC0 | (c >> 6)), out += char(0x80 | (c & 0x3F));
		else if (c < 0x10000)
			out += char(0xE0 | (c >> 12)), out += char(0x80 | ((c >> 6) & 0x3F)), out += char(0x80 | (c & 0x3F));
		else
			out += char(0xF0 | (c >> 18)), out += char(0x80 | ((c >> 12) & 0x3F)), out += char(0x80 | ((c >> 6) & 0x3F)), out += char(0x80 | (c & 0x3F));
	}
	return out;
}

bool playing()
{
	return TheGameLogic && TheGameLogic->isInGame() && !TheGameLogic->isLoadingMap() && TheGameLogic->getGameMode() != GAME_SHELL
		&& TheGameLogic->getGameMode() != GAME_NONE;
}

/// What a player sees, as text by name (clientState).
typedef std::map<std::string, std::string> State;

/// The logic CRC after each logic frame (CRC_RECALC), while recording.
std::map<UnsignedInt, UnsignedInt> *s_crcs = nullptr;
std::vector<saveload::ScriptAction> s_script;
size_t s_scriptNext = 0;

/// A load that was asked for: no logic frame runs from there until the engine's
/// update that loaded ended, and the state is taken then (batch 49b). A unit
/// that fires in the first logic frame after the load adds effects, as it does
/// in the game that was saved: the save's are to be compared before it.
struct AwaitedLoad
{
	bool awaited = false;
	bool wasPlaying = false;
	UnsignedInt wasFrame = 0;	///< the old game's (no logic frame changes it)
	Bool scale = FALSE;
	Int fps = 0;
	UnsignedInt frame = 0;		///< the loaded game's, at the end of that update
	State state;				///< ... and its state (empty: none was loaded)
} s_load;

State clientState();
bool messageBoxShown();

void awaitLoad()
{
	s_load = AwaitedLoad();
	s_load.awaited = true;
	s_load.wasPlaying = playing();
	s_load.wasFrame = TheGameLogic->getFrame();
	s_load.scale = TheFramePacer->isLogicTimeScaleEnabled();
	s_load.fps = TheFramePacer->getLogicTimeScaleFps();
	TheFramePacer->setLogicTimeScaleFps(0);
	TheFramePacer->enableLogicTimeScale(TRUE);
}

void endAwaitedLoad()
{
	if (!s_load.awaited)
		return;
	s_load.awaited = false;
	TheFramePacer->setLogicTimeScaleFps(s_load.fps);
	TheFramePacer->enableLogicTimeScale(s_load.scale);
}

void frames(int n)
{
	for (int i = 0; i < n; ++i)
	{
		const UnsignedInt before = TheGameLogic ? TheGameLogic->getFrame() : 0;
		TheGameEngine->update();
		if (s_load.awaited && playing() && !TheGameLogic->isLoadingSave() && !(s_load.wasPlaying && TheGameLogic->getFrame() == s_load.wasFrame))
		{
			s_load.frame = TheGameLogic->getFrame();
			s_load.state = clientState();
			endAwaitedLoad();
		}
		else if (s_load.awaited && messageBoxShown())
			endAwaitedLoad();	// (refused)
		// As GameEngine::execute does: the menus' transitions and fades go on by
		// the time it measures (they went on by the last fade's of the last map
		// load, frame after frame, until batch 49b: 30 to 800 frames each).
		TheFramePacer->update();
		if (!playing())
			continue;
		const UnsignedInt now = TheGameLogic->getFrame();
		if (now == before)
			continue;
		while (s_scriptNext < s_script.size() && s_script[s_scriptNext].frame <= now)
			check(saveload::runScriptAction(s_script[s_scriptNext]), fmt("the script's \"%s\" at frame %u", s_script[s_scriptNext].text.c_str(), now)),
				++s_scriptNext;
		if (s_crcs)
			(*s_crcs)[now] = TheGameLogic->getCRC(CRC_RECALC);
	}
}

/// The frames a second of the pacer's limit (checkSaveLoad).
const Int kFps = 60;

/// Frames until COND holds, as many as SECONDS have at kFps. (Frames, not a
/// clock: on a busy machine each takes longer, and what they wait for, the
/// menus' transitions, needs as many of them or fewer. ctest's limit ends a
/// hung test.)
template <typename Cond> bool framesUntilSeconds(Cond cond, double seconds)
{
	for (double left = seconds * kFps; !cond() && !TheGameEngine->getQuitting() && left > 0; --left)
		frames(1);
	return cond();
}

SDL_Window *sdlWindow()
{
	SDL3Window *w = w3dnative::inputWindow();
	return w ? w->getWindow() : nullptr;
}

SDL_WindowID windowId()
{
	return sdlWindow() ? SDL_GetWindowID(sdlWindow()) : 0;
}

void pushFocus()
{
	SDL_Event e = {};
	e.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
	e.window.windowID = windowId();
	SDL_PushEvent(&e);
}

void pushMotion(float x, float y)
{
	SDL_Event e = {};
	e.type = SDL_EVENT_MOUSE_MOTION;
	e.motion.windowID = windowId();
	e.motion.x = w3dframe::windowUnits(std::floor(x) + 0.5f);
	e.motion.y = w3dframe::windowUnits(std::floor(y) + 0.5f);
	SDL_PushEvent(&e);
}

void pushButton(Uint8 button, bool down, float x, float y)
{
	SDL_Event e = {};
	e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	e.button.windowID = windowId();
	e.button.button = button;
	e.button.down = down;
	e.button.clicks = 1;
	e.button.x = w3dframe::windowUnits(std::floor(x) + 0.5f);
	e.button.y = w3dframe::windowUnits(std::floor(y) + 0.5f);
	SDL_PushEvent(&e);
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

void tapKey(SDL_Scancode scancode)
{
	pushKey(scancode, true);
	frames(2);
	pushKey(scancode, false);
	frames(2);
}

std::chrono::steady_clock::time_point s_lastClick;
int s_lastX = -1000, s_lastY = -1000;

/// The time in which a second click would make a double click, which the engine tells by the clock.
void pauseAfterClick()
{
	while (std::chrono::steady_clock::now() - s_lastClick <= std::chrono::milliseconds(700))
		frames(1);
}

void clickAt(int x, int y, Uint8 button = SDL_BUTTON_LEFT)
{
	// Never a double click by accident (the list loads on one).
	if (std::abs(x - s_lastX) < 16 && std::abs(y - s_lastY) < 16)
		pauseAfterClick();
	pushMotion(float(x), float(y));
	frames(2);
	pushButton(button, true, float(x), float(y));
	pushButton(button, false, float(x), float(y));
	frames(2);
	s_lastClick = std::chrono::steady_clock::now();
	s_lastX = x, s_lastY = y;
}

GameWindow *windowNamed(const std::string &name)
{
	return TheWindowManager->winGetWindowFromId(nullptr, (Int)TheNameKeyGenerator->nameToKey(name.c_str()));
}

bool shown(GameWindow *window)
{
	for (GameWindow *w = window; w; w = w->winGetParent())
		if (w->winIsHidden())
			return false;
	return window != nullptr;
}

bool shownNamed(const std::string &name)
{
	return shown(windowNamed(name));
}

/// Whether WINDOW takes a click: shown, it and its parents enabled.
bool enabled(GameWindow *window)
{
	for (GameWindow *w = window; w; w = w->winGetParent())
		if (!w->winGetEnabled())
			return false;
	return shown(window);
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

/// A left click at the centre of the window NAME, once it is shown and the
/// menus' transitions ended. Not shown, disabled or still moving after
/// SECONDS: a failure, false.
/// BEFORE runs just before the click.
bool clickNamed(const std::string &name, double seconds = 120.0, void (*before)() = nullptr)
{
	const bool ready = framesUntilSeconds([&] { return enabled(windowNamed(name)) && settled(); }, seconds);
	GameWindow *w = windowNamed(name);
	if (!ready)
	{
		check(false, fmt("the window %s is shown and enabled for its click, the menus still (%s)", name.c_str(),
			enabled(w) ? "a transition did not end" : shown(w) ? "disabled" : "not shown"));
		return false;
	}
	Int x = 0, y = 0, width = 0, height = 0;
	w->winGetScreenPosition(&x, &y);
	w->winGetSize(&width, &height);
	const int cx = x + width / 2, cy = y + height / 2;
	note(fmt("click on %s at (%d, %d)", name.c_str(), cx, cy));
	pushMotion(float(cx), float(cy));
	frames(2);
	if (!framesUntilSeconds([] { return settled(); }, seconds))	// (the mouse over it can start one)
	{
		check(false, fmt("the menus' transitions end with the mouse over %s", name.c_str()));
		return false;
	}
	if (before)
		before();
	clickAt(cx, cy);
	return true;
}

/// PNG of the last frame drawn; the pixels.
std::vector<uint8_t> picture(const std::string &name)
{
	std::vector<uint8_t> rgba;
	int w = 0, h = 0;
	w3dnative::readBackBuffer(rgba, w, h);
	savePng(name + ".png", rgba, w, h);
	return rgba;
}

Player *localPlayer()
{
	return ThePlayerList ? ThePlayerList->getLocalPlayer() : nullptr;
}

/// "База été 試合"
const char *const kDescription = "\xD0\x91\xD0\xB0\xD0\xB7\xD0\xB0 \xC3\xA9t\xC3\xA9 \xE8\xA9\xA6\xE5\x90\x88";	// "База été 試合"

// ------------------------------------------------------------------ the state

std::string conditionText(const Drawable *draw)
{
	AsciiString s;
	ModelConditionFlags flags = draw->getModelConditionFlags();
	// A supply dock's load gives it "carrying" (SupplyWarehouseDockUpdate::
	// loadPostProcess), which its first delivery does in a new game.
	if (draw->getObject() && draw->getObject()->isKindOf(KINDOF_STRUCTURE))
		flags.set(MODELCONDITION_CARRYING, 0);
	flags.buildDescription(&s);
	return s.str();
}

const std::string kSystem = "particle system ";
const std::string kEye = "camera eye";
const std::string kScorches = "scorch marks";
const std::string kScorchTypes = "types of the scorch marks";

/// The eye's place follows from the height the test sets and the ground's
/// under it, which the view goes to over some drawn frames. It stops short:
/// the zoom once it is within 0.001 of the one wanted
/// (W3DView::zoomCameraToDesiredHeight), with the eye some 520 units from its
/// pivot at zoom 1 0.52 units of the eye; the pivot once within 0.1 of the
/// ground (movePivotToGround), along the view 0.16. Where in there depends on
/// the way it came, and a load comes another way than the game played: two
/// eyes at rest are up to twice 0.68 apart. 1.4 of some 420 is no difference
/// a player sees.
const double kEyeTolerance = 1.4;

bool sameEye(const std::string &a, const std::string &b)
{
	double p[3] = {}, q[3] = {};
	if (std::sscanf(a.c_str(), "%lf %lf %lf", p, p + 1, p + 2) != 3 || std::sscanf(b.c_str(), "%lf %lf %lf", q, q + 1, q + 2) != 3)
		return false;
	return std::hypot(p[0] - q[0], std::hypot(p[1] - q[1], p[2] - q[2])) <= kEyeTolerance;
}

/// Whether the particle system P is over and kept for a slave that is not
/// (ParticleSystem::update; a chain of them too). A save holds it, and a load
/// gives it back as not destroyed until its next update.
bool waits(ParticleSystem *p)
{
	if (!p->isDestroyed())
		return false;
	for (ParticleSystem *slave = p->getSlave(); slave; slave = slave->getSlave())
		if (!slave->isDestroyed())
			return true;
	return false;
}

/// What a player sees and the logic CRC does not cover, as text by name.
State clientState()
{
	State s;
	s["frame"] = fmt("%u", TheGameLogic->getFrame());
	s["mode"] = fmt("%d", int(TheGameLogic->getGameMode()));
	s["paused"] = fmt("%d", int(TheGameLogic->isGamePaused()));
	s["input"] = fmt("%d", int(TheInGameUI->getInputEnabled()));
	s["mouse visible"] = fmt("%d", int(TheMouse->getVisibility()));
	s["quit menu"] = fmt("%d", int(TheInGameUI->isQuitMenuVisible()));
	s["shell"] = fmt("%d", int(TheShell->isShellActive()));
	s["letterbox"] = fmt("%d", int(TheDisplay->isLetterBoxed()));
	s["fade"] = TheScriptEngine->getFade() == ScriptEngine::FADE_NONE ? std::string("none")	// (its value is the last one's)
		: fmt("%d %.3f", int(TheScriptEngine->getFade()), double(TheScriptEngine->getFadeValue()));
	s["time frozen"] = fmt("%d", int(TheScriptEngine->isTimeFrozenScript()));
	s["difficulty"] = fmt("%d", int(TheScriptEngine->getGlobalDifficulty()));
	{
		// (The load lower-cases the path's directory.)
		AsciiString map = TheGameState->getPristineMapName();
		map.toLower();
		// The campaign's INI has backslashes, a loaded game the map cache's separators (upstream's
		// #3109); they name the same map (MapCache::findMap takes either).
		s["map"] = FileSystem::normalizePathSeparators(map).str();
	}
	s["music"] = fmt("%d", int(TheAudio->isMusicPlaying()));
	{
		Coord3D p = TheTacticalView->getPosition();
		s["camera position"] = fmt("%.2f %.2f %.2f", double(p.x), double(p.y), double(p.z));
		s["camera angle"] = fmt("%.4f", double(TheTacticalView->getAngle()));
		s["camera pitch"] = fmt("%.4f", double(TheTacticalView->getPitch()));
		s["camera zoom"] = fmt("%.4f", double(TheTacticalView->getZoom()));
		s["camera height"] = fmt("%.2f", double(TheTacticalView->getHeightAboveGround()));
		s["camera fov"] = fmt("%.4f", double(TheTacticalView->getFieldOfView()));
		s["camera lock"] = fmt("%u", unsigned(TheTacticalView->getCameraLock()));
		const Coord3D c = TheTacticalView->get3DCameraPosition();
		s[kEye] = fmt("%.2f %.2f %.2f", double(c.x), double(c.y), double(c.z));
	}
	s["control bar"] = fmt("%d", int(shownNamed("ControlBar.wnd:ControlBarParent")));
	Player *local = localPlayer();
	const Int index = local ? local->getPlayerIndex() : 0;
	s["radar"] = fmt("hidden %d forced %d", int(TheRadar->isRadarHidden(index)), int(TheRadar->isRadarForced(index)));
	if (local)
	{
		s["money"] = fmt("%u", local->getMoney()->countMoney());
		s["player"] = fmt("%s, rank %d, skill %d, sciences %d", local->getPlayerTemplate() ? local->getPlayerTemplate()->getName().str() : "?",
			local->getRankLevel(), local->getSkillPoints(), local->getSciencePurchasePoints());
		for (Int i = 0; i < 10; ++i)
		{
			std::string members;
			if (Squad *squad = local->getHotkeySquad(i))
				for (Object *o : squad->getAllObjects())
					members += fmt(" %u", unsigned(o->getID()));
			s[fmt("group %d", int(i))] = members;
		}
	}
	{
		std::vector<unsigned> ids;
		if (const DrawableList *selected = TheInGameUI->getAllSelectedDrawables())
			for (Drawable *d : *selected)
				ids.push_back(d->getObject() ? unsigned(d->getObject()->getID()) : 0u);
		std::sort(ids.begin(), ids.end());
		std::string text;
		for (unsigned id : ids)
			text += fmt(" %u", id);
		s["selection"] = text;
	}
	{
		int shroud[3] = { 0, 0, 0 };
		for (Int y = 0; y < ThePartitionManager->getCellCountY(); ++y)
			for (Int x = 0; x < ThePartitionManager->getCellCountX(); ++x)
			{
				const int status = int(ThePartitionManager->getShroudStatusForPlayer(index, x, y));
				if (status >= 0 && status < 3)
					++shroud[status];
			}
		s["shroud"] = fmt("clear %d fogged %d shrouded %d", shroud[0], shroud[1], shroud[2]);
	}
	{
		// (A model's own systems are not saved: the draw modules make them
		// anew after a load, W3DModelDraw's setSaveable(FALSE).)
		// The lasting ones apart: when another is over depends on its
		// particles' random lifetimes (the client's random numbers are not
		// saved), so those are compared at the save only (checkLoaded).
		std::map<std::string, int> byName, lasting;
		for (ParticleSystem *p : TheParticleSystemManager->getAllParticleSystems())
			if (p->isSaveable() && (!p->isDestroyed() || waits(p)))
			{
				const std::string name = p->getTemplate() ? p->getTemplate()->getName().str() : "?";
				++byName[name];
				if (p->isSystemForever())
					++lasting[name];
			}
		for (const auto &n : byName)
			s[kSystem + n.first] = fmt("%d", n.second);
		for (const auto &n : lasting)
			s["lasting particle system " + n.first] = fmt("%d", n.second);
	}
	{
		// (Not in the original's saves: the native block's, batch 48b.)
		std::vector<Real> marks;
		std::string text = "unknown", types;
		if (rtsNativeGetScorches && rtsNativeGetScorches(&marks))
		{
			text = fmt("%zu", marks.size() / 5);
			for (size_t i = 0; i < marks.size(); ++i)
				(i % 5 < 4 ? text : types) += fmt(" %.9g", double(marks[i]));
		}
		s[kScorches] = text;
		s[kScorchTypes] = types;
	}
	int loose = 0;
	std::map<std::string, int> looseByName;
	for (Drawable *d = TheGameClient->firstDrawable(); d; d = d->getNextDrawable())
	{
		const Object *o = d->getObject();
		if (!o)
		{
			++loose;
			++looseByName[d->getTemplate()->getName().str()];
			continue;
		}
		const std::string key = fmt("object %u %s ", unsigned(o->getID()), o->getTemplate()->getName().str());
		s[key + "condition"] = conditionText(d);
		s[key + "opacity"] = fmt("%.3f", double(d->getEffectiveOpacity()));
		s[key + "hidden"] = fmt("%d", int(d->isDrawableEffectivelyHidden()));
		s[key + "stealth look"] = fmt("%d", int(d->getStealthLook()));
		s[key + "shadows"] = fmt("%d", int(d->getShadowsEnabled()));
		s[key + "ambient"] = fmt("%d", int(d->getAmbientSoundEnabled()));
		const Coord3D *p = d->getPosition();
		s[key + "at"] = fmt("%.1f %.1f %.1f %.2f", double(p->x), double(p->y), double(p->z), double(d->getOrientation()));
	}
	s["drawables without an object"] = fmt("%d", loose);
	for (const auto &n : looseByName)
		s["drawable without an object " + n.first] = fmt("%d", n.second);
	return s;
}

/// The differences of two states, one line each but the keys that start
/// with an entry of EXCEPT; at most 40 printed. Their number.
int compareStates(const State &before, const State &after, const std::vector<std::string> &except, const std::string &what)
{
	int differences = 0, excepted = 0;
	const auto report = [&](const std::string &key, const std::string &a, const std::string &b) {
		for (const std::string &e : except)
			if (key.compare(0, e.size(), e) == 0 || (e[0] == '*' && key.size() >= e.size() - 1
				&& key.compare(key.size() - (e.size() - 1), std::string::npos, e, 1, std::string::npos) == 0))
			{
				if (++excepted <= 12)
					note(fmt("   (expected) %s: \"%s\" -> \"%s\"", key.c_str(), a.c_str(), b.c_str()));
				return;
			}
		if (++differences <= 40)
			note(fmt("   DIFFERS %s: \"%s\" -> \"%s\"", key.c_str(), a.c_str(), b.c_str()));
	};
	for (const auto &a : before)
	{
		const auto b = after.find(a.first);
		if (b == after.end())
			report(a.first, a.second, "(missing)");
		else if (a.second != b->second && !(a.first == kEye && sameEye(a.second, b->second)))
			report(a.first, a.second, b->second);
	}
	for (const auto &b : after)
		if (!before.count(b.first))
			report(b.first, "(missing)", b.second);
	check(differences == 0, fmt("%s: %d of %zu state values differ (%d more expected to)", what.c_str(), differences, before.size(), excepted));
	return differences;
}

/// The mean absolute difference of two pictures over a 20 x 15 grid: the
/// average and the worst cell (its place in AT). Left out: the top rows'
/// clocks and messages, and the general's star button (it blinks in real
/// time while there are points to spend).
double pictureDistance(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, double &worst, std::string &at)
{
	const int w = TheDisplay->getWidth(), h = TheDisplay->getHeight();
	worst = 0;
	Int sx = 0, sy = 0, sw = 0, sh = 0;
	if (GameWindow *star = windowNamed("ControlBar.wnd:ButtonGeneral"))
	{
		star->winGetScreenPosition(&sx, &sy);
		star->winGetSize(&sw, &sh);
	}
	const auto masked = [&](int x, int y) { return y < 30 || (x >= sx - 2 && x < sx + sw + 2 && y >= sy - 2 && y < sy + sh + 2); };
	if (a.size() != b.size() || a.size() != size_t(w) * h * 4)
		return 1e9;
	double all = 0;
	for (int gy = 0; gy < 15; ++gy)
		for (int gx = 0; gx < 20; ++gx)
		{
			double sum = 0;
			int n = 0;
			for (int y = gy * h / 15; y < (gy + 1) * h / 15; ++y)
				for (int x = gx * w / 20; x < (gx + 1) * w / 20; ++x, ++n)
					for (int c = 0; c < 3 && !masked(x, y); ++c)
						sum += std::abs(int(a[(size_t(y) * w + x) * 4 + c]) - int(b[(size_t(y) * w + x) * 4 + c]));
			sum /= 3.0 * n;
			all += sum;
			if (sum > worst)
				worst = sum, at = fmt("cell %d,%d", gx, gy);
		}
	return all / 300.0;
}

// ------------------------------------------------------------------ the menus

/// The in-game popup's or the main menu's windows by their leaf names.
std::string s_layout;
std::string leaf(const char *name)
{
	return s_layout + ":" + name;
}

/// One row of the saves list: its texts (the description, the time and the
/// date), its file name.
struct Row
{
	std::string description, time, date, file;
	const AvailableGameInfo *info;
	Color colour;
};

std::vector<Row> rows()
{
	std::vector<Row> out;
	GameWindow *list = windowNamed(leaf("ListboxGames"));
	for (Int i = 0; list && i < GadgetListBoxGetNumEntries(list); ++i)
	{
		Row r;
		Color second = 0;
		r.description = utf8(GadgetListBoxGetTextAndColor(list, &r.colour, i, 0));
		r.time = utf8(GadgetListBoxGetTextAndColor(list, &second, i, 1));
		r.date = utf8(GadgetListBoxGetTextAndColor(list, &second, i, 2));
		r.info = static_cast<const AvailableGameInfo *>(GadgetListBoxGetItemData(list, i));
		r.file = r.info ? r.info->filename.str() : "";
		out.push_back(r);
	}
	return out;
}

void sayRows()
{
	for (const Row &r : rows())
		note(fmt("   row \"%s\" | \"%s\" | \"%s\" | %s%s", r.description.c_str(), r.time.c_str(), r.date.c_str(), r.file.empty() ? "(no file)" : r.file.c_str(),
			r.info && r.info->saveGameInfo.saveFileType == SAVE_FILE_TYPE_MISSION ? fmt(" (a mission save: %s, %s)",
				r.info->saveGameInfo.missionMapName.str(), r.info->saveGameInfo.campaignSide.str()).c_str() : ""));
}

/// The row of the file FILE (-1: none).
Int rowOf(const std::string &file)
{
	const std::vector<Row> list = rows();
	for (size_t i = 0; i < list.size(); ++i)
		if (list[i].file == file)
			return Int(i);
	return -1;
}

/// The list's row INDEX clicked; whether it is then the one selected.
bool clickRow(Int index, bool twice = false)
{
	GameWindow *list = windowNamed(leaf("ListboxGames"));
	if (!enabled(list))
	{
		check(false, "the saves list is shown and enabled");
		return false;
	}
	// (A click on the selected row deselects it: GadgetListBox.)
	Int selected = -1;
	GadgetListBoxGetSelected(list, &selected);
	if (selected == index && !twice)
		return true;
	Int lx = 0, ly = 0, lw = 0, lh = 0;
	list->winGetScreenPosition(&lx, &ly);
	list->winGetSize(&lw, &lh);
	Int first = -1, last = -1;
	for (Int y = ly + 1; y < ly + lh - 1; ++y)
	{
		Int row = -1, column = -1;
		GadgetListBoxGetEntryBasedOnXY(list, lx + lw / 3, y, row, column);
		if (row == index)
			first = first < 0 ? y : first, last = y;
	}
	if (first < 0)
	{
		check(false, fmt("the saves list shows its row %d", int(index)));
		return false;
	}
	const int x = lx + lw / 3, y = (first + last) / 2;
	clickAt(x, y);
	if (twice)
	{
		pushButton(SDL_BUTTON_LEFT, true, float(x), float(y));
		pushButton(SDL_BUTTON_LEFT, false, float(x), float(y));
		frames(1);
	}
	if (!twice)
		GadgetListBoxGetSelected(list, &selected);
	return twice || selected == index;
}

/// ESC in the game: the in-game menu shown, then SAVE/LOAD: its popup shown.
bool openSaveMenu()
{
	tapKey(SDL_SCANCODE_ESCAPE);
	const bool menu = framesUntilSeconds([] { return shownNamed("QuitMenu.wnd:ButtonSaveLoad") && settled(); }, 60.0);
	check(menu, "ESC shows the in-game menu");
	if (!menu || !clickNamed("QuitMenu.wnd:ButtonSaveLoad"))
		return false;
	s_layout = "PopupSaveLoad.wnd";
	const bool popup = framesUntilSeconds([] { return shownNamed(leaf("ListboxGames")) && settled(); }, 60.0);
	check(popup, "SAVE/LOAD shows the saves");
	frames(2);
	return popup;
}

/// The in-game menu's RETURN: the game goes on.
bool returnToGame()
{
	if (!clickNamed("QuitMenu.wnd:ButtonReturn"))
		return false;
	const bool back = framesUntilSeconds([] { return !TheGameLogic->isGamePaused(); }, 30.0);
	check(back, "RETURN goes on with the game");
	framesUntilSeconds([] { return !shownNamed("QuitMenu.wnd:ButtonReturn") && settled(); }, 30.0);	// (faded out)
	return back;
}

/// TEXT (UTF-8) typed over the description entry's own.
bool typeInto(const std::string &name, const std::string &text)
{
	GameWindow *entry = windowNamed(name);
	if (!shown(entry))
	{
		check(false, name + " is shown");
		return false;
	}
	for (Int i = GadgetTextEntryGetText(entry).getLength(); i > 0; --i)
	{
		pushKey(SDL_SCANCODE_BACKSPACE, true);
		pushKey(SDL_SCANCODE_BACKSPACE, false);
		frames(1);
	}
	frames(2);
	static std::string s_typed;	// SDL's text events point at it until taken
	s_typed = text;
	SDL_Event e = {};
	e.type = SDL_EVENT_TEXT_INPUT;
	e.text.windowID = windowId();
	e.text.text = s_typed.c_str();
	SDL_PushEvent(&e);
	frames(4);
	const std::string got = utf8(GadgetTextEntryGetText(entry));
	check(got == text, fmt("typed into %s: \"%s\" (it holds \"%s\")", name.c_str(), text.c_str(), got.c_str()));
	return got == text;
}

fs::path saveDirectory()
{
	std::string p = TheGlobalData->getPath_UserData().str();
	std::replace(p.begin(), p.end(), '\\', '/');
	return fs::path(p) / "Save";
}

/// The files in the Save folder (EXTENSION: of it only; a loaded game's map
/// is there while it runs, GameStateMap).
std::vector<std::string> saveFiles(const std::string &extension = "")
{
	std::vector<std::string> files;
	std::error_code ec;
	for (const auto &e : fs::directory_iterator(saveDirectory(), ec))
		if (extension.empty() || e.path().extension() == "." + extension)
			files.push_back(e.path().filename().string());
	std::sort(files.begin(), files.end());
	return files;
}

std::string listed(const std::vector<std::string> &v)
{
	std::string s;
	for (const std::string &x : v)
		s += (s.empty() ? "" : ", ") + x;
	return s.empty() ? "(none)" : s;
}

std::string readFile(const fs::path &p)
{
	std::ifstream in(p, std::ios::binary);
	std::ostringstream s;
	s << in.rdbuf();
	return s.str();
}

/// The regular files this process has open but its log, for leaks.
std::vector<std::string> openFiles()
{
	std::vector<std::string> files;
	std::error_code ec;
	for (const auto &e : fs::directory_iterator("/proc/self/fd", ec))
	{
		const fs::path to = fs::read_symlink(e.path(), ec);
		const int fd = std::atoi(e.path().filename().c_str());
		struct stat info = {};
		if (!ec && fd > 2 && fstat(fd, &info) == 0 && S_ISREG(info.st_mode))
			files.push_back(to.string());
	}
	std::sort(files.begin(), files.end());
	return files;
}

/// WHAT left no file open that BEFORE has not.
void checkOpenFiles(const std::vector<std::string> &before, const std::string &what)
{
	std::vector<std::string> more, now = openFiles();
	std::set_difference(now.begin(), now.end(), before.begin(), before.end(), std::back_inserter(more));
	std::string names;
	for (const std::string &f : more)
		names += (names.empty() ? ": " : ", ") + fs::path(f).filename().string();
	check(more.empty(), fmt("%s: %zu more file(s) open than before%s", what.c_str(), more.size(), names.c_str()));
}

bool messageBoxShown()
{
	return shownNamed("MessageBox.wnd:ButtonOk");
}

/// A new save from the popup: its SAVE with the "new game" row selected,
/// the description typed, OK. The file made ("" when none).
std::string saveNew(const std::string &description)
{
	const std::vector<std::string> before = saveFiles();
	if (!clickRow(0) || !clickNamed(leaf("ButtonSave")))
		return "";
	const bool asks = framesUntilSeconds([] { return shownNamed(leaf("SaveDescParent")); }, 30.0);
	check(asks, "SAVE asks for a description");
	if (!asks)
		return "";
	note(fmt("the description offered: \"%s\"", utf8(GadgetTextEntryGetText(windowNamed(leaf("EntryDesc")))).c_str()));
	picture("saves_description");
	if (!description.empty() && !typeInto(leaf("EntryDesc"), description))
		return "";
	if (!clickNamed(leaf("ButtonSaveDescConfirm")))
		return "";
	check(framesUntilSeconds([] { return !shownNamed(leaf("ListboxGames")); }, 30.0), "the saves close after the save");
	std::string made;
	for (const std::string &f : saveFiles())
		if (std::find(before.begin(), before.end(), f) == before.end())
			made += made.empty() ? f : " " + f;
	note(fmt("the save files: %s", listed(saveFiles()).c_str()));
	return made;
}

/// LOAD of the row INDEX in the game, confirmed.
bool loadRow(Int index)
{
	if (!clickRow(index))
		return false;
	const bool atOnce = s_layout == "SaveLoad.wnd";	// (the main menu's list: no question)
	// (A mission's start is a new game, which the logic starts.)
	const std::vector<Row> list = rows();
	const bool mission = list[size_t(index)].info && list[size_t(index)].info->saveGameInfo.saveFileType == SAVE_FILE_TYPE_MISSION;
	void (*const before)() = mission ? nullptr : awaitLoad;
	if (!clickNamed(leaf("ButtonLoad"), 120.0, atOnce ? before : nullptr))
		return false;
	if (atOnce)
		return true;
	const bool asks = framesUntilSeconds([] { return shownNamed(leaf("LoadConfirmParent")); }, 30.0);
	check(asks, "LOAD asks for a confirmation in a game");
	return asks && clickNamed(leaf("ButtonLoadConfirm"), 120.0, before);
}

/// The main menu, its buttons shown (moved out of hiding by the mouse).
bool mainMenu()
{
	const int width = TheDisplay->getWidth(), height = TheDisplay->getHeight();
	pushFocus();
	frames(2);
	pushMotion(float(width) * 0.3f, float(height) * 0.5f);
	frames(2);
	pushMotion(float(width) * 0.3f + 60.0f, float(height) * 0.5f + 40.0f);
	frames(2);
	const bool ready = framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonSinglePlayer") && settled(); }, 300.0);
	check(ready, fmt("the main menu's buttons are shown (%s on top)", topScreen().c_str()));
	return ready;
}

/// The main menu's LOAD, LOAD GAME: the full-screen saves list.
bool openLoadGame()
{
	if (!clickNamed("MainMenu.wnd:ButtonLoadReplay"))
		return false;
	if (!framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonLoadGame") && settled(); }, 60.0))
	{
		check(false, "LOAD shows LOAD GAME");
		return false;
	}
	if (!clickNamed("MainMenu.wnd:ButtonLoadGame"))
		return false;
	s_layout = "SaveLoad.wnd";
	const bool list = framesUntilSeconds([] { return shownNamed(leaf("ListboxGames")) && settled(); }, 60.0);
	check(list, fmt("LOAD GAME shows the saves (%s on top)", topScreen().c_str()));
	frames(2);
	return list;
}

bool closeLoadGame()
{
	if (!clickNamed(leaf("ButtonBack")))
		return false;
	const bool back = framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonSinglePlayer") && settled(); }, 60.0);
	check(back, "BACK returns to the main menu");
	return back;
}

// ------------------------------------------------------------------ the games

void chooseFaction(int slot, const char *wanted)
{
	GameWindow *combo = windowNamed(fmt("SkirmishGameOptionsMenu.wnd:ComboBoxPlayerTemplate%d", slot));
	for (Int i = 0; combo && i < GadgetComboBoxGetLength(combo); ++i)
	{
		const Int data = Int(intptr_t(GadgetComboBoxGetItemData(combo, i)));
		const PlayerTemplate *pt = data >= 0 ? ThePlayerTemplateStore->getNthPlayerTemplate(data) : nullptr;
		if (pt && pt->getName() == wanted)
		{
			GadgetComboBoxSetSelectedPos(combo, i);
			frames(4);
			break;
		}
	}
	const GameSlot *s = TheSkirmishGameInfo->getConstSlot(slot);
	const PlayerTemplate *pt = s && s->getPlayerTemplate() >= 0 ? ThePlayerTemplateStore->getNthPlayerTemplate(s->getPlayerTemplate()) : nullptr;
	check(pt && pt->getName() == wanted, fmt("slot %d plays %s", slot, wanted));
}

/// From the main menu into a skirmish: USA at the first start against China
/// at the second, a fixed seed.
bool startSkirmish()
{
	if (!clickNamed("MainMenu.wnd:ButtonSinglePlayer") || !clickNamed("MainMenu.wnd:ButtonSkirmish", 120.0))
		return false;
	const bool setup = framesUntilSeconds([] { return shownNamed("SkirmishGameOptionsMenu.wnd:ButtonStart") && settled(); }, 120.0);
	check(setup, "SKIRMISH shows the skirmish setup");
	if (!setup)
		return false;
	frames(10);
	chooseFaction(0, "FactionAmerica");
	chooseFaction(1, "FactionChina");
	for (int i = 0; i < 2; ++i)
		if (!clickNamed(fmt("SkirmishGameOptionsMenu.wnd:ButtonMapStartPosition%d", i)))
			return false;
	frames(4);
	TheSkirmishGameInfo->setSeed(1001);
	if (!clickNamed("SkirmishGameOptionsMenu.wnd:ButtonStart"))
		return false;
	const bool loaded = framesUntilSeconds([] { return playing() && TheGameLogic->getGameMode() == GAME_SKIRMISH && TheGameLogic->getFrame() > 0; }, 600.0);
	check(loaded, fmt("START starts the skirmish (game mode %d)", int(TheGameLogic->getGameMode())));
	return loaded;
}

/// From the main menu into the USA campaign's first mission.
bool startCampaign()
{
	if (!clickNamed("MainMenu.wnd:ButtonSinglePlayer") || !clickNamed("MainMenu.wnd:ButtonUSA", 120.0))
		return false;
	// (Never "settled" here: w3d_match.cpp's startCampaign.)
	if (!framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonMedium"); }, 120.0))
	{
		check(false, "USA shows the difficulty buttons");
		return false;
	}
	GameWindow *medium = windowNamed("MainMenu.wnd:ButtonMedium");
	Int x = 0, y = 0, w = 0, h = 0;
	medium->winGetScreenPosition(&x, &y);
	medium->winGetSize(&w, &h);
	pushMotion(float(x + w / 2), float(y + h / 2));
	frames(2);
	framesUntilSeconds([] { return settled(); }, 5.0);
	clickAt(x + w / 2, y + h / 2);
	const bool loaded = framesUntilSeconds([] { return playing() && TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER && TheGameLogic->getFrame() > 0; }, 900.0);
	check(loaded, fmt("MEDIUM starts the campaign's first mission (%s)", TheGlobalData->m_mapName.str()));
	return loaded;
}

/// Logic as fast as the frames are drawn (one logic frame each) while it
/// lives, where nothing is compared.
struct FastForward
{
	Bool scale, limit;
	Int fps;
	FastForward() : scale(TheFramePacer->isLogicTimeScaleEnabled()), limit(TheFramePacer->isFramesPerSecondLimitEnabled()), fps(TheFramePacer->getLogicTimeScaleFps())
	{
		TheFramePacer->enableFramesPerSecondLimit(FALSE);
		TheFramePacer->setLogicTimeScaleFps(1000);
		TheFramePacer->enableLogicTimeScale(TRUE);
	}
	~FastForward()
	{
		TheFramePacer->setLogicTimeScaleFps(fps);
		TheFramePacer->enableLogicTimeScale(scale);
		TheFramePacer->enableFramesPerSecondLimit(limit);
	}
};

bool playUntil(UnsignedInt frame, double seconds = 1800.0)
{
	const FastForward fast;
	return framesUntilSeconds([&] { return TheGameLogic->getFrame() >= frame || !TheGameLogic->isInGame(); }, seconds) && TheGameLogic->isInGame();
}

/// From the screen a game's end leaves (the score screen, where ONSCORE runs,
/// then the screen the game was started from) to the main menu. A replay's
/// list (REPLAY) is where it stops.
bool backToMainMenu(bool replay = false, const std::function<void()> &onScore = nullptr)
{
	const auto main = [] { return shownNamed("MainMenu.wnd:ButtonExit") && settled(); };
	const auto setup = [] { return shownNamed("SkirmishGameOptionsMenu.wnd:ButtonBack") && settled(); };
	const auto replays = [] { return shownNamed("ReplayMenu.wnd:ButtonBack") && settled(); };
	const auto saves = [] { return shownNamed("SaveLoad.wnd:ButtonBack") && settled(); };
	const auto score = [] { return (shownNamed("ScoreScreen.wnd:ButtonContinue") || shownNamed("ScoreScreen.wnd:ButtonOk")) && settled(); };
	framesUntilSeconds([&] { return main() || setup() || replays() || saves() || score(); }, 300.0);
	if (score())
	{
		frames(10);
		if (onScore)
			onScore();
		clickNamed(shownNamed("ScoreScreen.wnd:ButtonOk") ? "ScoreScreen.wnd:ButtonOk" : "ScoreScreen.wnd:ButtonContinue");
		framesUntilSeconds([&] { return main() || setup() || replays() || saves(); }, 300.0);
	}
	if (replay && replays())
		return true;
	if (saves())	// (a game loaded from the main menu's list goes back to it)
	{
		frames(10);
		clickNamed("SaveLoad.wnd:ButtonBack");
	}
	else if (setup())
	{
		frames(10);
		clickNamed("SkirmishGameOptionsMenu.wnd:ButtonBack");
	}
	const bool menu = framesUntilSeconds(main, 300.0);
	check(menu, fmt("the main menu again (%s on top)", topScreen().c_str()));
	return menu;
}

/// Out of the game by the in-game menu's EXIT: the main menu in the end.
/// ONSCORE runs on the score screen, if one comes.
int s_left = 0;
bool leaveGame(const std::function<void()> &onScore = nullptr)
{
	const bool replay = TheGameLogic->isInReplayGame();	// (no SAVE/LOAD in its menu: another layout)
	const char *exit = replay ? "QuitNoSave.wnd:ButtonExit" : "QuitMenu.wnd:ButtonExit";
	if (!shownNamed(exit))
		tapKey(SDL_SCANCODE_ESCAPE);
	if (!clickNamed(exit, 60.0) || !clickNamed("QuitMessageBox.wnd:ButtonYes", 60.0))
		return false;
	++s_left;
	return backToMainMenu(replay, onScore);
}

void exitEngine()
{
	if (!clickNamed("MainMenu.wnd:ButtonExit"))
		return;
	check(framesUntilSeconds([] { return TheGameEngine->getQuitting(); }, 120.0), "the main menu's EXIT GAME quits the engine");
}

// ------------------------------------------------------------------ the reference and its comparison

struct Reference
{
	std::map<UnsignedInt, UnsignedInt> start;	///< the game's first frames, before any order or script
	UnsignedInt saveFrame = 0;
	UnsignedInt pictureFrame = 0;
	UnsignedInt endFrame = 0;
	std::map<UnsignedInt, UnsignedInt> crcs;
	State atSave, atPicture;
	std::vector<uint8_t> picture;
	Real height = 0;	///< the camera's at the picture (a load does not keep the zoom)
};

/// The display gone on with until nothing moves on it but the world: the
/// in-game menu faded out, the control bar slid in.
void settleDisplay()
{
	GameWindow *bar = windowNamed("ControlBar.wnd:ControlBarParent");
	Int lastY = -1;
	Coord3D lastEye = { 0, 0, 0 };
	const int kStill = 45;	// (frames: 0.75 s at kFps)
	int still = 0;
	const bool done = framesUntilSeconds([&] {
		Int x = 0, y = 0;
		if (bar)
			bar->winGetScreenPosition(&x, &y);
		const Coord3D eye = TheTacticalView->get3DCameraPosition();
		// (The camera goes a twentieth of what is left in each frame, to within kEyeTolerance's bounds.)
		const bool moved = std::fabs(eye.x - lastEye.x) + std::fabs(eye.y - lastEye.y) + std::fabs(eye.z - lastEye.z) > 0.001f;
		lastEye = eye;
		if (moved || y != lastY || !settled() || shownNamed("QuitMenu.wnd:ButtonReturn"))
			still = 0;
		lastY = y;
		return ++still > kStill;
	}, 120.0);
	check(done, "the display comes to rest");
	frames(5);
}

/// Logic stopped at FRAME by the test (the display goes on), the camera at
/// HEIGHT above the ground (0: where it is), the picture and the state there.
void pictureAt(UnsignedInt frame, const std::string &name, State &state, std::vector<uint8_t> &rgba, Real height = 0)
{
	// (Set at once: the zoom goes there over some frames.)
	if (height > 0)
		TheTacticalView->setHeightAboveGround(height);
	// The pivot on the ground at its place, as after a player's scroll (a
	// cinematic's or a load's is the map's initial level until then).
	const Coord3D at = TheTacticalView->getPosition();
	TheTacticalView->userLookAt(&at);
	if (!playUntil(frame))
	{
		check(false, fmt("the game plays on to frame %u for its picture", frame));
		return;
	}
	TheGameLogic->setGamePaused(TRUE, FALSE, FALSE);
	// The mouse at one place in every picture.
	pushMotion(float(TheDisplay->getWidth() / 2), float(TheDisplay->getHeight() / 2));
	settleDisplay();
	state = clientState();
	rgba = picture(name);
	TheGameLogic->setGamePaused(FALSE, FALSE, FALSE);
}

/// The CRCs of a loaded game's frames against the reference's.
bool compareCrcs(const Reference &ref, const std::map<UnsignedInt, UnsignedInt> &crcs, const std::string &what)
{
	int compared = 0, differ = 0;
	UnsignedInt first = 0;
	for (const auto &c : crcs)
	{
		const auto r = ref.crcs.find(c.first);
		if (r == ref.crcs.end())
			continue;
		++compared;
		if (r->second != c.second && differ++ == 0)
			first = c.first;
	}
	check(differ == 0 && compared >= int(ref.endFrame - ref.saveFrame) - 1,
		fmt("%s: the logic CRCs of %d frame(s) to frame %u are the uninterrupted game's (%d differ%s)", what.c_str(), compared, ref.endFrame, differ,
			differ ? fmt(", the first at frame %u", first).c_str() : ""));
	return differ == 0;
}

/// The first frames of a game compared with its restart: before the test's
/// orders and the script's.
const UnsignedInt kStartFrames = 55;

/// What a load does not keep, in the original game either (docs/handoff.md,
/// batch 48): the selection, the camera's zoom and pitch; and which of its
/// four pictures an explosion after the save draws its scorch mark with (the
/// client's random numbers; the saved marks are compared in checkLoaded).
const std::vector<std::string> kNotKept = { "selection", "camera zoom", kSystem, kScorchTypes };	// (the eye is compared: the test sets the height)

/// Waits for a save's game to run: false with the message when the load was
/// refused instead (the error box over the main menu).
bool loadedOrRefused(const std::string &what)
{
	const auto in = [] { return playing() && !TheGameLogic->isLoadingSave(); };
	framesUntilSeconds([&] { return (in() && !s_load.awaited) || messageBoxShown(); }, 600.0);
	endAwaitedLoad();
	if (!in() && messageBoxShown())
		note(fmt("%s: refused: \"%s\"", what.c_str(), utf8(GadgetStaticTextGetText(windowNamed("MessageBox.wnd:StaticTextMessage"))).c_str()));
	return in();
}

/// After a load: the game as it was when saved, then its frames.
void checkLoaded(const Reference &ref, const std::string &what)
{
	const bool in = loadedOrRefused(what);
	check(in, fmt("%s: the game is loaded (game mode %d, shell %d)", what.c_str(), int(TheGameLogic->getGameMode()), int(TheShell->isShellActive())));
	if (!in)
		return;
	check(!TheGameLogic->isGamePaused(), what + ": the loaded game runs (not paused)");
	check(TheInGameUI->getInputEnabled() != FALSE, what + ": the player's input is enabled");
	check(TheMouse->getVisibility() != FALSE, what + ": the mouse is shown");
	check(s_load.frame == ref.saveFrame && !s_load.state.empty(), fmt("%s: at logic frame %u (saved at %u)", what.c_str(), s_load.frame, ref.saveFrame));
	// The particle systems of the save, each of them: taken at the end of the
	// update that loaded, before a logic frame (AwaitedLoad), so nothing has
	// added or updated one since.
	if (ref.atSave.empty())
		return;	// (saved by another process)
	const State &now = s_load.state;
	int systems = 0, differ = 0;
	for (const State *a : { &ref.atSave, &now })
	{
		const State &b = a == &now ? ref.atSave : now;
		for (const auto &e : *a)
		{
			if (e.first.compare(0, kSystem.size(), kSystem) != 0)
				continue;
			const auto there = b.find(e.first);
			const int n = std::atoi(e.second.c_str()), m = there == b.end() ? 0 : std::atoi(there->second.c_str());
			systems += a == &ref.atSave ? n : 0;
			if (n <= m)
				continue;
			differ += n - m;
			note(fmt("   %s%s: %d, %s %d", a == &now ? "loaded " : "saved ", e.first.c_str(), n, a == &now ? "saved" : "loaded", m));
		}
	}
	check(differ == 0, fmt("%s: the %d particle system(s) of the save (%d differ)", what.c_str(), systems, differ));
	const auto marks = [](const State &s) { return s.at(kScorches) + ";" + s.at(kScorchTypes); };
	check(marks(now) == marks(ref.atSave), fmt("%s: the scorch marks of the save (%d: %s)", what.c_str(), std::atoi(now.at(kScorches).c_str()), marks(now).c_str()));
}

void comparePlay(const Reference &ref, const std::string &what, const std::string &pictureName)
{
	std::map<UnsignedInt, UnsignedInt> crcs;
	State state;
	std::vector<uint8_t> rgba;
	s_crcs = &crcs;
	pictureAt(ref.pictureFrame, pictureName, state, rgba, ref.height);
	compareStates(ref.atPicture, state, kNotKept, what + fmt(": at frame %u", ref.pictureFrame));
	double worst = 0;
	std::string at;
	const double mean = pictureDistance(ref.picture, rgba, worst, at);
	check(mean < 4.0 && worst < 40.0, fmt("%s: the picture at frame %u is the uninterrupted game's (mean difference %.2f, the worst %.1f in %s)", what.c_str(),
		ref.pictureFrame, mean, worst, at.c_str()));
	playUntil(ref.endFrame);
	s_crcs = nullptr;
	compareCrcs(ref, crcs, what);
}

/// A unit of the local player's to click: a dozer, or (a campaign mission
/// without one) a vehicle or a soldier.
Object *ownUnit()
{
	Object *unit = nullptr;
	int best = 0;
	for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
	{
		if (o->getControllingPlayer() != localPlayer() || o->isEffectivelyDead() || !o->getDrawable() || !o->isSelectable() || !o->isMobile() ||
			o->isContained() || o->isKindOf(KINDOF_AIRCRAFT))
			continue;
		const int worth = o->isKindOf(KINDOF_DOZER) ? 3 : o->isKindOf(KINDOF_VEHICLE) ? 2 : o->isKindOf(KINDOF_INFANTRY) ? 1 : 0;
		if (worth > best)
			unit = o, best = worth;
	}
	return unit;
}

/// Where UNIT is on the screen now.
ICoord2D onScreen(const Object *unit)
{
	Coord3D p = *unit->getPosition();
	p.z += unit->getGeometryInfo().getMaxHeightAbovePosition() * 0.5f;
	ICoord2D s = { 0, 0 };
	TheTacticalView->worldToScreen(&p, &s);
	return s;
}

/// The unit ID clicked where it is at the click (it may be on its way
/// somewhere: again, if it left the place while the click was on its own).
/// AT: the last place clicked.
bool clickUnit(ObjectID id, ICoord2D &at)
{
	for (int i = 0; i < 5; ++i)
	{
		Object *unit = TheGameLogic->findObjectByID(id);
		if (!unit || !unit->getDrawable())
			return false;
		if (unit->getDrawable()->isSelected())
			return true;
		if (i > 0)
			frames(5);	// (a place nearer to the middle: the view moves there as it is drawn)
		TheTacticalView->lookAt(unit->getPosition());
		frames(2);
		// (clickAt's pause between two clicks at one place, before it looks.)
		pauseAfterClick();
		at = onScreen(unit);
		clickAt(at.x, at.y);
	}
	const Object *unit = TheGameLogic->findObjectByID(id);
	return unit && unit->getDrawable() && unit->getDrawable()->isSelected();
}

/// The loaded game takes orders: a click selects a unit, another moves it.
void checkPlayable(const std::string &what)
{
	Object *unit = ownUnit();
	if (!unit)
	{
		check(false, what + ": the local player has a unit to select");
		return;
	}
	const ObjectID id = unit->getID();
	TheTacticalView->lookAt(unit->getPosition());
	frames(2);
	tapKey(SDL_SCANCODE_ESCAPE);
	const bool menu = framesUntilSeconds([] { return shownNamed("QuitMenu.wnd:ButtonReturn") && settled(); }, 120.0);
	check(menu, what + ": ESC shows the in-game menu again");
	if (menu)
		returnToGame();
	settleDisplay();
	ICoord2D s = { 0, 0 };
	const bool selected = clickUnit(id, s);
	unit = TheGameLogic->findObjectByID(id);
	check(selected, fmt("%s: a click at (%d, %d) selects %s %u (%d selected)", what.c_str(), s.x, s.y, unit ? unit->getTemplate()->getName().str() : "none",
		unsigned(id), int(TheInGameUI->getSelectCount())));
	if (!selected)
		return;
	// (A spot can be a building, the shroud or a cliff: the next one then.)
	double moved = 0;
	const int w = TheDisplay->getWidth(), h = TheDisplay->getHeight();
	const int spots[][2] = { { s.x > w / 2 ? s.x - 150 : s.x + 150, s.y }, { w / 4, h / 4 }, { w * 3 / 4, h / 4 }, { w / 2, h / 2 }, { w / 4, h / 2 }, { w * 3 / 4, h / 2 } };
	for (const auto &spot : spots)
	{
		unit = TheGameLogic->findObjectByID(id);
		if (!unit || moved > 15.0)
			break;
		if (!unit->getDrawable()->isSelected())	// (the spot was another of the player's: that one is now)
		{
			ICoord2D at = { 0, 0 };
			clickUnit(id, at);
			unit = TheGameLogic->findObjectByID(id);
			if (!unit)
				break;
		}
		const Coord3D from = *unit->getPosition();
		clickAt(spot[0], spot[1]);
		playUntil(TheGameLogic->getFrame() + 90, 120.0);
		unit = TheGameLogic->findObjectByID(id);
		moved = unit ? std::hypot(double(unit->getPosition()->x - from.x), double(unit->getPosition()->y - from.y)) : 0;
		note(fmt("   ordered to (%d, %d): moved %.1f", spot[0], spot[1], moved));
	}
	check(moved > 15.0, fmt("%s: a click on the ground moves it (%.1f world units in 90 frames)", what.c_str(), moved));
}

void writeCrcs(const Reference &ref)
{
	const std::string run = envString("RTS_HEADLESS_RUN_DIR");
	std::ofstream out(fs::path(run.empty() ? "." : run) / "w3d_saveload_crc.txt");
	out << "save " << ref.saveFrame << " end " << ref.endFrame << "\n";
	for (const auto &c : ref.start)
		out << c.first << " " << c.second << "\n";
	for (const auto &c : ref.crcs)
		out << c.first << " " << c.second << "\n";
}

/// RESTART of a loaded game (the map is the one in the save, the seed the
/// save's): the first game's first frames again.
void checkRestart(const Reference &ref, const std::string &what)
{
	tapKey(SDL_SCANCODE_ESCAPE);
	if (!clickNamed("QuitMenu.wnd:ButtonRestart") || !clickNamed("MessageBox.wnd:ButtonYes"))
		return;
	++s_left;
	std::map<UnsignedInt, UnsignedInt> crcs;
	s_crcs = &crcs;
	s_scriptNext = s_script.size();
	const bool again = framesUntilSeconds([] { return playing() && TheGameLogic->getFrame() < 1000 && TheGameLogic->getFrame() > 0 && !TheInGameUI->isQuitMenuVisible(); }, 600.0);
	check(again, fmt("%s: RESTART starts the game again (map %s, at frame %u)", what.c_str(), TheGlobalData->m_mapName.str(), TheGameLogic->getFrame()));
	if (again)
		playUntil(kStartFrames);
	s_crcs = nullptr;
	int compared = 0, differ = 0;
	for (const auto &c : crcs)
	{
		const auto r = ref.start.find(c.first);
		if (r != ref.start.end() && c.first < kStartFrames)
			++compared, differ += r->second != c.second;
	}
	check(compared > int(kStartFrames) / 2 && differ == 0, fmt("%s: restarted, the logic CRCs of %d frame(s) are the first game's (%d differ)", what.c_str(), compared, differ));
}

/// The time and the date of a row: the locale's of the environment (LC_ALL,
/// LC_TIME, LANG), as Windows shows its user's: what wcsftime says there (the
/// hours in the locale's 12 or 24 hour form), checked against the save's own.
void checkRowDates()
{
	locale_t locale = newlocale(LC_TIME_MASK | LC_CTYPE_MASK, "", locale_t(0));
	const bool own = locale != locale_t(0);
	if (!own)
		locale = newlocale(LC_TIME_MASK | LC_CTYPE_MASK, "C", locale_t(0));
	const bool twelve = own && *nl_langinfo_l(AM_STR, locale) && std::strchr(nl_langinfo_l(T_FMT, locale), 'r') != nullptr
		? true : own && std::strstr(nl_langinfo_l(T_FMT, locale), "%I") != nullptr;
	int wrong = 0, dated = 0;
	std::string example;
	for (const Row &r : rows())
	{
		if (!r.info)
			continue;
		const SaveDate &d = r.info->saveGameInfo.date;
		struct tm t = {};
		t.tm_year = d.year - 1900, t.tm_mon = d.month - 1, t.tm_mday = d.day, t.tm_wday = d.dayOfWeek, t.tm_hour = d.hour, t.tm_min = d.minute;
		wchar_t date[256] = {}, time[256] = {};
		wcsftime_l(date, 256, L"%x", &t, locale);
		wcsftime_l(time, 256, twelve ? L"%I:%M %p" : L"%H:%M", &t, locale);
		const std::string wantedDate = utf8(UnicodeString(date));
		std::string wantedTime = utf8(UnicodeString(time));
		if (twelve && wantedTime[0] == '0')
			wantedTime.erase(0, 1);
		++dated;
		if (r.date != wantedDate || r.time != wantedTime)
			++wrong, example = fmt(" (\"%s\" \"%s\", not \"%s\" \"%s\")", r.time.c_str(), r.date.c_str(), wantedTime.c_str(), wantedDate.c_str());
		else
			example = " (" + r.time + ", " + r.date + ")";
	}
	freelocale(locale);
	const char *all = std::getenv("LC_ALL");
	check(dated > 0 && wrong == 0, fmt("the saves' times and dates are in the user's locale (LC_ALL %s, %s): %d of %d%s", all ? all : "unset",
		own ? "installed" : "not installed", dated - wrong, dated, example.c_str()));
}

/// The rows' order: the newest first, as the files' dates say.
void checkRowOrder()
{
	const std::vector<Row> list = rows();
	const AvailableGameInfo *last = nullptr;
	bool ordered = true;
	for (const Row &r : list)
	{
		if (last && r.info)
		{
			SaveDate a = last->saveGameInfo.date, b = r.info->saveGameInfo.date;
			ordered = ordered && !b.isNewerThan(&a);
		}
		last = r.info ? r.info : last;
	}
	check(ordered, "the newest save is first in the list");
}

/// In the running game: a save overwritten (declined, then confirmed), a
/// second save, its deletion (declined, then confirmed), the list after each;
/// FILE's contents as they were in the end.
void checkListActions(const std::string &file)
{
	const fs::path path = saveDirectory() / file;
	const std::string original = readFile(path);
	const auto closed = [](const char *window) { return framesUntilSeconds([&] { return !shownNamed(leaf(window)); }, 30.0); };
	if (!openSaveMenu() || !clickRow(rowOf(file)) || !clickNamed(leaf("ButtonSave")))
		return;
	const bool asks = framesUntilSeconds([] { return shownNamed(leaf("OverwriteConfirmParent")); }, 30.0);
	check(asks, "SAVE on a save asks whether to overwrite it");
	picture("saves_overwrite");
	if (!asks || !clickNamed(leaf("ButtonOverwriteCancel")))
		return;
	check(closed("OverwriteConfirmParent") && readFile(path) == original, "declined: the save is as it was");
	if (!clickRow(rowOf(file)) || !clickNamed(leaf("ButtonSave")) || !clickNamed(leaf("ButtonOverwriteConfirm")))
		return;
	check(closed("ListboxGames"), "confirmed: the saves close");
	const std::string newer = readFile(path);
	check(newer != original && newer.size() > 100000 && saveFiles("sav").size() == 1, fmt("the save is written again, under its name (%zu bytes, then %zu; the files: %s)",
		original.size(), newer.size(), listed(saveFiles("sav")).c_str()));
	// A second save, under the description offered.
	if (!clickNamed("QuitMenu.wnd:ButtonSaveLoad") || !framesUntilSeconds([] { return shownNamed(leaf("ListboxGames")); }, 30.0))
		return;
	check(rows().size() == 2 && rows()[1].description == kDescription, "the overwritten save keeps its description");
	const std::string second = saveNew("");
	check(!second.empty() && second != file, "another save: " + second);
	if (!clickNamed("QuitMenu.wnd:ButtonSaveLoad") || !framesUntilSeconds([] { return shownNamed(leaf("ListboxGames")); }, 30.0))
		return;
	sayRows();
	checkRowOrder();
	checkRowDates();
	check(rows().size() == 3 && rowOf(second) == 1, "the list holds both, the newer one first");
	if (!clickRow(rowOf(second)) || !clickNamed(leaf("ButtonDelete")))
		return;
	const bool sure = framesUntilSeconds([] { return shownNamed(leaf("DeleteConfirmParent")); }, 30.0);
	check(sure, "DELETE asks for a confirmation");
	picture("saves_delete");
	if (!sure || !clickNamed(leaf("ButtonDeleteCancel")))
		return;
	check(closed("DeleteConfirmParent") && saveFiles("sav").size() == 2, "declined: the files are as they were");
	if (!clickRow(rowOf(second)) || !clickNamed(leaf("ButtonDelete")) || !clickNamed(leaf("ButtonDeleteConfirm")))
		return;
	check(closed("DeleteConfirmParent") && saveFiles("sav") == std::vector<std::string>(1, file) && rows().size() == 2 && rowOf(second) < 0,
		"confirmed: the file and its row are gone (" + listed(saveFiles("sav")) + ")");
	if (clickNamed(leaf("ButtonBack")))
		returnToGame();
	// The first save again, for the loads that follow.
	std::ofstream(path, std::ios::binary) << original;
}

/// The box with the engine's error: its OK clicked. Whether it was shown.
bool dismissErrorBox(const std::string &what)
{
	const bool box = framesUntilSeconds([] { return messageBoxShown() && settled(); }, 60.0);
	std::string text;
	if (box)
		if (GameWindow *w = windowNamed("MessageBox.wnd:StaticTextMessage"))
			text = utf8(GadgetStaticTextGetText(w));
	check(box, what + ": an error box is shown: \"" + text + "\"");
	if (box)
		clickNamed("MessageBox.wnd:ButtonOk");
	return box && framesUntilSeconds([] { return !messageBoxShown(); }, 30.0);
}

/// The row of a mission's own save (SAVE_FILE_TYPE_MISSION), -1: none.
Int missionRow()
{
	const std::vector<Row> list = rows();
	for (size_t i = 0; i < list.size(); ++i)
		if (list[i].info && list[i].info->saveGameInfo.saveFileType == SAVE_FILE_TYPE_MISSION)
			return Int(i);
	return -1;
}

/// MAP starts as a campaign's mission: its first frames' CRCs are CRCS
/// (RECORD: they become CRCS).
void checkMissionStart(const std::string &map, std::map<UnsignedInt, UnsignedInt> &crcs, const std::string &what, bool record = false)
{
	std::map<UnsignedInt, UnsignedInt> seen;
	s_crcs = &seen;
	const auto started = [] { return playing() && TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER && TheGameLogic->getFrame() > 0 &&
		TheGameLogic->getFrame() < 1000 && !shownNamed("ScoreScreen.wnd:ButtonContinue"); };
	framesUntilSeconds([&] { return started() || messageBoxShown(); }, 900.0);
	const bool in = started();
	check(in && map == TheGlobalData->m_mapName.str(), fmt("%s: the mission starts (%s at frame %u)", what.c_str(), TheGlobalData->m_mapName.str(),
		TheGameLogic->getFrame()));
	if (!in)
	{
		s_crcs = nullptr;
		return;
	}
	playUntil(100);
	s_crcs = nullptr;
	picture(record ? "campaign_next" : "campaign_next_loaded");
	if (record)
	{
		crcs = seen;
		check(crcs.size() > 50, fmt("%s: %zu logic CRCs", what.c_str(), crcs.size()));
		return;
	}
	int compared = 0, differ = 0;
	for (const auto &c : seen)
	{
		const auto r = crcs.find(c.first);
		if (r != crcs.end())
			++compared, differ += r->second != c.second;
	}
	check(compared > 50 && differ == 0, fmt("%s: the logic CRCs of %d frame(s) are the mission's as it started after the score screen (%d differ)", what.c_str(),
		compared, differ));
}

/// Ends the process with a failure when it is not gone after SECONDS: for a
/// step that could draw for ever within one GameEngine::update.
class Watchdog
{
public:
	Watchdog(const std::string &what, double seconds)
		: m_thread([this, what, seconds] {
			std::unique_lock<std::mutex> lock(m_mutex);
			if (m_wake.wait_for(lock, std::chrono::duration<double>(seconds * testTimeScale()), [this] { return m_over; }))
				return;
			std::printf("saves: FAIL %s: the engine does not come back from an update\n", what.c_str());
			std::fflush(stdout);
			std::_Exit(1);
		}) {}
	~Watchdog()
	{
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_over = true;
		}
		m_wake.notify_one();
		m_thread.join();
	}
private:
	std::mutex m_mutex;
	std::condition_variable m_wake;
	bool m_over = false;
	std::thread m_thread;
};

/// The game paused and going on, by PAUSE, then by RESUME: the logic stops and
/// moves again.
void pauseAndResume(const std::string &what, const std::function<void()> &pause, const std::function<void()> &resume)
{
	const Watchdog dog(what, 600.0);
	pause();
	frames(5);
	const UnsignedInt at = TheGameLogic->getFrame();
	frames(10);
	check(TheGameLogic->isGamePaused() && TheGameLogic->getFrame() == at, fmt("%s: paused at frame %u", what.c_str(), at));
	resume();
	const bool on = framesUntilSeconds([&] { return TheGameLogic->getFrame() >= at + 10; }, 300.0);
	check(on && !TheGameLogic->isGamePaused(), fmt("%s: the game goes on (frame %u, then %u)", what.c_str(), at, TheGameLogic->getFrame()));
}

/// The pause key (SHIFT + P, the retail CommandMap.ini's).
void pauseByKey(const std::string &what)
{
	const auto key = [] {
		pushKey(SDL_SCANCODE_LSHIFT, true);
		frames(2);
		tapKey(SDL_SCANCODE_P);
		pushKey(SDL_SCANCODE_LSHIFT, false);
		frames(2);
	};
	pauseAndResume(what, key, key);
}

/// A mission's intro paused while its script moves the camera: by the in-game
/// menu, as a player can (the pause key is dead while the input is), and by the
/// call a pause makes, between two updates: the display drew for ever then
/// (batch 48b, w3ddisplay-halted-loop: the camera's step is 0 until the next
/// update, and the draw waited for its movement's end).
void checkPausedIntro(const std::string &what)
{
	{
		const FastForward fast;
		framesUntilSeconds([] { return !TheTacticalView->isCameraMovementFinished() || TheGameLogic->getFrame() >= 2000; }, 600.0);
	}
	check(!TheGameLogic->isGamePaused() && !TheTacticalView->isCameraMovementFinished(), fmt("%s: its script moves the camera at frame %u", what.c_str(),
		TheGameLogic->getFrame()));
	pauseAndResume(what + ", the in-game menu", [] { tapKey(SDL_SCANCODE_ESCAPE); }, [] { returnToGame(); });
	pauseAndResume(what + ", between two updates", [] { TheGameLogic->setGamePaused(TRUE, FALSE, FALSE); }, [] { TheGameLogic->setGamePaused(FALSE, FALSE, FALSE); });
}

/// What the first missions' maps and scripts (retail data) raise in assertion
/// builds, whether a save is loaded or not.
void allowCampaignAssertions()
{
	// (CameraRadioChatter's is in kRetailAssertions already.)
	allowAssertion("No player restrictions specified for '", 100);	// (an AudioEvents.ini entry without Type)
	alsoAllowAssertion("Requested add of 'CameraRadioChatter' multiple times", 100);	// (a script's)
	alsoAllowAssertion("WARNING: Script doCommandButton for button", 100);	// (MD_USA01's)
	alsoAllowAssertion("not found in setMuzzleFlashHidden()", 100);	// (models without the muzzle flash their INI names)
	alsoAllowAssertion("Turret Machine is less sleepy than turret", 100);	// (the game's turrets: at the same frames after a load)
	alsoAllowAssertion("Could not find texture PMTmbWeed03.tga", 100);	// (MD_USA02's; the data has none)
}

/// A full disk while it lasts, as a limit on a file's size: a write beyond
/// LIMIT bytes of a file fails (EFBIG for ENOSPC). The log is a file too: it
/// is not written meanwhile.
struct FullDisk
{
	explicit FullDisk(size_t limit)
	{
		getrlimit(RLIMIT_FSIZE, &m_old);
		m_handler = std::signal(SIGXFSZ, SIG_IGN);
		std::fflush(stdout);
		m_out = dup(1);
		const int null = open("/dev/null", O_WRONLY);
		dup2(null, 1);
		close(null);
		struct rlimit small = m_old;
		small.rlim_cur = rlim_t(limit);
		setrlimit(RLIMIT_FSIZE, &small);
	}
	~FullDisk()
	{
		setrlimit(RLIMIT_FSIZE, &m_old);
		std::fflush(stdout);
		dup2(m_out, 1);
		close(m_out);
		std::signal(SIGXFSZ, m_handler);
	}
	struct rlimit m_old = {};
	void (*m_handler)(int) = SIG_DFL;
	int m_out = -1;
};

/// The user's maps: their cache is written into the Maps folder and the next
/// start reads it there. Until batch 48b it was a file named
/// "Maps\\MapCache.ini" beside the folder (which goes now), and every start
/// read every map again. Batch 48c: the cache is replaced whole or not at all,
/// a map changed without a change of its size is read again, and one with a
/// name tag keeps its name (Generals' cache does not hold the tag).
void checkUserMaps()
{
	const fs::path user = saveDirectory().parent_path(), maps = user / "Maps", cache = maps / "MapCache.ini", misnamed = user / "Maps\\MapCache.ini";
	std::error_code ec;
	// A map of the game's as the user's own, three times: without a name tag
	// (its key renamed, in a copy that is not compressed), with one, and with
	// one that no string file has.
	const char *const source = "Maps\\Alpine Assault\\Alpine Assault.map";
	std::string bytes;
	if (File *file = TheFileSystem->openFile(source, File::READ | File::BINARY))
	{
		bytes.resize(size_t(file->size()));
		if (file->read(bytes.data(), Int(bytes.size())) != Int(bytes.size()))
			bytes.clear();
		file->close();
	}
	check(!bytes.empty(), fmt("%s: %zu bytes", source, bytes.size()));
	std::string plain = bytes;
	if (!bytes.empty() && CompressionManager::isDataCompressed(bytes.data(), Int(bytes.size())))
	{
		plain.resize(size_t(CompressionManager::getUncompressedSize(bytes.data(), Int(bytes.size()))));
		check(CompressionManager::decompressData(bytes.data(), Int(bytes.size()), plain.data(), Int(plain.size())) == Int(plain.size()),
			fmt("... %zu bytes uncompressed", plain.size()));
	}
	const auto swapped = [&](const std::string &text, const char *from, const char *to) {
		std::string out = text;
		size_t at = out.find(from), found = 0;
		for (; at != std::string::npos; at = out.find(from, at + std::strlen(to)), ++found)
			out.replace(at, std::strlen(to), to);
		check(found > 0, fmt("the map has \"%s\" (%zu times)", from, found));
		return out;
	};
	struct UserMap { const char *name; std::string bytes; bool tag; } own[] = {
		{ "Native Test", swapped(plain, "mapName", "mapNone"), false },
		{ "Gel\xc3\xa4nde", bytes, true },
		{ "Own Name", swapped(plain, "MAP:", "MAQ:"), true },
	};
	const auto put = [&](const UserMap &map) {
		fs::create_directories(maps / map.name, ec);
		std::ofstream(maps / map.name / (std::string(map.name) + ".map"), std::ios::binary) << map.bytes;
	};
	for (const UserMap &map : own)
		put(map);
	// What an earlier build left: the cache under the wrong name. At the first
	// start below it is a link to a file that begins so: neither goes.
	const fs::path linked = user / "linked.txt";
	std::ofstream(linked) << "; FILE: the user's\n";
	fs::create_symlink("linked.txt", misnamed, ec);
	const auto text = [&] {
		std::ifstream in(cache, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), {});
	};
	const auto parts = [&] {
		size_t n = 0;
		for (const auto &entry : fs::directory_iterator(maps, ec))
			n += entry.path().filename().string().find(".part") != std::string::npos;
		return n;
	};
	const auto key = [&](const char *name) {
		AsciiString path = TheMapCache->getUserMapDir();
		path.concat((std::string("\\") + name + "\\" + name + ".map").c_str());
		path.toLower();
		return path;
	};
	// A start: a new MapCache (the engine's is left alone) that reads the cache
	// and the maps. What it knows of each map of the user's.
	struct Known { bool there = false; int players = 0; UnsignedInt size = 0, crc = 0; UnicodeString shown; };
	MapCache *const engines = TheMapCache;
	const auto start = [&] {
		MapCache one;
		TheMapCache = &one;
		one.updateCache();
		std::vector<Known> out;
		for (const UserMap &map : own)
		{
			Known k;
			if (const MapMetaData *md = one.findMap(key(map.name)))
			{
				k.there = !md->m_isOfficial;
				k.players = md->m_numPlayers;
				k.size = md->m_filesize;
				k.crc = md->m_CRC;
				k.shown = md->m_displayName;
			}
			out.push_back(k);
		}
		TheMapCache = engines;
		return out;
	};
	{
		const FullDisk full(1000);
		start();
	}
	check(!fs::exists(cache) && parts() == 0, "a cache the disk has no room for is not left cut short");
	check(fs::is_symlink(misnamed) && fs::exists(linked), "a link of the misnamed cache's name stays");
	fs::remove(misnamed, ec);
	fs::remove(linked, ec);
	std::ofstream(misnamed) << "; FILE: " << misnamed.string() << " ///\n";

	const std::vector<Known> first = start();
	for (size_t i = 0; i < first.size(); ++i)
		check(first[i].there && first[i].players == 2 && first[i].size == own[i].bytes.size() && first[i].crc > 1,
			fmt("the first start: the user's map \"%s\" is known (%d players, shown as \"%s\")", own[i].name, first[i].players, utf8(first[i].shown).c_str()));
	const std::string written = text();
	check(written.find("MapCache ") != std::string::npos && parts() == 0, fmt("the cache is written into the Maps folder (%zu bytes)", written.size()));
	check(!fs::exists(misnamed), "the cache an earlier build wrote under the wrong name is gone");
	{
		// Marked, so that a cache written again shows; and the cache alone says
		// that each map's CRC is 1: a map read again has its own.
		std::string marked;
		std::istringstream in(written);
		for (std::string line; std::getline(in, line);)
			marked += (line.find("  fileCRC = ") == 0 ? std::string("  fileCRC = 1") : line) + "\n";
		marked += "; not written again\n";
		// (Through the engine's file system, which else remembers from the
		// first start that there was no such file: a new process does not.)
		AsciiString path = engines->getUserMapDir();
		path.concat("\\MapCache.ini");
		if (File *file = TheFileSystem->openFile(path.str(), File::WRITE | File::CREATE | File::TRUNCATE | File::BINARY))
		{
			file->write(marked.data(), Int(marked.size()));
			file->close();
		}
		const std::vector<Known> second = start();
#if RTS_GENERALS
		const bool tags = false;	// (its cache holds no tags: a map with one is read for its name, at every start)
#else
		const bool tags = true;
#endif
		for (size_t i = 0; i < second.size(); ++i)
		{
			const bool cached = !own[i].tag || tags;
			check(second[i].crc == (cached ? 1 : first[i].crc), fmt("the next start %s \"%s\" (CRC %08X)", cached ? "takes from the cache" : "reads", own[i].name, second[i].crc));
			check(second[i].shown.compare(first[i].shown) == 0, fmt("... and shows it as \"%s\"", utf8(second[i].shown).c_str()));
		}
		if (tags)
			check(text() == marked, "and leaves the cache as it is");
	}
	{
		// The first map changed, its size the same: a start position gone. On a
		// full disk the cache that is there stays as it is, whole.
		own[0].bytes = swapped(own[0].bytes, "Player_2_Start", "Player_9_Start");
		put(own[0]);
		const fs::path map = maps / own[0].name / (std::string(own[0].name) + ".map");
		fs::last_write_time(map, fs::last_write_time(map, ec) + std::chrono::seconds(10), ec);
		const std::string before = text();
		std::vector<Known> third;
		{
			const FullDisk full(1000);
			third = start();
		}
		check(third[0].players == 1 && third[0].crc > 1 && third[0].crc != first[0].crc, fmt("a map changed without a change of its size is read again (%d player(s), CRC %08X)",
			third[0].players, third[0].crc));
		check(text() == before && parts() == 0, "on a full disk the cache that is there stays whole");
		start();
		check(text().find("numPlayers = 1") != std::string::npos && parts() == 0, "with room it is replaced");
	}
	fs::remove_all(maps, ec);
}

/// A fresh process, the Save folder RTS_W3D_SAVES names: the main menu's
/// list, files that are no saves, a load, the reference's CRCs.
int checkMenuKind()
{
	// The damaged files' (each opened twice: the list, and the click on its
	// row or the list made again), in assertion builds.
	allowCampaignAssertions();
	alsoAllowAssertion("' not found", 8);	// (no permission, a folder)
	alsoAllowAssertion("XferLoad - Error reading from file", 24);
	alsoAllowAssertion("Warning: Xfer file '", 24);
	alsoAllowAssertion("Error loading block 'CHUNK_", 2);
	// A save this user may not read: not listed.
	std::error_code ec;
	if (geteuid() == 0)
		fs::remove(saveDirectory() / "locked.sav", ec);
	else
		fs::permissions(saveDirectory() / "locked.sav", fs::perms::none, ec);
	if (!mainMenu())
		return s_failures;
	if (!openLoadGame())
		return s_failures;
	sayRows();
	picture("saves_main_list");
	checkRowOrder();
	checkRowDates();
	std::vector<std::string> names;
	for (const Row &r : rows())
		names.push_back(r.file);
	std::sort(names.begin(), names.end());
	const std::string expected = envString("RTS_W3D_SAVELOAD_LIST");
	check(listed(names) == expected, fmt("the list holds the saves (%s), not the files that are none (%s; the folder: %s)", expected.c_str(),
		listed(names).c_str(), listed(saveFiles()).c_str()));
	// A save cut off after its header: refused with a message, the main menu
	// afterwards, and the next load works.
	// (cutmap.sav: in the middle of its map, as that is written to the folder.)
	for (const std::string cut : { "cut.sav", "cutmap.sav" })
	{
		if (rowOf(cut) < 0)
			continue;
		const std::string what = "a save cut off (" + cut + ")";
		const std::vector<std::string> open = openFiles();
		if (!loadRow(rowOf(cut)))
			return s_failures;
		framesUntilSeconds([] { return messageBoxShown(); }, 300.0);
		frames(20);
		picture("saves_" + fs::path(cut).stem().string());
		dismissErrorBox(what);
		check(!TheGameLogic->isInGame() || TheGameLogic->isInShellGame(), what + ": no game runs");
		const bool list = framesUntilSeconds([] { return shownNamed(leaf("ListboxGames")) && settled(); }, 60.0);
		frames(10);
		check(list && rows().size() == names.size(), fmt("%s: the list of saves again (%zu)", what.c_str(), rows().size()));
		picture("saves_after_" + fs::path(cut).stem().string());
		if (!list)
			return s_failures;
		checkOpenFiles(open, what);
	}
	// The reference written by the process that saved.
	Reference ref;
	{
		std::ifstream in(saveDirectory() / "reference.crc");
		std::string word;
		in >> word >> ref.saveFrame >> word >> ref.endFrame;
		UnsignedInt frame = 0, crc = 0;
		while (in >> frame >> crc)
			(frame < kStartFrames ? ref.start : ref.crcs)[frame] = crc;
		check(ref.crcs.size() > 10, fmt("the reference CRCs of %zu frame(s)", ref.crcs.size()));
	}
	const Int row = rowOf("skirmish.sav");
	check(row >= 0 && rows()[size_t(row)].description == kDescription, "the list has the save under its description");
	if (row < 0 || !loadRow(row))
		return s_failures;
	checkLoaded(ref, "loaded in a new process");
	std::map<UnsignedInt, UnsignedInt> crcs;
	s_crcs = &crcs;
	State state;
	std::vector<uint8_t> rgba;
	pictureAt(ref.saveFrame + 60, "saves_loaded_fresh", state, rgba);
	playUntil(ref.endFrame);
	s_crcs = nullptr;
	compareCrcs(ref, crcs, "loaded in a new process");
	checkPlayable("loaded in a new process");
	checkRestart(ref, "loaded in a new process");
	if (!leaveGame())
		return s_failures;
	// The campaign kind's saves: the one within the first mission, then the
	// one the game made for the second, whose mission starts as it did there.
	if (fs::exists(saveDirectory() / "mission.crc"))
	{
		if (!openLoadGame() || !loadRow(rowOf("campaign.sav")))
			return s_failures;
		const bool loaded = loadedOrRefused("the save within the first mission");
		check(loaded && TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER && TheCampaignManager->getCurrentMissionNumber() == 0,
			fmt("the save within the first mission loaded in a new process (mission %d, %s)", TheCampaignManager->getCurrentMissionNumber() + 1, TheGlobalData->m_mapName.str()));
		checkPlayable("the save within the first mission loaded in a new process");
		if (!leaveGame())
			return s_failures;
		std::map<UnsignedInt, UnsignedInt> mission;
		std::string map;
		std::ifstream in(saveDirectory() / "mission.crc");
		std::getline(in, map);
		UnsignedInt frame = 0, crc = 0;
		while (in >> frame >> crc)
			mission[frame] = crc;
		if (!openLoadGame())
			return s_failures;
		const Int at = missionRow();
		check(at >= 0, "the list has the mission's save");
		if (at < 0 || !loadRow(at))
			return s_failures;
		checkMissionStart(map, mission, "the mission's save loaded in a new process");
		if (!leaveGame())
			return s_failures;
	}
	exitEngine();
	return s_failures;
}

/// Saves that cannot be written: each reported, the save that was there
/// untouched, the game going on.
int checkErrorsKind()
{
	if (!mainMenu() || !startSkirmish())
		return s_failures;
	playUntil(60);
	if (!openSaveMenu())
		return s_failures;
	const std::string file = saveNew("good");
	const fs::path path = saveDirectory() / file;
	const std::string good = readFile(path);
	check(good.size() > 100000, fmt("a good save of %zu bytes", good.size()));
	// What the engine asserts on in assertion builds for each failure below:
	// a file that cannot be opened (new or old save, read-only save, the
	// folder's place), a write that failed and the block it was in, the map
	// of a load that has nowhere to go.
	allowAssertion("' not found", 4);
	alsoAllowAssertion("XferSave - Error writing to file", 8);
	alsoAllowAssertion("Error saving block 'CHUNK_", 8);
	alsoAllowAssertion("XferSave::~XferSave - m_blockStack was not", 8);
	alsoAllowAssertion("extractAndSaveMap - Unable to open file", 1);
	alsoAllowAssertion("extractAndSaveMap - Error writing to file", 1);
	alsoAllowAssertion("Error loading block 'CHUNK_GameStateMap'", 2);
	const auto popup = [] {
		return clickNamed("QuitMenu.wnd:ButtonSaveLoad") && framesUntilSeconds([] { return shownNamed(leaf("ListboxGames")); }, 30.0);
	};
	const auto overwrite = [&] {
		return popup() && clickRow(rowOf(file)) && clickNamed(leaf("ButtonSave")) && framesUntilSeconds([] { return shownNamed(leaf("OverwriteConfirmParent")); }, 30.0);
	};
	// The disk full at several points, the buffered last one among them. KEPT:
	// what is in the folder afterwards.
	const fs::path part = path.string() + ".part";
	const auto fullDisk = [&](size_t limit, const std::string &what, const std::vector<std::string> &kept) {
		if (!overwrite())
			return false;
		{
			const FullDisk full(limit);
			clickNamed(leaf("ButtonOverwriteConfirm"));
			framesUntilSeconds([] { return !shownNamed(leaf("ListboxGames")); }, 30.0);
		}
		const std::string now = readFile(path);
		check(now == good, fmt("%s: the save that was there is untouched (%zu bytes now)", what.c_str(), now.size()));
		check(saveFiles() == kept, what + ": nothing else is left in the folder (" + listed(saveFiles()) + ")");
		return dismissErrorBox(what);
	};
	for (const size_t limit : { size_t(0), size_t(65536), good.size() / 2, good.size() - 1 })
	{
		std::string what = fmt("the disk full after %zu bytes", limit);
		std::error_code ec;
		// What may be there where the save is written first (batch 48b): a link
		// to the save itself, which opening emptied. It stays: the game makes
		// no links there, and cannot tell whose it is (batch 48c).
		const bool link = limit == 65536;
		if (link)
			fs::create_symlink(file, part, ec), what += ", a link to the save where it is written";
		if (!fullDisk(limit, what, link ? std::vector<std::string>{ file, part.filename().string() } : std::vector<std::string>{ file }))
			return s_failures;
		if (link)
			fs::remove(part, ec);
	}
	// The same left by others, the disk with room: a folder (it stays, and the
	// save takes another name meanwhile), a file that cannot be written (gone).
	// The save keeps the permissions it had.
	for (const bool folder : { true, false })
	{
		const std::string what = folder ? "a folder where the save is written" : "a read-only file where the save is written";
		std::error_code ec;
		if (folder)
			fs::create_directory(part, ec);
		else
			std::ofstream(part) << "left", fs::permissions(part, fs::perms::owner_read, ec);
		std::ofstream(path, std::ios::binary | std::ios::trunc) << good.substr(0, 100);	// (a short one, to see it replaced)
		fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write, ec);
		if (overwrite())
			clickNamed(leaf("ButtonOverwriteConfirm"));
		framesUntilSeconds([] { return !shownNamed(leaf("ListboxGames")); }, 30.0);
		const std::string now = readFile(path);
		check(now.size() > 100000 && !messageBoxShown(), fmt("%s: the save is written (%zu bytes)", what.c_str(), now.size()));
		check(fs::status(path, ec).permissions() == (fs::perms::owner_read | fs::perms::owner_write), what + ": the save is its user's only, as it was");
		const std::vector<std::string> left = folder ? std::vector<std::string>{ file, part.filename().string() } : std::vector<std::string>{ file };
		check(saveFiles() == left, what + ": the folder holds " + listed(saveFiles()));
		fs::remove(part, ec);
		std::ofstream(path, std::ios::binary | std::ios::trunc) << good;
	}
	// A link that leads nowhere (a disk not mounted) with the name a new save
	// would have, which the list does not show: the save takes the next.
	{
		std::error_code ec;
		const fs::path link = saveDirectory() / "00000001.sav";
		fs::create_symlink("/nowhere/00000001.sav", link, ec);
		const std::string made = popup() ? saveNew("beside a link") : std::string();
		check(made == "00000002.sav" && !messageBoxShown(), "a link to nowhere with the next save's name: the save is " + made);
		if (messageBoxShown())
			dismissErrorBox("a link to nowhere with the next save's name");
		check(fs::is_symlink(link), "a link to nowhere: kept");
		fs::remove(link, ec);
		if (!made.empty())
			fs::remove(saveDirectory() / made, ec);
	}
	const bool root = geteuid() == 0;
	// A folder that cannot be written: a new save and an old one.
	if (!root)
	{
		fs::permissions(saveDirectory(), fs::perms::owner_read | fs::perms::owner_exec);
		if (popup())
			saveNew("new");
		dismissErrorBox("a read-only folder, a new save");
		if (overwrite())
			clickNamed(leaf("ButtonOverwriteConfirm"));
		dismissErrorBox("a read-only folder, an old save");
		fs::permissions(saveDirectory(), fs::perms::owner_all);
		check(readFile(path) == good, "a read-only folder: the save that was there is untouched");
		// A save that cannot be written.
		fs::permissions(path, fs::perms::owner_read);
		if (overwrite())
			clickNamed(leaf("ButtonOverwriteConfirm"));
		dismissErrorBox("a read-only save");
		fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write);
		check(readFile(path) == good, "a read-only save is untouched");
	}
	else
		note("(run as root: the read-only folder and file not checked)");
	// The folder gone meanwhile: made again.
	fs::rename(saveDirectory(), saveDirectory().string() + ".away");
	if (popup())
	{
		check(rows().size() == 1, "no folder: the list holds no save");
		const std::string made = saveNew("made again");
		check(!made.empty() && readFile(saveDirectory() / made).size() > 100000, "no folder: it is made, with the save");
	}
	// A file where the folder should be.
	std::error_code ec;
	fs::remove_all(saveDirectory(), ec);
	std::ofstream(saveDirectory()) << "no folder";
	if (popup())
		saveNew("nowhere");
	dismissErrorBox("a file in the folder's place");
	fs::remove(saveDirectory(), ec);
	fs::rename(saveDirectory().string() + ".away", saveDirectory());
	returnToGame();
	checkPlayable("after the errors");
	// The same game loaded, so that its map comes from the folder, and saved
	// again on a full disk: each failure closes that map (batch 48b).
	if (!openSaveMenu() || !loadRow(rowOf(file)))
		return s_failures;
	check(loadedOrRefused("the good save"), "the good save loads after the errors");
	{
		const FastForward fast;
		frames(30);
		tapKey(SDL_SCANCODE_ESCAPE);
		if (!framesUntilSeconds([] { return enabled(windowNamed("QuitMenu.wnd:ButtonSaveLoad")) && settled(); }, 120.0))
		{
			check(false, "the good save loaded: ESC shows the in-game menu");
			return s_failures;
		}
		const std::vector<std::string> open = openFiles(), kept = saveFiles();	// (the loaded game's map too)
		check(kept.size() == 2, "a loaded game's map is in the folder: " + listed(kept));
		for (const size_t limit : { size_t(65536), good.size() / 4, good.size() / 2, good.size() - 1 })
			if (!fullDisk(limit, fmt("a loaded game, the disk full after %zu bytes", limit), kept))
				return s_failures;
		checkOpenFiles(open, "a loaded game's four saves that failed");
	}
	returnToGame();
	// A load with the folder read-only (the save's map is written there, and
	// the one the last load left is gone): it says so, with the main menu
	// behind the box.
	size_t mapSize = 0;
	const auto removeMaps = [&] {
		for (const std::string &name : saveFiles(""))
			if (fs::path(name).extension() == ".map")
			{
				mapSize = size_t(fs::file_size(saveDirectory() / name, ec));
				fs::remove(saveDirectory() / name, ec);
			}
	};
	if (!root)
	{
		if (!openSaveMenu())
			return s_failures;
		removeMaps();
		fs::permissions(saveDirectory(), fs::perms::owner_read | fs::perms::owner_exec);
		if (loadRow(rowOf(file)))
		{
			framesUntilSeconds([] { return messageBoxShown() || (playing() && TheGameLogic->getFrame() < 70); }, 300.0);
			frames(20);
			picture("errors_load");
			dismissErrorBox("a load with a read-only folder");
			check(!TheGameLogic->isInGame() || TheGameLogic->isInShellGame(), "a load with a read-only folder: no game runs");
		}
		fs::permissions(saveDirectory(), fs::perms::owner_all);
		if (!backToMainMenu())
			return s_failures;
	}
	else
	{
		removeMaps();
		if (!leaveGame())
			return s_failures;
	}
	// A load on a disk with room for all but the last byte of the save's map,
	// which is written when the file is closed: refused too (batch 48b: the
	// game was started on the map cut short).
	if (!openLoadGame())
		return s_failures;
	check(mapSize > 1, fmt("the save's map had %zu bytes", mapSize));
	{
		const std::vector<std::string> open = openFiles();
		const Int row = rowOf(file);
		{
			const FullDisk full(mapSize - 1);
			if (loadRow(row))
				framesUntilSeconds([] { return messageBoxShown() || (playing() && !TheGameLogic->isLoadingSave()); }, 300.0);
		}
		frames(20);
		dismissErrorBox("a load on a full disk");
		check(!TheGameLogic->isInGame() || TheGameLogic->isInShellGame(), "a load on a full disk: no game runs");
		checkOpenFiles(open, "a load on a full disk");
	}
	allowAssertion(nullptr, 0);
	if (TheGameLogic->isInGame() && !TheGameLogic->isInShellGame())
		return s_failures;
	if (backToMainMenu())
		exitEngine();
	return s_failures;
}

const char *const kWaitingMaster = "OverlordTankSubExplosionSmoke";

/// The first particle system of the chain made by makeWaitingChain, or null.
ParticleSystem *waitingMaster()
{
	for (ParticleSystem *p : TheParticleSystemManager->getAllParticleSystems())
		if (p->getTemplate() && p->getTemplate()->getName() == kWaitingMaster && p->getSlave() && p->getSlave()->getSlave())
			return p;
	return nullptr;
}

/// An explosion's smoke that is over while its flames (its slave) are not:
/// the smoke's system waits, destroyed, for the flames'
/// (ParticleSystem::update). It is seen in ordinary play: an Overlord's
/// explosion a second after the kill. A save made then could not be loaded:
/// it had the slave, not its master. Here the flames are over too and wait
/// for a third system (retail data has no such chain; a mod's may): the save
/// had that one and the flames, not the smoke (batch 48b).
void makeWaitingChain()
{
	const ParticleSystemTemplate *t = TheParticleSystemManager->findTemplate(kWaitingMaster);
	ParticleSystem *p = t ? TheParticleSystemManager->createParticleSystem(t) : nullptr;
	ParticleSystem *flames = p ? p->getSlave() : nullptr;
	ParticleSystem *last = flames ? TheParticleSystemManager->createParticleSystem(flames->getTemplate(), FALSE) : nullptr;
	check(last != nullptr, std::string("made ") + kWaitingMaster + " with its slave, and a third system");
	if (!last)
		return;
	flames->setSlave(last);
	last->setMaster(flames);
	Coord3D at = TheTacticalView->getPosition();
	const UnsignedInt lifetime[] = { 1, 1, 2000 };
	int i = 0;
	for (ParticleSystem *system : { p, flames, last })
	{
		system->setPosition(&at);
		system->stop();
		system->setSystemLifetime(lifetime[i++]);
	}
	for (i = 0; i < 30 && (p = waitingMaster()) && !(p->isDestroyed() && p->getSlave()->isDestroyed()); ++i)
		playUntil(TheGameLogic->getFrame() + 1);
	check(p && p->isDestroyed() && p->getSlave()->isDestroyed() && waits(p), "two of them are over and wait for the third");
}

/// Scorch marks as explosions leave them, around the camera.
void makeScorches()
{
	const Coord3D at = TheTacticalView->getPosition();
	const std::string before = clientState()[kScorches];
	for (int i = 0; i < 3; ++i)
	{
		Coord3D p = at;
		p.x += 30.0f * Real(i), p.y -= 20.0f * Real(i);
		TheGameClient->addScorch(&p, 12.0f + Real(i), Scorches(SCORCH_1 + i));
	}
	const std::string now = clientState()[kScorches];
	check(std::atoi(now.c_str()) == std::atoi(before.c_str()) + 3, fmt("three more scorch marks (%d, then %d)", std::atoi(before.c_str()), std::atoi(now.c_str())));
}

int checkSkirmishKind()
{
	// No save yet (no Save directory): the main menu's list is empty.
	std::error_code ec;
	check(!fs::exists(saveDirectory(), ec) || saveFiles().empty(), "the user data has no save yet: " + saveDirectory().string());
	if (!mainMenu() || !openLoadGame())
		return s_failures;
	sayRows();
	picture("saves_empty");
	check(rows().empty(), fmt("the empty list has no row (%zu)", rows().size()));
	check(!windowNamed(leaf("ButtonLoad"))->winGetEnabled() && !windowNamed(leaf("ButtonDelete"))->winGetEnabled(), "its LOAD and DELETE are disabled");
	if (!closeLoadGame() || !startSkirmish())
		return s_failures;

	Reference ref;
	std::vector<saveload::ScriptAction> script;
	check(saveload::parseScript(envString("RTS_W3D_SAVELOAD_SCRIPT"), script), "the scenario's script parses");
	s_script = script;
	s_scriptNext = 0;
	const UnsignedInt saveAt = envNumber("RTS_W3D_SAVELOAD_AT", 300);
	const UnsignedInt after = envNumber("RTS_W3D_SAVELOAD_AFTER", 600);
	s_crcs = &ref.start;
	playUntil(kStartFrames);
	s_crcs = nullptr;
	playUntil(saveAt > 60 ? saveAt - 60 : 1);

	// A control group: the dozer selected, Ctrl + 1.
	Object *dozer = nullptr;
	for (Object *o = TheGameLogic->getFirstObject(); o && !dozer; o = o->getNextObject())
		if (o->getControllingPlayer() == localPlayer() && o->isKindOf(KINDOF_DOZER))
			dozer = o;
	check(dozer != nullptr, "the local player has a dozer");
	if (dozer)
	{
		ICoord2D s = { 0, 0 };
		check(clickUnit(dozer->getID(), s), "a click selects the dozer");
		pushKey(SDL_SCANCODE_LCTRL, true);
		frames(2);
		tapKey(SDL_SCANCODE_1);
		pushKey(SDL_SCANCODE_LCTRL, false);
		frames(4);
		Squad *squad = localPlayer()->getHotkeySquad(1);
		check(squad && squad->getAllObjects().size() == 1, "Ctrl + 1 makes the dozer control group 1");
		// Deselected before the save: a load does not keep the selection.
		clickAt(s.x, s.y, SDL_BUTTON_RIGHT);
		frames(4);
		check(TheInGameUI->getSelectCount() == 0, "a right click deselects it");
	}
	// The camera somewhere else, turned and lower.
	{
		Coord3D c = TheTacticalView->getPosition();
		c.x += 60.0f, c.y += 40.0f;
		TheTacticalView->lookAt(&c);
		TheTacticalView->setAngle(TheTacticalView->getAngle() + 0.6f);
		TheTacticalView->setHeightAboveGround(TheTacticalView->getHeightAboveGround() * 0.8f);
	}
	playUntil(saveAt > 20 ? saveAt - 20 : 1);
	makeWaitingChain();
	makeScorches();
	playUntil(saveAt);

	// The save.
	s_crcs = &ref.crcs;
	check(waitingMaster() != nullptr, "two finished particle systems wait for a slave at the save");
	if (!openSaveMenu())
		return s_failures;
	ref.saveFrame = TheGameLogic->getFrame();
	ref.atSave = clientState();
	sayRows();
	picture("saves_popup");
	const std::string file = saveNew(kDescription);
	check(file.size() > 4 && file.find(' ') == std::string::npos, "SAVE made one save file: " + file);
	check(!messageBoxShown(), "no error box");
	check(TheGameLogic->getFrame() == ref.saveFrame, fmt("the game waited meanwhile (frame %u)", TheGameLogic->getFrame()));
	if (!returnToGame())
		return s_failures;
	// (After the 33 frames a game's start fades in, a loaded one's too; on a
	// slow machine the in-game menu faded out for longer.)
	ref.pictureFrame = std::max(ref.saveFrame + 60, TheGameLogic->getFrame() + 5);
	ref.endFrame = std::max(ref.saveFrame + after, ref.pictureFrame + 60);
	ref.height = TheTacticalView->getHeightAboveGround();
	pictureAt(ref.pictureFrame, "saves_reference", ref.atPicture, ref.picture);
	playUntil(ref.endFrame);
	s_crcs = nullptr;
	writeCrcs(ref);

	// The load within the game.
	const auto loadInGame = [&](const std::string &what, const std::string &pictureName) {
		if (!openSaveMenu())
			return false;
		sayRows();
		const Int row = rowOf(file);
		const std::vector<Row> list = rows();
		check(row >= 0 && list[size_t(row)].description == kDescription, what + ": the list has the save under its description");
		picture("saves_list");
		if (row < 0 || !loadRow(row))
			return false;
		s_scriptNext = size_t(std::lower_bound(s_script.begin(), s_script.end(), ref.saveFrame + 1,
			[](const saveload::ScriptAction &a, UnsignedInt f) { return a.frame < f; }) - s_script.begin());
		checkLoaded(ref, what);
		check(waitingMaster() != nullptr, what + ": the finished particle systems wait for their slave");
		comparePlay(ref, what, pictureName);
		return true;
	};
	if (!loadInGame("loaded in the game", "saves_loaded"))
		return s_failures;
	checkPlayable("loaded in the game");
	checkListActions(file);

	// Out to the main menu and loaded there.
	if (!leaveGame() || !openLoadGame())
		return s_failures;
	sayRows();
	picture("saves_main_list");
	if (!loadRow(rowOf(file)))
		return s_failures;
	s_scriptNext = s_script.size();
	checkLoaded(ref, "loaded from the main menu");
	comparePlay(ref, "loaded from the main menu", "saves_loaded_main");
	checkPlayable("loaded from the main menu");
	checkRestart(ref, "loaded from the main menu");
	if (leaveGame())
		exitEngine();
	return s_failures;
}

/// The game won, as a mission's script wins it: the score screen.
bool winMission(const std::string &what)
{
	ScriptAction *win = newInstance(ScriptAction)(ScriptAction::VICTORY);
	TheScriptActions->executeAction(win);
	deleteInstance(win);
	++s_left;
	const bool score = framesUntilSeconds([] { return shownNamed("ScoreScreen.wnd:ButtonContinue") && settled(); }, 300.0);
	check(score, fmt("%s won: the score screen (%s on top)", what.c_str(), topScreen().c_str()));
	frames(10);
	return score;
}

/// The replay list's rows: the name, the date, the version and the map.
std::vector<std::vector<std::string>> replayRows(const char *window)
{
	std::vector<std::vector<std::string>> out;
	GameWindow *list = windowNamed(window);
	for (Int i = 0; list && i < GadgetListBoxGetNumEntries(list); ++i)
	{
		std::vector<std::string> row;
		for (Int c = 0; c < GadgetListBoxGetNumColumns(list); ++c)
		{
			Color colour = 0;
			row.push_back(utf8(GadgetListBoxGetTextAndColor(list, &colour, i, c)));
		}
		out.push_back(row);
		std::string all;
		for (const std::string &cell : row)
			all += " \"" + cell + "\"";
		note("   replay" + all);
	}
	return out;
}

/// A skirmish's replay: kept under a name on the score screen (a second time
/// under the same name, confirmed), listed, played (the game's CRCs), deleted.
int checkReplayKind()
{
	const std::string name = "Kept replay 1";	// (the entry takes ASCII only: PopupReplay.wnd)
	if (!mainMenu() || !startSkirmish())
		return s_failures;
	std::map<UnsignedInt, UnsignedInt> crcs;
	s_crcs = &crcs;
	playUntil(60);
	checkPlayable("recorded");
	playUntil(260);
	s_crcs = nullptr;
	const fs::path folder = saveDirectory().parent_path() / "Replays";
	const auto files = [&] {
		std::vector<std::string> names;
		std::error_code ec;
		for (const auto &e : fs::directory_iterator(folder, ec))
			names.push_back(e.path().filename().string());
		std::sort(names.begin(), names.end());
		return names;
	};
	const auto saveReplay = [&](bool again) {
		const std::string what = again ? "the replay saved again" : "the replay saved";
		if (!clickNamed("ScoreScreen.wnd:ButtonSaveReplay") ||
			!framesUntilSeconds([] { return shownNamed("PopupReplay.wnd:TextEntryReplayName") && settled(); }, 30.0))
		{
			check(false, "SAVE REPLAY shows its popup");
			return;
		}
		replayRows("PopupReplay.wnd:ListboxGames");
		if (!typeInto("PopupReplay.wnd:TextEntryReplayName", name))
			return;
		picture(again ? "replay_popup_again" : "replay_popup");
		clickNamed("PopupReplay.wnd:ButtonSave");
		if (again)
		{
			const bool asks = framesUntilSeconds([] { return messageBoxShown() && settled(); }, 30.0);
			check(asks, "a name that is there: asked whether to overwrite it");
			frames(5);
			picture("replay_overwrite");
			if (asks)
				clickNamed("MessageBox.wnd:ButtonOk");
			frames(5);
			picture("replay_overwritten");
			if (messageBoxShown())
				note("box: " + utf8(GadgetStaticTextGetText(windowNamed("MessageBox.wnd:StaticTextMessage"))));
		}
		check(framesUntilSeconds([] { return !shownNamed("PopupReplay.wnd:TextEntryReplayName") && settled(); }, 30.0) && !messageBoxShown(), what + ": the popup closes");
		const std::vector<std::string> now = files();
		check(std::find(now.begin(), now.end(), name + ".rep") != now.end(), what + ": the files: " + listed(now));
	};
	bool scored = false;
	if (!leaveGame([&] { scored = true; saveReplay(false); saveReplay(true); }))
		return s_failures;
	check(scored, "the skirmish ends with the score screen");
	const std::string last = readFile(folder / "00000000.rep"), kept = readFile(folder / (name + ".rep"));
	check(kept.size() > 500 && kept == last, fmt("the replay kept is the last game's (%zu and %zu bytes)", kept.size(), last.size()));

	const auto openReplays = [&] {
		if (!clickNamed("MainMenu.wnd:ButtonLoadReplay") || !framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonReplay") && settled(); }, 60.0) ||
			!clickNamed("MainMenu.wnd:ButtonReplay"))
			return false;
		const bool list = framesUntilSeconds([] { return shownNamed("ReplayMenu.wnd:ListboxReplayFiles") && settled(); }, 60.0);
		check(list, "REPLAY shows the replays");
		return list;
	};
	const auto select = [&] {
		const auto list = replayRows("ReplayMenu.wnd:ListboxReplayFiles");
		for (size_t i = 0; i < list.size(); ++i)
			if (list[i][0] == name)
			{
				GadgetListBoxSetSelected(windowNamed("ReplayMenu.wnd:ListboxReplayFiles"), Int(i));
				frames(2);
				return true;
			}
		return false;
	};
	if (!openReplays())
		return s_failures;
	const bool there = select();
	picture("replay_list");
	check(there && replayRows("ReplayMenu.wnd:ListboxReplayFiles").size() == 2, "the list has the last replay and the one kept under its name");
	if (!there || !clickNamed("ReplayMenu.wnd:ButtonLoadReplay"))
		return s_failures;
	const bool plays = framesUntilSeconds([] { return playing() && TheGameLogic->isInReplayGame() && TheGameLogic->getFrame() > 0; }, 600.0);
	check(plays, "LOAD REPLAY plays it");
	if (!plays)
		return s_failures;
	std::map<UnsignedInt, UnsignedInt> again;
	s_crcs = &again;
	playUntil(crcs.rbegin()->first - 10);
	s_crcs = nullptr;
	int compared = 0, differ = 0;
	for (const auto &c : again)
	{
		const auto r = crcs.find(c.first);
		if (r != crcs.end())
			++compared, differ += r->second != c.second;
	}
	check(compared > 150 && differ == 0, fmt("the replay's logic CRCs of %d frame(s) are the game's (%d differ)", compared, differ));
	picture("replay_playing");
	// (Zero Hour's score screen asks for a replay's local slot, for its music:
	// none; two assertions in assertion builds, on Windows too.)
	allowAssertion("Looking for local game slot while not in game", 1);
	alsoAllowAssertion("GameInfo::getSlot - Invalid slot number", 1);
	if (!leaveGame())
		return s_failures;
	allowAssertion(nullptr, 0);
	if (!shownNamed("ReplayMenu.wnd:ButtonBack") && !openReplays())
		return s_failures;
	if (select() && clickNamed("ReplayMenu.wnd:ButtonDeleteReplay"))
	{
		const bool asks = framesUntilSeconds([] { return shownNamed("MessageBox.wnd:ButtonYes") && settled(); }, 30.0);
		check(asks, "DELETE REPLAY asks for a confirmation");
		if (asks)
			clickNamed("MessageBox.wnd:ButtonYes");
		frames(10);
		check(files() == std::vector<std::string>(1, "00000000.rep") && replayRows("ReplayMenu.wnd:ListboxReplayFiles").size() == 1,
			"the replay and its row are gone: " + listed(files()));
	}
	if (clickNamed("ReplayMenu.wnd:ButtonBack") && framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonExit") && settled(); }, 60.0))
		exitEngine();
	return s_failures;
}

int checkCampaignKind()
{
	allowCampaignAssertions();
	if (!mainMenu() || !startCampaign())
		return s_failures;
	const std::string firstMap = TheGlobalData->m_mapName.str();
	frames(30);
	// The mission begins with a cinematic: no SAVE/LOAD then (the letterbox
	// leaves no room for it: QuitMenu.cpp).
	if (!TheInGameUI->getInputEnabled())
	{
		tapKey(SDL_SCANCODE_ESCAPE);
		if (framesUntilSeconds([] { return shownNamed("QuitMenu.wnd:ButtonReturn") && settled(); }, 30.0))
		{
			picture("campaign_cinematic");
			check(!enabled(windowNamed("QuitMenu.wnd:ButtonSaveLoad")), "a cinematic: the in-game menu's SAVE/LOAD is disabled");
			returnToGame();
			check(!TheInGameUI->getInputEnabled(), "a cinematic: the input stays disabled after the in-game menu");
		}
		else
			note("(no in-game menu during the cinematic)");
		const FastForward fast;
		framesUntilSeconds([] { return TheInGameUI->getInputEnabled() != FALSE; }, 1200.0);
	}
	else
		note("(the mission began without a cinematic)");
	check(TheInGameUI->getInputEnabled() != FALSE, fmt("the player can play at frame %u", TheGameLogic->getFrame()));
	playUntil(TheGameLogic->getFrame() + 90);
	settleDisplay();
	playUntil(envNumber("RTS_W3D_SAVELOAD_AT", 0));	// (to save at a given frame, by hand)

	// A save within the mission.
	Reference ref;
	ref.saveFrame = TheGameLogic->getFrame();
	s_crcs = &ref.crcs;
	if (!openSaveMenu())
		return s_failures;
	ref.saveFrame = TheGameLogic->getFrame();
	ref.atSave = clientState();
	const std::string file = saveNew(kDescription);
	check(file.size() > 4, "SAVE made a save file in the mission: " + file);
	if (!returnToGame())
		return s_failures;
	ref.pictureFrame = std::max(ref.saveFrame + 60, TheGameLogic->getFrame() + 5);
	ref.endFrame = std::max(ref.saveFrame + envNumber("RTS_W3D_SAVELOAD_AFTER", 300), ref.pictureFrame + 60);
	ref.height = TheTacticalView->getHeightAboveGround();
	pictureAt(ref.pictureFrame, "campaign_reference", ref.atPicture, ref.picture);
	playUntil(ref.endFrame);
	s_crcs = nullptr;
	if (!openSaveMenu())
		return s_failures;
	sayRows();
	if (!loadRow(rowOf(file)))
		return s_failures;
	checkLoaded(ref, "the mission loaded");
	check(TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER && TheCampaignManager->getCurrentMissionNumber() == 0, fmt("the campaign goes on (mission %d)",
		TheCampaignManager->getCurrentMissionNumber() + 1));
	comparePlay(ref, "the mission loaded", "campaign_loaded");
	checkPlayable("the mission loaded");
	pauseByKey("the mission loaded, the pause key");

	// Won: the save made for the next mission.
	if (!winMission("the first mission"))
		return s_failures;
	picture("campaign_score");
	check(shownNamed("ScoreScreen.wnd:StaticTextGameSaveComplete"), "the score screen says that the game was saved");
	check(!messageBoxShown(), "the score screen: no error box");
	check(saveFiles("sav").size() == 2, "the mission's save is there: " + listed(saveFiles()));
	const std::string nextMap = TheCampaignManager->getCurrentMap().str();
	const Int rank = TheCampaignManager->getRankPoints();
	if (!clickNamed("ScoreScreen.wnd:ButtonContinue"))
		return s_failures;
	std::map<UnsignedInt, UnsignedInt> mission;
	checkMissionStart(nextMap, mission, "the next mission", true);
	check(nextMap != firstMap, "the next mission is another map (" + firstMap + ", then " + nextMap + ")");
	{
		const std::string run = envString("RTS_HEADLESS_RUN_DIR");
		std::ofstream out(fs::path(run.empty() ? "." : run) / "w3d_saveload_mission.txt");
		out << nextMap << "\n";
		for (const auto &c : mission)
			out << c.first << " " << c.second << "\n";
	}
	checkPausedIntro("the next mission's intro");
	if (!leaveGame())
		return s_failures;

	// The mission's save loaded: the mission from its start.
	if (!openLoadGame())
		return s_failures;
	sayRows();
	picture("campaign_list");
	const Int at = missionRow();
	check(at >= 0, "the list has the mission's save");
	if (at < 0 || !loadRow(at))
		return s_failures;
	checkMissionStart(nextMap, mission, "the mission's save loaded");
	check(TheGameLogic->getRankPointsToAddAtGameStart() == rank, fmt("the mission's save has the rank points (%d, %d won)",
		TheGameLogic->getRankPointsToAddAtGameStart(), rank));

	// Won again, and the save cannot be written: said so, and the campaign
	// goes on.
	if (geteuid() != 0)
	{
		fs::permissions(saveDirectory(), fs::perms::owner_read | fs::perms::owner_exec);
		alsoAllowAssertion("' not found", 1);	// (XferSave::open's, in assertion builds)
		const bool won = winMission("the second mission");
		allowCampaignAssertions();
		frames(20);
		picture("campaign_score_failed");
		check(!shownNamed("ScoreScreen.wnd:StaticTextGameSaveComplete"), "the save not written: the score screen does not say that the game was saved");
		dismissErrorBox("the save not written");
		fs::permissions(saveDirectory(), fs::perms::owner_all);
		if (!won || !clickNamed("ScoreScreen.wnd:ButtonContinue"))
			return s_failures;
		check(framesUntilSeconds([&] { return playing() && TheGameLogic->getFrame() > 0 && TheGameLogic->getFrame() < 1000 && nextMap != TheGlobalData->m_mapName.str(); }, 900.0),
			fmt("the third mission starts (%s)", TheGlobalData->m_mapName.str()));
		frames(10);
	}
	if (leaveGame())
		exitEngine();
	return s_failures;
}

// ----------------------------------------------------------------------------
// Kind maps
// ----------------------------------------------------------------------------

int checkMapsKind()
{
	if (!mainMenu())
		return s_failures;
	checkUserMaps();
	exitEngine();
	return s_failures;
}

} // namespace

int saveLoadMatchesLeft()
{
	return s_left;
}

int checkSaveLoad(const char *kind)
{
	s_failures = 0;
	const std::string what = kind;
	// The particles the engine leaves out when the machine is slow would
	// differ between the games compared.
	TheWritableGlobalData->m_enableDynamicLOD = FALSE;
	// The frames paced as the client's are (FastForward apart): what the menus
	// wait for takes the same number of them, on a fast machine and a busy one.
	TheWritableGlobalData->m_useFpsLimit = TRUE;
	TheFramePacer->setFramesPerSecondLimit(kFps);
	TheFramePacer->enableFramesPerSecondLimit(TRUE);
	if (what == "skirmish")
		return checkSkirmishKind();
	if (what == "campaign")
		return checkCampaignKind();
	if (what == "menu")
		return checkMenuKind();
	if (what == "maps")
		return checkMapsKind();
	if (what == "replay")
		return checkReplayKind();
	if (what == "errors")
		return checkErrorsKind();
	check(false, "RTS_W3D_SAVELOAD names a known kind: " + what);
	return s_failures;
}

} // namespace w3dframe
