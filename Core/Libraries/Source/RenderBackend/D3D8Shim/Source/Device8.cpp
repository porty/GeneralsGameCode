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

// IDirect3DDevice8 over rb::Device (Device8.h). Every method validates its
// arguments as the D3D8 runtime documents (D3DERR_INVALIDCALL changes no
// state), then forwards to the backend. What the shim keeps itself, because
// rb::Device has no getter for it or does not have it: the bound objects
// (with their references), lights, the material, clip planes, shader
// constants and token copies, world matrices 1-255, clip status, palettes,
// the gamma ramp, the cursor state. docs/renderer-backend-design.md, "The
// D3D8 compatibility shim", lists the methods not provided (state blocks,
// patches, ProcessVertices, DrawIndexedPrimitiveUP): none is called by the
// engine.

#include "Device8.h"

#include "Validation.h"

#include <algorithm>
#include <new>

namespace d3d8shim
{

static_assert(sizeof(D3DMATRIX) == sizeof(rb::Matrix4), "D3DMATRIX is rb::Matrix4");
static_assert(sizeof(D3DMATERIAL8) == sizeof(rb::Material), "D3DMATERIAL8 is rb::Material");
static_assert(sizeof(D3DLIGHT8) == sizeof(rb::Light), "D3DLIGHT8 is rb::Light");
static_assert(sizeof(D3DVIEWPORT8) == sizeof(rb::Viewport), "D3DVIEWPORT8 is rb::Viewport");
static_assert(sizeof(D3DGAMMARAMP) == sizeof(rb::GammaRamp), "D3DGAMMARAMP is rb::GammaRamp");

namespace
{

rb::Matrix4 toRb(const D3DMATRIX &m)
{
	rb::Matrix4 r;
	std::memcpy(&r, &m, sizeof(r));
	return r;
}

D3DMATRIX fromRb(const rb::Matrix4 &m)
{
	D3DMATRIX r;
	std::memcpy(&r, &m, sizeof(r));
	return r;
}

/// The D3DRENDERSTATETYPE values D3D8 defines.
bool renderStateValid(DWORD s)
{
	return s == 7 || s == 8 || s == 9 || s == 10 || (s >= 14 && s <= 16) || s == 19 || s == 20 || (s >= 22 && s <= 30)
		|| (s >= 34 && s <= 38) || s == 40 || s == 47 || s == 48 || (s >= 52 && s <= 60) || (s >= 128 && s <= 137)
		|| (s >= 139 && s <= 143) || (s >= 145 && s <= 148) || (s >= 151 && s <= 168) || (s >= 170 && s <= 173);
}

/// The D3DTEXTURESTAGESTATETYPE values D3D8 defines (12 is not one).
bool stageStateValid(DWORD s)
{
	return (s >= 1 && s <= 11) || (s >= 13 && s <= 28);
}

bool transformValid(DWORD s)
{
	return s == D3DTS_VIEW || s == D3DTS_PROJECTION || (s >= D3DTS_TEXTURE0 && s <= D3DTS_TEXTURE7) || (s >= 256 && s <= 511);
}

D3DMATRIX identity()
{
	D3DMATRIX m;
	std::memset(&m, 0, sizeof(m));
	m._11 = m._22 = m._33 = m._44 = 1.0f;
	return m;
}

D3DMATRIX multiply(const D3DMATRIX &a, const D3DMATRIX &b)
{
	D3DMATRIX r;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 4; ++j)
			r.m[i][j] = ((a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j]) + a.m[i][2] * b.m[2][j]) + a.m[i][3] * b.m[3][j];
	return r;
}

/// D3D8's default light (LightEnable of a light never set): white,
/// directional, along +z.
D3DLIGHT8 defaultLight()
{
	D3DLIGHT8 l;
	std::memset(&l, 0, sizeof(l));
	l.Type = D3DLIGHT_DIRECTIONAL;
	l.Diffuse.r = l.Diffuse.g = l.Diffuse.b = 1.0f;
	l.Direction.z = 1.0f;
	return l;
}

bool hasStencil(D3DFORMAT f)
{
	return f == D3DFMT_D15S1 || f == D3DFMT_D24S8 || f == D3DFMT_D24X4S4;
}

HRESULT copyOut(const std::vector<DWORD> &tokens, void *data, DWORD *sizeOfData)
{
	if (!sizeOfData)
		return D3DERR_INVALIDCALL;
	const DWORD bytes = DWORD(tokens.size() * sizeof(DWORD));
	if (!data)
	{
		*sizeOfData = bytes;
		return D3D_OK;
	}
	if (*sizeOfData < bytes)
	{
		*sizeOfData = bytes;
		return D3DERR_MOREDATA;
	}
	std::memcpy(data, tokens.data(), bytes);
	*sizeOfData = bytes;
	return D3D_OK;
}

} // namespace

// --- Lifetime ----------------------------------------------------------------

Device8::Device8(Direct3D8 *parent, std::unique_ptr<rb::Device> backend, const D3DDEVICE_CREATION_PARAMETERS &creation,
	const D3DPRESENT_PARAMETERS &params)
	: m_parent(parent), m_backend(std::move(backend)), m_creation(creation), m_params(params)
{
	for (int i = 0; i < 256; ++i)
		m_gamma.red[i] = m_gamma.green[i] = m_gamma.blue[i] = WORD(i * 257);
	createImplicitSurfaces();	// may throw: the members made so far go with the exception
	setDefaultsBeyondBackend();
	// Last, when nothing can throw any more: a constructor that throws must
	// not leave the IDirect3D8 referenced (CreateDevice answers E_OUTOFMEMORY).
	m_parent->AddRef();
}

Device8::~Device8()
{
	m_destroying = true;
	releaseBindings();
	for (auto &v : m_vertexShaders)
		m_backend->destroyShader(v.second.handle);
	for (auto &p : m_pixelShaders)
		m_backend->destroyShader(p.second.handle);
	// The implicit buffers are the backend's (their storage does not own them).
	m_backBuffer.reset();
	m_depthBuffer.reset();
	m_backend.reset();
	m_parent->Release();
}

std::unique_ptr<Surface8> Device8::implicitSurface(rb::TextureHandle handle, D3DFORMAT format, DWORD usage, bool lockable)
{
	const rb::TextureDesc desc = handle.valid() ? m_backend->textureDesc(handle) : rb::TextureDesc{};
	std::unique_ptr<TextureStorage> storage(
		new TextureStorage(this, handle, desc, format, D3DPOOL_DEFAULT, usage, lockable, false));
	return std::unique_ptr<Surface8>(new Surface8(this, std::move(storage), true));
}

void Device8::createImplicitSurfaces()
{
	std::unique_ptr<Surface8> back = implicitSurface(m_backend->backBuffer(), m_params.BackBufferFormat,
		D3DUSAGE_RENDERTARGET, (m_params.Flags & D3DPRESENTFLAG_LOCKABLE_BACKBUFFER) != 0);
	const rb::TextureHandle depth = m_backend->depthBuffer();
	std::unique_ptr<Surface8> ds;
	if (depth.valid())
		ds = implicitSurface(depth, m_params.AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL, false);
	m_backBuffer = std::move(back);
	m_depthBuffer = std::move(ds);
	m_renderTarget = m_backBuffer.get();
	m_depthStencil = m_depthBuffer.get();
}

void Device8::setDefaultsBeyondBackend()
{
	// D3D8's defaults for the render states rb::Device has none for (the
	// N-patch interpolation orders), or another for (D3DRS_POINTSIZE_MAX:
	// D3D8 starts at the device's MaxPointSize, wined3d's limit; the software
	// device at 64), are answered by GetRenderState until the state is set:
	// the shim adds no call of its own to the backend's stream. The backend
	// clamps points with its own until then (the software device draws no
	// points; a backend that does should start at its caps' maxPointSize).
	m_positionOrderSet = m_normalOrderSet = m_pointSizeMaxSet = false;
	m_vertexShader = m_pixelShader = 0;
	std::memset(m_vsConstants, 0, sizeof(m_vsConstants));
	std::memset(m_psConstants, 0, sizeof(m_psConstants));
	std::memset(m_lightSet, 0, sizeof(m_lightSet));
	std::memset(m_lightEnabled, 0, sizeof(m_lightEnabled));
	std::memset(m_lights, 0, sizeof(m_lights));
	std::memset(&m_material, 0, sizeof(m_material));
	std::memset(m_clipPlanes, 0, sizeof(m_clipPlanes));
	m_worldMatrices.clear();
	std::memset(&m_clipStatus, 0, sizeof(m_clipStatus));
}

