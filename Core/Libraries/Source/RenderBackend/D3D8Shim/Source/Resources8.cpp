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

// The shim's resources (Objects.h): reference counts, private data, textures,
// surfaces, volumes, buffers and swap chains over rb::Device.
//
// Lock rules, as D3D8 documents them:
// - Textures in D3DPOOL_DEFAULT are not lockable unless D3DUSAGE_DYNAMIC
//   (render targets never); render target surfaces only when created
//   lockable, the back buffer only with D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
//   image surfaces (system memory) always. A refused lock is
//   D3DERR_INVALIDCALL and leaves *LOCKED untouched.
// - A level (a surface) is locked once at a time; UnlockRect / UnlockBox of a
//   level not locked is D3DERR_INVALIDCALL, but D3D_OK for a 2D texture's
//   level (Wine's d3d8 test_lockrect_invalid, run on Windows). The pointer
//   stays valid until the unlock (rb::Device's guarantee: the texture loader
//   fills locked levels on its own thread across frames).
// - Rectangles: surfaces and cube faces refuse an empty, inverted or
//   overhanging one (D3DERR_INVALIDCALL) and a failed LockRect of them zeroes
//   D3DLOCKED_RECT; a 2D texture's level does not validate it and locks at
//   its top left (test_lockrect_invalid), except that the shim refuses one
//   whose span would reach outside the level's memory (D3D8 hands out a
//   pointer there: memory safety first). A failed lock of a 2D texture's
//   level leaves D3DLOCKED_RECT as it was.
// - Depth-stencil surfaces are not locked (D3D8 allows D3DFMT_D16_LOCKABLE;
//   rb::Device has no depth lock): D3DERR_INVALIDCALL.
// - Buffer locks nest (each Unlock ends the innermost; rb::Device allows
//   MAX_BUFFER_LOCKS); an Unlock without a lock is D3DERR_INVALIDCALL (Wine's
//   d3d8 answers D3D_OK; the documentation lists D3DERR_INVALIDCALL).

#include "Device8.h"

#include <new>

