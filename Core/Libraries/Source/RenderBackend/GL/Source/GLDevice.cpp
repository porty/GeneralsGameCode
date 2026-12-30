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


// The OpenGL 3.3 core backend (RenderBackend/GL.h): rb::Device on a GL
// context created through SDL3.
//
// What is decided on the CPU, exactly as SoftwareDevice.cpp decides it (the
// code below follows it method by method): every argument check (Validation.h
// for draws and shader tokens), creation rules and handle numbers, the memory
// budget's charges (textureCharge is the software device's), default states,
// lock rules, bindings and what a destroy unbinds, the eye-space lights, the
// world-view-projection product and the normal matrix. What GL does: vertex
// processing and the pixel stage in generated GLSL (GLShaderGen.cpp),
// rasterization, sampling, depth, stencil and blending.
//
// Conventions: GL's window y equals D3D's screen y (row 0 of every render
// target is D3D's top row, as in the CPU storage, so textures, read-back and
// render-to-texture need no flip); GL samples pixels at +0.5, so the vertex
// programs shift by half a pixel and flip y themselves. With ARB_clip_control
// the 0..1 depth range is GL's own (glClipControl(GL_LOWER_LEFT,
// GL_ZERO_TO_ONE)); without it the vertex programs map z to GL's -w..w.
// (An upper-left origin would flip y too, but Mesa's rasterizer then gives
// the pixel centres on a top edge away: measured, render_backend_gl.cpp.) The viewport is applied in the vertex program against a GL
// viewport covering the whole target, and the scissor is D3D's viewport
// within the target (SoftwareDevice.cpp's viewportRect), so any 32-bit
// viewport maps as D3D8 maps it.

#include "RenderBackend/GL.h"

#include "RenderBackend/DetMath.h"
#include "GLApi.h"
#include "GLShaderGen.h"
#include "Texels.h"
#include "Validation.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <exception>
#include <map>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <vector>

namespace rb
{
namespace
{

using namespace gl;

inline float asFloat(uint32_t v) { float f; std::memcpy(&f, &v, 4); return f; }
inline uint32_t asBits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }
inline void colorFromArgb(uint32_t argb, float c[4])
{
	c[0] = float((argb >> 16) & 0xff) * (1.0f / 255.0f);
	c[1] = float((argb >> 8) & 0xff) * (1.0f / 255.0f);
	c[2] = float(argb & 0xff) * (1.0f / 255.0f);
	c[3] = float(argb >> 24) * (1.0f / 255.0f);
}

/// How a texture's texels live in GL.
struct Storage
{
	GLenum internal = GL_RGBA8;
	GLenum format = GL_RGBA, type = GL_UNSIGNED_BYTE;	// of uploads and read-backs
	bool native = false;		// the CPU storage's bytes are GL's format/type as they are
	bool compressed = false;	// S3TC: the CPU storage's blocks as they are
	bool floats = false;		// decoded into RGBA32F (the signed bump formats)
	bool alphaOne = false;		// no alpha in the format: sampled as 1, never written
};

struct Level
{
	uint32_t width, height, depth;
	uint32_t pitch, slicePitch;
	std::vector<uint8_t> bytes;	// the CPU storage: what a lock hands out
	bool locked;
	bool cpuDirty;				// the CPU storage is newer than GL's copy (upload before GL reads or writes it)
	bool gpuDirty;				// GL's copy is newer (render targets: read back before the CPU reads it)
};

struct Texture
{
	TextureDesc desc;
	uint32_t faces;
	uint32_t levelCount;
	std::vector<Level> levels;	// face * levelCount + level
	uint32_t lod;
	bool isDepth;
	bool renderTarget;
	uint64_t charge;
	Storage storage;
	GLenum target = GL_TEXTURE_2D;
	GLuint name = 0;			// a texture, or a depth surface's renderbuffer (GL_TEXTURE_BASE_LEVEL stays 0: MAXMIPLEVEL and SetLOD are per stage, in the programs)

	Level &level(uint32_t face, uint32_t l) { return levels[face * levelCount + l]; }
};

struct Buffer
{
	BufferDesc desc;
	std::vector<uint8_t> bytes;
	uint32_t locks;
	struct Lock { uint32_t offset, size, flags; } stack[MAX_BUFFER_LOCKS];
	GLuint name = 0;
	// Written since GL's copy (closed locks), uploaded once no lock is
	// outstanding (an outstanding lock's bytes may still be written, perhaps
	// on another thread: Device.h) or before a draw reads the buffer.
	uint32_t dirtyBegin = 0, dirtyEnd = 0;
	bool orphan = false;	// a DISCARD lock closed: the whole storage again, orphaning GL's
	void markDirty(uint32_t offset, uint32_t size)
	{
		if (!size)
			return;
		if (dirtyBegin == dirtyEnd)
			dirtyBegin = offset, dirtyEnd = offset + size;
		else
			dirtyBegin = std::min(dirtyBegin, offset), dirtyEnd = std::max(dirtyEnd, offset + size);
	}
};

struct Shader
{
	bool pixel;
	std::vector<uint32_t> tokens;
};

const uint64_t kHandleSlot = sizeof(void *);
inline bool arrayFits(uint64_t count, uint64_t size) { return count <= uint64_t(PTRDIFF_MAX) / size; }

/// SoftwareDevice.cpp's textureCharge, the same numbers: the level storage
/// and, per texel, 16 bytes, which here hold GL's copy (4 bytes a texel in
/// RGBA8, 16 in RGBA32F, less compressed) where the software device keeps its
/// decoded cache. Equal charges make equal refusals.
bool textureCharge(const TextureDesc &desc, bool isDepth, uint32_t faces, uint64_t limit, uint64_t &charge)
{
	uint64_t total = validate::RESOURCE_OVERHEAD;
	if (isDepth)
	{
		const uint64_t pixels = uint64_t(desc.width) * desc.height;
		if (!arrayFits(pixels, sizeof(uint32_t)) || !validate::addProduct(total, pixels, sizeof(uint32_t) + sizeof(uint8_t), limit))
			return false;
		charge = total;
		return true;
	}
	const uint64_t unitBytes = formatBytes(desc.format);
	const bool compressed = formatIsCompressed(desc.format);
	// The software device's per-texel cache entry and level record (its
	// SoftwareDevice.cpp Level: the same members, so the same size).
	struct SoftwareLevel { uint32_t extent[5]; std::vector<uint8_t> bytes; std::vector<Texel> decoded; bool valid, locked; };
	const uint64_t texelBytes = sizeof(Texel), levelRecord = sizeof(SoftwareLevel);
	for (uint32_t l = 0; l < desc.levels; ++l)
	{
		const uint64_t w = std::max(1u, desc.width >> l), h = std::max(1u, desc.height >> l), d = std::max(1u, desc.depth >> l);
		const uint64_t pitch = (compressed ? (w + 3) / 4 : w) * unitBytes;
		const uint64_t rows = compressed ? (h + 3) / 4 : h;
		if (pitch > 0xffffffffu || rows > 0xffffffffu / pitch)
			return false;
		if (!arrayFits(pitch * rows, 1) || d > uint64_t(PTRDIFF_MAX) / (pitch * rows) || !arrayFits(w * h, texelBytes)
			|| d > uint64_t(PTRDIFF_MAX) / texelBytes / (w * h))
			return false;
		if (!validate::addProduct(total, pitch * rows, d * faces, limit)
			|| !validate::addProduct(total, w * h, d * faces * texelBytes, limit)
			|| !validate::addProduct(total, levelRecord, faces, limit))
			return false;
	}
	charge = total;
	return true;
}

inline unsigned ttffCount(uint32_t flags)
{
	const uint32_t c = flags & 0xff;
	return c <= 4 ? c : 0;
}

bool renderable(const Texture *t)
{
	return t && !t->isDepth && t->desc.type == TextureType::Texture2D && (t->desc.usage & USAGE_RENDERTARGET)
		&& canEncode(t->desc.format) && !t->levels.empty();
}

GLenum glCompare(uint32_t f)
{
	switch (f)
	{
	case CMP_NEVER: return GL_NEVER;
	case CMP_LESS: return GL_LESS;
	case CMP_EQUAL: return GL_EQUAL;
	case CMP_LESSEQUAL: return GL_LEQUAL;
	case CMP_GREATER: return GL_GREATER;
	case CMP_NOTEQUAL: return GL_NOTEQUAL;
	case CMP_GREATEREQUAL: return GL_GEQUAL;
	default: return GL_ALWAYS;	// SoftwareDevice.cpp's compare: unknown passes
	}
}

GLenum glStencilOp(uint32_t op)
{
	switch (op)
	{
	case STENCILOP_ZERO: return GL_ZERO;
	case STENCILOP_REPLACE: return GL_REPLACE;
	case STENCILOP_INCRSAT: return GL_INCR;
	case STENCILOP_DECRSAT: return GL_DECR;
	case STENCILOP_INVERT: return GL_INVERT;
	case STENCILOP_INCR: return GL_INCR_WRAP;
	case STENCILOP_DECR: return GL_DECR_WRAP;
	default: return GL_KEEP;
	}
}

/// A D3D blend factor for the colour (and, but for SRCALPHASAT, the alpha).
GLenum glBlend(uint32_t f, bool source)
{
	switch (f)
	{
	case BLEND_ZERO: return GL_ZERO;
	case BLEND_ONE: return GL_ONE;
	case BLEND_SRCCOLOR: return GL_SRC_COLOR;
	case BLEND_INVSRCCOLOR: return GL_ONE_MINUS_SRC_COLOR;
	case BLEND_SRCALPHA: return GL_SRC_ALPHA;
	case BLEND_INVSRCALPHA: return GL_ONE_MINUS_SRC_ALPHA;
	case BLEND_DESTALPHA: return GL_DST_ALPHA;
	case BLEND_INVDESTALPHA: return GL_ONE_MINUS_DST_ALPHA;
	case BLEND_DESTCOLOR: return GL_DST_COLOR;
	case BLEND_INVDESTCOLOR: return GL_ONE_MINUS_DST_COLOR;
	case BLEND_SRCALPHASAT: return GL_SRC_ALPHA_SATURATE;
	case BLEND_BOTHSRCALPHA: return source ? GL_SRC_ALPHA : GL_ONE_MINUS_SRC_ALPHA;
	case BLEND_BOTHINVSRCALPHA: return source ? GL_ONE_MINUS_SRC_ALPHA : GL_SRC_ALPHA;
	default: return GL_ONE;	// SoftwareDevice.cpp's blendFactor: unknown is ONE
	}
}

GLenum glAddress(uint32_t a, bool mirrorOnce)
{
	switch (a)
	{
	case TADDRESS_MIRROR: return GL_MIRRORED_REPEAT;
	case TADDRESS_CLAMP: return GL_CLAMP_TO_EDGE;
	case TADDRESS_BORDER: return GL_CLAMP_TO_BORDER;
	case TADDRESS_MIRRORONCE: return mirrorOnce ? GL_MIRROR_CLAMP_TO_EDGE : GL_MIRRORED_REPEAT;
	default: return GL_REPEAT;
	}
}

GLenum glPrimitive(PrimitiveType t)
{
	switch (t)
	{
	case PT_POINTLIST: return GL_POINTS;
	case PT_LINELIST: return GL_LINES;
	case PT_LINESTRIP: return GL_LINE_STRIP;
	case PT_TRIANGLESTRIP: return GL_TRIANGLE_STRIP;
	case PT_TRIANGLEFAN: return GL_TRIANGLE_FAN;
	default: return GL_TRIANGLES;
	}
}

struct Program
{
	GLuint id = 0;
	bool ok = false;
	enum Uniform
	{
		U_WV, U_WVP, U_WORLD, U_NORMALMAT, U_TEXMAT, U_VP, U_TARGET, U_TEXSIZE, U_LODBIAS, U_BASE, U_CLIPPLANE, U_MATDIFFUSE, U_MATAMBIENT, U_MATSPECULAR,
		U_MATEMISSIVE, U_AMBIENT, U_POWER, U_LIGHTPOS, U_LIGHTDIR, U_LIGHTSPOT, U_LIGHTDIFFUSE, U_LIGHTSPECULAR,
		U_LIGHTAMBIENT, U_LIGHTATT, U_FOGPARAMS, U_POINT, U_POINTSCALE, U_TFACTOR, U_FOGCOLOR, U_ALPHAREF, U_ZBIAS,
		U_BUMP, U_BUMPL, U_COUNT
	};
	GLint loc[U_COUNT];
};

const char *const kUniformNames[Program::U_COUNT] = { "u_wv", "u_wvp", "u_world", "u_normalMat", "u_texMat", "u_vp", "u_target",
	"u_texSize", "u_lodBias", "u_base",
	"u_clipPlane", "u_matDiffuse", "u_matAmbient", "u_matSpecular", "u_matEmissive", "u_ambient", "u_power",
	"u_lightPos", "u_lightDir", "u_lightSpot", "u_lightDiffuse", "u_lightSpecular", "u_lightAmbient", "u_lightAtt",
	"u_fogParams", "u_point", "u_pointScale", "u_tfactor", "u_fogColor", "u_alphaRef", "u_zbias", "u_bump", "u_bumpL" };

/// The texture unit uploads and read-backs bind to (the stages use 0-7, their
/// magnification samplers 8-15: GL 3.3 has at least 16 fragment units and 48
/// combined, so 16 is never sampled).
const GLenum kScratchUnit = GL_TEXTURE0 + 16;
const size_t kMaxMessages = 64;

void *lookupProc(const char *name) { return reinterpret_cast<void *>(SDL_GL_GetProcAddress(name)); }

class GLDeviceImpl final : public GLDevice
{
public:
	GLDeviceImpl(const GLDeviceOptions &options, uint64_t budget) : m_options(options), m_budget(budget) {}
	~GLDeviceImpl() override;

	/// The context, the entry points, the caps; then the first reset. WHY
	/// says what failed.
	bool create(uint32_t width, uint32_t height, const Caps *caps, std::string &why);
	/// SDL's attributes for the context (RESETNOTIFICATION: ask for driver
	/// reset reports).
	void setContextAttributes(bool resetNotification);
	/// The context on m_window, its entry points and the device's own GL
	/// objects; contextDown deletes them and the context (and every
	/// resource's GL name; their CPU storage stays).
	bool contextUp(std::string &why);
	void contextDown();
	/// A lost context replaced: contextDown, contextUp, every resource's GL
	/// object again from its CPU storage.
	bool recover();

	// --- GLDevice ---
	const GLStats &stats() const override { m_stats.glErrors = m_gl.errors; return m_stats; }
	void resetStats() override { std::memset(&m_stats, 0, sizeof(m_stats)); m_gl.errors = 0; }
	uint32_t presentedFrames() const override { return m_frames; }
	SoftwareBindings bindings() const override
	{
		SoftwareBindings b = {};
		std::memcpy(b.textures, m_stageTexture, sizeof(b.textures));
		b.renderTarget = m_renderTarget;
		b.depthStencil = m_depthStencil;
		b.stream = m_stream;
		b.indices = m_indices;
		b.stride = m_stride;
		b.baseVertex = m_baseVertex;
		b.fvf = m_fvf;
		b.vertexShader = m_vertexShader;
		b.pixelShader = m_pixelShader;
		return b;
	}
	uint64_t memoryBudget() const override { return m_budget; }
	uint64_t memoryUsed() const override { return m_used; }
	std::string renderer() const override { return m_renderer; }
	std::string version() const override { return m_version; }
	bool usesClipControl() const override { return m_clipControl; }
	bool usesNativeDxt() const override { return m_nativeDxt; }
	/// Granted by the driver and glGetGraphicsResetStatus there to ask with.
	bool usesResetNotification() const override { return m_resetNotification && m_gl.GetGraphicsResetStatus.loaded(); }
	size_t programCount() const override { return m_programs.size(); }
	std::vector<std::string> messages() const override { return std::vector<std::string>(m_messages.begin(), m_messages.end()); }
	void finish() override
	{
		if (m_glLost)
			return;
		current();
		m_gl.Finish();
	}
	void injectAllocationFailure(uint32_t skip) override { m_allocationFailureIn = int64_t(skip); }
	/// Test-only (injectAllocationFailure): throws where an allocation of
	/// program creation could.
	void allocationPoint()
	{
		if (m_allocationFailureIn >= 0 && m_allocationFailureIn-- == 0)
			throw std::bad_alloc();
	}
	void injectProgramLog(const std::string &log) override { m_injectedProgramLog = log; }
	void injectGLError(const char *function, uint32_t skip) override
	{
		m_injectName = function ? function : "";
		m_gl.injectName = m_injectName.c_str();
		m_gl.injectSkip = skip;
	}

