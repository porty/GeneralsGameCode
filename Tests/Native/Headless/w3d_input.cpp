// The native W3D client's input, end to end (w3d_frame.h, checkInput):
// synthetic SDL events pushed into the hidden window's queue (SDL_PushEvent)
// go through the engine's own event loop (W3DNativeGameEngine's
// serviceWindowsOS: the platform layer's SDL3Window, the SDL3 keyboard and
// mouse, the engine's message stream and translators, the window manager) and
// must have the effect a player's input has on Windows, checked by the
// engine's state and by comparing regions of the frames drawn.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "w3d_frame.h"
#include "W3DNativeDevice/W3DNativeClient.h"
#include "SDL3Device/GameClient/SDL3Window.h"
#include "W3DNativeDevice/W3DNativeMouse.h"

#include "Common/GameEngine.h"
#include "Common/GameLOD.h"
#include "Common/OptionPreferences.h"
#include "Common/GlobalData.h"
#include "WWLib/cpudetect.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Radar.h"
#include "Common/ThingTemplate.h"
#include "GameClient/ControlBar.h"
#include "GameClient/DisplayString.h"
#include "GameClient/Gadget.h"
#include "GameClient/Drawable.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/IMEManager.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Keyboard.h"
#include "GameClient/Mouse.h"
#include "GameClient/Shell.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace d3d8shim
{
bool hardwareRenderer(const char *driver, const char *description);	// D3D8Shim/Shim.h
void setTestAdapterRenderer(const char *renderer);					// D3D8Shim/Shim.h
}
void rtsNativeLodTestClock(Int mhz);	// the W3DShaderManager.cpp shadow (NativeShadow: w3dshadermanager-lod.append)
void rtsNativeCpuTestSignature(const char *vendor, unsigned signature);	// the cpudetect.cpp shadow (wwlib-cpudetect.append)
Bool testMinimumRequirements(ChipsetType *videoChipType, CpuType *cpuType, Int *cpuFreq, MemValueType *numRAM, Real *intBenchIndex,
	Real *floatBenchIndex, Real *memBenchIndex);	// W3DShaderManager.cpp

namespace w3dframe
{

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("input: %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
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

SDL_WindowID windowId()
{
	SDL3Window *w = w3dnative::inputWindow();
	return w && w->getWindow() ? SDL_GetWindowID(w->getWindow()) : 0;
}

bool push(SDL_Event &e)
{
	return SDL_PushEvent(&e);
}

void pushWindowEvent(SDL_EventType type, Sint32 data1 = 0, Sint32 data2 = 0)
{
	SDL_Event e = {};
	e.type = type;
	e.window.windowID = windowId();
	e.window.data1 = data1;
	e.window.data2 = data2;
	push(e);
}

void pushMotion(float x, float y)
{
	SDL_Event e = {};
	e.type = SDL_EVENT_MOUSE_MOTION;
	e.motion.windowID = windowId();
	e.motion.x = windowUnits(x);
	e.motion.y = windowUnits(y);
	push(e);
}

void pushButton(Uint8 button, bool down, float x, float y, Uint8 clicks = 1)
{
	SDL_Event e = {};
	e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	e.button.windowID = windowId();
	e.button.button = button;
	e.button.down = down;
	e.button.clicks = clicks;
	e.button.x = windowUnits(x);
	e.button.y = windowUnits(y);
	push(e);
}

void pushWheel(float notches, float x, float y)
{
	SDL_Event e = {};
	e.type = SDL_EVENT_MOUSE_WHEEL;
	e.wheel.windowID = windowId();
	e.wheel.y = notches;
	e.wheel.integer_y = Sint32(notches);
	e.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
	e.wheel.mouse_x = windowUnits(x);
	e.wheel.mouse_y = windowUnits(y);
	push(e);
}

void pushKey(SDL_Scancode scancode, bool down)
{
	SDL_Event e = {};
	e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	e.key.windowID = windowId();
	e.key.scancode = scancode;
	e.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
	e.key.down = down;
	push(e);
}

void pushText(const char *text)
{
	SDL_Event e = {};
	e.type = SDL_EVENT_TEXT_INPUT;
	e.text.windowID = windowId();
	e.text.text = text;	// a literal: valid until the event is taken
	push(e);
}

/// Client frames (logic is paused: w3d_frame.h's settleUi). An engine frame
/// is GameEngine::update (the client reads its devices' queued input) then
/// serviceWindowsOS (the pump fills them): input pushed now takes effect in
/// the second frame, as on Windows (WinMain's message loop after the frame).
void frames(int n)
{
	for (int i = 0; i < n; ++i)
		TheGameEngine->update();
}

Object *localObjectOfKind(KindOfType kind)
{
	Player *local = ThePlayerList ? ThePlayerList->getLocalPlayer() : nullptr;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		if (obj->isKindOf(kind) && obj->getControllingPlayer() == local && obj->getDrawable())
			return obj;
	return nullptr;
}

/// The object's screen position (pixels), at half its height.
bool screenOf(const Object *obj, ICoord2D &screen)
{
	Coord3D p = *obj->getPosition();
	p.z += obj->getGeometryInfo().getMaxHeightAbovePosition() * 0.5f;
	return TheTacticalView->worldToScreen(&p, &screen);
}

GameWindow *windowNamed(const char *name)
{
	return TheWindowManager->winGetWindowFromId(nullptr, (Int)TheNameKeyGenerator->nameToKey(name));
}

/// The command card: the command buttons shown and the commands they hold.
struct Card
{
	int shown = 0, dozerConstruct = 0;
	std::string names;
};

Card commandCard()
{
	Card c;
	for (int i = 1; i <= MAX_COMMANDS_PER_SET; ++i)
	{
		GameWindow *w = windowNamed(fmt("ControlBar.wnd:ButtonCommand%02d", i).c_str());
		if (!w || w->winIsHidden())
			continue;
		const CommandButton *command = static_cast<const CommandButton *>(GadgetButtonGetData(w));
		if (!command)
			continue;
		++c.shown;
		if (command->getCommandType() == GUI_COMMAND_DOZER_CONSTRUCT)
			++c.dozerConstruct;
		c.names += std::string(c.names.empty() ? "" : " ") + command->getName().str();
	}
	return c;
}

std::vector<uint8_t> grab()
{
	std::vector<uint8_t> rgba;
	int w = 0, h = 0;
	w3dnative::readBackBuffer(rgba, w, h);
	return rgba;
}

/// The mean absolute difference per channel of two frames (800 x 600 RGBA)
/// over [x0, x1) x [y0, y1).
double regionDifference(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, int width, int x0, int y0, int x1, int y1)
{
	if (a.size() != b.size() || a.empty())
		return -1.0;
	double sum = 0;
	long n = 0;
	for (int y = y0; y < y1; ++y)
		for (int x = x0; x < x1; ++x)
			for (int c = 0; c < 3; ++c, ++n)
			{
				const size_t i = (size_t(y) * width + x) * 4 + c;
				sum += std::fabs(double(a[i]) - double(b[i]));
			}
	return n ? sum / double(n) : -1.0;
}

std::string selectionText()
{
	std::string s;
	const DrawableList *list = TheInGameUI->getAllSelectedDrawables();
	for (const Drawable *d : *list)
	{
		const Object *o = d->getObject();
		s += std::string(s.empty() ? "" : ", ") + (o ? o->getTemplate()->getName().str() : "(no object)");
	}
	return s.empty() ? "nothing" : s;
}

/// How well the cursor image's opaque pixels appear in a frame at (X0, Y0):
/// the share of them (inside the screen) within 2 per channel (the image is
/// drawn point sampled, opaque: on llvmpipe exactly).
double cursorMatch(const std::vector<uint8_t> &frame, int width, int height, const w3dnative::CursorImage &image, int x0, int y0, int *opaque)
{
	int n = 0, matched = 0;
	for (int y = 0; y < image.height; ++y)
		for (int x = 0; x < image.width; ++x)
		{
			const uint8_t *c = &image.rgba[(size_t(y) * image.width + x) * 4];
			const int sx = x0 + x, sy = y0 + y;
			if (c[3] != 255 || sx < 0 || sy < 0 || sx >= width || sy >= height)
				continue;
			++n;
			const uint8_t *f = &frame[(size_t(sy) * width + sx) * 4];
			if (std::abs(f[0] - c[0]) <= 2 && std::abs(f[1] - c[1]) <= 2 && std::abs(f[2] - c[2]) <= 2)
				++matched;
		}
	if (opaque)
		*opaque = n;
	return n ? double(matched) / n : 0.0;
}

const char *cursorName(Mouse::MouseCursor c)
{
	return c >= Mouse::FIRST_CURSOR && c < Mouse::NUM_MOUSE_CURSORS && TheMouse ? TheMouse->m_cursorInfo[c].cursorName.str() : "none";
}

/// Client frames until COND holds (at most MAX frames); whether it did.
template <typename Cond> bool framesUntil(Cond cond, int max, int *taken = nullptr)
{
	int n = 0;
	while (!cond() && n < max)
		frames(1), ++n;
	if (taken)
		*taken = n;
	return cond();
}

/// Client frames until COND holds, for at most SECONDS of real time (the
/// menus' fades and slides run on real time: a fast GPU draws many more
/// frames meanwhile than llvmpipe); whether it did.
template <typename Cond> bool framesUntilSeconds(Cond cond, double seconds, int *taken = nullptr)
{
	const auto start = std::chrono::steady_clock::now();
	const double limit = seconds * w3dframe::testTimeScale();
	int n = 0;
	while (!cond() && std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < limit)
		frames(1), ++n;
	if (taken)
		*taken = n;
	return cond();
}

/// WINDOW and every parent shown.
bool shown(GameWindow *window)
{
	if (!window)
		return false;
	for (GameWindow *w = window; w; w = w->winGetParent())
		if (w->winIsHidden())
			return false;
	return true;
}

/// The window's centre on screen.
ICoord2D centreOf(GameWindow *window)
{
	Int x = 0, y = 0, w = 0, h = 0;
	window->winGetScreenPosition(&x, &y);
	window->winGetSize(&w, &h);
	ICoord2D c = { x + w / 2, y + h / 2 };
	return c;
}

void click(GameWindow *window)
{
	const ICoord2D c = centreOf(window);
	pushMotion(float(c.x), float(c.y));
	frames(2);
	pushButton(SDL_BUTTON_LEFT, true, float(c.x), float(c.y));
	pushButton(SDL_BUTTON_LEFT, false, float(c.x), float(c.y));
	frames(2);
}

/// The shell's screen animations and the menus' transitions finished (a
/// click during one is ignored by the menus: dontAllowTransitions).
bool settled()
{
	return TheShell && TheShell->isAnimFinished() && (!TheTransitionHandler || TheTransitionHandler->isFinished());
}

std::string topScreen()
{
	WindowLayout *top = TheShell ? TheShell->top() : nullptr;
	return top ? std::string(top->getFilename().str()) : std::string("(none)");
}

bool topIs(const char *name)
{
	std::string t = topScreen(), n = name;
	for (char &c : t)
		c = char(std::tolower((unsigned char)c));
	for (char &c : n)
		c = char(std::tolower((unsigned char)c));
	return t.find(n) != std::string::npos;
}

} // namespace

int checkInput()
{
	s_failures = 0;
	SDL3Window *window = w3dnative::inputWindow();
	check(window != nullptr && window->getWindow() != nullptr && TheMouse && TheKeyboard,
		"the event loop (SDL3Window over the GL window) and the engine's keyboard and mouse exist");
	if (!window || !window->getWindow() || !TheMouse || !TheKeyboard || !TheInGameUI || !TheTacticalView || !TheControlBar)
		return s_failures;
	const int width = TheDisplay->getWidth(), height = TheDisplay->getHeight();

	// --- Focus (WM_ACTIVATEAPP / WM_SETFOCUS) ----------------------------------
	if (window->hasFocus())
	{
		// A window focused from its creation (RTS_W3D_SHOWN_WINDOW: shown, as
		// the client's): SDL3Window took that focus before the engine existed
		// and SDL sends no event for it, so the engine must be told when it
		// is made (WinMain's CreateGameEngine: setIsActive(isWinMainActive)).
		// Review of batch 38: the engine stayed inactive, and the quit menu
		// (canOpenQuitMenu) could not open in a match.
		check(TheGameEngine->isActive(),
			fmt("a window focused from its creation: the engine is active from the start (focus %d, active %d)", int(window->hasFocus()),
				int(TheGameEngine->isActive())));
		// Esc (MSG_META_OPTIONS) opens the quit menu, Esc again closes it.
		pushKey(SDL_SCANCODE_ESCAPE, true);
		pushKey(SDL_SCANCODE_ESCAPE, false);
		frames(4);
		const bool opened = TheInGameUI->isQuitMenuVisible();
		const bool openedSettled = framesUntilSeconds([] { return !TheTransitionHandler || TheTransitionHandler->isFinished(); }, 30.0);
		pushKey(SDL_SCANCODE_ESCAPE, true);
		pushKey(SDL_SCANCODE_ESCAPE, false);
		frames(2);
		const bool closed = !TheInGameUI->isQuitMenuVisible();
		// (Closing the quit menu resumes a single player game: logic is paused
		// again at once for the checks that follow, as settleUi paused it;
		// the menu's closing transition runs on real time.)
		if (TheGameLogic && !TheGameLogic->isGamePaused())
			TheGameLogic->setGamePaused(TRUE, FALSE, FALSE);
		const bool closedSettled = framesUntilSeconds([] { return !TheTransitionHandler || TheTransitionHandler->isFinished(); }, 30.0);
		check(opened && closed && openedSettled && closedSettled,
			fmt("Esc opens the in-match quit menu (%d) and closes it again (%d; its transitions finished: %d, %d)", int(opened), int(closed),
				int(openedSettled), int(closedSettled)));
		frames(2);
	}
	else
	{
		// The hidden window has none: the focus gained makes the engine active.
		const bool activeBefore = TheGameEngine->isActive();
		pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED);
		frames(2);
		check(!activeBefore && TheGameEngine->isActive() && window->hasFocus(),
			fmt("focus gained: the engine becomes active (before %d, after %d)", int(activeBefore), int(TheGameEngine->isActive())));
	}