namespace d3d8shim
{

// --- PrivateData -----------------------------------------------------------

HRESULT PrivateData::set(REFGUID guid, CONST void *data, DWORD size, DWORD flags)
{
	// D3DSPD_IUNKNOWN: DATA is the IUnknown pointer itself and SIZE the
	// pointer's size (Wine's d3d8 test_private_data, run on Windows). A failed
	// call leaves the tag's old data in place.
	if (flags & D3DSPD_IUNKNOWN)
	{
		if (size != sizeof(IUnknown *) || !data)
			return D3DERR_INVALIDCALL;
	}
	else if (!data && size)
		return D3DERR_INVALIDCALL;
	Entry e;
	e.guid = guid;
	e.object = nullptr;
	try
	{
		if (!(flags & D3DSPD_IUNKNOWN))
			e.bytes.assign(static_cast<const BYTE *>(data), static_cast<const BYTE *>(data) + size);
		m_entries.reserve(m_entries.size() + 1);
	}
	catch (const std::bad_alloc &)
	{
		return E_OUTOFMEMORY;
	}
	if (flags & D3DSPD_IUNKNOWN)
	{
		// The new object's reference first: replacing an object by itself
		// must not release its last reference in between.
		e.object = static_cast<IUnknown *>(const_cast<void *>(data));
		e.object->AddRef();
	}
	// The tag's old entry out of the store, the new one in, and only then
	// the old object released (take()).
	IUnknown *old = take(guid);
	m_entries.push_back(std::move(e));	// room reserved above
	if (old)
		old->Release();	// may destroy this store: nothing of it is touched after
	return D3D_OK;
}

HRESULT PrivateData::get(REFGUID guid, void *data, DWORD *size) const
{
	for (const Entry &e : m_entries)
		if (e.guid == guid)
		{
			if (!size)
				return D3DERR_INVALIDCALL;	// Windows faults here; Wine's tests skip it
			const DWORD needed = e.object ? DWORD(sizeof(IUnknown *)) : DWORD(e.bytes.size());
			if (!data)
			{
				*size = needed;
				return D3D_OK;
			}
			if (*size < needed)
			{
				*size = needed;
				return D3DERR_MOREDATA;
			}
			if (e.object)
			{
				std::memcpy(data, &e.object, sizeof(IUnknown *));
				e.object->AddRef();
			}
			else if (needed)
				std::memcpy(data, e.bytes.data(), needed);
			*size = needed;
			return D3D_OK;
		}
	return D3DERR_NOTFOUND;
}

IUnknown *PrivateData::take(REFGUID guid, bool *found)
{
	for (size_t i = 0; i < m_entries.size(); ++i)
		if (m_entries[i].guid == guid)
		{
			IUnknown *object = m_entries[i].object;
			m_entries.erase(m_entries.begin() + std::ptrdiff_t(i));
			if (found)
				*found = true;
			return object;
		}
	if (found)
		*found = false;
	return nullptr;
}

HRESULT PrivateData::free(REFGUID guid)
{
	// The entry out first, the object released last: its release may destroy
	// the store (an object holding the store's resource: a level surface
	// holding its own texture) or change it (an object whose last release
	// frees another tag), and nothing of the store is touched after it.
	bool found = false;
	IUnknown *object = take(guid, &found);
	if (!found)
		return D3DERR_NOTFOUND;
	if (object)
		object->Release();
	return D3D_OK;
}

void PrivateData::clear()
{
	// The store emptied first (the objects' releases find it empty, whatever
	// they free), then each object released once.
	std::vector<Entry> entries;
	entries.swap(m_entries);
	for (Entry &e : entries)
		if (e.object)
			e.object->Release();
}

// --- ResourceCore -----------------------------------------------------------

ResourceCore::ResourceCore(Device8 *device, D3DPOOL pool, DWORD usage, bool implicit)
	: m_device(device), m_pool(pool), m_usage(usage), m_implicit(implicit), m_external(implicit ? 0 : 1)
{
	if (!implicit)
	{
		device->addResourceReference();
		if (pool == D3DPOOL_DEFAULT)
			device->defaultPoolResourceCreated();
	}
}

ResourceCore::~ResourceCore()
{
	// Every destruction but one happens at an application count of 0, after
	// releaseCore gave the device its counts back (or with no registration:
	// implicit objects, parts). The exception: a derived constructor threw
	// after this base registered (an allocation of the texture's storage,
	// a swap chain's back buffer), so the object dies holding its initial
	// reference. Give back what the constructor took, or the device would
	// stay referenced and Reset refused for good.
	if (!m_implicit && m_external > 0)
	{
		if (m_pool == D3DPOOL_DEFAULT)
			m_device->defaultPoolResourceDestroyed();
		m_device->releaseResourceReference();
	}
}

ULONG ResourceCore::addRefCore()
{
	// The count is the application's references only: bindings never show in
	// it (Wine's d3d8 test_refcount, run on Windows). A bound resource the
	// application released (count 0) can be referenced again (GetTexture,
	// GetStreamSource, GetIndices): it holds its device again.
	const ULONG external = ++m_external;
	if (external == 1)
	{
		m_device->addResourceReference();
		if (!m_implicit && m_pool == D3DPOOL_DEFAULT)
			m_device->defaultPoolResourceCreated();
	}
	return external;
}

ULONG ResourceCore::releaseCore()
{
	if (m_external == 0)
		return 0;	// released more often than referenced: nothing to do (D3D8 answers 0)
	const ULONG external = --m_external;
	Device8 *device = m_device;
	const bool dropDevice = external == 0;
	if (dropDevice && !m_implicit && m_pool == D3DPOOL_DEFAULT)
		device->defaultPoolResourceDestroyed();
	// Bound resources stay alive inside the device (the binding is internal)
	// until unbound; unbind() destroys them then.
	if (external == 0 && m_binds == 0 && !m_implicit)
		destroy();	// deletes this
	// Last: the device's reference may be its last, and the device's
	// destruction releases what it binds (possibly this resource).
	if (dropDevice)
		device->releaseResourceReference();
	return external;
}

void ResourceCore::bind()
{
	++m_binds;
}

void ResourceCore::unbind()
{
	if (m_binds == 0)
		return;
	--m_binds;
	if (m_binds == 0 && m_external == 0 && !m_implicit)
		destroy();
}

DWORD ResourceCore::setPriority(DWORD p)
{
	// D3D8: priorities apply to managed resources; others keep 0.
	if (m_pool != D3DPOOL_MANAGED)
		return 0;
	const DWORD old = m_priority;
	m_priority = p;
	return old;
}

// --- TextureStorage ---------------------------------------------------------

TextureStorage::TextureStorage(Device8 *device, rb::TextureHandle handle, const rb::TextureDesc &desc, D3DFORMAT format,
	D3DPOOL pool, DWORD usage, bool lockable, bool ownsHandle)
	: m_device(device), m_handle(handle), m_desc(desc), m_format(format), m_pool(pool), m_usage(usage),
	  m_levels(device->backend().textureLevels(handle)), m_lockable(lockable), m_ownsHandle(ownsHandle)
{
	// At least one flag's room, so replace() with a one-level texture (a
	// Reset's new buffers) allocates nothing.
	m_locked.reserve(std::max<size_t>(1, size_t(faces()) * m_levels));
	m_locked.assign(size_t(faces()) * m_levels, false);
}

TextureStorage::~TextureStorage()
{
	if (m_ownsHandle && m_handle.valid())
		m_device->backend().destroyTexture(m_handle);
}

void TextureStorage::replace(rb::TextureHandle handle, const rb::TextureDesc &desc, D3DFORMAT format)
{
	m_handle = handle;
	m_desc = desc;
	m_format = format;
	m_levels = handle.valid() ? m_device->backend().textureLevels(handle) : 0;
	m_locked.assign(size_t(faces()) * m_levels, false);
}

rb::Box TextureStorage::extent(UINT level) const
{
	return m_device->backend().levelExtent(m_handle, level);
}

HRESULT TextureStorage::surfaceDesc(UINT level, D3DRESOURCETYPE type, D3DSURFACE_DESC *out) const
{
	if (!out || level >= m_levels || m_desc.type == rb::TextureType::Volume)
		return D3DERR_INVALIDCALL;
	const rb::Box e = extent(level);
	std::memset(out, 0, sizeof(*out));
	out->Format = m_format;
	out->Type = type;
	out->Usage = m_usage;
	out->Pool = m_pool;
	out->Size = UINT(levelBytes(m_format, e.right, e.bottom));
	out->MultiSampleType = D3DMULTISAMPLE_NONE;
	out->Width = e.right;
	out->Height = e.bottom;
	return D3D_OK;
}

HRESULT TextureStorage::volumeDesc(UINT level, D3DVOLUME_DESC *out) const
{
	if (!out || level >= m_levels || m_desc.type != rb::TextureType::Volume)
		return D3DERR_INVALIDCALL;
	const rb::Box e = extent(level);
	std::memset(out, 0, sizeof(*out));
	out->Format = m_format;
	out->Type = D3DRTYPE_VOLUME;
	out->Usage = m_usage;
	out->Pool = m_pool;
	out->Size = UINT(levelBytes(m_format, e.right, e.bottom, e.back));
	out->Width = e.right;
	out->Height = e.bottom;
	out->Depth = e.back;
	return D3D_OK;
}

HRESULT TextureStorage::lock(UINT face, UINT level, const RECT *rect, const D3DBOX *box, DWORD flags, rb::LockedBox &out)
{
	if (level >= m_levels || face >= faces() || !m_lockable || isDepth())
		return D3DERR_INVALIDCALL;
	const size_t key = size_t(face) * m_levels + level;
	if (m_locked[key])
		return D3DERR_INVALIDCALL;
	rb::Box region;
	const rb::Box *regionPtr = nullptr;
	if (rect)
	{
		const rb::Box e = extent(level);
		const bool proper = rect->left >= 0 && rect->top >= 0 && rect->left < rect->right && rect->top < rect->bottom
			&& uint32_t(rect->right) <= e.right && uint32_t(rect->bottom) <= e.bottom;
		if (proper)
		{
			region = rb::Box{ uint32_t(rect->left), uint32_t(rect->top), uint32_t(rect->right), uint32_t(rect->bottom), 0, 1 };
			regionPtr = &region;
		}
		else if (m_validateRects || rect->left < 0 || rect->top < 0)
			return D3DERR_INVALIDCALL;
		else
		{
			// A 2D level, unvalidated: the whole level locked and the pointer
			// moved to the rectangle's top left, if everything the rectangle
			// spans (to its farther edges) lies in the level's rows. In units
			// (4 x 4 blocks for DXT), with the tightest pitch (a larger one
			// only adds room).
			const rb::Format f = m_desc.format;
			const uint64_t unit = rb::formatIsCompressed(f) ? 4 : 1;
			const uint64_t rowUnits = (uint64_t(e.right) + unit - 1) / unit, rows = (uint64_t(e.bottom) + unit - 1) / unit;
			const uint64_t x = uint64_t(rect->left) / unit, y = uint64_t(rect->top) / unit;
			const uint64_t xEnd = (uint64_t(std::max(rect->left, rect->right)) + unit - 1) / unit;
			const uint64_t yEnd = std::max<uint64_t>(y + 1, (uint64_t(std::max(rect->top, rect->bottom)) + unit - 1) / unit);
			if (yEnd > rows || (yEnd - 1) * rowUnits + xEnd > rows * rowUnits)
				return D3DERR_INVALIDCALL;
			region.left = uint32_t(x);	// the pointer's offset, applied with the lock's real pitch
			region.top = uint32_t(y);
		}
	}
	else if (box)
	{
		region = rb::Box{ box->Left, box->Top, box->Right, box->Bottom, box->Front, box->Back };
		regionPtr = &region;
	}
	const uint32_t rbFlags = flags & (D3DLOCK_READONLY | D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK | D3DLOCK_NO_DIRTY_UPDATE);
	rb::LockedBox locked = m_device->backend().lockTexture(m_handle, level, face, regionPtr, rbFlags);
	if (!locked.data)
		return D3DERR_INVALIDCALL;
	if (rect && !regionPtr)
		locked.data = static_cast<uint8_t *>(locked.data) + size_t(region.top) * locked.pitch
			+ size_t(region.left) * rb::formatBytes(m_desc.format);
	m_locked[key] = true;
	out = locked;
	return D3D_OK;
}

HRESULT TextureStorage::unlock(UINT face, UINT level)
{
	if (level >= m_levels || face >= faces())
		return D3DERR_INVALIDCALL;
	const size_t key = size_t(face) * m_levels + level;
	if (!m_locked[key])
		return m_validateRects ? D3DERR_INVALIDCALL : D3D_OK;	// a 2D texture's level: D3D_OK (Wine's test)
	m_device->backend().unlockTexture(m_handle, level, face);
	m_locked[key] = false;
	return D3D_OK;
}

bool TextureStorage::anyLocked() const
{
	for (const bool l : m_locked)
		if (l)
			return true;
	return false;
}

// --- TextureCore and the texture interfaces ---------------------------------

namespace
{

bool textureLockable(D3DPOOL pool, DWORD usage)
{
	if (usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL))
		return false;
	return pool != D3DPOOL_DEFAULT || (usage & D3DUSAGE_DYNAMIC);
}

} // namespace