	// --- Adapter ---
	const AdapterIdentity &adapterIdentity() const override { return m_adapter; }
	const Caps &caps() const override { return m_caps; }
	unsigned displayModeCount() const override { return 1; }
	DisplayMode displayMode(unsigned) const override { return currentDisplayMode(); }
	DisplayMode currentDisplayMode() const override
	{
		DisplayMode m = { m_params.backBufferWidth, m_params.backBufferHeight, 60, m_params.backBufferFormat };
		return m;
	}
	bool supportsFormat(Format format, uint32_t usage, TextureType type) const override
	{
		if (format == FMT_UNKNOWN || format >= FMT_COUNT)
			return false;
		if (usage & USAGE_RENDERTARGET)
			return type == TextureType::Texture2D && canEncode(format);
		if (type != TextureType::Texture2D && formatIsCompressed(format))
			return type == TextureType::Cube;
		return true;
	}
	bool supportsDepthFormat(DepthFormat format) const override
	{
		return format == ZFMT_D24S8 || format == ZFMT_D24X8 || format == ZFMT_D16 || format == ZFMT_D32 || format == ZFMT_D16_LOCKABLE;
	}

	// --- Lifetime (SoftwareDevice.cpp's reset, step for step) ---
	bool reset(const PresentParams &params) override
	{
		// A refused reset changes nothing (Device.h): the parameters first, so
		// that a lost device stays lost; the device is OK again only when the
		// whole reset succeeded.
		if (params.backBufferWidth == 0 || params.backBufferHeight == 0 || !canEncode(params.backBufferFormat)
			|| (params.depthFormat != ZFMT_UNKNOWN && !supportsDepthFormat(params.depthFormat)))
			return false;
		if (m_glLost && !recover())
			return false;
		TextureDesc color = {};
		color.type = TextureType::Texture2D;
		color.width = params.backBufferWidth;
		color.height = params.backBufferHeight;
		color.depth = 1;
		color.levels = 1;
		color.format = params.backBufferFormat;
		color.usage = USAGE_RENDERTARGET;
		uint64_t credit = 0;
		for (TextureHandle old : { m_backBuffer, m_depthBuffer })
			if (const Texture *t = tex(old))
				credit += t->charge;
		m_used -= credit;
		const TextureHandle newColor = createTexture(color);
		TextureHandle newDepth = { 0 };
		if (newColor.valid() && params.depthFormat != ZFMT_UNKNOWN)
		{
			TextureDesc depth = color;
			depth.format = FMT_UNKNOWN;
			depth.depthFormat = params.depthFormat;
			depth.usage = USAGE_DEPTHSTENCIL;
			newDepth = createTexture(depth);
			if (!newDepth.valid())
				discardNewTexture(newColor);
		}
		m_used += credit;
		if (!newColor.valid() || (params.depthFormat != ZFMT_UNKNOWN && !newDepth.valid()))
			return false;
		if (m_backBuffer.valid())
			destroyTexture(m_backBuffer);
		if (m_depthBuffer.valid())
			destroyTexture(m_depthBuffer);
		m_params = params;
		m_backBuffer = newColor;
		m_depthBuffer = newDepth;
		m_renderTarget = m_backBuffer;
		m_depthStencil = m_depthBuffer;
		setDefaultState();
		m_lost = false;
		return true;
	}
	/// D3D8's TestCooperativeLevel: a driver reset (reported on a context
	/// with reset notification, or simulated by loseContext) makes the
	/// device lost until reset() rebuilds it (D3DERR_DEVICENOTRESET: it can
	/// be reset at once).
	DeviceStatus status() override
	{
		if (!m_lost && m_resetNotification && m_gl.GetGraphicsResetStatus.loaded())
		{
			current();
			if (m_gl.GetGraphicsResetStatus() != GL_NO_ERROR)
			{
				m_lost = m_glLost = true;
				note("the GL context was reset by the driver");
			}
		}
		return m_lost ? STATUS_NOT_RESET : STATUS_OK;
	}
	void loseContext() override { m_lost = m_glLost = true; }
	void hideEntryPointForTest(const char *function) override { m_hiddenEntryPoint = function ? function : ""; }
	void betweenIndexReadsForTest(void (*hook)(void *), void *user) override
	{
		m_betweenIndexReads = hook;
		m_betweenIndexReadsUser = user;
	}
	void uploadLockedForTest(TextureHandle h) override
	{
		Texture *t = tex(h);
		if (!t || t->isDepth || m_glLost)
			return;
		current();
		for (uint32_t f = 0; f < t->faces; ++f)
			for (uint32_t l = 0; l < t->levelCount; ++l)
				uploadLevel(*t, f, l);
	}
	void beginScene() override {}
	void endScene() override {}
	void present() override;
	void setGammaRamp(const GammaRamp &ramp) override { m_gamma = ramp; }
	uint32_t availableTextureMemory() const override { return uint32_t(std::min<uint64_t>(m_budget - m_used, 0xffffffffu)); }
	uint64_t room() const { return m_budget - m_used; }
	void evictManagedResources() override {}

	// --- Textures ---
	TextureHandle createTexture(const TextureDesc &descIn) override;
	void discardNewTexture(TextureHandle h)
	{
		if (h.id + 1 == m_textures.size() && m_textures.back())
		{
			m_used -= m_textures.back()->charge + kHandleSlot;
			releaseGL(*m_textures.back());
			m_textures.pop_back();
		}
		else
			destroyTexture(h);
	}
	Texture *tex(TextureHandle h) const { return h.id < m_textures.size() ? m_textures[h.id].get() : nullptr; }
	void destroyTexture(TextureHandle h) override
	{
		if (h.id == 0)
			return;
		for (uint32_t s = 0; s < MAX_TEXTURE_STAGES; ++s)
			if (m_stageTexture[s] == h)
				m_stageTexture[s] = TextureHandle{ 0 };
		if (m_renderTarget == h)
			m_renderTarget = m_backBuffer == h ? TextureHandle{ 0 } : m_backBuffer;
		if (m_depthStencil == h)
			m_depthStencil = TextureHandle{ 0 };
		if (h.id < m_textures.size() && m_textures[h.id])
		{
			m_used -= m_textures[h.id]->charge;
			releaseGL(*m_textures[h.id]);
			m_textures[h.id].reset();
		}
	}
	TextureDesc textureDesc(TextureHandle h) const override { Texture *t = tex(h); return t ? t->desc : TextureDesc(); }
	uint32_t textureLevels(TextureHandle h) const override { Texture *t = tex(h); return t ? t->desc.levels : 0; }
	Box levelExtent(TextureHandle h, uint32_t level) const override
	{
		Box b = {};
		Texture *t = tex(h);
		if (t && level < t->desc.levels)
		{
			b.right = std::max(1u, t->desc.width >> level);
			b.bottom = std::max(1u, t->desc.height >> level);
			b.back = std::max(1u, t->desc.depth >> level);
		}
		return b;
	}
	LockedBox lockTexture(TextureHandle h, uint32_t level, uint32_t face, const Box *region, uint32_t flags) override;
	void unlockTexture(TextureHandle h, uint32_t level, uint32_t face) override
	{
		Texture *t = tex(h);
		if (t && !t->isDepth && level < t->levelCount && face < t->faces)
		{
			Level &lv = t->level(face, level);
			// The caller wrote through the pointer (from any thread) until now:
			// GL's copy is refreshed when GL next uses the level.
			if (lv.locked)
				lv.cpuDirty = true;
			lv.locked = false;
		}
	}
	bool copyTexture(TextureHandle src, uint32_t srcLevel, const Rect *srcRect, TextureHandle dst, uint32_t dstLevel, int32_t dstX, int32_t dstY) override;
	void setTextureLod(TextureHandle h, uint32_t lod) override
	{
		if (Texture *t = tex(h))
			t->lod = std::min(lod, t->desc.levels - 1);
	}

	// --- Buffers ---
	BufferHandle createBuffer(const BufferDesc &desc) override;
	Buffer *buf(BufferHandle h) const { return h.id < m_buffers.size() ? m_buffers[h.id].get() : nullptr; }
	void destroyBuffer(BufferHandle h) override
	{
		if (h.id == 0)
			return;
		if (m_stream == h)
			m_stream = BufferHandle{ 0 };
		if (m_indices == h)
			m_indices = BufferHandle{ 0 };
		if (h.id < m_buffers.size() && m_buffers[h.id])
		{
			m_used -= validate::bufferCharge(m_buffers[h.id]->desc);
			if (m_buffers[h.id]->name && !m_glLost)	// lost: the name dies with the context
			{
				current();
				m_gl.DeleteBuffers(1, &m_buffers[h.id]->name);
			}
			m_buffers[h.id].reset();
		}
	}
	BufferDesc bufferDesc(BufferHandle h) const override { Buffer *b = buf(h); return b ? b->desc : BufferDesc(); }
	void *lockBuffer(BufferHandle h, uint32_t offset, uint32_t size, uint32_t flags) override
	{
		Buffer *b = buf(h);
		if (!b || offset > b->desc.size || (size && size > b->desc.size - offset)
			|| (flags & (LOCK_DISCARD | LOCK_READONLY)) == (LOCK_DISCARD | LOCK_READONLY) || b->locks >= MAX_BUFFER_LOCKS)
			return nullptr;
		b->stack[b->locks] = Buffer::Lock{ offset, size ? size : b->desc.size - offset, flags };
		++b->locks;
		return b->bytes.data() + offset;
	}
	void unlockBuffer(BufferHandle h) override;

	// --- Shaders: kept, never executed (caps report version 0) ---
	ShaderHandle createVertexShader(const uint32_t *declaration, uint32_t declarationCount, const uint32_t *function,
		uint32_t functionCount) override
	{
		uint32_t length = 0;
		if (!validate::declarationTokens(declaration, declarationCount, length))
			return ShaderHandle{ 0 };
		return makeShader(false, function, functionCount);
	}
	ShaderHandle createPixelShader(const uint32_t *function, uint32_t functionCount) override
	{
		return makeShader(true, function, functionCount);
	}
	ShaderHandle makeShader(bool pixel, const uint32_t *function, uint32_t count)
	{
		uint32_t length = 0;
		if (!validate::functionTokens(function, count, pixel, length))
			return ShaderHandle{ 0 };
		const uint64_t charge = shaderCharge(length);
		if (charge + kHandleSlot > room())
		{
			++m_stats.budgetRefusals;
			return ShaderHandle{ 0 };
		}
		try
		{
			std::unique_ptr<Shader> s(new Shader);
			s->pixel = pixel;
			s->tokens.assign(function, function + length);
			m_shaders.push_back(std::move(s));
		}
		catch (const std::exception &)
		{
			++m_stats.allocationFailures;
			return ShaderHandle{ 0 };
		}
		m_used += charge + kHandleSlot;
		return ShaderHandle{ uint32_t(m_shaders.size() - 1) };
	}
	static uint64_t shaderCharge(size_t tokens) { return uint64_t(tokens) * 4 + validate::RESOURCE_OVERHEAD; }
	void destroyShader(ShaderHandle h) override
	{
		if (h.id && h.id < m_shaders.size() && m_shaders[h.id])
		{
			m_used -= shaderCharge(m_shaders[h.id]->tokens.size());
			m_shaders[h.id].reset();
		}
		if (m_vertexShader == h)
			m_vertexShader = ShaderHandle{ 0 };
		if (m_pixelShader == h)
			m_pixelShader = ShaderHandle{ 0 };
	}

	// --- Render targets ---
	TextureHandle backBuffer() const override { return m_backBuffer; }
	TextureHandle depthBuffer() const override { return m_depthBuffer; }
	void setRenderTarget(TextureHandle color, TextureHandle depth) override
	{
		Texture *c = tex(color);
		if (!renderable(c))
			return;
		Texture *d = tex(depth);
		if (depth.valid() && (!d || !d->isDepth || d->desc.width < c->desc.width || d->desc.height < c->desc.height))
			return;
		m_renderTarget = color;
		m_depthStencil = depth;
		Viewport vp = { 0, 0, c->desc.width, c->desc.height, 0.0f, 1.0f };
		m_viewport = vp;
	}
	TextureHandle renderTarget() const override { return m_renderTarget; }
	TextureHandle depthStencil() const override { return m_depthStencil; }
	bool readPixels(TextureHandle h, uint8_t *rgba, uint32_t width, uint32_t height) override;

	// --- Fixed-function state (kept; applied at the next draw) ---
	void setRenderState(RenderState state, uint32_t value) override { if (state < RS_COUNT) m_rs[state] = value; }
	uint32_t renderState(RenderState state) const override { return state < RS_COUNT ? m_rs[state] : 0; }
	void setTextureStageState(uint32_t stage, TextureStageState state, uint32_t value) override
	{
		if (stage < MAX_TEXTURE_STAGES && state < TSS_COUNT)
			m_tss[stage][state] = value;
	}
	uint32_t textureStageState(uint32_t stage, TextureStageState state) const override
	{
		return stage < MAX_TEXTURE_STAGES && state < TSS_COUNT ? m_tss[stage][state] : 0;
	}
	void setTexture(uint32_t stage, TextureHandle h) override { if (stage < MAX_TEXTURE_STAGES) m_stageTexture[stage] = h; }
	Matrix4 *transformSlot(TransformState state)
	{
		if (state == TS_WORLD) return &m_world;
		if (state == TS_VIEW) return &m_view;
		if (state == TS_PROJECTION) return &m_projection;
		if (state >= TS_TEXTURE0 && state <= TS_TEXTURE7) return &m_textureMatrix[state - TS_TEXTURE0];
		return nullptr;
	}
	void setTransform(TransformState state, const Matrix4 &m) override
	{
		if (Matrix4 *slot = transformSlot(state))
			*slot = m;
	}
	Matrix4 transform(TransformState state) const override
	{
		Matrix4 *slot = const_cast<GLDeviceImpl *>(this)->transformSlot(state);
		return slot ? *slot : Matrix4::identity();
	}
	void setMaterial(const Material &m) override { m_material = m; }
	void setLight(uint32_t index, const Light &l) override { if (index < MAX_LIGHTS) m_lights[index] = l; }
	void enableLight(uint32_t index, bool enable) override { if (index < MAX_LIGHTS) m_lightEnabled[index] = enable; }
	void setClipPlane(uint32_t index, const float plane[4]) override
	{
		if (index < MAX_CLIP_PLANES && plane)
			std::memcpy(m_clipPlanes[index], plane, sizeof(m_clipPlanes[index]));
	}
	void setViewport(const Viewport &vp) override { m_viewport = vp; }
	Viewport viewport() const override { return m_viewport; }
	void setFvf(uint32_t fvf) override { m_fvf = fvf; m_vertexShader = ShaderHandle{ 0 }; }
	void setVertexShader(ShaderHandle h) override { m_vertexShader = h; }
	void setPixelShader(ShaderHandle h) override { m_pixelShader = h; }
	void setVertexShaderConstants(uint32_t, const float *, uint32_t) override {}
	void setPixelShaderConstants(uint32_t, const float *, uint32_t) override {}
	void setStreamSource(uint32_t stream, BufferHandle h, uint32_t stride) override
	{
		if (stream == 0)
			m_stream = h, m_stride = stride;
	}
	void setIndices(BufferHandle h, uint32_t base) override { m_indices = h; m_baseVertex = base; }

	void clear(uint32_t flags, uint32_t color, float z, uint32_t stencil, const Rect *rects, uint32_t rectCount) override;
	void drawPrimitive(PrimitiveType type, uint32_t startVertex, uint32_t count) override;
	void drawIndexedPrimitive(PrimitiveType type, uint32_t minIndex, uint32_t vertexCount, uint32_t startIndex, uint32_t count) override;
	void drawPrimitiveUP(PrimitiveType type, uint32_t count, const void *vertices, uint32_t stride) override;

