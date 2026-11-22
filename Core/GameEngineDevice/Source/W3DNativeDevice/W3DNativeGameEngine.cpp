/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// The native W3D client's game engine (W3DNativeClient.h): Win32GameEngine's
// factories with the native devices, WinMain's globals the device layer
// names, and the application window over the D3D8 shim's GL window.
// Compiled like the W3D device library (the D3D8 shim's headers first).

#include <windows.h>

#include "Common/AudioManagerDummy.h"
#include "Common/GameAudio.h"
#if defined(RTS_HAVE_OPENAL_AUDIO)
#include "OpenALDevice/OpenALAudioManager.h"
#endif
#if defined(RTS_HAVE_FFMPEG_VIDEO)
#include "NativeVideoDevice/NativeVideoPlayer.h"
#endif
#include "VideoDevice/Bink/BinkVideoPlayer.h"
#include "Common/BIGFileSystem.h"
#include "Common/GameEngine.h"
#include "Common/MessageStream.h"
#include "Common/Radar.h"
#include "GameClient/ParticleSys.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/NetworkInterface.h"
#include "StdDevice/Common/StdLocalFileSystem.h"
#include "W3DDevice/Common/W3DFunctionLexicon.h"
#include "W3DDevice/Common/W3DModuleFactory.h"
#include "W3DDevice/Common/W3DRadar.h"
#include "W3DDevice/Common/W3DThingFactory.h"
#include "W3DDevice/GameClient/W3DGameClient.h"
#include "W3DDevice/GameLogic/W3DGameLogic.h"
#include "SDL3Device/GameClient/SDL3Keyboard.h"
#include "SDL3Device/GameClient/SDL3Mouse.h"
#include "SDL3Device/GameClient/SDL3Window.h"
#include "W3DNativeDevice/W3DNativeClient.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/ww3d.h"

#include "D3D8Shim/DisplayModes.h"
#include "D3D8Shim/GLWindow.h"
#include "D3D8Shim/Shim.h"
#include "D3D8Shim/Window.h"
#include "RenderBackend/GL.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <new>

// WinMain.cpp's globals the device layer names: the application window
// (W3DDisplay::init gives it to WW3D::Init; W3DDisplay::draw and the engine
// skip frames while it is minimized).
HWND ApplicationHWnd = nullptr;

// Win32OSDisplay.cpp's: keeps the display awake during a long load.
void OSDisplaySetBusyState(Bool busyDisplay, Bool busySystem)
{
	if (SDL_WasInit(SDL_INIT_VIDEO))
	{
		if (busyDisplay)
			SDL_DisableScreenSaver();
		else
			SDL_EnableScreenSaver();
	}
}

