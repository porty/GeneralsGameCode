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

// The shim's COM objects (internal): IDirect3D8, IDirect3DDevice8 and the
// resources, as thin adapters over rb::Device.
//
// Reference counts, as D3D8 (and Wine's d3d8 where the documentation is
// silent):
// - Every object is created with one reference; AddRef and Release return
//   the new count; the last Release destroys it.
// - A resource holds a reference on its device while the application holds
//   one on the resource, and the device one on its IDirect3D8: releasing the
//   device while resources live leaves it alive until they go.
// - The surfaces of a texture (GetSurfaceLevel, GetCubeMapSurface) and the
//   volumes of a volume texture are its parts: their AddRef / Release are the
//   texture's (Wine forwards them to the container).
// - What the device binds (SetTexture, SetStreamSource, SetIndices, an
//   explicit render target or depth surface) it keeps alive until unbound,
//   with a binding reference of its own that is internal: it never shows in
//   the count AddRef / Release return, which is the application's references
//   only (Wine's d3d8 test_refcount, run on Windows: SetTexture,
//   SetStreamSource and SetIndices leave the count unchanged, and the Release
//   of a buffer only the device binds returns 0). A bound resource released
//   to 0 by the application is destroyed when unbound (DX8Wrapper unbinds
//   "to release the reference count on last rendered vertex buffer"). Binding
//   references do not keep the device alive, so a device released by the
//   application with resources still bound is destroyed and releases them.
// - The implicit surfaces (the back buffer, the automatic depth-stencil
//   surface) belong to the device: Get* returns them with a reference, the
//   last Release leaves them in place.

#pragma once

#include "D3D8Shim/Shim.h"
#include "d3d8.h"

#include <atomic>
#include <initializer_list>
#include <cstring>
#include <memory>
#include <new>
#include <stdexcept>
#include <vector>

namespace d3d8shim
{

/// The API boundary of every D3D8 and D3DX entry point that may allocate:
/// runs BODY and turns an exception (an allocation that failed, a length a
/// container refuses) into an HRESULT, so none leaves the API. BODY owns what
/// it creates until it hands it out (RAII, or a catch that destroys it), so
/// a failure leaves no reference, count or backend resource behind.
template <typename F> HRESULT guarded(F &&body)
{
	try
	{
		return body();
	}
	catch (const std::bad_alloc &)
	{
		return E_OUTOFMEMORY;
	}
	catch (const std::length_error &)
	{
		return E_OUTOFMEMORY;
	}
	catch (const std::exception &)
	{
		return D3DERR_INVALIDCALL;
	}
}

class Device8;

/// SetPrivateData's store (per resource, per GUID).
class PrivateData
{
public:
	~PrivateData() { clear(); }
	HRESULT set(REFGUID guid, CONST void *data, DWORD size, DWORD flags);
	HRESULT get(REFGUID guid, void *data, DWORD *size) const;
	HRESULT free(REFGUID guid);
	void clear();

private:
	/// Takes the tag's entry out of the store and returns its object (to be
	/// released by the caller, after the store is consistent again).
	IUnknown *take(REFGUID guid, bool *found = nullptr);

	struct Entry
	{
		GUID guid;
		std::vector<BYTE> bytes;
		IUnknown *object;	// D3DSPD_IUNKNOWN: held with a reference
	};
	std::vector<Entry> m_entries;
};

/// The counts and the device link every resource has.
class ResourceCore
{
public:
	/// Registers with DEVICE (its reference, the default-pool count) unless
	/// IMPLICIT; a derived constructor that throws afterwards leaves the
	/// object holding its initial reference, which the destructor gives back.
	ResourceCore(Device8 *device, D3DPOOL pool, DWORD usage, bool implicit);
	virtual ~ResourceCore();

	ULONG addRefCore();
	ULONG releaseCore();
	/// The device binds / unbinds the resource (a reference that does not
	/// keep the device alive).
	void bind();
	void unbind();
	/// The application's references (the count AddRef / Release return).
	ULONG references() const { return m_external; }

	Device8 *device() const { return m_device; }
	D3DPOOL pool() const { return m_pool; }
	DWORD usage() const { return m_usage; }
	bool implicit() const { return m_implicit; }
	DWORD setPriority(DWORD p);
	DWORD priority() const { return m_priority; }
	PrivateData &privateData() { return m_private; }

protected:
	/// Called when the last reference goes (never for implicit resources).
	virtual void destroy() = 0;

private:
	void lastReferenceGone();

