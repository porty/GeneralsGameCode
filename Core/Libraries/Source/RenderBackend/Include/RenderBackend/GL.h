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


// The OpenGL 3.3 core backend: rb::Device on a GL context created through
// SDL3 (docs/renderer-backend-design.md, section 11). D3D8's fixed-function
// pipeline is emulated by GLSL programs generated from the draw's state (the
// FVF, lighting and light types, material sources, the texture stages'
// operations, arguments, coordinate sources and transforms, fog, alpha test,
// point sprites) and cached by that key. Everything the software reference
// backend decides is decided here the same way: argument validation
// (Validation.h, the same draws refused), creation rules, handle numbers,
// default states, lock rules and the memory budget's charges, so that a
// Recorder over either gives the same command stream for the same calls.
//
// Memory: every texture level and buffer has CPU storage in its rb format
// (what a lock hands out: valid until the unlock, across frames and threads,
// as Device.h requires), uploaded to GL when the GPU next needs it; render
// targets are read back into it when the CPU next needs it (a lock, a copy,
// readPixels). Textures are uploaded as the software device decodes them
// (Texels.cpp: bit replication, the DX8 SDK's DXT palettes) into RGBA8, or
// RGBA32F for the signed bump formats; render targets keep their own format
// in GL (RGBA8, RGB565, RGB5_A1, RGBA4) so that blending and read-back see
// the bits D3D8 would store. DXT textures go to GL compressed (S3TC) when the
// driver has it and the options allow it: the hardware's palette rounding
// then applies.
//
// Not emulated, counted in stats() as the software device counts them:
// vertex and pixel shaders (caps report version 0, as the software device's,
// so the engine takes its fixed-function paths), vertex blending, D3DRS_WRAPn
// cylindrical wrapping, the cubic filters (sampled as linear). Points (with
// D3D8's point size, scale and sprites), lines and wireframe / point fill are
// drawn, where the software device counts them as unsupported.

#pragma once