	void debugMessage(GLenum severity, const char *text);

private:
	void setDefaultState();
	void current()
	{
		if (SDL_GL_GetCurrentContext() != m_context)
			SDL_GL_MakeCurrent(m_window, m_context);
	}
	void note(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
	Storage storageFor(Format format, bool renderTarget) const;
	bool allocateGL(Texture &t);
	void releaseGL(Texture &t);
	void bindScratch(const Texture &t);
	/// GL errors so far (drained first when calls are not checked one by
	/// one); transferDone: whether the transfer since MARK raised none.
	uint32_t errorMark()
	{
		if (!m_gl.check)
			m_gl.drainErrors("before a transfer");
		return m_gl.errors;
	}
	bool transferDone(uint32_t mark, const char *what);
	/// Uploads a level: false when GL refused it (the level stays dirty).
	bool uploadLevel(Texture &t, uint32_t face, uint32_t level);
	/// Uploads every level the CPU wrote (and nobody holds locked): false when
	/// one failed.
	bool syncToGpu(Texture &t);
	/// Reads a render target's level 0 back into its CPU storage: false when
	/// GL refused it (the CPU's pixels are stale; the level stays GL's).
	bool syncToCpu(Texture &t);
	/// Uploads a buffer's dirty range (all of it after a DISCARD), and with
	/// LOCKED the ranges of its outstanding locks too (a draw reads them: D3D8
	/// leaves their content undefined, the software device draws the bytes as
	/// they are): false when GL refused it (the range stays dirty).
	bool flushBuffer(Buffer &b, bool locked);
	void viewportRect(const Texture *rt, int out[4]) const
	{
		const uint64_t w = rt->desc.width, h = rt->desc.height;
		out[0] = int(std::min<uint64_t>(m_viewport.x, w));
		out[1] = int(std::min<uint64_t>(m_viewport.y, h));
		out[2] = int(std::min<uint64_t>(uint64_t(m_viewport.x) + m_viewport.width, w));
		out[3] = int(std::min<uint64_t>(uint64_t(m_viewport.y) + m_viewport.height, h));
	}
	void bindTargets(Texture *rt, Texture *ds);
	bool beginDraw(PrimitiveType type, uint32_t count);
	/// Issues the draw: BUFFER the vertices' GL buffer (BASE their offset),
	/// then CALL (glDrawArrays / glDrawElementsBaseVertex).
	template <class Call> void issue(PrimitiveType type, GLuint buffer, uintptr_t base, uint32_t stride, Call call);
	Program *program(const glsl::ProgramKey &key);
	void buildKey(PrimitiveType type, glsl::ProgramKey &key);
	void setUniforms(const Program &p, const glsl::ProgramKey &key);
	void applyState(const glsl::ProgramKey &key);
	void bindStages(const glsl::ProgramKey &key);
	/// Stage S's largest level for T (SoftwareDevice.cpp's sampleStage, Wine's
	/// sampler_desc_from_sampler_states): MAXMIPLEVEL and SetLOD, MAXMIPLEVEL
	/// ignored without a mip filter, at most the last level.
	uint32_t stageBase(const Texture &t, uint32_t s) const
	{
		const uint32_t last = t.desc.levels - 1;
		return m_tss[s][TSS_MIPFILTER] == TEXF_NONE ? std::min(last, t.lod) : std::min(last, std::max(t.lod, m_tss[s][TSS_MAXMIPLEVEL]));
	}
	void setAttributes(uint32_t fvf, GLuint buffer, uintptr_t base, uint32_t stride);
	bool invalidDraw() { ++m_stats.invalidDraws; return false; }

	GLDeviceOptions m_options;
	uint64_t m_budget;
	uint64_t m_used = 0;
	Caps m_caps = {};
	AdapterIdentity m_adapter = {};
	PresentParams m_params = {};
	mutable GLStats m_stats = {};
	uint32_t m_frames = 0;
	GammaRamp m_gamma = {};

	// GL
	SDL_Window *m_window = nullptr;
	bool m_ownWindow = false, m_videoInit = false;
	SDL_GLContext m_context = nullptr;
	GLApi m_gl;
	std::string m_renderer, m_version;
	bool m_clipControl = false, m_nativeDxt = false, m_s3tc = false, m_mirrorOnce = false, m_anisotropy = false;
	bool m_packedTargets = false;	// RGB565, RGB5_A1, RGBA4 render to completeness
	float m_maxAnisotropy = 1.0f;
	GLuint m_vao = 0, m_upBuffer = 0, m_drawFbo = 0, m_readFbo = 0;
	GLuint m_samplers[MAX_TEXTURE_STAGES] = {}, m_magSamplers[MAX_TEXTURE_STAGES] = {};
	TextureHandle m_fboColor = { 0 }, m_fboDepth = { 0 };
	std::unordered_map<std::string, Program> m_programs;
	std::deque<std::string> m_messages;
	std::string m_injectName;
	std::string m_injectedProgramLog;	// (injectProgramLog)
	// m_lost: status() says NOT_RESET until a reset succeeds (draws, clears
	// and presents are dropped, as D3D8 drops them on a lost device);
	// m_glLost: the context's objects are gone (no GL call is made) until a
	// recovery succeeds.
	bool m_lost = false, m_glLost = false, m_resetNotification = false;
	std::string m_hiddenEntryPoint;	// test-only (hideEntryPointForTest)
	void (*m_betweenIndexReads)(void *) = nullptr;	// test-only (betweenIndexReadsForTest)
	void *m_betweenIndexReadsUser = nullptr;
	int64_t m_allocationFailureIn = -1;

	std::vector<std::unique_ptr<Texture>> m_textures;
	std::vector<std::unique_ptr<Buffer>> m_buffers;
	std::vector<std::unique_ptr<Shader>> m_shaders;
	TextureHandle m_backBuffer = { 0 }, m_depthBuffer = { 0 }, m_renderTarget = { 0 }, m_depthStencil = { 0 };

	uint32_t m_rs[RS_COUNT];
	uint32_t m_tss[MAX_TEXTURE_STAGES][TSS_COUNT];
	TextureHandle m_stageTexture[MAX_TEXTURE_STAGES];
	Matrix4 m_world, m_view, m_projection, m_textureMatrix[MAX_TEXTURE_STAGES];
	Material m_material;
	Light m_lights[MAX_LIGHTS];
	bool m_lightEnabled[MAX_LIGHTS];
	float m_clipPlanes[MAX_CLIP_PLANES][4];
	Viewport m_viewport;
	uint32_t m_fvf = 0;
	ShaderHandle m_vertexShader = { 0 }, m_pixelShader = { 0 };
	BufferHandle m_stream = { 0 }, m_indices = { 0 };
	uint32_t m_stride = 0, m_baseVertex = 0;
	Texture *m_rt = nullptr, *m_ds = nullptr;	// for the draw being issued
};

void RB_GLAPIENTRY debugCallback(GLenum, GLenum, GLuint, GLenum severity, GLsizei, const GLchar *message, const void *user)
{
	static_cast<GLDeviceImpl *>(const_cast<void *>(user))->debugMessage(severity, message ? message : "");
}

void GLDeviceImpl::debugMessage(GLenum severity, const char *text)
{
	if (severity == GL_DEBUG_SEVERITY_HIGH || severity == GL_DEBUG_SEVERITY_MEDIUM)
	{
		++m_stats.debugMessages;
		note("GL debug (%s): %s", severity == GL_DEBUG_SEVERITY_HIGH ? "high" : "medium", text);
	}
	else
		++m_stats.debugMessagesLow;
}

void GLDeviceImpl::note(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	try
	{
		if (m_messages.size() >= kMaxMessages)
			m_messages.pop_front();
		m_messages.emplace_back(buf);
	}
	catch (const std::exception &)
	{
	}
}

// The devices holding each caller's window (glDevicesOnWindow).
std::mutex g_windowUsersMutex;
std::map<const void *, uint32_t> g_windowUsers;

void addWindowUser(const void *window, int delta)
{
	std::lock_guard<std::mutex> lock(g_windowUsersMutex);
	try
	{
		uint32_t &n = g_windowUsers[window];
		n = uint32_t(int(n) + delta);
		if (n == 0)
			g_windowUsers.erase(window);
	}
	catch (const std::bad_alloc &)
	{
	}
}

bool GLDeviceImpl::create(uint32_t width, uint32_t height, const Caps *caps, std::string &why)
{
	if (m_options.window)
	{
		m_window = static_cast<SDL_Window *>(m_options.window);
		addWindowUser(m_window, 1);
	}
	else
	{
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
		{
			why = std::string("SDL video subsystem: ") + SDL_GetError();
			return false;
		}
		m_videoInit = true;
	}
	if (!m_window)
	{
		setContextAttributes(true);
		// Rendering goes to framebuffer objects: the window only carries the
		// context.
		m_window = SDL_CreateWindow("rb_gl", 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
		if (!m_window)
		{
			why = std::string("window (SDL video driver ") + (SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "none")
				+ "): " + SDL_GetError();
			return false;
		}
		m_ownWindow = true;
	}
	if (!contextUp(why))
		return false;
	m_caps = caps ? *caps : softwareDefaultCaps();
	GLint maxTexture = 0, max3d = 0, maxCube = 0;
	m_gl.GetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexture);
	m_gl.GetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &max3d);
	m_gl.GetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &maxCube);
	m_caps.maxTextureWidth = std::min<unsigned>(m_caps.maxTextureWidth, unsigned(std::max(1, std::min(maxTexture, maxCube))));
	m_caps.maxTextureHeight = std::min<unsigned>(m_caps.maxTextureHeight, unsigned(std::max(1, std::min(maxTexture, maxCube))));
	m_caps.maxVolumeExtent = std::min<unsigned>(m_caps.maxVolumeExtent, unsigned(std::max(1, max3d)));
	std::memset(&m_adapter, 0, sizeof(m_adapter));
	std::snprintf(m_adapter.driver, sizeof(m_adapter.driver), "rb_gl");
	std::snprintf(m_adapter.description, sizeof(m_adapter.description), "Render backend OpenGL (%s)", m_renderer.c_str());
	m_adapter.vendorId = 0;	// as the software device: getChipset classifies by caps
	m_adapter.driverVersion = 1;

	m_textures.emplace_back();	// handle 0 is null
	m_buffers.emplace_back();
	m_shaders.emplace_back();
	setDefaultState();
	PresentParams p = {};
	p.backBufferWidth = width;
	p.backBufferHeight = height;
	p.backBufferFormat = FMT_A8R8G8B8;
	p.depthFormat = ZFMT_D24S8;
	p.windowed = true;
	p.window = m_options.window;
	if (!reset(p))
	{
		why = "the back buffer (" + std::to_string(width) + "x" + std::to_string(height) + ")";
		return false;
	}
	return true;
}

void GLDeviceImpl::setContextAttributes(bool resetNotification)
{
	SDL_GL_ResetAttributes();
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	int flags = m_options.debug ? SDL_GL_CONTEXT_DEBUG_FLAG : 0;
#if defined(__APPLE__)
	flags |= SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG;
#endif
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, flags);
	// A driver reset is reported (glGetGraphicsResetStatus: status()) on a
	// context that asks for it.
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_RESET_NOTIFICATION, resetNotification ? SDL_GL_CONTEXT_RESET_LOSE_CONTEXT : SDL_GL_CONTEXT_RESET_NO_NOTIFICATION);
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
}

bool GLDeviceImpl::contextUp(std::string &why)
{
	setContextAttributes(true);
	m_context = SDL_GL_CreateContext(m_window);
	m_resetNotification = m_context != nullptr;
	if (!m_context)
	{
		// Without reset notification (a driver without the robustness
		// extensions): a reset then goes unreported.
		setContextAttributes(false);
		m_context = SDL_GL_CreateContext(m_window);
	}
	if (!m_context)
	{
		why = std::string("GL 3.3 core context: ") + SDL_GetError();
		return false;
	}
	if (!SDL_GL_MakeCurrent(m_window, m_context))
	{
		why = std::string("making the context current: ") + SDL_GetError();
		return false;
	}
	const char *missing = nullptr;
	if (!m_gl.load(lookupProc, &missing))
	{
		why = std::string("GL entry point missing: ") + (missing ? missing : "?");
		return false;
	}
	if (!m_hiddenEntryPoint.empty())
		m_gl.forget(m_hiddenEntryPoint.c_str());
	GLint major = 0, minor = 0;
	m_gl.GetIntegerv(GL_MAJOR_VERSION, &major);
	m_gl.GetIntegerv(GL_MINOR_VERSION, &minor);
	auto str = [&](GLenum e) { const GLubyte *s = m_gl.GetString(e); return std::string(s ? reinterpret_cast<const char *>(s) : "?"); };
	m_renderer = str(GL_RENDERER);
	m_version = str(GL_VERSION) + "; GLSL " + str(GL_SHADING_LANGUAGE_VERSION);
	if (major < 3 || (major == 3 && minor < 3))
	{
		why = "GL " + std::to_string(major) + "." + std::to_string(minor) + " (3.3 core needed): " + m_renderer;
		return false;
	}
	GLint extensions = 0;
	m_gl.GetIntegerv(GL_NUM_EXTENSIONS, &extensions);
	bool clipControl = major > 4 || (major == 4 && minor >= 5), debugOutput = major > 4 || (major == 4 && minor >= 3);
	m_mirrorOnce = major > 4 || (major == 4 && minor >= 4);
	m_anisotropy = major > 4 || (major == 4 && minor >= 6);
	for (GLint i = 0; i < extensions; ++i)
	{
		const GLubyte *e = m_gl.GetStringi(GL_EXTENSIONS, GLuint(i));
		if (!e)
			continue;
		const std::string name(reinterpret_cast<const char *>(e));
		if (name == "GL_ARB_clip_control")
			clipControl = true;
		else if (name == "GL_KHR_debug")
			debugOutput = true;
		else if (name == "GL_EXT_texture_compression_s3tc")
			m_s3tc = true;
		else if (name == "GL_ARB_texture_mirror_clamp_to_edge" || name == "GL_EXT_texture_mirror_clamp")
			m_mirrorOnce = true;
		else if (name == "GL_EXT_texture_filter_anisotropic" || name == "GL_ARB_texture_filter_anisotropic")
			m_anisotropy = true;
	}
	m_clipControl = m_options.clipControl && clipControl && m_gl.ClipControl.loaded();
	m_nativeDxt = m_s3tc && m_options.dxt != DxtUpload::Decode;
	if (m_options.dxt == DxtUpload::Native && !m_s3tc)
	{
		why = "DxtUpload::Native without GL_EXT_texture_compression_s3tc: " + m_renderer;
		return false;
	}
	if (m_anisotropy)
		m_gl.GetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &m_maxAnisotropy);
	if (m_options.debug)
	{
		m_gl.check = true;
		if (debugOutput && m_gl.DebugMessageCallback.loaded())
		{
			m_gl.Enable(GL_DEBUG_OUTPUT);
			m_gl.Enable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
			m_gl.DebugMessageCallback(debugCallback, this);
		}
	}

	// The device's own objects: every one is required (a draw needs the
	// vertex array and the user-pointer buffer, the transfers the
	// framebuffers, the stages the samplers). Errors counted from here.
	m_gl.drainErrors("before device setup");
	const uint32_t errorsKnown = m_gl.errors;
	m_gl.GenVertexArrays(1, &m_vao);
	m_gl.BindVertexArray(m_vao);
	m_gl.GenBuffers(1, &m_upBuffer);
	m_gl.GenFramebuffers(1, &m_drawFbo);
	m_gl.GenFramebuffers(1, &m_readFbo);
	m_gl.GenSamplers(MAX_TEXTURE_STAGES, m_samplers);
	m_gl.GenSamplers(MAX_TEXTURE_STAGES, m_magSamplers);
	m_gl.drainErrors("device objects");
	bool named = m_vao && m_upBuffer && m_drawFbo && m_readFbo;
	for (uint32_t s = 0; s < MAX_TEXTURE_STAGES; ++s)
		named = named && m_samplers[s] && m_magSamplers[s];
	if (m_gl.errors != errorsKnown || !named)
	{
		why = std::string("device objects: ") + (m_gl.errors != errorsKnown ? m_gl.lastError : "a name not created");
		return false;
	}
	m_gl.ProvokingVertex(GL_FIRST_VERTEX_CONVENTION);	// D3D8 flat shading: a list's or strip's first vertex, a fan's second
	m_gl.Enable(GL_PROGRAM_POINT_SIZE);
	m_gl.Disable(GL_DITHER);
	m_gl.Disable(GL_MULTISAMPLE);
	m_gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
	m_gl.PixelStorei(GL_PACK_ALIGNMENT, 1);
	// ARB_clip_control for D3D's 0..1 depth range only: with an upper-left
	// origin Mesa's rasterizer gives top edges' pixel centres away (its
	// tie-break follows the origin), so the y flip stays the program's.
	if (m_clipControl)
		m_gl.ClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
	// Point sprites' (0, 0) is D3D's top left: window row 0 here.
	m_gl.PointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_LOWER_LEFT);
	// The packed render target formats D3D8 stores 16-bit pixels in.
	m_packedTargets = true;
	for (GLenum internal : { GLenum(GL_RGB565), GLenum(GL_RGB5_A1), GLenum(GL_RGBA4) })
	{
		GLuint t = 0;
		m_gl.GenTextures(1, &t);
		if (!t)
			break;	// refused: the setup fails below
		m_gl.ActiveTexture(kScratchUnit);
		m_gl.BindTexture(GL_TEXTURE_2D, t);
		m_gl.TexImage2D(GL_TEXTURE_2D, 0, GLint(internal), 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		m_gl.BindFramebuffer(GL_FRAMEBUFFER, m_readFbo);
		m_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
		if (m_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
			m_packedTargets = false;
		m_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
		m_gl.BindTexture(GL_TEXTURE_2D, 0);
		m_gl.DeleteTextures(1, &t);
	}
	m_gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
	m_gl.drainErrors("device setup");
	if (m_gl.errors != errorsKnown)
	{
		why = std::string("device setup: ") + m_gl.lastError;
		return false;
	}
	return true;
}

void GLDeviceImpl::contextDown()
{
	if (!m_context)
		return;
	current();
	for (auto &t : m_textures)
		if (t)
			releaseGL(*t);
	for (auto &b : m_buffers)
		if (b && b->name)
		{
			m_gl.DeleteBuffers(1, &b->name);
			b->name = 0;
		}
	for (auto &p : m_programs)
		if (p.second.id)
			m_gl.DeleteProgram(p.second.id);
	m_programs.clear();
	if (m_vao)
		m_gl.DeleteVertexArrays(1, &m_vao);
	if (m_upBuffer)
		m_gl.DeleteBuffers(1, &m_upBuffer);
	if (m_drawFbo)
		m_gl.DeleteFramebuffers(1, &m_drawFbo);
	if (m_readFbo)
		m_gl.DeleteFramebuffers(1, &m_readFbo);
	if (m_samplers[0])
		m_gl.DeleteSamplers(MAX_TEXTURE_STAGES, m_samplers);
	if (m_magSamplers[0])
		m_gl.DeleteSamplers(MAX_TEXTURE_STAGES, m_magSamplers);
	m_vao = m_upBuffer = m_drawFbo = m_readFbo = 0;
	std::memset(m_samplers, 0, sizeof(m_samplers));
	std::memset(m_magSamplers, 0, sizeof(m_magSamplers));
	m_fboColor = m_fboDepth = TextureHandle{ 0 };
	if (m_gl.DebugMessageCallback.loaded() && m_options.debug)
		m_gl.DebugMessageCallback(nullptr, nullptr);
	SDL_GL_MakeCurrent(m_window, nullptr);
	SDL_GL_DestroyContext(m_context);
	m_context = nullptr;
}

bool GLDeviceImpl::recover()
{
	// A new context; every GL object again, empty, its contents from the CPU
	// storage (each level and buffer has one) through the ordinary deferred
	// paths: textures upload when next used, buffers when no lock is
	// outstanding or a draw reads them (never here: a lock outstanding may
	// still be written, perhaps on another thread); render targets keep what
	// the CPU last held of them (D3D8 loses default-pool contents with the
	// device). Any object GL refuses fails the recovery: everything made so
	// far goes with the context and the device stays lost (reset() again).
	contextDown();
	std::string why;
	auto fail = [&](const std::string &what) {
		note("context recovery failed: %s", what.c_str());
		contextDown();
		m_glLost = true;
		return false;
	};
	if (!contextUp(why))
		return fail(why);
	m_glLost = false;	// GL calls again (the allocations below)
	for (auto &t : m_textures)
		if (t)
		{
			if (!allocateGL(*t))
				return fail("a texture");
			for (Level &lv : t->levels)
				lv.gpuDirty = false, lv.cpuDirty = true;
		}
	for (auto &b : m_buffers)
		if (b)
		{
			const uint32_t errorsKnown = (m_gl.drainErrors("before an allocation"), m_gl.errors);
			m_gl.GenBuffers(1, &b->name);
			if (b->name)
			{
				m_gl.BindBuffer(GL_ARRAY_BUFFER, b->name);
				m_gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(b->desc.size), nullptr, GL_DYNAMIC_DRAW);
				m_gl.BindBuffer(GL_ARRAY_BUFFER, 0);
			}
			if (!m_gl.check)
				m_gl.drainErrors("buffer allocation");
			if (m_gl.errors != errorsKnown || !b->name)
				return fail("a buffer");
			b->orphan = true;	// the whole storage again, through flushBuffer
		}
	++m_stats.contextRecoveries;
	return true;
}

