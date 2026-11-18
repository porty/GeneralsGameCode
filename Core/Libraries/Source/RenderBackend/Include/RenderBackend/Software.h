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
/// a clip plane, shader token arrays (the lengths
/// given: nothing past them is read).
std::unique_ptr<SoftwareDevice> createSoftwareDevice(uint32_t width, uint32_t height, const Caps *caps = nullptr);

/// The software device's default capabilities.
Caps softwareDefaultCaps();

} // namespace rb
