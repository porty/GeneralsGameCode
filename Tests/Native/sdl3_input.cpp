// The SDL3 platform layer's window, keyboard and mouse (RTS_BUILD_SDL3_DEVICE)
// against the engine's Keyboard, Mouse, message stream, IME manager and audio
// mute, without a display: SDL's dummy video driver (SDL_VIDEO_DRIVER=dummy).
// Window events come from the driver where it makes them (focus and the cursor
// leaving on hide, entering and focus on show, resize, warp motion); input
// events are pushed into SDL's queue as the platform would deliver them.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Headless/headless_startup.h"
#include "Reference/xfer_crc_inputs.h"

#include "Common/AudioSettings.h"
#include "Common/AudioAffect.h"
#include "Common/AudioManagerDummy.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/LegacyUnicode.h"
#include "Common/MessageStream.h"
#include "Common/PlayerList.h"
#include "Common/SubsystemInterface.h"
#include "Common/Team.h"
#include "GameLogic/SidesList.h"
#include "GameClient/Display.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/IMEManager.h"

#include "SDL3Device/GameClient/SDL3Keyboard.h"
#include "SDL3Device/GameClient/SDL3Mouse.h"
#include "SDL3Device/GameClient/SDL3Window.h"

#include <SDL3/SDL.h>

#include <new>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {

int s_failures = 0;

void check(bool ok, const char *what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		++s_failures;
}

// A Display that draws nothing (the headless device's NullDisplay, without its W3D assets).
class TestDisplay : public Display
{
public:
	virtual void doSmartAssetPurgeAndPreload(const char *) override {}
#if defined(RTS_DEBUG)
	virtual void dumpAssetUsage(const char *) override {}
#endif
	virtual VideoBuffer *createVideoBuffer() override { return nullptr; }
	virtual void setClipRegion(IRegion2D *) override {}
	virtual Bool isClippingEnabled() override { return FALSE; }
	virtual void enableClipping(Bool) override {}
	virtual void setTimeOfDay(TimeOfDay) override {}
	virtual void createLightPulse(const Coord3D *, const RGBColor *, Real, Real, UnsignedInt, UnsignedInt) override {}
	virtual void drawLine(Int, Int, Int, Int, Real, UnsignedInt) override {}
	virtual void drawLine(Int, Int, Int, Int, Real, UnsignedInt, UnsignedInt) override {}
	virtual void drawOpenRect(Int, Int, Int, Int, Real, UnsignedInt) override {}
	virtual void drawFillRect(Int, Int, Int, Int, UnsignedInt) override {}
	virtual void drawRectClock(Int, Int, Int, Int, Int, UnsignedInt) override {}
	virtual void drawRemainingRectClock(Int, Int, Int, Int, Int, UnsignedInt) override {}
	virtual void drawImage(const Image *, Int, Int, Int, Int, Color, DrawImageMode) override {}
	virtual void drawScaledVideoBuffer(VideoBuffer *, VideoStreamInterface *) override {}
	virtual void drawVideoBuffer(VideoBuffer *, Int, Int, Int, Int) override {}
	virtual void setShroudLevel(Int, Int, CellShroudStatus) override {}
	virtual void clearShroud() override {}
	virtual void setBorderShroudLevel(UnsignedByte) override {}
#if defined(RTS_DEBUG)
	virtual void dumpModelAssets(const char *) override {}
#endif
	virtual void preloadModelAssets(AsciiString) override {}
	virtual void preloadTextureAssets(AsciiString) override {}
	virtual void takeScreenShot(ScreenshotFormat, Int) override {}
	virtual void toggleMovieCapture() override {}
	virtual void toggleLetterBox() override {}
	virtual void enableLetterBox(Bool) override {}
	virtual Real getAverageFPS() override { return 0.0f; }
	virtual Real getLow1PercentFPS() override { return 0.0f; }
	virtual Real getCurrentFPS() override { return 0.0f; }
	virtual Int getLastFrameDrawCalls() override { return 0; }
};

// A GameEngine for SDL3Window's engine side (setIsActive, getQuitting,
// setQuitting): nothing is created. It lives in static storage and is never
// destroyed (GameEngine's destructor tears down subsystems this test has not
// made), so neither the leak checker nor that destructor sees it.
class TestGameEngine : public GameEngine
{
protected:
	virtual LocalFileSystem *createLocalFileSystem() override { return nullptr; }
	virtual ArchiveFileSystem *createArchiveFileSystem() override { return nullptr; }
	virtual GameLogic *createGameLogic() override { return nullptr; }
	virtual GameClient *createGameClient() override { return nullptr; }
	virtual ModuleFactory *createModuleFactory() override { return nullptr; }
	virtual ThingFactory *createThingFactory() override { return nullptr; }
	virtual FunctionLexicon *createFunctionLexicon() override { return nullptr; }
	virtual Radar *createRadar(Bool) override { return nullptr; }
	virtual ParticleSystemManager *createParticleSystemManager(Bool) override { return nullptr; }
	virtual AudioManager *createAudioManager(Bool) override { return nullptr; }
};

alignas(TestGameEngine) unsigned char s_engineStorage[sizeof(TestGameEngine)];

GameEngine *makeTestEngine()
{
	// (SubsystemInterface's constructor would register it with TheSubsystemList.)
	SubsystemInterfaceList *saved = TheSubsystemList;
	TheSubsystemList = nullptr;
	GameEngine *engine = new (s_engineStorage) TestGameEngine;
	TheSubsystemList = saved;
	return engine;
}

int countMessages(GameMessage::Type type)
{
	int n = 0;
	for (GameMessage *m = TheMessageStream->getFirstMessage(); m; m = m->next())
		n += m->getType() == type ? 1 : 0;
	return n;
}

// The keyboard and mouse with their protected parts reachable.
struct TestKeyboard : SDL3Keyboard
{
	UnsignedByte read() { KeyboardIO k; getKey(&k); return k.key; }
	UnsignedShort statusOf(UnsignedByte key) const { return m_keyStatus[key].state; }
};

struct TestMouse : SDL3Mouse
{
	Bool absolute() const { return m_inputMovesAbsolute; }
	Int eventsThisFrame() const { return m_eventsThisFrame; }
	ICoord2D current() const { return m_currMouse.pos; }
	Int maxX() const { return m_maxX; }
};

UnsignedInt s_windowID = 0;

void pushKey(SDL_Scancode code, bool down, SDL_Keymod mod = SDL_KMOD_NONE, bool repeat = false, SDL_Keycode key = 0)
{
	SDL_Event e;
	SDL_zero(e);
	e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	e.key.windowID = s_windowID;
	e.key.scancode = code;
	e.key.key = key;
	e.key.mod = mod;
	e.key.down = down;
	e.key.repeat = repeat;
	SDL_PushEvent(&e);
}

void pushButton(Uint8 button, bool down, float x, float y, Uint8 clicks)
{
	SDL_Event e;
	SDL_zero(e);
	e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	e.button.windowID = s_windowID;
	e.button.button = button;
	e.button.down = down;
	e.button.clicks = clicks;
	e.button.x = x;
	e.button.y = y;
	SDL_PushEvent(&e);
}