	Device8 *m_device;
	D3DPOOL m_pool;
	DWORD m_usage;
	bool m_implicit;
	std::atomic<ULONG> m_external;
	ULONG m_binds = 0;
	DWORD m_priority = 0;
	PrivateData m_private;
};

class Surface8;
class Volume8;

/// An rb texture in D3D8 terms: its description, its levels' locks. Shared
/// by the textures and the standalone surfaces (a one-level texture).
class TextureStorage
{
public:
	/// OWNSHANDLE false for the device's implicit buffers (the backend's own:
	/// never destroyed through the storage).
	TextureStorage(Device8 *device, rb::TextureHandle handle, const rb::TextureDesc &desc, D3DFORMAT format,
		D3DPOOL pool, DWORD usage, bool lockable, bool ownsHandle = true);
	~TextureStorage();	// destroys the rb texture it owns

	rb::TextureHandle handle() const { return m_handle; }
	const rb::TextureDesc &desc() const { return m_desc; }
	D3DFORMAT format() const { return m_format; }
	D3DPOOL pool() const { return m_pool; }
	DWORD usage() const { return m_usage; }
	DWORD levelCount() const { return m_levels; }
	UINT faces() const { return m_desc.type == rb::TextureType::Cube ? 6 : 1; }
	bool isDepth() const { return (m_desc.usage & rb::USAGE_DEPTHSTENCIL) != 0; }
	/// Width, height, depth of LEVEL (D3D8: halved, at least 1).
	rb::Box extent(UINT level) const;
	HRESULT surfaceDesc(UINT level, D3DRESOURCETYPE type, D3DSURFACE_DESC *out) const;
	HRESULT volumeDesc(UINT level, D3DVOLUME_DESC *out) const;
	/// LockRect / LockBox of LEVEL of FACE (RECT for 2D, BOX for volumes, null
	/// for the whole level) and the unlock (Source/Resources8.cpp: D3D8's rules).
	HRESULT lock(UINT face, UINT level, const RECT *rect, const D3DBOX *box, DWORD flags, rb::LockedBox &out);
	HRESULT unlock(UINT face, UINT level);
	/// Whether any level of any face is locked.
	bool anyLocked() const;
	/// After a Reset the implicit buffers are new rb textures (the back
	/// buffer lockable as the new D3DPRESENTFLAG_LOCKABLE_BACKBUFFER says).
	/// Allocates nothing for a one-level 2D texture (the constructor reserved
	/// its lock flag), so a Reset cannot fail halfway through it.
	void replace(rb::TextureHandle handle, const rb::TextureDesc &desc, D3DFORMAT format);
	void setLockable(bool lockable) { m_lockable = lockable; }
	/// Whether LockRect validates its rectangle: D3D8 does for surfaces and
	/// cube faces, not for 2D texture levels (Resources8.cpp).
	bool validatesRects() const { return m_validateRects; }
	void setValidatesRects(bool v) { m_validateRects = v; }

private:
	Device8 *m_device;
	rb::TextureHandle m_handle;
	rb::TextureDesc m_desc;
	D3DFORMAT m_format;
	D3DPOOL m_pool;
	DWORD m_usage;
	DWORD m_levels;
	bool m_lockable;
	bool m_ownsHandle;
	bool m_validateRects = true;
	std::vector<bool> m_locked;	// face * levels + level
};

/// What 2D, cube and volume textures share: the storage, the LOD, the parts
/// handed out.
class TextureCore : public ResourceCore, public TextureStorage
{
public:
	TextureCore(Device8 *device, rb::TextureHandle handle, const rb::TextureDesc &desc, D3DFORMAT format, D3DPOOL pool,
		DWORD usage);
	~TextureCore() override;