void Device8::releaseBindings()
{
	for (UINT s = 0; s < m_textures.size(); ++s)
		if (TextureCore *t = m_textures[s])
		{
			m_textures[s] = nullptr;
			m_backend->setTexture(s, rb::TextureHandle{ 0 });
			t->unbind();
		}
	std::fill(std::begin(m_strides), std::end(m_strides), 0u);
	if (VertexBuffer8 *vb = m_stream)
	{
		m_stream = nullptr;
		m_backend->setStreamSource(0, rb::BufferHandle{ 0 }, 0);
		vb->unbind();
	}
	if (IndexBuffer8 *ib = m_indices)
	{
		m_indices = nullptr;
		m_baseVertex = 0;
		m_backend->setIndices(rb::BufferHandle{ 0 }, 0);
		ib->unbind();
	}
	Surface8 *rt = m_renderTarget, *ds = m_depthStencil;
	m_renderTarget = m_backBuffer.get();
	m_depthStencil = m_depthBuffer.get();
	if (!m_destroying && m_backBuffer)
		m_backend->setRenderTarget(m_backBuffer->storage().handle(),
			m_depthBuffer ? m_depthBuffer->storage().handle() : rb::TextureHandle{ 0 });
	if (rt && rt != m_backBuffer.get())
		rt->unbindSurface();
	if (ds && ds != m_depthBuffer.get())
		ds->unbindSurface();
}

HRESULT Device8::QueryInterface(REFIID riid, void **object)
{
	return queryInterface(this, riid, object, { &IID_IDirect3DDevice8 });
}

ULONG Device8::AddRef()
{
	return ++m_refs;
}

ULONG Device8::Release()
{
	const ULONG n = --m_refs;
	if (n == 0)
		delete this;
	return n;
}

void Device8::addResourceReference()
{
	AddRef();
}

void Device8::releaseResourceReference()
{
	Release();
}

// --- Device state and presentation ------------------------------------------

HRESULT Device8::TestCooperativeLevel()
{
	if (m_notReset)
		return D3DERR_DEVICENOTRESET;
	switch (m_backend->status())
	{
	case rb::STATUS_LOST: return D3DERR_DEVICELOST;
	case rb::STATUS_NOT_RESET: return D3DERR_DEVICENOTRESET;
	default: return D3D_OK;
	}
}

UINT Device8::GetAvailableTextureMem()
{
	// Rounded to the nearest MiB, as D3D8 documents.
	const uint64_t bytes = m_backend->availableTextureMemory();
	return UINT(std::min<uint64_t>(((bytes + (1u << 19)) >> 20) << 20, 0xfff00000u));
}

HRESULT Device8::ResourceManagerDiscardBytes(DWORD)
{
	m_backend->evictManagedResources();
	return D3D_OK;
}

HRESULT Device8::GetDirect3D(IDirect3D8 **d3d8)
{
	if (!d3d8)
		return D3DERR_INVALIDCALL;
	m_parent->AddRef();
	*d3d8 = m_parent;
	return D3D_OK;
}

HRESULT Device8::GetDeviceCaps(D3DCAPS8 *caps)
{
	if (!caps)
		return D3DERR_INVALIDCALL;
	fillCaps(m_backend->caps(), m_creation.AdapterOrdinal, *caps);
	return D3D_OK;
}

HRESULT Device8::GetDisplayMode(D3DDISPLAYMODE *mode)
{
	if (!mode || !m_parent->currentMode(*mode))
		return D3DERR_INVALIDCALL;
	if (!m_params.Windowed)
		for (const D3DDISPLAYMODE &m : m_parent->modes())
			if (m.Width == m_params.BackBufferWidth && m.Height == m_params.BackBufferHeight
				&& (m.Format == m_params.BackBufferFormat || m_params.BackBufferFormat == D3DFMT_A8R8G8B8
					|| m_params.BackBufferFormat == D3DFMT_A1R5G5B5))
			{
				*mode = m;
				break;
			}
	return D3D_OK;
}

HRESULT Device8::GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS *parameters)
{
	if (!parameters)
		return D3DERR_INVALIDCALL;
	*parameters = m_creation;
	return D3D_OK;
}

HRESULT Device8::SetCursorProperties(UINT, UINT, IDirect3DSurface8 *cursorBitmap)
{
	// The cursor image must be A8R8G8B8 (D3D8). Drawing it is the platform
	// layer's (CursorCaps 0: no hardware cursor here).
	if (!surfaceOf(cursorBitmap))
		return D3DERR_INVALIDCALL;
	D3DSURFACE_DESC desc;
	if (FAILED(cursorBitmap->GetDesc(&desc)) || desc.Format != D3DFMT_A8R8G8B8)
		return D3DERR_INVALIDCALL;
	return D3D_OK;
}

void Device8::SetCursorPosition(UINT, UINT, DWORD)
{
}

BOOL Device8::ShowCursor(BOOL show)
{
	const BOOL previous = m_cursorVisible;
	m_cursorVisible = show != 0;
	return previous;
}

HRESULT Device8::CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS *params, IDirect3DSwapChain8 **swapChain)
{
	if (!swapChain)
		return D3DERR_INVALIDCALL;
	*swapChain = nullptr;
	if (!params || !params->Windowed)
		return D3DERR_INVALIDCALL;	// D3D8: additional swap chains are windowed
	return guarded([&]() -> HRESULT {
		D3DPRESENT_PARAMETERS p = *params;
		rb::PresentParams rp;
		HRESULT hr = m_parent->checkPresentParams(p, rp);
		if (FAILED(hr))
			return hr;
		std::unique_ptr<TextureStorage> back;
		hr = createStorage(p.BackBufferWidth, p.BackBufferHeight, p.BackBufferFormat, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT,
			(p.Flags & D3DPRESENTFLAG_LOCKABLE_BACKBUFFER) != 0, back);
		if (FAILED(hr))
			return hr;
		// A throw from here destroys BACK (still owned here, or by the
		// constructor's parameter) and the half-made swap chain gives its
		// device registration back (~ResourceCore).
		*swapChain = new SwapChain8(this, std::move(back), p);
		*params = p;
		return D3D_OK;
	});
}

HRESULT Device8::Reset(D3DPRESENT_PARAMETERS *params)
{
	if (!params)
		return D3DERR_INVALIDCALL;
	// Wine's d3d8 test_reset (run on Windows): invalid parameters are
	// D3DERR_INVALIDCALL; a reset is refused with D3DERR_DEVICELOST while the
	// application holds an explicit D3DPOOL_DEFAULT resource (render targets,
	// depth surfaces, default-pool textures and buffers, additional swap
	// chains) or a reference to an implicit surface (the back buffer, the
	// automatic depth surface). Either failure leaves the device needing a
	// reset that succeeds (TestCooperativeLevel: D3DERR_DEVICENOTRESET).
	// Default-pool resources only the device binds do not block it: the
	// bindings go with the reset. The shim refuses before it releases any
	// binding or resets the backend, so nothing the application can still
	// reach (a lock of the back buffer included) is freed.
	D3DPRESENT_PARAMETERS p = *params;
	rb::PresentParams rp;
	HRESULT hr = m_parent->checkPresentParams(p, rp);
	if (FAILED(hr))
	{
		m_notReset = true;
		return hr;
	}
	if (!p.Windowed && !m_creation.hFocusWindow && !p.hDeviceWindow)
	{
		m_notReset = true;
		return D3DERR_INVALIDCALL;
	}
	// D3D8: without a device window the focus window is presented into.
	if (!rp.window)
		rp.window = m_creation.hFocusWindow;
	// (Tests: setTestFailResets.)
	if (takeTestFailedReset())
	{
		m_notReset = true;
		return D3DERR_INVALIDCALL;
	}
	if (implicitSurfacesHeld() || m_defaultPoolResources > 0)
	{
		m_notReset = true;
		return D3DERR_DEVICELOST;
	}
	// What the reset allocates, before anything changes: the automatic depth
	// surface's object for a device that had none (its buffer is attached
	// once the backend has made it; replace() then allocates nothing).
	std::unique_ptr<Surface8> newDepth;
	if (!m_depthBuffer && p.EnableAutoDepthStencil)
	{
		hr = guarded([&]() -> HRESULT {
			newDepth = implicitSurface(rb::TextureHandle{ 0 }, p.AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL, false);
			return D3D_OK;
		});
		if (FAILED(hr))
		{
			m_notReset = true;
			return hr;
		}
	}
	releaseBindings();
	if (!m_backend->reset(rp))
	{
		m_notReset = true;
		return D3DERR_INVALIDCALL;
	}
	*params = p;
	m_params = p;
	// The implicit surfaces stay the same objects over the new buffers.
	const rb::TextureHandle back = m_backend->backBuffer();
	m_backBuffer->storage().replace(back, m_backend->textureDesc(back), p.BackBufferFormat);
	m_backBuffer->storage().setLockable((p.Flags & D3DPRESENTFLAG_LOCKABLE_BACKBUFFER) != 0);
	const rb::TextureHandle depth = m_backend->depthBuffer();
	if (!m_depthBuffer && depth.valid() && newDepth)
		m_depthBuffer = std::move(newDepth);
	if (m_depthBuffer)
		m_depthBuffer->storage().replace(depth, depth.valid() ? m_backend->textureDesc(depth) : rb::TextureDesc{},
			p.AutoDepthStencilFormat);
	m_renderTarget = m_backBuffer.get();
	m_depthStencil = depth.valid() ? m_depthBuffer.get() : nullptr;
	setDefaultsBeyondBackend();
	m_notReset = false;
	m_inScene = false;
	m_parent->notifyPresented(rp);
	return D3D_OK;
}