void pushMotion(float x, float y)
{
	SDL_Event e;
	SDL_zero(e);
	e.type = SDL_EVENT_MOUSE_MOTION;
	e.motion.windowID = s_windowID;
	e.motion.x = x;
	e.motion.y = y;
	SDL_PushEvent(&e);
}

void pushWheel(float y, SDL_MouseWheelDirection direction, float x = 10.0f, float my = 10.0f)
{
	SDL_Event e;
	SDL_zero(e);
	e.type = SDL_EVENT_MOUSE_WHEEL;
	e.wheel.windowID = s_windowID;
	e.wheel.y = y;
	e.wheel.direction = direction;
	e.wheel.mouse_x = x;
	e.wheel.mouse_y = my;
	SDL_PushEvent(&e);
}

void pushWindowEvent(SDL_EventType type, UnsignedInt windowID)
{
	SDL_Event e;
	SDL_zero(e);
	e.type = type;
	e.window.windowID = windowID;
	SDL_PushEvent(&e);
}

void clearStream()
{
	while (GameMessage *m = TheMessageStream->getFirstMessage())
	{
		TheMessageStream->removeMessage(m);
		deleteInstance(m);
	}
}

// The first message of TYPE in the stream, null if none.
GameMessage *findMessage(GameMessage::Type type)
{
	for (GameMessage *m = TheMessageStream->getFirstMessage(); m; m = m->next())
		if (m->getType() == type)
			return m;
	return nullptr;
}

// The keys Keyboard::update produced this frame.
std::vector<KeyboardIO> frameKeys(Keyboard &keyboard)
{
	std::vector<KeyboardIO> keys;
	for (KeyboardIO *k = keyboard.getFirstKey(); k && k->key != KEY_NONE; ++k)
		keys.push_back(*k);
	return keys;
}

const KeyboardIO *findKey(const std::vector<KeyboardIO> &keys, UnsignedByte key, UnsignedShort stateBit)
{
	for (const KeyboardIO &k : keys)
		if (k.key == key && BitIsSet(k.state, stateBit))
			return &k;
	return nullptr;
}

std::vector<WideChar> s_received;

WindowMsgHandledType textInput(GameWindow *, UnsignedInt msg, WindowMsgData data1, WindowMsgData)
{
	if (msg == GWM_IME_CHAR)
		s_received.push_back(WideChar(data1));
	return MSG_HANDLED;
}

void testTables()
{
	// Every key KeyDefs.h names has a scan code (KEY_KANJI excepted: no SDL key).
	const UnsignedByte named[] = { KEY_KP0, KEY_KP1, KEY_KP2, KEY_KP3, KEY_KP4, KEY_KP5, KEY_KP6, KEY_KP7, KEY_KP8, KEY_KP9,
		KEY_KPDEL, KEY_KPSTAR, KEY_KPMINUS, KEY_KPPLUS, KEY_ESC, KEY_BACKSPACE, KEY_ENTER, KEY_SPACE, KEY_TAB, KEY_F1, KEY_F2,
		KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12, KEY_A, KEY_B, KEY_C, KEY_D, KEY_E,
		KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V,
		KEY_W, KEY_X, KEY_Y, KEY_Z, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_0, KEY_MINUS, KEY_EQUAL,
		KEY_LBRACKET, KEY_RBRACKET, KEY_SEMICOLON, KEY_APOSTROPHE, KEY_TICK, KEY_BACKSLASH, KEY_COMMA, KEY_PERIOD, KEY_SLASH,
		KEY_SYSREQ, KEY_CAPS, KEY_NUM, KEY_SCROLL, KEY_LCTRL, KEY_LALT, KEY_LSHIFT, KEY_RSHIFT, KEY_UP, KEY_DOWN, KEY_LEFT,
		KEY_RIGHT, KEY_RALT, KEY_RCTRL, KEY_HOME, KEY_END, KEY_PGUP, KEY_PGDN, KEY_INS, KEY_DEL, KEY_KPENTER, KEY_KPSLASH,
		KEY_102, KEY_KANA, KEY_CONVERT, KEY_NOCONVERT, KEY_YEN, KEY_CIRCUMFLEX };
	std::map<int, int> uses;
	int mapped = 0;
	for (int sc = 0; sc < SDL_SCANCODE_COUNT; ++sc)
	{
		const UnsignedByte key = SDL3Keyboard::translateScancode(sc);
		if (key == KEY_NONE)
			continue;
		++mapped;
		++uses[key];
	}
	int missing = 0;
	for (UnsignedByte key : named)
		if (uses.count(key) == 0)
		{
			std::printf("  KeyDefs code 0x%02X has no SDL scan code\n", key);
			++missing;
		}
	std::printf("SDL: %d scan codes mapped to %d key codes\n", mapped, int(uses.size()));
	// KEY_KANJI (DIK_KANJI, 0x94) has no SDL scan code (NEC PC-98's key; on a
	// Japanese 106/109 keyboard the half/full width key is the grave key's
	// position, DIK_GRAVE / KEY_TICK, under both). KEY_CIRCUMFLEX is 0x90, also
	// DIK_PREVTRACK: reached only through the media previous track key (a
	// Japanese keyboard's ^ is the key at '=': KEY_EQUAL, as under DirectInput).
	check(missing == 0 && uses.count(KEY_KANJI) == 0 && SDL3Keyboard::translateScancode(SDL_SCANCODE_MEDIA_PREVIOUS_TRACK) == KEY_CIRCUMFLEX,
		"every KeyDefs.h key but KEY_KANJI has an SDL scan code (KEY_CIRCUMFLEX through the previous track key only)");
	bool unique = true;
	for (const std::pair<const int, int> &u : uses)
		if (u.second != 1 && u.first != KEY_BACKSLASH)
			unique = false;
	check(unique && uses[KEY_BACKSLASH] == 2 && mapped >= 120,
		"scan codes map to distinct DirectInput codes (only the US and ISO backslash keys share DIK_BACKSLASH)");

	// Key codes: printable ones by their US layout key, others by their scan code.
	check(SDL3Keyboard::translateKeycode('a') == KEY_A && SDL3Keyboard::translateKeycode('Z') == KEY_Z
		&& SDL3Keyboard::translateKeycode('0') == KEY_0 && SDL3Keyboard::translateKeycode('!') == KEY_1
		&& SDL3Keyboard::translateKeycode(SDLK_RETURN) == KEY_ENTER && SDL3Keyboard::translateKeycode(SDLK_KP_7) == KEY_KP7
		&& SDL3Keyboard::translateKeycode(SDLK_F12) == KEY_F12 && SDL3Keyboard::translateKeycode(SDLK_LSHIFT) == KEY_LSHIFT
		&& SDL3Keyboard::translateKeycode(0x20AC) == KEY_NONE, "key codes become DirectInput codes (and the euro sign none)");
	// Against SDL's own (US) key map: a scan code's key code translates back to the same key.
	int agree = 0, disagree = 0;
	for (int sc = 0; sc < SDL_SCANCODE_COUNT; ++sc)
	{
		const UnsignedByte byScan = SDL3Keyboard::translateScancode(sc);
		const UnsignedByte byKey = SDL3Keyboard::translateKeycode(SDL_GetKeyFromScancode(SDL_Scancode(sc), SDL_KMOD_NONE, false));
		if (byScan == KEY_NONE || byKey == KEY_NONE)
			continue;
		// (SDL's key map names the ISO key left of Enter '#', which is shift+3 on the US layout.)
		if (byScan == byKey || sc == SDL_SCANCODE_NONUSHASH)
			++agree;
		else
		{
			std::printf("  scan code %d: 0x%02X, its key code: 0x%02X\n", sc, byScan, byKey);
			++disagree;
		}
	}
	std::printf("SDL: %d scan codes agree with SDL's key map\n", agree);
	check(disagree == 0 && agree >= 100, "the key code fallback agrees with SDL's key map");
}