	using TextureStorage::pool;
	using TextureStorage::usage;
	DWORD lod() const { return m_lod; }
	DWORD setLod(DWORD lod);
	/// The part (surface or volume) at FACE, LEVEL, created on first use.
	Surface8 *surface(UINT face, UINT level);
	Volume8 *volume(UINT level);
	virtual IDirect3DBaseTexture8 *baseTexture() = 0;

protected:
	void destroy() override { delete this; }

private:
	DWORD m_lod = 0;
	std::vector<std::unique_ptr<Surface8>> m_surfaces;	// face * levels + level
	std::vector<std::unique_ptr<Volume8>> m_volumes;
};

class Texture8 final : public IDirect3DTexture8, public TextureCore
{
public:
	using TextureCore::TextureCore;
	HRESULT QueryInterface(REFIID riid, void **object) override;
	ULONG AddRef() override { return addRefCore(); }
	ULONG Release() override { return releaseCore(); }
	HRESULT GetDevice(IDirect3DDevice8 **device) override;
	HRESULT SetPrivateData(REFGUID g, CONST void *d, DWORD s, DWORD f) override { return privateData().set(g, d, s, f); }
	HRESULT GetPrivateData(REFGUID g, void *d, DWORD *s) override { return privateData().get(g, d, s); }
	HRESULT FreePrivateData(REFGUID g) override { return privateData().free(g); }
	DWORD SetPriority(DWORD p) override { return setPriority(p); }
	DWORD GetPriority() override { return priority(); }
	void PreLoad() override {}
	D3DRESOURCETYPE GetType() override { return D3DRTYPE_TEXTURE; }
	DWORD SetLOD(DWORD lod) override { return setLod(lod); }
	DWORD GetLOD() override { return lod(); }
	DWORD GetLevelCount() override { return levelCount(); }
	HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc) override { return surfaceDesc(level, D3DRTYPE_SURFACE, desc); }
	HRESULT GetSurfaceLevel(UINT level, IDirect3DSurface8 **surface) override;
	HRESULT LockRect(UINT level, D3DLOCKED_RECT *locked, CONST RECT *rect, DWORD flags) override;
	HRESULT UnlockRect(UINT level) override { return unlock(0, level); }
	HRESULT AddDirtyRect(CONST RECT *) override { return D3D_OK; }
	IDirect3DBaseTexture8 *baseTexture() override { return this; }
};

class CubeTexture8 final : public IDirect3DCubeTexture8, public TextureCore
{
public:
	using TextureCore::TextureCore;
	HRESULT QueryInterface(REFIID riid, void **object) override;
	ULONG AddRef() override { return addRefCore(); }
	ULONG Release() override { return releaseCore(); }
	HRESULT GetDevice(IDirect3DDevice8 **device) override;
	HRESULT SetPrivateData(REFGUID g, CONST void *d, DWORD s, DWORD f) override { return privateData().set(g, d, s, f); }
	HRESULT GetPrivateData(REFGUID g, void *d, DWORD *s) override { return privateData().get(g, d, s); }
	HRESULT FreePrivateData(REFGUID g) override { return privateData().free(g); }
	DWORD SetPriority(DWORD p) override { return setPriority(p); }
	DWORD GetPriority() override { return priority(); }
	void PreLoad() override {}
	D3DRESOURCETYPE GetType() override { return D3DRTYPE_CUBETEXTURE; }
	DWORD SetLOD(DWORD lod) override { return setLod(lod); }
	DWORD GetLOD() override { return lod(); }
	DWORD GetLevelCount() override { return levelCount(); }
	HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc) override { return surfaceDesc(level, D3DRTYPE_SURFACE, desc); }
	HRESULT GetCubeMapSurface(D3DCUBEMAP_FACES face, UINT level, IDirect3DSurface8 **surface) override;
	HRESULT LockRect(D3DCUBEMAP_FACES face, UINT level, D3DLOCKED_RECT *locked, CONST RECT *rect, DWORD flags) override;
	HRESULT UnlockRect(D3DCUBEMAP_FACES face, UINT level) override;
	HRESULT AddDirtyRect(D3DCUBEMAP_FACES, CONST RECT *) override { return D3D_OK; }
	IDirect3DBaseTexture8 *baseTexture() override { return this; }
};