GLDeviceImpl::~GLDeviceImpl()
{
	contextDown();
	if (m_ownWindow && m_window)
		SDL_DestroyWindow(m_window);
	else if (m_window)
		addWindowUser(m_window, -1);
	if (m_videoInit)
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

void GLDeviceImpl::setDefaultState()
{
	std::memset(m_rs, 0, sizeof(m_rs));
	m_rs[RS_ZENABLE] = m_depthBuffer.valid() ? 1 : 0;
	m_rs[RS_FILLMODE] = FILL_SOLID;
	m_rs[RS_SHADEMODE] = SHADE_GOURAUD;
	m_rs[RS_ZWRITEENABLE] = 1;
	m_rs[RS_LASTPIXEL] = 1;
	m_rs[RS_SRCBLEND] = BLEND_ONE;
	m_rs[RS_DESTBLEND] = BLEND_ZERO;
	m_rs[RS_CULLMODE] = CULL_CCW;
	m_rs[RS_ZFUNC] = CMP_LESSEQUAL;
	m_rs[RS_ALPHAFUNC] = CMP_ALWAYS;
	m_rs[RS_FOGSTART] = asBits(0.0f);
	m_rs[RS_FOGEND] = asBits(1.0f);
	m_rs[RS_FOGDENSITY] = asBits(1.0f);
	m_rs[RS_STENCILFAIL] = m_rs[RS_STENCILZFAIL] = m_rs[RS_STENCILPASS] = STENCILOP_KEEP;
	m_rs[RS_STENCILFUNC] = CMP_ALWAYS;
	m_rs[RS_STENCILMASK] = m_rs[RS_STENCILWRITEMASK] = 0xffffffff;
	m_rs[RS_TEXTUREFACTOR] = 0xffffffff;
	m_rs[RS_CLIPPING] = 1;
	m_rs[RS_LIGHTING] = 1;
	m_rs[RS_COLORVERTEX] = 1;
	m_rs[RS_LOCALVIEWER] = 1;
	m_rs[RS_DIFFUSEMATERIALSOURCE] = MCS_COLOR1;
	m_rs[RS_SPECULARMATERIALSOURCE] = MCS_COLOR2;
	m_rs[RS_POINTSIZE] = asBits(1.0f);
	m_rs[RS_POINTSCALE_A] = asBits(1.0f);
	m_rs[RS_MULTISAMPLEANTIALIAS] = 1;
	m_rs[RS_MULTISAMPLEMASK] = 0xffffffff;
	m_rs[RS_PATCHSEGMENTS] = asBits(1.0f);
	m_rs[RS_POINTSIZE_MAX] = asBits(64.0f);	// the software device's (Recorder streams compare equal)
	m_rs[RS_COLORWRITEENABLE] = 0xf;
	m_rs[RS_BLENDOP] = BLENDOP_ADD;
	std::memset(m_tss, 0, sizeof(m_tss));
	for (uint32_t s = 0; s < MAX_TEXTURE_STAGES; ++s)
	{
		m_tss[s][TSS_COLOROP] = s == 0 ? TOP_MODULATE : TOP_DISABLE;
		m_tss[s][TSS_ALPHAOP] = s == 0 ? TOP_SELECTARG1 : TOP_DISABLE;
		m_tss[s][TSS_COLORARG1] = m_tss[s][TSS_ALPHAARG1] = TA_TEXTURE;
		m_tss[s][TSS_COLORARG2] = m_tss[s][TSS_ALPHAARG2] = TA_CURRENT;
		m_tss[s][TSS_COLORARG0] = m_tss[s][TSS_ALPHAARG0] = m_tss[s][TSS_RESULTARG] = TA_CURRENT;
		m_tss[s][TSS_TEXCOORDINDEX] = s;
		m_tss[s][TSS_ADDRESSU] = m_tss[s][TSS_ADDRESSV] = m_tss[s][TSS_ADDRESSW] = TADDRESS_WRAP;
		m_tss[s][TSS_MAGFILTER] = m_tss[s][TSS_MINFILTER] = TEXF_POINT;
		m_tss[s][TSS_MIPFILTER] = TEXF_NONE;
		m_tss[s][TSS_MAXANISOTROPY] = 1;
		m_stageTexture[s] = TextureHandle{ 0 };
		m_textureMatrix[s] = Matrix4::identity();
	}
	m_world = m_view = m_projection = Matrix4::identity();
	std::memset(&m_material, 0, sizeof(m_material));
	std::memset(m_lights, 0, sizeof(m_lights));
	for (uint32_t i = 0; i < MAX_LIGHTS; ++i)
	{
		m_lights[i].type = LIGHT_DIRECTIONAL;
		m_lights[i].diffuse = Color4{ 1, 1, 1, 0 };
		m_lights[i].direction = Vec3{ 0, 0, 1 };
		m_lightEnabled[i] = false;
	}
	std::memset(m_clipPlanes, 0, sizeof(m_clipPlanes));
	Texture *rt = tex(m_renderTarget);
	Viewport vp = { 0, 0, rt ? rt->desc.width : 0, rt ? rt->desc.height : 0, 0.0f, 1.0f };
	m_viewport = vp;
	m_fvf = 0;
	m_vertexShader = m_pixelShader = ShaderHandle{ 0 };
	m_stream = m_indices = BufferHandle{ 0 };
	m_stride = m_baseVertex = 0;
}

Storage GLDeviceImpl::storageFor(Format format, bool renderTarget) const
{
	Storage s;
	auto native = [&](GLenum internal, GLenum fmt, GLenum type, bool alphaOne) {
		s.internal = internal;
		s.format = fmt;
		s.type = type;
		s.native = true;
		s.alphaOne = alphaOne;
	};
	if (renderTarget)
	{
		switch (format)
		{
		case FMT_A8R8G8B8: native(GL_RGBA8, GL_BGRA, GL_UNSIGNED_BYTE, false); return s;
		case FMT_X8R8G8B8: native(GL_RGBA8, GL_BGRA, GL_UNSIGNED_BYTE, true); return s;
		default: break;
		}
		if (m_packedTargets)
			switch (format)
			{
			case FMT_R5G6B5: native(GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, false); return s;
			case FMT_X1R5G5B5: native(GL_RGB5_A1, GL_BGRA, GL_UNSIGNED_SHORT_1_5_5_5_REV, true); return s;
			case FMT_A1R5G5B5: native(GL_RGB5_A1, GL_BGRA, GL_UNSIGNED_SHORT_1_5_5_5_REV, false); return s;
			case FMT_A4R4G4B4: native(GL_RGBA4, GL_BGRA, GL_UNSIGNED_SHORT_4_4_4_4_REV, false); return s;
			case FMT_X4R4G4B4: native(GL_RGBA4, GL_BGRA, GL_UNSIGNED_SHORT_4_4_4_4_REV, true); return s;
			default: break;
			}
		// RGBA8, decoded and encoded through Texels.cpp (16-bit targets
		// where the driver cannot render them: blending sees 8 bits).
		s.alphaOne = !formatHasAlpha(format);
		return s;
	}
	switch (format)
	{
	case FMT_A8R8G8B8: native(GL_RGBA8, GL_BGRA, GL_UNSIGNED_BYTE, false); return s;
	case FMT_X8R8G8B8: native(GL_RGBA8, GL_BGRA, GL_UNSIGNED_BYTE, true); return s;
	case FMT_U8V8: case FMT_L6V5U5: case FMT_X8L8V8U8:
		s.internal = GL_RGBA32F;
		s.format = GL_RGBA;
		s.type = GL_FLOAT;
		s.floats = true;
		return s;
	default: break;
	}
	if (m_nativeDxt && formatIsCompressed(format))
	{
		s.compressed = true;
		s.internal = format == FMT_DXT1 ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
			: (format == FMT_DXT2 || format == FMT_DXT3) ? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
	}
	return s;	// RGBA8, decoded by Texels.cpp (bit replication: every value is n / 255)
}

void GLDeviceImpl::bindScratch(const Texture &t)
{
	m_gl.ActiveTexture(kScratchUnit);
	m_gl.BindTexture(t.target, t.name);
}

bool GLDeviceImpl::allocateGL(Texture &t)
{
	if (m_glLost)
		return true;	// made by the recovery
	current();
	const uint32_t errorsBefore = m_gl.errors;
	m_gl.drainErrors("before an allocation");
	const uint32_t errorsKnown = m_gl.errors;
	(void)errorsBefore;
	if (t.isDepth)
	{
		m_gl.GenRenderbuffers(1, &t.name);
		m_gl.BindRenderbuffer(GL_RENDERBUFFER, t.name);
		m_gl.RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, GLsizei(t.desc.width), GLsizei(t.desc.height));
		m_gl.BindRenderbuffer(GL_RENDERBUFFER, 0);
		if (!m_gl.check)
			m_gl.drainErrors("allocation");
		if (m_gl.errors != errorsKnown || !t.name)
		{
			note("allocation failed: %s", m_gl.lastError);
			return false;	// (not cleared: a surface without storage)
		}
		// The software device starts a depth surface at 1.0 and stencil 0.
		m_gl.BindFramebuffer(GL_FRAMEBUFFER, m_readFbo);
		m_gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, t.name);
		m_gl.DrawBuffer(GL_NONE);
		m_gl.ReadBuffer(GL_NONE);
		m_gl.Disable(GL_SCISSOR_TEST);
		m_gl.DepthMask(1);
		m_gl.StencilMask(0xff);
		m_gl.ClearDepth(1.0);
		m_gl.ClearStencil(0);
		m_gl.Clear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
		m_gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
		m_gl.DrawBuffer(GL_COLOR_ATTACHMENT0);
		m_gl.ReadBuffer(GL_COLOR_ATTACHMENT0);
		m_gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
		m_fboColor = m_fboDepth = TextureHandle{ 0 };
	}
	else
	{
		t.target = t.desc.type == TextureType::Cube ? GL_TEXTURE_CUBE_MAP : t.desc.type == TextureType::Volume ? GL_TEXTURE_3D : GL_TEXTURE_2D;
		m_gl.GenTextures(1, &t.name);
		bindScratch(t);
		m_gl.TexParameteri(t.target, GL_TEXTURE_BASE_LEVEL, 0);
		m_gl.TexParameteri(t.target, GL_TEXTURE_MAX_LEVEL, GLint(t.levelCount - 1));
		if (t.storage.alphaOne)
			m_gl.TexParameteri(t.target, GL_TEXTURE_SWIZZLE_A, GL_ONE);
		for (uint32_t f = 0; f < t.faces; ++f)
			for (uint32_t l = 0; l < t.levelCount; ++l)
			{
				Level &lv = t.level(f, l);
				const GLenum image = t.target == GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + f : t.target;
				// No data: the level is uploaded when GL next reads it, never
				// from here (at a recovery a lock may be outstanding).
				if (t.storage.compressed)
					m_gl.CompressedTexImage2D(image, GLint(l), t.storage.internal, GLsizei(lv.width), GLsizei(lv.height), 0,
						GLsizei(lv.slicePitch), nullptr);
				else if (t.target == GL_TEXTURE_3D)
					m_gl.TexImage3D(image, GLint(l), GLint(t.storage.internal), GLsizei(lv.width), GLsizei(lv.height), GLsizei(lv.depth),
						0, t.storage.format, t.storage.type, nullptr);
				else
					m_gl.TexImage2D(image, GLint(l), GLint(t.storage.internal), GLsizei(lv.width), GLsizei(lv.height), 0,
						t.storage.format, t.storage.type, nullptr);
				lv.cpuDirty = true;	// GL's contents are undefined until the first upload
			}
		m_gl.BindTexture(t.target, 0);
	}
	if (!m_gl.check)
		m_gl.drainErrors("allocation");
	if (m_gl.errors != errorsKnown)
	{
		note("allocation failed: %s", m_gl.lastError);
		return false;
	}
	return true;
}

void GLDeviceImpl::releaseGL(Texture &t)
{
	if (!t.name)
		return;
	if (m_glLost)
	{
		t.name = 0;	// dies with the context
		return;
	}
	current();
	if (t.isDepth)
		m_gl.DeleteRenderbuffers(1, &t.name);
	else
		m_gl.DeleteTextures(1, &t.name);
	t.name = 0;
}