void testKeyboard(SDL3Window &window, TestKeyboard &keyboard)
{
	// Keys through SDL's queue and the window's pump into the engine's key stream.
	pushKey(SDL_SCANCODE_A, true);
	pushKey(SDL_SCANCODE_A, true, SDL_KMOD_NONE, true);	// SDL's repeat: the engine makes its own
	pushKey(SDL_SCANCODE_LSHIFT, true, SDL_KMOD_LSHIFT);
	pushKey(SDL_SCANCODE_A, false, SDL_KMOD_LSHIFT);
	pushKey(SDL_SCANCODE_UNKNOWN, true, SDL_KMOD_LSHIFT, false, 'q');	// no scan code: by its key code
	window.pumpEvents();
	check(keyboard.getQueuedCount() == 4, "four key events queued (SDL's repeat dropped)");
	keyboard.update();
	std::vector<KeyboardIO> keys = frameKeys(keyboard);
	check(keys.size() == 4 && findKey(keys, KEY_A, KEY_STATE_DOWN) && findKey(keys, KEY_LSHIFT, KEY_STATE_DOWN),
		"key downs reach Keyboard::update (A, left shift)");
	const KeyboardIO *aUp = findKey(keys, KEY_A, KEY_STATE_UP);
	check(aUp && BitIsSet(aUp->state, KEY_STATE_LSHIFT), "the A key up carries the shift modifier the engine tracks");
	check(findKey(keys, KEY_Q, KEY_STATE_DOWN) != nullptr, "a key without a scan code arrives by its key code");
	check(keyboard.isShift() && !keyboard.isCtrl(), "Keyboard::isShift while shift is held");

	// The keys reach the message stream (Keyboard::createStreamMessages).
	clearStream();
	keyboard.createStreamMessages();
	GameMessage *down = findMessage(GameMessage::MSG_RAW_KEY_DOWN);
	check(down && down->getArgumentCount() == 2 && down->getArgument(0)->integer == KEY_A,
		"MSG_RAW_KEY_DOWN for A on the message stream");
	clearStream();

	// Control and right alt (shift and Q released).
	pushKey(SDL_SCANCODE_LSHIFT, false);
	pushKey(SDL_SCANCODE_UNKNOWN, false, SDL_KMOD_NONE, false, 'q');
	pushKey(SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
	pushKey(SDL_SCANCODE_RALT, true, SDL_Keymod(SDL_KMOD_LCTRL | SDL_KMOD_RALT));
	pushKey(SDL_SCANCODE_C, true, SDL_Keymod(SDL_KMOD_LCTRL | SDL_KMOD_RALT));
	window.pumpEvents();
	keyboard.update();
	keys = frameKeys(keyboard);
	const KeyboardIO *c = findKey(keys, KEY_C, KEY_STATE_DOWN);
	check(c && BitIsSet(c->state, KEY_STATE_LCONTROL) && BitIsSet(c->state, KEY_STATE_RALT) && !BitIsSet(c->state, KEY_STATE_LSHIFT),
		"ctrl and alt reach the key states, shift is released");
	check(keyboard.isCtrl() && keyboard.isAlt() && !keyboard.isShift(), "Keyboard::isCtrl and isAlt");
	pushKey(SDL_SCANCODE_C, false);
	pushKey(SDL_SCANCODE_RALT, false);
	pushKey(SDL_SCANCODE_LCTRL, false);
	window.pumpEvents();
	keyboard.update();

	// Caps lock: the engine's modifier and the device's lock state.
	check(!keyboard.getCapsState(), "caps lock off");
	pushKey(SDL_SCANCODE_CAPSLOCK, true, SDL_KMOD_CAPS);
	pushKey(SDL_SCANCODE_CAPSLOCK, false, SDL_KMOD_CAPS);
	window.pumpEvents();
	keyboard.update();
	check(keyboard.getCapsState() && BitIsSet(keyboard.getModifierFlags(), KEY_STATE_CAPSLOCK),
		"caps lock on: getCapsState (from the event's lock state) and the engine's modifier");
	check(keyboard.translateKey(KEY_A) == L'A' && keyboard.getPrintableKey(KEY_A, 0) == L'a'
		&& keyboard.getPrintableKey(KEY_1, 1) == L'!', "printable characters of keys (caps lock, shift)");
	pushKey(SDL_SCANCODE_CAPSLOCK, true, SDL_KMOD_NONE);
	pushKey(SDL_SCANCODE_CAPSLOCK, false, SDL_KMOD_NONE);
	window.pumpEvents();
	keyboard.update();
	check(!keyboard.getCapsState() && !BitIsSet(keyboard.getModifierFlags(), KEY_STATE_CAPSLOCK)
		&& keyboard.translateKey(KEY_A) == L'a', "caps lock off again");

	// The engine's key repeat: a held key repeats after 333 ms (Keyboard::checkKeyRepeat).
	pushKey(SDL_SCANCODE_W, true);
	window.pumpEvents();
	keyboard.update();
	std::this_thread::sleep_for(std::chrono::milliseconds(400));
	window.pumpEvents();
	keyboard.update();
	keys = frameKeys(keyboard);
	const KeyboardIO *repeat = findKey(keys, KEY_W, KEY_STATE_AUTOREPEAT);
	check(repeat && BitIsSet(repeat->state, KEY_STATE_DOWN), "a held key repeats (KEY_STATE_AUTOREPEAT) without SDL's repeats");
	pushKey(SDL_SCANCODE_W, false);
	window.pumpEvents();
	keyboard.update();
	check(keyboard.statusOf(KEY_W) == KEY_STATE_UP, "the key up ends it");
	clearStream();

	// Overflowing the key queue drops events: the next read is KEY_LOST (Keyboard
	// then resets its key states), and the stale queued keys are gone.
	TestKeyboard raw;
	SDL_Event e;
	SDL_zero(e);
	e.type = SDL_EVENT_KEY_DOWN;
	e.key.scancode = SDL_SCANCODE_B;
	e.key.down = true;
	bool dropped = false;
	for (int i = 0; i < 300; ++i)
		dropped = !raw.addEvent(e) || dropped;
	const UnsignedByte afterOverflow = raw.read();
	check(dropped && afterOverflow == KEY_LOST && raw.read() == KEY_NONE, "an overflow is reported as KEY_LOST, stale keys dropped");
}

void testMouseEvents(SDL3Window &window, TestMouse &mouse)
{
	// Buttons, a double click, motion and the wheel.
	pushButton(SDL_BUTTON_LEFT, true, 10.0f, 20.0f, 1);
	pushButton(SDL_BUTTON_LEFT, false, 10.0f, 20.0f, 1);
	pushButton(SDL_BUTTON_RIGHT, true, 30.0f, 40.0f, 2);
	pushMotion(100.0f, 200.0f);
	pushWheel(-1.0f, SDL_MOUSEWHEEL_NORMAL);
	pushWheel(-1.0f, SDL_MOUSEWHEEL_FLIPPED);
	pushWheel(0.5f, SDL_MOUSEWHEEL_NORMAL);
	pushButton(SDL_BUTTON_MIDDLE, true, 7.0f, 8.0f, 1);
	pushButton(SDL_BUTTON_X1, true, 7.0f, 8.0f, 1);	// not the game's
	window.pumpEvents();
	MouseIO io[16];
	int n = 0;
	while (n < 16 && mouse.readEvent(&io[n]) == MOUSE_OK)
		++n;
	check(n == 8, "eight mouse events buffered (X1 ignored)");
	if (n != 8)
		return;
	check(io[0].leftState == MBS_Down && io[0].pos.x == 10 && io[0].pos.y == 20, "left button down at (10, 20)");
	check(io[1].leftState == MBS_Up, "left button up");
	check(io[2].rightState == MBS_DoubleClick && io[2].pos.x == 30, "a second right click is a double click");
	check(io[3].pos.x == 100 && io[3].pos.y == 200 && io[3].leftState == MBS_None, "motion to (100, 200)");
	check(io[4].wheelPos == -120, "a wheel notch toward the user is -120 (WHEEL_DELTA)");
	// SDL_MOUSEWHEEL_FLIPPED: the OS's natural scrolling is on and SDL's value
	// already follows it, as Windows' WM_MOUSEWHEEL delta does: taken as it is.
	check(io[5].wheelPos == -120, "a flipped wheel (natural scrolling) keeps the direction the OS gave it");
	check(io[6].wheelPos == 60, "half a notch (a precise wheel) is 60");
	check(io[7].middleState == MBS_Down, "middle button down");

	// Sub-notch deltas (high resolution wheels, touchpads) add up: ten of 1/200
	// notch are 6 WHEEL_DELTA units, not ten events of 1 (or none).
	for (int i = 0; i < 10; ++i)
		pushWheel(0.005f, SDL_MOUSEWHEEL_NORMAL);
	for (int i = 0; i < 3; ++i)
		pushWheel(-0.004f, SDL_MOUSEWHEEL_NORMAL);
	window.pumpEvents();
	int wheelSum = 0, wheelEvents = 0;
	MouseIO w;
	while (mouse.readEvent(&w) == MOUSE_OK)
	{
		wheelSum += w.wheelPos;
		++wheelEvents;
	}
	std::printf("wheel: 10 x 0.005 and 3 x -0.004 notches: %d events, %d units in all\n", wheelEvents, wheelSum);
	check(wheelSum == 6 - 1, "sub-notch wheel deltas accumulate: 6 units up, then 1 down (1.44 of them, the rest kept)");

	// The third click of a series is a down again, the fourth a double click (Windows).
	pushButton(SDL_BUTTON_LEFT, true, 5.0f, 5.0f, 3);
	pushButton(SDL_BUTTON_LEFT, true, 5.0f, 5.0f, 4);
	window.pumpEvents();
	MouseIO c3, c4;
	check(mouse.readEvent(&c3) == MOUSE_OK && c3.leftState == MBS_Down
		&& mouse.readEvent(&c4) == MOUSE_OK && c4.leftState == MBS_DoubleClick, "click 3 is a down, click 4 a double click");

	// Outside the window: motion only tells the mouse the cursor left; the wheel is ignored.
	check(mouse.isCursorInside(), "the cursor is inside");
	pushMotion(900.0f, 50.0f);
	pushWheel(1.0f, SDL_MOUSEWHEEL_NORMAL, 900.0f, 50.0f);
	window.pumpEvents();
	check(!mouse.isCursorInside() && mouse.readEvent(&c3) == MOUSE_NONE, "motion and wheel outside the window: no event, cursor outside");
	pushMotion(400.0f, 300.0f);
	window.pumpEvents();
	check(mouse.isCursorInside() && mouse.readEvent(&c3) == MOUSE_OK && c3.pos.x == 400, "motion back inside: the event, cursor inside");

	// A real motion event from SDL (warping the cursor).
	SDL_WarpMouseInWindow(window.getWindow(), 123.0f, 45.0f);
	window.pumpEvents();
	check(mouse.readEvent(&c3) == MOUSE_OK && c3.pos.x == 123 && c3.pos.y == 45, "SDL's own motion event (a warp) arrives");

	// A flood of motion (a high-rate mouse between two frames) does not crowd
	// out the buttons (review of batch 38: each motion took one of the 256
	// slots and a full queue dropped what followed): as Windows coalesces
	// WM_MOUSEMOVE, a motion replaces a motion queued last, so 300 motions,
	// a press and a release in one pump arrive as the last position, the
	// press and the release, in order.
	{
		for (int i = 0; i < 300; ++i)
			pushMotion(50.0f + float(i % 200), 60.0f + float(i % 100));
		pushButton(SDL_BUTTON_LEFT, true, 250.0f, 160.0f, 1);
		pushMotion(251.0f, 161.0f);
		pushMotion(252.0f, 162.0f);
		pushButton(SDL_BUTTON_LEFT, false, 252.0f, 162.0f, 1);
		window.pumpEvents();
		std::vector<MouseIO> got;
		MouseIO e;
		while (got.size() < 400 && mouse.readEvent(&e) == MOUSE_OK)
			got.push_back(e);
		int downAt = -1, upAt = -1;
		for (size_t i = 0; i < got.size(); ++i)
		{
			if (got[i].leftState == MBS_Down && downAt < 0)
				downAt = int(i);
			if (got[i].leftState == MBS_Up && upAt < 0)
				upAt = int(i);
		}
		std::printf("mouse: 300 motions, a press, 2 motions, a release in one pump: %zu event(s), the press at %d, the release at %d\n", got.size(),
			downAt, upAt);
		check(got.size() == 4 && downAt == 1 && upAt == 3 && got[0].pos.x == 50 + 299 % 200 && got[0].pos.y == 60 + 299 % 100
				&& got[2].pos.x == 252 && got[2].pos.y == 162 && got[1].pos.x == 250 && got[3].pos.x == 252,
			"300 motions before a press: coalesced into the last position; the press and the release arrive, in order, with the motion between them coalesced");
	}

	// Mouse::update collects the device's buffered events (Mouse::updateMouseData)
	// as absolute positions, and createStreamMessages puts them on the stream.
	// (The three motions are one event, the last position: coalesced.)
	for (int i = 0; i < 3; ++i)
		pushMotion(321.0f + i, 123.0f);
	pushButton(SDL_BUTTON_LEFT, true, 323.0f, 123.0f, 1);
	window.pumpEvents();
	mouse.update();
	MouseIO left;
	check(mouse.absolute() && mouse.eventsThisFrame() == 2 && mouse.readEvent(&left) == MOUSE_NONE,
		"Mouse::update takes the device's two events (three motions coalesced, the press), as absolute positions");
	clearStream();
	mouse.createStreamMessages();
	// (The position message comes first, with the position before this frame's
	// events; each button message carries its event's position.)
	GameMessage *down = findMessage(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN);
	check(findMessage(GameMessage::MSG_RAW_MOUSE_POSITION) && down && down->getArgument(0)->pixel.x == 323
		&& down->getArgument(0)->pixel.y == 123 && mouse.current().x == 323 && mouse.current().y == 123,
		"MSG_RAW_MOUSE_POSITION and MSG_RAW_MOUSE_LEFT_BUTTON_DOWN at (323, 123) on the message stream");
	clearStream();
	pushButton(SDL_BUTTON_LEFT, false, 323.0f, 123.0f, 1);
	window.pumpEvents();
	mouse.update();
}

void testFocusCaptureCursor(SDL3Window &window, TestKeyboard &keyboard, TestMouse &mouse)
{
	SDL_Window *w = window.getWindow();
	// Capture: the engine's rules (Mouse::canCapture), with the options file's
	// mode (none here: the default) replaced by one that captures in a windowed menu.
	mouse.initCapture();
	mouse.setCursorCaptureMode(CursorCaptureMode_EnabledInWindowedMenu | CursorCaptureMode_EnabledInWindowedGame);
	check(mouse.canCapture() && mouse.isCursorCaptured() && SDL_GetWindowMouseGrab(w), "the cursor is captured (SDL's mouse grab)");
	mouse.setCursorCaptureMode(CursorCaptureMode_EnabledInFullscreenMenu);
	check(!mouse.isCursorCaptured() && !SDL_GetWindowMouseGrab(w), "a mode without windowed menus releases it");
	mouse.setCursorCaptureMode(CursorCaptureMode_EnabledInWindowedMenu);
	check(mouse.isCursorCaptured() && SDL_GetWindowMouseGrab(w), "and the windowed menu mode takes it again");

	// The cursor: Win32Mouse's rules.
	mouse.setCursor(Mouse::ARROW);
	check(mouse.isOSCursorShown() && mouse.getOSCursor() == Mouse::ARROW, "setCursor shows the cursor");
	mouse.setVisibility(FALSE);
	check(!mouse.isOSCursorShown() && mouse.getMouseCursor() == Mouse::ARROW, "invisible: hidden, the cursor kept");
	mouse.setVisibility(TRUE);
	check(mouse.isOSCursorShown() && mouse.getOSCursor() == Mouse::ARROW, "visible again: shown");
	mouse.setCursor(Mouse::NONE);
	check(!mouse.isOSCursorShown(), "NONE hides it");
	mouse.setCursor(Mouse::ATTACK_OBJECT);
	check(mouse.isOSCursorShown() && mouse.getOSCursor() == Mouse::ATTACK_OBJECT
		&& SDL3Mouse::systemCursorFor(Mouse::ATTACK_OBJECT) == SDL_SYSTEM_CURSOR_CROSSHAIR
		&& SDL3Mouse::systemCursorFor(Mouse::GENERIC_INVALID) == SDL_SYSTEM_CURSOR_NOT_ALLOWED
		&& SDL3Mouse::systemCursorFor(Mouse::SCROLL) == SDL_SYSTEM_CURSOR_MOVE, "engine cursors map to system cursors");

	// Focus lost: SDL's dummy driver sends focus lost and the cursor leaving when the window hides.
	pushKey(SDL_SCANCODE_LSHIFT, true, SDL_KMOD_LSHIFT);
	window.pumpEvents();
	keyboard.update();
	clearStream();
	const Real soundVolume = TheAudio->getVolume(AudioAffect_Sound);
	SDL_HideWindow(w);
	window.pumpEvents();
	check(!window.hasFocus() && mouse.hasLostFocus(), "hiding the window: focus lost (the driver's event)");
	GameMessage *shiftUp = findMessage(GameMessage::MSG_RAW_KEY_UP);
	check(shiftUp && shiftUp->getArgument(0)->integer == KEY_LSHIFT && keyboard.statusOf(KEY_LSHIFT) == 0 && !keyboard.isShift(),
		"the keys reset: the held shift is released (MSG_RAW_KEY_UP)");
	check(!mouse.isCursorCaptured() && !SDL_GetWindowMouseGrab(w) && !mouse.isCursorInside(), "the capture released, the cursor outside");
	check(soundVolume > 0.0f && TheAudio->getVolume(AudioAffect_Sound) == 0.0f, "the audio muted (MuteAudioReason_WindowFocus)");
	pushMotion(50.0f, 50.0f);
	window.pumpEvents();
	MouseIO io;
	check(mouse.readEvent(&io) == MOUSE_NONE, "motion while inactive is dropped");
	mouse.setCursor(Mouse::CROSS);
	check(mouse.getOSCursor() == Mouse::ATTACK_OBJECT, "the cursor is left alone while unfocused");
	clearStream();

	SDL_ShowWindow(w);
	window.pumpEvents();
	check(window.hasFocus() && !mouse.hasLostFocus() && mouse.isCursorInside(), "showing it: focus and the cursor back (the driver's events)");
	check(mouse.isCursorCaptured() && SDL_GetWindowMouseGrab(w), "captured again");
	check(TheAudio->getVolume(AudioAffect_Sound) == soundVolume, "the audio unmuted");
	// PlayAudioInBackground (upstream's #3692): heard while another window has the focus.
	TheAudio->friend_getAudioSettings()->m_playAudioInBackground = TRUE;
	SDL_HideWindow(w);
	window.pumpEvents();
	check(!window.hasFocus() && TheAudio->getVolume(AudioAffect_Sound) == soundVolume, "PlayAudioInBackground: not muted without the focus");
	SDL_ShowWindow(w);
	window.pumpEvents();
	TheAudio->friend_getAudioSettings()->m_playAudioInBackground = FALSE;
	check(window.hasFocus() && TheAudio->getVolume(AudioAffect_Sound) == soundVolume, "and the focus back");
	clearStream();
	check(mouse.isOSCursorShown() && mouse.getOSCursor() == mouse.getMouseCursor(), "the game's cursor restored");

	// The cursor leaving the window releases the capture; it is taken again when it enters.
	pushWindowEvent(SDL_EVENT_WINDOW_MOUSE_LEAVE, window.getWindowID());
	window.pumpEvents();
	check(!mouse.isCursorInside() && !mouse.isCursorCaptured(), "leaving releases the capture");
	pushWindowEvent(SDL_EVENT_WINDOW_MOUSE_ENTER, window.getWindowID());
	window.pumpEvents();
	check(mouse.isCursorInside() && mouse.isCursorCaptured(), "entering takes it again");
	// Another window's events are not ours.
	pushWindowEvent(SDL_EVENT_WINDOW_MOUSE_LEAVE, window.getWindowID() + 100);
	window.pumpEvents();
	check(mouse.isCursorInside(), "another window's events are ignored");
	mouse.setCursorCaptureMode(0);
	check(!mouse.isCursorCaptured() && !SDL_GetWindowMouseGrab(w), "capture mode off releases it");
}

// A key pressed just before the focus goes, in the same pump: the focus
// change resets the keys, and the key still queued in the device must not be
// replayed after the reset (DirectInput's buffer is lost with the device on
// Windows). The lock keys' state is read again from SDL.
void testFocusInOnePump(SDL3Window &window, TestKeyboard &keyboard)
{
	keyboard.update();
	clearStream();
	// Caps lock on, as the last key event said.
	pushKey(SDL_SCANCODE_CAPSLOCK, true, SDL_KMOD_CAPS);
	pushKey(SDL_SCANCODE_CAPSLOCK, false, SDL_KMOD_CAPS);
	window.pumpEvents();
	keyboard.update();
	check(keyboard.getCapsState(), "caps lock on (the key events' lock state)");
	pushKey(SDL_SCANCODE_LCTRL, true, SDL_Keymod(SDL_KMOD_LCTRL | SDL_KMOD_CAPS));
	pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_LOST, window.getWindowID());
	window.pumpEvents();
	check(!window.hasFocus() && keyboard.getQueuedCount() == 0, "control down, then the focus lost in one pump: nothing left queued");
	keyboard.update();
	check(!keyboard.isCtrl() && keyboard.statusOf(KEY_LCTRL) == 0 && findKey(frameKeys(keyboard), KEY_LCTRL, KEY_STATE_DOWN) == nullptr,
		"the control key is not replayed after the reset");
	const bool sdlCaps = (SDL_GetModState() & SDL_KMOD_CAPS) != 0;
	check(bool(keyboard.getCapsState()) == sdlCaps && BitIsSet(keyboard.getModifierFlags(), KEY_STATE_CAPSLOCK) == sdlCaps,
		"caps lock read again from SDL after the focus change");
	pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED, window.getWindowID());
	window.pumpEvents();
	keyboard.update();
	check(window.hasFocus() && !keyboard.isCtrl(), "focus back, no control key");
	clearStream();
	// Keys held when the focus goes are released (review of batch 38): the
	// left arrow and W down, the focus lost: a key-up message for each (their
	// releases go to another window; LookAtTranslator's own arrow state would
	// keep scrolling), and none for a key not held.
	pushKey(SDL_SCANCODE_LEFT, true);
	pushKey(SDL_SCANCODE_W, true);
	window.pumpEvents();
	keyboard.update();
	clearStream();
	pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_LOST, window.getWindowID());
	window.pumpEvents();
	int ups = 0, leftUp = 0, wUp = 0;
	for (GameMessage *m = TheMessageStream->getFirstMessage(); m; m = m->next())
		if (m->getType() == GameMessage::MSG_RAW_KEY_UP)
		{
			++ups;
			leftUp += m->getArgument(0)->integer == KEY_LEFT ? 1 : 0;
			wUp += m->getArgument(0)->integer == KEY_W ? 1 : 0;
		}
	check(ups == 2 && leftUp == 1 && wUp == 1 && keyboard.statusOf(KEY_LEFT) == 0,
		"keys held when the focus goes (left arrow, W) are released: one key-up message each, nothing else");
	pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED, window.getWindowID());
	window.pumpEvents();
	keyboard.update();
	clearStream();
}