class VolumeTexture8 final : public IDirect3DVolumeTexture8, public TextureCore
{
public:
	using TextureCore::TextureCore;
	HRESULT QueryInterface(REFIID riid, void **object) override;
	ULONG AddRef() override { return addRefCore(); }
	ULONG Release() override { return releaseCore(); }
	HRESULT GetDevice(IDirect3DDevice8 **device) override;
	HRESULT SetPrivateData(REFGUID g, CONST void *d, DWORD s, DWORD f) override { return privateData().set(g, d, s, f); }
	HRESULT GetPrivateData(REFGUID g, void *d, DWORD *s) override { return privateData().get(g, d, s); }
	HRESULT FreePrivateData(REFGUID g) override { return privateData().free(g); }
	DWORD SetPriority(DWORD p) override { return setPriority(p); }
	DWORD GetPriority() override { return priority(); }
	void PreLoad() override {}
	D3DRESOURCETYPE GetType() override { return D3DRTYPE_VOLUMETEXTURE; }
	DWORD SetLOD(DWORD lod) override { return setLod(lod); }
	DWORD GetLOD() override { return lod(); }
	DWORD GetLevelCount() override { return levelCount(); }
	HRESULT GetLevelDesc(UINT level, D3DVOLUME_DESC *desc) override { return volumeDesc(level, desc); }
	HRESULT GetVolumeLevel(UINT level, IDirect3DVolume8 **volume) override;
	HRESULT LockBox(UINT level, D3DLOCKED_BOX *locked, CONST D3DBOX *box, DWORD flags) override;
	HRESULT UnlockBox(UINT level) override { return unlock(0, level); }
	HRESULT AddDirtyBox(CONST D3DBOX *) override { return D3D_OK; }
	IDirect3DBaseTexture8 *baseTexture() override { return this; }
};

/// A surface: a level of a texture's face (a part: its references are the
/// container's), or a standalone one (an image surface, a render target, a
/// depth-stencil surface: storage of its own), or the device's implicit back
/// buffer or depth-stencil surface (standalone storage the device owns).
class Surface8 final : public IDirect3DSurface8, public ResourceCore
{
public:
	/// A part of CONTAINER.
	Surface8(TextureCore *container, UINT face, UINT level);
	/// A standalone (IMPLICIT false) or implicit surface over OWN; FORWARD (an
	/// additional swap chain owning its back buffer) takes its references.
	Surface8(Device8 *device, std::unique_ptr<TextureStorage> own, bool implicit, ResourceCore *forward = nullptr);
	~Surface8() override;

	HRESULT QueryInterface(REFIID riid, void **object) override;
	ULONG AddRef() override;
	ULONG Release() override;
	HRESULT GetDevice(IDirect3DDevice8 **device) override;
	HRESULT SetPrivateData(REFGUID g, CONST void *d, DWORD s, DWORD f) override { return privateData().set(g, d, s, f); }
	HRESULT GetPrivateData(REFGUID g, void *d, DWORD *s) override { return privateData().get(g, d, s); }
	HRESULT FreePrivateData(REFGUID g) override { return privateData().free(g); }
	HRESULT GetContainer(REFIID riid, void **container) override;
	HRESULT GetDesc(D3DSURFACE_DESC *desc) override;
	HRESULT LockRect(D3DLOCKED_RECT *locked, CONST RECT *rect, DWORD flags) override;
	HRESULT UnlockRect() override;

	/// The storage this surface is a level of.
	TextureStorage &storage() const { return *m_storage; }
	TextureCore *container() const { return m_container; }
	UINT face() const { return m_face; }
	UINT level() const { return m_level; }
	bool isDepth() const { return m_storage->isDepth(); }
	/// Binding references (SetRenderTarget): the container's for a part,
	/// none for implicit surfaces (the device owns them).
	void bindSurface();
	void unbindSurface();

protected:
	void destroy() override { delete this; }

private:
	TextureCore *m_container = nullptr;
	ResourceCore *m_forward = nullptr;	// the container, or a swap chain
	TextureStorage *m_storage;
	UINT m_face = 0, m_level = 0;
	std::unique_ptr<TextureStorage> m_own;
};

class Volume8 final : public IDirect3DVolume8
{
public:
	Volume8(TextureCore *container, UINT level) : m_texture(container), m_level(level) {}
	HRESULT QueryInterface(REFIID riid, void **object) override;
	ULONG AddRef() override { return m_texture->addRefCore(); }
	ULONG Release() override { return m_texture->releaseCore(); }
	HRESULT GetDevice(IDirect3DDevice8 **device) override;
	HRESULT SetPrivateData(REFGUID g, CONST void *d, DWORD s, DWORD f) override { return m_private.set(g, d, s, f); }
	HRESULT GetPrivateData(REFGUID g, void *d, DWORD *s) override { return m_private.get(g, d, s); }
	HRESULT FreePrivateData(REFGUID g) override { return m_private.free(g); }
	HRESULT GetContainer(REFIID riid, void **container) override;
	HRESULT GetDesc(D3DVOLUME_DESC *desc) override { return m_texture->volumeDesc(m_level, desc); }
	HRESULT LockBox(D3DLOCKED_BOX *locked, CONST D3DBOX *box, DWORD flags) override;
	HRESULT UnlockBox() override { return m_texture->unlock(0, m_level); }

private:
	TextureCore *m_texture;
	UINT m_level;
	PrivateData m_private;
};