bool Device8::implicitSurfacesHeld() const
{
	// An application reference, or a lock (whose pointer the application may
	// still use) of the back buffer or the automatic depth surface.
	for (const Surface8 *s : { m_backBuffer.get(), m_depthBuffer.get() })
		if (s && (s->references() > 0 || s->storage().anyLocked()))
			return true;
	return false;
}

HRESULT Device8::Present(CONST RECT *sourceRect, CONST RECT *destRect, HWND, CONST RGNDATA *dirtyRegion)
{
	if (m_notReset || m_backend->status() != rb::STATUS_OK)
		return D3DERR_DEVICELOST;
	// Rectangles and dirty regions belong to D3DSWAPEFFECT_COPY (D3D8).
	if ((sourceRect || destRect || dirtyRegion) && m_params.SwapEffect != D3DSWAPEFFECT_COPY
		&& m_params.SwapEffect != D3DSWAPEFFECT_COPY_VSYNC)
		return D3DERR_INVALIDCALL;
	m_backend->present();
	return D3D_OK;
}

HRESULT Device8::GetBackBuffer(UINT backBuffer, D3DBACKBUFFER_TYPE type, IDirect3DSurface8 **surface)
{
	if (!surface)
		return D3DERR_INVALIDCALL;
	*surface = nullptr;
	if (backBuffer >= m_params.BackBufferCount || type != D3DBACKBUFFER_TYPE_MONO)
		return D3DERR_INVALIDCALL;
	// rb::Device presents one back buffer: every index of the chain is it.
	m_backBuffer->AddRef();
	*surface = m_backBuffer.get();
	return D3D_OK;
}

HRESULT Device8::GetRasterStatus(D3DRASTER_STATUS *rasterStatus)
{
	// D3DCAPS_READ_SCANLINE is not reported.
	(void)rasterStatus;
	return D3DERR_INVALIDCALL;
}

void Device8::SetGammaRamp(DWORD, CONST D3DGAMMARAMP *ramp)
{
	if (!ramp)
		return;
	m_gamma = *ramp;
	rb::GammaRamp r;
	std::memcpy(&r, ramp, sizeof(r));
	m_backend->setGammaRamp(r);
}

void Device8::GetGammaRamp(D3DGAMMARAMP *ramp)
{
	if (ramp)
		*ramp = m_gamma;
}

// --- Resource creation --------------------------------------------------------
//
// A creation the backend refuses (its memory budget, or an allocation that
// failed) is D3DERR_OUTOFVIDEOMEMORY in every pool: D3D8 documents it beside
// E_OUTOFMEMORY, and DX8Wrapper::_Create_DX8_Texture frees unused textures
// and retries on D3DERR_OUTOFVIDEOMEMORY only (managed textures included),
// so a managed texture refused for the budget gets the engine's retry.

HRESULT Device8::outOfMemory()
{
	return D3DERR_OUTOFVIDEOMEMORY;
}

// Config::maxResourceBytes: no single resource larger, whatever budget is
// left (a hostile size refused before the backend allocates and zero-fills
// it). A texture's measure is its level storage, every face and level.
bool Device8::exceedsResourceCap(uint64_t bytes) const
{
	return bytes > m_parent->config().maxResourceBytes;
}

namespace
{

uint64_t addSaturated(uint64_t a, uint64_t b)
{
	return a > UINT64_MAX - b ? UINT64_MAX : a + b;
}

/// The level storage of a texture of FORMAT, WIDTH x HEIGHT x DEPTH, LEVELS
/// levels (0: the full chain), FACES faces (saturating).
uint64_t storageBytes(D3DFORMAT format, UINT width, UINT height, UINT depth, UINT levels, UINT faces)
{
	uint64_t total = 0;
	for (UINT l = 0, w = width, h = height, d = depth; levels == 0 ? true : l < levels; ++l)
	{
		const uint64_t level = levelBytes(format, w, h, d);
		total = addSaturated(total, level == UINT64_MAX ? UINT64_MAX : level * faces);
		if (w == 1 && h == 1 && d == 1)
			break;
		w = std::max(1u, w / 2), h = std::max(1u, h / 2), d = std::max(1u, d / 2);
	}
	return total;
}

} // namespace

HRESULT Device8::createTextureCommon(rb::TextureType type, UINT width, UINT height, UINT depth, UINT levels, DWORD usage,
	D3DFORMAT format, D3DPOOL pool, TextureCore *&out)
{
	out = nullptr;
	const rb::Caps &c = caps();
	if (width == 0 || height == 0 || depth == 0 || pool > D3DPOOL_SYSTEMMEM)
		return D3DERR_INVALIDCALL;
	// Render targets and depth surfaces live in the default pool; dynamic
	// textures are not managed (D3D8).
	if ((usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)) && pool != D3DPOOL_DEFAULT)
		return D3DERR_INVALIDCALL;
	if ((usage & D3DUSAGE_DYNAMIC) && pool == D3DPOOL_MANAGED)
		return D3DERR_INVALIDCALL;
	// No depth textures: rb::Device samples no depth surface. D3DERR_NOTAVAILABLE,
	// as CheckDeviceFormat answers for them, is what DX8Wrapper::
	// _Create_DX8_ZTexture handles (a null texture; the shadow-map path off).
	if (usage & D3DUSAGE_DEPTHSTENCIL)
		return D3DERR_NOTAVAILABLE;
	const rb::Format f = toRbFormat(format);
	if (f == rb::FMT_UNKNOWN || !m_backend->supportsFormat(f, usage & D3DUSAGE_RENDERTARGET, type))
		return D3DERR_INVALIDCALL;
	if (type == rb::TextureType::Cube && !c.cubeMaps)
		return D3DERR_INVALIDCALL;
	if (type == rb::TextureType::Volume
		&& (!c.volumeMaps || width > c.maxVolumeExtent || height > c.maxVolumeExtent || depth > c.maxVolumeExtent))
		return D3DERR_INVALIDCALL;
	if (width > c.maxTextureWidth || height > c.maxTextureHeight)
		return D3DERR_INVALIDCALL;
	UINT full = 1;
	for (UINT w = width, h = height, d = depth; w > 1 || h > 1 || d > 1; ++full)
		w = std::max(1u, w / 2), h = std::max(1u, h / 2), d = std::max(1u, d / 2);
	if (levels > full)
		return D3DERR_INVALIDCALL;
	if (exceedsResourceCap(storageBytes(format, width, height, depth, levels, type == rb::TextureType::Cube ? 6 : 1)))
		return outOfMemory();
	rb::TextureDesc desc = {};
	desc.type = type;
	desc.width = width;
	desc.height = height;
	desc.depth = depth;
	desc.levels = levels;	// 0: the full chain
	desc.format = f;
	desc.usage = usage & (rb::USAGE_RENDERTARGET | rb::USAGE_DYNAMIC);
	desc.pool = rb::Pool(pool);
	const rb::TextureHandle h = m_backend->createTexture(desc);
	if (!h.valid())
		return outOfMemory();
	const rb::TextureDesc made = m_backend->textureDesc(h);
	try
	{
		switch (type)
		{
		case rb::TextureType::Texture2D: out = new Texture8(this, h, made, format, pool, usage); break;
		case rb::TextureType::Cube: out = new CubeTexture8(this, h, made, format, pool, usage); break;
		case rb::TextureType::Volume: out = new VolumeTexture8(this, h, made, format, pool, usage); break;
		}
	}
	catch (const std::bad_alloc &)
	{
		m_backend->destroyTexture(h);
		return E_OUTOFMEMORY;
	}
	return D3D_OK;
}

HRESULT Device8::CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
	IDirect3DTexture8 **texture)
{
	if (!texture)
		return D3DERR_INVALIDCALL;
	*texture = nullptr;
	TextureCore *t = nullptr;
	const HRESULT hr = createTextureCommon(rb::TextureType::Texture2D, width, height, 1, levels, usage, format, pool, t);
	if (SUCCEEDED(hr))
		*texture = static_cast<Texture8 *>(t);
	return hr;
}

HRESULT Device8::CreateVolumeTexture(UINT width, UINT height, UINT depth, UINT levels, DWORD usage, D3DFORMAT format,
	D3DPOOL pool, IDirect3DVolumeTexture8 **volumeTexture)
{
	if (!volumeTexture)
		return D3DERR_INVALIDCALL;
	*volumeTexture = nullptr;
	if (usage & D3DUSAGE_RENDERTARGET)
		return D3DERR_INVALIDCALL;
	TextureCore *t = nullptr;
	const HRESULT hr = createTextureCommon(rb::TextureType::Volume, width, height, depth, levels, usage, format, pool, t);
	if (SUCCEEDED(hr))
		*volumeTexture = static_cast<VolumeTexture8 *>(t);
	return hr;
}