TextureHandle GLDeviceImpl::createTexture(const TextureDesc &descIn)
{
	TextureDesc desc = descIn;
	const bool isDepth = (desc.usage & USAGE_DEPTHSTENCIL) != 0;
	const bool isTarget = (desc.usage & USAGE_RENDERTARGET) != 0;
	if (desc.width == 0 || desc.height == 0 || desc.width > m_caps.maxTextureWidth || desc.height > m_caps.maxTextureHeight)
		return TextureHandle{ 0 };
	if (!isDepth && formatBytes(desc.format) == 0)
		return TextureHandle{ 0 };
	if (isTarget && (isDepth || desc.type != TextureType::Texture2D || !canEncode(desc.format)))
		return TextureHandle{ 0 };
	if (isDepth && (desc.type != TextureType::Texture2D || !supportsDepthFormat(desc.depthFormat)))
		return TextureHandle{ 0 };
	if (desc.type != TextureType::Volume)
		desc.depth = 1;
	if (desc.depth == 0)
		return TextureHandle{ 0 };
	if (desc.type == TextureType::Volume
		&& (desc.width > m_caps.maxVolumeExtent || desc.height > m_caps.maxVolumeExtent || desc.depth > m_caps.maxVolumeExtent))
		return TextureHandle{ 0 };
	if (desc.type == TextureType::Cube && desc.width != desc.height)
		return TextureHandle{ 0 };
	uint32_t full = 1;
	for (uint32_t w = desc.width, h = desc.height, d = desc.depth; w > 1 || h > 1 || d > 1; ++full)
		w = std::max(1u, w / 2), h = std::max(1u, h / 2), d = std::max(1u, d / 2);
	if (desc.levels == 0 || desc.levels > full)
		desc.levels = full;
	if (isDepth || isTarget)
		desc.levels = 1;
	const uint32_t faces = desc.type == TextureType::Cube ? 6 : 1;
	uint64_t charge = 0;
	if (room() < kHandleSlot || !textureCharge(desc, isDepth, faces, room() - kHandleSlot, charge))
	{
		++m_stats.budgetRefusals;
		return TextureHandle{ 0 };
	}
	std::unique_ptr<Texture> t;
	try
	{
		t.reset(new Texture);
		t->desc = desc;
		t->isDepth = isDepth;
		t->renderTarget = isTarget;
		t->faces = faces;
		t->levelCount = desc.levels;
		t->lod = 0;
		t->charge = charge;
		if (!isDepth)
		{
			t->storage = storageFor(desc.format, isTarget);
			// S3TC has no 3D form: compressed volumes are decoded.
			if (t->storage.compressed && desc.type == TextureType::Volume)
				t->storage = Storage();
			t->levels.resize(size_t(t->faces) * desc.levels);
			for (uint32_t f = 0; f < t->faces; ++f)
				for (uint32_t l = 0; l < desc.levels; ++l)
				{
					Level &lv = t->level(f, l);
					lv.width = std::max(1u, desc.width >> l);
					lv.height = std::max(1u, desc.height >> l);
					lv.depth = std::max(1u, desc.depth >> l);
					if (formatIsCompressed(desc.format))
					{
						lv.pitch = std::max(1u, (lv.width + 3) / 4) * formatBytes(desc.format);
						lv.slicePitch = lv.pitch * std::max(1u, (lv.height + 3) / 4);
					}
					else
					{
						lv.pitch = lv.width * formatBytes(desc.format);
						lv.slicePitch = lv.pitch * lv.height;
					}
					lv.bytes.assign(size_t(lv.slicePitch) * lv.depth, 0);
					lv.locked = false;
					lv.cpuDirty = true;
					lv.gpuDirty = false;
				}
		}
		if (!allocateGL(*t))
		{
			releaseGL(*t);
			++m_stats.allocationFailures;
			return TextureHandle{ 0 };
		}
		m_textures.push_back(std::move(t));
	}
	catch (const std::exception &)
	{
		if (t)
			releaseGL(*t);
		++m_stats.allocationFailures;
		return TextureHandle{ 0 };
	}
	m_used += charge + kHandleSlot;
	return TextureHandle{ uint32_t(m_textures.size() - 1) };
}

LockedBox GLDeviceImpl::lockTexture(TextureHandle h, uint32_t level, uint32_t face, const Box *region, uint32_t flags)
{
	LockedBox out = { nullptr, 0, 0 };
	Texture *t = tex(h);
	if (!t || t->isDepth || level >= t->levelCount || face >= t->faces
		|| (flags & (LOCK_DISCARD | LOCK_READONLY)) == (LOCK_DISCARD | LOCK_READONLY))
		return out;
	Level &lv = t->level(face, level);
	if (lv.locked)
		return out;
	size_t offset = 0;
	if (region)
	{
		if (region->right > lv.width || region->bottom > lv.height || region->left >= region->right || region->top >= region->bottom)
			return out;
		if (t->desc.type == TextureType::Volume && (region->front >= region->back || region->back > lv.depth))
			return out;
		if (formatIsCompressed(t->desc.format)
			&& (region->left % 4 || region->top % 4 || (region->right % 4 && region->right != lv.width)
				|| (region->bottom % 4 && region->bottom != lv.height)))
			return out;
		if (formatIsCompressed(t->desc.format))
			offset = size_t(region->top / 4) * lv.pitch + size_t(region->left / 4) * formatBytes(t->desc.format);
		else
			offset = size_t(region->top) * lv.pitch + size_t(region->left) * formatBytes(t->desc.format);
		if (t->desc.type == TextureType::Volume)
			offset += size_t(region->front) * lv.slicePitch;
	}
	// A render target's pixels are GL's: read back first. A DISCARD lock of
	// the whole level needs them not; of a region it keeps the rest (the
	// whole level goes back to GL at the next upload). A failed read-back
	// fails the lock (the CPU's pixels are stale).
	if (lv.gpuDirty)
	{
		const bool whole = !region || (region->left == 0 && region->top == 0 && region->right == lv.width && region->bottom == lv.height);
		if ((flags & LOCK_DISCARD) && whole)
			lv.gpuDirty = false;
		else
		{
			bool ok = false;
			try
			{
				ok = syncToCpu(*t);
			}
			catch (const std::exception &)
			{
				++m_stats.allocationFailures;
			}
			if (!ok)
				return out;
		}
	}
	out.data = lv.bytes.data() + offset;
	out.pitch = lv.pitch;
	out.slicePitch = lv.slicePitch;
	lv.locked = true;
	return out;
}

bool GLDeviceImpl::transferDone(uint32_t mark, const char *what)
{
	if (!m_gl.check)
		m_gl.drainErrors(what);
	if (m_gl.errors == mark)
		return true;
	++m_stats.transferFailures;
	note("%s failed: %s", what, m_gl.lastError);
	return false;
}

bool GLDeviceImpl::uploadLevel(Texture &t, uint32_t face, uint32_t level)
{
	Level &lv = t.level(face, level);
	const uint32_t mark = errorMark();
	const GLenum image = t.target == GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + face : t.target;
	const GLsizei w = GLsizei(lv.width), hgt = GLsizei(lv.height), d = GLsizei(lv.depth);
	bindScratch(t);
	if (t.storage.compressed)
		m_gl.CompressedTexSubImage2D(image, GLint(level), 0, 0, w, hgt, t.storage.internal, GLsizei(lv.slicePitch), lv.bytes.data());
	else if (t.storage.native && !(t.storage.alphaOne && t.renderTarget))
	{
		if (t.target == GL_TEXTURE_3D)
			m_gl.TexSubImage3D(image, GLint(level), 0, 0, 0, w, hgt, d, t.storage.format, t.storage.type, lv.bytes.data());
		else
			m_gl.TexSubImage2D(image, GLint(level), 0, 0, w, hgt, t.storage.format, t.storage.type, lv.bytes.data());
	}
	else if (t.storage.native)
	{
		// A render target without alpha (X8R8G8B8, X1R5G5B5, X4R4G4B4) keeps
		// its alpha bits at 1, as D3D8 reads them (DESTALPHA is 1).
		std::vector<uint8_t> bytes(lv.bytes);
		const unsigned bpp = formatBytes(t.desc.format);
		for (size_t i = 0; i + bpp <= bytes.size(); i += bpp)
		{
			if (bpp == 4)
				bytes[i + 3] = 0xff;
			else if (t.desc.format == FMT_X1R5G5B5)
				bytes[i + 1] |= 0x80;
			else
				bytes[i + 1] |= 0xf0;
		}
		m_gl.TexSubImage2D(image, GLint(level), 0, 0, w, hgt, t.storage.format, t.storage.type, bytes.data());
	}
	else
	{
		// Decoded by the software device's codecs, slice by slice.
		std::vector<Texel> texels(size_t(lv.width) * lv.height);
		std::vector<uint8_t> rgba(t.storage.floats ? 0 : texels.size() * 4 * lv.depth);
		std::vector<float> rgbaf(t.storage.floats ? texels.size() * 4 * lv.depth : 0);
		for (uint32_t z = 0; z < lv.depth; ++z)
		{
			decodeLevel(t.desc.format, lv.bytes.data() + size_t(z) * lv.slicePitch, lv.pitch, lv.width, lv.height, texels.data());
			const size_t base = size_t(z) * texels.size() * 4;
			for (size_t i = 0; i < texels.size(); ++i)
				for (int c = 0; c < 4; ++c)
				{
					if (t.storage.floats)
						rgbaf[base + i * 4 + c] = texels[i].c[c];
					else
						rgba[base + i * 4 + c] = quantize8(texels[i].c[c]);
				}
		}
		const void *data = t.storage.floats ? static_cast<const void *>(rgbaf.data()) : static_cast<const void *>(rgba.data());
		const GLenum type = t.storage.floats ? GL_FLOAT : GL_UNSIGNED_BYTE;
		if (t.target == GL_TEXTURE_3D)
			m_gl.TexSubImage3D(image, GLint(level), 0, 0, 0, w, hgt, d, GL_RGBA, type, data);
		else
			m_gl.TexSubImage2D(image, GLint(level), 0, 0, w, hgt, GL_RGBA, type, data);
	}
	if (!transferDone(mark, "texture upload"))
		return false;
	lv.cpuDirty = false;
	++m_stats.textureUploads;
	return true;
}

bool GLDeviceImpl::syncToGpu(Texture &t)
{
	if (t.isDepth)
		return true;
	if (m_glLost)
		return false;
	bool ok = true;
	for (uint32_t f = 0; f < t.faces; ++f)
		for (uint32_t l = 0; l < t.levelCount; ++l)
		{
			Level &lv = t.level(f, l);
			if (lv.cpuDirty && !lv.locked)	// a locked level is being written (perhaps on another thread)
				ok = uploadLevel(t, f, l) && ok;
		}
	return ok;
}

bool GLDeviceImpl::syncToCpu(Texture &t)
{
	Level &lv = t.level(0, 0);
	if (!lv.gpuDirty)
		return true;
	if (m_glLost)
	{
		// GL's pixels went with the context: what the CPU last held (as after
		// the recovery).
		lv.gpuDirty = false;
		return true;
	}
	current();
	const uint32_t mark = errorMark();
	// Bound for reading and drawing: Mesa validates both bindings in
	// glReadPixels, and the draw framebuffer may have lost its attachments
	// (a target destroyed while attached); draws bind theirs again.
	m_gl.BindFramebuffer(GL_FRAMEBUFFER, m_readFbo);
	m_gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.name, 0);
	m_gl.ReadBuffer(GL_COLOR_ATTACHMENT0);
	if (t.storage.native)
		m_gl.ReadPixels(0, 0, GLsizei(lv.width), GLsizei(lv.height), t.storage.format, t.storage.type, lv.bytes.data());
	else
	{
		std::vector<uint8_t> rgba(size_t(lv.width) * lv.height * 4);
		m_gl.ReadPixels(0, 0, GLsizei(lv.width), GLsizei(lv.height), GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
		const unsigned bpp = formatBytes(t.desc.format);
		for (size_t i = 0; i < size_t(lv.width) * lv.height; ++i)
		{
			const float c[4] = { rgba[i * 4] / 255.0f, rgba[i * 4 + 1] / 255.0f, rgba[i * 4 + 2] / 255.0f, rgba[i * 4 + 3] / 255.0f };
			encodeTexel(t.desc.format, c, lv.bytes.data() + i * bpp);
		}
	}
	m_gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
	m_gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
	if (!transferDone(mark, "read-back"))
		return false;
	lv.gpuDirty = false;
	++m_stats.readbacks;
	return true;
}

bool GLDeviceImpl::copyTexture(TextureHandle src, uint32_t srcLevel, const Rect *srcRect, TextureHandle dst, uint32_t dstLevel, int32_t dstX, int32_t dstY)
{
	Texture *s = tex(src), *d = tex(dst);
	if (!s || !d || s->isDepth || d->isDepth || s->desc.format != d->desc.format || srcLevel >= s->levelCount || dstLevel >= d->levelCount)
		return false;
	if (s == d && srcLevel == dstLevel)
		return false;
	Level &sl = s->level(0, srcLevel), &dl = d->level(0, dstLevel);
	Rect r = { 0, 0, int32_t(sl.width), int32_t(sl.height) };
	if (srcRect)
		r = *srcRect;
	const bool compressed = formatIsCompressed(s->desc.format);
	const uint32_t unit = compressed ? 4 : 1;
	if (r.left < 0 || r.top < 0 || int64_t(r.right) > int64_t(sl.width) || int64_t(r.bottom) > int64_t(sl.height)
		|| r.left >= r.right || r.top >= r.bottom || dstX < 0 || dstY < 0
		|| int64_t(dstX) + (r.right - r.left) > int64_t(dl.width) || int64_t(dstY) + (r.bottom - r.top) > int64_t(dl.height))
		return false;
	if (compressed && (r.left % 4 || r.top % 4 || dstX % 4 || dstY % 4))
		return false;
	try
	{
		// Render targets: GL's pixels first (both: the copy keeps the
		// destination's others); a failed read-back fails the copy.
		if (!syncToCpu(*s) || !syncToCpu(*d))
			return false;
	}
	catch (const std::exception &)
	{
		++m_stats.allocationFailures;
		return false;
	}
	const uint32_t bpu = formatBytes(s->desc.format);
	const uint32_t rows = (uint32_t(r.bottom - r.top) + unit - 1) / unit;
	const uint32_t rowBytes = (uint32_t(r.right - r.left) + unit - 1) / unit * bpu;
	for (uint32_t y = 0; y < rows; ++y)
		std::memcpy(dl.bytes.data() + size_t(dstY / unit + y) * dl.pitch + size_t(dstX / unit) * bpu,
			sl.bytes.data() + size_t(r.top / unit + y) * sl.pitch + size_t(r.left / unit) * bpu, rowBytes);
	dl.cpuDirty = true;
	return true;
}

BufferHandle GLDeviceImpl::createBuffer(const BufferDesc &desc)
{
	if (!validate::bufferDesc(desc))
		return BufferHandle{ 0 };
	const uint64_t charge = validate::bufferCharge(desc);
	if (charge + kHandleSlot > room())
	{
		++m_stats.budgetRefusals;
		return BufferHandle{ 0 };
	}
	std::unique_ptr<Buffer> b;
	try
	{
		b.reset(new Buffer);
		b->desc = desc;
		b->bytes.assign(desc.size, 0);
		b->locks = 0;
		if (m_glLost)
		{
			// Made by the recovery.
			m_buffers.push_back(std::move(b));
			m_used += charge + kHandleSlot;
			return BufferHandle{ uint32_t(m_buffers.size() - 1) };
		}
		current();
		const uint32_t errorsKnown = (m_gl.drainErrors("before an allocation"), m_gl.errors);
		m_gl.GenBuffers(1, &b->name);
		m_gl.BindBuffer(GL_ARRAY_BUFFER, b->name);
		// Every D3D8 buffer can be locked at any time (managed ones too).
		m_gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(desc.size), b->bytes.data(), GL_DYNAMIC_DRAW);
		m_gl.BindBuffer(GL_ARRAY_BUFFER, 0);
		if (!m_gl.check)
			m_gl.drainErrors("buffer allocation");
		if (m_gl.errors != errorsKnown)
		{
			m_gl.DeleteBuffers(1, &b->name);
			++m_stats.allocationFailures;
			return BufferHandle{ 0 };
		}
		m_buffers.push_back(std::move(b));
	}
	catch (const std::exception &)
	{
		if (b && b->name)
			m_gl.DeleteBuffers(1, &b->name);
		++m_stats.allocationFailures;
		return BufferHandle{ 0 };
	}
	m_used += charge + kHandleSlot;
	return BufferHandle{ uint32_t(m_buffers.size() - 1) };
}

void GLDeviceImpl::unlockBuffer(BufferHandle h)
{
	Buffer *b = buf(h);
	if (!b || !b->locks)
		return;
	const Buffer::Lock lock = b->stack[--b->locks];
	// A READONLY lock's range too: a write through it is undefined in D3D8,
	// but the software device draws it, and GL's copy must hold what the
	// index checks read.
	b->markDirty(lock.offset, lock.size);
	if (lock.flags & LOCK_DISCARD)	// orphaned: the whole storage again (D3D8 leaves the rest undefined; the CPU copy keeps it)
		b->orphan = true;
	// Not while another lock is outstanding: its bytes may still be being
	// written (on another thread: Device.h), and an upload would read them.
	if (b->locks == 0)
		flushBuffer(*b, false);
}

bool GLDeviceImpl::flushBuffer(Buffer &b, bool locked)
{
	uint32_t begin = b.dirtyBegin, end = b.dirtyEnd;
	if (locked)
		for (uint32_t i = 0; i < b.locks; ++i)
		{
			const Buffer::Lock &l = b.stack[i];
			if (!l.size)
				continue;
			begin = begin == end ? l.offset : std::min(begin, l.offset);
			end = std::max(end, l.offset + l.size);
		}
	const bool orphan = b.orphan && (locked || b.locks == 0);
	if (!orphan && begin == end)
		return true;
	if (m_glLost)
		return false;	// the recovery uploads it whole
	current();
	const uint32_t mark = errorMark();
	m_gl.BindBuffer(GL_ARRAY_BUFFER, b.name);
	if (orphan)
		m_gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(b.desc.size), b.bytes.data(), GL_DYNAMIC_DRAW);
	else
		m_gl.BufferSubData(GL_ARRAY_BUFFER, GLintptr(begin), GLsizeiptr(end - begin), b.bytes.data() + begin);
	m_gl.BindBuffer(GL_ARRAY_BUFFER, 0);
	if (!transferDone(mark, "buffer upload"))
		return false;
	b.dirtyBegin = b.dirtyEnd = 0;
	b.orphan = false;
	++m_stats.bufferUploads;
	return true;
}