/// Vertex and index buffers: an rb buffer.
class BufferCore : public ResourceCore
{
public:
	BufferCore(Device8 *device, rb::BufferHandle handle, const rb::BufferDesc &desc, D3DPOOL pool, DWORD usage);
	rb::BufferHandle handle() const { return m_handle; }
	const rb::BufferDesc &desc() const { return m_desc; }
	HRESULT lock(UINT offset, UINT size, BYTE **data, DWORD flags);
	HRESULT unlock();

	~BufferCore() override;

protected:
	void destroy() override { delete this; }

private:
	rb::BufferHandle m_handle;
	rb::BufferDesc m_desc;
	uint32_t m_lockDepth = 0;
};

class VertexBuffer8 final : public IDirect3DVertexBuffer8, public BufferCore
{
public:
	using BufferCore::BufferCore;
	HRESULT QueryInterface(REFIID riid, void **object) override;
	ULONG AddRef() override { return addRefCore(); }
	ULONG Release() override { return releaseCore(); }
	HRESULT GetDevice(IDirect3DDevice8 **device) override;
	HRESULT SetPrivateData(REFGUID g, CONST void *d, DWORD s, DWORD f) override { return privateData().set(g, d, s, f); }
	HRESULT GetPrivateData(REFGUID g, void *d, DWORD *s) override { return privateData().get(g, d, s); }
	HRESULT FreePrivateData(REFGUID g) override { return privateData().free(g); }
	DWORD SetPriority(DWORD p) override { return setPriority(p); }
	DWORD GetPriority() override { return priority(); }
	void PreLoad() override {}
	D3DRESOURCETYPE GetType() override { return D3DRTYPE_VERTEXBUFFER; }
	HRESULT Lock(UINT offset, UINT size, BYTE **data, DWORD flags) override { return lock(offset, size, data, flags); }
	HRESULT Unlock() override { return unlock(); }
	HRESULT GetDesc(D3DVERTEXBUFFER_DESC *desc) override;
};

class IndexBuffer8 final : public IDirect3DIndexBuffer8, public BufferCore
{
public:
	using BufferCore::BufferCore;
	HRESULT QueryInterface(REFIID riid, void **object) override;
	ULONG AddRef() override { return addRefCore(); }
	ULONG Release() override { return releaseCore(); }
	HRESULT GetDevice(IDirect3DDevice8 **device) override;
	HRESULT SetPrivateData(REFGUID g, CONST void *d, DWORD s, DWORD f) override { return privateData().set(g, d, s, f); }
	HRESULT GetPrivateData(REFGUID g, void *d, DWORD *s) override { return privateData().get(g, d, s); }
	HRESULT FreePrivateData(REFGUID g) override { return privateData().free(g); }
	DWORD SetPriority(DWORD p) override { return setPriority(p); }
	DWORD GetPriority() override { return priority(); }
	void PreLoad() override {}
	D3DRESOURCETYPE GetType() override { return D3DRTYPE_INDEXBUFFER; }
	HRESULT Lock(UINT offset, UINT size, BYTE **data, DWORD flags) override { return lock(offset, size, data, flags); }
	HRESULT Unlock() override { return unlock(); }
	HRESULT GetDesc(D3DINDEXBUFFER_DESC *desc) override;
};

/// CreateAdditionalSwapChain: a back buffer of its own (an offscreen render
/// target: the software device presents nowhere). Present on it counts a
/// frame of the device's.
class SwapChain8 final : public IDirect3DSwapChain8, public ResourceCore
{
public:
	SwapChain8(Device8 *device, std::unique_ptr<TextureStorage> backBuffer, const D3DPRESENT_PARAMETERS &params);
	~SwapChain8() override;
	HRESULT QueryInterface(REFIID riid, void **object) override;
	ULONG AddRef() override { return addRefCore(); }
	ULONG Release() override { return releaseCore(); }
	HRESULT Present(CONST RECT *, CONST RECT *, HWND, CONST RGNDATA *) override;
	HRESULT GetBackBuffer(UINT index, D3DBACKBUFFER_TYPE type, IDirect3DSurface8 **surface) override;

protected:
	void destroy() override { delete this; }

private:
	Surface8 *m_backBuffer;	// implicit: the swap chain owns it
	D3DPRESENT_PARAMETERS m_params;
};