// WndProc's WM_CLOSE once per close: SDL sends SDL_EVENT_WINDOW_CLOSE_REQUESTED
// and, for the last window, SDL_EVENT_QUIT too; one click must append one
// MSG_META_DEMO_INSTANT_QUIT (a second one in a match self-destructs).
void testClose(SDL3Window &window)
{
	check(TheGameEngine && !TheGameEngine->getQuitting() && TheMessageStream->isReadyForMessages(),
		"an engine that is not quitting, a message stream taking messages");
	clearStream();
	pushWindowEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED, window.getWindowID());
	pushWindowEvent(SDL_EVENT_QUIT, 0);
	window.pumpEvents();
	const int oneClick = countMessages(GameMessage::MSG_META_DEMO_INSTANT_QUIT);
	std::printf("close: one click (close request and quit in one pump): %d quit message(s)\n", oneClick);
	check(oneClick == 1 && window.quitRequested() && !TheGameEngine->getQuitting(), "the last window's close: one MSG_META_DEMO_INSTANT_QUIT");
	clearStream();
	pushWindowEvent(SDL_EVENT_QUIT, 0);
	window.pumpEvents();
	check(countMessages(GameMessage::MSG_META_DEMO_INSTANT_QUIT) == 1, "a quit on its own (no close request): one message");
	clearStream();
	pushWindowEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED, window.getWindowID());
	window.pumpEvents();
	pushWindowEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED, window.getWindowID());
	window.pumpEvents();
	check(countMessages(GameMessage::MSG_META_DEMO_INSTANT_QUIT) == 2, "two clicks (two pumps): two messages, as two WM_CLOSE");
	clearStream();
	// Without a message stream taking messages (outside a match) the engine quits.
	MessageStream *stream = TheMessageStream;
	TheMessageStream = nullptr;
	pushWindowEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED, window.getWindowID());
	pushWindowEvent(SDL_EVENT_QUIT, 0);
	window.pumpEvents();
	TheMessageStream = stream;
	check(TheGameEngine->getQuitting() && countMessages(GameMessage::MSG_META_DEMO_INSTANT_QUIT) == 0,
		"outside a match: GameEngine::setQuitting");
	TheGameEngine->setQuitting(FALSE);
}