HRESULT Device8::CreateCubeTexture(UINT edgeLength, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
	IDirect3DCubeTexture8 **cubeTexture)
{
	if (!cubeTexture)
		return D3DERR_INVALIDCALL;
	*cubeTexture = nullptr;
	if (usage & D3DUSAGE_RENDERTARGET)
		return D3DERR_INVALIDCALL;	// rb::Device renders into 2D textures only
	TextureCore *t = nullptr;
	const HRESULT hr = createTextureCommon(rb::TextureType::Cube, edgeLength, edgeLength, 1, levels, usage, format, pool, t);
	if (SUCCEEDED(hr))
		*cubeTexture = static_cast<CubeTexture8 *>(t);
	return hr;
}

HRESULT Device8::CreateVertexBuffer(UINT length, DWORD usage, DWORD fvf, D3DPOOL pool, IDirect3DVertexBuffer8 **vertexBuffer)
{
	if (!vertexBuffer)
		return D3DERR_INVALIDCALL;
	*vertexBuffer = nullptr;
	if (length == 0 || pool > D3DPOOL_SYSTEMMEM || (usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)))
		return D3DERR_INVALIDCALL;
	// D3DUSAGE_DYNAMIC excludes D3DPOOL_MANAGED, for buffers as for textures
	// (the D3D8 documentation; DX8Wrapper puts dynamic buffers in the default pool).
	if ((usage & D3DUSAGE_DYNAMIC) && pool == D3DPOOL_MANAGED)
		return D3DERR_INVALIDCALL;
	// A buffer with an FVF holds at least one vertex of it (D3D8).
	if (fvf && length < rb::fvfStride(fvf))
		return D3DERR_INVALIDCALL;
	if (exceedsResourceCap(length))
		return outOfMemory();
	rb::BufferDesc desc = { rb::BufferKind::Vertex, length, usage, fvf, rb::Pool(pool) };
	const rb::BufferHandle h = m_backend->createBuffer(desc);
	if (!h.valid())
		return outOfMemory();
	const HRESULT hr = guarded([&]() -> HRESULT {
		*vertexBuffer = new VertexBuffer8(this, h, desc, pool, usage);
		return D3D_OK;
	});
	if (FAILED(hr))
		m_backend->destroyBuffer(h);	// the object was not made: nothing else owns the buffer
	return hr;
}

HRESULT Device8::CreateIndexBuffer(UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DIndexBuffer8 **indexBuffer)
{
	if (!indexBuffer)
		return D3DERR_INVALIDCALL;
	*indexBuffer = nullptr;
	if (length == 0 || pool > D3DPOOL_SYSTEMMEM || (format != D3DFMT_INDEX16 && format != D3DFMT_INDEX32)
		|| (usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)) || ((usage & D3DUSAGE_DYNAMIC) && pool == D3DPOOL_MANAGED))
		return D3DERR_INVALIDCALL;
	if (exceedsResourceCap(length))
		return outOfMemory();
	rb::BufferDesc desc = { format == D3DFMT_INDEX32 ? rb::BufferKind::Index32 : rb::BufferKind::Index16, length, usage, 0,
		rb::Pool(pool) };
	const rb::BufferHandle h = m_backend->createBuffer(desc);
	if (!h.valid())
		return outOfMemory();
	const HRESULT hr = guarded([&]() -> HRESULT {
		*indexBuffer = new IndexBuffer8(this, h, desc, pool, usage);
		return D3D_OK;
	});
	if (FAILED(hr))
		m_backend->destroyBuffer(h);
	return hr;
}

HRESULT Device8::createStorage(UINT width, UINT height, D3DFORMAT format, DWORD usage, D3DPOOL pool, bool lockable,
	std::unique_ptr<TextureStorage> &out)
{
	const rb::Caps &c = caps();
	if (width == 0 || height == 0 || width > c.maxTextureWidth || height > c.maxTextureHeight)
		return D3DERR_INVALIDCALL;
	// Depth formats have no levelBytes: their 4 bytes a pixel at most.
	const uint64_t bytes = (usage & D3DUSAGE_DEPTHSTENCIL) ? uint64_t(width) * height * 4 : levelBytes(format, width, height);
	if (exceedsResourceCap(bytes))
		return outOfMemory();
	rb::TextureDesc desc = {};
	desc.type = rb::TextureType::Texture2D;
	desc.width = width;
	desc.height = height;
	desc.depth = 1;
	desc.levels = 1;
	desc.pool = rb::Pool(pool);
	if (usage & D3DUSAGE_DEPTHSTENCIL)
	{
		desc.depthFormat = toRbDepthFormat(format);
		desc.usage = rb::USAGE_DEPTHSTENCIL;
		if (desc.depthFormat == rb::ZFMT_UNKNOWN || !m_backend->supportsDepthFormat(desc.depthFormat))
			return D3DERR_INVALIDCALL;
	}
	else
	{
		desc.format = toRbFormat(format);
		desc.usage = usage & rb::USAGE_RENDERTARGET;
		if (desc.format == rb::FMT_UNKNOWN
			|| ((usage & D3DUSAGE_RENDERTARGET)
				&& !m_backend->supportsFormat(desc.format, rb::USAGE_RENDERTARGET, rb::TextureType::Texture2D)))
			return D3DERR_INVALIDCALL;
	}
	const rb::TextureHandle h = m_backend->createTexture(desc);
	if (!h.valid())
		return outOfMemory();
	const HRESULT hr = guarded([&]() -> HRESULT {
		out.reset(new TextureStorage(this, h, m_backend->textureDesc(h), format, pool, usage, lockable));
		return D3D_OK;
	});
	if (FAILED(hr))
		m_backend->destroyTexture(h);	// the storage was not made: nothing else owns the texture
	return hr;
}

HRESULT Device8::CreateRenderTarget(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE multiSample, BOOL lockable,
	IDirect3DSurface8 **surface)
{
	if (!surface)
		return D3DERR_INVALIDCALL;
	*surface = nullptr;
	if (multiSample != D3DMULTISAMPLE_NONE)
		return D3DERR_INVALIDCALL;
	return guarded([&]() -> HRESULT {
		std::unique_ptr<TextureStorage> s;
		const HRESULT hr = createStorage(width, height, format, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, lockable != 0, s);
		if (SUCCEEDED(hr))
			*surface = new Surface8(this, std::move(s), false);	// a throw destroys S
		return hr;
	});
}

HRESULT Device8::CreateDepthStencilSurface(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE multiSample,
	IDirect3DSurface8 **surface)
{
	if (!surface)
		return D3DERR_INVALIDCALL;
	*surface = nullptr;
	if (multiSample != D3DMULTISAMPLE_NONE)
		return D3DERR_INVALIDCALL;
	return guarded([&]() -> HRESULT {
		std::unique_ptr<TextureStorage> s;
		const HRESULT hr = createStorage(width, height, format, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, false, s);
		if (SUCCEEDED(hr))
			*surface = new Surface8(this, std::move(s), false);	// a throw destroys S
		return hr;
	});
}

HRESULT Device8::CreateImageSurface(UINT width, UINT height, D3DFORMAT format, IDirect3DSurface8 **surface)
{
	if (!surface)
		return D3DERR_INVALIDCALL;
	*surface = nullptr;
	return guarded([&]() -> HRESULT {
		std::unique_ptr<TextureStorage> s;
		const HRESULT hr = createStorage(width, height, format, 0, D3DPOOL_SYSTEMMEM, true, s);
		if (SUCCEEDED(hr))
			*surface = new Surface8(this, std::move(s), false);	// a throw destroys S
		return hr;
	});
}

// --- Copies ---------------------------------------------------------------------

HRESULT Device8::CopyRects(IDirect3DSurface8 *source, CONST RECT *sourceRects, UINT rectCount, IDirect3DSurface8 *destination,
	CONST POINT *destPoints)
{
	Surface8 *src = surfaceOf(source), *dst = surfaceOf(destination);
	if (!src || !dst || src == dst)
		return D3DERR_INVALIDCALL;
	if (src->isDepth() || dst->isDepth() || src->storage().format() != dst->storage().format())
		return D3DERR_INVALIDCALL;
	// rb::Device copies between faces 0 (2D levels): no cube faces.
	if (src->face() != 0 || dst->face() != 0)
		return D3DERR_INVALIDCALL;
	const rb::Box se = src->storage().extent(src->level());
	const RECT whole = { 0, 0, LONG(se.right), LONG(se.bottom) };
	const UINT n = sourceRects ? rectCount : 1;
	if (sourceRects && rectCount == 0)
		return D3D_OK;
	for (UINT i = 0; i < n; ++i)
	{
		const RECT &r = sourceRects ? sourceRects[i] : whole;
		const POINT p = destPoints ? destPoints[i] : POINT{ r.left, r.top };
		const rb::Rect rr = { r.left, r.top, r.right, r.bottom };
		if (!m_backend->copyTexture(src->storage().handle(), src->level(), &rr, dst->storage().handle(), dst->level(), p.x, p.y))
			return D3DERR_INVALIDCALL;
	}
	return D3D_OK;
}

