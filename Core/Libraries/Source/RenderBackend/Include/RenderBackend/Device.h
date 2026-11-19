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

// rb::Device: the backend-neutral render device (docs/renderer-backend-design.md).
//
// The seam is the layer below which the engine only makes GPU API calls: the
// IDirect3DDevice8 / IDirect3D8 / resource methods the engine uses (52 device
// methods, 11 IDirect3D8 methods, the resources' lock / describe methods),
// reached through DX8Wrapper and directly from 23 files. Every method below
// names the D3D8 call(s) it stands for, and has their semantics: a backend
// implements D3D8's fixed-function pipeline (the design document lists what
// that means). What does not belong to a GPU backend stays out: the hardware
// cursor (the platform layer: SDL3Mouse), D3DX (a CPU library), the registry.
//
// Threading: one thread, as D3D8 created without D3DCREATE_MULTITHREADED,
// except that a lock's memory may be written from another thread until the
// unlock, across frames (the texture loader's thread fills locked textures):
// lockTexture's pointer stays valid until unlockTexture, whatever else the
// device does meanwhile (destroying the texture or resetting away the buffer
// excepted).
//
// Invalid arguments: what D3D8 answers with D3DERR_INVALIDCALL is refused
// (a null handle, false, nothing drawn) and changes no state, as stated per
// method; a null pointer where D3D8 takes one is refused too. Handles are
// names: a destroy unbinds its handle wherever it is bound, whether or not it
// names a live resource, so a handle bound before its creation or after its
// destruction is unbound and the next resource created under that number is
// not bound by accident. Every implementation (the software device, the
// recorder's view of a draw) makes the same decisions.
//
// Memory: a device holds the resources created through it within a budget
// fixed at its creation (DEFAULT_MEMORY_BUDGET, 256 MiB, unless its factory
// is given another). A creation the budget cannot hold fails as D3D8's
// E_OUTOFMEMORY / D3DERR_OUTOFVIDEOMEMORY would (a null handle), and so does
// one whose allocation fails although the budget had room (std::bad_alloc,
// and any other std::exception the standard library throws, is caught at the
// method's boundary: no exception leaves a Device method). Arrays beyond
// PTRDIFF_MAX bytes, which a budget near 2^64 does not exclude, are refused
// before the standard library would throw std::length_error for them.
// Creation is transactional: a failed creation changes nothing, consumes no
// handle number, and leaves no part of a resource behind. Sizes are checked
// against the budget before anything is allocated, so no argument (a 4 GiB
// buffer, a texture of the caps' largest extent in every dimension) makes
// the device try to allocate more than its budget. A draw or readPixels whose
// internal allocation fails (the process has less memory than the budget
// promised) is abandoned and counted, never thrown.

#pragma once

#include "RenderBackend/Types.h"

namespace rb
{

class Device
{
public:
	virtual ~Device() {}

	// --- Adapter and capabilities (IDirect3D8) ----------------------------
	virtual const AdapterIdentity &adapterIdentity() const = 0;		// GetAdapterIdentifier
	virtual const Caps &caps() const = 0;							// GetDeviceCaps
	virtual unsigned displayModeCount() const = 0;					// GetAdapterModeCount
	virtual DisplayMode displayMode(unsigned index) const = 0;		// EnumAdapterModes
	virtual DisplayMode currentDisplayMode() const = 0;				// GetAdapterDisplayMode / GetDisplayMode
	/// CheckDeviceFormat: can FORMAT be used with USAGE (USAGE_RENDERTARGET, 0
	/// for a sampled texture) as TYPE.
	virtual bool supportsFormat(Format format, uint32_t usage, TextureType type) const = 0;
	virtual bool supportsDepthFormat(DepthFormat format) const = 0;	// CheckDeviceFormat / CheckDepthStencilMatch

	// --- Device lifetime and presentation (IDirect3DDevice8) ------------
	/// CreateDevice (the first call) and Reset: (re)creates the back buffer and
	/// depth buffer. Resources in POOL_DEFAULT are lost on a reset and must be
	/// re-created by the caller, as in D3D8. The old buffers' memory counts as
	/// free for the new ones (D3D8 releases them first); a reset that fails
	/// keeps the old buffers and changes nothing.
	virtual bool reset(const PresentParams &params) = 0;
	virtual DeviceStatus status() = 0;								// TestCooperativeLevel
	virtual void beginScene() = 0;									// BeginScene
	virtual void endScene() = 0;									// EndScene
	virtual void present() = 0;										// Present
	virtual void setGammaRamp(const GammaRamp &ramp) = 0;			// SetGammaRamp
	/// GetAvailableTextureMem: what the memory budget has left (at most
	/// 0xFFFFFFFF).
	virtual uint32_t availableTextureMemory() const = 0;
	virtual void evictManagedResources() = 0;						// ResourceManagerDiscardBytes(0)