	// --- Double clicks: Windows' rules (500 ms, a 4 x 4 pixel box), as SDL's
	// hints (SDL counts clicks for device events; pushed ones carry their own).
	{
		const char *time = SDL_GetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_TIME), *radius = SDL_GetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS);
		check(time && radius && std::string(time) == "500" && std::string(radius) == "2",
			fmt("SDL's double click time and radius are Windows' defaults (%s ms, %s pixels)", time ? time : "unset", radius ? radius : "unset"));
	}

	// --- The mouse: motion reaches the engine's mouse ----------------------------
	pushMotion(400.5f, 300.5f);
	frames(2);
	const MouseIO *status = TheMouse->getMouseStatus();
	check(status->pos.x == 400 && status->pos.y == 300, fmt("a motion to (400.5, 300.5) puts the engine's mouse at (400, 300): (%d, %d)",
		status->pos.x, status->pos.y));

	// --- A click on the dozer: selected, the command card changes ---------------
	Object *dozer = localObjectOfKind(KINDOF_DOZER);
	ICoord2D at = { 0, 0 };
	const bool dozerOnScreen = dozer && screenOf(dozer, at);
	check(dozerOnScreen, fmt("the local player's dozer is on screen (%d, %d)", at.x, at.y));
	if (!dozerOnScreen)
		return s_failures;
	const std::string selectedBefore = selectionText();
	const Card before = commandCard();
	const std::vector<uint8_t> frameBefore = grab();
	pushMotion(float(at.x), float(at.y));
	pushButton(SDL_BUTTON_LEFT, true, float(at.x), float(at.y));
	pushButton(SDL_BUTTON_LEFT, false, float(at.x), float(at.y));
	frames(4);
	const Card after = commandCard();
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	const bool dozerSelected = TheInGameUI->getSelectCount() == 1 && selected->size() == 1 && selected->front() == dozer->getDrawable();
	std::printf("input: selected before the click: %s; command card (%d): %s\n", selectedBefore.c_str(), before.shown, before.names.c_str());
	std::printf("input: selected after: %s; command card (%d): %s\n", selectionText().c_str(), after.shown, after.names.c_str());
	check(dozerSelected, fmt("a left click on the dozer at (%d, %d) selects it, alone", at.x, at.y));
	check(TheControlBar->isDrivingContextUI(dozer->getDrawable()), "the dozer drives the control bar's context");
	check(before.dozerConstruct == 0 && after.dozerConstruct >= 5,
		fmt("the command card changes to the dozer's construction buttons (%d before, %d after)", before.dozerConstruct,
			after.dozerConstruct));
	const std::vector<uint8_t> frameAfter = grab();
	// The command card's buttons (the bottom bar between the radar and the
	// portrait) are drawn anew; the top half of the screen's terrain is not.
	const double cardDiff = regionDifference(frameBefore, frameAfter, width, 220, 490, 600, 590);
	const double skyDiff = regionDifference(frameBefore, frameAfter, width, 0, 30, width, 120);
	check(cardDiff > 8.0 && skyDiff >= 0.0 && skyDiff < 2.0,
		fmt("the frame's command card region changes (mean difference %.1f per channel), the terrain at the top does not (%.1f)", cardDiff,
			skyDiff));

	// --- A right click on the ground deselects (the classic mouse settings) ----
	const float groundX = float(width) * 0.85f, groundY = float(height) * 0.12f;
	pushMotion(groundX, groundY);
	pushButton(SDL_BUTTON_RIGHT, true, groundX, groundY);
	pushButton(SDL_BUTTON_RIGHT, false, groundX, groundY);
	frames(4);
	check(TheInGameUI->getSelectCount() == 0, fmt("a right click on the ground deselects: %s", selectionText().c_str()));

	// --- The radar: a left click moves the camera there ------------------------
	GameWindow *radar = windowNamed("ControlBar.wnd:LeftHUD");
	Int rx = 0, ry = 0, rw = 0, rh = 0;
	if (radar)
	{
		radar->winGetScreenPosition(&rx, &ry);
		radar->winGetSize(&rw, &rh);
	}
	check(radar && rw > 0 && rh > 0, fmt("the radar window is at (%d, %d), %d x %d", rx, ry, rw, rh));
	if (radar && rw > 0 && rh > 0)
	{
		const ICoord2D pixel = { rx + rw / 4, ry + rh / 4 };
		Coord3D world = {};
		const bool onRadar = TheRadar->screenPixelToWorld(&pixel, &world);
		const Coord3D camBefore = TheTacticalView->getPosition();
		pushMotion(float(pixel.x), float(pixel.y));
		pushButton(SDL_BUTTON_LEFT, true, float(pixel.x), float(pixel.y));
		pushButton(SDL_BUTTON_LEFT, false, float(pixel.x), float(pixel.y));
		frames(4);
		const Coord3D camAfter = TheTacticalView->getPosition();
		const double moved = std::hypot(camAfter.x - camBefore.x, camAfter.y - camBefore.y);
		const double off = std::hypot(camAfter.x - world.x, camAfter.y - world.y);
		check(onRadar && moved > 50.0 && off < 30.0,
			fmt("a left click on the radar at (%d, %d) moves the camera from (%.0f, %.0f) to (%.0f, %.0f), the radar's world point (%.0f, %.0f)",
				pixel.x, pixel.y, camBefore.x, camBefore.y, camAfter.x, camAfter.y, world.x, world.y));
		check(TheInGameUI->getSelectCount() == 0, "the radar click selected nothing");
	}

	// --- The wheel: WHEEL_DELTA units; away from the user zooms in -----------
	{
		// (The map starts at the largest height above the ground: in first.)
		const Real before = TheTacticalView->getHeightAboveGround();
		pushMotion(400.0f, 200.0f);
		pushWheel(2.0f, 400.0f, 200.0f);
		frames(3);
		const Real in = TheTacticalView->getHeightAboveGround();
		pushWheel(-1.0f, 400.0f, 200.0f);
		frames(3);
		const Real out = TheTacticalView->getHeightAboveGround();
		// LookAtTranslator: each notch (spin 1) is -ZoomHeightPerSecond (10) of height.
		check(std::fabs((before - in) - 20.0f) < 0.01f && std::fabs((out - in) - 10.0f) < 0.01f,
			fmt("the wheel zooms by notches: two away from the user lower the camera by 20 (%.2f -> %.2f), one towards raises it by 10 "
				"(%.2f)", before, in, out));
	}

	// --- The keyboard: the right arrow scrolls the view right -------------------
	// (Batch 41: counted in frames, not compared as distances. The scroll a
	// frame makes is the frame's time over the engine's base frame time
	// (LookAtTranslator, FramePacer's ratio), and the camera settles its
	// height and pivot by time after a scroll: distances in a fixed number of
	// frames follow the machine's load, and the old distance checks failed
	// twice under load (batches 39b, 40). What the key does is counted in
	// frames: held, the scroll state on and its amount rightward until the
	// old centre moved; released, the state off and the amount zero within
	// three frames (the key's way from SDL's queue through the keyboard and
	// the message stream to LookAtTranslator: 3 in every run, any load), and
	// staying so.)
	{
		const auto scrollingRight = [] {
			const Coord2D a = TheInGameUI->getScrollAmount();
			return TheInGameUI->isScrolling() && a.x > 0.0f && a.y == 0.0f;
		};
		const auto stopped = [] {
			const Coord2D a = TheInGameUI->getScrollAmount();
			return !TheInGameUI->isScrolling() && a.x == 0.0f && a.y == 0.0f;
		};
		const Coord3D camBefore = TheTacticalView->getPosition();
		ICoord2D centerBefore = { 0, 0 }, centerAfter = { 0, 0 };
		TheTacticalView->worldToScreen(&camBefore, &centerBefore);
		pushKey(SDL_SCANCODE_RIGHT, true);
		int heldFrames = 0, rightFrames = 0;
		const bool moved = framesUntil([&] {
			rightFrames += scrollingRight() ? 1 : 0;
			ICoord2D c = { 0, 0 };
			TheTacticalView->worldToScreen(&camBefore, &c);
			return c.x < centerBefore.x - 40;
		}, 600, &heldFrames);
		const bool stillHeld = scrollingRight();
		pushKey(SDL_SCANCODE_RIGHT, false);
		int releasedIn = 0;
		const bool released = framesUntil(stopped, 30, &releasedIn);
		int scrollFrames = 0;
		for (int i = 0; i < 10; ++i)
		{
			frames(1);
			scrollFrames += stopped() ? 0 : 1;
		}
		TheTacticalView->worldToScreen(&camBefore, &centerAfter);
		check(moved && stillHeld && rightFrames + 1 >= heldFrames && std::abs(centerAfter.y - centerBefore.y) < 10 && released && releasedIn <= 3
				&& scrollFrames == 0,
			fmt("the right arrow held scrolls right (the old centre (%.0f, %.0f) 40 pixels left on screen in %d frame(s), from (%d, %d) to (%d, %d); "
				"scrolling right in %d of them), and released stops the scroll within 3 frames (%d) for good (%d of 10 frames after "
				"still scrolling)", camBefore.x, camBefore.y, heldFrames, centerBefore.x, centerBefore.y, centerAfter.x, centerAfter.y, rightFrames,
				releasedIn, scrollFrames));
	}

	// --- A key held across a focus change (review of batch 38): the right
	// arrow down, the focus lost (the key's release goes to another window),
	// the focus back without the release: the view must not keep scrolling.
	// (The focus change dropped the queued keys and released only the
	// modifiers; LookAtTranslator keeps its own arrow state.) Counted in
	// frames (batch 41, as above): latched, the scroll state stays on and
	// its amount rightward every frame.
	{
		const auto scrollingRight = [] {
			const Coord2D a = TheInGameUI->getScrollAmount();
			return TheInGameUI->isScrolling() && a.x > 0.0f;
		};
		const auto stopped = [] {
			const Coord2D a = TheInGameUI->getScrollAmount();
			return !TheInGameUI->isScrolling() && a.x == 0.0f && a.y == 0.0f;
		};
		pushKey(SDL_SCANCODE_RIGHT, true);
		int heldIn = 0;
		const bool scrolled = framesUntil(scrollingRight, 30, &heldIn);
		frames(2);
		const bool stillScrolling = scrollingRight();
		pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_LOST);
		frames(2);
		pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED);
		int stoppedIn = 0;
		const bool released = framesUntil(stopped, 30, &stoppedIn);
		int scrollFrames = 0;
		for (int i = 0; i < 30; ++i)
		{
			frames(1);
			scrollFrames += stopped() ? 0 : 1;
		}
		check(scrolled && stillScrolling && released && scrollFrames == 0 && TheGameEngine->isActive(),
			fmt("an arrow held while the focus goes and comes back (no release seen): released, the scroll stops (scrolling right after %d "
				"frame(s) held; stopped %d frame(s) after the focus came back; %d of the 30 frames after still scrolling)", heldIn, stoppedIn,
				scrollFrames));
		// (A late release is harmless.)
		pushKey(SDL_SCANCODE_RIGHT, false);
		frames(2);
	}

	// --- Text: SDL's text input reaches a text entry as GWM_IME_CHAR ----------
	// (A skirmish has no chat: CommandXlat opens it in multiplayer games only;
	// the in-game chat window is shown directly, as ToggleInGameChat would.)
	{
		ShowInGameChat(TRUE);
		frames(3);
		GameWindow *entry = windowNamed("InGameChat.wnd:TextEntryChat");
		GameWindow *attached = TheIMEManager ? TheIMEManager->getWindow() : nullptr;
		check(entry && !entry->winIsHidden() && attached == entry && window->isTextInputOn(),
			fmt("the chat's text entry shown and holding the IME manager's attachment: SDL's text input on (%d)", int(window->isTextInputOn())));
		const int sentBefore = window->getCharactersSent();
		pushText("gg \xC3\xA9");	// "gg e-acute": UTF-8 to code points
		frames(2);
		UnicodeString text = entry ? GadgetTextEntryGetText(entry) : UnicodeString();
		check(window->getCharactersSent() - sentBefore == 4 && text.getLength() == 4 && text.getCharAt(0) == L'g' && text.getCharAt(3) == 0xE9,
			fmt("SDL_EVENT_TEXT_INPUT \"gg \\u00e9\" reaches the chat's text entry as GWM_IME_CHAR (%d character(s) sent, %d in the entry)",
				window->getCharactersSent() - sentBefore, text.getLength()));
		// A key typed: SDL sends its key down (to the keyboard) and its text
		// (to the entry); the entry takes characters from the text only (its
		// GWM_CHAR handles editing keys), so one character, as on Windows
		// (DirectInput's key and WM_CHAR's character).
		pushKey(SDL_SCANCODE_A, true);
		pushText("a");
		pushKey(SDL_SCANCODE_A, false);
		frames(2);
		pushKey(SDL_SCANCODE_BACKSPACE, true);
		pushKey(SDL_SCANCODE_BACKSPACE, false);
		frames(2);
		const UnicodeString edited = entry ? GadgetTextEntryGetText(entry) : UnicodeString();
		text = edited;
		check(text.getLength() == 4 && window->getCharactersSent() - sentBefore == 5,
			fmt("a key typed gives one character (its text), the backspace key (GWM_CHAR) removes it: %d in the entry", text.getLength()));
		// Closed without sending.
		if (entry)
			GadgetTextEntrySetText(entry, UnicodeString::TheEmptyString);
		HideInGameChat(TRUE);
		frames(2);
		GameWindow *still = TheIMEManager ? TheIMEManager->getWindow() : nullptr;
		check(!window->isTextInputOn(), fmt("with the chat closed SDL's text input is off again (the IME manager attached to %s, %s)",
			still == entry ? "the chat's entry" : still ? "another window" : "none", still && still->winIsHidden() ? "hidden" : "shown"));
	}

	// --- A resize of the window reaches the HWND (the GL window's handling) ----
	{
		int w1 = 0, h1 = 0, w2 = 0, h2 = 0;
		pushWindowEvent(SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED, 640, 480);
		frames(1);
		w3dnative::appClientSize(w1, h1);
		pushWindowEvent(SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED, width, height);
		frames(1);
		w3dnative::appClientSize(w2, h2);
		check(w1 == 640 && h1 == 480 && w2 == width && h2 == height,
			fmt("a pixel size event reaches the application HWND through the event loop (%d x %d, back to %d x %d)", w1, h1, w2, h2));
	}

	// --- A stretched window (review of batch 38): the GL device presents the
	// back buffer stretched over the window's pixels (D3D8's windowed rule),
	// so mouse positions in window pixels are scaled to the back buffer's;
	// a click where a control shows on the stretched window hits it.
	{
		SDL_Window *sdl = window->getWindow();
		const int bigW = width * 3 / 2, bigH = height * 3 / 2;
		SDL_SetWindowSize(sdl, int(windowUnits(float(bigW))), int(windowUnits(float(bigH))));
		int cw = 0, ch = 0;
		const bool resized = framesUntil([&] {
			SDL_SyncWindow(sdl);
			SDL_GetWindowSizeInPixels(sdl, &cw, &ch);
			return cw == bigW && ch == bigH;
		}, 30);
		frames(2);
		const float fx = float(cw) / float(width), fy = float(ch) / float(height);
		pushMotion((400.0f + 0.5f) * fx, (300.0f + 0.5f) * fy);
		frames(2);
		const ICoord2D pos = TheMouse->getMouseStatus()->pos;
		check(resized && pos.x == 400 && pos.y == 300,
			fmt("the window stretched to %d x %d: a motion to (%.1f, %.1f) in its coordinates is the back buffer's (400, 300): (%d, %d)", cw, ch,
				400.5f * fx, 300.5f * fy, pos.x, pos.y));
		if (radar && rw > 0 && rh > 0)
		{
			const ICoord2D pixel = { rx + rw * 3 / 4, ry + rh * 3 / 4 };
			Coord3D world = {};
			const bool onRadar = TheRadar->screenPixelToWorld(&pixel, &world);
			const Coord3D camBefore = TheTacticalView->getPosition();
			const float x = (float(pixel.x) + 0.5f) * fx, y = (float(pixel.y) + 0.5f) * fy;
			pushMotion(x, y);
			pushButton(SDL_BUTTON_LEFT, true, x, y);
			pushButton(SDL_BUTTON_LEFT, false, x, y);
			frames(4);
			const Coord3D camAfter = TheTacticalView->getPosition();
			const double off = std::hypot(camAfter.x - world.x, camAfter.y - world.y);
			check(onRadar && off < 30.0 && std::hypot(camAfter.x - camBefore.x, camAfter.y - camBefore.y) > 50.0,
				fmt("on the stretched window a click where the radar's point (%d, %d) shows (%.0f, %.0f) moves the camera there: (%.0f, %.0f), "
					"the radar's world point (%.0f, %.0f)", pixel.x, pixel.y, x, y, camAfter.x, camAfter.y, world.x, world.y));
		}
		SDL_SetWindowSize(sdl, int(windowUnits(float(width))), int(windowUnits(float(height))));
		framesUntil([&] {
			SDL_SyncWindow(sdl);
			SDL_GetWindowSizeInPixels(sdl, &cw, &ch);
			return cw == width && ch == height;
		}, 30);
		frames(2);
		pushMotion(400.5f, 300.5f);
		frames(2);
		const ICoord2D back = TheMouse->getMouseStatus()->pos;
		check(cw == width && ch == height && back.x == 400 && back.y == 300,
			fmt("the window back at %d x %d: a motion to (400.5, 300.5) is (400, 300) again: (%d, %d)", cw, ch, back.x, back.y));
	}

	// --- Focus lost: inactive, motion ignored -----------------------------------
	{
		pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_LOST);
		frames(2);
		const ICoord2D pos = TheMouse->getMouseStatus()->pos;
		pushMotion(10.0f, 10.0f);
		frames(2);
		const ICoord2D still = TheMouse->getMouseStatus()->pos;
		check(!TheGameEngine->isActive() && still.x == pos.x && still.y == pos.y,
			fmt("focus lost: the engine inactive, a motion ignored (mouse at (%d, %d), was (%d, %d))", still.x, still.y, pos.x, pos.y));
		pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED);
		frames(2);
	}
	return s_failures;
}

