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

// The D3D8 compatibility shim's own interface (native builds): which
// rb::Device an IDirect3DDevice8 runs on, the format translation at the seam,
// and how D3DCAPS8 is filled from rb::Caps. The engine never includes this;
// a native client entry point configures the shim before DX8Wrapper::Init,
// and the tests read the device behind an IDirect3DDevice8 through it.
// docs/renderer-backend-design.md, "The D3D8 compatibility shim".

#pragma once

#include "d3d8.h"
#include "RenderBackend/Device.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace d3d8shim
{

/// Creates the rb::Device behind a device: for IDirect3D8's adapter queries
/// (Direct3DCreate8 asks once, with the default parameters below) and for
/// each CreateDevice (with the parameters CreateDevice was given, translated).
/// The device returned must present PARAMS' back and depth buffers (its
/// backBuffer() of the size and format asked for); null when it cannot.
using DeviceFactory = std::function<std::unique_ptr<rb::Device>(const rb::PresentParams &params)>;

struct Config
{
	/// Null: software devices (rb::createSoftwareDevice with SOFTWAREBUDGET).
	DeviceFactory factory;
	/// The software devices' memory budget: 12 GiB. The software device
	/// charges every texture level's decoded cache (16 bytes a texel) at
	/// creation (Software.h), so the charge is about 21 bytes a texel for a
	/// full chain whatever the format; every texture of the retail archives
	/// at once, created as the shim creates them (full chains), charges
	/// 8377 MiB for Zero Hour (its Generals base archives included) and
	/// 6278 MiB for Generals (native_retail_*_texture_footprint, which checks
	/// they fit). A map loads a subset. The budget is a ceiling on charges,
	/// not memory taken: a cache is built only when its level is first
	/// sampled or read. The CMake tests pin this value
	/// (RTS_D3D8_SHIM_DEFAULT_BUDGET in Tests/Native/render_backend.cmake).
	uint64_t softwareBudget = uint64_t(12) << 30;
	/// The adapter's display modes (EnumAdapterModes; the first is the
	/// current one, GetAdapterDisplayMode). Empty: the adapter device's own
	/// (rb::Device::displayMode).
	std::vector<D3DDISPLAYMODE> modes;
	/// The parameters of the adapter device (Direct3DCreate8's).
	uint32_t adapterWidth = 800, adapterHeight = 600;
};

/// The configuration Direct3DCreate8 and CreateDevice use from now on
/// (objects already created keep theirs).
void setConfig(const Config &config);
Config config();

/// The default backend (Config::factory null): a software device presenting
/// PARAMS' buffers within BUDGET bytes; null when it cannot.
std::unique_ptr<rb::Device> softwareBackend(const rb::PresentParams &params, uint64_t budget);

/// The rb::Device behind DEVICE, an IDirect3DDevice8 the shim created (null
/// for null). Owned by the IDirect3DDevice8.
rb::Device *backendOf(IDirect3DDevice8 *device);

// --- Formats: D3DFORMAT keeps the SDK's values; rb::Format has WW3DFormat's.
// The tables are formconv.cpp's (WW3DFormat_To_D3DFormat,
// D3DFormat_To_WW3DFormat, and the depth formats'), checked against the
// compiled formconv.cpp by native_d3d8_shim.

rb::Format toRbFormat(D3DFORMAT format);			// FMT_UNKNOWN when rb has none
D3DFORMAT fromRbFormat(rb::Format format);
rb::DepthFormat toRbDepthFormat(D3DFORMAT format);	// ZFMT_UNKNOWN when not a depth format
D3DFORMAT fromRbDepthFormat(rb::DepthFormat format);
/// Bytes of a WIDTH x HEIGHT (x DEPTH) level of FORMAT (whole 4x4 blocks for
/// DXT), 0 for formats the shim cannot create, UINT64_MAX when the size does
/// not fit in 64 bits (computed in 64 bits, never wrapping).
uint64_t levelBytes(D3DFORMAT format, uint32_t width, uint32_t height, uint32_t depth = 1);

/// D3DCAPS8 from rb::Caps for ADAPTER (D3DDEVTYPE_HAL);
/// Source/Direct3D8.cpp says which field comes from what.
void fillCaps(const rb::Caps &caps, UINT adapter, D3DCAPS8 &out);

} // namespace d3d8shim
