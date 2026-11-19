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

#include "Common/GameEngine.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Radar.h"
#include "Common/ThingTemplate.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/IMEManager.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Keyboard.h"
#include "GameClient/Mouse.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"

#include <SDL3/SDL.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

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
	e.motion.x = x;
	e.motion.y = y;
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
	e.button.x = x;
	e.button.y = y;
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
	e.wheel.mouse_x = x;
	e.wheel.mouse_y = y;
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

	// --- Focus (WM_ACTIVATEAPP / WM_SETFOCUS): the hidden window has none --------
	const bool activeBefore = TheGameEngine->isActive();
	pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED);
	frames(2);
	check(!activeBefore && TheGameEngine->isActive() && window->hasFocus(),
		fmt("focus gained: the engine becomes active (before %d, after %d)", int(activeBefore), int(TheGameEngine->isActive())));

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
	{
		const Coord3D camBefore = TheTacticalView->getPosition();
		ICoord2D centerBefore = { 0, 0 }, centerAfter = { 0, 0 };
		TheTacticalView->worldToScreen(&camBefore, &centerBefore);
		pushKey(SDL_SCANCODE_RIGHT, true);
		frames(10);
		pushKey(SDL_SCANCODE_RIGHT, false);
		frames(4);
		TheTacticalView->worldToScreen(&camBefore, &centerAfter);
		const Coord3D camAfter = TheTacticalView->getPosition();
		frames(5);
		const Coord3D camStopped = TheTacticalView->getPosition();
		check(centerAfter.x < centerBefore.x - 5 && std::abs(centerAfter.y - centerBefore.y) < 10
				&& std::hypot(camStopped.x - camAfter.x, camStopped.y - camAfter.y) < 0.5,
			fmt("the right arrow held for 10 frames scrolls right, and stops when released: the old centre (%.0f, %.0f) moved on screen from (%d, %d) to (%d, %d) (camera now "
				"(%.3f, %.3f), 5 frames later (%.3f, %.3f))", camBefore.x, camBefore.y, centerBefore.x, centerBefore.y, centerAfter.x, centerAfter.y, camAfter.x, camAfter.y,
				camStopped.x, camStopped.y));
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

} // namespace w3dframe