bool GLDeviceImpl::readPixels(TextureHandle h, uint8_t *rgba, uint32_t width, uint32_t height)
{
	Texture *t = tex(h);
	if (!t || t->isDepth || !rgba || width != t->desc.width || height != t->desc.height)
		return false;
	try
	{
		if (!syncToCpu(*t))
			return false;
		// The software device's answer: the level decoded, then quantized.
		const Level &lv = t->level(0, 0);
		std::vector<Texel> texels(size_t(width) * height);
		decodeLevel(t->desc.format, lv.bytes.data(), lv.pitch, lv.width, lv.height, texels.data());
		for (size_t i = 0; i < texels.size(); ++i)
			for (int c = 0; c < 4; ++c)
				rgba[i * 4 + c] = quantize8(texels[i].c[c]);
	}
	catch (const std::exception &)
	{
		++m_stats.allocationFailures;
		return false;
	}
	return true;
}

void GLDeviceImpl::present()
{
	++m_frames;
	if (m_lost)
		return;	// D3D8: nothing presented until the device is reset
	current();
	if (m_options.window)
	{
		Texture *bb = tex(m_backBuffer);
		if (bb)
		{
			bool synced = false;
			try
			{
				synced = syncToGpu(*bb);
			}
			catch (const std::exception &)
			{
				++m_stats.allocationFailures;
			}
			int ww = 0, wh = 0;
			SDL_GetWindowSizeInPixels(m_window, &ww, &wh);
			// Where the image goes (GLDeviceOptions::presentArea; the whole
			// window by default).
			int area[4] = { 0, 0, ww, wh };
			if (m_options.presentArea && !m_options.presentArea(bb->desc.width, bb->desc.height, ww, wh, area))
				area[0] = area[1] = 0, area[2] = ww, area[3] = wh;
			const bool whole = area[0] == 0 && area[1] == 0 && area[2] == ww && area[3] == wh;
			m_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_readFbo);
			m_gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bb->name, 0);
			m_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
			m_gl.Disable(GL_SCISSOR_TEST);
			if (synced && !whole)
			{
				// The bars black (each draw and clear sets its own masks and colour).
				m_gl.ColorMask(1, 1, 1, 1);
				m_gl.ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
				m_gl.Clear(GL_COLOR_BUFFER_BIT);
			}
			// Row 0 is D3D's top; the window's row 0 its bottom. (Not when the
			// back buffer's CPU pixels could not reach GL: the window keeps
			// the last frame.) 1:1: no filtering.
			const bool exact = GLint(area[2]) == GLint(bb->desc.width) && GLint(area[3]) == GLint(bb->desc.height);
			if (synced)
				m_gl.BlitFramebuffer(0, 0, GLint(bb->desc.width), GLint(bb->desc.height), area[0], wh - area[1], area[0] + area[2],
					wh - (area[1] + area[3]), GL_COLOR_BUFFER_BIT, exact ? GL_NEAREST : GL_LINEAR);
			m_gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
			m_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
		}
		SDL_GL_SwapWindow(m_window);
		m_fboColor = m_fboDepth = TextureHandle{ 0 };
	}
	else
		m_gl.Flush();
}

void GLDeviceImpl::bindTargets(Texture *rt, Texture *ds)
{
	m_gl.BindFramebuffer(GL_FRAMEBUFFER, m_drawFbo);
	if (m_fboColor.id != (rt ? m_renderTarget.id : 0) || m_fboDepth.id != (ds ? m_depthStencil.id : 0))
	{
		m_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt ? rt->name : 0, 0);
		m_gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ds ? ds->name : 0);
		m_gl.DrawBuffer(GL_COLOR_ATTACHMENT0);
		m_fboColor = rt ? m_renderTarget : TextureHandle{ 0 };
		m_fboDepth = ds ? m_depthStencil : TextureHandle{ 0 };
		if (m_options.debug && m_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
			note("framebuffer incomplete: color #%u depth #%u", m_fboColor.id, m_fboDepth.id);
	}
}

void GLDeviceImpl::clear(uint32_t flags, uint32_t color, float z, uint32_t stencil, const Rect *rects, uint32_t rectCount)
{
	Texture *rt = tex(m_renderTarget);
	Texture *ds = tex(m_depthStencil);
	if (!renderable(rt) || m_lost)
		return;
	if (rt->level(0, 0).locked)
	{
		// Device.h: not done while the target is locked (D3D8: undefined).
		++m_stats.lockedTargetDraws;
		return;
	}
	if (ds && !ds->isDepth)
		ds = nullptr;
	int vr[4];
	viewportRect(rt, vr);
	GLbitfield bits = 0;
	if (flags & CLEAR_TARGET)
		bits |= GL_COLOR_BUFFER_BIT;
	if (ds && (flags & CLEAR_ZBUFFER))
		bits |= GL_DEPTH_BUFFER_BIT;
	if (ds && (flags & CLEAR_STENCIL))
		bits |= GL_STENCIL_BUFFER_BIT;
	if (!bits)
		return;
	current();
	try
	{
		// The pixels a rectangle clear keeps must be in GL first.
		if (!syncToGpu(*rt))
			return;
	}
	catch (const std::exception &)
	{
		++m_stats.allocationFailures;
		return;
	}
	bindTargets(rt, ds);
	float c[4];
	colorFromArgb(color, c);
	m_gl.ColorMask(1, 1, 1, rt->storage.alphaOne ? 0 : 1);
	m_gl.DepthMask(1);
	m_gl.StencilMask(0xff);
	m_gl.ClearColor(c[0], c[1], c[2], c[3]);
	m_gl.ClearDepth(double(z > 0.0f ? (z < 1.0f ? z : 1.0f) : 0.0f));
	m_gl.ClearStencil(GLint(stencil & 0xff));
	m_gl.Enable(GL_SCISSOR_TEST);
	const Rect whole = { vr[0], vr[1], vr[2], vr[3] };
	const uint32_t n = rects && rectCount ? rectCount : 1;
	for (uint32_t i = 0; i < n; ++i)
	{
		const Rect r = rects && rectCount ? rects[i] : whole;
		const int x0 = std::max(r.left, vr[0]), y0 = std::max(r.top, vr[1]);
		const int x1 = std::min(r.right, vr[2]), y1 = std::min(r.bottom, vr[3]);
		if (x0 >= x1 || y0 >= y1)
			continue;
		m_gl.Scissor(x0, y0, x1 - x0, y1 - y0);
		m_gl.Clear(bits);
	}
	if (flags & CLEAR_TARGET)
		rt->level(0, 0).gpuDirty = true;
}

// --- Draws ------------------------------------------------------------------

/// SoftwareDevice.cpp's beginRaster: what reaches GL. Points and lines are
/// drawn (the software device counts them unsupported); a shader bound is
/// not emulated.
bool GLDeviceImpl::beginDraw(PrimitiveType type, uint32_t count)
{
	if (type == PT_TRIANGLELIST || type == PT_TRIANGLESTRIP || type == PT_TRIANGLEFAN)
		m_stats.trianglesSubmitted += count;
	if (m_vertexShader.valid() || m_pixelShader.valid())
	{
		++m_stats.unsupportedDraws;
		return false;
	}
	if (m_lost)
	{
		// D3D8 drops draws on a lost device (no GL call: the objects may be gone).
		++m_stats.lostDraws;
		return false;
	}
	m_rt = tex(m_renderTarget);
	m_ds = tex(m_depthStencil);
	if (!renderable(m_rt))
		return false;
	if (m_rt->level(0, 0).locked)
	{
		// Device.h: not drawn while the target is locked (the unlock's CPU
		// pixels would replace what GL drew; the software device agrees).
		++m_stats.lockedTargetDraws;
		return false;
	}
	if (m_ds && !m_ds->isDepth)
		m_ds = nullptr;
	bool unsupported = m_rs[RS_VERTEXBLEND] != 0;
	for (uint32_t i = 0; i < 8; ++i)
		unsupported = unsupported || m_rs[RS_WRAP0 + i] != 0;
	for (uint32_t s = 0; s < MAX_TEXTURE_STAGES && s < m_caps.maxTextureBlendStages && m_tss[s][TSS_COLOROP] != TOP_DISABLE; ++s)
		if (m_tss[s][TSS_MAGFILTER] >= TEXF_FLATCUBIC || m_tss[s][TSS_MINFILTER] >= TEXF_FLATCUBIC
			|| (!m_anisotropy && (m_tss[s][TSS_MAGFILTER] == TEXF_ANISOTROPIC || m_tss[s][TSS_MINFILTER] == TEXF_ANISOTROPIC)))
			unsupported = true;
	if (unsupported)
		++m_stats.unsupportedStates;
	return true;
}

void GLDeviceImpl::buildKey(PrimitiveType type, glsl::ProgramKey &k)
{
	std::memset(&k, 0, sizeof(k));
	const uint32_t fvf = m_fvf;
	const bool pre = (fvf & FVF_POSITION_MASK) == FVF_XYZRHW;
	k.fvf = fvf;
	k.pretransformed = pre;
	k.clipControl = m_clipControl;
	k.lighting = m_rs[RS_LIGHTING] && !pre;
	if (k.lighting)
	{
		for (uint32_t i = 0; i < MAX_LIGHTS; ++i)
			if (m_lightEnabled[i])
				k.lightTypes[k.lightCount++] = uint8_t(m_lights[i].type == LIGHT_POINT || m_lights[i].type == LIGHT_SPOT
					? m_lights[i].type : LIGHT_DIRECTIONAL);
		const bool colorVertex = m_rs[RS_COLORVERTEX] != 0;
		const uint32_t sources[4] = { m_rs[RS_DIFFUSEMATERIALSOURCE], m_rs[RS_AMBIENTMATERIALSOURCE], m_rs[RS_SPECULARMATERIALSOURCE],
			m_rs[RS_EMISSIVEMATERIALSOURCE] };
		for (int i = 0; i < 4; ++i)
			k.materialSource[i] = colorVertex && sources[i] == MCS_COLOR1 && (fvf & FVF_DIFFUSE) ? glsl::SRC_DIFFUSE
				: colorVertex && sources[i] == MCS_COLOR2 && (fvf & FVF_SPECULAR) ? glsl::SRC_SPECULAR : glsl::SRC_MATERIAL;
		k.localViewer = m_rs[RS_LOCALVIEWER] != 0;
	}
	// The normal is normalized with lighting off too (camera-space normal and
	// reflection vector generation read it), as the software device and Wine.
	k.normalize = !pre && m_rs[RS_NORMALIZENORMALS] != 0;
	k.specular = m_rs[RS_SPECULARENABLE] != 0;
	k.fog = m_rs[RS_FOGENABLE] != 0;
	if (k.fog)
	{
		auto mode = [](uint32_t m) { return uint8_t(m == FOG_NONE ? FOG_NONE : m == FOG_LINEAR ? FOG_LINEAR : m == FOG_EXP ? FOG_EXP : FOG_EXP2); };
		k.fogTable = mode(m_rs[RS_FOGTABLEMODE]);
		k.fogVertex = mode(m_rs[RS_FOGVERTEXMODE]);
		k.rangeFog = m_rs[RS_RANGEFOGENABLE] != 0;
		k.affine = m_projection.m[0][3] == 0.0f && m_projection.m[1][3] == 0.0f && m_projection.m[2][3] == 0.0f
			&& m_projection.m[3][3] == 1.0f;
	}
	k.clipPlanes = pre ? 0 : uint8_t(m_rs[RS_CLIPPLANEENABLE] & 0x3f);
	k.flat = m_rs[RS_SHADEMODE] == SHADE_FLAT;
	if (m_rs[RS_ALPHATESTENABLE])
	{
		const uint32_t f = m_rs[RS_ALPHAFUNC];
		k.alphaFunc = f >= CMP_NEVER && f < CMP_ALWAYS ? uint8_t(f) : 0;
	}
	k.zbias = m_rs[RS_ZBIAS] != 0 && m_rs[RS_ZENABLE] && m_ds;
	k.points = type == PT_POINTLIST || m_rs[RS_FILLMODE] == FILL_POINT;
	k.pointScale = m_rs[RS_POINTSCALEENABLE] != 0;
	k.pointSprite = type == PT_POINTLIST && m_rs[RS_POINTSPRITEENABLE] != 0;
	for (uint32_t s = 0; s < MAX_TEXTURE_STAGES && s < m_caps.maxTextureBlendStages; ++s)
	{
		if (m_tss[s][TSS_COLOROP] == TOP_DISABLE)
			break;
		k.stages = uint8_t(s + 1);
		glsl::StageKey &st = k.stage[s];
		const uint32_t *ts = m_tss[s];
		st.colorOp = uint8_t(ts[TSS_COLOROP] <= TOP_LERP ? ts[TSS_COLOROP] : TOP_SELECTARG1);
		st.alphaOp = uint8_t(ts[TSS_ALPHAOP] <= TOP_LERP ? ts[TSS_ALPHAOP] : TOP_SELECTARG1);
		st.colorArg[0] = uint8_t(ts[TSS_COLORARG0]);
		st.colorArg[1] = uint8_t(ts[TSS_COLORARG1]);
		st.colorArg[2] = uint8_t(ts[TSS_COLORARG2]);
		st.alphaArg[0] = uint8_t(ts[TSS_ALPHAARG0]);
		st.alphaArg[1] = uint8_t(ts[TSS_ALPHAARG1]);
		st.alphaArg[2] = uint8_t(ts[TSS_ALPHAARG2]);
		st.resultTemp = (ts[TSS_RESULTARG] & TA_SELECTMASK) == TA_TEMP;
		Texture *t = tex(m_stageTexture[s]);
		if (t && !t->isDepth)	// a depth surface samples as unbound (white), as in the software device
			st.texture = t->desc.type == TextureType::Cube ? glsl::TEX_CUBE : t->desc.type == TextureType::Volume ? glsl::TEX_3D : glsl::TEX_2D;
		const unsigned want = t && t->desc.type != TextureType::Texture2D ? 3 : 2;
		const uint32_t flags = ts[TSS_TEXTURETRANSFORMFLAGS];
		st.coordCount = uint8_t(ttffCount(flags) ? ttffCount(flags) : want);
		st.projected = (flags & TTFF_PROJECTED) != 0;
		st.tciMode = pre ? 0 : uint8_t((ts[TSS_TEXCOORDINDEX] >> 16) <= 3 ? ts[TSS_TEXCOORDINDEX] >> 16 : 0);
		st.tciSet = uint8_t(ts[TSS_TEXCOORDINDEX] & 7);
		st.ttffCount = uint8_t(ttffCount(flags));
		if (st.texture != glsl::TEX_NONE)
		{
			auto linear = [](uint32_t f) { return f >= TEXF_LINEAR; };
			if (linear(ts[TSS_MAGFILTER]) != linear(ts[TSS_MINFILTER]))
				st.filter |= glsl::FILTER_MAG_SPLIT;
			// Anisotropic stages magnify through the magnification sampler
			// too: GL adds the minification sampler's LOD bias (MIPMAPLODBIAS,
			// for textureGrad) to an explicit textureLod level as well.
			if (m_anisotropy && ts[TSS_MINFILTER] == TEXF_ANISOTROPIC)
				st.filter |= glsl::FILTER_ANISOTROPIC | glsl::FILTER_MAG_SPLIT;
		}
	}
}

