// The phase 1 platform devices without a display or sound hardware: the SDL3
// window, keyboard and mouse under SDL's dummy video driver (SDL_VIDEO_DRIVER=
// dummy; events are pushed into SDL's queue as the platform would deliver
// them), and the OpenAL Soft audio manager under OpenAL Soft's null backend
// (ALSOFT_DRIVERS=null). Built with RTS_BUILD_SDL3_DEVICE / RTS_BUILD_OPENAL_AUDIO.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Headless/headless_startup.h"

#include "Common/GlobalData.h"

#if RTS_HAVE_SDL3_DEVICE
#include "SDL3Device/GameClient/SDL3Keyboard.h"
#include "SDL3Device/GameClient/SDL3Mouse.h"
#include "SDL3Device/GameClient/SDL3Window.h"
#include <SDL3/SDL.h>
#endif
#if RTS_HAVE_OPENAL_AUDIO
#include "OpenALDevice/OpenALAudioManager.h"
#include <AL/al.h>
#endif

#include <cmath>
#include <cstdio>
#include <set>

namespace {

int s_failures = 0;

void check(bool ok, const char *what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		++s_failures;
}

#if RTS_HAVE_SDL3_DEVICE
void pushKey(SDL_Scancode code, bool down, bool repeat = false)
{
	SDL_Event e;
	SDL_zero(e);
	e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	e.key.scancode = code;
	e.key.down = down;
	e.key.repeat = repeat;
	SDL_PushEvent(&e);
}

void pushButton(Uint8 button, bool down, float x, float y, Uint8 clicks)
{
	SDL_Event e;
	SDL_zero(e);
	e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	e.button.button = button;
	e.button.down = down;
	e.button.clicks = clicks;
	e.button.x = x;
	e.button.y = y;
	SDL_PushEvent(&e);
}

void testSDL3()
{
	// The input devices outlive the window that feeds them.
	SDL3Keyboard keyboard;
	SDL3Mouse mouse;
	SDL3Window window;
	const bool created = window.create("native platform test", 800, 600, TRUE);
	if (!created)
		std::printf("SDL: %s\n", window.getLastError());
	check(created, "SDL3Window creates a window");
	std::printf("SDL: video driver '%s'\n", window.getVideoDriver());
	if (!created)
		return;

	keyboard.init();
	window.setInput(&keyboard, &mouse);

	// The scan code table: KeyDefs.h codes, each used once.
	check(SDL3Keyboard::translateScancode(SDL_SCANCODE_A) == KEY_A && SDL3Keyboard::translateScancode(SDL_SCANCODE_ESCAPE) == KEY_ESC
		&& SDL3Keyboard::translateScancode(SDL_SCANCODE_RCTRL) == KEY_RCTRL && SDL3Keyboard::translateScancode(SDL_SCANCODE_KP_ENTER) == KEY_KPENTER
		&& SDL3Keyboard::translateScancode(SDL_SCANCODE_F12) == KEY_F12, "scan codes become DirectInput key codes");
	std::set<int> codes;
	int mapped = 0;
	for (int sc = 0; sc < SDL_SCANCODE_COUNT; ++sc)
	{
		const UnsignedByte key = SDL3Keyboard::translateScancode(sc);
		if (key == KEY_NONE)
			continue;
		++mapped;
		codes.insert(key);
	}
	std::printf("SDL: %d scan codes mapped\n", mapped);
	// (The US and ISO backslash keys share DIK_BACKSLASH, as on Windows.)
	check(mapped == (int)codes.size() + 1 && mapped >= 100, "no two scan codes share a key code but the backslash keys");

	// Keys through SDL's queue and the window's pump into the engine's key stream.
	pushKey(SDL_SCANCODE_A, true);
	pushKey(SDL_SCANCODE_A, true, true);	// SDL's repeat: the engine makes its own
	pushKey(SDL_SCANCODE_LSHIFT, true);
	pushKey(SDL_SCANCODE_A, false);
	const Int pumped = window.pumpEvents();
	std::printf("SDL: %d event(s) pumped\n", pumped);
	keyboard.update();
	KeyboardIO *k = keyboard.getFirstKey();
	bool aDown = false, shiftDown = false, aUp = false;
	for (; k && k->key != KEY_NONE; ++k)
	{
		if (k->key == KEY_A && BitIsSet(k->state, KEY_STATE_DOWN) && !aDown)
			aDown = true;
		else if (k->key == KEY_LSHIFT && BitIsSet(k->state, KEY_STATE_DOWN))
			shiftDown = true;
		else if (k->key == KEY_A && BitIsSet(k->state, KEY_STATE_UP))
			aUp = BitIsSet(k->state, KEY_STATE_LSHIFT);
	}
	check(aDown && shiftDown, "key downs reach Keyboard::update (A, left shift)");
	check(aUp, "the A key up carries the shift modifier the engine tracks");

	// Mouse buttons, a double click, motion and the wheel.
	pushButton(SDL_BUTTON_LEFT, true, 10.0f, 20.0f, 1);
	pushButton(SDL_BUTTON_LEFT, false, 10.0f, 20.0f, 1);
	pushButton(SDL_BUTTON_RIGHT, true, 30.0f, 40.0f, 2);
	SDL_Event motion;
	SDL_zero(motion);
	motion.type = SDL_EVENT_MOUSE_MOTION;
	motion.motion.x = 100.0f;
	motion.motion.y = 200.0f;
	SDL_PushEvent(&motion);
	SDL_Event wheel;
	SDL_zero(wheel);
	wheel.type = SDL_EVENT_MOUSE_WHEEL;
	wheel.wheel.y = -1.0f;
	wheel.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
	SDL_PushEvent(&wheel);
	window.pumpEvents();
	MouseIO io[5];
	int n = 0;
	while (n < 5 && mouse.readEvent(&io[n]) == MOUSE_OK)
		++n;
	check(n == 5, "five mouse events buffered");
	check(n == 5 && io[0].leftState == MBS_Down && io[0].pos.x == 10 && io[0].pos.y == 20, "left button down at (10, 20)");
	check(n == 5 && io[1].leftState == MBS_Up, "left button up");
	check(n == 5 && io[2].rightState == MBS_DoubleClick && io[2].pos.x == 30, "a second right click is a double click");
	check(n == 5 && io[3].pos.x == 100 && io[3].pos.y == 200 && io[3].leftState == MBS_None, "motion to (100, 200)");
	check(n == 5 && io[4].wheelPos == -120, "a wheel notch toward the user is -120 (WHEEL_DELTA)");
	check(mouse.readEvent(&io[0]) == MOUSE_NONE, "the buffer is empty after");

	// Mouse::update collects the device's buffered events (Mouse::updateMouseData);
	// SDL3Mouse's device init makes their positions absolute (as Win32Mouse).
	struct ProbeMouse : SDL3Mouse
	{
		Bool absolute() const { return m_inputMovesAbsolute; }
		Int eventsThisFrame() const { return m_eventsThisFrame; }
	} probe;
	probe.initDevice();
	window.setInput(&keyboard, &probe);
	for (int i = 0; i < 3; ++i)
	{
		SDL_Event move;
		SDL_zero(move);
		move.type = SDL_EVENT_MOUSE_MOTION;
		move.motion.x = 321.0f + i;
		move.motion.y = 123.0f;
		SDL_PushEvent(&move);
	}
	window.pumpEvents();
	probe.update();
	MouseIO left;
	// (Three motions in one pump are one event, the last position: SDL3Mouse
	// coalesces motion as Windows coalesces WM_MOUSEMOVE; batch 38b.)
	check(probe.absolute() && probe.eventsThisFrame() == 1 && probe.readEvent(&left) == MOUSE_NONE,
		"Mouse::update takes the device's event (three motions coalesced into the last position), as absolute positions");
	window.setInput(&keyboard, &mouse);

	// The third click of a series is a down again, the fourth a double click (Windows).
	pushButton(SDL_BUTTON_LEFT, true, 5.0f, 5.0f, 3);
	pushButton(SDL_BUTTON_LEFT, true, 5.0f, 5.0f, 4);
	window.pumpEvents();
	MouseIO c3, c4;
	check(mouse.readEvent(&c3) == MOUSE_OK && c3.leftState == MBS_Down
		&& mouse.readEvent(&c4) == MOUSE_OK && c4.leftState == MBS_DoubleClick, "click 3 is a down, click 4 a double click");

	// A second create would leak the first window: refused.
	check(!window.create("second", 320, 200, TRUE) && window.getWindow() != nullptr, "a second create is refused");

	// Overflowing the key queue drops events: the next read is KEY_LOST (Keyboard
	// then resets its key states), and the stale queued keys are gone.
	struct RawKeyboard : SDL3Keyboard
	{
		UnsignedByte read() { KeyboardIO k; getKey(&k); return k.key; }
	} raw;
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

	SDL_Event quit;
	SDL_zero(quit);
	quit.type = SDL_EVENT_QUIT;
	SDL_PushEvent(&quit);
	window.pumpEvents();
	check(window.quitRequested(), "SDL_EVENT_QUIT sets quitRequested");
	window.destroy();
}
#endif

#if RTS_HAVE_OPENAL_AUDIO
void testOpenAL()
{
	{
		// -noaudio (GlobalData::m_audioOn false): no device is opened.
		GlobalData *saved = TheWritableGlobalData;
		GlobalData *noAudio = NEW GlobalData;	// as the startup creates it
		noAudio->m_audioOn = FALSE;
		TheWritableGlobalData = noAudio;
		{
			OpenALAudioManager silent;
			silent.openDevice();
			check(silent.getDevice() == nullptr, "-noaudio opens no OpenAL device");
		}
		TheWritableGlobalData = saved;
		delete noAudio;
	}
	OpenALAudioManager audio;
	audio.openDevice();
	check(audio.getDevice() != nullptr, "OpenALAudioManager opens a device");
	std::printf("OpenAL: device '%s', %u provider(s)\n", audio.getOpenedDeviceName().str(), audio.getProviderCount());
	if (audio.getDevice() == nullptr)
		return;
	check(audio.getProviderCount() >= 1 && audio.getProviderIndex(audio.getProviderName(0)) == 0, "devices are the providers");
	Coord3D pos = { 100.0f, 200.0f, 30.0f };
	audio.setListenerPosition(&pos, &pos);
	audio.update();
	ALfloat x = 0, y = 0, z = 0;
	alGetListener3f(AL_POSITION, &x, &y, &z);
	check(x == 100.0f && y == 200.0f && z == 30.0f, "the listener follows the engine's listener position");
	audio.selectProvider(0);
	check(audio.getDevice() != nullptr && audio.getSelectedProvider() == 0, "selecting a provider reopens its device");
	audio.closeDevice();
	check(audio.getDevice() == nullptr, "the device closes");
}
#endif

} // namespace

int main()
{
	headless::Startup startup;
	startup.initMemory();
#if RTS_HAVE_SDL3_DEVICE
	testSDL3();
#endif
#if RTS_HAVE_OPENAL_AUDIO
	testOpenAL();
#endif
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