TextureCore *Device8::textureOf(IDirect3DBaseTexture8 *texture) const
{
	TextureCore *t = texture ? dynamic_cast<TextureCore *>(texture) : nullptr;
	return t && t->device() == this ? t : nullptr;
}

Surface8 *Device8::surfaceOf(IDirect3DSurface8 *surface) const
{
	Surface8 *s = static_cast<Surface8 *>(surface);
	return s && s->device() == this ? s : nullptr;
}

VertexBuffer8 *Device8::vertexBufferOf(IDirect3DVertexBuffer8 *buffer) const
{
	VertexBuffer8 *b = static_cast<VertexBuffer8 *>(buffer);
	return b && b->device() == this ? b : nullptr;
}

IndexBuffer8 *Device8::indexBufferOf(IDirect3DIndexBuffer8 *buffer) const
{
	IndexBuffer8 *b = static_cast<IndexBuffer8 *>(buffer);
	return b && b->device() == this ? b : nullptr;
}

HRESULT Device8::UpdateTexture(IDirect3DBaseTexture8 *source, IDirect3DBaseTexture8 *destination)
{
	TextureCore *src = textureOf(source), *dst = textureOf(destination);
	if (!src || !dst || src == dst)
		return D3DERR_INVALIDCALL;
	// D3D8: a system-memory source, a default-pool destination of the same
	// type and format, the source with at least the destination's levels
	// (its top ones skipped when it has more).
	if (src->pool() != D3DPOOL_SYSTEMMEM || dst->pool() != D3DPOOL_DEFAULT || src->desc().type != dst->desc().type
		|| src->format() != dst->format() || src->levelCount() < dst->levelCount())
		return D3DERR_INVALIDCALL;
	if (src->desc().type != rb::TextureType::Texture2D)
		return D3DERR_INVALIDCALL;	// rb::Device copies 2D levels only
	const UINT skip = src->levelCount() - dst->levelCount();
	for (UINT l = 0; l < dst->levelCount(); ++l)
	{
		const rb::Box s = src->extent(l + skip), d = dst->extent(l);
		if (s.right != d.right || s.bottom != d.bottom)
			return D3DERR_INVALIDCALL;
	}
	for (UINT l = 0; l < dst->levelCount(); ++l)
		if (!m_backend->copyTexture(src->handle(), l + skip, nullptr, dst->handle(), l, 0, 0))
			return D3DERR_INVALIDCALL;
	return D3D_OK;
}

HRESULT Device8::GetFrontBuffer(IDirect3DSurface8 *destSurface)
{
	// D3D8: an A8R8G8B8 system-memory surface the size of the screen; the
	// front buffer here is the last frame of the back buffer, at its top left.
	Surface8 *dst = surfaceOf(destSurface);
	if (!dst)
		return D3DERR_INVALIDCALL;
	const rb::Box be = m_backBuffer->storage().extent(0);
	const rb::Box de = dst->storage().extent(dst->level());
	if (dst->storage().format() != D3DFMT_A8R8G8B8 || dst->storage().pool() != D3DPOOL_SYSTEMMEM || de.right < be.right
		|| de.bottom < be.bottom)
		return D3DERR_INVALIDCALL;
	std::vector<uint8_t> rgba;
	try
	{
		rgba.resize(size_t(be.right) * be.bottom * 4);
	}
	catch (const std::bad_alloc &)
	{
		return E_OUTOFMEMORY;
	}
	if (!m_backend->readPixels(m_backBuffer->storage().handle(), rgba.data(), be.right, be.bottom))
		return D3DERR_INVALIDCALL;
	D3DLOCKED_RECT locked;
	if (FAILED(dst->LockRect(&locked, nullptr, 0)))
		return D3DERR_INVALIDCALL;
	for (UINT y = 0; y < be.bottom; ++y)
	{
		BYTE *row = static_cast<BYTE *>(locked.pBits) + size_t(y) * locked.Pitch;
		const uint8_t *in = rgba.data() + size_t(y) * be.right * 4;
		for (UINT x = 0; x < be.right; ++x)
		{
			row[x * 4 + 0] = in[x * 4 + 2];
			row[x * 4 + 1] = in[x * 4 + 1];
			row[x * 4 + 2] = in[x * 4 + 0];
			row[x * 4 + 3] = in[x * 4 + 3];
		}
	}
	dst->UnlockRect();
	return D3D_OK;
}

// --- Render targets and the scene -----------------------------------------------

HRESULT Device8::SetRenderTarget(IDirect3DSurface8 *renderTarget, IDirect3DSurface8 *newZStencil)
{
	// D3D8: a null render target keeps the current one; a null depth surface
	// means none.
	Surface8 *rt = renderTarget ? surfaceOf(renderTarget) : m_renderTarget;
	Surface8 *ds = surfaceOf(newZStencil);
	if (!rt || (newZStencil && !ds))
		return D3DERR_INVALIDCALL;
	if (!(rt->storage().usage() & D3DUSAGE_RENDERTARGET) || rt->level() != 0 || rt->face() != 0)
		return D3DERR_INVALIDCALL;
	if (ds)
	{
		const rb::Box re = rt->storage().extent(0), de = ds->storage().extent(0);
		if (!ds->isDepth() || de.right < re.right || de.bottom < re.bottom)
			return D3DERR_INVALIDCALL;
	}
	const rb::TextureHandle c = rt->storage().handle(), d = ds ? ds->storage().handle() : rb::TextureHandle{ 0 };
	m_backend->setRenderTarget(c, d);
	if (!(m_backend->renderTarget() == c) || !(m_backend->depthStencil() == d))
		return D3DERR_INVALIDCALL;
	if (rt != m_backBuffer.get())
		rt->bindSurface();
	if (ds && ds != m_depthBuffer.get())
		ds->bindSurface();
	Surface8 *oldRt = m_renderTarget, *oldDs = m_depthStencil;
	m_renderTarget = rt;
	m_depthStencil = ds;
	if (oldRt && oldRt != m_backBuffer.get())
		oldRt->unbindSurface();
	if (oldDs && oldDs != m_depthBuffer.get())
		oldDs->unbindSurface();
	return D3D_OK;
}

HRESULT Device8::GetRenderTarget(IDirect3DSurface8 **renderTarget)
{
	if (!renderTarget)
		return D3DERR_INVALIDCALL;
	m_renderTarget->AddRef();
	*renderTarget = m_renderTarget;
	return D3D_OK;
}

HRESULT Device8::GetDepthStencilSurface(IDirect3DSurface8 **zStencilSurface)
{
	if (!zStencilSurface)
		return D3DERR_INVALIDCALL;
	*zStencilSurface = nullptr;
	if (!m_depthStencil)
		return D3DERR_NOTFOUND;	// no depth surface bound (Wine's d3d8)
	m_depthStencil->AddRef();
	*zStencilSurface = m_depthStencil;
	return D3D_OK;
}

HRESULT Device8::BeginScene()
{
	if (m_inScene)
		return D3DERR_INVALIDCALL;
	m_inScene = true;
	m_backend->beginScene();
	return D3D_OK;
}

HRESULT Device8::EndScene()
{
	if (!m_inScene)
		return D3DERR_INVALIDCALL;
	m_inScene = false;
	m_backend->endScene();
	return D3D_OK;
}

HRESULT Device8::Clear(DWORD count, CONST D3DRECT *rects, DWORD flags, D3DCOLOR color, float z, DWORD stencil)
{
	if ((count && !rects) || (flags & ~DWORD(D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)))
		return D3DERR_INVALIDCALL;
	// Clearing a depth or stencil buffer that is not there fails (D3D8).
	if ((flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) && !m_depthStencil)
		return D3DERR_INVALIDCALL;
	if ((flags & D3DCLEAR_STENCIL) && !hasStencil(m_depthStencil->storage().format()))
		return D3DERR_INVALIDCALL;
	if ((flags & D3DCLEAR_ZBUFFER) && !(z >= 0.0f && z <= 1.0f))
		return D3DERR_INVALIDCALL;
	std::vector<rb::Rect> r;
	if (count)
	{
		try
		{
			r.resize(count);
		}
		catch (const std::bad_alloc &)
		{
			return E_OUTOFMEMORY;
		}
		for (DWORD i = 0; i < count; ++i)
			r[i] = rb::Rect{ rects[i].x1, rects[i].y1, rects[i].x2, rects[i].y2 };
	}
	m_backend->clear(flags, color, z, stencil, count ? r.data() : nullptr, count);
	return D3D_OK;
}

// --- Fixed-function state ----------------------------------------------------------

HRESULT Device8::SetTransform(D3DTRANSFORMSTATETYPE state, CONST D3DMATRIX *matrix)
{
	if (!matrix || !transformValid(state))
		return D3DERR_INVALIDCALL;
	if (state > D3DTS_WORLD)
	{
		// Vertex blending matrices: kept, not drawn with (a map node: may fail).
		const HRESULT hr = guarded([&]() -> HRESULT {
			m_worldMatrices[state] = *matrix;
			return D3D_OK;
		});
		if (FAILED(hr))
			return hr;
	}
	else
		m_backend->setTransform(rb::TransformState(state), toRb(*matrix));
	return D3D_OK;
}