TextureCore::TextureCore(Device8 *device, rb::TextureHandle handle, const rb::TextureDesc &desc, D3DFORMAT format,
	D3DPOOL pool, DWORD usage)
	: ResourceCore(device, pool, usage, false),
	  TextureStorage(device, handle, desc, format, pool, usage, textureLockable(pool, usage))
{
	setValidatesRects(desc.type != rb::TextureType::Texture2D);
}

TextureCore::~TextureCore() = default;

DWORD TextureCore::setLod(DWORD lod)
{
	// D3D8: managed textures only; the LOD is clamped to the last level.
	if (pool() != D3DPOOL_MANAGED)
		return 0;
	const DWORD old = m_lod;
	m_lod = levelCount() ? std::min<DWORD>(lod, levelCount() - 1) : 0;
	device()->backend().setTextureLod(handle(), m_lod);
	return old;
}

Surface8 *TextureCore::surface(UINT face, UINT level)
{
	if (m_surfaces.empty())
		m_surfaces.resize(size_t(faces()) * levelCount());
	std::unique_ptr<Surface8> &s = m_surfaces[size_t(face) * levelCount() + level];
	if (!s)
		s.reset(new Surface8(this, face, level));
	return s.get();
}

Volume8 *TextureCore::volume(UINT level)
{
	if (m_volumes.empty())
		m_volumes.resize(levelCount());
	std::unique_ptr<Volume8> &v = m_volumes[level];
	if (!v)
		v.reset(new Volume8(this, level));
	return v.get();
}