void testWindow(SDL3Window &window)
{
	SDL_Window *w = window.getWindow();
	check(window.getWidth() == 800 && window.getHeight() == 600, "the window's size in pixels");
	SDL_SetWindowSize(w, 1024, 768);
	SDL_SyncWindow(w);
	window.pumpEvents();
	check(window.getWidth() == 1024 && window.getHeight() == 768 && window.getResizeCount() >= 1, "a resize (the driver's event) is seen");
	pushWindowEvent(SDL_EVENT_WINDOW_MINIMIZED, window.getWindowID());
	window.pumpEvents();
	check(window.isMinimized(), "minimized");
	pushWindowEvent(SDL_EVENT_WINDOW_RESTORED, window.getWindowID());
	window.pumpEvents();
	check(!window.isMinimized(), "restored");

	// A second create would leak the first window: refused.
	check(!window.create("second", 320, 200, TRUE) && window.getWindow() == w, "a second create is refused");

	pushWindowEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED, window.getWindowID() + 100);
	window.pumpEvents();
	check(!window.quitRequested(), "another window's close request is not ours");
	pushWindowEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED, window.getWindowID());
	window.pumpEvents();
	check(window.quitRequested(), "a close request quits");
	clearStream();
}

void testText(SDL3Window &window)
{
	// Text goes to the window the (null) IME manager is attached to, as WM_CHAR's
	// GWM_IME_CHAR; SDL's text input is on only while one is attached.
	window.pumpEvents();
	check(!window.isTextInputOn() && !SDL_TextInputActive(window.getWindow()), "no text gadget: text input off");
	GameWindow *entry = TheWindowManager->allocateNewWindow();
	entry->winSetInputFunc(textInput);
	TheIMEManager->attach(entry);
	window.pumpEvents();
	check(window.isTextInputOn() && SDL_TextInputActive(window.getWindow()), "a text gadget attached: text input on");
	// Hidden while attached (the in-game chat's entry after HideInGameChat
	// keeps the attachment): text input off, so that an input method does not
	// compose hot keys; on again once shown.
	entry->winHide(TRUE);
	window.pumpEvents();
	check(!window.isTextInputOn() && !SDL_TextInputActive(window.getWindow()), "the attached gadget hidden: text input off");
	entry->winHide(FALSE);
	window.pumpEvents();
	check(window.isTextInputOn() && SDL_TextInputActive(window.getWindow()), "shown again: text input on");

	static const char kText[] = "H\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\t";	// H, e acute, euro, an emoji, a tab
	SDL_Event e;
	SDL_zero(e);
	e.type = SDL_EVENT_TEXT_INPUT;
	e.text.windowID = window.getWindowID();
	e.text.text = kText;
	SDL_PushEvent(&e);
	SDL_Event editing;
	SDL_zero(editing);
	editing.type = SDL_EVENT_TEXT_EDITING;
	editing.edit.windowID = window.getWindowID();
	editing.edit.text = "x";
	SDL_PushEvent(&editing);
	editing.edit.text = "";	// the composition cancelled
	SDL_PushEvent(&editing);
	pushKey(SDL_SCANCODE_RETURN, true);
	pushKey(SDL_SCANCODE_RETURN, false);
	window.pumpEvents();
	// The emoji as one native character (batch 39b): the engine's 32-bit
	// WideChar holds a code point per character, the form text from a file or
	// the network decodes to (LegacyUnicode::decode joins a surrogate pair);
	// on the wire and in files it is Windows' UTF-16 pair again (encode). (Batch
	// 39 sent the pair, two characters: a typed name then differed from the
	// same name read back.)
	const std::vector<WideChar> expected = { L'H', WideChar(0xE9), WideChar(0x20AC), WideChar(0x1F600), WideChar(0x0D) };
	std::string got;
	for (WideChar c : s_received)
		got += (got.empty() ? "" : " ") + std::to_string(unsigned(c));
	check(s_received == expected, (std::string("committed text and Enter arrive as GWM_IME_CHAR, the emoji as one character (not the tab, not a composition): ") + got).c_str());
	{
		// The typed text equals the same text read from Windows' bytes, and
		// encodes to them (the replay's and the preferences' bytes).
		const unsigned char windowsBytes[] = { 0x48, 0, 0xE9, 0, 0xAC, 0x20, 0x3D, 0xD8, 0x00, 0xDE };
		std::vector<WideChar> decoded;
		LegacyUnicode::decode(windowsBytes, 5, decoded);
		decoded.pop_back();	// the terminator
		std::vector<unsigned char> encoded;
		const bool encodedOk = LegacyUnicode::encode(s_received.data(), unsigned(s_received.size() - 1), encoded);
		check(std::vector<WideChar>(s_received.begin(), s_received.end() - 1) == decoded && encodedOk
				&& encoded == std::vector<unsigned char>(windowsBytes, windowsBytes + sizeof(windowsBytes)),
			"the typed text equals Windows' UTF-16 bytes of it decoded, and encodes to those bytes (48 00 E9 00 AC 20 3D D8 00 DE)");
	}

	// The input method's candidate window goes by the text gadget: SDL's text
	// input area is the attached window's rectangle (window coordinates), and
	// follows it when it moves.
	entry->winSetPosition(120, 340);
	entry->winSetSize(200, 24);
	window.pumpEvents();
	SDL_Rect area;
	SDL_zero(area);
	int cursor = -1;
	SDL_GetTextInputArea(window.getWindow(), &area, &cursor);
	std::printf("text input area: (%d, %d) %d x %d, cursor %d\n", area.x, area.y, area.w, area.h, cursor);
	check(area.x == 120 && area.y == 340 && area.w == 200 && area.h == 24, "SDL's text input area is the text gadget's rectangle");
	entry->winSetPosition(10, 20);
	window.pumpEvents();
	SDL_GetTextInputArea(window.getWindow(), &area, &cursor);
	check(area.x == 10 && area.y == 20, "and follows it");

	// Enter while a composition is in progress commits it (the input method's
	// business): it is not also the gadget's Enter. Afterwards it is.
	s_received.clear();
	SDL_Event compose;
	SDL_zero(compose);
	compose.type = SDL_EVENT_TEXT_EDITING;
	compose.edit.windowID = window.getWindowID();
	compose.edit.text = "ka";
	compose.edit.length = 2;
	SDL_PushEvent(&compose);
	pushKey(SDL_SCANCODE_RETURN, true);
	pushKey(SDL_SCANCODE_RETURN, false);
	SDL_Event committed;
	SDL_zero(committed);
	committed.type = SDL_EVENT_TEXT_INPUT;
	committed.text.windowID = window.getWindowID();
	committed.text.text = "\xE3\x81\x8B";	// HIRAGANA KA
	SDL_PushEvent(&committed);
	SDL_Event ended;
	SDL_zero(ended);
	ended.type = SDL_EVENT_TEXT_EDITING;
	ended.edit.windowID = window.getWindowID();
	ended.edit.text = "";
	SDL_PushEvent(&ended);
	pushKey(SDL_SCANCODE_RETURN, true);
	pushKey(SDL_SCANCODE_RETURN, false);
	window.pumpEvents();
	const std::vector<WideChar> composed = { WideChar(0x304B), WideChar(0x0D) };
	check(s_received == composed, "Enter during a composition commits it only; after it, Enter is the gadget's");

	TheIMEManager->detach();
	window.pumpEvents();
	check(!window.isTextInputOn() && !SDL_TextInputActive(window.getWindow()), "detached: text input off");
	deleteInstance(entry);
}