Program *GLDeviceImpl::program(const glsl::ProgramKey &key)
{
	const std::string id(reinterpret_cast<const char *>(&key), sizeof(key));
	auto it = m_programs.find(id);
	if (it != m_programs.end())
	{
		++m_stats.programCacheHits;
		return it->second.ok ? &it->second : nullptr;
	}
	// The GL names are this scope's until the cache holds the program: an
	// allocation failing on the way (the sources, a log, the cache entry:
	// the caller catches it) deletes them. Shaders are detached before they
	// are deleted: a deleted shader still attached stays alive.
	struct Names
	{
		GLApi &gl;
		GLuint vs = 0, fs = 0, prog = 0;
		void dropShaders()
		{
			for (GLuint *s : { &vs, &fs })
				if (*s)
				{
					if (prog)
						gl.DetachShader(prog, *s);
					gl.DeleteShader(*s);
					*s = 0;
				}
		}
		~Names()
		{
			dropShaders();
			if (prog)
				gl.DeleteProgram(prog);
		}
	} names{ m_gl };
	allocationPoint();
	const glsl::Programs src = glsl::generate(key);
	auto compile = [&](GLenum type, const std::string &text, GLuint &s) {
		s = m_gl.CreateShader(type);
		const GLchar *str = text.c_str();
		m_gl.ShaderSource(s, 1, &str, nullptr);
		m_gl.CompileShader(s);
		GLint ok = 0, length = 0;
		m_gl.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
		m_gl.GetShaderiv(s, GL_INFO_LOG_LENGTH, &length);
		allocationPoint();
		if (length > 1)
		{
			std::string log(size_t(length), '\0');
			m_gl.GetShaderInfoLog(s, length, nullptr, &log[0]);
			++m_stats.shaderLogs;
			note("%s shader log: %s", type == GL_VERTEX_SHADER ? "vertex" : "fragment", log.c_str());
		}
		if (!ok)
			note("program source:\n%s", text.c_str());
		return ok != 0;
	};
	Program p;
	bool ok = compile(GL_VERTEX_SHADER, src.vertex, names.vs) && compile(GL_FRAGMENT_SHADER, src.fragment, names.fs);
	if (ok)
	{
		names.prog = m_gl.CreateProgram();
		m_gl.AttachShader(names.prog, names.vs);
		m_gl.AttachShader(names.prog, names.fs);
		m_gl.LinkProgram(names.prog);
		GLint linked = 0, length = 0;
		m_gl.GetProgramiv(names.prog, GL_LINK_STATUS, &linked);
		m_gl.GetProgramiv(names.prog, GL_INFO_LOG_LENGTH, &length);
		allocationPoint();
		std::string log;
		if (length > 1)
		{
			log.resize(size_t(length));
			m_gl.GetProgramInfoLog(names.prog, length, nullptr, &log[0]);
		}
		if (!m_injectedProgramLog.empty())
			log = m_injectedProgramLog;
		if (programLogMatters(linked != 0, log))
		{
			++m_stats.shaderLogs;
			note("program log: %s", log.c_str());
		}
		ok = linked != 0;
	}
	names.dropShaders();	// the linked program keeps its code
	if (ok)
	{
		p.id = names.prog;
		for (int u = 0; u < Program::U_COUNT; ++u)
			p.loc[u] = m_gl.GetUniformLocation(p.id, kUniformNames[u]);
	}
	p.ok = ok;
	// The cache entry: a failed program is cached too (without a name: its
	// draws are counted in failedProgramDraws, not compiled again). Before
	// the program is ever current: a deleted program stays alive while it
	// is.
	allocationPoint();
	auto ins = m_programs.emplace(id, p);
	if (ok)
		names.prog = 0;	// the cache's now (a program that failed to link is deleted with NAMES)
	if (ok)
	{
		m_gl.UseProgram(p.id);
		for (unsigned s = 0; s < key.stages; ++s)
		{
			char name[16];
			std::snprintf(name, sizeof(name), "u_tex%u", s);
			const GLint loc = m_gl.GetUniformLocation(p.id, name);
			if (loc >= 0)
				m_gl.Uniform1i(loc, GLint(s));
			std::snprintf(name, sizeof(name), "u_texM%u", s);
			const GLint mag = m_gl.GetUniformLocation(p.id, name);
			if (mag >= 0)
				m_gl.Uniform1i(mag, GLint(glsl::MAG_UNIT_BASE + s));
		}
		++m_stats.programsLinked;
	}
	else
		++m_stats.programFailures;
	return ins.first->second.ok ? &ins.first->second : nullptr;
}

void GLDeviceImpl::setUniforms(const Program &p, const glsl::ProgramKey &key)
{
	auto mat4 = [&](int u, const Matrix4 &m) { if (p.loc[u] >= 0) m_gl.UniformMatrix4fv(p.loc[u], 1, 0, &m.m[0][0]); };
	auto vec4 = [&](int u, const float *v, int n = 1) { if (p.loc[u] >= 0) m_gl.Uniform4fv(p.loc[u], n, v); };
	auto vec3 = [&](int u, const float *v, int n = 1) { if (p.loc[u] >= 0) m_gl.Uniform3fv(p.loc[u], n, v); };
	auto color = [&](int u, const Color4 &c) { vec4(u, &c.r); };
	auto scalar = [&](int u, float v) { if (p.loc[u] >= 0) m_gl.Uniform1f(p.loc[u], v); };
	// D3D's viewport and the target, for the vertex program's mapping to
	// GL's window (the GL viewport covers the whole target).
	const float vp[4] = { float(m_viewport.x), float(m_viewport.y), float(m_viewport.width * 0.5), float(m_viewport.height * 0.5) };
	const float target[2] = { float(2.0 / m_rt->desc.width), float(2.0 / m_rt->desc.height) };
	vec4(Program::U_VP, vp);
	if (p.loc[Program::U_TARGET] >= 0)
		m_gl.Uniform2fv(p.loc[Program::U_TARGET], 1, target);
	// Level 0's size (the level of detail is in its texels), the bias, and
	// each stage's largest level (stageBase).
	float texSize[MAX_TEXTURE_STAGES][3] = {}, lodBias[MAX_TEXTURE_STAGES] = {}, base[MAX_TEXTURE_STAGES] = {};
	for (unsigned s = 0; s < key.stages; ++s)
		if (const Texture *t = tex(m_stageTexture[s]))
		{
			texSize[s][0] = float(t->desc.width);
			texSize[s][1] = float(t->desc.height);
			texSize[s][2] = float(t->desc.depth);
			lodBias[s] = asFloat(m_tss[s][TSS_MIPMAPLODBIAS]);
			base[s] = float(stageBase(*t, s));
		}
	if (p.loc[Program::U_TEXSIZE] >= 0)
		m_gl.Uniform3fv(p.loc[Program::U_TEXSIZE], MAX_TEXTURE_STAGES, &texSize[0][0]);
	if (p.loc[Program::U_LODBIAS] >= 0)
		m_gl.Uniform1fv(p.loc[Program::U_LODBIAS], MAX_TEXTURE_STAGES, lodBias);
	if (p.loc[Program::U_BASE] >= 0)
		m_gl.Uniform1fv(p.loc[Program::U_BASE], MAX_TEXTURE_STAGES, base);
	if (!key.pretransformed)
	{
		// The same products, in the same order, as the software device.
		const Matrix4 wv = m_world * m_view;
		const Matrix4 wvp = wv * m_projection;
		mat4(Program::U_WV, wv);
		mat4(Program::U_WVP, wvp);
		mat4(Program::U_WORLD, m_world);
		const float (*a)[4] = wv.m;
		const float c00 = a[1][1] * a[2][2] - a[1][2] * a[2][1];
		const float c01 = a[1][2] * a[2][0] - a[1][0] * a[2][2];
		const float c02 = a[1][0] * a[2][1] - a[1][1] * a[2][0];
		const float det = a[0][0] * c00 + a[0][1] * c01 + a[0][2] * c02;
		const float inv = det != 0.0f ? 1.0f / det : 0.0f;
		const float n[9] = { c00 * inv, c01 * inv, c02 * inv,
			(a[0][2] * a[2][1] - a[0][1] * a[2][2]) * inv, (a[0][0] * a[2][2] - a[0][2] * a[2][0]) * inv, (a[0][1] * a[2][0] - a[0][0] * a[2][1]) * inv,
			(a[0][1] * a[1][2] - a[0][2] * a[1][1]) * inv, (a[0][2] * a[1][0] - a[0][0] * a[1][2]) * inv, (a[0][0] * a[1][1] - a[0][1] * a[1][0]) * inv };
		if (p.loc[Program::U_NORMALMAT] >= 0)
			m_gl.UniformMatrix3fv(p.loc[Program::U_NORMALMAT], 1, 0, n);
		if (p.loc[Program::U_TEXMAT] >= 0)
			m_gl.UniformMatrix4fv(p.loc[Program::U_TEXMAT], MAX_TEXTURE_STAGES, 0, &m_textureMatrix[0].m[0][0]);
		if (key.clipPlanes)
			vec4(Program::U_CLIPPLANE, &m_clipPlanes[0][0], MAX_CLIP_PLANES);
	}
	if (key.lighting)
	{
		color(Program::U_MATDIFFUSE, m_material.diffuse);
		color(Program::U_MATAMBIENT, m_material.ambient);
		color(Program::U_MATSPECULAR, m_material.specular);
		color(Program::U_MATEMISSIVE, m_material.emissive);
		scalar(Program::U_POWER, m_material.power);
		float amb[4];
		colorFromArgb(m_rs[RS_AMBIENT], amb);
		vec4(Program::U_AMBIENT, amb);
		// Eye-space lights, as the software device's prepareDraw.
		float pos[MAX_LIGHTS][3] = {}, dir[MAX_LIGHTS][3] = {}, spot[MAX_LIGHTS][3] = {};
		float diffuse[MAX_LIGHTS][4] = {}, specular[MAX_LIGHTS][4] = {}, ambient[MAX_LIGHTS][4] = {}, att[MAX_LIGHTS][4] = {};
		unsigned n = 0;
		for (uint32_t i = 0; i < MAX_LIGHTS; ++i)
		{
			if (!m_lightEnabled[i])
				continue;
			const Light &l = m_lights[i];
			const float (*v)[4] = m_view.m;
			for (int c = 0; c < 3; ++c)
			{
				pos[n][c] = l.position.x * v[0][c] + l.position.y * v[1][c] + l.position.z * v[2][c] + v[3][c];
				dir[n][c] = l.direction.x * v[0][c] + l.direction.y * v[1][c] + l.direction.z * v[2][c];
			}
			const float len = std::sqrt(dir[n][0] * dir[n][0] + dir[n][1] * dir[n][1] + dir[n][2] * dir[n][2]);
			if (len > 0.0f)
				for (int c = 0; c < 3; ++c)
					dir[n][c] /= len;
			std::memcpy(diffuse[n], &l.diffuse, 16);
			std::memcpy(specular[n], &l.specular, 16);
			std::memcpy(ambient[n], &l.ambient, 16);
			att[n][0] = l.range;
			att[n][1] = l.attenuation0;
			att[n][2] = l.attenuation1;
			att[n][3] = l.attenuation2;
			if (l.type == LIGHT_SPOT)
			{
				spot[n][0] = detmath::cos(l.theta * 0.5f);
				spot[n][1] = detmath::cos(l.phi * 0.5f);
				spot[n][2] = l.falloff;
			}
			++n;
		}
		vec3(Program::U_LIGHTPOS, &pos[0][0], MAX_LIGHTS);
		vec3(Program::U_LIGHTDIR, &dir[0][0], MAX_LIGHTS);
		vec3(Program::U_LIGHTSPOT, &spot[0][0], MAX_LIGHTS);
		vec4(Program::U_LIGHTDIFFUSE, &diffuse[0][0], MAX_LIGHTS);
		vec4(Program::U_LIGHTSPECULAR, &specular[0][0], MAX_LIGHTS);
		vec4(Program::U_LIGHTAMBIENT, &ambient[0][0], MAX_LIGHTS);
		vec4(Program::U_LIGHTATT, &att[0][0], MAX_LIGHTS);
	}
	const float fog[3] = { asFloat(m_rs[RS_FOGSTART]), asFloat(m_rs[RS_FOGEND]), asFloat(m_rs[RS_FOGDENSITY]) };
	vec3(Program::U_FOGPARAMS, fog);
	float fogColor[4], tfactor[4];
	colorFromArgb(m_rs[RS_FOGCOLOR], fogColor);
	colorFromArgb(m_rs[RS_TEXTUREFACTOR], tfactor);
	vec4(Program::U_FOGCOLOR, fogColor);
	vec4(Program::U_TFACTOR, tfactor);
	scalar(Program::U_ALPHAREF, float(m_rs[RS_ALPHAREF] & 0xff));
	scalar(Program::U_ZBIAS, float(double(m_rs[RS_ZBIAS]) * 256.0 / 16777215.0));
	if (key.points)
	{
		// D3D8 clamps to POINTSIZE_MIN .. POINTSIZE_MAX and the caps' limit.
		const float point[4] = { asFloat(m_rs[RS_POINTSIZE]), asFloat(m_rs[RS_POINTSIZE_MIN]),
			std::min(asFloat(m_rs[RS_POINTSIZE_MAX]), m_caps.maxPointSize), float(m_viewport.height) };
		const float scale[3] = { asFloat(m_rs[RS_POINTSCALE_A]), asFloat(m_rs[RS_POINTSCALE_B]), asFloat(m_rs[RS_POINTSCALE_C]) };
		vec4(Program::U_POINT, point);
		vec3(Program::U_POINTSCALE, scale);
	}
	float bump[MAX_TEXTURE_STAGES][4], bumpL[MAX_TEXTURE_STAGES][2];
	for (uint32_t s = 0; s < MAX_TEXTURE_STAGES; ++s)
	{
		bump[s][0] = asFloat(m_tss[s][TSS_BUMPENVMAT00]);
		bump[s][1] = asFloat(m_tss[s][TSS_BUMPENVMAT01]);
		bump[s][2] = asFloat(m_tss[s][TSS_BUMPENVMAT10]);
		bump[s][3] = asFloat(m_tss[s][TSS_BUMPENVMAT11]);
		bumpL[s][0] = asFloat(m_tss[s][TSS_BUMPENVLSCALE]);
		bumpL[s][1] = asFloat(m_tss[s][TSS_BUMPENVLOFFSET]);
	}
	vec4(Program::U_BUMP, &bump[0][0], MAX_TEXTURE_STAGES);
	if (p.loc[Program::U_BUMPL] >= 0)
		m_gl.Uniform2fv(p.loc[Program::U_BUMPL], MAX_TEXTURE_STAGES, &bumpL[0][0]);
}

void GLDeviceImpl::applyState(const glsl::ProgramKey &key)
{
	auto enable = [&](GLenum cap, bool on) { if (on) m_gl.Enable(cap); else m_gl.Disable(cap); };
	// Blending (SoftwareDevice.cpp, shadePixel): BOTHSRCALPHA / BOTHINVSRCALPHA
	// as the source factor set the destination factor too.
	enable(GL_BLEND, m_rs[RS_ALPHABLENDENABLE] != 0);
	const uint32_t srcBlend = m_rs[RS_SRCBLEND];
	const bool both = srcBlend == BLEND_BOTHSRCALPHA || srcBlend == BLEND_BOTHINVSRCALPHA;
	const uint32_t dstBlend = both ? srcBlend : m_rs[RS_DESTBLEND];
	const GLenum sf = glBlend(srcBlend, true), df = glBlend(dstBlend, false);
	// SRCALPHASAT's alpha factor is 1 (GL's too).
	m_gl.BlendFuncSeparate(sf, df, sf, df);
	switch (m_rs[RS_BLENDOP])
	{
	case BLENDOP_SUBTRACT: m_gl.BlendEquation(GL_FUNC_SUBTRACT); break;
	case BLENDOP_REVSUBTRACT: m_gl.BlendEquation(GL_FUNC_REVERSE_SUBTRACT); break;
	case BLENDOP_MIN: m_gl.BlendEquation(GL_MIN); break;
	case BLENDOP_MAX: m_gl.BlendEquation(GL_MAX); break;
	default: m_gl.BlendEquation(GL_FUNC_ADD); break;
	}
	// Depth and stencil: tested only with a depth-stencil surface bound.
	const bool depth = m_ds && m_rs[RS_ZENABLE];
	enable(GL_DEPTH_TEST, depth);
	m_gl.DepthFunc(glCompare(m_rs[RS_ZFUNC]));
	m_gl.DepthMask(depth && m_rs[RS_ZWRITEENABLE] ? 1 : 0);
	enable(GL_STENCIL_TEST, m_ds && m_rs[RS_STENCILENABLE]);
	m_gl.StencilFunc(glCompare(m_rs[RS_STENCILFUNC]), GLint(m_rs[RS_STENCILREF] & 0xff), m_rs[RS_STENCILMASK] & 0xff);
	m_gl.StencilOp(glStencilOp(m_rs[RS_STENCILFAIL]), glStencilOp(m_rs[RS_STENCILZFAIL]), glStencilOp(m_rs[RS_STENCILPASS]));
	m_gl.StencilMask(m_rs[RS_STENCILWRITEMASK] & 0xff);
	// Culling by D3D's screen winding: with y down, a clockwise triangle has
	// a positive area, which GL calls counter-clockwise (y up); D3D's
	// CULL_CCW culls negative areas, GL's back faces.
	const uint32_t cull = m_rs[RS_CULLMODE];
	enable(GL_CULL_FACE, cull == CULL_CW || cull == CULL_CCW);
	m_gl.FrontFace(GL_CCW);
	m_gl.CullFace(cull == CULL_CW ? GL_FRONT : GL_BACK);
	const uint32_t fill = m_rs[RS_FILLMODE];
	m_gl.PolygonMode(GL_FRONT_AND_BACK, fill == FILL_POINT ? GL_POINT : fill == FILL_WIREFRAME ? GL_LINE : GL_FILL);
	const uint32_t mask = m_rs[RS_COLORWRITEENABLE];
	m_gl.ColorMask(mask & COLORWRITE_RED ? 1 : 0, mask & COLORWRITE_GREEN ? 1 : 0, mask & COLORWRITE_BLUE ? 1 : 0,
		(mask & COLORWRITE_ALPHA) && !m_rt->storage.alphaOne ? 1 : 0);
	// The viewport covers the target (the vertex program maps D3D's); the
	// scissor is D3D's viewport within it.
	int vr[4];
	viewportRect(m_rt, vr);
	m_gl.Viewport(0, 0, GLsizei(m_rt->desc.width), GLsizei(m_rt->desc.height));
	m_gl.Enable(GL_SCISSOR_TEST);
	m_gl.Scissor(vr[0], vr[1], std::max(0, vr[2] - vr[0]), std::max(0, vr[3] - vr[1]));
	if (key.pretransformed)
	{
		m_gl.DepthRange(0.0, 1.0);
		m_gl.Enable(GL_DEPTH_CLAMP);	// pretransformed z is clamped, never clipped
	}
	else
	{
		m_gl.DepthRange(m_viewport.minZ, m_viewport.maxZ);
		m_gl.Disable(GL_DEPTH_CLAMP);
	}
	for (int p = 0; p < MAX_CLIP_PLANES; ++p)
		enable(GL_CLIP_DISTANCE0 + p, (key.clipPlanes >> p) & 1);
}

