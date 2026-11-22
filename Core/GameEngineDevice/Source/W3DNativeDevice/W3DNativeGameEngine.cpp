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

#include "D3D8Shim/GLWindow.h"
#include "D3D8Shim/Shim.h"
#include "D3D8Shim/Window.h"
#include "RenderBackend/GL.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>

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
	if (g_window)
	{
		if (why)
			*why = "the application window exists";
		return false;
	}
	d3d8shim::GLWindowOptions o;
	o.title = "Command & Conquer Generals";
	o.width = width;
	o.height = height;
	o.hidden = hidden;
	g_window = d3d8shim::GLWindow::create(o, why);
	if (!g_window)
		return false;
	d3d8shim::Config config = d3d8shim::config();
	d3d8shim::GLFactoryOptions factory;
	factory.device.debug = debugDevice;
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
	if (const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay()))
		config.modes.push_back(D3DDISPLAYMODE{ UINT(mode->w), UINT(mode->h), 60, D3DFMT_X8R8G8B8 });
	else
		config.modes.push_back(D3DDISPLAYMODE{ UINT(width), UINT(height), 60, D3DFMT_X8R8G8B8 });
	d3d8shim::setConfig(config);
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
	d3d8shim::setConfig(d3d8shim::Config());
}

int pumpEvents()
{
	if (!g_window)
		return 0;
	if (!g_input)
		return g_window->pumpEvents();
	// The back buffer is stretched over the window's pixels when presented
	// (the GL device's present: D3D8's windowed rule): mouse positions are
	// scaled to it.
	IDirect3DDevice8 *d3d = DX8Wrapper::_Get_D3D_Device8();
	if (rb::Device *device = d3d ? d3d8shim::backendOf(d3d) : nullptr)
	{
		const rb::TextureDesc desc = device->textureDesc(device->backBuffer());
		g_input->setPresentedSize(Int(desc.width), Int(desc.height));
	}
	else
		g_input->setPresentedSize(0, 0);
	const int n = g_input->pumpEvents();
	g_window->syncPosition();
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