HRESULT Device8::GetTransform(D3DTRANSFORMSTATETYPE state, D3DMATRIX *matrix)
{
	if (!matrix || !transformValid(state))
		return D3DERR_INVALIDCALL;
	if (state > D3DTS_WORLD)
	{
		const auto it = m_worldMatrices.find(state);
		*matrix = it != m_worldMatrices.end() ? it->second : identity();
	}
	else
		*matrix = fromRb(m_backend->transform(rb::TransformState(state)));
	return D3D_OK;
}

HRESULT Device8::MultiplyTransform(D3DTRANSFORMSTATETYPE state, CONST D3DMATRIX *matrix)
{
	// The new matrix is MATRIX times the current one (Wine's d3d8; row vectors).
	D3DMATRIX current;
	if (!matrix || FAILED(GetTransform(state, &current)))
		return D3DERR_INVALIDCALL;
	const D3DMATRIX m = multiply(*matrix, current);
	return SetTransform(state, &m);
}

HRESULT Device8::SetViewport(CONST D3DVIEWPORT8 *viewport)
{
	if (!viewport)
		return D3DERR_INVALIDCALL;
	// The viewport lies in the render target (D3D8; compared in 64 bits).
	const rb::Box e = m_renderTarget->storage().extent(0);
	if (uint64_t(viewport->X) + viewport->Width > e.right || uint64_t(viewport->Y) + viewport->Height > e.bottom)
		return D3DERR_INVALIDCALL;
	rb::Viewport v;
	std::memcpy(&v, viewport, sizeof(v));
	m_backend->setViewport(v);
	return D3D_OK;
}

HRESULT Device8::GetViewport(D3DVIEWPORT8 *viewport)
{
	if (!viewport)
		return D3DERR_INVALIDCALL;
	const rb::Viewport v = m_backend->viewport();
	std::memcpy(viewport, &v, sizeof(v));
	return D3D_OK;
}

HRESULT Device8::SetMaterial(CONST D3DMATERIAL8 *material)
{
	if (!material)
		return D3DERR_INVALIDCALL;
	m_material = *material;
	rb::Material m;
	std::memcpy(&m, material, sizeof(m));
	m_backend->setMaterial(m);
	return D3D_OK;
}

HRESULT Device8::GetMaterial(D3DMATERIAL8 *material)
{
	if (!material)
		return D3DERR_INVALIDCALL;
	*material = m_material;
	return D3D_OK;
}

HRESULT Device8::SetLight(DWORD index, CONST D3DLIGHT8 *light)
{
	// rb::Device has MAX_LIGHTS (8) light slots; D3D8 indices are sparse and
	// unbounded, the engine uses 0-3.
	if (!light || index >= rb::MAX_LIGHTS || light->Type < D3DLIGHT_POINT || light->Type > D3DLIGHT_DIRECTIONAL)
		return D3DERR_INVALIDCALL;
	if (light->Type != D3DLIGHT_DIRECTIONAL && light->Range < 0.0f)
		return D3DERR_INVALIDCALL;
	m_lights[index] = *light;
	m_lightSet[index] = true;
	rb::Light l;
	std::memcpy(&l, light, sizeof(l));
	m_backend->setLight(index, l);
	return D3D_OK;
}

HRESULT Device8::GetLight(DWORD index, D3DLIGHT8 *light)
{
	if (!light || index >= rb::MAX_LIGHTS || !m_lightSet[index])
		return D3DERR_INVALIDCALL;
	*light = m_lights[index];
	return D3D_OK;
}

HRESULT Device8::LightEnable(DWORD index, BOOL enable)
{
	if (index >= rb::MAX_LIGHTS)
		return D3DERR_INVALIDCALL;
	// Enabling a light never set sets D3D8's default light first.
	if (!m_lightSet[index])
	{
		const D3DLIGHT8 l = defaultLight();
		SetLight(index, &l);
	}
	m_lightEnabled[index] = enable != 0;
	m_backend->enableLight(index, enable != 0);
	return D3D_OK;
}

HRESULT Device8::GetLightEnable(DWORD index, BOOL *enable)
{
	if (!enable || index >= rb::MAX_LIGHTS || !m_lightSet[index])
		return D3DERR_INVALIDCALL;
	*enable = m_lightEnabled[index] ? TRUE : FALSE;
	return D3D_OK;
}

HRESULT Device8::SetClipPlane(DWORD index, CONST float *plane)
{
	if (!plane || index >= std::min<DWORD>(caps().maxUserClipPlanes, rb::MAX_CLIP_PLANES))
		return D3DERR_INVALIDCALL;
	std::memcpy(m_clipPlanes[index], plane, sizeof(m_clipPlanes[index]));
	m_backend->setClipPlane(index, plane);
	return D3D_OK;
}

HRESULT Device8::GetClipPlane(DWORD index, float *plane)
{
	if (!plane || index >= std::min<DWORD>(caps().maxUserClipPlanes, rb::MAX_CLIP_PLANES))
		return D3DERR_INVALIDCALL;
	std::memcpy(plane, m_clipPlanes[index], sizeof(m_clipPlanes[index]));
	return D3D_OK;
}

HRESULT Device8::SetRenderState(D3DRENDERSTATETYPE state, DWORD value)
{
	if (!renderStateValid(state))
		return D3DERR_INVALIDCALL;
	if (state == D3DRS_POSITIONORDER)
		m_positionOrderSet = true;
	else if (state == D3DRS_NORMALORDER)
		m_normalOrderSet = true;
	else if (state == D3DRS_POINTSIZE_MAX)
		m_pointSizeMaxSet = true;
	m_backend->setRenderState(rb::RenderState(state), value);
	return D3D_OK;
}

HRESULT Device8::GetRenderState(D3DRENDERSTATETYPE state, DWORD *value)
{
	if (!value || !renderStateValid(state))
		return D3DERR_INVALIDCALL;
	if (state == D3DRS_POSITIONORDER && !m_positionOrderSet)
		*value = D3DORDER_CUBIC;
	else if (state == D3DRS_NORMALORDER && !m_normalOrderSet)
		*value = D3DORDER_LINEAR;
	else if (state == D3DRS_POINTSIZE_MAX && !m_pointSizeMaxSet)
		std::memcpy(value, &caps().maxPointSize, sizeof(DWORD));
	else
		*value = m_backend->renderState(rb::RenderState(state));
	return D3D_OK;
}

// State blocks are not provided (not called by the engine).
HRESULT Device8::BeginStateBlock() { return D3DERR_INVALIDCALL; }
HRESULT Device8::EndStateBlock(DWORD *) { return D3DERR_INVALIDCALL; }
HRESULT Device8::ApplyStateBlock(DWORD) { return D3DERR_INVALIDCALL; }
HRESULT Device8::CaptureStateBlock(DWORD) { return D3DERR_INVALIDCALL; }
HRESULT Device8::DeleteStateBlock(DWORD) { return D3DERR_INVALIDCALL; }
HRESULT Device8::CreateStateBlock(D3DSTATEBLOCKTYPE, DWORD *) { return D3DERR_INVALIDCALL; }

HRESULT Device8::SetClipStatus(CONST D3DCLIPSTATUS8 *clipStatus)
{
	if (!clipStatus)
		return D3DERR_INVALIDCALL;
	m_clipStatus = *clipStatus;
	return D3D_OK;
}

HRESULT Device8::GetClipStatus(D3DCLIPSTATUS8 *clipStatus)
{
	if (!clipStatus)
		return D3DERR_INVALIDCALL;
	*clipStatus = m_clipStatus;
	return D3D_OK;
}

HRESULT Device8::GetTexture(DWORD stage, IDirect3DBaseTexture8 **texture)
{
	if (!texture || stage >= rb::MAX_TEXTURE_STAGES)
		return D3DERR_INVALIDCALL;
	TextureCore *t = m_textures[stage];
	*texture = t ? t->baseTexture() : nullptr;
	if (t)
		t->addRefCore();
	return D3D_OK;
}

HRESULT Device8::SetTexture(DWORD stage, IDirect3DBaseTexture8 *texture)
{
	if (stage >= rb::MAX_TEXTURE_STAGES)
		return D3DERR_INVALIDCALL;
	TextureCore *t = textureOf(texture);
	if (texture && !t)
		return D3DERR_INVALIDCALL;
	if (t)
		t->bind();
	TextureCore *old = m_textures[stage];
	m_textures[stage] = t;
	m_backend->setTexture(stage, t ? t->handle() : rb::TextureHandle{ 0 });
	if (old)
		old->unbind();
	return D3D_OK;
}

HRESULT Device8::GetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD *value)
{
	if (!value || stage >= rb::MAX_TEXTURE_STAGES || !stageStateValid(type))
		return D3DERR_INVALIDCALL;
	*value = m_backend->textureStageState(stage, rb::TextureStageState(type));
	return D3D_OK;
}