void GLDeviceImpl::bindStages(const glsl::ProgramKey &key)
{
	// Per stage, in sampler objects (never the texture object, which every
	// stage the texture is bound to shares): the program passes the level
	// (max(lod, base); base for magnified pixels), the samplers give the
	// kernels. A texture's GL_TEXTURE_BASE_LEVEL stays 0.
	auto linear = [](uint32_t f) { return f >= TEXF_LINEAR; };
	for (unsigned s = 0; s < key.stages; ++s)
	{
		const glsl::StageKey &st = key.stage[s];
		if (st.texture == glsl::TEX_NONE)
			continue;
		Texture *t = tex(m_stageTexture[s]);
		const uint32_t *ts = m_tss[s];
		const uint32_t base = stageBase(*t, s);
		const uint32_t mip = ts[TSS_MIPFILTER];
		const bool minLinear = linear(ts[TSS_MINFILTER]), magLinear = linear(ts[TSS_MAGFILTER]);
		const bool split = (st.filter & glsl::FILTER_MAG_SPLIT) != 0, aniso = (st.filter & glsl::FILTER_ANISOTROPIC) != 0;
		// Without a mip filter only level BASE is sampled: plain filtering at
		// base 0, else the nearest mipmap held at BASE.
		GLenum minFilter = minLinear ? GL_LINEAR : GL_NEAREST;
		float minLod = -1000.0f, maxLod = 1000.0f;
		if (mip == TEXF_POINT)
			minFilter = minLinear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;
		else if (mip >= TEXF_LINEAR)
			minFilter = minLinear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR;
		else if (base > 0)
		{
			minFilter = minLinear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;
			minLod = maxLod = float(base);
		}
		// textureGrad (anisotropic): GL's own level, clamped to the base here.
		if (aniso)
			minLod = std::max(minLod, float(base));
		// A cube map clamps on each face whatever the address modes (Wine's
		// D3D8 cube maps; no seamless filtering: GL's default).
		const bool cube = st.texture == glsl::TEX_CUBE;
		auto wrap = [&](GLuint smp) {
			m_gl.SamplerParameteri(smp, GL_TEXTURE_WRAP_S, cube ? GL_CLAMP_TO_EDGE : GLint(glAddress(ts[TSS_ADDRESSU], m_mirrorOnce)));
			m_gl.SamplerParameteri(smp, GL_TEXTURE_WRAP_T, cube ? GL_CLAMP_TO_EDGE : GLint(glAddress(ts[TSS_ADDRESSV], m_mirrorOnce)));
			m_gl.SamplerParameteri(smp, GL_TEXTURE_WRAP_R, cube ? GL_CLAMP_TO_EDGE : GLint(glAddress(ts[TSS_ADDRESSW], m_mirrorOnce)));
			float border[4];
			colorFromArgb(ts[TSS_BORDERCOLOR], border);
			m_gl.SamplerParameterfv(smp, GL_TEXTURE_BORDER_COLOR, border);
		};
		m_gl.ActiveTexture(GL_TEXTURE0 + s);
		m_gl.BindTexture(t->target, t->name);
		const GLuint smp = m_samplers[s];
		m_gl.BindSampler(s, smp);
		m_gl.SamplerParameteri(smp, GL_TEXTURE_MIN_FILTER, GLint(minFilter));
		// With a separate magnification sampler this one only minifies: its
		// magnification filter is the minification kernel (so that GL's c =
		// 0.5 switch-over for LINEAR / NEAREST_MIPMAP_* never applies).
		m_gl.SamplerParameteri(smp, GL_TEXTURE_MAG_FILTER, (split ? minLinear : magLinear) ? GL_LINEAR : GL_NEAREST);
		m_gl.SamplerParameterf(smp, GL_TEXTURE_MIN_LOD, minLod);
		m_gl.SamplerParameterf(smp, GL_TEXTURE_MAX_LOD, maxLod);
		// The program adds MIPMAPLODBIAS to its level; textureGrad's is GL's.
		m_gl.SamplerParameterf(smp, GL_TEXTURE_LOD_BIAS, aniso ? asFloat(ts[TSS_MIPMAPLODBIAS]) : 0.0f);
		wrap(smp);
		if (m_anisotropy)
			m_gl.SamplerParameterf(smp, GL_TEXTURE_MAX_ANISOTROPY,
				aniso ? std::min(m_maxAnisotropy, float(std::max(1u, std::min(ts[TSS_MAXANISOTROPY], 16u)))) : 1.0f);
		if (split)
		{
			// Magnified pixels: level BASE through the magnification kernel.
			const GLuint mag = m_magSamplers[s];
			m_gl.ActiveTexture(GL_TEXTURE0 + glsl::MAG_UNIT_BASE + s);
			m_gl.BindTexture(t->target, t->name);
			m_gl.BindSampler(glsl::MAG_UNIT_BASE + s, mag);
			m_gl.SamplerParameteri(mag, GL_TEXTURE_MIN_FILTER, magLinear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST);
			m_gl.SamplerParameteri(mag, GL_TEXTURE_MAG_FILTER, magLinear ? GL_LINEAR : GL_NEAREST);
			m_gl.SamplerParameterf(mag, GL_TEXTURE_MIN_LOD, -1000.0f);
			m_gl.SamplerParameterf(mag, GL_TEXTURE_MAX_LOD, 1000.0f);
			m_gl.SamplerParameterf(mag, GL_TEXTURE_LOD_BIAS, 0.0f);
			wrap(mag);
		}
	}
}

void GLDeviceImpl::setAttributes(uint32_t fvf, GLuint buffer, uintptr_t base, uint32_t stride)
{
	m_gl.BindBuffer(GL_ARRAY_BUFFER, buffer);
	for (GLuint i = 0; i < 13; ++i)
		m_gl.DisableVertexAttribArray(i);
	auto attrib = [&](GLuint index, GLint size, GLenum type, bool normalized, uintptr_t offset) {
		m_gl.EnableVertexAttribArray(index);
		m_gl.VertexAttribPointer(index, size, type, normalized ? 1 : 0, GLsizei(stride), reinterpret_cast<const void *>(base + offset));
	};
	uintptr_t off = 0;
	switch (fvf & FVF_POSITION_MASK)
	{
	case FVF_XYZRHW: attrib(0, 4, GL_FLOAT, false, 0); off = 16; break;
	case FVF_XYZB1: attrib(0, 3, GL_FLOAT, false, 0); off = 16; break;
	case FVF_XYZB2: attrib(0, 3, GL_FLOAT, false, 0); off = 20; break;
	case FVF_XYZB3: attrib(0, 3, GL_FLOAT, false, 0); off = 24; break;
	case FVF_XYZB4: attrib(0, 3, GL_FLOAT, false, 0); off = 28; break;
	case FVF_XYZB5: attrib(0, 3, GL_FLOAT, false, 0); off = 32; break;
	default: attrib(0, 3, GL_FLOAT, false, 0); off = 12; break;
	}
	if (fvf & FVF_NORMAL)
		attrib(1, 3, GL_FLOAT, false, off), off += 12;
	if (fvf & FVF_PSIZE)
		attrib(2, 1, GL_FLOAT, false, off), off += 4;
	// D3DCOLOR: B, G, R, A bytes.
	if (fvf & FVF_DIFFUSE)
		attrib(3, GL_BGRA, GL_UNSIGNED_BYTE, true, off), off += 4;
	if (fvf & FVF_SPECULAR)
		attrib(4, GL_BGRA, GL_UNSIGNED_BYTE, true, off), off += 4;
	const unsigned sets = std::min(8u, (fvf & FVF_TEXCOUNT_MASK) >> FVF_TEXCOUNT_SHIFT);
	for (unsigned s = 0; s < sets; ++s)
	{
		const unsigned n = fvfTexCoordFloats(fvf, s);
		attrib(5 + s, GLint(n), GL_FLOAT, false, off);
		off += 4 * n;
	}
}

template <class Call> void GLDeviceImpl::issue(PrimitiveType type, GLuint buffer, uintptr_t base, uint32_t stride, Call call)
{
	current();
	glsl::ProgramKey key;
	buildKey(type, key);
	// What GL reads must hold the CPU's latest bytes; a draw whose target or
	// textures could not be uploaded is not issued.
	bool synced = syncToGpu(*m_rt);
	for (unsigned s = 0; s < key.stages; ++s)
		if (key.stage[s].texture != glsl::TEX_NONE)
			synced = syncToGpu(*tex(m_stageTexture[s])) && synced;
	if (!synced)
		return;
	Program *p = program(key);
	if (!p)
	{
		++m_stats.failedProgramDraws;
		return;
	}
	bindTargets(m_rt, m_ds);
	m_gl.UseProgram(p->id);
	setUniforms(*p, key);
	applyState(key);
	bindStages(key);
	m_gl.BindVertexArray(m_vao);
	setAttributes(m_fvf, buffer, base, stride);
	call();
	m_rt->level(0, 0).gpuDirty = true;
	++m_stats.drawsIssued;
}

void GLDeviceImpl::drawPrimitive(PrimitiveType type, uint32_t startVertex, uint32_t count)
{
	++m_stats.draws;
	const validate::DrawVerdict verdict = validate::drawCommon(type, count, m_fvf, m_caps);
	if (verdict == validate::DRAW_EMPTY)
		return;
	Buffer *vb = buf(m_stream);
	const uint64_t n = primitiveVertexCount(type, count);
	uint64_t offset = 0, size = 0;
	if (verdict == validate::DRAW_INVALID || !vb || vb->desc.kind != BufferKind::Vertex
		|| !validate::vertexRange(m_fvf, m_stride, m_caps, startVertex, n, vb->bytes.size(), offset, size))
	{
		invalidDraw();
		return;
	}
	try
	{
		if (!beginDraw(type, count))
			return;
		// GL's copy as the CPU's: closed locks' writes and (D3D8: undefined,
		// drawn as they are by the software device) outstanding ones'.
		if (!flushBuffer(*vb, true))
			return;
		issue(type, vb->name, 0, m_stride, [&] { m_gl.DrawArrays(glPrimitive(type), GLint(startVertex), GLsizei(n)); });
	}
	catch (const std::exception &)
	{
		++m_stats.allocationFailures;
	}
}

void GLDeviceImpl::drawIndexedPrimitive(PrimitiveType type, uint32_t minIndex, uint32_t vertexCount, uint32_t startIndex, uint32_t count)
{
	++m_stats.draws;
	const validate::DrawVerdict verdict = validate::drawCommon(type, count, m_fvf, m_caps);
	if (verdict == validate::DRAW_EMPTY)
		return;
	Buffer *vb = buf(m_stream);
	Buffer *ib = buf(m_indices);
	const uint64_t n = primitiveVertexCount(type, count);
	// With a lock of the index buffer outstanding its bytes may change under
	// the draw (a write through the lock, perhaps on another thread): the
	// draw's indices are copied once, and that copy is both checked and given
	// to GL (an index GL draws is always one that was checked).
	std::vector<uint8_t> snapshot;
	const uint8_t *indices = ib ? ib->bytes.data() : nullptr;
	uint64_t indexBytes = ib ? ib->bytes.size() : 0;
	uint32_t first = startIndex;
	const unsigned isz = ib ? validate::indexSize(ib->desc.kind) : 2;
	try
	{
		if (ib && ib->locks && verdict != validate::DRAW_INVALID && validate::indexRange(startIndex, n, isz, indexBytes))
		{
			snapshot.assign(indices + uint64_t(startIndex) * isz, indices + (uint64_t(startIndex) + n) * isz);
			indices = snapshot.data();
			indexBytes = snapshot.size();
			first = 0;
		}
	}
	catch (const std::exception &)
	{
		++m_stats.allocationFailures;
		return;
	}
	if (verdict == validate::DRAW_INVALID || !vb || !ib
		|| !validate::indexedDraw(m_fvf, m_stride, m_caps, vb->desc.kind, vb->bytes.size(), ib->desc.kind, indices,
			indexBytes, m_baseVertex, minIndex, vertexCount, first, n))
	{
		invalidDraw();
		return;
	}
	try
	{
		if (!beginDraw(type, count))
			return;
		// Test-only: a writer between the check's read and GL's.
		if (m_betweenIndexReads)
			m_betweenIndexReads(m_betweenIndexReadsUser);
		if (!flushBuffer(*vb, true) || !flushBuffer(*ib, true))
			return;
		if (!snapshot.empty())
		{
			// GL draws the checked copy; the range is uploaded again from the
			// CPU's bytes once the locks close.
			ib->markDirty(uint32_t(uint64_t(startIndex) * isz), uint32_t(snapshot.size()));
			const uint32_t mark = errorMark();
			m_gl.BindBuffer(GL_ARRAY_BUFFER, ib->name);
			m_gl.BufferSubData(GL_ARRAY_BUFFER, GLintptr(uint64_t(startIndex) * isz), GLsizeiptr(snapshot.size()), snapshot.data());
			m_gl.BindBuffer(GL_ARRAY_BUFFER, 0);
			if (!transferDone(mark, "index upload"))
				return;
			++m_stats.bufferUploads;
		}
		// Every index's vertex lies in the buffer (indexedDraw), also outside
		// minIndex / vertexCount: no range is given to GL.
		issue(type, vb->name, 0, m_stride, [&] {
			m_gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, ib->name);
			m_gl.DrawElementsBaseVertex(glPrimitive(type), GLsizei(n), isz == 4 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT,
				reinterpret_cast<const void *>(uintptr_t(startIndex) * isz), GLint(m_baseVertex));
		});
	}
	catch (const std::exception &)
	{
		++m_stats.allocationFailures;
	}
}

void GLDeviceImpl::drawPrimitiveUP(PrimitiveType type, uint32_t count, const void *vertices, uint32_t stride)
{
	++m_stats.draws;
	m_stream = BufferHandle{ 0 };
	m_stride = 0;
	const validate::DrawVerdict verdict = validate::drawCommon(type, count, m_fvf, m_caps);
	if (verdict == validate::DRAW_EMPTY)
		return;
	const uint64_t n = primitiveVertexCount(type, count);
	uint64_t size = 0;
	if (verdict == validate::DRAW_INVALID || !vertices || !validate::userPointerBytes(m_fvf, stride, m_caps, n, size))
	{
		invalidDraw();
		return;
	}
	try
	{
		if (!beginDraw(type, count))
			return;
		current();
		// The caller's (n - 1) * stride + the FVF's size bytes, orphaning the
		// previous draw's.
		// A refused upload abandons the draw (GL's buffer may hold the
		// previous draw's vertices, or none).
		const uint32_t mark = errorMark();
		m_gl.BindBuffer(GL_ARRAY_BUFFER, m_upBuffer);
		m_gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(size), vertices, GL_STREAM_DRAW);
		if (!transferDone(mark, "vertex upload"))
			return;
		++m_stats.bufferUploads;
		issue(type, m_upBuffer, 0, stride, [&] { m_gl.DrawArrays(glPrimitive(type), 0, GLsizei(n)); });
	}
	catch (const std::exception &)
	{
		++m_stats.allocationFailures;
	}
}

} // namespace

uint32_t glDevicesOnWindow(const void *window)
{
	std::lock_guard<std::mutex> lock(g_windowUsersMutex);
	const auto it = g_windowUsers.find(window);
	return it == g_windowUsers.end() ? 0 : it->second;
}

bool programLogMatters(bool linked, const std::string &log)
{
	size_t at = 0;
	while (at < log.size())
	{
		const size_t end = std::min(log.find('\n', at), log.size());
		const std::string line = log.substr(at, end - at).c_str();	// (without the terminator)
		if (!line.empty() && (!linked || line.compare(0, 32, "WARNING: Output of vertex shader") != 0
			|| line.find("not read by fragment shader") == std::string::npos))
			return true;
		at = end + 1;
	}
	return false;
}

std::unique_ptr<GLDevice> createGLDevice(uint32_t width, uint32_t height, const Caps *caps, uint64_t memoryBudget,
	const GLDeviceOptions &options, std::string *why)
{
	std::string reason;
	try
	{
		std::unique_ptr<GLDeviceImpl> d(new GLDeviceImpl(options, memoryBudget));
		if (d->create(width, height, caps, reason))
			return std::unique_ptr<GLDevice>(d.release());
	}
	catch (const std::exception &e)
	{
		reason = std::string("exception: ") + e.what();
	}
	if (why)
		*why = reason;
	return nullptr;
}

} // namespace rb
