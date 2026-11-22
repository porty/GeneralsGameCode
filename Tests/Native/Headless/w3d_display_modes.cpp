// The native W3D client's display modes end to end (w3d_frame.h,
// checkDisplay; batch 43): only synthetic SDL events pushed at the engine's
// own windows (as batches 38-39), on SDL's offscreen driver (the window
// shown on no display: hidden windows do not take full screen's size). The
// driver's init mode with -noshellmap (a still background: the frame
// compares with a grid); the display's full-screen modes are the test's
// (RTS_W3D_TEST_DISPLAY_MODES: the offscreen driver has none) besides its
// 1024 x 768 desktop.
//
// Kinds (RTS_W3D_DISPLAY):
//   windowed    (-win) the modes the shim lists and the options menu's
//               resolution box offers; OPTIONS, the box's 1024 x 768 by
//               clicks, ACCEPT, the confirmation's OK: the back buffer, the
//               window and its HWND 1024 x 768, the main menu laid out again
//               for the new size (its buttons scaled), Options.ini's
//               "Resolution = 1024 768", the frame against a grid at the new
//               size (RTS_W3D_DISPLAY_GRID), a click at the new layout
//               landing; then 800 x 600, ACCEPT and the confirmation's
//               CANCEL: back to 1024 x 768, Options.ini too; full screen
//               and back through Display::setDisplayMode (the retail menu has
//               no windowed control): the window over the display, the
//               cursor captured (the engine's full-screen menu rule), a click
//               landing; a bit depth of 7 (32 instead) and a 0 x 0 mode
//               (refused) through the same call; EXIT GAME.
//   fullscreen  (-fullscreen; Options.ini's "Resolution = 1000 700", no mode:
//               800 x 600 instead, noted) the window desktop full screen over
//               the 1024 x 768 display, the 800 x 600 back buffer stretched
//               over it, the cursor captured; clicks landing through the
//               stretch; 1280 x 1024 by the options menu (shrunk over the
//               display) and its persistence; windowed and full screen again
//               through setDisplayMode (the capture released and taken);
//               EXIT GAME and the quit box's YES.
//   refused     (-fullscreen, a platform refusing full screen, exclusive
//               asked) noted twice (no exclusive mode, full screen refused),
//               the window windowed at 800 x 600, the engine's display told
//               (the windowed capture rules), the menus usable, a resolution
//               change refused again and windowed at its size; EXIT GAME.
//   stored      (Options.ini from RTS_W3D_OPTIONS_INI) the display at
//               RTS_W3D_DISPLAY_EXPECT=WxH and a display line containing
//               RTS_W3D_DISPLAY_EXPECT_LOG, the menu usable; EXIT GAME.
// Logic does not run in the menus (the lockstep match with display changes
// checks the CRCs: w3d_match.cpp, RTS_W3D_MATCH_DISPLAY_CHANGES).
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include <windows.h>

#include "w3d_frame.h"
#include "W3DNativeDevice/W3DNativeClient.h"
#include "SDL3Device/GameClient/SDL3Window.h"

#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "GameClient/Display.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/Mouse.h"
#include "GameClient/Shell.h"
#include "GameClient/WindowLayout.h"

#include <SDL3/SDL.h>