	// --- Resources --------------------------------------------------------
	/// CreateTexture / CreateCubeTexture / CreateVolumeTexture,
	/// CreateRenderTarget, CreateDepthStencilSurface, CreateImageSurface (a
	/// one-level POOL_SYSTEMMEM texture). Returns a null handle on failure:
	/// among others a USAGE_RENDERTARGET texture that is not 2D or of a format
	/// supportsFormat(format, USAGE_RENDERTARGET, ...) refuses, USAGE_DEPTHSTENCIL
	/// with USAGE_RENDERTARGET, a depth-stencil surface that is not 2D or of an
	/// unsupported depth format, a level whose pitch or slice pitch does not fit
	/// in 32 bits, and one the memory budget cannot hold.
	virtual TextureHandle createTexture(const TextureDesc &desc) = 0;
	virtual void destroyTexture(TextureHandle texture) = 0;			// Release
	virtual TextureDesc textureDesc(TextureHandle texture) const = 0;
	virtual uint32_t textureLevels(TextureHandle texture) const = 0;	// GetLevelCount
	/// Width, height, depth of LEVEL (GetLevelDesc / GetDesc).
	virtual Box levelExtent(TextureHandle texture, uint32_t level) const = 0;
	/// LockRect / LockBox of LEVEL of FACE (cube face 0-5, else 0); REGION null
	/// for the whole level. Compressed formats lock whole 4x4 blocks. A level
	/// is locked once at a time: a second lock before the unlock fails (D3D8;
	/// Wine: "already mapped"), as does LOCK_DISCARD | LOCK_READONLY.
	/// While level 0 of the current render target is locked, draws and
	/// clears are not done (D3D8 leaves rendering to a locked surface
	/// undefined; every backend refuses it alike and counts it in its stats'
	/// lockedTargetDraws): the pixels are the lock's until the unlock.
	virtual LockedBox lockTexture(TextureHandle texture, uint32_t level, uint32_t face, const Box *region, uint32_t flags) = 0;
	virtual void unlockTexture(TextureHandle texture, uint32_t level, uint32_t face) = 0;	// UnlockRect / UnlockBox
	/// CopyRects / UpdateTexture: copies level SRCLEVEL's SRCRECT (null: all)
	/// of SRC to DST's DSTLEVEL at (DSTX, DSTY). Formats must match, and the
	/// source and destination must be two surfaces: the same level of the same
	/// texture is refused (another level of it is another surface).
	virtual bool copyTexture(TextureHandle src, uint32_t srcLevel, const Rect *srcRect,
		TextureHandle dst, uint32_t dstLevel, int32_t dstX, int32_t dstY) = 0;
	virtual void setTextureLod(TextureHandle texture, uint32_t lod) = 0;	// SetLOD (managed textures)

	/// CreateVertexBuffer / CreateIndexBuffer: null for a size of 0, a kind
	/// other than Vertex, Index16, Index32, or one the memory budget cannot
	/// hold.
	virtual BufferHandle createBuffer(const BufferDesc &desc) = 0;
	virtual void destroyBuffer(BufferHandle buffer) = 0;
	virtual BufferDesc bufferDesc(BufferHandle buffer) const = 0;
	/// Lock: SIZE 0 locks to the end. LOCK_DISCARD / LOCK_NOOVERWRITE as D3D8;
	/// LOCK_DISCARD | LOCK_READONLY fails. Buffer locks nest (D3D8; Wine
	/// counts them): each unlockBuffer ends the innermost outstanding lock.
	/// At most MAX_BUFFER_LOCKS (16) are outstanding per buffer; a deeper
	/// lock fails (D3D8 has no limit; the engine never nests).
	/// A draw from a buffer with a lock outstanding draws its bytes as they
	/// are (D3D8 leaves them undefined; Wine draws the mapped buffer): each
	/// backend checks and draws the same copy of the draw's indices, so no
	/// write through a lock can make it fetch outside the vertex buffer. (A
	/// draw reading bytes another thread is writing is the caller's race.)
	virtual void *lockBuffer(BufferHandle buffer, uint32_t offset, uint32_t size, uint32_t flags) = 0;
	virtual void unlockBuffer(BufferHandle buffer) = 0;