HRESULT Texture8::QueryInterface(REFIID riid, void **object)
{
	return queryInterface(static_cast<IDirect3DTexture8 *>(this), riid, object,
		{ &IID_IDirect3DTexture8, &IID_IDirect3DBaseTexture8, &IID_IDirect3DResource8 });
}

HRESULT Texture8::GetDevice(IDirect3DDevice8 **out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	*out = device();
	device()->AddRef();
	return D3D_OK;
}

HRESULT Texture8::GetSurfaceLevel(UINT level, IDirect3DSurface8 **out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	*out = nullptr;
	if (level >= levelCount())
		return D3DERR_INVALIDCALL;
	// The level's object is made on first use (an allocation that may fail).
	return guarded([&]() -> HRESULT {
		Surface8 *s = surface(0, level);
		s->AddRef();
		*out = s;
		return D3D_OK;
	});
}

HRESULT Texture8::LockRect(UINT level, D3DLOCKED_RECT *locked, CONST RECT *rect, DWORD flags)
{
	if (!locked)
		return D3DERR_INVALIDCALL;
	rb::LockedBox box;
	const HRESULT hr = lock(0, level, rect, nullptr, flags, box);
	if (SUCCEEDED(hr))
	{
		locked->Pitch = INT(box.pitch);
		locked->pBits = box.data;
	}
	return hr;
}