int run()
{
	// Game messages name the local player: the engine up to a player list
	// (as native_players builds it), whose neutral player is local.
	headless::Fixture fixture("sdl3_input");
	fixture.writeFile("Data/INI/Default/GameData.ini", xfer_crc_inputs::kDefaultGameData);
	fixture.writeFile("Data/INI/GameData.ini", xfer_crc_inputs::kGameDataOverride);
	fixture.writeFile("Data/INI/GameDataDebug.ini", "GameData\r\nEnd\r\n");
	fixture.writeFile("Data/INI/Rank.ini", "Rank 1\r\n  SkillPointsNeeded = 0\r\nEnd\r\n");
	fixture.writeFile("Data/INI/Default/PlayerTemplate.ini",
		"PlayerTemplate FactionNative\r\n  Side = Native\r\n  BaseSide = Native\r\n  PlayableSide = Yes\r\nEnd\r\n");
	fixture.writeFile("Data/INI/PlayerTemplate.ini", "");
	headless::Startup startup;
	startup.initMemory();
	std::vector<std::string> args = { "native_sdl3_input_test", "-setCwd", fixture.root() };
	std::vector<char *> argv;
	for (std::string &arg : args)
		argv.push_back(&arg[0]);
	startup.parseCommandLineForStartup(int(argv.size()), argv.data());
	startup.initFileSystems();
	startup.initGlobalData();
	startup.initRankAndPlayerTemplates();
	TheSidesList = MSGNEW("GameEngineSubsystem") SidesList();
	TheSidesList->init();
	TheTeamFactory = MSGNEW("GameEngineSubsystem") TeamFactory();
	TheTeamFactory->init();
	ThePlayerList = MSGNEW("GameEngineSubsystem") PlayerList();
	ThePlayerList->init();

	// What GameClient::init and GameEngine::init have made before input arrives.
	TestDisplay *display = new TestDisplay;
	display->setWindowed(TRUE);
	display->setWidth(800);
	display->setHeight(600);
	TheDisplay = display;
	TheMessageStream = NEW MessageStream;
	TheMessageStream->init();
	AudioManagerDummy *audio = NEW AudioManagerDummy;
	// (AudioManager::init sets the script volumes; without it, set here.)
	audio->setVolume(1.0f, AudioAffect_All);
	audio->setVolume(0.8f, AudioAffect(AudioAffect_All | AudioAffect_SystemSetting));
	TheAudio = audio;
	TheWindowManager = NEW GameWindowManagerDummy;
	TheIMEManager = CreateIMEManagerInterface();

	// WinMain's engine (inactive until the window is activated).
	TheGameEngine = makeTestEngine();
	check(!TheGameEngine->isActive(), "the engine starts inactive");
	{
		// The input devices outlive the window that feeds them.
		TestKeyboard keyboard;
		TestMouse mouse;
		SDL3Window window;
		const bool created = window.create("native SDL3 input test", 800, 600, TRUE);
		if (!created)
			std::printf("SDL: %s\n", window.getLastError());
		check(created, "SDL3Window creates a window");
		std::printf("SDL: video driver '%s'\n", window.getVideoDriver());
		if (created)
		{
			s_windowID = window.getWindowID();
			keyboard.init();
			mouse.initDevice();
			mouse.setMouseLimits();	// the display's 800 x 600 (Mouse::init does it in the game)
			mouse.setVisibility(TRUE);	// as the client does once it shows the cursor
			TheKeyboard = &keyboard;
			window.setInput(&keyboard, &mouse);
			window.pumpEvents();	// the driver's events of the new window
			check(window.hasFocus() && TheGameEngine->isActive(),
				"the new window has the focus (SDL's dummy driver gives it): the engine is active");
			testTables();
			testKeyboard(window, keyboard);
			testMouseEvents(window, mouse);
			testFocusCaptureCursor(window, keyboard, mouse);
			testFocusInOnePump(window, keyboard);
			testWindow(window);
			testClose(window);
			testText(window);
			window.setInput(nullptr, nullptr);
			TheKeyboard = nullptr;
			window.destroy();
		}
	}
	{
		// A window made elsewhere (the native W3D client's GL window), adopted:
		// its events pumped and forwarded, the window left to its maker.
		TestKeyboard keyboard;
		SDL_Window *made = SDL_CreateWindow("native SDL3 input test (adopted)", 320, 200, 0);
		check(made != nullptr, "a window made outside SDL3Window");
		SDL3Window adopted;
		check(!adopted.adopt(nullptr), "adopting no window is refused");
		check(made && adopted.adopt(made) && adopted.getWindow() == made && adopted.getWindowID() == SDL_GetWindowID(made),
			"SDL3Window adopts it");
		check(!adopted.adopt(made), "a second adopt is refused (the object has a window)");
		struct Forwarded
		{
			int events = 0, keys = 0;
		} forwarded;
		adopted.setEventForward([](const SDL_Event &event, void *context) {
			Forwarded *f = static_cast<Forwarded *>(context);
			++f->events;
			if (event.type == SDL_EVENT_KEY_DOWN)
				++f->keys;
		}, &forwarded);
		keyboard.init();
		adopted.setInput(&keyboard, nullptr);
		s_windowID = adopted.getWindowID();
		adopted.pumpEvents();
		forwarded = Forwarded();
		pushKey(SDL_SCANCODE_A, true);
		const int pumped = adopted.pumpEvents();
		check(pumped == 1 && forwarded.events == 1 && forwarded.keys == 1 && keyboard.getQueuedCount() == 1,
			"a pumped event is forwarded and reaches the keyboard");
		adopted.setInput(nullptr, nullptr);
		adopted.destroy();
		check(made && SDL_GetWindowID(made) != 0 && adopted.getWindow() == nullptr, "destroy() forgets the adopted window, which stays");
		if (made)
			SDL_DestroyWindow(made);
	}
	{
		// A window created without the focus (hidden here): the engine inactive
		// and the audio muted until it gets the focus.
		TestMouse mouse;
		SDL3Window hidden;
		hidden.setInput(nullptr, &mouse);
		TheGameEngine->setIsActive(TRUE);
		const Real soundVolume = TheAudio->getVolume(AudioAffect_Sound);
		check(hidden.create("native SDL3 input test (hidden)", 320, 200, TRUE, FALSE), "a hidden window");
		s_windowID = hidden.getWindowID();
		hidden.pumpEvents();
		check(!hidden.hasFocus() && !TheGameEngine->isActive() && TheAudio->getVolume(AudioAffect_Sound) == 0.0f && mouse.hasLostFocus(),
			"created without the focus: engine inactive, audio muted, the mouse without focus");
		SDL_ShowWindow(hidden.getWindow());
		hidden.pumpEvents();
		check(hidden.hasFocus() && TheGameEngine->isActive() && TheAudio->getVolume(AudioAffect_Sound) == soundVolume && !mouse.hasLostFocus(),
			"shown, it gets the focus (the driver's event): active, unmuted");
		hidden.setInput(nullptr, nullptr);
		hidden.destroy();
	}
	TheGameEngine = nullptr;

	delete TheIMEManager;
	TheIMEManager = nullptr;
	delete TheWindowManager;
	TheWindowManager = nullptr;
	delete TheAudio;
	TheAudio = nullptr;
	clearStream();
	delete TheMessageStream;
	TheMessageStream = nullptr;
	delete display;
	TheDisplay = nullptr;
	delete ThePlayerList;
	ThePlayerList = nullptr;
	delete TheTeamFactory;
	TheTeamFactory = nullptr;
	delete TheSidesList;
	TheSidesList = nullptr;
	startup.shutdownFileSystems();
	startup.shutdownMemory();
	return s_failures;
}

} // namespace

int main()
{
	const int failures = run();
	std::printf("%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
	return failures == 0 ? 0 : 1;
}