	/// CreateVertexShader / CreatePixelShader from D3D8 shader tokens
	/// (vs.1.1 / ps.1.1-1.4 bytecode, as the game's .vso/.pso files and
	/// D3DXAssembleShader produce) and, for vertex shaders, the stream
	/// declaration (D3DVSD tokens). A backend without programmable support
	/// returns null and reports version 0 in caps(), and the engine takes its
	/// fixed-function paths.
	///
	/// Each array comes with its length in tokens, and nothing beyond that
	/// length is read: DECLARATIONTOKENS at DECLARATION, FUNCTIONTOKENS at
	/// FUNCTION. An array is valid when it is not null, its length is 1 to
	/// MAX_SHADER_TOKENS, and it ends within that length: a declaration at its
	/// first D3DVSD_END (0xFFFFFFFF; D3DVSD_CONST and D3DVSD extension tokens'
	/// data skipped), a function, which starts with a vertex (0xFFFE....) or
	/// pixel (0xFFFF....) version token, at its first D3DVS_END / D3DPS_END
	/// (0x0000FFFF; the data of comments, and the register and four raw floats
	/// of a D3DSIO_DEF, skipped: instruction tokens are those with bit 31
	/// clear). Tokens after the END are not part
	/// of the shader. Creation fails (null handle) for an invalid array (a
	/// vertex shader needs both: D3D8's null-function declarations, fixed-
	/// function processing of a declared layout, are not supported) and when
	/// the device's memory budget cannot hold the shader.
	///
	/// D3D8 takes the arrays without lengths and reads to their END tokens;
	/// the adapter measures them the same way (Validation.h's parse, up to
	/// MAX_SHADER_TOKENS) over the engine's arrays, which come from shader
	/// files read whole (W3DShaderManager::LoadAndCreateD3DShader) and
	/// D3DXAssembleShader's buffers: the trust D3D8 places in its caller stays
	/// at that one place, and no backend reads past a length.
	virtual ShaderHandle createVertexShader(const uint32_t *declaration, uint32_t declarationTokens,
		const uint32_t *function, uint32_t functionTokens) = 0;
	virtual ShaderHandle createPixelShader(const uint32_t *function, uint32_t functionTokens) = 0;
	virtual void destroyShader(ShaderHandle shader) = 0;			// DeleteVertexShader / DeletePixelShader

	// --- Render targets ---------------------------------------------------
	virtual TextureHandle backBuffer() const = 0;					// GetBackBuffer
	virtual TextureHandle depthBuffer() const = 0;					// GetDepthStencilSurface (the default one)
	/// SetRenderTarget: COLOR's level 0 (a render-target texture, or the back
	/// buffer); DEPTH null for none, else a depth-stencil surface at least
	/// COLOR's size. Anything else is refused and the targets stay as they were.
	virtual void setRenderTarget(TextureHandle color, TextureHandle depth) = 0;
	virtual TextureHandle renderTarget() const = 0;					// GetRenderTarget
	virtual TextureHandle depthStencil() const = 0;
	/// Reads LEVEL 0 of a texture or render target as 8-bit RGBA rows, top row
	/// first (GetFrontBuffer for screenshots; the tests' image hashes): WIDTH
	/// and HEIGHT must be the texture's; RGBA holds WIDTH * HEIGHT * 4 bytes.
	virtual bool readPixels(TextureHandle texture, uint8_t *rgba, uint32_t width, uint32_t height) = 0;

	// --- Fixed-function state ---------------------------------------------
	virtual void setRenderState(RenderState state, uint32_t value) = 0;	// SetRenderState
	virtual uint32_t renderState(RenderState state) const = 0;			// GetRenderState
	virtual void setTextureStageState(uint32_t stage, TextureStageState state, uint32_t value) = 0;
	virtual uint32_t textureStageState(uint32_t stage, TextureStageState state) const = 0;
	virtual void setTexture(uint32_t stage, TextureHandle texture) = 0;	// SetTexture
	virtual void setTransform(TransformState state, const Matrix4 &matrix) = 0;	// SetTransform
	virtual Matrix4 transform(TransformState state) const = 0;			// GetTransform
	virtual void setMaterial(const Material &material) = 0;				// SetMaterial
	virtual void setLight(uint32_t index, const Light &light) = 0;		// SetLight
	virtual void enableLight(uint32_t index, bool enable) = 0;			// LightEnable
	virtual void setClipPlane(uint32_t index, const float plane[4]) = 0;	// SetClipPlane (world space; null refused)
	virtual void setViewport(const Viewport &viewport) = 0;			// SetViewport
	virtual Viewport viewport() const = 0;								// GetViewport