HRESULT CubeTexture8::QueryInterface(REFIID riid, void **object)
{
	return queryInterface(static_cast<IDirect3DCubeTexture8 *>(this), riid, object,
		{ &IID_IDirect3DCubeTexture8, &IID_IDirect3DBaseTexture8, &IID_IDirect3DResource8 });
}

HRESULT CubeTexture8::GetDevice(IDirect3DDevice8 **out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	*out = device();
	device()->AddRef();
	return D3D_OK;
}

HRESULT CubeTexture8::GetCubeMapSurface(D3DCUBEMAP_FACES face, UINT level, IDirect3DSurface8 **out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	*out = nullptr;
	if (UINT(face) > 5 || level >= levelCount())
		return D3DERR_INVALIDCALL;
	return guarded([&]() -> HRESULT {
		Surface8 *s = surface(UINT(face), level);
		s->AddRef();
		*out = s;
		return D3D_OK;
	});
}

HRESULT CubeTexture8::LockRect(D3DCUBEMAP_FACES face, UINT level, D3DLOCKED_RECT *locked, CONST RECT *rect, DWORD flags)
{
	if (!locked)
		return D3DERR_INVALIDCALL;
	rb::LockedBox box;
	const HRESULT hr = UINT(face) > 5 ? D3DERR_INVALIDCALL : lock(UINT(face), level, rect, nullptr, flags, box);
	locked->Pitch = SUCCEEDED(hr) ? INT(box.pitch) : 0;	// a failed lock zeroes it (Wine's test_lockrect_invalid)
	locked->pBits = SUCCEEDED(hr) ? box.data : nullptr;
	return hr;
}

HRESULT CubeTexture8::UnlockRect(D3DCUBEMAP_FACES face, UINT level)
{
	if (UINT(face) > 5)
		return D3DERR_INVALIDCALL;
	return unlock(UINT(face), level);
}

HRESULT VolumeTexture8::QueryInterface(REFIID riid, void **object)
{
	return queryInterface(static_cast<IDirect3DVolumeTexture8 *>(this), riid, object,
		{ &IID_IDirect3DVolumeTexture8, &IID_IDirect3DBaseTexture8, &IID_IDirect3DResource8 });
}

HRESULT VolumeTexture8::GetDevice(IDirect3DDevice8 **out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	*out = device();
	device()->AddRef();
	return D3D_OK;
}

HRESULT VolumeTexture8::GetVolumeLevel(UINT level, IDirect3DVolume8 **out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	*out = nullptr;
	if (level >= levelCount())
		return D3DERR_INVALIDCALL;
	return guarded([&]() -> HRESULT {
		Volume8 *v = volume(level);
		v->AddRef();
		*out = v;
		return D3D_OK;
	});
}

HRESULT VolumeTexture8::LockBox(UINT level, D3DLOCKED_BOX *locked, CONST D3DBOX *box, DWORD flags)
{
	if (!locked)
		return D3DERR_INVALIDCALL;
	rb::LockedBox b;
	const HRESULT hr = lock(0, level, nullptr, box, flags, b);
	if (SUCCEEDED(hr))
	{
		locked->RowPitch = INT(b.pitch);
		locked->SlicePitch = INT(b.slicePitch);
		locked->pBits = b.data;
	}
	return hr;
}