int checkCursor()
{
	s_failures = 0;
	W3DNativeMouse *mouse = dynamic_cast<W3DNativeMouse *>(TheMouse);
	check(mouse != nullptr, "the engine's mouse is the native W3D mouse (W3DGameClient.h's shadow)");
	if (!mouse || !TheTacticalView || !TheInGameUI)
		return s_failures;
	const int width = TheDisplay->getWidth(), height = TheDisplay->getHeight();
	int expected = 0;
	for (int c = Mouse::FIRST_CURSOR; c < Mouse::NUM_MOUSE_CURSORS; ++c)
		if (!mouse->m_cursorInfo[c].textureName.isEmpty())
			expected += mouse->m_cursorInfo[c].numDirections > 1 ? mouse->m_cursorInfo[c].numDirections : 1;
	check(expected > 30 && mouse->getFilesLoaded() == expected && mouse->getFilesFailed() == 0,
		fmt("every cursor file Mouse.ini names decodes (Data\\Cursors, .ANI): %d of %d, %d failed", mouse->getFilesLoaded(), expected,
			mouse->getFilesFailed()));
	check(mouse->getDisplay() == W3DNativeMouse::DISPLAY_DRAWN, "SDL's offscreen driver (no OS cursor): the cursor is drawn into the frame");

	// The engine-drawn images are the files' (A8R8G8B8 textures, B, G, R, A
	// in memory): the attack cursor (red and white, unlike the white and
	// green ones the probes below show) read back from its texture.
	{
		const w3dnative::AniCursor *attack = mouse->getCursorFile(Mouse::ATTACK_OBJECT, 0);
		std::vector<uint8_t> back;
		Int w = 0, h = 0;
		const bool read = attack && mouse->readFrameTexture(Mouse::ATTACK_OBJECT, 0, 0, back, w, h);
		int redder = 0;
		for (size_t i = 0; attack && i + 3 < attack->frames[0].rgba.size(); i += 4)
			redder += attack->frames[0].rgba[i] > attack->frames[0].rgba[i + 2] + 40 ? 1 : 0;
		check(read && w == attack->frames[0].width && h == attack->frames[0].height && back == attack->frames[0].rgba && redder > 20,
			fmt("the attack cursor's texture holds its image, channels in order (%d pixels redder than blue)", redder));
	}

	// The camera back over the base, nothing selected, the window focused.
	pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED);
	Object *dozer = localObjectOfKind(KINDOF_DOZER);
	Object *base = localObjectOfKind(KINDOF_COMMANDCENTER);
	if (base)
		TheTacticalView->lookAt(base->getPosition());
	TheInGameUI->deselectAllDrawables();
	frames(3);
	ICoord2D dozerAt = { 0, 0 };
	const bool dozerOnScreen = dozer && screenOf(dozer, dozerAt);
	check(dozerOnScreen && TheMouse->getVisibility(), fmt("the dozer on screen again (%d, %d), the mouse visible", dozerAt.x, dozerAt.y));
	if (!dozerOnScreen)
		return s_failures;

	struct Probe
	{
		const char *where;
		float x, y;
		bool selectDozer;
	};
	const Probe probes[] = {
		{ "the ground, nothing selected", float(width) * 0.8f, float(height) * 0.15f, false },
		{ "the dozer, nothing selected", float(dozerAt.x), float(dozerAt.y), false },
		{ "the ground, the dozer selected", float(width) * 0.8f, float(height) * 0.15f, true },
		{ "the control bar, the dozer selected", float(width) * 0.5f, float(height) * 0.95f, true },
	};
	std::vector<Mouse::MouseCursor> seen;
	const w3dnative::CursorImage *firstImage = nullptr;
	bool imagesDiffer = false;
	for (const Probe &p : probes)
	{
		if (p.selectDozer && TheInGameUI->getSelectCount() == 0)
		{
			pushMotion(float(dozerAt.x), float(dozerAt.y));
			pushButton(SDL_BUTTON_LEFT, true, float(dozerAt.x), float(dozerAt.y));
			pushButton(SDL_BUTTON_LEFT, false, float(dozerAt.x), float(dozerAt.y));
			frames(3);
		}
		// The frame without the cursor there (the mouse elsewhere), then with it.
		const float awayX = p.x < width / 2 ? p.x + 200.0f : p.x - 200.0f;
		pushMotion(awayX, p.y);
		frames(3);
		const std::vector<uint8_t> away = grab();
		// (The engine's mouse-over hint, which picks the cursor over a unit,
		// comes a few frames after the mouse stopped.)
		pushMotion(p.x, p.y);
		frames(8);
		const std::vector<uint8_t> here = grab();
		const Mouse::MouseCursor engineCursor = TheMouse->getMouseCursor();
		const Mouse::MouseCursor shown = mouse->getShownCursor();
		const w3dnative::AniCursor *file = mouse->getCursorFile(shown, mouse->getShownDirection());
		const int frame = mouse->getDrawnFrame();
		const w3dnative::CursorImage *image = file && frame >= 0 && size_t(frame) < file->frames.size() ? &file->frames[size_t(frame)] : nullptr;
		const ICoord2D at = mouse->getDrawnAt();
		int opaque = 0, opaqueAway = 0;
		const double match = image ? cursorMatch(here, width, height, *image, at.x, at.y, &opaque) : 0.0;
		const double matchAway = image ? cursorMatch(away, width, height, *image, at.x, at.y, &opaqueAway) : 1.0;
		std::printf("input: cursor over %s: the engine's %s, shown %s (direction %d, frame %d) at (%d, %d), hot spot (%d, %d)\n", p.where,
			cursorName(engineCursor), cursorName(shown), mouse->getShownDirection(), frame, at.x, at.y, image ? image->hotX : -1,
			image ? image->hotY : -1);
		check(shown == engineCursor && image != nullptr && at.x == int(p.x) - image->hotX && at.y == int(p.y) - image->hotY,
			fmt("over %s the cursor drawn is the engine's (%s), its hot spot on the mouse", p.where, cursorName(engineCursor)));
		check(match >= 0.9 && matchAway < 0.5 && opaque > 20,
			fmt("over %s the frame shows the cursor's image there: %.0f%% of its %d opaque pixels (%.0f%% with the mouse away)", p.where,
				match * 100.0, opaque, matchAway * 100.0));
		savePng(fmt("w3d_cursor_%zu.png", seen.size()), here, width, height);
		seen.push_back(engineCursor);
		if (image && !firstImage)
			firstImage = image;
		else if (image && firstImage && image->rgba != firstImage->rgba)
			imagesDiffer = true;
	}
	check(seen.size() == 4 && seen[0] != seen[1] && seen[1] == Mouse::SELECTING && seen[2] == Mouse::MOVETO && seen[3] == Mouse::ARROW
			&& imagesDiffer,
		fmt("the cursor changes with what is under it: ground %s, a unit %s, ground with the dozer selected %s, the control bar %s "
			"(different images)", cursorName(seen.size() > 0 ? seen[0] : Mouse::NONE), cursorName(seen.size() > 1 ? seen[1] : Mouse::NONE),
			cursorName(seen.size() > 2 ? seen[2] : Mouse::NONE), cursorName(seen.size() > 3 ? seen[3] : Mouse::NONE)));

	// The tooltip (drawn by the mouse after the cursor, as W3DMouse::draw;
	// SDL3Mouse drew none): the mouse resting on the control bar, a tooltip
	// set without delay is drawn to the right of the cursor.
	{
		const int x = width / 2, y = height - 30;
		pushMotion(float(x), float(y));
		frames(3);
		const std::vector<uint8_t> before = grab();
		TheMouse->setCursorTooltip(UnicodeString(L"Native tooltip"), 0);
		int tipFrames = 0;
		double tipDiff = 0;
		framesUntil([&] {
			tipDiff = regionDifference(before, grab(), width, x + 20, y - 25, std::min(width, x + 140), std::min(height, y + 25));
			return tipDiff > 6.0;
		}, 60, &tipFrames);
		savePng("w3d_cursor_tooltip.png", grab(), width, height);
		check(tipDiff > 6.0, fmt("a tooltip is drawn beside the cursor (the region right of it changes by %.1f after %d frame(s))", tipDiff,
			tipFrames));
		TheMouse->setCursorTooltip(UnicodeString::TheEmptyString);
		frames(2);
	}

	// The scroll cursor's direction (W3DMouse::setCursorDirection): a drag
	// with the right button scrolls (the classic mouse settings); the cursor
	// is SCROLL, its file the one for the direction of the scroll (eight,
	// counted from the right, clockwise on screen).
	{
		TheInGameUI->deselectAllDrawables();
		const float x0 = float(width) * 0.5f, y0 = float(height) * 0.3f;
		pushMotion(x0, y0);
		frames(2);
		pushButton(SDL_BUTTON_RIGHT, true, x0, y0);
		frames(2);
		for (int i = 1; i <= 6; ++i)
		{
			pushMotion(x0 + 6.0f * i, y0 + 15.0f * i);
			frames(1);
		}
		frames(3);
		const bool scrolling = TheInGameUI->isScrolling();
		Coord2D amount = TheInGameUI->getScrollAmount();
		int expected = -1;
		if (amount.x || amount.y)
		{
			amount.normalize();
			const double theta = std::fmod(std::atan2(double(amount.y), double(amount.x)) + 2.0 * 3.14159265358979, 2.0 * 3.14159265358979);
			expected = int(theta / (2.0 * 3.14159265358979 / 8.0) + 0.5) % 8;
		}
		const std::vector<uint8_t> frame = grab();
		const w3dnative::AniCursor *file = mouse->getCursorFile(mouse->getShownCursor(), mouse->getShownDirection());
		const int f = mouse->getDrawnFrame();
		const ICoord2D at = mouse->getDrawnAt();
		int opaque = 0;
		const double match = file && f >= 0 ? cursorMatch(frame, width, height, file->frames[size_t(f)], at.x, at.y, &opaque) : 0.0;
		check(scrolling && mouse->getShownCursor() == Mouse::SCROLL && expected > 0 && mouse->getShownDirection() == expected && match >= 0.9,
			fmt("a right-button drag scrolls with the scroll cursor of its direction (scrolling %d, cursor %s, direction %d of the expected %d, "
				"%.0f%% of its pixels in the frame)", int(scrolling), cursorName(mouse->getShownCursor()), mouse->getShownDirection(), expected,
				match * 100.0));
		pushButton(SDL_BUTTON_RIGHT, false, x0 + 36.0f, y0 + 90.0f);
		frames(3);
	}

	// The channel order through the renderer (review of batch 38: the
	// texture check above reads back with the writer's own swap): a
	// synthetic cursor, its left half pure red and its right half pure blue,
	// put in place of the cursor shown over the control bar, must appear red
	// and blue in the frame read back.
	{
		TheInGameUI->deselectAllDrawables();
		pushMotion(float(width) * 0.5f, float(height) * 0.95f);
		frames(4);
		const Mouse::MouseCursor shownNow = mouse->getShownCursor();
		const Int direction = mouse->getShownDirection();
		w3dnative::AniCursor synthetic, previous;
		w3dnative::CursorImage image;
		image.width = image.height = 32;
		image.rgba.resize(32 * 32 * 4);
		for (int y = 0; y < 32; ++y)
			for (int x = 0; x < 32; ++x)
			{
				uint8_t *p = &image.rgba[(size_t(y) * 32 + x) * 4];
				p[0] = x < 16 ? 255 : 0, p[1] = 0, p[2] = x < 16 ? 0 : 255, p[3] = 255;
			}
		synthetic.frames.push_back(image);
		synthetic.sequence.push_back(0);
		synthetic.rates.push_back(0);
		const bool replaced = mouse->replaceCursorFile(shownNow, direction, synthetic, &previous);
		frames(3);
		const std::vector<uint8_t> frame = grab();
		const ICoord2D at = mouse->getDrawnAt();
		int red = 0, blue = 0, n = 0;
		for (int y = 2; y < 30; ++y)
			for (int x = 2; x < 14; ++x, ++n)
			{
				const int lx = at.x + x, rxp = at.x + 16 + x, sy = at.y + y;
				if (lx < 0 || rxp >= width || sy < 0 || sy >= height)
					continue;
				const uint8_t *l = &frame[(size_t(sy) * width + lx) * 4], *r = &frame[(size_t(sy) * width + rxp) * 4];
				red += (l[0] > 200 && l[2] < 50) ? 1 : 0;
				blue += (r[2] > 200 && r[0] < 50) ? 1 : 0;
			}
		check(replaced && mouse->getDrawnFrame() == 0 && n > 0 && red >= n * 9 / 10 && blue >= n * 9 / 10,
			fmt("a synthetic red | blue cursor (in place of %s) is drawn red | blue in the frame: %d and %d of %d pixels", cursorName(shownNow), red,
				blue, n));
		mouse->replaceCursorFile(shownNow, direction, previous);
		frames(2);
	}

	// W3DMouse's rule: a cursor set between frames is shown from the next
	// frame drawn (the OS cursor changes once a frame, against flicker).
	{
		const Mouse::MouseCursor before = mouse->getShownCursor();
		const Mouse::MouseCursor other = before == Mouse::CROSS ? Mouse::ARROW : Mouse::CROSS;
		TheMouse->setCursor(other);
		const Mouse::MouseCursor right = mouse->getShownCursor();
		// (Drawing it is the frame's: W3DDisplay::draw calls the mouse's draw
		// inside the scene; the engine's hover may pick another cursor first.)
		check(right == before && TheMouse->getMouseCursor() == other,
			fmt("a cursor set between frames (%s) is recorded, not shown until the next draw (shown %s, was %s)", cursorName(other),
				cursorName(right), cursorName(before)));
		frames(3);
	}

	// Hidden (the engine's setVisibility): not drawn; shown again.
	TheMouse->setVisibility(FALSE);
	frames(2);
	check(!mouse->isCursorShown() && mouse->getDrawnFrame() < 0, "the mouse made invisible: no cursor drawn");
	TheMouse->setVisibility(TRUE);
	frames(2);
	check(mouse->isCursorShown() && mouse->getDrawnFrame() >= 0, "visible again: drawn");

	// The OS display: the shown cursor is SDL's animated colour cursor of the
	// same file, nothing drawn into the frame.
	mouse->setDisplay(W3DNativeMouse::DISPLAY_OS);
	frames(2);
	SDL_Cursor *os = mouse->getOSCursor(mouse->getShownCursor(), mouse->getShownDirection());
	check(os != nullptr && SDL_GetCursor() == os && SDL_CursorVisible() && mouse->getDrawnFrame() < 0,
		fmt("the OS display: SDL's cursor is the %s file's (%p; SDL's %p), shown (%d), none drawn (%d)", cursorName(mouse->getShownCursor()),
			(void *)os, (void *)SDL_GetCursor(), int(SDL_CursorVisible()), mouse->getDrawnFrame()));
	// SDL failing to show a cursor in the OS display (review of batch 38: the
	// OS cursor was hidden and nothing drawn, the creation tried again every
	// frame): the cursor is drawn by the engine instead, the creation not
	// tried again; SDL_SetCursor failing the same.
	{
		struct Case
		{
			W3DNativeMouse::InjectedFailure failure;
			const char *what;
		};
		const Case cases[] = { { W3DNativeMouse::INJECT_CREATE, "SDL's cursor creation fails" },
			{ W3DNativeMouse::INJECT_SET, "SDL_SetCursor fails" } };
		for (const Case &c : cases)
		{
			mouse->forgetOSCursors();
			mouse->injectOSFailure(c.failure);
			const int before = mouse->getOSCursorAttempts();
			// Drawn in the very frame SDL failed in (no frame without a cursor).
			frames(1);
			const bool sameFrame = mouse->isCursorShown() && mouse->isShownDrawn() && mouse->getDrawnFrame() >= 0;
			check(sameFrame, fmt("the OS display, %s: the cursor drawn in the frame SDL failed in (shown %d, drawn %d, frame %d)", c.what,
				int(mouse->isCursorShown()), int(mouse->isShownDrawn()), mouse->getDrawnFrame()));
			const float x = float(width) * 0.8f, y = float(height) * 0.15f;
			pushMotion(x, y);
			frames(6);
			const int attempts = mouse->getOSCursorAttempts() - before;
			frames(10);
			const int retried = mouse->getOSCursorAttempts() - before - attempts;
			const std::vector<uint8_t> frame = grab();
			const w3dnative::AniCursor *file = mouse->getCursorFile(mouse->getShownCursor(), mouse->getShownDirection());
			const int f = mouse->getDrawnFrame();
			const ICoord2D at = mouse->getDrawnAt();
			int opaque = 0;
			const double match = file && f >= 0 ? cursorMatch(frame, width, height, file->frames[size_t(f)], at.x, at.y, &opaque) : 0.0;
			check(mouse->getDisplay() == W3DNativeMouse::DISPLAY_OS && mouse->isCursorShown() && mouse->isShownDrawn() && f >= 0 && match >= 0.9
					&& !SDL_CursorVisible() && attempts >= 1 && retried == 0,
				fmt("the OS display, %s: the %s cursor drawn by the engine instead (frame %d, %.0f%% of its pixels in the frame; OS cursor "
					"visible %d), %d creation(s), %d more in 10 frames", c.what, cursorName(mouse->getShownCursor()), f, match * 100.0,
					int(SDL_CursorVisible()), attempts, retried));
		}
		mouse->injectOSFailure(W3DNativeMouse::INJECT_NONE);
		mouse->forgetOSCursors();
		frames(2);
		SDL_Cursor *again = mouse->getOSCursor(mouse->getShownCursor(), mouse->getShownDirection());
		check(again != nullptr && SDL_GetCursor() == again && SDL_CursorVisible() && !mouse->isShownDrawn() && mouse->getDrawnFrame() < 0,
			"SDL working again: the OS cursor shown, none drawn");
	}
	mouse->setDisplay(W3DNativeMouse::DISPLAY_DRAWN);
	frames(2);
	check(!SDL_CursorVisible() && mouse->getDrawnFrame() >= 0, "drawn again: the OS cursor hidden");
	TheInGameUI->deselectAllDrawables();
	frames(2);
	return s_failures;
}