HRESULT Device8::SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value)
{
	if (stage >= rb::MAX_TEXTURE_STAGES || !stageStateValid(type))
		return D3DERR_INVALIDCALL;
	m_backend->setTextureStageState(stage, rb::TextureStageState(type), value);
	return D3D_OK;
}

HRESULT Device8::ValidateDevice(DWORD *numPasses)
{
	// The backend emulates every operation and argument (rb::Caps): one pass.
	if (!numPasses)
		return D3DERR_INVALIDCALL;
	*numPasses = 1;
	return D3D_OK;
}

HRESULT Device8::GetInfo(DWORD, void *, DWORD)
{
	return S_FALSE;	// D3D8: an information query the device does not support
}

HRESULT Device8::SetPaletteEntries(UINT paletteNumber, CONST PALETTEENTRY *entries)
{
	if (!entries || paletteNumber > 0xffff)
		return D3DERR_INVALIDCALL;
	try
	{
		std::copy(entries, entries + 256, m_palettes[paletteNumber].begin());
	}
	catch (const std::bad_alloc &)
	{
		return E_OUTOFMEMORY;
	}
	return D3D_OK;
}

HRESULT Device8::GetPaletteEntries(UINT paletteNumber, PALETTEENTRY *entries)
{
	const auto it = m_palettes.find(paletteNumber);
	if (!entries || it == m_palettes.end())
		return D3DERR_INVALIDCALL;
	std::copy(it->second.begin(), it->second.end(), entries);
	return D3D_OK;
}

HRESULT Device8::SetCurrentTexturePalette(UINT paletteNumber)
{
	if (m_palettes.find(paletteNumber) == m_palettes.end())
		return D3DERR_INVALIDCALL;
	m_currentPalette = paletteNumber;
	return D3D_OK;
}

HRESULT Device8::GetCurrentTexturePalette(UINT *paletteNumber)
{
	if (!paletteNumber)
		return D3DERR_INVALIDCALL;
	*paletteNumber = m_currentPalette;
	return D3D_OK;
}

// --- Drawing --------------------------------------------------------------------------
//
// The runtime's checks (Validation.h's, shared with the backend) decide the
// return code: an invalid draw is D3DERR_INVALIDCALL and is not forwarded. An
// indexed draw's indices are not read here (the shim takes no read locks: a
// GPU backend's buffers may be write-only); the backend checks each indexed
// vertex itself, as hardware vertex processing would after D3D8's range check.

HRESULT Device8::DrawPrimitive(D3DPRIMITIVETYPE type, UINT startVertex, UINT primitiveCount)
{
	if (!rb::validate::primitiveTypeValid(type))
		return D3DERR_INVALIDCALL;
	if (!rb::isVertexShaderCode(m_vertexShader))
	{
		const rb::validate::DrawVerdict v = rb::validate::drawCommon(type, primitiveCount, m_vertexShader, caps());
		if (v == rb::validate::DRAW_INVALID)
			return D3DERR_INVALIDCALL;
		if (v == rb::validate::DRAW_EMPTY)
			return D3D_OK;
		uint64_t offset = 0, size = 0;
		if (!m_stream || !rb::validate::vertexRange(m_vertexShader, m_strides[0], caps(), startVertex,
							 rb::primitiveVertexCount(rb::PrimitiveType(type), primitiveCount), m_stream->desc().size, offset, size))
			return D3DERR_INVALIDCALL;
	}
	m_backend->drawPrimitive(rb::PrimitiveType(type), startVertex, primitiveCount);
	return D3D_OK;
}

HRESULT Device8::DrawIndexedPrimitive(D3DPRIMITIVETYPE type, UINT minIndex, UINT numVertices, UINT startIndex,
	UINT primitiveCount)
{
	if (!rb::validate::primitiveTypeValid(type))
		return D3DERR_INVALIDCALL;
	if (!rb::isVertexShaderCode(m_vertexShader))
	{
		const rb::validate::DrawVerdict v = rb::validate::drawCommon(type, primitiveCount, m_vertexShader, caps());
		if (v == rb::validate::DRAW_INVALID)
			return D3DERR_INVALIDCALL;
		if (v == rb::validate::DRAW_EMPTY)
			return D3D_OK;
		if (!m_stream || !m_indices || numVertices == 0)
			return D3DERR_INVALIDCALL;
		uint64_t offset = 0, size = 0;
		if (!rb::validate::vertexRange(m_vertexShader, m_strides[0], caps(), uint64_t(m_baseVertex) + minIndex, numVertices,
				m_stream->desc().size, offset, size))
			return D3DERR_INVALIDCALL;
		if (!rb::validate::indexRange(startIndex, rb::primitiveVertexCount(rb::PrimitiveType(type), primitiveCount),
				rb::validate::indexSize(m_indices->desc().kind), m_indices->desc().size))
			return D3DERR_INVALIDCALL;
	}
	m_backend->drawIndexedPrimitive(rb::PrimitiveType(type), minIndex, numVertices, startIndex, primitiveCount);
	return D3D_OK;
}

HRESULT Device8::DrawPrimitiveUP(D3DPRIMITIVETYPE type, UINT primitiveCount, CONST void *vertexData, UINT vertexStride)
{
	if (!vertexData || !rb::validate::primitiveTypeValid(type))
		return D3DERR_INVALIDCALL;
	if (!rb::isVertexShaderCode(m_vertexShader))
	{
		const rb::validate::DrawVerdict v = rb::validate::drawCommon(type, primitiveCount, m_vertexShader, caps());
		if (v == rb::validate::DRAW_INVALID)
			return D3DERR_INVALIDCALL;
		uint64_t size = 0;
		if (v == rb::validate::DRAW_OK
			&& !rb::validate::userPointerBytes(m_vertexShader, vertexStride, caps(),
				rb::primitiveVertexCount(rb::PrimitiveType(type), primitiveCount), size))
			return D3DERR_INVALIDCALL;
	}
	m_backend->drawPrimitiveUP(rb::PrimitiveType(type), primitiveCount, vertexData, vertexStride);
	// D3D8: stream 0 is unbound afterwards, its stride 0.
	m_strides[0] = 0;
	if (VertexBuffer8 *vb = m_stream)
	{
		m_stream = nullptr;
		vb->unbind();
	}
	return D3D_OK;
}

HRESULT Device8::DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE, UINT, UINT, UINT, CONST void *, D3DFORMAT, CONST void *, UINT)
{
	return D3DERR_INVALIDCALL;	// not provided (rb::Device has no indexed user-pointer draw; the engine calls none)
}

HRESULT Device8::ProcessVertices(UINT, UINT, UINT, IDirect3DVertexBuffer8 *, DWORD)
{
	return D3DERR_INVALIDCALL;	// not provided (only under PRE_TRANSFORM_VERTEX, which no build defines)
}

// --- Shaders -----------------------------------------------------------------------------
//
// D3D8 takes token arrays without lengths and reads to their END tokens: the
// shim measures them the same way (Validation.h's parse, at most
// MAX_SHADER_TOKENS) and hands rb::Device the lengths. That one measurement
// trusts the caller as D3D8 does; no backend reads past the lengths.

HRESULT Device8::CreateVertexShader(CONST DWORD *declaration, CONST DWORD *function, DWORD *handle, DWORD)
{
	if (!handle || !declaration)
		return D3DERR_INVALIDCALL;
	uint32_t declTokens = 0, fnTokens = 0;
	if (!rb::validate::declarationTokens(declaration, rb::MAX_SHADER_TOKENS, declTokens))
		return D3DERR_INVALIDCALL;
	// A null function (fixed-function processing of a declared layout) is
	// not supported by rb::Device.
	if (!function || !rb::validate::functionTokens(function, rb::MAX_SHADER_TOKENS, false, fnTokens))
		return D3DERR_INVALIDCALL;
	return guarded([&]() -> HRESULT {
		// The copies first (they may fail with nothing created), then the
		// backend's shader, then the table's entry (a failure destroys it).
		VertexShader v;
		v.declaration.assign(declaration, declaration + declTokens);
		v.function.assign(function, function + fnTokens);
		// The arrays passed the backend's own parse (Validation.h): a refusal
		// now is its memory (Device.h: an invalid array or the budget).
		v.handle = m_backend->createVertexShader(declaration, declTokens, function, fnTokens);
		if (!v.handle.valid())
			return outOfMemory();
		const DWORD code = rb::vertexShaderCode(v.handle);
		const rb::ShaderHandle h = v.handle;
		const HRESULT hr = guarded([&]() -> HRESULT {
			m_vertexShaders.emplace(code, std::move(v));
			return D3D_OK;
		});
		if (FAILED(hr))
		{
			m_backend->destroyShader(h);
			return hr;
		}
		*handle = code;
		return D3D_OK;
	});
}

HRESULT Device8::SetVertexShader(DWORD handle)
{
	if (rb::isVertexShaderCode(handle))
	{
		if (m_vertexShaders.find(handle) == m_vertexShaders.end())
			return D3DERR_INVALIDCALL;
	}
	rb::setVertexShaderCode(*m_backend, handle);
	m_vertexShader = handle;
	return D3D_OK;
}

