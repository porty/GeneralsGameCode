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

// IDirect3D8 over rb::Device (the adapter queries) and Direct3DCreate8; the
// shim's configuration; D3DCAPS8 from rb::Caps. docs/renderer-backend-
// design.md, "The D3D8 compatibility shim".

#include "Device8.h"

#include "RenderBackend/Software.h"

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <exception>
#include <mutex>
#include <new>

namespace d3d8shim
{

namespace
{

std::mutex g_configMutex;
Config g_config;
/// setDisplayModes' changes (under g_configMutex).
uint64_t g_modesGeneration = 0;
/// setTestFailResets' count left.
std::atomic<unsigned> g_testFailResets{ 0 };

/// setTestAdapterRenderer's renderer (empty: none). A fixed buffer: the
/// adapter's identifier is made without allocating.
std::mutex g_testRendererMutex;
char g_testRenderer[200] = {};

/// What a display mode's format is: D3D8 display (adapter) formats have no
/// alpha; a backend answering A8R8G8B8 / A1R5G5B5 for its screen shows
/// X8R8G8B8 / X1R5G5B5.
D3DFORMAT displayFormatOf(rb::Format format)
{
	switch (format)
	{
	case rb::FMT_A8R8G8B8: return D3DFMT_X8R8G8B8;
	case rb::FMT_A1R5G5B5: return D3DFMT_X1R5G5B5;
	case rb::FMT_A4R4G4B4: return D3DFMT_X4R4G4B4;
	default: return fromRbFormat(format);
	}
}

/// The back buffer formats a display format allows: itself and its alpha
/// variant (D3D8: A8R8G8B8 on an X8R8G8B8 display).
bool backBufferMatches(D3DFORMAT display, D3DFORMAT back)
{
	return back == display || (display == D3DFMT_X8R8G8B8 && back == D3DFMT_A8R8G8B8)
		|| (display == D3DFMT_X1R5G5B5 && back == D3DFMT_A1R5G5B5);
}

} // namespace

uint64_t availableMemory()
{
	// Linux's estimate of the memory available for new allocations without
	// swapping (page cache that can be dropped included). Elsewhere: unknown.
	FILE *f = std::fopen("/proc/meminfo", "r");
	if (!f)
		return 0;
	char line[256];
	uint64_t kib = 0;
	while (std::fgets(line, sizeof(line), f))
	{
		unsigned long long v = 0;
		if (std::sscanf(line, "MemAvailable: %llu kB", &v) == 1)
		{
			kib = v;
			break;
		}
	}
	std::fclose(f);
	return kib > (UINT64_MAX >> 10) ? UINT64_MAX : kib << 10;
}

uint64_t softwareBudgetNow(const Config &config)
{
	if (const char *env = std::getenv("RTS_D3D8_SHIM_BUDGET_MIB"))
	{
		char *end = nullptr;
		const unsigned long long mib = std::strtoull(env, &end, 10);
		if (end && end != env && !*end && mib > 0 && mib <= (UINT64_MAX >> 20))
			return uint64_t(mib) << 20;
	}
	return softwareBudgetFor(config.softwareBudget, config.budgetPercent, config.budgetFloor, availableMemory());
}

/// The default backend: a software device presenting PARAMS' buffers.
std::unique_ptr<rb::Device> softwareBackend(const rb::PresentParams &params, uint64_t budget)
{
	std::unique_ptr<rb::SoftwareDevice> device = rb::createSoftwareDevice(params.backBufferWidth, params.backBufferHeight,
		nullptr, budget);
	if (!device)
		return nullptr;
	// createSoftwareDevice presents A8R8G8B8 with D24S8; other buffers by a reset.
	if (params.backBufferFormat != rb::FMT_A8R8G8B8 || params.depthFormat != rb::ZFMT_D24S8 || !params.windowed
		|| params.swapInterval != 0)
		if (!device->reset(params))
			return nullptr;
	return device;
}

void setConfig(const Config &config)
{
	std::lock_guard<std::mutex> lock(g_configMutex);
	g_config = config;
}

void setDisplayModes(const std::vector<D3DDISPLAYMODE> &modes, const D3DDISPLAYMODE &currentMode)
{
	std::lock_guard<std::mutex> lock(g_configMutex);
	g_config.modes = modes;
	g_config.currentMode = currentMode;
	++g_modesGeneration;
}

void setTestFailResets(unsigned count)
{
	g_testFailResets = count;
}

bool takeTestFailedReset()
{
	unsigned n = g_testFailResets.load();
	while (n > 0)
		if (g_testFailResets.compare_exchange_weak(n, n - 1))
			return true;
	return false;
}

Config config()
{
	std::lock_guard<std::mutex> lock(g_configMutex);
	return g_config;
}

rb::Device *backendOf(IDirect3DDevice8 *device)
{
	return device ? &static_cast<Device8 *>(device)->backend() : nullptr;
}

HRESULT queryInterface(IUnknown *self, REFIID riid, void **object, std::initializer_list<const IID *> iids)
{
	if (!object)
		return E_POINTER;
	for (const IID *iid : iids)
		if (riid == *iid)
		{
			*object = self;
			self->AddRef();
			return S_OK;
		}
	if (riid == IID_IUnknown)
	{
		*object = self;
		self->AddRef();
		return S_OK;
	}
	*object = nullptr;
	return E_NOINTERFACE;
}

// --- D3DCAPS8 ----------------------------------------------------------------

void fillCaps(const rb::Caps &c, UINT adapter, D3DCAPS8 &out)
{
	std::memset(&out, 0, sizeof(out));
	out.DeviceType = D3DDEVTYPE_HAL;
	out.AdapterOrdinal = adapter;
	// Caps2: the gamma ramp is used only when the backend says it applies it.
	out.Caps2 = D3DCAPS2_CANRENDERWINDOWED | D3DCAPS2_DYNAMICTEXTURES | (c.fullscreenGamma ? D3DCAPS2_FULLSCREENGAMMA : 0);
	out.PresentationIntervals = D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_ONE;
	// No hardware cursor: the cursor is the platform layer's (SDL3Mouse).
	out.CursorCaps = 0;
	out.DevCaps = D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY
		| D3DDEVCAPS_TLVERTEXVIDEOMEMORY | D3DDEVCAPS_TEXTURESYSTEMMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY
		| D3DDEVCAPS_DRAWPRIMTLVERTEX | D3DDEVCAPS_CANRENDERAFTERFLIP | D3DDEVCAPS_DRAWPRIMITIVES2
		| D3DDEVCAPS_DRAWPRIMITIVES2EX | D3DDEVCAPS_HWRASTERIZATION
		| (c.hardwareTransformAndLight ? D3DDEVCAPS_HWTRANSFORMANDLIGHT : 0) | (c.nPatches ? D3DDEVCAPS_NPATCHES : 0);
	out.PrimitiveMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW
		| D3DPMISCCAPS_TSSARGTEMP | D3DPMISCCAPS_BLENDOP | (c.colorWriteEnable ? D3DPMISCCAPS_COLORWRITEENABLE : 0);
	out.RasterCaps = D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_MIPMAPLODBIAS | D3DPRASTERCAPS_ZFOG
		| (c.fogVertex ? D3DPRASTERCAPS_FOGVERTEX : 0) | (c.fogTable ? D3DPRASTERCAPS_FOGTABLE : 0)
		| (c.zBias ? D3DPRASTERCAPS_ZBIAS : 0) | (c.fogRange ? D3DPRASTERCAPS_FOGRANGE : 0)
		| (c.wBuffer ? D3DPRASTERCAPS_WBUFFER : 0) | (c.wFog ? D3DPRASTERCAPS_WFOG : 0)
		| (c.maxAnisotropy > 1 ? D3DPRASTERCAPS_ANISOTROPY : 0);
	out.ZCmpCaps = out.AlphaCmpCaps = 0xff;		// the 8 compare functions
	out.SrcBlendCaps = out.DestBlendCaps = 0x1fff;	// the 13 blend factors
	out.ShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB | D3DPSHADECAPS_ALPHAGOURAUDBLEND
		| D3DPSHADECAPS_FOGGOURAUD;
	out.TextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_PROJECTED
		| D3DPTEXTURECAPS_MIPMAP | (c.cubeMaps ? D3DPTEXTURECAPS_CUBEMAP : 0)
		| (c.volumeMaps ? D3DPTEXTURECAPS_VOLUMEMAP : 0) | (c.mipCubeMaps ? D3DPTEXTURECAPS_MIPCUBEMAP : 0)
		| (c.mipVolumeMaps ? D3DPTEXTURECAPS_MIPVOLUMEMAP : 0);
	out.TextureFilterCaps = out.CubeTextureFilterCaps = out.VolumeTextureFilterCaps = c.textureFilterCaps;
	out.TextureAddressCaps = out.VolumeTextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR
		| D3DPTADDRESSCAPS_CLAMP | D3DPTADDRESSCAPS_BORDER | D3DPTADDRESSCAPS_INDEPENDENTUV | D3DPTADDRESSCAPS_MIRRORONCE;
	out.LineCaps = 0;	// lines are not drawn by the reference backend (counted there)
	out.MaxTextureWidth = c.maxTextureWidth;
	out.MaxTextureHeight = c.maxTextureHeight;
	out.MaxVolumeExtent = c.maxVolumeExtent;
	out.MaxTextureRepeat = 0;
	out.MaxTextureAspectRatio = c.maxTextureAspectRatio;
	out.MaxAnisotropy = c.maxAnisotropy;
	out.MaxVertexW = 1e10f;
	out.StencilCaps = 0xff;	// the 8 stencil operations
	out.FVFCaps = rb::MAX_TEXTURE_STAGES;	// texture coordinate sets
	out.TextureOpCaps = c.textureOpCaps;
	out.MaxTextureBlendStages = c.maxTextureBlendStages;
	out.MaxSimultaneousTextures = c.maxSimultaneousTextures;
	out.VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 | D3DVTXPCAPS_DIRECTIONALLIGHTS
		| D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER;
	out.MaxActiveLights = c.maxActiveLights;
	out.MaxUserClipPlanes = c.maxUserClipPlanes;
	out.MaxVertexBlendMatrices = c.maxVertexBlendMatrices;
	out.MaxVertexBlendMatrixIndex = 0;
	out.MaxPointSize = c.maxPointSize;
	out.MaxPrimitiveCount = c.maxPrimitiveCount;
	out.MaxVertexIndex = c.maxVertexIndex;
	out.MaxStreams = c.maxStreams;
	out.MaxStreamStride = c.maxStreamStride;
	out.VertexShaderVersion = c.vertexShaderVersion;
	out.MaxVertexShaderConst = c.vertexShaderVersion ? rb::MAX_VERTEX_SHADER_CONSTANTS : 0;
	out.PixelShaderVersion = c.pixelShaderVersion;
	out.MaxPixelShaderValue = c.pixelShaderVersion ? 1.0f : 0.0f;
}

// --- IDirect3D8 ----------------------------------------------------------------

Direct3D8::Direct3D8(const Config &config, std::unique_ptr<rb::Device> adapter)
	: m_config(config), m_adapter(std::move(adapter))
{
	m_currentMode = m_config.currentMode;
	if (!m_config.modes.empty())
	{
		m_modesFromConfig = true;
		{
			std::lock_guard<std::mutex> lock(g_configMutex);
			m_modesGeneration = g_modesGeneration;
		}
		takeModes(m_config.modes);
	}
	else
	{
		std::vector<D3DDISPLAYMODE> modes;
		for (unsigned i = 0; i < m_adapter->displayModeCount(); ++i)
		{
			const rb::DisplayMode m = m_adapter->displayMode(i);
			D3DDISPLAYMODE d = { m.width, m.height, m.refreshRate, displayFormatOf(m.format) };
			modes.push_back(d);
		}
		takeModes(modes);
	}
}

void Direct3D8::takeModes(const std::vector<D3DDISPLAYMODE> &modes) const
{
	// (Batch 43b) No back buffer can be wider or higher than the adapter's
	// largest texture: such a mode is not offered.
	const rb::Caps &c = m_adapter->caps();
	m_modes.clear();
	for (const D3DDISPLAYMODE &m : modes)
		if (m.Width <= c.maxTextureWidth && m.Height <= c.maxTextureHeight)
			m_modes.push_back(m);
}

void Direct3D8::syncModes() const
{
	if (!m_modesFromConfig)
		return;
	Config c;
	{
		std::lock_guard<std::mutex> lock(g_configMutex);
		if (g_modesGeneration == m_modesGeneration)
			return;
		m_modesGeneration = g_modesGeneration;
		c.modes = g_config.modes;
		c.currentMode = g_config.currentMode;
	}
	if (c.modes.empty())
		return;	// (an IDirect3D8 keeps a list)
	takeModes(c.modes);
	m_currentMode = c.currentMode;
}

HRESULT Direct3D8::QueryInterface(REFIID riid, void **object)
{
	return queryInterface(this, riid, object, { &IID_IDirect3D8 });
}

ULONG Direct3D8::AddRef()
{
	return ++m_refs;
}

ULONG Direct3D8::Release()
{
	const ULONG n = --m_refs;
	if (n == 0)
		delete this;
	return n;
}

HRESULT Direct3D8::RegisterSoftwareDevice(void *)
{
	// D3D8's pluggable software rasterizers: none natively (the backend is
	// rb::Device's); not called by the engine.
	return D3DERR_NOTAVAILABLE;
}

HRESULT Direct3D8::GetAdapterIdentifier(UINT adapter, DWORD flags, D3DADAPTER_IDENTIFIER8 *identifier)
{
	if (adapter != 0 || !identifier)
		return D3DERR_INVALIDCALL;
	std::memset(identifier, 0, sizeof(*identifier));
	const rb::AdapterIdentity &id = m_adapter->adapterIdentity();
	std::snprintf(identifier->Driver, sizeof(identifier->Driver), "%s", id.driver);
	std::snprintf(identifier->Description, sizeof(identifier->Description), "%s", id.description);
	{
		// A test's renderer in place of the OpenGL device's (batch 41b).
		std::lock_guard<std::mutex> lock(g_testRendererMutex);
		if (g_testRenderer[0] && std::strcmp(id.driver, "rb_gl") == 0)
			std::snprintf(identifier->Description, sizeof(identifier->Description), "Render backend OpenGL (%s)", g_testRenderer);
	}
	identifier->DriverVersion.LowPart = unsigned(id.driverVersion & 0xffffffffu);
	identifier->DriverVersion.HighPart = int(uint32_t(id.driverVersion >> 32));
	identifier->VendorId = id.vendorId;
	identifier->DeviceId = id.deviceId;
	identifier->SubSysId = id.subSysId;
	identifier->Revision = id.revision;
	// DeviceIdentifier: zero (no driver/chip GUID natively). WHQLLevel: 0
	// ("not certified") whether or not D3DENUM_NO_WHQL_LEVEL asks for it.
	(void)flags;
	identifier->WHQLLevel = 0;
	return D3D_OK;
}

UINT Direct3D8::GetAdapterModeCount(UINT adapter)
{
	return adapter == 0 ? UINT(modes().size()) : 0;
}

HRESULT Direct3D8::EnumAdapterModes(UINT adapter, UINT mode, D3DDISPLAYMODE *displayMode)
{
	if (adapter != 0 || !displayMode || mode >= modes().size())
		return D3DERR_INVALIDCALL;
	*displayMode = modes()[mode];
	return D3D_OK;
}

HRESULT Direct3D8::GetAdapterDisplayMode(UINT adapter, D3DDISPLAYMODE *displayMode)
{
	if (adapter != 0 || !displayMode || !currentMode(*displayMode))
		return D3DERR_INVALIDCALL;
	return D3D_OK;
}

bool Direct3D8::currentMode(D3DDISPLAYMODE &out) const
{
	syncModes();
	if (m_currentMode.Width > 0 && m_currentMode.Height > 0)
	{
		out = m_currentMode;
		return true;
	}
	if (m_modes.empty())
		return false;
	out = m_modes.front();
	return true;
}

void Direct3D8::notifyPresented(const rb::PresentParams &params) const
{
	if (!m_config.presented)
		return;
	try
	{
		m_config.presented(params);
	}
	catch (const std::exception &)
	{
		// (The device is made either way; the listener's failure is its own.)
	}
}

bool Direct3D8::isDisplayFormat(D3DFORMAT format) const
{
	for (const D3DDISPLAYMODE &m : modes())
		if (m.Format == format)
			return true;
	return false;
}

HRESULT Direct3D8::CheckDeviceType(UINT adapter, D3DDEVTYPE type, D3DFORMAT displayFormat, D3DFORMAT backBufferFormat,
	BOOL windowed)
{
	if (adapter != 0)
		return D3DERR_INVALIDCALL;
	if (type != D3DDEVTYPE_HAL)
		return D3DERR_NOTAVAILABLE;
	// Windowed devices present on the desktop's format; fullscreen ones on
	// any mode's.
	D3DDISPLAYMODE current = {};
	if (windowed ? (!currentMode(current) || current.Format != displayFormat) : !isDisplayFormat(displayFormat))
		return D3DERR_NOTAVAILABLE;
	if (!backBufferMatches(displayFormat, backBufferFormat))
		return D3DERR_NOTAVAILABLE;
	const rb::Format f = toRbFormat(backBufferFormat);
	if (f == rb::FMT_UNKNOWN || !m_adapter->supportsFormat(f, rb::USAGE_RENDERTARGET, rb::TextureType::Texture2D))
		return D3DERR_NOTAVAILABLE;
	return D3D_OK;
}

HRESULT Direct3D8::CheckDeviceFormat(UINT adapter, D3DDEVTYPE type, D3DFORMAT adapterFormat, DWORD usage,
	D3DRESOURCETYPE resourceType, D3DFORMAT checkFormat)
{
	if (adapter != 0)
		return D3DERR_INVALIDCALL;
	if (type != D3DDEVTYPE_HAL || !isDisplayFormat(adapterFormat))
		return D3DERR_NOTAVAILABLE;
	if (usage & D3DUSAGE_DEPTHSTENCIL)
	{
		// Depth-stencil surfaces only: the backend samples no depth textures.
		const rb::DepthFormat d = toRbDepthFormat(checkFormat);
		if (resourceType != D3DRTYPE_SURFACE || (usage & D3DUSAGE_RENDERTARGET) || d == rb::ZFMT_UNKNOWN
			|| !m_adapter->supportsDepthFormat(d))
			return D3DERR_NOTAVAILABLE;
		return D3D_OK;
	}
	switch (resourceType)
	{
	case D3DRTYPE_VERTEXBUFFER:
		return checkFormat == D3DFMT_VERTEXDATA ? D3D_OK : D3DERR_NOTAVAILABLE;
	case D3DRTYPE_INDEXBUFFER:
		return checkFormat == D3DFMT_INDEX16 || checkFormat == D3DFMT_INDEX32 ? D3D_OK : D3DERR_NOTAVAILABLE;
	case D3DRTYPE_SURFACE:
	case D3DRTYPE_TEXTURE:
	case D3DRTYPE_CUBETEXTURE:
	case D3DRTYPE_VOLUMETEXTURE:
	{
		const rb::Format f = toRbFormat(checkFormat);
		if (f == rb::FMT_UNKNOWN)
			return D3DERR_NOTAVAILABLE;
		const rb::TextureType t = resourceType == D3DRTYPE_CUBETEXTURE ? rb::TextureType::Cube
			: resourceType == D3DRTYPE_VOLUMETEXTURE ? rb::TextureType::Volume : rb::TextureType::Texture2D;
		if ((t == rb::TextureType::Cube && !m_adapter->caps().cubeMaps)
			|| (t == rb::TextureType::Volume && !m_adapter->caps().volumeMaps))
			return D3DERR_NOTAVAILABLE;
		return m_adapter->supportsFormat(f, usage & D3DUSAGE_RENDERTARGET, t) ? D3D_OK : D3DERR_NOTAVAILABLE;
	}
	default:
		return D3DERR_INVALIDCALL;
	}
}

HRESULT Direct3D8::CheckDeviceMultiSampleType(UINT adapter, D3DDEVTYPE type, D3DFORMAT surfaceFormat, BOOL,
	D3DMULTISAMPLE_TYPE multiSampleType)
{
	if (adapter != 0)
		return D3DERR_INVALIDCALL;
	if (type != D3DDEVTYPE_HAL)
		return D3DERR_NOTAVAILABLE;
	if (multiSampleType != D3DMULTISAMPLE_NONE && (multiSampleType < D3DMULTISAMPLE_2_SAMPLES
		|| multiSampleType > D3DMULTISAMPLE_16_SAMPLES))
		return D3DERR_INVALIDCALL;
	if (toRbFormat(surfaceFormat) == rb::FMT_UNKNOWN && toRbDepthFormat(surfaceFormat) == rb::ZFMT_UNKNOWN)
		return D3DERR_NOTAVAILABLE;
	// rb::Device has no multisampling: only D3DMULTISAMPLE_NONE.
	return multiSampleType == D3DMULTISAMPLE_NONE ? D3D_OK : D3DERR_NOTAVAILABLE;
}

HRESULT Direct3D8::CheckDepthStencilMatch(UINT adapter, D3DDEVTYPE type, D3DFORMAT adapterFormat,
	D3DFORMAT renderTargetFormat, D3DFORMAT depthStencilFormat)
{
	if (adapter != 0)
		return D3DERR_INVALIDCALL;
	if (type != D3DDEVTYPE_HAL || !isDisplayFormat(adapterFormat))
		return D3DERR_NOTAVAILABLE;
	const rb::Format rt = toRbFormat(renderTargetFormat);
	const rb::DepthFormat ds = toRbDepthFormat(depthStencilFormat);
	if (rt == rb::FMT_UNKNOWN || ds == rb::ZFMT_UNKNOWN
		|| !m_adapter->supportsFormat(rt, rb::USAGE_RENDERTARGET, rb::TextureType::Texture2D)
		|| !m_adapter->supportsDepthFormat(ds))
		return D3DERR_NOTAVAILABLE;
	// rb::Device pairs any depth format with any render target format.
	return D3D_OK;
}

HRESULT Direct3D8::GetDeviceCaps(UINT adapter, D3DDEVTYPE type, D3DCAPS8 *caps)
{
	if (adapter != 0 || !caps)
		return D3DERR_INVALIDCALL;
	if (type != D3DDEVTYPE_HAL)
		return D3DERR_NOTAVAILABLE;
	fillCaps(m_adapter->caps(), adapter, *caps);
	return D3D_OK;
}

HMONITOR Direct3D8::GetAdapterMonitor(UINT)
{
	return nullptr;	// no monitor handles natively (the platform layer's)
}

HRESULT Direct3D8::checkPresentParams(D3DPRESENT_PARAMETERS &p, rb::PresentParams &out) const
{
	if (p.BackBufferCount > D3DPRESENT_BACK_BUFFERS_MAX)
		return D3DERR_INVALIDCALL;
	if (p.SwapEffect < D3DSWAPEFFECT_DISCARD || p.SwapEffect > D3DSWAPEFFECT_COPY_VSYNC)
		return D3DERR_INVALIDCALL;
	if ((p.SwapEffect == D3DSWAPEFFECT_COPY || p.SwapEffect == D3DSWAPEFFECT_COPY_VSYNC) && p.BackBufferCount > 1)
		return D3DERR_INVALIDCALL;
	if (p.MultiSampleType != D3DMULTISAMPLE_NONE)
		return D3DERR_INVALIDCALL;	// none supported (CheckDeviceMultiSampleType)
	if (p.Flags & ~DWORD(D3DPRESENTFLAG_LOCKABLE_BACKBUFFER))
		return D3DERR_INVALIDCALL;
	if (p.Windowed)
	{
		D3DDISPLAYMODE current = {};
		if (!currentMode(current) || p.FullScreen_RefreshRateInHz != 0 || p.FullScreen_PresentationInterval != 0)
			return D3DERR_INVALIDCALL;
		// The window's client size is D3D8's answer for a 0 size; natively the
		// shim has no window to measure.
		if (p.BackBufferWidth == 0 || p.BackBufferHeight == 0)
			return D3DERR_INVALIDCALL;
		if (p.BackBufferFormat == D3DFMT_UNKNOWN)
			p.BackBufferFormat = current.Format;
		if (!backBufferMatches(current.Format, p.BackBufferFormat))
			return D3DERR_INVALIDCALL;
	}
	else
	{
		bool found = false;
		for (const D3DDISPLAYMODE &m : modes())
			if (m.Width == p.BackBufferWidth && m.Height == p.BackBufferHeight
				&& backBufferMatches(m.Format, p.BackBufferFormat)
				&& (p.FullScreen_RefreshRateInHz == 0 || p.FullScreen_RefreshRateInHz == m.RefreshRate))
				found = true;
		if (!found)
			return D3DERR_INVALIDCALL;
	}
	if (p.BackBufferCount == 0)
		p.BackBufferCount = 1;	// D3D8 writes the count it used back
	std::memset(&out, 0, sizeof(out));
	out.backBufferWidth = p.BackBufferWidth;
	out.backBufferHeight = p.BackBufferHeight;
	out.backBufferFormat = toRbFormat(p.BackBufferFormat);
	if (out.backBufferFormat == rb::FMT_UNKNOWN
		|| !m_adapter->supportsFormat(out.backBufferFormat, rb::USAGE_RENDERTARGET, rb::TextureType::Texture2D))
		return D3DERR_INVALIDCALL;
	out.depthFormat = rb::ZFMT_UNKNOWN;
	if (p.EnableAutoDepthStencil)
	{
		out.depthFormat = toRbDepthFormat(p.AutoDepthStencilFormat);
		if (out.depthFormat == rb::ZFMT_UNKNOWN || !m_adapter->supportsDepthFormat(out.depthFormat))
			return D3DERR_INVALIDCALL;
	}
	out.windowed = p.Windowed != 0;
	out.swapInterval = p.FullScreen_PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE ? 0 : 1;
	if (p.Windowed)
		out.swapInterval = 0;
	out.window = p.hDeviceWindow;
	return D3D_OK;
}

std::unique_ptr<rb::Device> Direct3D8::createBackend(const rb::PresentParams &params) const
{
	try
	{
		std::unique_ptr<rb::Device> device = m_config.factory ? m_config.factory(params)
															  : softwareBackend(params, softwareBudgetNow(m_config));
		if (!device || !device->backBuffer().valid())
			return nullptr;
		const rb::TextureDesc d = device->textureDesc(device->backBuffer());
		if (d.width != params.backBufferWidth || d.height != params.backBufferHeight || d.format != params.backBufferFormat)
			return nullptr;
		if ((params.depthFormat != rb::ZFMT_UNKNOWN) != device->depthBuffer().valid())
			return nullptr;
		return device;
	}
	catch (const std::bad_alloc &)
	{
		return nullptr;
	}
}

HRESULT Direct3D8::CreateDevice(UINT adapter, D3DDEVTYPE type, HWND focusWindow, DWORD behaviorFlags,
	D3DPRESENT_PARAMETERS *params, IDirect3DDevice8 **device)
{
	if (!device)
		return D3DERR_INVALIDCALL;
	*device = nullptr;
	if (adapter != 0 || !params)
		return D3DERR_INVALIDCALL;
	if (type != D3DDEVTYPE_HAL)
		return D3DERR_NOTAVAILABLE;	// no reference or pluggable software rasterizer
	// Exactly one vertex processing mode.
	const DWORD vp = behaviorFlags
		& (D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MIXED_VERTEXPROCESSING);
	if (vp != D3DCREATE_SOFTWARE_VERTEXPROCESSING && vp != D3DCREATE_HARDWARE_VERTEXPROCESSING
		&& vp != D3DCREATE_MIXED_VERTEXPROCESSING)
		return D3DERR_INVALIDCALL;
	if ((vp != D3DCREATE_SOFTWARE_VERTEXPROCESSING) && !m_adapter->caps().hardwareTransformAndLight)
		return D3DERR_INVALIDCALL;	// D3D8: hardware vertex processing needs D3DDEVCAPS_HWTRANSFORMANDLIGHT
	if (!focusWindow && !params->hDeviceWindow && !params->Windowed)
		return D3DERR_INVALIDCALL;	// a fullscreen device needs a window
	D3DPRESENT_PARAMETERS p = *params;
	rb::PresentParams rp;
	const HRESULT hr = checkPresentParams(p, rp);
	if (FAILED(hr))
		return hr;
	// D3D8: without a device window the focus window is the one presented
	// into (and the one Config::presented is told about; batch 43b).
	if (!rp.window)
		rp.window = focusWindow;
	std::unique_ptr<rb::Device> backend = createBackend(rp);
	if (!backend)
		return D3DERR_OUTOFVIDEOMEMORY;
	*params = p;
	D3DDEVICE_CREATION_PARAMETERS creation = { adapter, type, focusWindow, behaviorFlags };
	try
	{
		*device = new Device8(this, std::move(backend), creation, p);
	}
	catch (const std::bad_alloc &)
	{
		return E_OUTOFMEMORY;
	}
	notifyPresented(rp);
	return D3D_OK;
}

void setTestAdapterRenderer(const char *renderer)
{
	std::lock_guard<std::mutex> lock(g_testRendererMutex);
	std::snprintf(g_testRenderer, sizeof(g_testRenderer), "%s", renderer ? renderer : "");
}

bool hardwareRenderer(const char *driver, const char *description)
{
	static const char kPrefix[] = "Render backend OpenGL (";
	if (!driver || !description || std::strcmp(driver, "rb_gl") != 0 || std::strncmp(description, kPrefix, sizeof(kPrefix) - 1) != 0)
		return false;
	const char *renderer = description + sizeof(kPrefix) - 1;
	if (*renderer == '\0' || *renderer == ')')
		return false;
	// Mesa's llvmpipe, softpipe and swrast, Mesa's Vulkan lavapipe (through
	// Zink), Google's SwiftShader, Windows' and Apple's software renderers.
	static const char *const kSoftware[] = { "llvmpipe", "softpipe", "swrast", "software rasterizer", "lavapipe", "swiftshader",
		"basic render", "apple software renderer" };
	for (const char *s : kSoftware)
		for (const char *p = renderer; *p; ++p)
		{
			size_t i = 0;
			while (s[i] && p[i] && std::tolower(static_cast<unsigned char>(p[i])) == s[i])
				++i;
			if (!s[i])
				return false;
		}
	return true;
}

} // namespace d3d8shim

IDirect3D8 *WINAPI Direct3DCreate8(UINT sdkVersion)
{
	// d3d8.dll of DirectX 8.1 takes the SDK versions of 8.0 (120) and 8.1 (220).
	if (sdkVersion != D3D_SDK_VERSION && sdkVersion != 120)
		return nullptr;
	const d3d8shim::Config config = d3d8shim::config();
	rb::PresentParams p = {};
	p.backBufferWidth = config.adapterWidth;
	p.backBufferHeight = config.adapterHeight;
	p.backBufferFormat = rb::FMT_A8R8G8B8;
	p.depthFormat = rb::ZFMT_D24S8;
	p.windowed = true;
	try
	{
		std::unique_ptr<rb::Device> adapter = config.factory ? config.factory(p)
			: d3d8shim::softwareBackend(p, d3d8shim::softwareBudgetNow(config));
		if (!adapter)
			return nullptr;
		return new d3d8shim::Direct3D8(config, std::move(adapter));
	}
	catch (const std::bad_alloc &)
	{
		return nullptr;
	}
}