namespace
{

std::function<void()> g_serviceHook;
bool g_openAL = false;
std::unique_ptr<d3d8shim::GLWindow> g_window;
// The event loop (WinMain's message loop and WndProc): the platform layer's
// SDL3Window over the GL window, feeding the engine's keyboard and mouse
// (the SDL3 devices W3DGameClient's native shadow creates), the focus, the
// close request and the text input; each event goes to the GL window too
// (its sizes and moves).
std::unique_ptr<SDL3Window> g_input;
// The display's modes (createAppWindow, rebuilt when the display changes;
// batches 43, 43b): what the engine lists. The shim's list is it with the
// desktop full-screen sizes in use that are no display mode (g_extraModes;
// publishModes).
d3d8shim::ModeList g_modeList;
std::vector<std::pair<int, int>> g_extraModes;
d3d8shim::FullscreenKind g_kind = d3d8shim::FullscreenKind::Desktop;
int g_maxSide = d3d8shim::DEFAULT_MAX_SIDE;	///< the device's largest back buffer side (GetDeviceCaps)
std::string g_testModes;	///< the test's display modes (AppWindowOptions::testModes; setTestDisplayModes)
std::string g_testDesktop;	///< the test's desktop mode (AppWindowOptions::testDesktop)
uint32_t g_seenDisplayChanges = 0, g_seenStateChanges = 0, g_modeRebuilds = 0;
std::function<void()> g_displayListener;
std::vector<std::string> g_displayLines;	///< displayLog's lines (tests)

/// The engine's keyboard and mouse as the event loop's input (null when the
/// engine has none, or not the SDL3 devices).
void bindInput()
{
	if (g_input)
		g_input->setInput(dynamic_cast<SDL3Keyboard *>(TheKeyboard), dynamic_cast<SDL3Mouse *>(TheMouse));
}

/// Win32GameEngine with the native devices.
class W3DNativeGameEngine : public GameEngine
{
public:
	virtual ~W3DNativeGameEngine() override
	{
		// The keyboard and mouse go with the client: the event loop forgets them.
		if (g_input)
			g_input->setInput(nullptr, nullptr);
	}
	/// Win32GameEngine::update: the engine's update, then, while the window
	/// is minimised (IsIconic: the event loop's state), a wait that keeps
	/// servicing the window (and the LAN) until it is restored; a single
	/// player game does not advance meanwhile (Internet and LAN games, and a
	/// quitting engine, go on). Then the window's events.
	virtual void update() override
	{
		GameEngine::update();
		if (ApplicationHWnd && ::IsIconic(ApplicationHWnd))
		{
			while (ApplicationHWnd && ::IsIconic(ApplicationHWnd))
			{
				// Alt-tabbed out: sleep a bit and process the window's events
				// so that it can be restored.
				SDL_Delay(5);
				serviceWindowsOS();
				if (TheLAN != nullptr)
				{
					// Other players' messages are still answered.
					TheLAN->setIsActive(isActive());
					TheLAN->update();
				}
				if (TheGameEngine->getQuitting() || TheGameLogic->isInInternetGame() || TheGameLogic->isInLanGame())
					break;	// keep running
			}
			// Win32GameEngine's wake-up for Miles after a minimised spell (the
			// music volume set again); harmless for the native managers.
			AudioAffect aa = (AudioAffect)0x10;
			TheAudio->setVolume(TheAudio->getVolume(aa), aa);
		}
		serviceWindowsOS();
	}
	/// WinMain's message pump: SDL's events for the window, through the
	/// platform layer's SDL3Window (WndProc's cases: keys, mouse, text, focus;
	/// a quit or the window's close request does what WM_CLOSE does: in a
	/// match the quit menu, MSG_META_DEMO_INSTANT_QUIT, else the engine quits).
	virtual void serviceWindowsOS() override
	{
		if (g_serviceHook)
			g_serviceHook();
		bindInput();
		w3dnative::pumpEvents();
	}

protected:
	virtual GameLogic *createGameLogic() override { return NEW W3DGameLogic; }
	virtual GameClient *createGameClient() override { return NEW W3DGameClient; }
	virtual ModuleFactory *createModuleFactory() override { return NEW W3DModuleFactory; }
	virtual ThingFactory *createThingFactory() override { return NEW W3DThingFactory; }
	virtual FunctionLexicon *createFunctionLexicon() override { return NEW W3DFunctionLexicon; }
	virtual LocalFileSystem *createLocalFileSystem() override { return NEW StdLocalFileSystem; }
	virtual ArchiveFileSystem *createArchiveFileSystem() override { return NEW BIGFileSystem; }
	virtual Radar *createRadar(Bool dummy) override
	{
		if (dummy)
			return NEW RadarDummy;
		return NEW W3DRadar;
	}
	// No embedded browser natively (W3DWebBrowser is COM/ATL).
	virtual WebBrowser *createWebBrowser() override { return nullptr; }
	// The device-free audio manager; with RTS_NATIVE_AUDIO=openal, in a build
	// with the platform layer's OpenAL Soft device, that one (-noaudio, as
	// Win32GameEngine's dummy, keeps the device-free one).
	virtual AudioManager *createAudioManager(Bool dummy) override
	{
#if defined(RTS_HAVE_OPENAL_AUDIO)
		const char *choice = std::getenv("RTS_NATIVE_AUDIO");
		if (!dummy && choice && std::strcmp(choice, "openal") == 0)
		{
			g_openAL = true;
			return NEW OpenALAudioManager;
		}
#endif
		g_openAL = false;
		return NEW AudioManagerDummy;
	}
	virtual ParticleSystemManager *createParticleSystemManager(Bool dummy) override
	{
		if (dummy)
			return NEW ParticleSystemManagerDummy;
		return NEW W3DParticleSystemManager;
	}
};

// The devices the factory made (DeviceReport): for the window, and the others
// (Direct3DCreate8's adapter device) with the last one's size.
uint32_t g_windowDevices = 0, g_otherDevices = 0, g_otherWidth = 0, g_otherHeight = 0;

rb::GLDevice *currentGLDevice()
{
	IDirect3DDevice8 *d3d = DX8Wrapper::_Get_D3D_Device8();
	return d3d ? dynamic_cast<rb::GLDevice *>(d3d8shim::backendOf(d3d)) : nullptr;
}

} // namespace