class Direct3D8 final : public IDirect3D8
{
public:
	explicit Direct3D8(const Config &config, std::unique_ptr<rb::Device> adapter);
	HRESULT QueryInterface(REFIID riid, void **object) override;
	ULONG AddRef() override;
	ULONG Release() override;
	HRESULT RegisterSoftwareDevice(void *initializeFunction) override;
	UINT GetAdapterCount() override { return 1; }
	HRESULT GetAdapterIdentifier(UINT adapter, DWORD flags, D3DADAPTER_IDENTIFIER8 *identifier) override;
	UINT GetAdapterModeCount(UINT adapter) override;
	HRESULT EnumAdapterModes(UINT adapter, UINT mode, D3DDISPLAYMODE *displayMode) override;
	HRESULT GetAdapterDisplayMode(UINT adapter, D3DDISPLAYMODE *displayMode) override;
	HRESULT CheckDeviceType(UINT adapter, D3DDEVTYPE type, D3DFORMAT displayFormat, D3DFORMAT backBufferFormat,
		BOOL windowed) override;
	HRESULT CheckDeviceFormat(UINT adapter, D3DDEVTYPE type, D3DFORMAT adapterFormat, DWORD usage,
		D3DRESOURCETYPE resourceType, D3DFORMAT checkFormat) override;
	HRESULT CheckDeviceMultiSampleType(UINT adapter, D3DDEVTYPE type, D3DFORMAT surfaceFormat, BOOL windowed,
		D3DMULTISAMPLE_TYPE multiSampleType) override;
	HRESULT CheckDepthStencilMatch(UINT adapter, D3DDEVTYPE type, D3DFORMAT adapterFormat, D3DFORMAT renderTargetFormat,
		D3DFORMAT depthStencilFormat) override;
	HRESULT GetDeviceCaps(UINT adapter, D3DDEVTYPE type, D3DCAPS8 *caps) override;
	HMONITOR GetAdapterMonitor(UINT adapter) override;
	HRESULT CreateDevice(UINT adapter, D3DDEVTYPE type, HWND focusWindow, DWORD behaviorFlags,
		D3DPRESENT_PARAMETERS *params, IDirect3DDevice8 **device) override;

	const Config &config() const { return m_config; }
	const rb::Device &adapter() const { return *m_adapter; }
	/// The adapter's modes (Config::modes or the adapter device's; those of a
	/// side beyond the adapter's largest texture left out), setDisplayModes'
	/// since.
	const std::vector<D3DDISPLAYMODE> &modes() const
	{
		syncModes();
		return m_modes;
	}
	/// The current (desktop) mode: Config::currentMode, else modes' first;
	/// false when there is none.
	bool currentMode(D3DDISPLAYMODE &out) const;
	/// Config::presented, if set, with PARAMS (a device made or reset).
	void notifyPresented(const rb::PresentParams &params) const;
	/// Whether FORMAT is a display (adapter) format: a mode has it.
	bool isDisplayFormat(D3DFORMAT format) const;
	/// D3D8's present parameter rules shared by CreateDevice and Reset:
	/// validates PARAMS (filling BackBufferCount 0 as 1 and a windowed
	/// D3DFMT_UNKNOWN back buffer as the display format, as D3D8 does) and
	/// translates them.
	HRESULT checkPresentParams(D3DPRESENT_PARAMETERS &params, rb::PresentParams &out) const;
	std::unique_ptr<rb::Device> createBackend(const rb::PresentParams &params) const;

private:
	~Direct3D8() = default;
	/// m_modes from MODES without the sizes the adapter cannot make.
	void takeModes(const std::vector<D3DDISPLAYMODE> &modes) const;
	/// setDisplayModes' list and current mode, when they changed since.
	void syncModes() const;

	Config m_config;
	std::unique_ptr<rb::Device> m_adapter;
	mutable std::vector<D3DDISPLAYMODE> m_modes;
	mutable D3DDISPLAYMODE m_currentMode = {};
	mutable uint64_t m_modesGeneration = 0;
	bool m_modesFromConfig = false;
	std::atomic<ULONG> m_refs{ 1 };
};

/// One of setTestFailResets' failures taken (true: this Reset fails).
bool takeTestFailedReset();

/// QueryInterface for an object implementing IIDS (and IUnknown).
HRESULT queryInterface(IUnknown *self, REFIID riid, void **object, std::initializer_list<const IID *> iids);


} // namespace d3d8shim
