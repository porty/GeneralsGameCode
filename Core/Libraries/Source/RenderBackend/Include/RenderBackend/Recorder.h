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

// rb::Recorder: a Device that records every call as a line of text and passes
// it on to another Device (or to none). The record is deterministic: handles
// are creation-ordered integers, floats are written as their bit patterns,
// buffer and texture contents are written as FNV-1a 64 digests of the bytes
// unlocked (or, for user-pointer draws, consumed). Each draw also carries a
// digest of the whole fixed-function state it was issued with and is kept as
// a DrawRecord for tests to query. The stream's digest (hash()) is what
// tests pin.

#pragma once

#include "RenderBackend/Device.h"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace rb
{

/// FNV-1a 64 over BYTES, continuing from SEED.
uint64_t fnv1a64(const void *bytes, size_t size, uint64_t seed = 0xcbf29ce484222325ull);

struct DrawRecord
{
	uint32_t sequence;			// index in the stream's lines (counting lines not kept: Recorder::truncated)
	PrimitiveType type;
	uint32_t primitiveCount;
	uint32_t vertexCount;		// vertices referenced (primitiveVertexCount)
	bool indexed, userPointer;
	uint32_t fvf;				// 0 when a vertex shader is bound
	ShaderHandle vertexShader, pixelShader;
	TextureHandle textures[MAX_TEXTURE_STAGES];
	TextureHandle renderTarget;
	TextureHandle depthStencil;
	BufferHandle stream, indices;	// stream 0 and the index buffer bound
	uint32_t stride, baseVertex;
	uint32_t renderStates[RS_COUNT];
	uint32_t stageStates[MAX_TEXTURE_STAGES][TSS_COUNT];
	uint64_t stateDigest;		// the fixed-function state above (targets, shaders, textures, render and stage
								// states) plus transforms, material, enabled lights, viewport, enabled clip planes
	uint64_t geometryDigest;	// the bytes the draw reads: its indices, then each vertex it names in order (an
								// indexed draw: the vertices its indices name, not its minIndex/vertexCount range),
								// the FVF's size of each; 0 for a draw the device refuses (D3DERR_INVALIDCALL) or
								// one without primitives
};

/// The record a Recorder keeps by default (lines and draw records): 64 MiB.
const uint64_t DEFAULT_RECORD_BUDGET = uint64_t(64) << 20;

/// What a Recorder may hold (Recorder.cpp lists every allocation it makes).
struct RecorderLimits
{
	/// Its buffer copies, charged as the target charges buffers
	/// (validate::bufferCharge). Give it at least the target's budget: then it
	/// never refuses a buffer the target would hold.
	uint64_t copyBudget = DEFAULT_MEMORY_BUDGET;
	/// The lines and draw records kept: beyond it the recorder keeps hashing
	/// (hash() stays the digest of the whole stream) but stores no further
	/// line or record, and truncated() says so.
	uint64_t recordBudget = DEFAULT_RECORD_BUDGET;
};

class Recorder : public Device
{
public:
	/// Records and forwards to TARGET (not owned; it must outlive the
	/// recorder). The recorder keeps its own copy of each buffer created
	/// through it (buffer locks hand out that copy and unlocks copy the locked
	/// range to TARGET; DISCARD zero-fills the locked range) and of the state
	/// set through it, re-read from TARGET once at construction and after each
	/// successful reset (D3D8's defaults); draws are digested from the copies.
	/// It never read-locks TARGET and never asks it for state per draw; it
	/// does ask about the call it records (Recorder.cpp lists the queries).
	/// Texture locks are TARGET's own memory: their digest at unlock reads
	/// what the caller left there (a DISCARD lock is zero-filled first).
	///
	/// Memory (Device.h, "Memory"): a buffer copy is allocated, within
	/// LIMITS.copyBudget, before the call reaches TARGET, so that a copy the
	/// recorder cannot make refuses the call without TARGET seeing it (no
	/// handle created, none consumed); a buffer beyond the copy budget is
	/// passed on (TARGET's budget refuses it too when it is no larger) and, if
	/// TARGET creates it anyway, destroyed again and refused. No exception
	/// leaves a Device method: a failed allocation refuses a creation or a
	/// lock (TARGET's lock is undone) or stops the record (truncated()).
	explicit Recorder(Device &target, const RecorderLimits &limits = RecorderLimits());
	~Recorder() override;

	/// The lines and draw records kept (all of them unless truncated()).
	const std::vector<std::string> &lines() const { return m_lines; }
	const std::vector<DrawRecord> &draws() const { return m_draws; }
	/// FNV-1a 64 of every line recorded, each followed by '\n' (kept or not).
	uint64_t hash() const { return m_hash; }
	/// The record reached LIMITS.recordBudget (or an allocation for it failed):
	/// lines and draws hold its beginning only.
	bool truncated() const { return m_truncated; }
	/// What the buffer copies hold of LIMITS.copyBudget.
	uint64_t copyBytes() const;
	/// Writes the lines kept to PATH, a new file (createNew); false when the
	/// record is truncated (the file holds its beginning).
	bool write(const char *path) const;
	/// Empties the record and restarts hash().
	void clearRecord();

	// Device
	const AdapterIdentity &adapterIdentity() const override;
	const Caps &caps() const override;
	unsigned displayModeCount() const override;
	DisplayMode displayMode(unsigned index) const override;
	DisplayMode currentDisplayMode() const override;
	bool supportsFormat(Format format, uint32_t usage, TextureType type) const override;
	bool supportsDepthFormat(DepthFormat format) const override;
	bool reset(const PresentParams &params) override;
	DeviceStatus status() override;
	void beginScene() override;
	void endScene() override;
	void present() override;
	void setGammaRamp(const GammaRamp &ramp) override;
	uint32_t availableTextureMemory() const override;
	void evictManagedResources() override;
	TextureHandle createTexture(const TextureDesc &desc) override;
	void destroyTexture(TextureHandle texture) override;
	TextureDesc textureDesc(TextureHandle texture) const override;
	uint32_t textureLevels(TextureHandle texture) const override;
	Box levelExtent(TextureHandle texture, uint32_t level) const override;
	LockedBox lockTexture(TextureHandle texture, uint32_t level, uint32_t face, const Box *region, uint32_t flags) override;
	void unlockTexture(TextureHandle texture, uint32_t level, uint32_t face) override;
	bool copyTexture(TextureHandle src, uint32_t srcLevel, const Rect *srcRect,
		TextureHandle dst, uint32_t dstLevel, int32_t dstX, int32_t dstY) override;
	void setTextureLod(TextureHandle texture, uint32_t lod) override;
	BufferHandle createBuffer(const BufferDesc &desc) override;
	void destroyBuffer(BufferHandle buffer) override;
	BufferDesc bufferDesc(BufferHandle buffer) const override;
	void *lockBuffer(BufferHandle buffer, uint32_t offset, uint32_t size, uint32_t flags) override;
	void unlockBuffer(BufferHandle buffer) override;
	ShaderHandle createVertexShader(const uint32_t *declaration, uint32_t declarationTokens, const uint32_t *function,
		uint32_t functionTokens) override;
	ShaderHandle createPixelShader(const uint32_t *function, uint32_t functionTokens) override;
	void destroyShader(ShaderHandle shader) override;
	TextureHandle backBuffer() const override;
	TextureHandle depthBuffer() const override;
	void setRenderTarget(TextureHandle color, TextureHandle depth) override;
	TextureHandle renderTarget() const override;
	TextureHandle depthStencil() const override;
	bool readPixels(TextureHandle texture, uint8_t *rgba, uint32_t width, uint32_t height) override;
	void setRenderState(RenderState state, uint32_t value) override;
	uint32_t renderState(RenderState state) const override;
	void setTextureStageState(uint32_t stage, TextureStageState state, uint32_t value) override;
	uint32_t textureStageState(uint32_t stage, TextureStageState state) const override;
	void setTexture(uint32_t stage, TextureHandle texture) override;
	void setTransform(TransformState state, const Matrix4 &matrix) override;
	Matrix4 transform(TransformState state) const override;
	void setMaterial(const Material &material) override;
	void setLight(uint32_t index, const Light &light) override;
	void enableLight(uint32_t index, bool enable) override;
	void setClipPlane(uint32_t index, const float plane[4]) override;
	void setViewport(const Viewport &viewport) override;
	Viewport viewport() const override;
	void setFvf(uint32_t fvf) override;
	void setVertexShader(ShaderHandle shader) override;
	void setPixelShader(ShaderHandle shader) override;
	void setVertexShaderConstants(uint32_t reg, const float *data, uint32_t count) override;
	void setPixelShaderConstants(uint32_t reg, const float *data, uint32_t count) override;
	void setStreamSource(uint32_t stream, BufferHandle buffer, uint32_t stride) override;
	void setIndices(BufferHandle buffer, uint32_t baseVertexIndex) override;
	void clear(uint32_t flags, uint32_t color, float z, uint32_t stencil, const Rect *rects, uint32_t rectCount) override;
	void drawPrimitive(PrimitiveType type, uint32_t startVertex, uint32_t primitiveCount) override;
	void drawIndexedPrimitive(PrimitiveType type, uint32_t minIndex, uint32_t vertexCount,
		uint32_t startIndex, uint32_t primitiveCount) override;
	void drawPrimitiveUP(PrimitiveType type, uint32_t primitiveCount, const void *vertices, uint32_t stride) override;

private:
	struct Impl;
	void line(const char *fmt, ...)
#if defined(__GNUC__)
		__attribute__((format(printf, 2, 3)))
#endif
		;
	/// Records the draw just written to the stream; returns its state digest.
	uint64_t recordDraw(PrimitiveType type, uint32_t primitiveCount, bool indexed, bool userPointer, uint64_t geometryDigest);
	/// Room in the record for BYTES more (false, and truncated, beyond it).
	bool recordRoom(uint64_t bytes);

	Device &m_target;
	RecorderLimits m_limits;
	std::unique_ptr<Impl> m_impl;
	std::vector<std::string> m_lines;
	std::vector<DrawRecord> m_draws;
	uint64_t m_hash = 0xcbf29ce484222325ull;
	uint32_t m_lineCount = 0;		// lines recorded, kept or not (DrawRecord::sequence)
	uint64_t m_recordBytes = 0;		// what m_lines and m_draws are charged
	bool m_truncated = false;
};

// ---------------------------------------------------------------------------
// Images

/// FNV-1a 64 of an 8-bit RGBA image (its width and height first, little endian).
uint64_t imageHash(const uint8_t *rgba, uint32_t width, uint32_t height);
/// Writes the RGB of an 8-bit RGBA image as a binary PPM (P6), as a new file
/// (createNew).
bool writePpm(const char *path, const uint8_t *rgba, uint32_t width, uint32_t height);
/// Opens PATH as a new file for writing: whatever is at PATH (a file, or a
/// link, which is removed itself, not its target) is removed first and the
/// file created exclusively, so a link planted at an output name is never
/// written through. Null on failure.
FILE *createNew(const char *path, bool binary);

} // namespace rb