// WinMain.cpp's factory, which GameMain calls. As WinMain's: the engine may
// not have existed when the window got the focus (SDL3Window takes the
// window's focus when it adopts it, before the engine is made, and SDL sends
// no event for a focus the window already has), so it is told the current
// focus state (WinMain: engine->setIsActive(isWinMainActive)). Without it
// the engine stayed inactive and the in-match quit menu could not open
// (canOpenQuitMenu; the review of batch 38).
GameEngine *CreateGameEngine()
{
	W3DNativeGameEngine *engine = NEW W3DNativeGameEngine;
	engine->setIsActive(g_input && g_input->hasFocus());
	return engine;
}

namespace w3dnative
{

bool createAppWindow(int width, int height, bool hidden, bool debugDevice, std::string *why)
{
	AppWindowOptions o;
	o.width = width;
	o.height = height;
	o.hidden = hidden;
	o.debugDevice = debugDevice;
	return createAppWindow(o, why);
}

void displayLog(const std::string &text)
{
	std::printf("display: %s\n", text.c_str());
	std::fflush(stdout);
	DEBUG_LOG(("display: %s", text.c_str()));
	try
	{
		g_displayLines.push_back(text);
		if (g_displayLines.size() > 256)
			g_displayLines.erase(g_displayLines.begin());
	}
	catch (const std::bad_alloc &)
	{
	}
}

std::vector<std::string> displayLogLines()
{
	return g_displayLines;
}

namespace
{

/// The display's modes from SDL (and the test's lists), with the device's
/// limit; logged. False when the test's lists are malformed.
bool buildModes(std::string *why)
{
	d3d8shim::ScreenMode desktop;
	std::vector<d3d8shim::ScreenMode> screenModes;
	if (!g_window->screenModes(desktop, screenModes))
	{
		desktop = d3d8shim::ScreenMode();
		desktop.width = 800;
		desktop.height = 600;
	}
	if (!g_testModes.empty() && !d3d8shim::parseScreenModes(g_testModes.c_str(), screenModes))
	{
		if (why)
			*why = "the test's display modes are malformed: " + g_testModes;
		return false;
	}
	std::vector<d3d8shim::ScreenMode> desktopOnly;
	if (!g_testDesktop.empty())
	{
		if (!d3d8shim::parseScreenModes(g_testDesktop.c_str(), desktopOnly) || desktopOnly.size() != 1)
		{
			if (why)
				*why = "the test's desktop mode is malformed: " + g_testDesktop;
			return false;
		}
		desktop = desktopOnly[0];
	}
	g_modeList = d3d8shim::buildModeList(desktop, screenModes, g_maxSide);
	for (const std::string &note : g_modeList.notes)
		displayLog(note);
	std::string text;
	for (const D3DDISPLAYMODE &m : g_modeList.modes)
		text += (text.empty() ? "" : ", ") + std::to_string(m.Width) + "x" + std::to_string(m.Height);
	displayLog("the display's modes (" + std::string(SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "no driver")
		+ (g_testModes.empty() && g_testDesktop.empty() ? "" : ", the test's list") + "): " + text + "; the desktop "
		+ std::to_string(g_modeList.desktop.Width) + "x" + std::to_string(g_modeList.desktop.Height) + "; the device's largest side "
		+ std::to_string(g_modeList.maxSide) + "; full screen " + (g_kind == d3d8shim::FullscreenKind::Exclusive ? "exclusive" : "desktop") + ", "
		+ d3d8shim::presentFitName(g_window->presenter().fullscreenFit()));
	return true;
}

/// The shim's modes: the display's and the desktop full-screen sizes in use
/// (DisplayModes.h: the engine's full-screen device needs its size listed).
void publishModes()
{
	std::vector<D3DDISPLAYMODE> modes = g_modeList.modes;
	for (const auto &e : g_extraModes)
		if (!d3d8shim::listedMode(g_modeList, e.first, e.second))
			modes.push_back(D3DDISPLAYMODE{ UINT(e.first), UINT(e.second), 0, D3DFMT_X8R8G8B8 });
	std::sort(modes.begin(), modes.end(),
		[](const D3DDISPLAYMODE &a, const D3DDISPLAYMODE &b) { return a.Width != b.Width ? a.Width < b.Width : a.Height < b.Height; });
	d3d8shim::setDisplayModes(modes, g_modeList.desktop);
}

/// After the events: the display changed (the mode list rebuilt), the
/// window's state changed (the engine's display told).
void followWindow()
{
	if (!g_window)
		return;
	if (g_window->displayChanges() != g_seenDisplayChanges)
	{
		g_seenDisplayChanges = g_window->displayChanges();
		std::string why;
		const d3d8shim::ModeList old = g_modeList;
		if (buildModes(&why))
		{
			++g_modeRebuilds;
			publishModes();
			displayLog("the display changed: its modes were read again");
		}
		else
		{
			g_modeList = old;
			displayLog("the display changed, its modes not read again: " + why);
		}
	}
	for (const std::string &note : g_window->presenter().takeNotes())
		displayLog(note);
	if (g_window->presenter().changes() != g_seenStateChanges)
	{
		g_seenStateChanges = g_window->presenter().changes();
		if (g_displayListener)
			g_displayListener();
	}
}

} // namespace

bool createAppWindow(const AppWindowOptions &options, std::string *why)
{
	if (g_window)
	{
		if (why)
			*why = "the application window exists";
		return false;
	}
	d3d8shim::GLWindowOptions o;
	o.title = "Command & Conquer Generals";
	o.width = options.width;
	o.height = options.height;
	o.hidden = options.hidden;
	std::string kindNote, fitNote;
	o.fullscreen = d3d8shim::fullscreenKindFrom(options.fullscreen, &kindNote);
	o.fullscreenFit = d3d8shim::fullscreenFitFrom(options.fullscreenScale, &fitNote);
	g_window = d3d8shim::GLWindow::create(o, why);
	if (!g_window)
		return false;
	if (!kindNote.empty())
		displayLog(kindNote);
	if (!fitNote.empty())
		displayLog(fitNote);
	g_kind = o.fullscreen;
	g_extraModes.clear();
	g_seenDisplayChanges = g_window->displayChanges();
	g_seenStateChanges = g_window->presenter().changes();
	g_modeRebuilds = 0;
	setTestFullscreenRefusal(options.testRefuseFullscreen);
	g_testModes = options.testModes;
	g_testDesktop = options.testDesktop;
	d3d8shim::Config config = d3d8shim::config();
	d3d8shim::GLFactoryOptions factory;
	factory.device.debug = options.debugDevice;
	g_windowDevices = g_otherDevices = g_otherWidth = g_otherHeight = 0;
	factory.created = [](rb::GLDevice &, const rb::PresentParams &params) {
		if (params.window && params.window == static_cast<void *>(ApplicationHWnd))
			++g_windowDevices;
		else
			++g_otherDevices, g_otherWidth = params.backBufferWidth, g_otherHeight = params.backBufferHeight;
	};
	config.factory = d3d8shim::glDeviceFactory(factory);
	// The adapter's modes: the desktop's (W3DDisplay picks the resolution
	// from them), given as the configuration's mode list, so that
	// Direct3DCreate8's adapter device, which only answers caps and formats,
	// can be small (it is a GL context of its own on a hidden window, kept
	// for the process's life): 16 x 16, not the desktop's size.
	config.adapterWidth = config.adapterHeight = 16;
	config.modes.clear();
	config.currentMode = D3DDISPLAYMODE{};
	// Each device made or reset for the window: the window follows it
	// (windowed at the back buffer's pixels, or full screen), and says so.
	config.presented = [](const rb::PresentParams &params) {
		if (!g_window || params.window != static_cast<void *>(g_window->hwnd()))
			return;
		g_window->present(params);
		for (const std::string &note : g_window->presenter().takeNotes())
			displayLog(note);
		int pw = 0, ph = 0;
		g_window->pixelSize(pw, ph);
		char text[200];
		std::snprintf(text, sizeof(text), "the device presents %u x %u %s; the window %s, %d x %d pixels (density %g)",
			unsigned(params.backBufferWidth), unsigned(params.backBufferHeight), params.windowed ? "windowed" : "full screen",
			d3d8shim::screenStateName(g_window->presenter().state()), pw, ph, double(SDL_GetWindowPixelDensity(g_window->window())));
		displayLog(text);
	};
	d3d8shim::setConfig(config);
	// The device's limit (batch 43b): its largest texture is its largest back
	// buffer (rb::Caps; the GL device's are its driver's, at most
	// rb::SOFTWARE_MAX_TEXTURE_SIDE), asked of a device made as the engine's
	// will be; the mode list, the stored resolution's check and the shim's
	// list use it.
	g_maxSide = d3d8shim::DEFAULT_MAX_SIDE;
	if (IDirect3D8 *probe = Direct3DCreate8(D3D_SDK_VERSION))
	{
		D3DCAPS8 caps = {};
		if (probe->GetDeviceCaps(0, D3DDEVTYPE_HAL, &caps) == D3D_OK && caps.MaxTextureWidth > 0 && caps.MaxTextureHeight > 0)
			g_maxSide = int(std::min<DWORD>(std::min(caps.MaxTextureWidth, caps.MaxTextureHeight), DWORD(d3d8shim::MAX_SCREEN_SIDE)));
		probe->Release();
	}
	g_windowDevices = g_otherDevices = g_otherWidth = g_otherHeight = 0;	// (the probe's adapter device not counted)
	// The display's modes (DisplayModes.h): SDL's full-screen modes and the
	// desktop's, in pixels; a test's lists in place of SDL's.
	if (!buildModes(why))
	{
		d3d8shim::setConfig(d3d8shim::Config());
		g_window.reset();
		return false;
	}
	publishModes();
	ApplicationHWnd = g_window->hwnd();
	// Windows' double click: a second press within GetDoubleClickTime (500 ms
	// by default) and SM_CXDOUBLECLK x SM_CYDOUBLECLK (4 x 4) pixels centred on
	// the first; SDL's default radius is 32 pixels. The environment's own
	// setting of either hint wins (SDL_HINT_DEFAULT priority).
	SDL_SetHintWithPriority(SDL_HINT_MOUSE_DOUBLE_CLICK_TIME, "500", SDL_HINT_DEFAULT);
	SDL_SetHintWithPriority(SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS, "2", SDL_HINT_DEFAULT);
	g_input.reset(new SDL3Window);
	if (!g_input->adopt(g_window->window()))
	{
		if (why)
			*why = std::string("SDL3Window cannot take the window: ") + SDL_GetError();
		g_input.reset();
		ApplicationHWnd = nullptr;
		g_window.reset();
		d3d8shim::setConfig(d3d8shim::Config());
		return false;
	}
	g_input->setEventForward([](const SDL_Event &event, void *) {
		if (g_window)
			g_window->handleEvent(event);
	}, nullptr);
	bindInput();
	return true;
}

void destroyAppWindow()
{
	// A screenshot may still be saving on its thread (WinPlatform.cpp).
	d3d8shim::joinPlatformThreads();
	ApplicationHWnd = nullptr;
	g_input.reset();
	g_window.reset();
	g_modeList = d3d8shim::ModeList();
	g_extraModes.clear();
	g_displayListener = nullptr;
	d3d8shim::setConfig(d3d8shim::Config());
}

int pumpEvents()
{
	if (!g_window)
		return 0;
	if (!g_input)
	{
		const int n = g_window->pumpEvents();
		followWindow();
		return n;
	}
	// The back buffer is shown on the window's pixels where the presenter
	// says (the GL device's present: stretched, the aspect kept in full
	// screen, 1:1 a pixel larger at a fractional density): mouse positions
	// are mapped to it.
	IDirect3DDevice8 *d3d = DX8Wrapper::_Get_D3D_Device8();
	if (rb::Device *device = d3d ? d3d8shim::backendOf(d3d) : nullptr)
	{
		const rb::TextureDesc desc = device->textureDesc(device->backBuffer());
		int pw = 0, ph = 0, area[4] = { 0, 0, 0, 0 };
		g_window->pixelSize(pw, ph);
		if (g_window->presentArea(desc.width, desc.height, pw, ph, area) && !(area[0] == 0 && area[1] == 0 && area[2] == pw && area[3] == ph))
			g_input->setPresentedArea(Int(desc.width), Int(desc.height), area[0], area[1], area[2], area[3]);
		else
			g_input->setPresentedSize(Int(desc.width), Int(desc.height));
	}
	else
		g_input->setPresentedSize(0, 0);
	const int n = g_input->pumpEvents();
	g_window->syncPosition();
	followWindow();
	// IsIconic(ApplicationHWnd) answers the event loop's minimised state.
	d3d8shim::setMinimized(g_window->hwnd(), g_input->isMinimized());
	return n;
}

SDL3Window *inputWindow()
{
	return g_input.get();
}

bool requestClose()
{
	if (!g_window || !g_window->window())
		return false;
	SDL_Event e;
	SDL_zero(e);
	e.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
	e.window.windowID = SDL_GetWindowID(g_window->window());
	return SDL_PushEvent(&e);
}

const char *videoDriver()
{
	const char *d = SDL_GetCurrentVideoDriver();
	return d ? d : "";
}

bool usingOpenAL()
{
	return g_openAL;
}

DisplayState displayState()
{
	DisplayState d;
	if (!g_window || !g_window->window())
		return d;
	d.haveWindow = true;
	const d3d8shim::ScreenState st = g_window->presenter().state();
	d.fullscreen = st != d3d8shim::ScreenState::Windowed;
	d.exclusive = st == d3d8shim::ScreenState::FullscreenExclusive;
	d.refused = g_window->presenter().refused();
	d.sdlFullscreen = g_window->sdlFullscreen();
	d.mouseGrabbed = SDL_GetWindowMouseGrab(g_window->window());
	g_window->pixelSize(d.pixelWidth, d.pixelHeight);
	SDL_GetWindowSize(g_window->window(), &d.width, &d.height);
	d.density = SDL_GetWindowPixelDensity(g_window->window());
	d.presents = g_window->presenter().presents();
	d.refusals = g_window->presenter().refusals();
	d.changes = g_window->presenter().changes();
	d.outsideChanges = g_window->presenter().outsideChanges();
	d.displayChanges = g_window->displayChanges();
	d.modeRebuilds = g_modeRebuilds;
	d.maxSide = g_modeList.maxSide;
	{
		int w = 0, h = 0, bits = 0;
		bool windowed = false;
		if (DX8Wrapper::_Get_D3D_Device8())
		{
			WW3D::Get_Device_Resolution(w, h, bits, windowed);
			d.deviceWindowed = windowed;
			d.deviceBits = bits;
		}
	}
	d.state = d3d8shim::screenStateName(st);
	d.fit = d3d8shim::presentFitName(g_window->presenter().fit());
	int area[4] = { 0, 0, d.pixelWidth, d.pixelHeight };
	const int iw = g_window->presenter().imageWidth(), ih = g_window->presenter().imageHeight();
	if (iw > 0 && ih > 0)
		g_window->presentArea(uint32_t(iw), uint32_t(ih), d.pixelWidth, d.pixelHeight, area);
	d.areaX = area[0];
	d.areaY = area[1];
	d.areaWidth = area[2];
	d.areaHeight = area[3];
	return d;
}

void allowFullscreenSize(int width, int height)
{
	if (!g_window || d3d8shim::listedMode(g_modeList, width, height))
		return;
	for (const auto &e : g_extraModes)
		if (e.first == width && e.second == height)
			return;
	try
	{
		g_extraModes.emplace_back(width, height);
	}
	catch (const std::bad_alloc &)
	{
		return;
	}
	publishModes();
	displayLog("desktop full screen at " + std::to_string(width) + " x " + std::to_string(height)
		+ " (no display mode: the back buffer shown over the display): listed for the device");
}

int engineModeCount()
{
	return int(d3d8shim::engineModes(g_modeList).size());
}

bool engineMode(int index, int &width, int &height, int &bits)
{
	const std::vector<D3DDISPLAYMODE> m = d3d8shim::engineModes(g_modeList);
	if (index < 0 || size_t(index) >= m.size())
		return false;
	width = int(m[size_t(index)].Width);
	height = int(m[size_t(index)].Height);
	bits = 32;	// (X8R8G8B8)
	return true;
}

void setDisplayListener(std::function<void()> listener)
{
	g_displayListener = std::move(listener);
	if (g_window)
		g_seenStateChanges = g_window->presenter().changes();
}

void setTestFailResets(unsigned count)
{
	d3d8shim::setTestFailResets(count);
}

void setTestDisplayModes(const std::string &modes)
{
	g_testModes = modes;
}

void setTestFullscreenRefusal(const std::string &refusal)
{
	if (!g_window)
		return;
	// "": none; "1" or "enter": every full-screen request; "once": the first;
	// "leave": leaving full screen.
	if (refusal.empty())
		g_window->setFullscreenRefusal(0, false);
	else if (refusal == "once")
		g_window->setFullscreenRefusal(1, false);
	else if (refusal == "leave")
		g_window->setFullscreenRefusal(0, true);
	else
		g_window->setFullscreenRefusal(-1, false);
}

void displayModes(std::vector<std::pair<int, int>> &modes, int &desktopWidth, int &desktopHeight)
{
	modes.clear();
	for (const D3DDISPLAYMODE &m : g_modeList.modes)
		modes.emplace_back(int(m.Width), int(m.Height));
	desktopWidth = int(g_modeList.desktop.Width);
	desktopHeight = int(g_modeList.desktop.Height);
}

bool replaceResolution(long long width, long long height, bool windowed, int &outWidth, int &outHeight, std::string *why)
{
	const d3d8shim::ResolutionChoice c = d3d8shim::chooseResolution(width, height, windowed, g_modeList, g_kind);
	outWidth = c.width;
	outHeight = c.height;
	if (why)
		*why = c.why;
	return c.replaced;
}

int chooseBitDepth(long long bits, std::string *why)
{
	std::string note;
	const int b = d3d8shim::chooseBitDepth(bits, &note);
	if (why)
		*why = note;
	return b;
}

VideoPlayerInterface *createVideoPlayer()
{
#if defined(RTS_HAVE_FFMPEG_VIDEO)
	const char *choice = std::getenv("RTS_NATIVE_VIDEO");
	if (!(choice && std::strcmp(choice, "off") == 0))
		return NEW NativeVideoPlayer;
#endif
	return NEW BinkVideoPlayer;
}

bool hasMoviePlayer()
{
#if defined(RTS_HAVE_FFMPEG_VIDEO)
	return true;
#else
	return false;
#endif
}

bool appClientSize(int &width, int &height)
{
	RECT rc = {};
	if (!ApplicationHWnd || !GetClientRect(ApplicationHWnd, &rc))
		return false;
	width = int(rc.right - rc.left);
	height = int(rc.bottom - rc.top);
	return true;
}

uint32_t quitRequests()
{
	return g_window ? g_window->quitRequests() : 0;
}

uint32_t platformThreads()
{
	return d3d8shim::platformThreads();
}

void setServiceHook(std::function<void()> hook)
{
	g_serviceHook = std::move(hook);
}

bool readBackBuffer(std::vector<uint8_t> &rgba, int &width, int &height)
{
	IDirect3DDevice8 *d3d = DX8Wrapper::_Get_D3D_Device8();
	rb::Device *device = d3d ? d3d8shim::backendOf(d3d) : nullptr;
	if (!device)
		return false;
	const rb::TextureHandle back = device->backBuffer();
	const rb::TextureDesc desc = device->textureDesc(back);
	width = int(desc.width);
	height = int(desc.height);
	rgba.assign(size_t(desc.width) * desc.height * 4, 0);
	return device->readPixels(back, rgba.data(), desc.width, desc.height);
}

DeviceReport deviceReport()
{
	DeviceReport r;
	rb::GLDevice *gl = currentGLDevice();
	if (!gl)
		return r;
	const rb::GLStats &s = gl->stats();
	r.haveDevice = true;
	r.renderer = gl->renderer();
	r.frames = gl->presentedFrames();
	r.draws = s.draws;
	r.drawsIssued = s.drawsIssued;
	r.invalidDraws = s.invalidDraws;
	r.unsupportedDraws = s.unsupportedDraws;
	r.unsupportedStates = s.unsupportedStates;
	r.lostDraws = s.lostDraws;
	r.lockedTargetDraws = s.lockedTargetDraws;
	r.programs = s.programsLinked;
	r.programFailures = s.programFailures;
	r.glErrors = s.glErrors;
	r.debugMessages = s.debugMessages;
	r.shaderLogs = s.shaderLogs;
	r.transferFailures = s.transferFailures;
	r.textures = s.textureUploads;
	r.memoryUsed = gl->memoryUsed();
	r.budgetRefusals = s.budgetRefusals;
	r.allocationFailures = s.allocationFailures;
	r.windowDevices = g_windowDevices;
	r.otherDevices = g_otherDevices;
	r.otherWidth = g_otherWidth;
	r.otherHeight = g_otherHeight;
	return r;
}

} // namespace w3dnative