	// --- Programmable state -----------------------------------------------
	/// SetVertexShader with an FVF code (the fixed-function pipeline).
	virtual void setFvf(uint32_t fvf) = 0;
	/// SetVertexShader with a shader handle; a null handle returns to setFvf's.
	/// D3D8 passes both through one DWORD: see setVertexShaderCode below and
	/// vertexShaderCode in Types.h for the encoding that keeps them apart.
	virtual void setVertexShader(ShaderHandle shader) = 0;
	virtual void setPixelShader(ShaderHandle shader) = 0;					// SetPixelShader (null: fixed function)
	/// SetVertexShaderConstant / SetPixelShaderConstant: COUNT registers of 4
	/// floats from REG; refused (nothing of DATA read) when DATA is null or
	/// the range leaves the register file (MAX_VERTEX_SHADER_CONSTANTS,
	/// MAX_PIXEL_SHADER_CONSTANTS).
	virtual void setVertexShaderConstants(uint32_t reg, const float *data, uint32_t count) = 0;
	virtual void setPixelShaderConstants(uint32_t reg, const float *data, uint32_t count) = 0;

	// --- Geometry and drawing ---------------------------------------------
	//
	// A draw is refused as invalid (D3DERR_INVALIDCALL; the software device
	// counts it in stats().invalidDraws, the recorder records geometry 0) when
	// its primitive type is unknown, its count exceeds caps().maxPrimitiveCount,
	// the FVF has no position, the stride is below the FVF's vertex size or
	// above caps().maxStreamStride, the stream is not a vertex buffer or the
	// indices not an index buffer, or the bytes it reads leave their buffer. A
	// count of 0 draws nothing and is not an error (Wine's d3d8: D3D_OK).
	//
	// The bytes a draw of N vertices reads are (N - 1) * stride + the FVF's
	// vertex size: the last vertex's padding is not read. That is the size a
	// vertex buffer range must have, and what a user-pointer draw reads of the
	// caller's memory. D3D8 documents no size for DrawPrimitiveUP; Wine's
	// d3d8 copies N * stride bytes from the pointer, so a caller that also
	// targets other implementations provides that much.
	//
	// An indexed draw reads its COUNT indices from STARTINDEX, and the vertex
	// BASEVERTEXINDEX + index for each: [base + minIndex, + vertexCount) must
	// lie in the vertex buffer (D3D8 checks the range) and so must every
	// indexed vertex, else the draw is refused. An index outside [minIndex,
	// minIndex + vertexCount) is not refused: D3D8 documents the range as the
	// vertices the call uses and leaves others undefined, but its retail
	// runtime passes such indices on and hardware vertex processing reads the
	// vertex they name, so that vertex is read here too, and it is what the
	// recorder's geometry digest covers (the vertices the indices name, not
	// the range).
	virtual void setStreamSource(uint32_t stream, BufferHandle buffer, uint32_t stride) = 0;	// SetStreamSource
	virtual void setIndices(BufferHandle buffer, uint32_t baseVertexIndex) = 0;			// SetIndices
	/// Clear: RECTS null clears the viewport (D3D8 clears the viewport, not the
	/// whole target).
	virtual void clear(uint32_t flags, uint32_t color, float z, uint32_t stencil, const Rect *rects, uint32_t rectCount) = 0;
	virtual void drawPrimitive(PrimitiveType type, uint32_t startVertex, uint32_t primitiveCount) = 0;
	virtual void drawIndexedPrimitive(PrimitiveType type, uint32_t minIndex, uint32_t vertexCount,
		uint32_t startIndex, uint32_t primitiveCount) = 0;
	/// DrawPrimitiveUP: vertices from memory, laid out by the current FVF.
	/// Afterwards stream 0 is unbound (D3D8), whatever became of the draw.
	virtual void drawPrimitiveUP(PrimitiveType type, uint32_t primitiveCount, const void *vertices, uint32_t stride) = 0;
};

/// SetVertexShader(DWORD CODE) as D3D8 takes it: an FVF code, or a shader
/// handle encoded by vertexShaderCode (Types.h). The adapter's one entry point
/// for the engine's DWORD; setFvf and setVertexShader are the split halves.
inline void setVertexShaderCode(Device &device, uint32_t code)
{
	if (isVertexShaderCode(code))
		device.setVertexShader(vertexShaderFromCode(code));
	else
		device.setFvf(code);
}

/// Vertices a draw of COUNT primitives of TYPE consumes (64 bits: three
/// times a 32-bit count does not fit in 32).
uint64_t primitiveVertexCount(PrimitiveType type, uint32_t count);

} // namespace rb