HRESULT Device8::GetVertexShader(DWORD *handle)
{
	if (!handle)
		return D3DERR_INVALIDCALL;
	*handle = m_vertexShader;
	return D3D_OK;
}

HRESULT Device8::DeleteVertexShader(DWORD handle)
{
	const auto it = m_vertexShaders.find(handle);
	if (it == m_vertexShaders.end())
		return D3DERR_INVALIDCALL;
	m_backend->destroyShader(it->second.handle);	// unbinds it
	m_vertexShaders.erase(it);
	if (m_vertexShader == handle)
		m_vertexShader = 0;
	return D3D_OK;
}

HRESULT Device8::SetVertexShaderConstant(DWORD reg, CONST void *data, DWORD count)
{
	if (!data || reg > rb::MAX_VERTEX_SHADER_CONSTANTS || count > rb::MAX_VERTEX_SHADER_CONSTANTS - reg)
		return D3DERR_INVALIDCALL;
	std::memcpy(m_vsConstants[reg], data, size_t(count) * 16);
	m_backend->setVertexShaderConstants(reg, static_cast<const float *>(data), count);
	return D3D_OK;
}

HRESULT Device8::GetVertexShaderConstant(DWORD reg, void *data, DWORD count)
{
	if (!data || reg > rb::MAX_VERTEX_SHADER_CONSTANTS || count > rb::MAX_VERTEX_SHADER_CONSTANTS - reg)
		return D3DERR_INVALIDCALL;
	std::memcpy(data, m_vsConstants[reg], size_t(count) * 16);
	return D3D_OK;
}

HRESULT Device8::GetVertexShaderDeclaration(DWORD handle, void *data, DWORD *sizeOfData)
{
	const auto it = m_vertexShaders.find(handle);
	if (it == m_vertexShaders.end())
		return D3DERR_INVALIDCALL;
	return copyOut(it->second.declaration, data, sizeOfData);
}

HRESULT Device8::GetVertexShaderFunction(DWORD handle, void *data, DWORD *sizeOfData)
{
	const auto it = m_vertexShaders.find(handle);
	if (it == m_vertexShaders.end())
		return D3DERR_INVALIDCALL;
	return copyOut(it->second.function, data, sizeOfData);
}

HRESULT Device8::CreatePixelShader(CONST DWORD *function, DWORD *handle)
{
	uint32_t tokens = 0;
	if (!handle || !function || !rb::validate::functionTokens(function, rb::MAX_SHADER_TOKENS, true, tokens))
		return D3DERR_INVALIDCALL;
	return guarded([&]() -> HRESULT {
		PixelShader p;
		p.function.assign(function, function + tokens);
		p.handle = m_backend->createPixelShader(function, tokens);
		if (!p.handle.valid())
			return outOfMemory();	// the array passed the backend's parse: its memory
		const rb::ShaderHandle h = p.handle;
		const HRESULT hr = guarded([&]() -> HRESULT {
			m_pixelShaders.emplace(h.id, std::move(p));
			return D3D_OK;
		});
		if (FAILED(hr))
		{
			m_backend->destroyShader(h);
			return hr;
		}
		*handle = h.id;
		return D3D_OK;
	});
}

HRESULT Device8::SetPixelShader(DWORD handle)
{
	if (handle && m_pixelShaders.find(handle) == m_pixelShaders.end())
		return D3DERR_INVALIDCALL;
	m_backend->setPixelShader(rb::ShaderHandle{ handle });
	m_pixelShader = handle;
	return D3D_OK;
}

HRESULT Device8::GetPixelShader(DWORD *handle)
{
	if (!handle)
		return D3DERR_INVALIDCALL;
	*handle = m_pixelShader;
	return D3D_OK;
}

HRESULT Device8::DeletePixelShader(DWORD handle)
{
	const auto it = m_pixelShaders.find(handle);
	if (it == m_pixelShaders.end())
		return D3DERR_INVALIDCALL;
	m_backend->destroyShader(it->second.handle);
	m_pixelShaders.erase(it);
	if (m_pixelShader == handle)
		m_pixelShader = 0;
	return D3D_OK;
}

HRESULT Device8::SetPixelShaderConstant(DWORD reg, CONST void *data, DWORD count)
{
	if (!data || reg > rb::MAX_PIXEL_SHADER_CONSTANTS || count > rb::MAX_PIXEL_SHADER_CONSTANTS - reg)
		return D3DERR_INVALIDCALL;
	std::memcpy(m_psConstants[reg], data, size_t(count) * 16);
	m_backend->setPixelShaderConstants(reg, static_cast<const float *>(data), count);
	return D3D_OK;
}

HRESULT Device8::GetPixelShaderConstant(DWORD reg, void *data, DWORD count)
{
	if (!data || reg > rb::MAX_PIXEL_SHADER_CONSTANTS || count > rb::MAX_PIXEL_SHADER_CONSTANTS - reg)
		return D3DERR_INVALIDCALL;
	std::memcpy(data, m_psConstants[reg], size_t(count) * 16);
	return D3D_OK;
}

HRESULT Device8::GetPixelShaderFunction(DWORD handle, void *data, DWORD *sizeOfData)
{
	const auto it = m_pixelShaders.find(handle);
	if (it == m_pixelShaders.end())
		return D3DERR_INVALIDCALL;
	return copyOut(it->second.function, data, sizeOfData);
}

// --- Streams ------------------------------------------------------------------------------

HRESULT Device8::SetStreamSource(UINT streamNumber, IDirect3DVertexBuffer8 *streamData, UINT stride)
{
	// D3D8 has 16 streams (Wine's d3d8 bounds the index by its state's 16).
	// A null buffer is accepted on each (DX8Wrapper unbinds stream 1 on every
	// vertex buffer change, and its debug DX8CALL asserts on a failure); a
	// buffer only on the streams the backend has. Unbinding keeps the stride
	// GetStreamSource reports (Wine's test_set_stream_source, run on Windows).
	if (streamNumber >= MAX_D3D8_STREAMS)
		return D3DERR_INVALIDCALL;
	VertexBuffer8 *vb = vertexBufferOf(streamData);
	if (streamData && !vb)
		return D3DERR_INVALIDCALL;
	const UINT backendStreams = std::min<UINT>(caps().maxStreams, rb::MAX_STREAMS);
	if (streamNumber >= backendStreams)
	{
		if (vb)
			return D3DERR_INVALIDCALL;	// a stream the backend does not have
		return D3D_OK;					// nothing bound there: nothing to tell the backend
	}
	if (vb)
		vb->bind();
	VertexBuffer8 *old = m_stream;
	m_stream = vb;
	if (vb)
		m_strides[streamNumber] = stride;
	m_backend->setStreamSource(streamNumber, vb ? vb->handle() : rb::BufferHandle{ 0 }, vb ? stride : 0);
	if (old)
		old->unbind();
	return D3D_OK;
}

HRESULT Device8::GetStreamSource(UINT streamNumber, IDirect3DVertexBuffer8 **streamData, UINT *stride)
{
	if (!streamData || !stride || streamNumber >= MAX_D3D8_STREAMS)
		return D3DERR_INVALIDCALL;
	VertexBuffer8 *vb = streamNumber == 0 ? m_stream : nullptr;
	*streamData = vb;
	*stride = m_strides[streamNumber];
	if (vb)
		vb->AddRef();
	return D3D_OK;
}

HRESULT Device8::SetIndices(IDirect3DIndexBuffer8 *indexData, UINT baseVertexIndex)
{
	IndexBuffer8 *ib = indexBufferOf(indexData);
	if (indexData && !ib)
		return D3DERR_INVALIDCALL;
	if (ib)
		ib->bind();
	IndexBuffer8 *old = m_indices;
	m_indices = ib;
	m_baseVertex = baseVertexIndex;
	m_backend->setIndices(ib ? ib->handle() : rb::BufferHandle{ 0 }, baseVertexIndex);
	if (old)
		old->unbind();
	return D3D_OK;
}

HRESULT Device8::GetIndices(IDirect3DIndexBuffer8 **indexData, UINT *baseVertexIndex)
{
	if (!indexData || !baseVertexIndex)
		return D3DERR_INVALIDCALL;
	*indexData = m_indices;
	*baseVertexIndex = m_baseVertex;
	if (m_indices)
		m_indices->AddRef();
	return D3D_OK;
}

// Patches are not provided (caps: no N-patches or RT-patches).
HRESULT Device8::DrawRectPatch(UINT, CONST float *, CONST D3DRECTPATCH_INFO *) { return D3DERR_INVALIDCALL; }
HRESULT Device8::DrawTriPatch(UINT, CONST float *, CONST D3DTRIPATCH_INFO *) { return D3DERR_INVALIDCALL; }
HRESULT Device8::DeletePatch(UINT) { return D3DERR_INVALIDCALL; }

} // namespace d3d8shim