/// Where a gadget's text is drawn (batch 41): its DisplayString's size
/// (after the menu's draw set its word wrap) placed as the gadget's draw
/// function places it (W3DCheckBox.cpp: the box's height right of the left
/// edge, centred vertically; W3DPushButton.cpp / W3DRadioButton.cpp:
/// centred, a shortcut button's at the top left; W3DStaticText.cpp: centred
/// or after the margins, clipped to the window). False for a window without
/// text or of another kind.
struct TextBox
{
	std::string name, text;
	Int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

bool textBox(GameWindow *w, TextBox &box)
{
	const UnsignedInt style = w->winGetStyle();
	DisplayString *text = nullptr;
	const TextData *data = nullptr;
	if (style & GWS_STATIC_TEXT)
	{
		data = static_cast<const TextData *>(w->winGetUserData());
		text = data ? data->text : nullptr;
	}
	else if (style & (GWS_CHECK_BOX | GWS_PUSH_BUTTON | GWS_RADIO_BUTTON))
		text = w->winGetInstanceData()->getTextDisplayString();
	if (!text || text->getTextLength() == 0)
		return false;
	Int x = 0, y = 0, sx = 0, sy = 0, tw = 0, th = 0;
	w->winGetScreenPosition(&x, &y);
	w->winGetSize(&sx, &sy);
	text->getSize(&tw, &th);
	if (style & GWS_CHECK_BOX)
	{
		box.x0 = x + sy;
		box.y0 = y + sy / 2 - th / 2;
	}
	else if (style & GWS_STATIC_TEXT)
	{
		box.x0 = data->centered ? x + sx / 2 - tw / 2 : x + data->leftMargin;
		box.y0 = data->centeredVertically ? y + sy / 2 - th / 2 : y + data->topMargin;
	}
	else if ((style & GWS_PUSH_BUTTON) && BitIsSet(w->winGetStatus(), WIN_STATUS_SHORTCUT_BUTTON))
	{
		box.x0 = x + 2;
		box.y0 = y;
	}
	else
	{
		box.x0 = x + sx / 2 - tw / 2;
		box.y0 = y + sy / 2 - th / 2;
	}
	box.x1 = box.x0 + tw;
	box.y1 = box.y0 + th;
	if (style & GWS_STATIC_TEXT)
	{
		box.x0 = std::max(box.x0, x), box.y0 = std::max(box.y0, y);
		box.x1 = std::min(box.x1, x + sx), box.y1 = std::min(box.y1, y + sy);
	}
	AsciiString narrow;
	narrow.translate(text->getText());
	box.text = narrow.str();
	const AsciiString name = TheNameKeyGenerator->keyToName(NameKeyType(w->winGetWindowId()));
	box.name = name.isEmpty() ? "(unnamed)" : name.str();
	return box.x1 > box.x0 && box.y1 > box.y0;
}

/// Every pair of sibling gadgets below PARENT (shown ones) whose texts'
/// boxes overlap, as "a | b" lines; COUNT counts the boxes looked at.
void textOverlaps(GameWindow *parent, std::vector<std::string> &out, int &count)
{
	std::vector<TextBox> boxes;
	for (GameWindow *c = parent->winGetChild(); c; c = c->winGetNext())
	{
		if (!shown(c))
			continue;
		TextBox b;
		if (textBox(c, b))
			boxes.push_back(b);
		textOverlaps(c, out, count);
	}
	count += int(boxes.size());
	for (size_t i = 0; i < boxes.size(); ++i)
		for (size_t j = i + 1; j < boxes.size(); ++j)
		{
			const TextBox &a = boxes[i], &b = boxes[j];
			if (a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1)
				out.push_back(fmt("%s \"%s\" (%d, %d)-(%d, %d) | %s \"%s\" (%d, %d)-(%d, %d)", a.name.c_str(), a.text.c_str(), a.x0, a.y0,
					a.x1, a.y1, b.name.c_str(), b.text.c_str(), b.x0, b.y0, b.x1, b.y1));
		}
}

const char *detailRenderer()
{
	const char *gpu = std::getenv("RTS_W3D_TEST_GPU_RENDERER");
	if (gpu && *gpu)
		return gpu;
#if defined(__APPLE__)
	if (!std::getenv("RTS_W3D_ANY_DRIVER"))
		return "llvmpipe, the tests' stand-in";
#endif
	return nullptr;
}

float windowUnits(float pixels)
{
	SDL_Window *w = SDL_GetWindowFromID(windowId());
	const float density = w ? SDL_GetWindowPixelDensity(w) : 1.0f;
	return density > 0.0f ? pixels / density : pixels;
}

void applyDetailHooks()
{
	if (const char *gpu = detailRenderer())
	{
		d3d8shim::setTestAdapterRenderer(gpu);
		std::printf("input: detail hook: the adapter named \"Render backend OpenGL (%s)\" (RTS_W3D_TEST_GPU_RENDERER)\n", gpu);
	}
	if (const char *mhz = std::getenv("RTS_W3D_TEST_CPU_MHZ"); mhz && *mhz)
	{
		rtsNativeLodTestClock(Int(std::atoi(mhz)));
		std::printf("input: detail hook: the CPU clock measured as %d MHz (RTS_W3D_TEST_CPU_MHZ)\n", std::atoi(mhz));
	}
}

int checkDetailSweep(const char *list)
{
	s_failures = 0;
	struct Cpu
	{
		std::string vendor, cls;
		unsigned signature;
	};
	std::vector<Cpu> cpus;
	for (std::string rest = list ? list : ""; !rest.empty();)
	{
		const size_t comma = rest.find(',');
		const std::string item = rest.substr(0, comma);
		rest = comma == std::string::npos ? std::string() : rest.substr(comma + 1);
		const size_t a = item.find(':'), b = a == std::string::npos ? a : item.find(':', a + 1);
		if (b == std::string::npos)
		{
			check(false, fmt("RTS_W3D_DETAIL_SWEEP's entry \"%s\" is VENDOR:SIGNATURE:CLASS", item.c_str()));
			continue;
		}
		cpus.push_back({ item.substr(0, a), item.substr(b + 1), unsigned(std::strtoul(item.substr(a + 1, b - a - 1).c_str(), nullptr, 0)) });
	}
	check(!cpus.empty() && TheGameLODManager, fmt("the sweep names %d CPU(s), GameLOD's manager exists", int(cpus.size())));
	if (cpus.empty() || !TheGameLODManager)
		return s_failures;
	const char *const gpu = "NVIDIA GeForce RTX 3090/PCIe/SSE2";
#if defined(__APPLE__)
	const char *const software = "llvmpipe, the tests' stand-in";	// (batch 53: the renderer there is a GPU)
#else
	const char *const software = nullptr;	// the tests' own renderer, llvmpipe
#endif
	// The clocks cpudetect might measure: none (arm64), low TSC rates, the
	// host's own (-1: cpudetect's measurement left in place).
	const Int clocks[] = { 0, 400, 800, 1200, 1315, 2400, -1 };
	GameLODManager *const real = TheGameLODManager;
	int runs = 0, wrong = 0;
	for (const Cpu &cpu : cpus)
	{
		rtsNativeCpuTestSignature(cpu.vendor.c_str(), cpu.signature);
		// cpudetect's own class (testMinimumRequirements' three tests, before
		// the shadow maps XX), checked against the sweep's: the hook took.
		const CPUDetectClass::ProcessorManufacturerType maker = CPUDetectClass::Get_Processor_Manufacturer();
		const char *cls = "XX";
		if (maker == CPUDetectClass::MANUFACTURER_AMD && CPUDetectClass::Get_AMD_Processor() >= CPUDetectClass::AMD_PROCESSOR_ATHLON_025)
			cls = "K7";
		if (maker == CPUDetectClass::MANUFACTURER_INTEL && CPUDetectClass::Get_Intel_Processor() >= CPUDetectClass::INTEL_PROCESSOR_PENTIUM_III_MODEL_7)
			cls = "P3";
		if (maker == CPUDetectClass::MANUFACTURER_INTEL && CPUDetectClass::Get_Intel_Processor() >= CPUDetectClass::INTEL_PROCESSOR_PENTIUM4)
			cls = "P4";
		check(cpu.cls == cls, fmt("%s 0x%05X: cpudetect classes it %s (its Intel type %d, AMD type %d: family %u, model nibble %u), the sweep "
			"expects %s", cpu.vendor.c_str(), cpu.signature, cls, int(CPUDetectClass::Get_Intel_Processor()), int(CPUDetectClass::Get_AMD_Processor()),
			(cpu.signature >> 8) & 0xFu, (cpu.signature >> 4) & 0xFu, cpu.cls.c_str()));
		for (const bool hardware : { true, false })
			for (const Int clock : clocks)
			{
				rtsNativeLodTestClock(clock);
				d3d8shim::setTestAdapterRenderer(hardware ? gpu : software);
				CpuType type = XX;
				Int freq = -1;
				testMinimumRequirements(nullptr, &type, &freq, nullptr, nullptr, nullptr, nullptr);
				// A new install each time: no IdealStaticGameLOD, no StaticGameLOD.
				{
					OptionPreferences prefs;
					prefs.erase("IdealStaticGameLOD");
					prefs.erase("StaticGameLOD");
					prefs.write();
				}
				// GameLOD's own init (its INI files: the presets, ReallyLowMHz, which
				// it stores through TheGameLODManager) and recommendation, in a
				// manager of the sweep's; the engine's own one back afterwards.
				GameLODManager *fresh = new GameLODManager;
				TheGameLODManager = fresh;
				fresh->init();
				const StaticGameLODLevel level = fresh->getRecommendedStaticLODLevel();
				const bool reallyLow = fresh->isReallyLowMHz();
				TheGameLODManager = real;
				delete fresh;
				++runs;
				const StaticGameLODLevel expect = hardware ? STATIC_GAME_LOD_HIGH : STATIC_GAME_LOD_LOW;
				const bool ok = level == expect && !reallyLow && freq >= 3000 && (clock < 0 || clock >= 3000 || freq == 3000);
				std::printf("input: detail sweep: %s 0x%05X (cpudetect %s, GameLOD %d) clock %d MHz (%s) -> %d MHz, %s: recommended %d%s%s\n",
					cpu.vendor.c_str(), cpu.signature, cls, int(type), int(clock), clock < 0 ? "measured" : "the test's", int(freq),
					hardware ? "a GPU" : "llvmpipe", int(level), reallyLow ? ", really low MHz" : "", ok ? "" : "  <- WRONG");
				if (!ok)
					++wrong;
			}
	}
	check(wrong == 0, fmt("the detail level over %d CPU signature(s), %d clocks each: High on a GPU's renderer, Low on llvmpipe (the retail "
		"unknown-chipset path), GameLOD's clock at least 3000 MHz and never \"really low\" (%d of %d run(s) wrong)", int(cpus.size()),
		int(sizeof(clocks) / sizeof(clocks[0])), wrong, runs));
	// The real CPU, the test's hooks as the environment set them.
	rtsNativeCpuTestSignature(nullptr, 0);
	d3d8shim::setTestAdapterRenderer(detailRenderer());
	const char *mhz = std::getenv("RTS_W3D_TEST_CPU_MHZ");
	rtsNativeLodTestClock(mhz && *mhz ? Int(std::atoi(mhz)) : -1);
	return s_failures;
}

int checkMenu()
{
	s_failures = 0;
	const int width = TheDisplay ? TheDisplay->getWidth() : 0, height = TheDisplay ? TheDisplay->getHeight() : 0;
	pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED);
	frames(2);
	GameWindow *solo = windowNamed("MainMenu.wnd:ButtonSinglePlayer");
	GameWindow *options = windowNamed("MainMenu.wnd:ButtonOptions");
	GameWindow *exitButton = windowNamed("MainMenu.wnd:ButtonExit");
	GameWindow *multi = windowNamed("MainMenu.wnd:ButtonMultiplayer");
	int waited = 0;
	// With the shell map the menu waits, hidden, for the mouse to move more
	// than 20 pixels (or a key: MainMenuInput); without it, it shows at once.
	const bool hiddenFirst = !shown(solo);
	pushMotion(float(width) * 0.3f, float(height) * 0.5f);
	frames(2);
	pushMotion(float(width) * 0.3f + 60.0f, float(height) * 0.5f + 40.0f);
	frames(2);
	// (Seconds of real time: 120, well inside ctest's 900 s; batch 38 had 3000.)
	const bool ready = framesUntilSeconds([&] { return shown(solo) && shown(options) && shown(exitButton) && settled(); },
		120.0, &waited);
	// The shell map behind the menu: its drawables, animated (two frames ten
	// apart differ in the left half, where no menu window lies).
	int drawables = 0;
	for (Drawable *d = TheGameClient ? TheGameClient->firstDrawable() : nullptr; d; d = d->getNextDrawable())
		++drawables;
	const std::vector<uint8_t> first = grab();
	frames(10);
	const std::vector<uint8_t> later = grab();
	const double motion = regionDifference(first, later, width, 60, 120, width / 2, height - 60);
	std::printf("input: menu: the top screen %s, game mode %d, %d drawable(s), %d frame(s) waited for the buttons, the background's "
		"mean change over 10 frames %.1f\n", topScreen().c_str(), TheGameLogic ? int(TheGameLogic->getGameMode()) : -1, drawables, waited,
		motion);
	std::printf("input: menu: shell map %s (%s), static LOD %d, memory passed %d, CPU %d MHz (really low: %d), RAM %llu bytes\n",
		TheGlobalData->m_shellMapOn ? "on" : "off", TheGlobalData->m_shellMapName.str(),
		TheGameLODManager ? int(TheGameLODManager->getStaticLODLevel()) : -1, TheGameLODManager ? int(TheGameLODManager->didMemPass()) : -1,
		int(CPUDetectClass::Get_Processor_Speed()), TheGameLODManager ? int(TheGameLODManager->isReallyLowMHz()) : -1,
		(unsigned long long)CPUDetectClass::Get_Total_Physical_Memory());
	// The detail level a new install is given (batch 41: the native shadow of
	// W3DShaderManager.cpp's testMinimumRequirements): High on a GPU's GL
	// renderer, Low on a software rasterizer (the tests' llvmpipe); the run's
	// Options.ini is new, so the level set is the recommended one. Batch 41b
	// (the review: every test ran on llvmpipe, the High branch never): the
	// renderer the adapter names may be the test's (RTS_W3D_TEST_GPU_RENDERER,
	// applyDetailHooks: a GPU's), and the clock measured (RTS_W3D_TEST_CPU_MHZ:
	// 0 as on arm64, 1200 as a low base clock); GameLOD's clock is never
	// "really low" natively (the shell map would be turned off).
	{
		const w3dnative::DeviceReport report = w3dnative::deviceReport();
		const char *hook = detailRenderer();
		const std::string renderer = hook && *hook ? hook : report.renderer;
		const std::string description = "Render backend OpenGL (" + renderer + ")";
		const bool hardware = d3d8shim::hardwareRenderer("rb_gl", description.c_str());
		const Int recommended = TheGameLODManager ? Int(TheGameLODManager->getRecommendedStaticLODLevel()) : -2;
		const Int level = TheGameLODManager ? Int(TheGameLODManager->getStaticLODLevel()) : -2;
		const bool expectHigh = hardware && !std::getenv("RTS_W3D_OPTIONS_INI");
		const std::string whose = hook && *hook ? " (the test's; the device's \"" + report.renderer + "\")" : std::string();
		std::printf("input: menu: detail: renderer \"%s\"%s (%s), recommended %d, static %d\n", renderer.c_str(), whose.c_str(),
			hardware ? "hardware" : "software", int(recommended), int(level));
		check(recommended == (expectHigh ? STATIC_GAME_LOD_HIGH : STATIC_GAME_LOD_LOW) && level == recommended,
			fmt("the detail level is %s on %s's renderer, %s (recommended %d, set %d)", expectHigh ? "High" : "Low",
				hardware ? "a GPU" : "a software rasterizer", std::getenv("RTS_W3D_OPTIONS_INI") ? "as the Options.ini given names it" : "a new install",
				int(recommended), int(level)));
		check(TheGameLODManager && !TheGameLODManager->isReallyLowMHz(), fmt("GameLOD's CPU clock is not \"really low\" (cpudetect's %d MHz%s)",
			int(CPUDetectClass::Get_Processor_Speed()), std::getenv("RTS_W3D_TEST_CPU_MHZ") ? ", the test's clock in its place" : ""));
		if (std::getenv("RTS_W3D_TEST_GPU_RENDERER"))
			check(hardware, "the test's renderer (RTS_W3D_TEST_GPU_RENDERER) is a GPU's: the High branch is what runs");
	}
	check(TheShell && TheShell->isShellActive() && topIs("MainMenu.wnd") && drawables > 50 && motion > 1.0,
		"the shell is active with the main menu on top, the shell map's battle drawn and moving behind it");
	check(!TheGlobalData->m_shellMapOn || hiddenFirst, "with the shell map the main menu's buttons wait hidden for the mouse");
	check(ready && shown(multi), fmt("the main menu's buttons are shown (solo play, multiplayer, options, exit) and its animation finished "
		"(shown: %d %d %d %d; shell animation finished %d, transitions finished %d)", int(shown(solo)), int(shown(multi)), int(shown(options)),
		int(shown(exitButton)), int(TheShell && TheShell->isAnimFinished()), int(!TheTransitionHandler || TheTransitionHandler->isFinished())));
	const std::vector<uint8_t> menu = grab();
	savePng("w3d_menu.png", menu, width, height);
	if (!ready || !TheMouse)
		return s_failures;