#include "RenderBackend/Software.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rb
{

struct GLStats
{
	uint32_t draws;					// draw calls
	uint32_t trianglesSubmitted;	// triangles in triangle draws
	uint32_t drawsIssued;			// draws that reached GL
	uint32_t unsupportedDraws;		// draws not issued: a vertex or pixel shader bound
	uint32_t unsupportedStates;		// draws that met a state the backend does not emulate
	uint32_t invalidDraws;			// draws refused for invalid arguments (D3DERR_INVALIDCALL)
	uint32_t budgetRefusals;		// creations refused for the memory budget
	uint32_t allocationFailures;	// allocations that failed (caught): creations refused, draws abandoned
	uint32_t programsLinked;		// generated programs compiled and linked
	uint32_t programCacheHits;		// draws whose program was in the cache
	uint32_t programFailures;		// programs that did not compile or link (their draws are not issued)
	uint32_t failedProgramDraws;	// draws not issued because their program had failed
	uint32_t shaderLogs;			// compile or link logs that were not empty
	uint32_t textureUploads;		// texture levels uploaded
	uint32_t bufferUploads;			// buffer ranges uploaded
	uint32_t readbacks;				// render target levels read back
	uint32_t transferFailures;		// uploads and read-backs GL reported an error for (kept dirty; what needed them abandoned)
	uint32_t contextRecoveries;		// lost contexts replaced by reset() (every GL object again from the CPU storage)
	uint32_t glErrors;				// glGetError reports (checked after every call with GLDeviceOptions::debug)
	uint32_t debugMessages;			// KHR_debug messages of high or medium severity
	uint32_t debugMessagesLow;		// of low severity or notifications
	uint32_t lostDraws;				// draws dropped on a lost device (status() NOT_RESET: D3D8 drops them too)
	uint32_t lockedTargetDraws;		// draws and clears refused because the render target is locked (Device.h)
};

/// How DXT textures reach GL.
enum class DxtUpload
{
	Auto,		// compressed (S3TC) when the driver has it, else decoded
	Native,		// compressed; creation fails without S3TC
	Decode		// decoded on the CPU by the software device's decoder (its palette rounding)
};

struct GLDeviceOptions
{
	/// An SDL_Window created with SDL_WINDOW_OPENGL to render into (present()
	/// shows the back buffer there). Null: the device creates a hidden window
	/// of its own (offscreen: tests, SDL's offscreen video driver), and
	/// initializes SDL's video subsystem for its lifetime. SDL loads its GL
	/// library (EGL, offscreen) with the first GL window and unloads it with
	/// the last; through the offscreen driver every load initializes an EGL
	/// device again, which Mesa 26.2.5 with SDL 3.4.18 refused after 188
	/// cycles (measured): a program creating many devices in turn holds the
	/// library (SDL_GL_LoadLibrary) meanwhile, as render_backend_gl.cpp does.
	/// The device keeps the pointer and does not own the window: release
	/// the device before the window is destroyed (glDevicesOnWindow counts
	/// the devices holding a window; D3D8Shim/GLWindow.h checks it).
	void *window = nullptr;
	/// A debug context: KHR_debug messages counted, glGetError after every
	/// call, shader logs kept.
	bool debug = false;
	DxtUpload dxt = DxtUpload::Auto;
	/// Use ARB_clip_control (GL 4.5) for D3D's 0..1 depth range when the
	/// driver has it; else (or when false) the generated vertex programs map
	/// depth to GL's -w..w themselves. The y flip is the programs' either way.
	bool clipControl = true;
	/// Where present() shows the back buffer of IMAGE_W x IMAGE_H pixels on a
	/// window of WINDOW_W x WINDOW_H pixels: AREA = { x, y, width, height }
	/// in window pixels from the top left (the rest of the window black);
	/// false or empty: over the whole window (stretched, D3D8's windowed rule).
	/// Batch 43b: the native client's window (D3D8Shim/DisplayModes.h,
	/// presentArea: the aspect kept in full screen, 1:1 at a fractional
	/// density). Called on the presenting thread.
	std::function<bool(uint32_t imageWidth, uint32_t imageHeight, int windowWidth, int windowHeight, int area[4])> presentArea;
};

class GLDevice : public Device
{
public:
	virtual const GLStats &stats() const = 0;
	virtual void resetStats() = 0;
	virtual uint32_t presentedFrames() const = 0;
	virtual SoftwareBindings bindings() const = 0;
	virtual uint64_t memoryBudget() const = 0;
	virtual uint64_t memoryUsed() const = 0;
	/// GL_RENDERER, GL_VERSION, GL_SHADING_LANGUAGE_VERSION.
	virtual std::string renderer() const = 0;
	virtual std::string version() const = 0;
	/// Whether ARB_clip_control (the 0..1 depth range) is in use, DXT goes to GL compressed.
	virtual bool usesClipControl() const = 0;
	virtual bool usesNativeDxt() const = 0;
	/// Whether the context reports driver resets (it asked for reset
	/// notification, the driver granted it and exports
	/// glGetGraphicsResetStatus): status() can only see a reset then.
	virtual bool usesResetNotification() const = 0;
	/// Programs in the cache.
	virtual size_t programCount() const = 0;
	/// The debug device's messages: GL errors, KHR_debug messages, non-empty
	/// shader logs (the most recent ones, bounded).
	virtual std::vector<std::string> messages() const = 0;
	/// Waits for the GL commands issued so far (glFinish).
	virtual void finish() = 0;

	// --- Test-only hooks (never needed by a caller) ---
	/// The (SKIP + 1)-th call of the GL function FUNCTION ("glTexSubImage2D")
	/// from now is not made and reports GL_OUT_OF_MEMORY, as a driver
	/// refusing it would.
	virtual void injectGLError(const char *function, uint32_t skip) = 0;
	/// The programs linked from now on have LOG in place of the driver's own
	/// (batch 53c; empty: the driver's again).
	virtual void injectProgramLog(const std::string &log) = 0;
	/// The (SKIP + 1)-th allocation point of the device's program creation
	/// from now (the generated sources, each shader's and the program's log,
	/// the cache entry) throws std::bad_alloc, as a failed allocation there
	/// would.
	virtual void injectAllocationFailure(uint32_t skip) = 0;
	/// As if the driver had reported a reset of the context: status() says
	/// STATUS_NOT_RESET until reset() has replaced the context. Meanwhile no
	/// GL call is made (draws, clears and presents are dropped; draws counted
	/// in lostDraws); a reset whose recovery GL refuses (an object it cannot
	/// create) fails and leaves the device lost.
	virtual void loseContext() = 0;
	/// The optional GL entry point FUNCTION ("glGetGraphicsResetStatus") is
	/// treated as not exported from the next context on (the one a reset of
	/// a lost device creates).
	virtual void hideEntryPointForTest(const char *function) = 0;
	/// HOOK(USER) runs in each drawIndexedPrimitive between the read that
	/// checks the indices and GL's (the upload of the index buffer's
	/// outstanding locks): a writer on another thread at the worst moment, so
	/// that a test can show GL draws the checked copy. Null: none.
	virtual void betweenIndexReadsForTest(void (*hook)(void *), void *user) = 0;
	/// Uploads every level of TEXTURE now, locked or not: the bug the lock
	/// rule prevents (a lock's texels may be written by another thread), so
	/// that a ThreadSanitizer test can show the race is reported.
	virtual void uploadLockedForTest(TextureHandle texture) = 0;
};

/// A GL device with a back buffer of WIDTH x HEIGHT (A8R8G8B8) and a D24S8
/// depth buffer, as createSoftwareDevice (the same CAPS default:
/// softwareDefaultCaps(), with the texture sizes limited to the driver's).
/// Null when no GL 3.3 core context can be created (WHY, when given, says
/// what failed: SDL's video subsystem, the window, the context, the version,
/// a missing entry point) or the back buffer cannot be created.
std::unique_ptr<GLDevice> createGLDevice(uint32_t width, uint32_t height, const Caps *caps = nullptr,
	uint64_t memoryBudget = DEFAULT_MEMORY_BUDGET, const GLDeviceOptions &options = GLDeviceOptions(), std::string *why = nullptr);

/// The GL devices alive that render into WINDOW (an SDL_Window given as
/// GLDeviceOptions::window), whether or not their creation succeeded yet.
uint32_t glDevicesOnWindow(const void *window);

/// Whether a program's log is kept and counted (GLStats::shaderLogs): not one
/// that is empty or, of a program that LINKED, only says that the fragment
/// shader does not read some outputs of the vertex shader, which the two
/// generated shaders may do (macOS's driver warns of each; batch 53).
bool programLogMatters(bool linked, const std::string &log);

} // namespace rb
