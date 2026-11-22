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
#include "D3D8Shim/Budget.h"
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
	/// The software devices' memory budget (D3D8Shim/Budget.h): at each
	/// device's creation, BUDGETPERCENT of the memory the host has available
	/// (Linux: /proc/meminfo's MemAvailable), at least BUDGETFLOOR, at most
	/// SOFTWAREBUDGET (the ceiling, 12 GiB); SOFTWAREBUDGET itself when
	/// BUDGETPERCENT is 0 or the available memory is not known. The
	/// environment variable RTS_D3D8_SHIM_BUDGET_MIB (a positive number of
	/// MiB) overrides all three. The software device charges every texture
	/// level's decoded cache (16 bytes a texel) at creation (Software.h), so
	/// the charge is about 21 bytes a texel for a full chain whatever the
	/// format; every texture of the retail archives at once, created as the
	/// shim creates them (full chains), charges 8377 MiB for Zero Hour (its
	/// Generals base archives included) and 6278 MiB for Generals
	/// (native_retail_*_texture_footprint, which checks them against this
	/// policy). A map loads a subset. The budget is a ceiling on charges, not
	/// memory taken: a cache is built only when its level is first sampled
	/// or read, but level storage and whole buffers are allocated (and
	/// zero-filled) at creation, which is why it is a share of the memory
	/// available rather than a fixed 12 GiB. The CMake tests pin the ceiling
	/// (RTS_D3D8_SHIM_DEFAULT_BUDGET in Tests/Native/render_backend.cmake).
	uint64_t softwareBudget = DEFAULT_BUDGET_CEILING;
	unsigned budgetPercent = DEFAULT_BUDGET_PERCENT;
	uint64_t budgetFloor = DEFAULT_BUDGET_FLOOR;
	/// The largest single resource (a buffer's bytes, a texture's or a
	/// surface's level storage over all faces and levels), whatever the
	/// backend: larger creations are D3DERR_OUTOFVIDEOMEMORY before the
	/// backend is asked (a hostile size is refused, never zero-filled).
	uint64_t maxResourceBytes = DEFAULT_MAX_RESOURCE_BYTES;
	/// The adapter's display modes (EnumAdapterModes; the first is the
	/// current one, GetAdapterDisplayMode, unless currentMode is given).
	/// Empty: the adapter device's own (rb::Device::displayMode). A mode with
	/// a side beyond the adapter device's largest texture (rb::Caps) is not
	/// listed: no back buffer of that size can be made (batch 43b).
	std::vector<D3DDISPLAYMODE> modes;
	/// The current (desktop) mode when it is not modes' first (batch 43: the
	/// native client lists the display's modes in ascending order, as a
	/// Windows driver does, the desktop's among them): GetAdapterDisplayMode,
	/// the windowed display format, the desktop and monitor size (Window.h).
	/// Width 0 (the default): modes' first.
	D3DDISPLAYMODE currentMode = {};
	/// Called after each CreateDevice and Reset that succeeded, with the
	/// parameters the device now presents (batch 43: the native client's
	/// window follows them, windowed or full screen; DisplayModes.h). On the
	/// thread that called CreateDevice or Reset, outside the shim's locks.
	std::function<void(const rb::PresentParams &params)> presented;
	/// The parameters of the adapter device (Direct3DCreate8's).
	uint32_t adapterWidth = 800, adapterHeight = 600;
};

/// The configuration Direct3DCreate8 and CreateDevice use from now on
/// (objects already created keep theirs).
void setConfig(const Config &config);
Config config();

/// The adapter's modes and current mode replaced while devices exist (batch
/// 43b: the native client's list rebuilt when its window moves to another
/// display, a desktop full-screen size added): Config::modes and
/// Config::currentMode, and every IDirect3D8 made from a configuration with
/// modes answers them from its next call (EnumAdapterModes,
/// GetAdapterDisplayMode, CreateDevice and Reset's checks).
void setDisplayModes(const std::vector<D3DDISPLAYMODE> &modes, const D3DDISPLAYMODE &currentMode);

/// For tests only (batch 43b: the W3D test driver's failing windowed
/// change): the next COUNT IDirect3DDevice8::Reset calls answer
/// D3DERR_INVALIDCALL before anything is reset (as a driver refusing the
/// parameters: the device then needs a reset that succeeds). Nothing in the
/// client calls it.
void setTestFailResets(unsigned count);

/// The default backend (Config::factory null): a software device presenting
/// PARAMS' buffers within BUDGET bytes; null when it cannot.
std::unique_ptr<rb::Device> softwareBackend(const rb::PresentParams &params, uint64_t budget);

/// The memory the host has available now (Linux: MemAvailable of
/// /proc/meminfo, in bytes; 0 when not known).
uint64_t availableMemory();
/// The budget a software device created now gets under CONFIG: the
/// environment's RTS_D3D8_SHIM_BUDGET_MIB if set, else softwareBudgetFor with
/// CONFIG's ceiling, percent and floor and availableMemory().
uint64_t softwareBudgetNow(const Config &config);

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

/// Whether an adapter identifier's DRIVER and DESCRIPTION (D3DADAPTER_IDENTIFIER8)
/// name the OpenGL device on a GPU: the GL backend's ("rb_gl", "Render backend
/// OpenGL (RENDERER)") with a renderer string that is no software
/// rasterizer's (llvmpipe, softpipe, swrast, lavapipe, SwiftShader, ...).
/// False for the software device and anything else. Batch 41: the detail
/// level's chipset class (the native shadow of W3DShaderManager.cpp).
bool hardwareRenderer(const char *driver, const char *description);

/// For tests only (batch 41b: the W3D test driver's RTS_W3D_TEST_GPU_RENDERER,
/// so that the native detail level's High branch runs on llvmpipe): the
/// OpenGL device's GetAdapterIdentifier names RENDERER ("Render backend
/// OpenGL (RENDERER)", at most 199 bytes of it) in place of its own; null or
/// empty: its own again. Other devices are not affected. Nothing in the
/// client calls it.
void setTestAdapterRenderer(const char *renderer);

} // namespace d3d8shim
