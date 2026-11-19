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
#include "Common/BIGFileSystem.h"
#include "Common/GameEngine.h"
#include "Common/Radar.h"
#include "GameClient/ParticleSys.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/NetworkInterface.h"
#include "StdDevice/Common/StdLocalFileSystem.h"
#include "W3DDevice/Common/W3DFunctionLexicon.h"
#include "W3DDevice/Common/W3DModuleFactory.h"
#include "W3DDevice/Common/W3DRadar.h"
#include "W3DDevice/Common/W3DThingFactory.h"
#include "W3DDevice/GameClient/W3DGameClient.h"
#include "W3DDevice/GameLogic/W3DGameLogic.h"
#include "W3DNativeDevice/W3DNativeClient.h"
#include "WW3D2/dx8wrapper.h"

#include "D3D8Shim/GLWindow.h"
#include "D3D8Shim/Shim.h"
#include "RenderBackend/GL.h"

#include <SDL3/SDL.h>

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

/// Win32GameEngine with the native devices.
class W3DNativeGameEngine : public GameEngine
{
public:
	virtual void update() override
	{
		GameEngine::update();
		serviceWindowsOS();
	}
	/// WinMain's message pump: SDL's events for the window.
	virtual void serviceWindowsOS() override { w3dnative::pumpEvents(); }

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
	// The device-free audio manager (the OpenAL device is the platform layer's
	// next step here).
	virtual AudioManager *createAudioManager(Bool dummy) override { return NEW AudioManagerDummy; }
	virtual ParticleSystemManager *createParticleSystemManager(Bool dummy) override
	{
		if (dummy)
			return NEW ParticleSystemManagerDummy;
		return NEW W3DParticleSystemManager;
	}
};

std::unique_ptr<d3d8shim::GLWindow> g_window;

rb::GLDevice *currentGLDevice()
{
	IDirect3DDevice8 *d3d = DX8Wrapper::_Get_D3D_Device8();
	return d3d ? dynamic_cast<rb::GLDevice *>(d3d8shim::backendOf(d3d)) : nullptr;
}

} // namespace

// WinMain.cpp's factory, which GameMain calls.
GameEngine *CreateGameEngine()
{
	return NEW W3DNativeGameEngine;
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
	config.factory = d3d8shim::glDeviceFactory(factory);
	// The adapter's modes: the desktop's (Direct3DCreate8's adapter device
	// otherwise answers with its own size); W3DDisplay picks the resolution
	// from them.
	if (const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay()))
		config.adapterWidth = uint32_t(mode->w), config.adapterHeight = uint32_t(mode->h);
	d3d8shim::setConfig(config);
	ApplicationHWnd = g_window->hwnd();
	return true;
}

void destroyAppWindow()
{
	ApplicationHWnd = nullptr;
	g_window.reset();
	d3d8shim::setConfig(d3d8shim::Config());
}

int pumpEvents()
{
	return g_window ? g_window->pumpEvents() : 0;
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
	return r;
}

} // namespace w3dnative