	// Hovering a button highlights it (the window manager's mouse-over
	// state, drawn with the button's highlight images).
	{
		const ICoord2D c = centreOf(options);
		pushMotion(float(width) * 0.25f, float(height) * 0.9f);
		frames(3);
		const bool before = BitIsSet(options->winGetInstanceData()->getState(), WIN_STATE_HILITED);
		const std::vector<uint8_t> away = grab();
		pushMotion(float(c.x), float(c.y));
		frames(3);
		const bool after = BitIsSet(options->winGetInstanceData()->getState(), WIN_STATE_HILITED);
		Int x = 0, y = 0, w = 0, h = 0;
		options->winGetScreenPosition(&x, &y);
		options->winGetSize(&w, &h);
		// The button's left part (the cursor, drawn into the frame, is at its
		// centre); the highlight fades in over some frames.
		std::vector<uint8_t> over;
		double diff = 0;
		framesUntilSeconds([&] {
			over = grab();
			diff = regionDifference(away, over, width, x + 2, y + 2, x + w / 3, y + h - 2);
			return diff > 3.0;
		}, 10.0);
		savePng("w3d_menu_hover.png", over, width, height);
		check(!before && after && diff > 3.0,
			fmt("the mouse over OPTIONS highlights it (state %d -> %d; its left third's mean difference %.1f per channel)", int(before),
				int(after), diff));
	}
	// OPTIONS shows the options layout over the main menu (the shell's own,
	// TheShell->getOptionsLayout), its BACK hides it.
	{
		click(options);
		GameWindow *parent = nullptr, *back = nullptr;
		const bool opened = framesUntilSeconds([&] {
			parent = windowNamed("OptionsMenu.wnd:OptionsMenuParent");
			back = windowNamed("OptionsMenu.wnd:ButtonBack");
			return shown(parent) && shown(back) && settled();
		}, 120.0, &waited);
		frames(10);
		savePng("w3d_menu_options.png", grab(), width, height);
		const ICoord2D backAt = back ? centreOf(back) : ICoord2D{ -1, -1 };
		check(opened, fmt("a click on OPTIONS shows the options menu (%d frame(s)); its BACK at (%d, %d)", waited, backAt.x, backAt.y));
		if (opened)
		{
			// No two sibling gadgets' texts overlap (batch 41: with the
			// bitmap font's old advances "Alternate Mouse Setup" ran into
			// "Double Click Guard"; the shim's font file named).
			std::vector<std::string> overlaps;
			int boxes = 0;
			textOverlaps(parent, overlaps, boxes);
			TextBox alternate, guard;
			GameWindow *alternateBox = windowNamed("OptionsMenu.wnd:CheckAlternateMouse");
			GameWindow *guardBox = windowNamed("OptionsMenu.wnd:CheckDoubleClickAttackMove");
			const bool both = alternateBox && guardBox && textBox(alternateBox, alternate) && textBox(guardBox, guard);
			const char *fontFile = std::getenv("RTS_NATIVE_FONT_DIR");
			std::printf("input: menu: options: %d text box(es), %d overlap(s); font directory %s; \"%s\" (%d, %d)-(%d, %d), \"%s\" (%d, %d)-(%d, %d)\n",
				boxes, int(overlaps.size()), fontFile ? fontFile : "(default search)", alternate.text.c_str(), alternate.x0, alternate.y0,
				alternate.x1, alternate.y1, guard.text.c_str(), guard.x0, guard.y0, guard.x1, guard.y1);
			for (const std::string &o : overlaps)
				std::printf("input: menu: options: overlap: %s\n", o.c_str());
			check(boxes >= 10 && overlaps.empty(),
				fmt("the options menu's %d gadget texts: no two siblings' overlap (%d do)%s", boxes, int(overlaps.size()),
					both ? fmt("; \"%s\" ends at x %d, \"%s\" starts at %d", alternate.text.c_str(), alternate.x1, guard.text.c_str(), guard.x0).c_str() : ""));
			click(back);
			// (Looked up again: the options layout may be destroyed, not hidden.)
			const bool returned = framesUntilSeconds([&] { return !shown(windowNamed("OptionsMenu.wnd:OptionsMenuParent")) && shown(options) && settled(); },
				120.0, &waited);
			check(returned, fmt("its BACK (CANCEL) closes it, the main menu's buttons again (%d frame(s))", waited));
		}
	}
	// SOLO PLAY opens its group (campaign, challenge, skirmish), BACK returns.
	{
		GameWindow *skirmish = windowNamed("MainMenu.wnd:ButtonSkirmish");
		GameWindow *back = windowNamed("MainMenu.wnd:ButtonSingleBack");
		click(solo);
		const bool opened = framesUntilSeconds([&] { return shown(skirmish) && shown(back) && settled(); }, 120.0, &waited);
		savePng("w3d_menu_solo.png", grab(), width, height);
		check(opened && !shown(multi), fmt("a click on SOLO PLAY shows its buttons (skirmish, back), the main ones gone (%d frame(s))", waited));
		if (opened)
		{
			click(back);
			const bool returned = framesUntilSeconds([&] { return shown(solo) && shown(multi) && settled(); }, 120.0, &waited);
			check(returned && !shown(skirmish), fmt("BACK returns to the main buttons (%d frame(s))", waited));
		}
	}
	// EXIT GAME (windowed: no confirmation) quits the engine.
	{
		check(!TheGameEngine->getQuitting(), "the engine is not quitting before EXIT GAME");
		click(exitButton);
		const bool quitting = framesUntilSeconds([&] { return TheGameEngine->getQuitting(); }, 120.0, &waited);
		check(quitting, fmt("a click on EXIT GAME quits the engine (windowed: no confirmation; %d frame(s))", waited));
	}
	return s_failures;
}

} // namespace w3dframe