// --- Surface8 and Volume8 ---------------------------------------------------

Surface8::Surface8(TextureCore *container, UINT face, UINT level)
	: ResourceCore(container->device(), container->pool(), container->usage(), true), m_container(container),
	  m_forward(container), m_storage(container), m_face(face), m_level(level)
{
}

Surface8::Surface8(Device8 *device, std::unique_ptr<TextureStorage> own, bool implicit, ResourceCore *forward)
	: ResourceCore(device, own->pool(), own->usage(), implicit), m_forward(forward), m_storage(own.get()),
	  m_own(std::move(own))
{
}

Surface8::~Surface8() = default;

HRESULT Surface8::QueryInterface(REFIID riid, void **object)
{
	return queryInterface(this, riid, object, { &IID_IDirect3DSurface8 });
}

ULONG Surface8::AddRef()
{
	return m_forward ? m_forward->addRefCore() : addRefCore();
}

ULONG Surface8::Release()
{
	return m_forward ? m_forward->releaseCore() : releaseCore();
}

HRESULT Surface8::GetDevice(IDirect3DDevice8 **out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	*out = device();
	device()->AddRef();
	return D3D_OK;
}

HRESULT Surface8::GetContainer(REFIID riid, void **container)
{
	if (!container)
		return D3DERR_INVALIDCALL;
	// A texture level's container is its texture; a standalone surface's and
	// the back buffer's, the device (D3D8).
	if (m_container)
		return m_container->baseTexture()->QueryInterface(riid, container);
	return device()->QueryInterface(riid, container);
}

HRESULT Surface8::GetDesc(D3DSURFACE_DESC *desc)
{
	return m_storage->surfaceDesc(m_level, D3DRTYPE_SURFACE, desc);
}

HRESULT Surface8::LockRect(D3DLOCKED_RECT *locked, CONST RECT *rect, DWORD flags)
{
	if (!locked)
		return D3DERR_INVALIDCALL;
	rb::LockedBox box;
	const HRESULT hr = m_storage->lock(m_face, m_level, rect, nullptr, flags, box);
	if (SUCCEEDED(hr))
	{
		locked->Pitch = INT(box.pitch);
		locked->pBits = box.data;
	}
	else if (m_storage->validatesRects())
	{
		locked->Pitch = 0;	// a failed lock zeroes it, but for a 2D texture's level (Wine's test_lockrect_invalid)
		locked->pBits = nullptr;
	}
	return hr;
}

HRESULT Surface8::UnlockRect()
{
	return m_storage->unlock(m_face, m_level);
}

void Surface8::bindSurface()
{
	if (m_forward)
		m_forward->bind();
	else if (!implicit())
		bind();
}

void Surface8::unbindSurface()
{
	if (m_forward)
		m_forward->unbind();
	else if (!implicit())
		unbind();
}

HRESULT Volume8::QueryInterface(REFIID riid, void **object)
{
	return queryInterface(this, riid, object, { &IID_IDirect3DVolume8 });
}

HRESULT Volume8::GetDevice(IDirect3DDevice8 **out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	*out = m_texture->device();
	m_texture->device()->AddRef();
	return D3D_OK;
}

HRESULT Volume8::GetContainer(REFIID riid, void **container)
{
	if (!container)
		return D3DERR_INVALIDCALL;
	return m_texture->baseTexture()->QueryInterface(riid, container);
}

HRESULT Volume8::LockBox(D3DLOCKED_BOX *locked, CONST D3DBOX *box, DWORD flags)
{
	if (!locked)
		return D3DERR_INVALIDCALL;
	rb::LockedBox b;
	const HRESULT hr = m_texture->lock(0, m_level, nullptr, box, flags, b);
	if (SUCCEEDED(hr))
	{
		locked->RowPitch = INT(b.pitch);
		locked->SlicePitch = INT(b.slicePitch);
		locked->pBits = b.data;
	}
	return hr;
}

// --- Buffers -------------------------------------------------------------------

BufferCore::BufferCore(Device8 *device, rb::BufferHandle handle, const rb::BufferDesc &desc, D3DPOOL pool, DWORD usage)
	: ResourceCore(device, pool, usage, false), m_handle(handle), m_desc(desc)
{
}

BufferCore::~BufferCore()
{
	device()->backend().destroyBuffer(m_handle);
}