#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace w3dframe
{

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("modes: %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

void note(const std::string &what)
{
	std::printf("modes: %s\n", what.c_str());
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

void frames(int n)
{
	for (int i = 0; i < n; ++i)
		TheGameEngine->update();
}

template <typename Cond> bool framesUntilSeconds(Cond cond, double seconds)
{
	const auto start = std::chrono::steady_clock::now();
	while (!cond() && !TheGameEngine->getQuitting() && std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < seconds)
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

/// The engine's pixel (the back buffer's) in SDL's window coordinates: the
/// back buffer is stretched over the window's pixels (windowed at another
/// size, or full screen over the display), SDL's coordinates are those
/// pixels over the density; the pixel's centre.
void toWindow(float &x, float &y)
{
	SDL_Window *w = sdlWindow();
	if (!w || !TheDisplay)
		return;
	int pw = 0, ph = 0;
	SDL_GetWindowSizeInPixels(w, &pw, &ph);
	const float density = SDL_GetWindowPixelDensity(w);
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

void pushButton(bool down, float x, float y)
{
	toWindow(x, y);
	SDL_Event e = {};
	e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	e.button.windowID = windowId();
	e.button.button = SDL_BUTTON_LEFT;
	e.button.down = down;
	e.button.clicks = 1;
	e.button.x = x;
	e.button.y = y;
	SDL_PushEvent(&e);
}

auto s_lastClick = std::chrono::steady_clock::now() - std::chrono::seconds(10);

void clickAt(int x, int y)
{
	// Not within the double-click time of the last click (two clicks of a
	// combo box's list would be a double click).
	framesUntilSeconds([] { return std::chrono::steady_clock::now() - s_lastClick > std::chrono::milliseconds(700); }, 2.0);
	pushMotion(float(x), float(y));
	frames(2);
	pushButton(true, float(x), float(y));
	pushButton(false, float(x), float(y));
	frames(2);
	s_lastClick = std::chrono::steady_clock::now();
}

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

struct Box
{
	Int x = 0, y = 0, w = 0, h = 0;
};

Box boxOf(GameWindow *window)
{
	Box b;
	if (window)
	{
		window->winGetScreenPosition(&b.x, &b.y);
		window->winGetSize(&b.w, &b.h);
	}
	return b;
}

void click(GameWindow *window)
{
	const Box b = boxOf(window);
	clickAt(b.x + b.w / 2, b.y + b.h / 2);
}

bool settled()
{
	return TheShell && TheShell->isAnimFinished() && (!TheTransitionHandler || TheTransitionHandler->isFinished());
}

bool shownNamed(const char *name)
{
	return shown(windowNamed(name));
}

/// The main menu up: its buttons shown, the shell's animations finished.
bool mainMenuReady(double seconds = 120.0)
{
	return framesUntilSeconds([] {
		return shownNamed("MainMenu.wnd:ButtonOptions") && shownNamed("MainMenu.wnd:ButtonExit") && settled();
	}, seconds);
}

bool optionsOpen()
{
	return shownNamed("OptionsMenu.wnd:OptionsMenuParent") && shownNamed("OptionsMenu.wnd:ButtonAccept") && settled();
}

/// OPTIONS clicked, the options menu up.
bool openOptions()
{
	GameWindow *options = windowNamed("MainMenu.wnd:ButtonOptions");
	if (!shown(options))
		return false;
	// Hovered first (a click during the button's transition is ignored).
	const Box b = boxOf(options);
	pushMotion(float(b.x + b.w / 2), float(b.y + b.h / 2));
	frames(5);
	click(options);
	return framesUntilSeconds(optionsOpen, 120.0);
}

/// The options menu's BACK, the main menu again.
bool closeOptions()
{
	click(windowNamed("OptionsMenu.wnd:ButtonBack"));
	return framesUntilSeconds([] { return !shownNamed("OptionsMenu.wnd:OptionsMenuParent"); }, 60.0) && mainMenuReady(60.0);
}

/// The texts of the resolution box's entries.
std::vector<std::string> comboEntries(GameWindow *combo)
{
	std::vector<std::string> out;
	GameWindow *list = combo ? GadgetComboBoxGetListBox(combo) : nullptr;
	const Int n = list ? GadgetListBoxGetNumEntries(list) : 0;
	for (Int i = 0; i < n; ++i)
	{
		const UnicodeString text = GadgetListBoxGetText(list, i);
		std::string s;
		for (const WideChar *p = text.str(); p && *p; ++p)
			s += char(*p < 128 ? *p : '?');
		out.push_back(s);
	}
	return out;
}

std::string joined(const std::vector<std::string> &v)
{
	std::string s;
	for (const std::string &e : v)
		s += (s.empty() ? "" : ", ") + e;
	return s;
}

/// The resolution box's entry TEXT chosen by clicks: the box's drop-down
/// button opens its list, the entry's row is clicked. Whether the box shows
/// it selected.
bool chooseResolution(const std::string &text)
{
	GameWindow *combo = windowNamed("OptionsMenu.wnd:ComboBoxResolution");
	if (!shown(combo))
	{
		check(false, "the resolution box is shown");
		return false;
	}
	const std::vector<std::string> entries = comboEntries(combo);
	Int index = -1;
	for (size_t i = 0; i < entries.size(); ++i)
		if (entries[i] == text)
			index = Int(i);
	if (index < 0)
	{
		check(false, "the resolution box offers " + text + " (" + joined(entries) + ")");
		return false;
	}
	GameWindow *drop = GadgetComboBoxGetDropDownButton(combo);
	GameWindow *list = GadgetComboBoxGetListBox(combo);
	click(drop ? drop : combo);
	if (!framesUntilSeconds([&] { return shown(list); }, 10.0))
	{
		check(false, "a click on the resolution box's button opens its list");
		return false;
	}
	frames(3);
	// The row's position: the list's entry under each scan line.
	const Box lb = boxOf(list);
	Int rowY = -1;
	for (Int y = lb.y + 1; y < lb.y + lb.h - 1 && rowY < 0; ++y)
	{
		Int row = -1, column = -1;
		GadgetListBoxGetEntryBasedOnXY(list, lb.x + lb.w / 3, y, row, column);
		if (row == index)
		{
			Int last = y;
			for (Int z = y; z < lb.y + lb.h - 1; ++z)
			{
				Int r2 = -1;
				GadgetListBoxGetEntryBasedOnXY(list, lb.x + lb.w / 3, z, r2, column);
				if (r2 != index)
					break;
				last = z;
			}
			rowY = (y + last) / 2;
		}
	}
	if (rowY < 0)
	{
		check(false, fmt("the list shows the entry %d (%s)", int(index), text.c_str()));
		return false;
	}
	clickAt(lb.x + lb.w / 3, rowY);
	frames(3);
	Int selected = -1;
	GadgetComboBoxGetSelectedPos(combo, &selected);
	return selected == index;
}

/// The engine's message box (MessageBox.wnd, the quit box) button NAME
/// shown and clicked.
bool clickBoxButton(const char *name, double seconds = 60.0)
{
	if (!framesUntilSeconds([&] { return shownNamed(name) && settled(); }, seconds))
		return false;
	frames(3);
	click(windowNamed(name));
	return framesUntilSeconds([&] { return !shownNamed(name); }, 30.0);
}

/// Options.ini's Resolution line in the user data ("" when none).
std::string storedResolution()
{
	const std::string path = std::string(TheGlobalData->getPath_UserData().str()) + "Options.ini";
	std::ifstream in(path);
	std::string line, found;
	while (std::getline(in, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		// (The key exactly: ResolutionFontAdjustment is another.)
		const size_t eq = line.find('=');
		if (eq != std::string::npos && line.compare(0, 10, "Resolution") == 0 && line.find_first_not_of(' ', 10) == eq)
			found = line;
	}
	return found;
}

/// A key's line in Options.ini, any case ("" when none).
bool storedKey(const char *key)
{
	const std::string path = std::string(TheGlobalData->getPath_UserData().str()) + "Options.ini";
	std::ifstream in(path);
	std::string line;
	const size_t n = std::strlen(key);
	while (std::getline(in, line))
		if (line.size() >= n && strncasecmp(line.c_str(), key, n) == 0)
			return true;
	return false;
}

bool logged(const char *text)
{
	for (const std::string &l : w3dnative::displayLogLines())
		if (l.find(text) != std::string::npos)
			return true;
	return false;
}

/// The back buffer, window, HWND and engine sizes at once.
struct Sizes
{
	int engineW = 0, engineH = 0, backW = 0, backH = 0, clientW = 0, clientH = 0;
	w3dnative::DisplayState d;
};

Sizes sizes()
{
	Sizes s;
	s.engineW = TheDisplay ? int(TheDisplay->getWidth()) : 0;
	s.engineH = TheDisplay ? int(TheDisplay->getHeight()) : 0;
	std::vector<uint8_t> rgba;
	w3dnative::readBackBuffer(rgba, s.backW, s.backH);
	w3dnative::appClientSize(s.clientW, s.clientH);
	s.d = w3dnative::displayState();
	return s;
}

std::string text(const Sizes &s)
{
	return fmt("engine %dx%d, back buffer %dx%d, HWND %dx%d, window %dx%d pixels (%dx%d at %g), %s%s, cursor %s", s.engineW, s.engineH, s.backW,
		s.backH, s.clientW, s.clientH, s.d.pixelWidth, s.d.pixelHeight, s.d.width, s.d.height, double(s.d.density), s.d.state.c_str(),
		s.d.refused ? " (refused)" : "", s.d.mouseGrabbed ? "grabbed" : "free");
}

/// The window windowed at the engine's size, or full screen over the display.
bool windowedAt(const Sizes &s, int w, int h)
{
	return s.engineW == w && s.engineH == h && s.backW == w && s.backH == h && !s.d.fullscreen && !s.d.sdlFullscreen && s.d.pixelWidth == w
		&& s.d.pixelHeight == h && s.clientW == w && s.clientH == h;
}

bool fullscreenAt(const Sizes &s, int w, int h)
{
	int dw = 0, dh = 0;
	std::vector<std::pair<int, int>> modes;
	w3dnative::displayModes(modes, dw, dh);
	return s.engineW == w && s.engineH == h && s.backW == w && s.backH == h && s.d.fullscreen && s.d.sdlFullscreen && s.d.pixelWidth == dw
		&& s.d.pixelHeight == dh && s.clientW == dw && s.clientH == dh;
}

/// The engine's cursor capture as SDL's grab, and the rule it follows.
void checkCapture(bool expected, const char *why)
{
	frames(3);
	const w3dnative::DisplayState d = w3dnative::displayState();
	const bool engine = TheMouse && TheMouse->isCursorCaptured();
	check(d.mouseGrabbed == expected && engine == expected,
		fmt("the cursor %s (%s; SDL's grab %d, the engine's capture %d)", expected ? "captured" : "free", why, int(d.mouseGrabbed), int(engine)));
}

/// A resolution chosen in the options menu and accepted (ACCEPT, then the
/// confirmation's OK or CANCEL). Returns whether the confirmation was up.
bool changeResolution(const std::string &entry, bool keep, std::string *storedBetween = nullptr)
{
	if (!openOptions())
	{
		check(false, "a click on OPTIONS opens the options menu");
		return false;
	}
	if (!chooseResolution(entry))
	{
		check(false, "the resolution box's " + entry + " chosen by clicks");
		return false;
	}
	click(windowNamed("OptionsMenu.wnd:ButtonAccept"));
	const char *button = keep ? "MessageBox.wnd:ButtonOk" : "MessageBox.wnd:ButtonCancel";
	const bool asked = framesUntilSeconds([&] { return shownNamed(button) && settled(); }, 120.0);
	check(asked, fmt("ACCEPT: the options menu closes, the resolution's confirmation asks (%s)", button));
	if (!asked)
		return false;
	if (storedBetween)
		*storedBetween = storedResolution();
	check(clickBoxButton(button), fmt("the confirmation's %s clicked", keep ? "OK" : "CANCEL"));
	mainMenuReady(120.0);
	frames(5);
	return true;
}

int expectWH(const char *text, int &w, int &h)
{
	return text && std::sscanf(text, "%dx%d", &w, &h) == 2 ? 1 : 0;
}

void exitGame()
{
	GameWindow *exitButton = windowNamed("MainMenu.wnd:ButtonExit");
	check(!TheGameEngine->getQuitting(), "not quitting before EXIT GAME");
	click(exitButton);
	// Full screen (GameData's Windowed off): the quit box asks first.
	if (!TheGlobalData->m_windowed)
		check(clickBoxButton("QuitMessageBox.wnd:ButtonYes"), "full screen: EXIT GAME asks (the quit box), its YES clicked");
	check(framesUntilSeconds([] { return TheGameEngine->getQuitting(); }, 120.0), "EXIT GAME quits the engine");
}

bool menuClickLands(const char *where)
{
	const bool opened = openOptions();
	const bool closed = opened && closeOptions();
	check(opened && closed, fmt("%s: a click on OPTIONS lands (the options menu opens) and BACK returns", where));
	return opened && closed;
}

int checkWindowed()
{
	std::vector<std::pair<int, int>> modes;
	int dw = 0, dh = 0;
	w3dnative::displayModes(modes, dw, dh);
	std::string list;
	for (const auto &m : modes)
		list += (list.empty() ? "" : ",") + std::to_string(m.first) + "x" + std::to_string(m.second);
	check(list == "800x600,1024x768,1280x1024,1600x1200" && dw == 1024 && dh == 768,
		"the shim's modes: the test's and the offscreen desktop's, ascending (" + list + "; the desktop " + fmt("%dx%d)", dw, dh));
	// The desktop as the engine's Win32 calls see it (the monitor
	// Resize_And_Position_Window centres a window in): the current mode's.
	check(GetSystemMetrics(SM_CXSCREEN) == 1024 && GetSystemMetrics(SM_CYSCREEN) == 768,
		fmt("the desktop the engine's Win32 calls answer: %d x %d", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)));
	std::string engine;
	for (Int i = 0; TheDisplay && i < TheDisplay->getDisplayModeCount(); ++i)
	{
		Int x = 0, y = 0, b = 0;
		TheDisplay->getDisplayModeDescription(i, &x, &y, &b);
		engine += fmt("%s%dx%dx%d", engine.empty() ? "" : ",", int(x), int(y), int(b));
	}
	check(engine == "800x600x32,1024x768x32,1280x1024x32,1600x1200x32", "the engine's resolution list (W3DDisplay): " + engine);
	Sizes s = sizes();
	check(windowedAt(s, 800, 600) && TheDisplay->getWindowed(), "started windowed at 800 x 600: " + text(s));
	pushFocus();
	frames(2);
	check(mainMenuReady(), "the main menu is up");
	checkCapture(false, "the windowed menu: the engine's default leaves it free");
	const Box before = boxOf(windowNamed("MainMenu.wnd:ButtonOptions"));
	// The options menu's resolution box offers the engine's list.
	if (openOptions())
	{
		GameWindow *combo = windowNamed("OptionsMenu.wnd:ComboBoxResolution");
		const std::vector<std::string> entries = comboEntries(combo);
		check(joined(entries) == "800 x 600, 1024 x 768, 1280 x 1024, 1600 x 1200" && GadgetComboBoxGetText(combo).compare(L"800 x 600") == 0,
			"the resolution box: " + joined(entries) + " (800 x 600 selected)");
		closeOptions();
	}
	else
		check(false, "a click on OPTIONS opens the options menu");

	// 1024 x 768 by the menu, kept.
	std::string between;
	if (changeResolution("1024 x 768", true, &between))
	{
		s = sizes();
		check(windowedAt(s, 1024, 768), "1024 x 768 kept: the back buffer, the window and its HWND follow (" + text(s) + ")");
		check(TheGlobalData->m_xResolution == 1024 && TheGlobalData->m_yResolution == 768 && between == "Resolution = 1024 768"
				&& storedResolution() == "Resolution = 1024 768" && !storedKey("Windowed"),
			"Options.ini: \"" + storedResolution() + "\" (written at ACCEPT: \"" + between + "\"), no Windowed key (as the Windows engine)");
		const Box after = boxOf(windowNamed("MainMenu.wnd:ButtonOptions"));
		const double sx = after.w > 0 ? double(after.w) / before.w : 0, sy = after.h > 0 ? double(after.h) / before.h : 0;
		check(std::fabs(after.x - before.x * 1.28) <= 2 && std::fabs(after.y - before.y * 1.28) <= 2 && std::fabs(sx - 1.28) < 0.02
				&& std::fabs(sy - 1.28) < 0.02,
			fmt("the main menu laid out for 1024 x 768: OPTIONS at (%d, %d) %d x %d, at 800 x 600 (%d, %d) %d x %d (x %.3f, %.3f)", int(after.x),
				int(after.y), int(after.w), int(after.h), int(before.x), int(before.y), int(before.w), int(before.h), sx, sy));
		// The frame at the new size against its grid (the cursor away, masked).
		pushMotion(4.0f, 4.0f);
		frames(30);
		std::vector<uint8_t> rgba;
		int w = 0, h = 0;
		w3dnative::readBackBuffer(rgba, w, h);
		savePng("w3d_display_1024x768.png", rgba, w, h);
		s_failures += checkAgainstGrid(std::getenv("RTS_W3D_DISPLAY_GRID"), "w3d_display_1024x768", rgba, w, h);
		menuClickLands("1024 x 768");
	}
	// 800 x 600 by the menu, declined: back to 1024 x 768.
	if (changeResolution("800 x 600", false, &between))
	{
		s = sizes();
		check(windowedAt(s, 1024, 768) && between == "Resolution = 800 600" && storedResolution() == "Resolution = 1024 768",
			"declined: 1024 x 768 again, Options.ini \"" + storedResolution() + "\" (\"" + between + "\" until the CANCEL): " + text(s));
		menuClickLands("declined");
	}
	// Full screen and back (Display::setDisplayMode: the state the options
	// menu passes; nothing in the retail menu changes it).
	if (TheDisplay->setDisplayMode(1024, 768, 32, FALSE))
	{
		frames(5);
		s = sizes();
		check(fullscreenAt(s, 1024, 768) && !TheDisplay->getWindowed(), "setDisplayMode(1024, 768, full screen): " + text(s));
		checkCapture(true, "the full-screen menu: the engine's default captures it");
		menuClickLands("full screen");
	}
	else
		check(false, "setDisplayMode(1024, 768, full screen) succeeds");
	Bool ok = TheDisplay->setDisplayMode(1024, 768, 32, TRUE);
	s = sizes();
	check(ok && windowedAt(s, 1024, 768) && TheDisplay->getWindowed(), "setDisplayMode(1024, 768, windowed): windowed again (" + text(s) + ")");
	checkCapture(false, "windowed again");
	// Bad requests through the same call.
	check(TheDisplay->setDisplayMode(1024, 768, 7, TRUE) && TheDisplay->getBitDepth() == 32 && logged("setDisplayMode: a bit depth of 7: 32 instead"),
		fmt("a bit depth of 7: 32 instead, noted (the display's %u)", unsigned(TheDisplay->getBitDepth())));
	ok = TheDisplay->setDisplayMode(0, 0, 32, TRUE);
	s = sizes();
	check(!ok && windowedAt(s, 1024, 768) && logged("setDisplayMode refused: the stored resolution 0 x 0"),
		"0 x 0: refused, nothing changed, noted (" + text(s) + ")");
	const w3dnative::DeviceReport r = w3dnative::deviceReport();
	const std::vector<std::string> problems = deviceProblems(r);
	check(problems.empty() && r.windowDevices == 1, fmt("the GL device's report is clean over the changes (%d problem(s)%s%s), one device for the window",
		int(problems.size()), problems.empty() ? "" : ": ", problems.empty() ? "" : problems[0].c_str()));
	exitGame();
	return s_failures;
}

int checkFullscreen()
{
	check(logged("the stored resolution 1000 x 700 is not one of the display's modes (full screen): 800 x 600 instead"),
		"Options.ini's 1000 x 700, no mode: 800 x 600 instead, noted");
	Sizes s = sizes();
	check(fullscreenAt(s, 800, 600) && !s.d.exclusive && !TheDisplay->getWindowed(),
		"started full screen: desktop full screen over the display, the 800 x 600 back buffer stretched (" + text(s) + ")");
	pushFocus();
	frames(2);
	check(mainMenuReady(), "the main menu is up");
	checkCapture(true, "the full-screen menu");
	menuClickLands("800 x 600 stretched over 1024 x 768");
	if (changeResolution("1280 x 1024", true))
	{
		s = sizes();
		check(fullscreenAt(s, 1280, 1024) && storedResolution() == "Resolution = 1280 1024",
			"1280 x 1024 kept: full screen still, the back buffer shrunk over the display; Options.ini \"" + storedResolution() + "\": " + text(s));
		checkCapture(true, "the full-screen menu after the change");
		menuClickLands("1280 x 1024 shrunk over 1024 x 768");
	}
	Bool ok = TheDisplay->setDisplayMode(1280, 1024, 32, TRUE);
	s = sizes();
	check(ok && windowedAt(s, 1280, 1024) && TheDisplay->getWindowed(),
		"setDisplayMode(1280, 1024, windowed): windowed at 1280 x 1024 (larger than the display: as on Windows): " + text(s));
	checkCapture(false, "the windowed menu");
	menuClickLands("windowed 1280 x 1024");
	ok = TheDisplay->setDisplayMode(1280, 1024, 32, FALSE);
	s = sizes();
	check(ok && fullscreenAt(s, 1280, 1024), "full screen again: " + text(s));
	checkCapture(true, "full screen again");
	exitGame();
	return s_failures;
}

int checkRefused()
{
	check(logged("the display has no mode of 800 x 600 pixels for exclusive full screen: desktop full screen")
			&& logged("full screen was refused by the video driver") && logged("the engine's display told"),
		"exclusive asked, no such mode, then full screen refused: three notes");
	Sizes s = sizes();
	check(windowedAt(s, 800, 600) && s.d.refused && TheDisplay->getWindowed() && !TheGlobalData->m_windowed,
		"windowed at 800 x 600 instead, the engine's display windowed (the setting still full screen): " + text(s));
	pushFocus();
	frames(2);
	check(mainMenuReady(), "the main menu is up");
	checkCapture(false, "the windowed rules");
	menuClickLands("refused");
	if (changeResolution("1024 x 768", true))
	{
		s = sizes();
		check(windowedAt(s, 1024, 768) && s.d.refused && s.d.refusals >= 2 && storedResolution() == "Resolution = 1024 768",
			"1024 x 768: full screen refused again, windowed at the new size: " + text(s));
		menuClickLands("refused, 1024 x 768");
	}
	exitGame();
	return s_failures;
}

int checkStored()
{
	int w = 0, h = 0;
	const char *expect = std::getenv("RTS_W3D_DISPLAY_EXPECT");
	const char *expectLog = std::getenv("RTS_W3D_DISPLAY_EXPECT_LOG");
	if (!expectWH(expect, w, h) || !expectLog)
	{
		check(false, "RTS_W3D_DISPLAY_EXPECT=WxH and RTS_W3D_DISPLAY_EXPECT_LOG are set");
		return s_failures;
	}
	const Sizes s = sizes();
	check(logged(expectLog), std::string("noted: \"") + expectLog + "\"");
	check(windowedAt(s, w, h), fmt("the display at %d x %d: ", w, h) + text(s));
	pushFocus();
	frames(2);
	check(mainMenuReady(), "the main menu is up");
	menuClickLands("the replaced resolution");
	exitGame();
	return s_failures;
}

} // namespace

int checkDisplay(const char *kind)
{
	s_failures = 0;
	const std::string k = kind ? kind : "";
	note("kind " + k + "; " + text(sizes()));
	for (const std::string &l : w3dnative::displayLogLines())
		note("logged: " + l);
	if (k == "windowed")
		return checkWindowed();
	if (k == "fullscreen")
		return checkFullscreen();
	if (k == "refused")
		return checkRefused();
	if (k == "stored")
		return checkStored();
	check(false, "RTS_W3D_DISPLAY names a kind: windowed, fullscreen, refused or stored (" + k + ")");
	return s_failures;
}

} // namespace w3dframe
