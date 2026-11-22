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

// The offscreen software reference backend: rb::Device on the CPU, no GPU, no
// window. It rasterizes triangles through a fixed-function D3D8 pipeline
// (transform, lighting, texture stages, fog, alpha test, stencil, depth,
// blending) into memory, deterministically: the same calls give the same
// pixels on every build (no FMA contraction; the arithmetic is IEEE single
// and double precision in a fixed order; no C library transcendental, see
// DetMath.h; positions snap to 1/16 pixel). It is a reference and a test oracle, not a renderer for play.
// What it does not do is counted in stats() rather than guessed at (see
// docs/renderer-backend-design.md, "The software reference backend").

#pragma once

#include "RenderBackend/Device.h"

#include <memory>

namespace rb
{

struct SoftwareStats
{
	uint32_t draws;					// draw calls
	uint32_t trianglesSubmitted;	// triangles in triangle draws
	uint32_t trianglesCulled;		// back-face culled or degenerate
	uint32_t trianglesClipped;		// clipped away entirely
	uint32_t trianglesRasterized;
	uint32_t pixelsShaded;			// pixels that reached the texture stages
	uint32_t pixelsWritten;			// pixels that passed every test
	uint32_t unsupportedDraws;		// draws not rasterized: points, lines, shaders, non-solid fill
	uint32_t unsupportedStates;		// pixels or vertices that met a state the backend does not emulate
	uint32_t invalidDraws;			// draws refused for invalid arguments (D3DERR_INVALIDCALL in D3D8)
	uint32_t budgetRefusals;		// creations refused because the memory budget could not hold them
	uint32_t allocationFailures;	// allocations that failed (std::bad_alloc or another std::exception, caught):
									// creations refused, draws and
									// readPixels abandoned
	uint32_t lockedTargetDraws;		// draws and clears refused because the render target is locked (Device.h)
};

/// What is bound for the next draw (tests compare it with a Recorder's
/// DrawRecord: the recorder keeps its own copy and never asks).
struct SoftwareBindings
{
	TextureHandle textures[MAX_TEXTURE_STAGES];
	TextureHandle renderTarget, depthStencil;
	BufferHandle stream, indices;
	uint32_t stride, baseVertex;
	uint32_t fvf;
	ShaderHandle vertexShader, pixelShader;
};

class SoftwareDevice : public Device
{
public:
	virtual const SoftwareStats &stats() const = 0;
	virtual void resetStats() = 0;
	/// The frame count present() advanced.
	virtual uint32_t presentedFrames() const = 0;
	virtual SoftwareBindings bindings() const = 0;
	/// The memory budget (createSoftwareDevice's) and what the resources
	/// created hold of it.
	virtual uint64_t memoryBudget() const = 0;
	virtual uint64_t memoryUsed() const = 0;
};

/// A software device with a back buffer of WIDTH x HEIGHT (A8R8G8B8) and a
/// D24S8 depth buffer; reset() replaces both, or fails and keeps them. CAPS
/// null for the defaults (no shaders, 4 texture stages, 8 lights, cube and
/// volume maps, bump mapping). Null when the back buffer cannot be created
/// (an empty size, or one beyond the caps' maximum texture size).
///
/// Arguments are validated as the D3D8 runtime does before a driver sees
/// them (Device.h states the rules): draws with a stride outside [the FVF's
/// size, caps().maxStreamStride], ranges or indices outside their buffers,
/// more primitives than the caps allow, an unknown primitive type or no
/// position are refused (stats().invalidDraws); viewports and rectangles clip
/// to the target; locks outside a level, second locks of a texture level and
/// DISCARD | READONLY locks fail; render targets the pixel stage cannot write
/// are not created or bound. No argument makes it touch memory outside its
/// own storage, except the memory the caller passes a pointer to: a
/// user-pointer draw's vertices ((n - 1) * stride + the FVF's size bytes), a
/// clear's rectangles, readPixels' destination (width * height * 4 bytes),
/// a clip plane, shader token arrays (the lengths given: nothing past them is
/// read).
///
/// MEMORYBUDGET bounds what the device holds for resources (Device.h,
/// "Memory"). Charged at creation, released at destruction: a texture's
/// level storage and, for every level, its decoded texel cache (16 bytes a
/// texel: the cache is built when a level is first sampled or read, so it is
/// charged up front and a draw cannot exceed the budget later), a
/// depth-stencil surface's 5 bytes a pixel, a buffer's bytes, a shader's
/// tokens, each resource's bookkeeping (validate::RESOURCE_OVERHEAD and
/// validate::BUFFER_OVERHEAD, a texture's per-level records), and 8 bytes per
/// handle number ever issued (handles are never reused: the table keeps
/// destroyed slots). With the default budget a 4096 x 4096 A8R8G8B8 texture
/// with its mipmaps (85 MiB of texels, 341 MiB of cache) does not fit; give
/// such a device more. Outside the budget, bounded by constants rather than
/// arguments: a draw's vertex scratch (triangles are transformed in batches
/// of 4096: about 2.5 MiB, allocated with the device) and clipping's
/// per-triangle polygons (at most 15 vertices: 3 and one per clip plane).
/// Null when the back buffer
/// cannot be created (as above, or the budget cannot hold it) or the
/// device's own allocation fails.
std::unique_ptr<SoftwareDevice> createSoftwareDevice(uint32_t width, uint32_t height, const Caps *caps = nullptr,
	uint64_t memoryBudget = DEFAULT_MEMORY_BUDGET);

/// The largest texture side of the software device's default capabilities
/// (softwareDefaultCaps; the OpenGL device takes those and lowers them to its
/// driver's limits): a back buffer is a render target texture, so no back
/// buffer is wider or higher (batch 43b: the native client's display modes and
/// stored resolutions are limited by it, D3D8Shim/DisplayModes.h).
constexpr unsigned SOFTWARE_MAX_TEXTURE_SIDE = 4096;

/// The software device's default capabilities.
Caps softwareDefaultCaps();

} // namespace rb