HRESULT BufferCore::lock(UINT offset, UINT size, BYTE **data, DWORD flags)
{
	if (!data)
		return D3DERR_INVALIDCALL;
	// The range lies in the buffer (SIZE 0: to its end).
	if (offset > m_desc.size || (size && size > m_desc.size - offset) || (size == 0 && offset == m_desc.size))
		return D3DERR_INVALIDCALL;
	const uint32_t rbFlags = flags & (D3DLOCK_READONLY | D3DLOCK_DISCARD | D3DLOCK_NOOVERWRITE | D3DLOCK_NOSYSLOCK);
	void *p = device()->backend().lockBuffer(m_handle, offset, size, rbFlags);
	if (!p)
		return D3DERR_INVALIDCALL;
	*data = static_cast<BYTE *>(p);
	++m_lockDepth;
	return D3D_OK;
}

HRESULT BufferCore::unlock()
{
	if (m_lockDepth == 0)
		return D3DERR_INVALIDCALL;
	device()->backend().unlockBuffer(m_handle);
	--m_lockDepth;
	return D3D_OK;
}

HRESULT VertexBuffer8::QueryInterface(REFIID riid, void **object)
{
	return queryInterface(static_cast<IDirect3DVertexBuffer8 *>(this), riid, object,
		{ &IID_IDirect3DVertexBuffer8, &IID_IDirect3DResource8 });
}

HRESULT VertexBuffer8::GetDevice(IDirect3DDevice8 **out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	*out = device();
	device()->AddRef();
	return D3D_OK;
}

HRESULT VertexBuffer8::GetDesc(D3DVERTEXBUFFER_DESC *out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	out->Format = D3DFMT_VERTEXDATA;
	out->Type = D3DRTYPE_VERTEXBUFFER;
	out->Usage = usage();
	out->Pool = pool();
	out->Size = desc().size;
	out->FVF = desc().fvf;
	return D3D_OK;
}

HRESULT IndexBuffer8::QueryInterface(REFIID riid, void **object)
{
	return queryInterface(static_cast<IDirect3DIndexBuffer8 *>(this), riid, object,
		{ &IID_IDirect3DIndexBuffer8, &IID_IDirect3DResource8 });
}

HRESULT IndexBuffer8::GetDevice(IDirect3DDevice8 **out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	*out = device();
	device()->AddRef();
	return D3D_OK;
}

HRESULT IndexBuffer8::GetDesc(D3DINDEXBUFFER_DESC *out)
{
	if (!out)
		return D3DERR_INVALIDCALL;
	out->Format = desc().kind == rb::BufferKind::Index32 ? D3DFMT_INDEX32 : D3DFMT_INDEX16;
	out->Type = D3DRTYPE_INDEXBUFFER;
	out->Usage = usage();
	out->Pool = pool();
	out->Size = desc().size;
	return D3D_OK;
}

// --- SwapChain8 ----------------------------------------------------------------

SwapChain8::SwapChain8(Device8 *device, std::unique_ptr<TextureStorage> backBuffer, const D3DPRESENT_PARAMETERS &params)
	: ResourceCore(device, D3DPOOL_DEFAULT, D3DUSAGE_RENDERTARGET, false),
	  m_backBuffer(new Surface8(device, std::move(backBuffer), true, this)), m_params(params)
{
}

SwapChain8::~SwapChain8()
{
	delete m_backBuffer;
}

HRESULT SwapChain8::QueryInterface(REFIID riid, void **object)
{
	return queryInterface(this, riid, object, { &IID_IDirect3DSwapChain8 });
}

HRESULT SwapChain8::Present(CONST RECT *, CONST RECT *, HWND, CONST RGNDATA *)
{
	// An additional swap chain's back buffer is an offscreen render target:
	// presenting it shows nothing anywhere (no window natively).
	return D3D_OK;
}

HRESULT SwapChain8::GetBackBuffer(UINT index, D3DBACKBUFFER_TYPE type, IDirect3DSurface8 **surface)
{
	if (!surface)
		return D3DERR_INVALIDCALL;
	*surface = nullptr;
	if (index >= m_params.BackBufferCount || type != D3DBACKBUFFER_TYPE_MONO)
		return D3DERR_INVALIDCALL;
	m_backBuffer->AddRef();
	*surface = m_backBuffer;
	return D3D_OK;
}

} // namespace d3d8shim
