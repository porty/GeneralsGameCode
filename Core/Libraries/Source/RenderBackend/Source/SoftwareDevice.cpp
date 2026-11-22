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

// The software reference backend: D3D8's fixed-function pipeline on the CPU.
//
// Vertex stage: FVF fetch, world/view/projection, D3D8 lighting in camera
// space (directional, point, spot; material sources; specular; N = 0 without
// a normal), texture coordinate generation (TCI_*) and texture transforms
// (TTFF_*) for untransformed vertices only, vertex fog on |eye z| (or the
// specular alpha as the fog factor, as D3D8 does without vertex fog). The
// transcendental functions are RenderBackend/DetMath.h's, not libm's.
// Arguments are validated as the D3D8 runtime does (stats().invalidDraws).
// Clipping: homogeneous near/far, a guard band in x/y, user clip planes
// (world space). Rasterization: positions snapped to 1/16 pixel, integer edge
// functions, D3D's top-left fill rule, pixel centers at integer coordinates
// (D3D8/9), perspective-correct attributes, depth interpolated linearly in
// screen space and stored as 24 bits. Pixel stage: up to 8 texture stages
// with all 26 D3DTOP operations and the argument modifiers, point/linear
// filtering with mipmaps (analytic derivatives), all address modes, cube and
// volume maps, bump environment mapping; specular add, fog, alpha test,
// stencil, depth, blending (13 factors, 5 ops), color write mask.
//
// Not emulated (counted in stats().unsupportedDraws / unsupportedStates
// instead): vertex and pixel shaders, points and lines, wireframe and point
// fill, vertex blending (VERTEXBLEND), D3DRS_WRAPn cylindrical wrapping,
// palettes, anisotropic and cubic filters (sampled as linear), dithering,
// multisampling, PREMODULATE (treated as MODULATE).

#include "RenderBackend/Software.h"

#include "RenderBackend/DetMath.h"
#include "Texels.h"
#include "Validation.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <new>
#include <vector>

namespace rb
{
namespace
{

inline float asFloat(uint32_t v) { float f; std::memcpy(&f, &v, 4); return f; }
inline uint32_t asBits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }
inline float clamp01(float v) { return v > 0.0f ? (v < 1.0f ? v : 1.0f) : 0.0f; }	// NaN gives 0
/// floor(V) as an int, saturated (NaN gives 0): texel indices from any coordinate.
inline int floorToInt(float v)
{
	if (!(v == v))
		return 0;
	if (v <= -1.0e9f)
		return -1000000000;
	if (v >= 1.0e9f)
		return 1000000000;
	return int(std::floor(v));
}
/// A screen coordinate in 1/16 pixel, rounded to nearest, saturated (NaN gives 0).
inline int64_t snap16(double v)
{
	if (!(v == v))
		return 0;
	v = v < -1.0e9 ? -1.0e9 : (v > 1.0e9 ? 1.0e9 : v);
	return int64_t(std::floor(v * 16.0 + 0.5));
}
inline void colorFromArgb(uint32_t argb, float c[4])
{
	c[0] = float((argb >> 16) & 0xff) * (1.0f / 255.0f);
	c[1] = float((argb >> 8) & 0xff) * (1.0f / 255.0f);
	c[2] = float(argb & 0xff) * (1.0f / 255.0f);
	c[3] = float(argb >> 24) * (1.0f / 255.0f);
}

struct Level
{
	uint32_t width, height, depth;
	uint32_t pitch, slicePitch;
	std::vector<uint8_t> bytes;
	std::vector<Texel> decoded;	// built on first sample after an unlock
	bool decodedValid;
	bool locked;	// a level is locked once at a time (D3D8; Wine: "already mapped")
};

struct Texture
{
	TextureDesc desc;
	uint32_t faces;
	uint32_t levelCount;
	std::vector<Level> levels;		// face * levelCount + level
	uint32_t lod;
	// depth-stencil surfaces
	std::vector<uint32_t> depth;	// 24-bit
	std::vector<uint8_t> stencil;
	bool isDepth;
	uint64_t charge;	// against the device's memory budget (textureCharge)

	Level &level(uint32_t face, uint32_t l) { return levels[face * levelCount + l]; }
	const Texel *decoded(uint32_t face, uint32_t l)
	{
		Level &lv = level(face, l);
		if (!lv.decodedValid)
		{
			lv.decoded.resize(size_t(lv.width) * lv.height * lv.depth);
			for (uint32_t z = 0; z < lv.depth; ++z)
				decodeLevel(desc.format, lv.bytes.data() + size_t(z) * lv.slicePitch, lv.pitch, lv.width, lv.height,
					lv.decoded.data() + size_t(z) * lv.width * lv.height);
			lv.decodedValid = true;
		}
		return lv.decoded.data();
	}
};

struct Buffer
{
	BufferDesc desc;
	std::vector<uint8_t> bytes;
	uint32_t locks;		// outstanding (they nest, up to MAX_BUFFER_LOCKS)
};

struct Shader
{
	bool pixel;
	std::vector<uint32_t> tokens;
};

/// A handle number's slot in a resource table: charged when issued, never
/// released (handles are not reused, so the tables keep destroyed slots).
const uint64_t kHandleSlot = sizeof(void *);
/// Triangles transformed together: the draw scratch holds at most 3 * this
/// many vertices (a list's), whatever a draw's count.
const uint32_t kBatchTriangles = 4096;

/// True when an array of COUNT elements of SIZE bytes can be a std::vector:
/// at most PTRDIFF_MAX bytes (a larger one throws std::length_error, not
/// std::bad_alloc, before any allocation).
inline bool arrayFits(uint64_t count, uint64_t size) { return count <= uint64_t(PTRDIFF_MAX) / size; }

/// The memory a texture of DESC (levels and depth already settled) holds:
/// its levels' storage and decoded caches (every face), their records, the
/// texture's bookkeeping; a depth-stencil surface's 24-bit depth and 8-bit
/// stencil. False when a level's pitch or slice pitch does not fit in 32
/// bits (LockedBox carries them), an array would exceed PTRDIFF_MAX bytes
/// (under a budget near 2^64 the charge alone does not exclude it), or the
/// total exceeds LIMIT; nothing wraps.
bool textureCharge(const TextureDesc &desc, bool isDepth, uint32_t faces, uint64_t limit, uint64_t &charge)
{
	uint64_t total = validate::RESOURCE_OVERHEAD;
	if (isDepth)
	{
		const uint64_t pixels = uint64_t(desc.width) * desc.height;	// below 2^64
		if (!arrayFits(pixels, sizeof(uint32_t))
			|| !validate::addProduct(total, pixels, sizeof(uint32_t) + sizeof(uint8_t), limit))
			return false;
		charge = total;
		return true;
	}
	const uint64_t unitBytes = formatBytes(desc.format);
	const bool compressed = formatIsCompressed(desc.format);
	for (uint32_t l = 0; l < desc.levels; ++l)
	{
		const uint64_t w = std::max(1u, desc.width >> l), h = std::max(1u, desc.height >> l), d = std::max(1u, desc.depth >> l);
		const uint64_t pitch = (compressed ? (w + 3) / 4 : w) * unitBytes;	// below 2^37
		const uint64_t rows = compressed ? (h + 3) / 4 : h;
		if (pitch > 0xffffffffu || rows > 0xffffffffu / pitch)
			return false;
		// The level's storage (slice pitch * depth bytes) and decoded cache
		// (w * h * d texels) as arrays; w * h * d may exceed 2^64.
		if (!arrayFits(pitch * rows, 1) || d > uint64_t(PTRDIFF_MAX) / (pitch * rows) || !arrayFits(w * h, sizeof(Texel))
			|| d > uint64_t(PTRDIFF_MAX) / sizeof(Texel) / (w * h))
			return false;
		if (!validate::addProduct(total, pitch * rows, d * faces, limit)		// storage
			|| !validate::addProduct(total, w * h, d * faces * sizeof(Texel), limit)	// decoded cache (w * h < 2^64)
			|| !validate::addProduct(total, sizeof(Level), faces, limit))
			return false;
	}
	charge = total;
	return true;
}

/// A transformed vertex. Before projection x, y, z, w are clip space; the
/// texture coordinates are per stage, after generation and transform.
struct Vtx
{
	float x, y, z, w;
	float diffuse[4], specular[4];
	float fog;
	float tex[MAX_TEXTURE_STAGES][4];
	float clip[MAX_CLIP_PLANES];
};

struct ScreenVtx
{
	int64_t fx, fy;		// 1/16 pixel
	double sx, sy;		// unsnapped, for nothing but debugging
	double sz;			// depth in [minZ, maxZ]
	double rhw;
	const Vtx *v;
};

struct StageCoords
{
	unsigned count;		// components the stage uses (2 for a 2D texture, 3 for cube/volume)
	bool projected;
};

const unsigned kGuardBand = 16;

/// The coordinate count of TEXTURETRANSFORMFLAGS (TTFF_COUNT1-4), 0 for
/// DISABLE and for the counts D3D8 does not define (5-255), which are treated
/// as DISABLE: no texture matrix; the PROJECTED bit keeps its meaning.
inline unsigned ttffCount(uint32_t flags)
{
	const uint32_t c = flags & 0xff;
	return c <= 4 ? c : 0;
}

/// A render target the pixel stage can write: a 2D colour texture of a format
/// encodeTexel writes.
bool renderable(const Texture *t)
{
	return t && !t->isDepth && t->desc.type == TextureType::Texture2D && (t->desc.usage & USAGE_RENDERTARGET)
		&& canEncode(t->desc.format) && !t->levels.empty();
}

class SoftwareDeviceImpl final : public SoftwareDevice
{
public:
	SoftwareDeviceImpl(uint32_t width, uint32_t height, const Caps &caps, uint64_t budget)
		: m_caps(caps), m_budget(budget)
	{
		m_batch.reserve(3 * kBatchTriangles);	// the draw scratch, once (it may throw: createSoftwareDevice catches)
		std::memset(&m_adapter, 0, sizeof(m_adapter));
		std::strcpy(m_adapter.driver, "rb_software");
		std::strcpy(m_adapter.description, "Render backend software reference (offscreen)");
		m_adapter.vendorId = 0;	// no vendor id: getChipset classifies by caps
		m_adapter.driverVersion = 1;
		m_textures.emplace_back();	// handle 0 is null
		m_buffers.emplace_back();
		m_shaders.emplace_back();
		setDefaultState();	// defined even when the first reset fails
		PresentParams p = {};
		p.backBufferWidth = width;
		p.backBufferHeight = height;
		p.backBufferFormat = FMT_A8R8G8B8;
		p.depthFormat = ZFMT_D24S8;
		p.windowed = true;
		m_created = reset(p);
	}
	bool created() const { return m_created; }

	// --- SoftwareDevice ---
	const SoftwareStats &stats() const override { return m_stats; }
	void resetStats() override { std::memset(&m_stats, 0, sizeof(m_stats)); }
	uint32_t presentedFrames() const override { return m_frames; }
	uint64_t memoryBudget() const override { return m_budget; }
	uint64_t memoryUsed() const override { return m_used; }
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

	// --- Lifetime ---
	bool reset(const PresentParams &params) override
	{
		// A reset that cannot create its buffers fails and leaves the device
		// as it was (back buffers are limited to the texture size caps).
		if (params.backBufferWidth == 0 || params.backBufferHeight == 0 || !canEncode(params.backBufferFormat)
			|| (params.depthFormat != ZFMT_UNKNOWN && !supportsDepthFormat(params.depthFormat)))
			return false;
		TextureDesc color = {};
		color.type = TextureType::Texture2D;
		color.width = params.backBufferWidth;
		color.height = params.backBufferHeight;
		color.depth = 1;
		color.levels = 1;
		color.format = params.backBufferFormat;
		color.usage = USAGE_RENDERTARGET;
		// D3D8 releases the old buffers before it creates the new ones, so a
		// reset to the mode the device already has never fails for memory:
		// the old buffers' charge is credited while the new ones are created
		// (they stay intact meanwhile, so a failure changes nothing).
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
				discardNewTexture(newColor);	// its handle number too: a failed reset consumes none
		}
		m_used += credit;	// destroyTexture below takes the old charges off again
		if (!newColor.valid() || (params.depthFormat != ZFMT_UNKNOWN && !newDepth.valid()))
			return false;
		if (m_backBuffer.valid())
			destroyTexture(m_backBuffer);
		if (m_depthBuffer.valid())
			destroyTexture(m_depthBuffer);
		// D3D8 drops POOL_DEFAULT resources on a reset; the caller re-creates
		// them. The software device keeps them (nothing is lost in memory).
		m_params = params;
		m_backBuffer = newColor;
		m_depthBuffer = newDepth;
		m_renderTarget = m_backBuffer;
		m_depthStencil = m_depthBuffer;
		setDefaultState();
		return true;
	}
	DeviceStatus status() override { return STATUS_OK; }
	void beginScene() override { m_inScene = true; }
	void endScene() override { m_inScene = false; }
	void present() override { ++m_frames; }
	void setGammaRamp(const GammaRamp &) override {}
	uint32_t availableTextureMemory() const override
	{
		return uint32_t(std::min<uint64_t>(m_budget - m_used, 0xffffffffu));
	}
	/// What the budget has left: a creation charged more is refused.
	uint64_t room() const { return m_budget - m_used; }
	void evictManagedResources() override {}

	// --- Textures ---
	TextureHandle createTexture(const TextureDesc &descIn) override
	{
		TextureDesc desc = descIn;
		const bool isDepth = (desc.usage & USAGE_DEPTHSTENCIL) != 0;
		const bool isTarget = (desc.usage & USAGE_RENDERTARGET) != 0;
		if (desc.width == 0 || desc.height == 0 || desc.width > m_caps.maxTextureWidth || desc.height > m_caps.maxTextureHeight)
			return TextureHandle{ 0 };
		if (!isDepth && formatBytes(desc.format) == 0)
			return TextureHandle{ 0 };
		// A render target is a 2D colour texture of a format the pixel stage
		// encodes (supportsFormat's answer); a depth-stencil surface is 2D, of a
		// supported depth format, and not also a render target.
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
		if (isDepth || (desc.usage & USAGE_RENDERTARGET))
			desc.levels = 1;
		const uint32_t faces = desc.type == TextureType::Cube ? 6 : 1;
		// Charged before anything is allocated: the sizes are the arguments'.
		uint64_t charge = 0;
		if (room() < kHandleSlot || !textureCharge(desc, isDepth, faces, room() - kHandleSlot, charge))
		{
			++m_stats.budgetRefusals;
			return TextureHandle{ 0 };
		}
		try
		{
			std::unique_ptr<Texture> t(new Texture);
			t->desc = desc;
			t->isDepth = isDepth;
			t->faces = faces;
			t->levelCount = desc.levels;
			t->lod = 0;
			t->charge = charge;
			if (isDepth)
			{
				t->depth.assign(size_t(desc.width) * desc.height, 0xffffff);
				t->stencil.assign(size_t(desc.width) * desc.height, 0);
			}
			else
			{
				t->levels.resize(size_t(t->faces) * desc.levels);
				for (uint32_t f = 0; f < t->faces; ++f)
					for (uint32_t l = 0; l < desc.levels; ++l)
					{
						Level &lv = t->level(f, l);
						lv.width = std::max(1u, desc.width >> l);
						lv.height = std::max(1u, desc.height >> l);
						lv.depth = std::max(1u, desc.depth >> l);
						// Both fit in 32 bits (textureCharge).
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
						lv.decodedValid = false;
						lv.locked = false;
					}
			}
			m_textures.push_back(std::move(t));	// the last step that may throw: nothing is kept before it
		}
		catch (const std::exception &)
		{
			++m_stats.allocationFailures;
			return TextureHandle{ 0 };
		}
		m_used += charge + kHandleSlot;
		return TextureHandle{ uint32_t(m_textures.size() - 1) };
	}
	/// Undoes the creation of H, the texture created last (nothing bound it):
	/// its charge and its handle number are given back.
	void discardNewTexture(TextureHandle h)
	{
		if (h.id + 1 == m_textures.size() && m_textures.back())
		{
			m_used -= m_textures.back()->charge + kHandleSlot;
			m_textures.pop_back();
		}
		else
			destroyTexture(h);
	}
	Texture *tex(TextureHandle h) const
	{
		return h.id < m_textures.size() ? m_textures[h.id].get() : nullptr;
	}
	/// Unbinds H wherever it is bound, whether or not it names a texture (a
	/// handle bound before it was created, or after it was destroyed, is
	/// unbound as well: the recorder makes the same decision without asking).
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
			m_textures[h.id].reset();
		}
	}
	TextureDesc textureDesc(TextureHandle h) const override
	{
		Texture *t = tex(h);
		return t ? t->desc : TextureDesc();
	}
	uint32_t textureLevels(TextureHandle h) const override
	{
		Texture *t = tex(h);
		return t ? t->desc.levels : 0;
	}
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
	LockedBox lockTexture(TextureHandle h, uint32_t level, uint32_t face, const Box *region, uint32_t flags) override
	{
		LockedBox out = { nullptr, 0, 0 };
		Texture *t = tex(h);
		// DISCARD | READONLY asks for undefined contents to read: refused.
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
			// A volume's box must lie within its slices; a 2D lock (LockRect)
			// has no front and back, so they are ignored there.
			if (t->desc.type == TextureType::Volume && (region->front >= region->back || region->back > lv.depth))
				return out;
			// Compressed formats lock whole 4x4 blocks: the region must start
			// on a block and end on one or at the level's edge (D3D8).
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
		out.data = lv.bytes.data() + offset;
		out.pitch = lv.pitch;
		out.slicePitch = lv.slicePitch;
		lv.locked = true;
		return out;
	}
	void unlockTexture(TextureHandle h, uint32_t level, uint32_t face) override
	{
		Texture *t = tex(h);
		if (t && !t->isDepth && level < t->levelCount && face < t->faces)
		{
			t->level(face, level).decodedValid = false;
			t->level(face, level).locked = false;
		}
	}
	bool copyTexture(TextureHandle src, uint32_t srcLevel, const Rect *srcRect, TextureHandle dst, uint32_t dstLevel, int32_t dstX, int32_t dstY) override
	{
		Texture *s = tex(src), *d = tex(dst);
		if (!s || !d || s->isDepth || d->isDepth || s->desc.format != d->desc.format || srcLevel >= s->levelCount || dstLevel >= d->levelCount)
			return false;
		// One surface as source and destination: D3D8's CopyRects copies
		// between two surfaces (and memcpy would overlap). Another level of
		// the same texture is another surface.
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
		const uint32_t bpu = formatBytes(s->desc.format);
		const uint32_t rows = (uint32_t(r.bottom - r.top) + unit - 1) / unit;
		const uint32_t rowBytes = (uint32_t(r.right - r.left) + unit - 1) / unit * bpu;
		for (uint32_t y = 0; y < rows; ++y)
			std::memcpy(dl.bytes.data() + size_t(dstY / unit + y) * dl.pitch + size_t(dstX / unit) * bpu,
				sl.bytes.data() + size_t(r.top / unit + y) * sl.pitch + size_t(r.left / unit) * bpu, rowBytes);
		dl.decodedValid = false;
		return true;
	}
	void setTextureLod(TextureHandle h, uint32_t lod) override
	{
		if (Texture *t = tex(h))
			t->lod = std::min(lod, t->desc.levels - 1);
	}

	// --- Buffers ---
	BufferHandle createBuffer(const BufferDesc &desc) override
	{
		if (!validate::bufferDesc(desc))
			return BufferHandle{ 0 };
		// Charged before anything is allocated (a 4 GiB size is refused here).
		const uint64_t charge = validate::bufferCharge(desc);
		if (charge + kHandleSlot > room())
		{
			++m_stats.budgetRefusals;
			return BufferHandle{ 0 };
		}
		try
		{
			std::unique_ptr<Buffer> b(new Buffer);
			b->desc = desc;
			b->bytes.assign(desc.size, 0);
			b->locks = 0;
			m_buffers.push_back(std::move(b));	// the last step that may throw
		}
		catch (const std::exception &)
		{
			++m_stats.allocationFailures;
			return BufferHandle{ 0 };
		}
		m_used += charge + kHandleSlot;
		return BufferHandle{ uint32_t(m_buffers.size() - 1) };
	}
	Buffer *buf(BufferHandle h) const { return h.id < m_buffers.size() ? m_buffers[h.id].get() : nullptr; }
	/// Unbinds H wherever it is bound, whether or not it names a buffer (as
	/// destroyTexture).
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
			m_buffers[h.id].reset();
		}
	}
	BufferDesc bufferDesc(BufferHandle h) const override
	{
		Buffer *b = buf(h);
		return b ? b->desc : BufferDesc();
	}
	/// Buffer locks nest (D3D8; Wine counts them): a second lock of a locked
	/// buffer succeeds, each unlock ends one, up to MAX_BUFFER_LOCKS deep.
	/// DISCARD | READONLY is refused.
	void *lockBuffer(BufferHandle h, uint32_t offset, uint32_t size, uint32_t flags) override
	{
		Buffer *b = buf(h);
		if (!b || offset > b->desc.size || (size && size > b->desc.size - offset)
			|| (flags & (LOCK_DISCARD | LOCK_READONLY)) == (LOCK_DISCARD | LOCK_READONLY) || b->locks >= MAX_BUFFER_LOCKS)
			return nullptr;
		++b->locks;
		return b->bytes.data() + offset;
	}
	void unlockBuffer(BufferHandle h) override
	{
		Buffer *b = buf(h);
		if (b && b->locks)
			--b->locks;
	}

	// --- Shaders: kept, never executed (caps report version 0) ---
	// The token arrays are parsed within their lengths before anything is
	// kept (validate::declarationTokens / functionTokens, Device.h).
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
			m_shaders.push_back(std::move(s));	// the last step that may throw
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
	/// Refused, the targets unchanged (D3DERR_INVALIDCALL), when COLOR is not
	/// a render target, or DEPTH (when not null) is not a depth-stencil
	/// surface at least COLOR's size.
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
		// D3D8 resets the viewport to the new target.
		Viewport vp = { 0, 0, c->desc.width, c->desc.height, 0.0f, 1.0f };
		m_viewport = vp;
	}
	TextureHandle renderTarget() const override { return m_renderTarget; }
	TextureHandle depthStencil() const override { return m_depthStencil; }
	bool readPixels(TextureHandle h, uint8_t *rgba, uint32_t width, uint32_t height) override
	{
		Texture *t = tex(h);
		if (!t || t->isDepth || !rgba || width != t->desc.width || height != t->desc.height)
			return false;
		const Texel *texels = nullptr;
		try
		{
			texels = t->decoded(0, 0);	// charged at creation; the allocation may still fail
		}
		catch (const std::exception &)
		{
			++m_stats.allocationFailures;
			return false;
		}
		for (size_t i = 0; i < size_t(width) * height; ++i)
			for (int c = 0; c < 4; ++c)
				rgba[i * 4 + c] = quantize8(texels[i].c[c]);
		return true;
	}

	// --- Fixed-function state ---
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
		Matrix4 *slot = const_cast<SoftwareDeviceImpl *>(this)->transformSlot(state);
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

	// --- Clear and draw ---
	void clear(uint32_t flags, uint32_t color, float z, uint32_t stencil, const Rect *rects, uint32_t rectCount) override;
	void drawPrimitive(PrimitiveType type, uint32_t startVertex, uint32_t count) override;
	void drawIndexedPrimitive(PrimitiveType type, uint32_t minIndex, uint32_t vertexCount, uint32_t startIndex, uint32_t count) override;
	void drawPrimitiveUP(PrimitiveType type, uint32_t count, const void *vertices, uint32_t stride) override;

private:
	void setDefaultState();
	bool beginRaster(PrimitiveType type, uint32_t count);
	void prepareDraw();
	void transformVertex(const uint8_t *src, Vtx &out);
	template <class Fetch> void drawBatched(PrimitiveType type, uint32_t count, Fetch fetch);
	void drawTriangles(PrimitiveType type, uint64_t first, uint32_t count, const Vtx *v, const Vtx *fan0);
	void clipAndRasterize(const Vtx *a, const Vtx *b, const Vtx *c, const Vtx *flatSource);
	void rasterize(const ScreenVtx *v, const float *flatDiffuse, const float *flatSpecular);
	void shadePixel(int px, int py, const double l[3], const ScreenVtx *v, const double grad[2][3],
		const float *flatDiffuse, const float *flatSpecular);
	void sampleStage(uint32_t stage, const float coord[4], const float dcdx[4], const float dcdy[4], float out[4]);

	Caps m_caps;
	uint64_t m_budget;
	uint64_t m_used = 0;
	std::vector<Vtx> m_batch;	// the draw scratch (kBatchTriangles), reserved once
	AdapterIdentity m_adapter;
	PresentParams m_params;
	SoftwareStats m_stats = {};
	uint32_t m_frames = 0;
	bool m_inScene = false;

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

	// Per-draw derived state
	Matrix4 m_worldView, m_wvp;
	float m_normalMatrix[3][3];
	struct EyeLight { LightType type; float pos[3], dir[3]; const Light *src; };
	EyeLight m_eyeLights[MAX_LIGHTS];
	unsigned m_eyeLightCount = 0;
	StageCoords m_stageCoords[MAX_TEXTURE_STAGES];
	unsigned m_activeStages = 0;
	bool m_pretransformed = false;
	bool m_affineProjection = true;	// table fog: z-based (affine) or w-based
	Texture *m_rt = nullptr, *m_ds = nullptr;
	int m_scissor[4];	// x0, y0, x1, y1 (exclusive)
	bool m_created = false;

	/// The viewport clipped to RT: x0, y0, x1, y1 (exclusive), all within
	/// [0, size]. Computed in 64 bits: a viewport may claim any 32-bit extent.
	void viewportRect(const Texture *rt, int out[4]) const
	{
		const uint64_t w = rt->desc.width, h = rt->desc.height;
		out[0] = int(std::min<uint64_t>(m_viewport.x, w));
		out[1] = int(std::min<uint64_t>(m_viewport.y, h));
		out[2] = int(std::min<uint64_t>(uint64_t(m_viewport.x) + m_viewport.width, w));
		out[3] = int(std::min<uint64_t>(uint64_t(m_viewport.y) + m_viewport.height, h));
	}
	bool invalidDraw() { ++m_stats.invalidDraws; return false; }
};

void SoftwareDeviceImpl::setDefaultState()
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
	m_rs[RS_POINTSIZE_MAX] = asBits(64.0f);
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

// --- Clear ---------------------------------------------------------------

void SoftwareDeviceImpl::clear(uint32_t flags, uint32_t color, float z, uint32_t stencil, const Rect *rects, uint32_t rectCount)
{
	Texture *rt = tex(m_renderTarget);
	Texture *ds = tex(m_depthStencil);
	if (!renderable(rt))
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
	const int vx0 = vr[0], vy0 = vr[1], vx1 = vr[2], vy1 = vr[3];
	float c[4];
	colorFromArgb(color, c);
	uint8_t encoded[4];
	encodeTexel(rt->desc.format, c, encoded);
	const unsigned bpp = formatBytes(rt->desc.format);
	const uint32_t zq = uint32_t(std::floor(double(clamp01(z)) * 16777215.0 + 0.5));
	Level &lv = rt->level(0, 0);
	const Rect whole = { vx0, vy0, vx1, vy1 };
	const uint32_t n = rects && rectCount ? rectCount : 1;
	for (uint32_t i = 0; i < n; ++i)
	{
		const Rect r = rects && rectCount ? rects[i] : whole;
		const int x0 = std::max(r.left, vx0), y0 = std::max(r.top, vy0);
		const int x1 = std::min(r.right, vx1), y1 = std::min(r.bottom, vy1);
		for (int y = y0; y < y1; ++y)
			for (int x = x0; x < x1; ++x)
			{
				if (flags & CLEAR_TARGET)
					std::memcpy(lv.bytes.data() + size_t(y) * lv.pitch + size_t(x) * bpp, encoded, bpp);
				if (ds && size_t(y) * ds->desc.width + x < ds->depth.size() && x < int(ds->desc.width))
				{
					const size_t di = size_t(y) * ds->desc.width + x;
					if (flags & CLEAR_ZBUFFER)
						ds->depth[di] = zq;
					if (flags & CLEAR_STENCIL)
						ds->stencil[di] = uint8_t(stencil);
				}
			}
	}
	if (flags & CLEAR_TARGET)
		lv.decodedValid = false;
}

// --- Draw entry points ---------------------------------------------------

bool SoftwareDeviceImpl::beginRaster(PrimitiveType type, uint32_t count)
{
	// The arguments were valid (validate::*). What the backend does not
	// rasterize is counted, not guessed at.
	if (type != PT_TRIANGLELIST && type != PT_TRIANGLESTRIP && type != PT_TRIANGLEFAN)
	{
		++m_stats.unsupportedDraws;
		return false;
	}
	m_stats.trianglesSubmitted += count;
	if (m_vertexShader.valid() || m_pixelShader.valid() || m_rs[RS_FILLMODE] != FILL_SOLID)
	{
		++m_stats.unsupportedDraws;
		return false;
	}
	m_rt = tex(m_renderTarget);
	m_ds = tex(m_depthStencil);
	if (!renderable(m_rt))
		return false;
	if (m_rt->level(0, 0).locked)
	{
		++m_stats.lockedTargetDraws;	// Device.h: not drawn while the target is locked
		return false;
	}
	if (m_ds && !m_ds->isDepth)
		m_ds = nullptr;
	prepareDraw();
	return true;
}

void SoftwareDeviceImpl::prepareDraw()
{
	const uint32_t fvf = m_fvf;
	m_pretransformed = (fvf & FVF_POSITION_MASK) == FVF_XYZRHW;
	m_affineProjection = m_projection.m[0][3] == 0.0f && m_projection.m[1][3] == 0.0f && m_projection.m[2][3] == 0.0f
		&& m_projection.m[3][3] == 1.0f;
	m_worldView = m_world * m_view;
	m_wvp = m_worldView * m_projection;
	// Normals: the inverse transpose of the world-view 3x3 (row vectors: n * M).
	const float (*a)[4] = m_worldView.m;
	const float c00 = a[1][1] * a[2][2] - a[1][2] * a[2][1];
	const float c01 = a[1][2] * a[2][0] - a[1][0] * a[2][2];
	const float c02 = a[1][0] * a[2][1] - a[1][1] * a[2][0];
	const float det = a[0][0] * c00 + a[0][1] * c01 + a[0][2] * c02;
	const float inv = det != 0.0f ? 1.0f / det : 0.0f;
	// inverse(A) = adj(A)/det; inverse transpose = cofactor matrix / det.
	m_normalMatrix[0][0] = c00 * inv;
	m_normalMatrix[0][1] = c01 * inv;
	m_normalMatrix[0][2] = c02 * inv;
	m_normalMatrix[1][0] = (a[0][2] * a[2][1] - a[0][1] * a[2][2]) * inv;
	m_normalMatrix[1][1] = (a[0][0] * a[2][2] - a[0][2] * a[2][0]) * inv;
	m_normalMatrix[1][2] = (a[0][1] * a[2][0] - a[0][0] * a[2][1]) * inv;
	m_normalMatrix[2][0] = (a[0][1] * a[1][2] - a[0][2] * a[1][1]) * inv;
	m_normalMatrix[2][1] = (a[0][2] * a[1][0] - a[0][0] * a[1][2]) * inv;
	m_normalMatrix[2][2] = (a[0][0] * a[1][1] - a[0][1] * a[1][0]) * inv;
	// For n (row vector) * N to equal n * inverse(A)^T we need N = inverse(A)^T
	// written row-major: N[i][j] = cofactor(i, j) / det, as above.

	m_eyeLightCount = 0;
	if (m_rs[RS_LIGHTING] && !m_pretransformed)
		for (uint32_t i = 0; i < MAX_LIGHTS; ++i)
		{
			if (!m_lightEnabled[i])
				continue;
			const Light &l = m_lights[i];
			EyeLight &e = m_eyeLights[m_eyeLightCount++];
			e.type = l.type;
			e.src = &l;
			const float (*v)[4] = m_view.m;
			for (int k = 0; k < 3; ++k)
			{
				e.pos[k] = l.position.x * v[0][k] + l.position.y * v[1][k] + l.position.z * v[2][k] + v[3][k];
				e.dir[k] = l.direction.x * v[0][k] + l.direction.y * v[1][k] + l.direction.z * v[2][k];
			}
			const float len = std::sqrt(e.dir[0] * e.dir[0] + e.dir[1] * e.dir[1] + e.dir[2] * e.dir[2]);
			if (len > 0.0f)
				for (int k = 0; k < 3; ++k)
					e.dir[k] /= len;
		}

	m_activeStages = 0;
	for (uint32_t s = 0; s < MAX_TEXTURE_STAGES && s < m_caps.maxTextureBlendStages; ++s)
	{
		if (m_tss[s][TSS_COLOROP] == TOP_DISABLE)
			break;
		m_activeStages = s + 1;
		const uint32_t flags = m_tss[s][TSS_TEXTURETRANSFORMFLAGS];
		StageCoords &sc = m_stageCoords[s];
		Texture *t = tex(m_stageTexture[s]);
		const unsigned want = t && t->desc.type != TextureType::Texture2D ? 3 : 2;
		// At most 4: the PROJECTED divide reads component count - 1.
		sc.count = ttffCount(flags) ? ttffCount(flags) : want;
		sc.projected = (flags & TTFF_PROJECTED) != 0;
	}

	// Scissor: the viewport within the target.
	viewportRect(m_rt, m_scissor);

	bool unsupported = m_rs[RS_VERTEXBLEND] != 0 || m_rs[RS_POINTSPRITEENABLE] != 0;
	for (uint32_t i = 0; i < 8; ++i)
		unsupported = unsupported || m_rs[RS_WRAP0 + i] != 0;
	if (unsupported)
		++m_stats.unsupportedStates;
}

void SoftwareDeviceImpl::drawPrimitive(PrimitiveType type, uint32_t startVertex, uint32_t count)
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
		if (!beginRaster(type, count))
			return;
		// The range lies in the buffer (vertexRange).
		const uint8_t *base = vb->bytes.data() + offset;
		const uint32_t stride = m_stride;
		drawBatched(type, count, [base, stride](uint64_t i) { return base + i * stride; });
	}
	catch (const std::exception &)
	{
		++m_stats.allocationFailures;	// abandoned (a texel cache or a clip polygon)
	}
}

void SoftwareDeviceImpl::drawIndexedPrimitive(PrimitiveType type, uint32_t minIndex, uint32_t vertexCount, uint32_t startIndex, uint32_t count)
{
	++m_stats.draws;
	const validate::DrawVerdict verdict = validate::drawCommon(type, count, m_fvf, m_caps);
	if (verdict == validate::DRAW_EMPTY)
		return;
	Buffer *vb = buf(m_stream);
	Buffer *ib = buf(m_indices);
	const uint64_t n = primitiveVertexCount(type, count);
	// With a lock of the index buffer outstanding its bytes may change under
	// the draw (a write through the lock, perhaps on another thread: D3D8
	// leaves the content undefined): the draw's indices are copied once and
	// that copy is both checked and drawn, so that every index fetched was
	// checked.
	std::vector<uint8_t> snapshot;
	const uint8_t *indexData = ib ? ib->bytes.data() : nullptr;
	uint64_t indexBytes = ib ? ib->bytes.size() : 0;
	uint32_t first = startIndex;
	try
	{
		if (ib && ib->locks && verdict != validate::DRAW_INVALID
			&& validate::indexRange(startIndex, n, validate::indexSize(ib->desc.kind), indexBytes))
		{
			const unsigned isz = validate::indexSize(ib->desc.kind);
			snapshot.assign(indexData + uint64_t(startIndex) * isz, indexData + (uint64_t(startIndex) + n) * isz);
			indexData = snapshot.data();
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
		|| !validate::indexedDraw(m_fvf, m_stride, m_caps, vb->desc.kind, vb->bytes.size(), ib->desc.kind, indexData,
			indexBytes, m_baseVertex, minIndex, vertexCount, first, n))
	{
		invalidDraw();
		return;
	}
	try
	{
		if (!beginRaster(type, count))
			return;
		// The vertex each index names (indexedDraw checked every one lies in
		// the buffer), whether or not it lies in [minIndex, minIndex +
		// vertexCount): D3D8 leaves those undefined (Device.h). The scratch is
		// the batch's, never sized by an argument.
		const unsigned isz = validate::indexSize(ib->desc.kind);
		const uint8_t *indices = indexData + uint64_t(first) * isz, *vertices = vb->bytes.data();
		const uint64_t base = m_baseVertex, stride = m_stride;
		drawBatched(type, count, [=](uint64_t i) { return vertices + (base + validate::readIndex(indices + i * isz, isz)) * stride; });
	}
	catch (const std::exception &)
	{
		++m_stats.allocationFailures;
	}
}

void SoftwareDeviceImpl::drawPrimitiveUP(PrimitiveType type, uint32_t count, const void *vertices, uint32_t stride)
{
	++m_stats.draws;
	// D3D8 unbinds stream 0 after a DrawPrimitiveUP; here whatever becomes of
	// the draw (empty, invalid, not rasterized), as the recorder does.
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
		if (!beginRaster(type, count))
			return;
		// The caller's memory: (n - 1) * stride + fvfStride bytes are read.
		const uint8_t *base = static_cast<const uint8_t *>(vertices);
		drawBatched(type, count, [base, stride](uint64_t i) { return base + i * stride; });
	}
	catch (const std::exception &)
	{
		++m_stats.allocationFailures;
	}
}

/// Draws COUNT triangles of TYPE whose I-th vertex (in the draw's vertex
/// sequence: a list's 3 per triangle, a strip's or fan's shared ones) is the
/// FVF vertex at FETCH(I), kBatchTriangles at a time: the scratch is
/// m_batch's, bounded whatever COUNT is. transformVertex depends only on the
/// bytes and the state, so a vertex two batches share (a strip's last two, a
/// fan's first) transforms to the same values in both: batching changes no
/// pixel.
template <class Fetch> void SoftwareDeviceImpl::drawBatched(PrimitiveType type, uint32_t count, Fetch fetch)
{
	Vtx fan0;
	if (type == PT_TRIANGLEFAN)
		transformVertex(fetch(0), fan0);
	for (uint64_t first = 0; first < count; first += kBatchTriangles)
	{
		const uint32_t n = uint32_t(std::min<uint64_t>(kBatchTriangles, count - first));
		// The batch's vertices: a list's 3n from 3 * first, a strip's n + 2
		// from first, a fan's n + 1 from first + 1 (its vertex 0 is fan0).
		const uint64_t base = type == PT_TRIANGLELIST ? 3 * first : type == PT_TRIANGLESTRIP ? first : first + 1;
		const uint32_t vertices = type == PT_TRIANGLELIST ? 3 * n : type == PT_TRIANGLESTRIP ? n + 2 : n + 1;
		m_batch.resize(vertices);	// within the capacity reserved at creation: no allocation
		for (uint32_t k = 0; k < vertices; ++k)
			transformVertex(fetch(base + k), m_batch[k]);
		drawTriangles(type, first, n, m_batch.data(), &fan0);
	}
}

/// Triangles FIRST to FIRST + COUNT - 1 of a draw, their vertices at V (V[0] is
/// the batch's first: drawBatched), a fan's vertex 0 at FAN0. Flat shading
/// takes the first vertex of a list or strip triangle and the second vertex
/// of a fan triangle (D3D8). Odd strip triangles (by their index in the
/// draw) swap their first two vertices to keep the strip's winding.
void SoftwareDeviceImpl::drawTriangles(PrimitiveType type, uint64_t first, uint32_t count, const Vtx *v, const Vtx *fan0)
{
	for (uint32_t k = 0; k < count; ++k)
	{
		if (type == PT_TRIANGLELIST)
			clipAndRasterize(&v[k * 3], &v[k * 3 + 1], &v[k * 3 + 2], &v[k * 3]);
		else if (type == PT_TRIANGLESTRIP)
		{
			if ((first + k) & 1)
				clipAndRasterize(&v[k + 1], &v[k], &v[k + 2], &v[k]);
			else
				clipAndRasterize(&v[k], &v[k + 1], &v[k + 2], &v[k]);
		}
		else
			clipAndRasterize(fan0, &v[k], &v[k + 1], &v[k]);
	}
}

// --- Vertex stage --------------------------------------------------------

void SoftwareDeviceImpl::transformVertex(const uint8_t *src, Vtx &o)
{
	const uint32_t fvf = m_fvf;
	float pos[4] = { 0, 0, 0, 1 };
	std::memcpy(pos, src, (fvf & FVF_POSITION_MASK) == FVF_XYZRHW ? 16 : 12);
	size_t off = 12;
	switch (fvf & FVF_POSITION_MASK)
	{
	case FVF_XYZRHW: off = 16; break;
	case FVF_XYZB1: off = 16; break;
	case FVF_XYZB2: off = 20; break;
	case FVF_XYZB3: off = 24; break;
	case FVF_XYZB4: off = 28; break;
	case FVF_XYZB5: off = 32; break;
	default: break;
	}
	float normal[3] = { 0, 0, 0 };
	const bool hasNormal = (fvf & FVF_NORMAL) != 0;
	if (hasNormal)
	{
		std::memcpy(normal, src + off, 12);
		off += 12;
	}
	if (fvf & FVF_PSIZE)
		off += 4;
	uint32_t diffuseArgb = 0xffffffff, specularArgb = 0;
	const bool hasDiffuse = (fvf & FVF_DIFFUSE) != 0, hasSpecular = (fvf & FVF_SPECULAR) != 0;
	if (hasDiffuse)
	{
		std::memcpy(&diffuseArgb, src + off, 4);
		off += 4;
	}
	if (hasSpecular)
	{
		std::memcpy(&specularArgb, src + off, 4);
		off += 4;
	}
	float vin[8][4];
	const unsigned sets = std::min(8u, (fvf & FVF_TEXCOUNT_MASK) >> FVF_TEXCOUNT_SHIFT);
	for (unsigned s = 0; s < 8; ++s)
	{
		vin[s][0] = vin[s][1] = vin[s][2] = vin[s][3] = 0.0f;
		if (s >= sets)
			continue;
		const unsigned n = fvfTexCoordFloats(fvf, s);
		std::memcpy(vin[s], src + off, 4 * n);
		off += 4 * n;
		if (n < 4)
			vin[s][n] = 1.0f;	// D3D pads with 1 for the first missing component, then 0
	}
	float vdiff[4], vspec[4];
	colorFromArgb(diffuseArgb, vdiff);
	colorFromArgb(specularArgb, vspec);

	float eye[3] = { 0, 0, 0 };
	float n[3] = { 0, 0, 0 };	// no normal in the FVF: zero (lighting then has N.L = 0)
	if (m_pretransformed)
	{
		o.x = pos[0];
		o.y = pos[1];
		o.z = pos[2];
		o.w = pos[3];	// rhw
	}
	else
	{
		const float (*wv)[4] = m_worldView.m;
		for (int k = 0; k < 3; ++k)
			eye[k] = pos[0] * wv[0][k] + pos[1] * wv[1][k] + pos[2] * wv[2][k] + wv[3][k];
		const float (*m)[4] = m_wvp.m;
		float c[4];
		for (int k = 0; k < 4; ++k)
			c[k] = pos[0] * m[0][k] + pos[1] * m[1][k] + pos[2] * m[2][k] + m[3][k];
		o.x = c[0];
		o.y = c[1];
		o.z = c[2];
		o.w = c[3];
		if (hasNormal)
		{
			for (int k = 0; k < 3; ++k)
				n[k] = normal[0] * m_normalMatrix[0][k] + normal[1] * m_normalMatrix[1][k] + normal[2] * m_normalMatrix[2][k];
			if (m_rs[RS_NORMALIZENORMALS])
			{
				const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
				if (len > 0.0f)
					n[0] /= len, n[1] /= len, n[2] /= len;
			}
		}
		const uint32_t enabled = m_rs[RS_CLIPPLANEENABLE];
		const float (*w)[4] = m_world.m;
		float world[3];
		for (int k = 0; k < 3; ++k)
			world[k] = pos[0] * w[0][k] + pos[1] * w[1][k] + pos[2] * w[2][k] + w[3][k];
		for (uint32_t p = 0; p < MAX_CLIP_PLANES; ++p)
			o.clip[p] = (enabled & (1u << p))
				? m_clipPlanes[p][0] * world[0] + m_clipPlanes[p][1] * world[1] + m_clipPlanes[p][2] * world[2] + m_clipPlanes[p][3]
				: 1.0f;
	}
	if (m_pretransformed)
		for (uint32_t p = 0; p < MAX_CLIP_PLANES; ++p)
			o.clip[p] = 1.0f;

	// Lighting. Without a normal in the FVF D3D8 still lights, with N = 0:
	// emissive and ambient terms only (the vertex color is a material source,
	// not passed through).
	if (m_rs[RS_LIGHTING] && !m_pretransformed)
	{
		const bool colorVertex = m_rs[RS_COLORVERTEX] != 0;
		auto source = [&](uint32_t mcs, const Color4 &mat, float out[4]) {
			if (colorVertex && mcs == MCS_COLOR1 && hasDiffuse)
				std::memcpy(out, vdiff, 16);
			else if (colorVertex && mcs == MCS_COLOR2 && hasSpecular)
				std::memcpy(out, vspec, 16);
			else
				out[0] = mat.r, out[1] = mat.g, out[2] = mat.b, out[3] = mat.a;
		};
		float md[4], ma[4], ms[4], me[4];
		source(m_rs[RS_DIFFUSEMATERIALSOURCE], m_material.diffuse, md);
		source(m_rs[RS_AMBIENTMATERIALSOURCE], m_material.ambient, ma);
		source(m_rs[RS_SPECULARMATERIALSOURCE], m_material.specular, ms);
		source(m_rs[RS_EMISSIVEMATERIALSOURCE], m_material.emissive, me);
		float amb[4];
		colorFromArgb(m_rs[RS_AMBIENT], amb);
		float d[3], s[3] = { 0, 0, 0 };
		for (int k = 0; k < 3; ++k)
			d[k] = me[k] + ma[k] * amb[k];
		const bool specular = m_rs[RS_SPECULARENABLE] != 0;
		float view[3] = { 0, 0, -1 };	// toward the camera without a local viewer (camera space looks down +z)
		if (m_rs[RS_LOCALVIEWER])
		{
			const float len = std::sqrt(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]);
			if (len > 0.0f)
				view[0] = -eye[0] / len, view[1] = -eye[1] / len, view[2] = -eye[2] / len;
		}
		for (unsigned i = 0; i < m_eyeLightCount; ++i)
		{
			const EyeLight &e = m_eyeLights[i];
			const Light &l = *e.src;
			float L[3];
			float atten = 1.0f;
			if (e.type == LIGHT_DIRECTIONAL)
				L[0] = -e.dir[0], L[1] = -e.dir[1], L[2] = -e.dir[2];
			else
			{
				for (int k = 0; k < 3; ++k)
					L[k] = e.pos[k] - eye[k];
				const float dist = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
				if (dist > l.range)
					continue;
				if (dist > 0.0f)
					L[0] /= dist, L[1] /= dist, L[2] /= dist;
				const float denom = l.attenuation0 + l.attenuation1 * dist + l.attenuation2 * dist * dist;
				atten = denom > 0.0f ? 1.0f / denom : 1.0f;
				if (e.type == LIGHT_SPOT)
				{
					const float rho = -(L[0] * e.dir[0] + L[1] * e.dir[1] + L[2] * e.dir[2]);
					const float cosTheta = detmath::cos(l.theta * 0.5f), cosPhi = detmath::cos(l.phi * 0.5f);
					float spot;
					if (rho > cosTheta)
						spot = 1.0f;
					else if (rho <= cosPhi)
						spot = 0.0f;
					else
					{
						spot = (rho - cosPhi) / (cosTheta - cosPhi);
						if (l.falloff != 1.0f)
							spot = detmath::pow(spot, l.falloff);
					}
					atten *= spot;
				}
			}
			const float ndotl = n[0] * L[0] + n[1] * L[1] + n[2] * L[2];
			const float la[3] = { l.ambient.r, l.ambient.g, l.ambient.b };
			const float ld[3] = { l.diffuse.r, l.diffuse.g, l.diffuse.b };
			for (int k = 0; k < 3; ++k)
				d[k] += atten * (ma[k] * la[k] + (ndotl > 0.0f ? md[k] * ld[k] * ndotl : 0.0f));
			// No power-0 exception: pow(x, 0) is 1 (Wine's D3D8 path; only ddraw's
			// legacy lighting skips a material power of 0).
			if (specular && ndotl > 0.0f)
			{
				float h[3] = { L[0] + view[0], L[1] + view[1], L[2] + view[2] };
				const float hl = std::sqrt(h[0] * h[0] + h[1] * h[1] + h[2] * h[2]);
				if (hl > 0.0f)
				{
					const float ndoth = (n[0] * h[0] + n[1] * h[1] + n[2] * h[2]) / hl;
					if (ndoth > 0.0f)
					{
						const float p = detmath::pow(ndoth, m_material.power);
						const float ls[3] = { l.specular.r, l.specular.g, l.specular.b };
						for (int k = 0; k < 3; ++k)
							s[k] += atten * ms[k] * ls[k] * p;
					}
				}
			}
		}
		for (int k = 0; k < 3; ++k)
		{
			o.diffuse[k] = clamp01(d[k]);
			o.specular[k] = clamp01(s[k]);
		}
		o.diffuse[3] = clamp01(md[3]);
		o.specular[3] = clamp01(ms[3]);
	}
	else
	{
		std::memcpy(o.diffuse, vdiff, 16);
		std::memcpy(o.specular, vspec, 16);
	}

	// Fog factor
	o.fog = 1.0f;
	if (m_rs[RS_FOGENABLE])
	{
		const uint32_t vmode = m_rs[RS_FOGVERTEXMODE];
		if (m_rs[RS_FOGTABLEMODE] == FOG_NONE && vmode != FOG_NONE && !m_pretransformed)
		{
			// The distance from the eye: |z| (Wine: abs(ec_pos.z)); camera space
			// looks down +z for a left-handed camera and -z for W3D's
			// right-handed one, and both fog alike.
			const float dist = m_rs[RS_RANGEFOGENABLE] ? std::sqrt(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]) : std::fabs(eye[2]);
			const float start = asFloat(m_rs[RS_FOGSTART]), end = asFloat(m_rs[RS_FOGEND]), density = asFloat(m_rs[RS_FOGDENSITY]);
			if (vmode == FOG_LINEAR)
				o.fog = end != start ? (end - dist) / (end - start) : 1.0f;
			else if (vmode == FOG_EXP)
				o.fog = detmath::exp(-density * dist);
			else
				o.fog = detmath::exp(-(density * dist) * (density * dist));
			o.fog = clamp01(o.fog);
		}
		else if (m_rs[RS_FOGTABLEMODE] == FOG_NONE)
			o.fog = o.specular[3];	// D3D8: without vertex fog the specular alpha is the fog factor
	}

	// Texture coordinates per stage. Generation (TCI_*) and the texture
	// matrices (TTFF_COUNTn) are vertex processing, which pretransformed
	// vertices bypass: theirs pass through from the set the low word names
	// (Wine: compute_texture_matrix returns identity for transformed
	// vertices). The PROJECTED divide happens at rasterization, for both.
	for (unsigned s = 0; s < m_activeStages; ++s)
	{
		const uint32_t tci = m_tss[s][TSS_TEXCOORDINDEX];
		float in[4];
		if (m_pretransformed)
		{
			std::memcpy(o.tex[s], vin[(tci & 0xffff) & 7], 16);
			continue;
		}
		switch (tci & 0xffff0000u)
		{
		case TCI_CAMERASPACEPOSITION:
			in[0] = eye[0], in[1] = eye[1], in[2] = eye[2], in[3] = 1.0f;
			break;
		case TCI_CAMERASPACENORMAL:
			in[0] = n[0], in[1] = n[1], in[2] = n[2], in[3] = 1.0f;
			break;
		case TCI_CAMERASPACEREFLECTIONVECTOR:
		{
			float e[3] = { -eye[0], -eye[1], -eye[2] };
			const float len = std::sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
			if (len > 0.0f)
				e[0] /= len, e[1] /= len, e[2] /= len;
			const float nd = n[0] * e[0] + n[1] * e[1] + n[2] * e[2];
			for (int k = 0; k < 3; ++k)
				in[k] = 2.0f * nd * n[k] - e[k];
			in[3] = 1.0f;
			break;
		}
		default:
			std::memcpy(in, vin[(tci & 0xffff) & 7], 16);
			break;
		}
		if (ttffCount(m_tss[s][TSS_TEXTURETRANSFORMFLAGS]))
		{
			const float (*t)[4] = m_textureMatrix[s].m;
			for (int k = 0; k < 4; ++k)
				o.tex[s][k] = in[0] * t[0][k] + in[1] * t[1][k] + in[2] * t[2][k] + in[3] * t[3][k];
		}
		else
			std::memcpy(o.tex[s], in, 16);
	}
}

// --- Clipping ------------------------------------------------------------

Vtx lerpVtx(const Vtx &a, const Vtx &b, float t, unsigned stages)
{
	Vtx r;
	r.x = a.x + (b.x - a.x) * t;
	r.y = a.y + (b.y - a.y) * t;
	r.z = a.z + (b.z - a.z) * t;
	r.w = a.w + (b.w - a.w) * t;
	for (int k = 0; k < 4; ++k)
	{
		r.diffuse[k] = a.diffuse[k] + (b.diffuse[k] - a.diffuse[k]) * t;
		r.specular[k] = a.specular[k] + (b.specular[k] - a.specular[k]) * t;
	}
	r.fog = a.fog + (b.fog - a.fog) * t;
	for (unsigned s = 0; s < stages; ++s)
		for (int k = 0; k < 4; ++k)
			r.tex[s][k] = a.tex[s][k] + (b.tex[s][k] - a.tex[s][k]) * t;
	for (int p = 0; p < MAX_CLIP_PLANES; ++p)
		r.clip[p] = a.clip[p] + (b.clip[p] - a.clip[p]) * t;
	return r;
}

void SoftwareDeviceImpl::clipAndRasterize(const Vtx *a, const Vtx *b, const Vtx *c, const Vtx *flatSource)
{
	float flatDiffuse[4], flatSpecular[4];
	std::memcpy(flatDiffuse, flatSource->diffuse, 16);
	std::memcpy(flatSpecular, flatSource->specular, 16);
	const bool flat = m_rs[RS_SHADEMODE] == SHADE_FLAT;

	const double vx = m_viewport.x, vy = m_viewport.y, vw = m_viewport.width, vh = m_viewport.height;
	const double z0 = m_viewport.minZ, z1 = m_viewport.maxZ;
	auto project = [&](const Vtx *v, ScreenVtx &s) {
		if (m_pretransformed)
		{
			s.sx = v->x;
			s.sy = v->y;
			s.sz = v->z;
			s.rhw = v->w;
		}
		else
		{
			const double rhw = 1.0 / double(v->w);
			s.sx = vx + (1.0 + double(v->x) * rhw) * vw * 0.5;
			s.sy = vy + (1.0 - double(v->y) * rhw) * vh * 0.5;
			s.sz = z0 + double(v->z) * rhw * (z1 - z0);
			s.rhw = rhw;
		}
		s.fx = snap16(s.sx);
		s.fy = snap16(s.sy);
		s.v = v;
	};

	if (m_pretransformed)
	{
		ScreenVtx s[3];
		project(a, s[0]);
		project(b, s[1]);
		project(c, s[2]);
		rasterize(s, flat ? flatDiffuse : nullptr, flat ? flatSpecular : nullptr);
		return;
	}

	// Sutherland-Hodgman against: z >= 0, z <= w, guard band x/y, user planes.
	std::vector<Vtx> poly = { *a, *b, *c }, next;
	const unsigned stages = m_activeStages;
	auto clipPlane = [&](auto dist) {
		next.clear();
		for (size_t i = 0; i < poly.size(); ++i)
		{
			const Vtx &p = poly[i], &q = poly[(i + 1) % poly.size()];
			const float dp = dist(p), dq = dist(q);
			if (dp >= 0.0f)
				next.push_back(p);
			if ((dp >= 0.0f) != (dq >= 0.0f))
				next.push_back(lerpVtx(p, q, dp / (dp - dq), stages));
		}
		poly.swap(next);
	};
	auto outside = [&](auto dist) {
		return dist(*a) < 0.0f || dist(*b) < 0.0f || dist(*c) < 0.0f;
	};
	const float g = float(kGuardBand);
	auto nearD = [](const Vtx &v) { return v.z; };
	auto farD = [](const Vtx &v) { return v.w - v.z; };
	auto leftD = [g](const Vtx &v) { return v.x + g * v.w; };
	auto rightD = [g](const Vtx &v) { return g * v.w - v.x; };
	auto bottomD = [g](const Vtx &v) { return v.y + g * v.w; };
	auto topD = [g](const Vtx &v) { return g * v.w - v.y; };
	// Always clipped, whatever RS_CLIPPING says: projection needs 0 < w and the
	// fixed-point setup a bounded range.
	{
		if (outside(nearD)) clipPlane(nearD);
		if (outside(farD)) clipPlane(farD);
		if (outside(leftD)) clipPlane(leftD);
		if (outside(rightD)) clipPlane(rightD);
		if (outside(bottomD)) clipPlane(bottomD);
		if (outside(topD)) clipPlane(topD);
	}
	for (int p = 0; p < MAX_CLIP_PLANES; ++p)
		if (m_rs[RS_CLIPPLANEENABLE] & (1u << p))
		{
			auto d = [p](const Vtx &v) { return v.clip[p]; };
			if (outside(d))
				clipPlane(d);
		}
	if (poly.size() < 3)
	{
		++m_stats.trianglesClipped;
		return;
	}
	std::vector<ScreenVtx> s(poly.size());
	for (size_t i = 0; i < poly.size(); ++i)
	{
		if (!(poly[i].w > 0.0f))
		{
			++m_stats.trianglesClipped;
			return;
		}
		project(&poly[i], s[i]);
	}
	for (size_t i = 1; i + 1 < s.size(); ++i)
	{
		ScreenVtx t[3] = { s[0], s[i], s[i + 1] };
		rasterize(t, flat ? flatDiffuse : nullptr, flat ? flatSpecular : nullptr);
	}
}

// --- Rasterization -------------------------------------------------------

void SoftwareDeviceImpl::rasterize(const ScreenVtx *in, const float *flatDiffuse, const float *flatSpecular)
{
	// The fixed-point setup's range: |x|, |y| below 2^28 sixteenths (2^24
	// pixels) keeps the area and the edge functions within 64 bits. Clipped
	// vertices are within the guard band; pretransformed ones beyond this are
	// refused (D3D8 leaves them undefined).
	const int64_t kRange = int64_t(1) << 28;
	for (int i = 0; i < 3; ++i)
		if (in[i].fx <= -kRange || in[i].fx >= kRange || in[i].fy <= -kRange || in[i].fy >= kRange)
		{
			++m_stats.trianglesClipped;
			return;
		}
	// Signed area in 1/256 pixel^2, screen y down: positive is clockwise.
	const int64_t area = (in[1].fx - in[0].fx) * (in[2].fy - in[0].fy) - (in[2].fx - in[0].fx) * (in[1].fy - in[0].fy);
	if (area == 0)
	{
		++m_stats.trianglesCulled;
		return;
	}
	const uint32_t cull = m_rs[RS_CULLMODE];
	if ((cull == CULL_CCW && area < 0) || (cull == CULL_CW && area > 0))
	{
		++m_stats.trianglesCulled;
		return;
	}
	ScreenVtx v[3] = { in[0], in[1], in[2] };
	if (area < 0)
		std::swap(v[1], v[2]);
	const int64_t A = area < 0 ? -area : area;
	++m_stats.trianglesRasterized;

	// Edge i is opposite vertex i: from v[i+1] to v[i+2].
	int64_t ex[3], ey[3], bias[3];
	for (int i = 0; i < 3; ++i)
	{
		const ScreenVtx &p = v[(i + 1) % 3], &q = v[(i + 2) % 3];
		ex[i] = q.fx - p.fx;
		ey[i] = q.fy - p.fy;
		// Top-left rule: an edge going up, or a horizontal edge going right,
		// owns its pixels.
		const bool topLeft = ey[i] < 0 || (ey[i] == 0 && ex[i] > 0);
		bias[i] = topLeft ? 0 : -1;
	}
	int64_t minX = std::min({ v[0].fx, v[1].fx, v[2].fx }), maxX = std::max({ v[0].fx, v[1].fx, v[2].fx });
	int64_t minY = std::min({ v[0].fy, v[1].fy, v[2].fy }), maxY = std::max({ v[0].fy, v[1].fy, v[2].fy });
	auto ceilDiv16 = [](int64_t a) { return a >= 0 ? (a + 15) / 16 : -((-a) / 16); };
	auto floorDiv16 = [](int64_t a) { return a >= 0 ? a / 16 : -((-a + 15) / 16); };
	int x0 = int(std::max<int64_t>(ceilDiv16(minX), m_scissor[0]));
	int x1 = int(std::min<int64_t>(floorDiv16(maxX), m_scissor[2] - 1));
	int y0 = int(std::max<int64_t>(ceilDiv16(minY), m_scissor[1]));
	int y1 = int(std::min<int64_t>(floorDiv16(maxY), m_scissor[3] - 1));
	if (x0 > x1 || y0 > y1)
		return;

	// Barycentric gradients per pixel (for the analytic texture derivatives).
	double grad[2][3];
	for (int i = 0; i < 3; ++i)
	{
		// e_i(p) = ex*(py - p.y) - ey*(px - p.x): d/dpx = -ey, d/dpy = ex (in 1/16 units)
		grad[0][i] = double(-ey[i]) * 16.0 / double(A);
		grad[1][i] = double(ex[i]) * 16.0 / double(A);
	}
	for (int py = y0; py <= y1; ++py)
		for (int px = x0; px <= x1; ++px)
		{
			const int64_t sx = int64_t(px) * 16, sy = int64_t(py) * 16;
			int64_t e[3];
			bool inside = true;
			for (int i = 0; i < 3 && inside; ++i)
			{
				const ScreenVtx &p = v[(i + 1) % 3];
				e[i] = ex[i] * (sy - p.fy) - ey[i] * (sx - p.fx);
				inside = e[i] + bias[i] >= 0;
			}
			if (!inside)
				continue;
			const double l[3] = { double(e[0]) / double(A), double(e[1]) / double(A), double(e[2]) / double(A) };
			shadePixel(px, py, l, v, grad, flatDiffuse, flatSpecular);
		}
}

inline bool compare(uint32_t func, uint32_t a, uint32_t b)
{
	switch (func)
	{
	case CMP_NEVER: return false;
	case CMP_LESS: return a < b;
	case CMP_EQUAL: return a == b;
	case CMP_LESSEQUAL: return a <= b;
	case CMP_GREATER: return a > b;
	case CMP_NOTEQUAL: return a != b;
	case CMP_GREATEREQUAL: return a >= b;
	default: return true;
	}
}

inline uint8_t stencilOp(uint32_t op, uint8_t old, uint8_t ref)
{
	switch (op)
	{
	case STENCILOP_ZERO: return 0;
	case STENCILOP_REPLACE: return ref;
	case STENCILOP_INCRSAT: return old == 255 ? 255 : uint8_t(old + 1);
	case STENCILOP_DECRSAT: return old == 0 ? 0 : uint8_t(old - 1);
	case STENCILOP_INVERT: return uint8_t(~old);
	case STENCILOP_INCR: return uint8_t(old + 1);
	case STENCILOP_DECR: return uint8_t(old - 1);
	default: return old;
	}
}

void blendFactor(uint32_t f, const float src[4], const float dst[4], float out[4], bool forSource)
{
	switch (f)
	{
	case BLEND_ZERO: out[0] = out[1] = out[2] = out[3] = 0.0f; break;
	case BLEND_ONE: out[0] = out[1] = out[2] = out[3] = 1.0f; break;
	case BLEND_SRCCOLOR: for (int k = 0; k < 4; ++k) out[k] = src[k]; break;
	case BLEND_INVSRCCOLOR: for (int k = 0; k < 4; ++k) out[k] = 1.0f - src[k]; break;
	case BLEND_SRCALPHA: out[0] = out[1] = out[2] = out[3] = src[3]; break;
	case BLEND_INVSRCALPHA: out[0] = out[1] = out[2] = out[3] = 1.0f - src[3]; break;
	case BLEND_DESTALPHA: out[0] = out[1] = out[2] = out[3] = dst[3]; break;
	case BLEND_INVDESTALPHA: out[0] = out[1] = out[2] = out[3] = 1.0f - dst[3]; break;
	case BLEND_DESTCOLOR: for (int k = 0; k < 4; ++k) out[k] = dst[k]; break;
	case BLEND_INVDESTCOLOR: for (int k = 0; k < 4; ++k) out[k] = 1.0f - dst[k]; break;
	case BLEND_SRCALPHASAT:
	{
		const float s = std::min(src[3], 1.0f - dst[3]);
		out[0] = out[1] = out[2] = s;
		out[3] = 1.0f;
		break;
	}
	case BLEND_BOTHSRCALPHA:	// source: SRCALPHA, destination: INVSRCALPHA
		out[0] = out[1] = out[2] = out[3] = forSource ? src[3] : 1.0f - src[3];
		break;
	case BLEND_BOTHINVSRCALPHA:	// source: INVSRCALPHA, destination: SRCALPHA
		out[0] = out[1] = out[2] = out[3] = forSource ? 1.0f - src[3] : src[3];
		break;
	default: out[0] = out[1] = out[2] = out[3] = 1.0f; break;
	}
}

inline int wrapCoord(int i, int size, uint32_t mode, bool &border)
{
	switch (mode)
	{
	case TADDRESS_MIRROR:
	{
		const int period = 2 * size;
		int m = i % period;
		if (m < 0)
			m += period;
		return m < size ? m : period - 1 - m;
	}
	case TADDRESS_CLAMP:
		return i < 0 ? 0 : (i >= size ? size - 1 : i);
	case TADDRESS_BORDER:
		if (i < 0 || i >= size)
			border = true;
		return i < 0 ? 0 : (i >= size ? size - 1 : i);
	case TADDRESS_MIRRORONCE:
	{
		if (i < 0)
			i = -1 - i;
		return i >= size ? size - 1 : i;
	}
	default:
	{
		int m = i % size;
		return m < 0 ? m + size : m;
	}
	}
}

void SoftwareDeviceImpl::sampleStage(uint32_t stage, const float coordIn[4], const float dcdx[4], const float dcdy[4], float out[4])
{
	Texture *t = tex(m_stageTexture[stage]);
	if (!t || t->isDepth)
	{
		// No texture bound: opaque white (the reference rasterizer's answer).
		out[0] = out[1] = out[2] = out[3] = 1.0f;
		return;
	}
	const uint32_t *ts = m_tss[stage];
	float coord[3] = { coordIn[0], coordIn[1], coordIn[2] };
	uint32_t face = 0;
	float du[3] = { dcdx[0], dcdx[1], dcdx[2] }, dv[3] = { dcdy[0], dcdy[1], dcdy[2] };
	if (t->desc.type == TextureType::Cube)
	{
		const float x = coord[0], y = coord[1], z = coord[2];
		const float ax = std::fabs(x), ay = std::fabs(y), az = std::fabs(z);
		float sc, tc, ma;
		if (ax >= ay && ax >= az)
		{
			face = x >= 0 ? 0 : 1;
			sc = x >= 0 ? -z : z;
			tc = -y;
			ma = ax;
		}
		else if (ay >= az)
		{
			face = y >= 0 ? 2 : 3;
			sc = x;
			tc = y >= 0 ? z : -z;
			ma = ay;
		}
		else
		{
			face = z >= 0 ? 4 : 5;
			sc = z >= 0 ? x : -x;
			tc = -y;
			ma = az;
		}
		coord[0] = ma > 0.0f ? (sc / ma + 1.0f) * 0.5f : 0.5f;
		coord[1] = ma > 0.0f ? (tc / ma + 1.0f) * 0.5f : 0.5f;
		// Derivatives on the face: approximate by the major-axis scale.
		const float s = ma > 0.0f ? 0.5f / ma : 0.0f;
		du[0] *= s, du[1] *= s, dv[0] *= s, dv[1] *= s;
	}
	const bool volume = t->desc.type == TextureType::Volume;

	// Level of detail from the derivatives (in texels of level 0).
	const float W = float(t->desc.width), H = float(t->desc.height), D = float(t->desc.depth);
	const float rx = std::sqrt(du[0] * W * du[0] * W + du[1] * H * du[1] * H + (volume ? du[2] * D * du[2] * D : 0.0f));
	const float ry = std::sqrt(dv[0] * W * dv[0] * W + dv[1] * H * dv[1] * H + (volume ? dv[2] * D * dv[2] * D : 0.0f));
	const float rho = std::max(rx, ry);
	float lod = rho > 0.0f ? detmath::log2(rho) : -1000.0f;
	lod += asFloat(ts[TSS_MIPMAPLODBIAS]);
	// The largest level used (D3D8's MAXMIPLEVEL and SetLOD: a clamp of the
	// computed level, which stays in level-0 texels), as Wine applies them
	// (wined3d sampler_desc_from_sampler_states: GL_TEXTURE_BASE_LEVEL =
	// min(max(MAXMIPLEVEL, SetLOD), last), MAXMIPLEVEL ignored without a mip
	// filter). GL then measures the level from the base level: magnified at
	// or below the base, else level max(lod, base).
	const uint32_t mip = ts[TSS_MIPFILTER];
	const uint32_t last = t->desc.levels - 1;
	const uint32_t base = mip == TEXF_NONE ? std::min(last, t->lod) : std::min(last, std::max(t->lod, ts[TSS_MAXMIPLEVEL]));
	const bool magnify = lod <= float(base);
	uint32_t filter = magnify ? ts[TSS_MAGFILTER] : ts[TSS_MINFILTER];
	if (filter >= TEXF_ANISOTROPIC)
	{
		filter = TEXF_LINEAR;
		++m_stats.unsupportedStates;
	}
	uint32_t level0 = base, level1 = base;
	float levelBlend = 0.0f;
	if (!magnify && mip != TEXF_NONE && t->desc.levels > 1)
	{
		if (mip == TEXF_POINT)
		{
			const float l = std::floor(lod + 0.5f);
			level0 = level1 = uint32_t(std::min<float>(float(last), std::max(float(base), l)));
		}
		else
		{
			const float l = std::max(float(base), lod);
			const float fl = std::floor(l);
			level0 = uint32_t(std::min<float>(float(last), fl));
			level1 = std::min(last, level0 + 1);
			levelBlend = level1 == level0 ? 0.0f : l - fl;
		}
	}
	float border[4];
	colorFromArgb(ts[TSS_BORDERCOLOR], border);
	auto sampleLevel = [&](uint32_t level, float res[4]) {
		const Level &lv = t->level(face, level);
		const Texel *texels = t->decoded(face, level);
		const int w = int(lv.width), h = int(lv.height), d = int(lv.depth);
		// A cube face clamps whatever the address modes (Wine's D3D8 cube maps:
		// WINED3DUSAGE_LEGACY_CUBEMAP, "always set to clamp, regardless of the
		// sampler state"; no seamless filtering across faces).
		const uint32_t addressU = t->desc.type == TextureType::Cube ? uint32_t(TADDRESS_CLAMP) : ts[TSS_ADDRESSU];
		const uint32_t addressV = t->desc.type == TextureType::Cube ? uint32_t(TADDRESS_CLAMP) : ts[TSS_ADDRESSV];
		auto fetch = [&](int x, int y, int z, float c[4]) {
			bool b = false;
			x = wrapCoord(x, w, addressU, b);
			y = wrapCoord(y, h, addressV, b);
			z = volume ? wrapCoord(z, d, ts[TSS_ADDRESSW], b) : 0;
			const float *src = b ? border : texels[(size_t(z) * h + y) * w + x].c;
			std::memcpy(c, src, 16);
		};
		if (filter == TEXF_POINT || filter == TEXF_NONE)
		{
			const int x = floorToInt(coord[0] * float(w));
			const int y = floorToInt(coord[1] * float(h));
			const int z = volume ? floorToInt(coord[2] * float(d)) : 0;
			fetch(x, y, z, res);
			return;
		}
		const float fx = coord[0] * float(w) - 0.5f, fy = coord[1] * float(h) - 0.5f;
		const float fz = volume ? coord[2] * float(d) - 0.5f : 0.0f;
		const int ix = floorToInt(fx), iy = floorToInt(fy), iz = floorToInt(fz);
		const float ax = clamp01(fx - float(ix)), ay = clamp01(fy - float(iy)), az = volume ? clamp01(fz - float(iz)) : 0.0f;
		float acc[4] = { 0, 0, 0, 0 };
		for (int dz = 0; dz < (volume ? 2 : 1); ++dz)
			for (int dy = 0; dy < 2; ++dy)
				for (int dx = 0; dx < 2; ++dx)
				{
					float c[4];
					fetch(ix + dx, iy + dy, iz + dz, c);
					const float wgt = (dx ? ax : 1.0f - ax) * (dy ? ay : 1.0f - ay) * (volume ? (dz ? az : 1.0f - az) : 1.0f);
					for (int k = 0; k < 4; ++k)
						acc[k] += c[k] * wgt;
				}
		std::memcpy(res, acc, 16);
	};
	sampleLevel(level0, out);
	if (level1 != level0 && levelBlend > 0.0f)
	{
		float b[4];
		sampleLevel(level1, b);
		for (int k = 0; k < 4; ++k)
			out[k] = out[k] + (b[k] - out[k]) * levelBlend;
	}
}

void SoftwareDeviceImpl::shadePixel(int px, int py, const double l[3], const ScreenVtx *v, const double grad[2][3],
	const float *flatDiffuse, const float *flatSpecular)
{
	++m_stats.pixelsShaded;
	// Perspective-correct weights.
	const double w0 = l[0] * v[0].rhw, w1 = l[1] * v[1].rhw, w2 = l[2] * v[2].rhw;
	const double ws = w0 + w1 + w2;
	if (!(ws > 0.0) && !m_pretransformed)
		return;
	const double inv = ws != 0.0 ? 1.0 / ws : 0.0;
	const float b0 = float(w0 * inv), b1 = float(w1 * inv), b2 = float(w2 * inv);
	const Vtx &a = *v[0].v, &b = *v[1].v, &c = *v[2].v;
	auto interp = [&](float x, float y, float z) { return x * b0 + y * b1 + z * b2; };

	float diffuse[4], specular[4];
	for (int k = 0; k < 4; ++k)
	{
		diffuse[k] = flatDiffuse ? flatDiffuse[k] : interp(a.diffuse[k], b.diffuse[k], c.diffuse[k]);
		specular[k] = flatSpecular ? flatSpecular[k] : interp(a.specular[k], b.specular[k], c.specular[k]);
	}
	const double depth = l[0] * v[0].sz + l[1] * v[1].sz + l[2] * v[2].sz;

	// Texture stages
	float current[4] = { diffuse[0], diffuse[1], diffuse[2], diffuse[3] };
	float temp[4] = { 0, 0, 0, 0 };
	float tfactor[4];
	colorFromArgb(m_rs[RS_TEXTUREFACTOR], tfactor);
	float bump[2] = { 0, 0 };
	float bumpLum = 1.0f;
	bool bumpPending = false;
	for (unsigned s = 0; s < m_activeStages; ++s)
	{
		const uint32_t *ts = m_tss[s];
		const uint32_t colorOp = ts[TSS_COLOROP], alphaOp = ts[TSS_ALPHAOP];
		// Texture coordinates and their screen derivatives.
		float coord[4], dx[4], dy[4];
		const StageCoords &sc = m_stageCoords[s];
		for (int k = 0; k < 4; ++k)
		{
			coord[k] = interp(a.tex[s][k], b.tex[s][k], c.tex[s][k]);
			// d(N/D)/dx with N = sum l_i rhw_i t_i, D = sum l_i rhw_i
			double dN = 0.0, dD = 0.0, dNy = 0.0, dDy = 0.0;
			const float tk[3] = { a.tex[s][k], b.tex[s][k], c.tex[s][k] };
			for (int i = 0; i < 3; ++i)
			{
				dN += grad[0][i] * v[i].rhw * tk[i];
				dD += grad[0][i] * v[i].rhw;
				dNy += grad[1][i] * v[i].rhw * tk[i];
				dDy += grad[1][i] * v[i].rhw;
			}
			dx[k] = float((dN - double(coord[k]) * dD) * inv);
			dy[k] = float((dNy - double(coord[k]) * dDy) * inv);
		}
		if (sc.projected && sc.count >= 2)
		{
			const unsigned q = sc.count - 1;
			const float qv = coord[q];
			const float r = qv != 0.0f ? 1.0f / qv : 0.0f;
			for (unsigned k = 0; k < q; ++k)
			{
				dx[k] = (dx[k] - coord[k] * r * dx[q]) * r;
				dy[k] = (dy[k] - coord[k] * r * dy[q]) * r;
				coord[k] *= r;
			}
		}
		if (bumpPending)
		{
			coord[0] += bump[0];
			coord[1] += bump[1];
		}
		float texel[4];
		const bool needsTexture = m_stageTexture[s].valid() || colorOp == TOP_BUMPENVMAP || colorOp == TOP_BUMPENVMAPLUMINANCE;
		if (needsTexture)
			sampleStage(s, coord, dx, dy, texel);
		else
			texel[0] = texel[1] = texel[2] = texel[3] = 1.0f;
		if (bumpPending)
		{
			for (int k = 0; k < 3; ++k)
				texel[k] = clamp01(texel[k] * bumpLum);
			bumpPending = false;
			bumpLum = 1.0f;
		}
		if (colorOp == TOP_BUMPENVMAP || colorOp == TOP_BUMPENVMAPLUMINANCE)
		{
			// This stage's texel is (du, dv[, L]); it perturbs the next
			// stage's coordinates and leaves CURRENT alone.
			const float m00 = asFloat(ts[TSS_BUMPENVMAT00]), m01 = asFloat(ts[TSS_BUMPENVMAT01]);
			const float m10 = asFloat(ts[TSS_BUMPENVMAT10]), m11 = asFloat(ts[TSS_BUMPENVMAT11]);
			bump[0] = texel[0] * m00 + texel[1] * m10;
			bump[1] = texel[0] * m01 + texel[1] * m11;
			if (colorOp == TOP_BUMPENVMAPLUMINANCE)
				bumpLum = texel[2] * asFloat(ts[TSS_BUMPENVLSCALE]) + asFloat(ts[TSS_BUMPENVLOFFSET]);
			bumpPending = true;
			continue;
		}
		auto arg = [&](uint32_t a, float out[4]) {
			const float *src;
			switch (a & TA_SELECTMASK)
			{
			case TA_DIFFUSE: src = diffuse; break;
			case TA_CURRENT: src = current; break;	// stage 0: CURRENT is the diffuse color
			case TA_TEXTURE: src = texel; break;
			case TA_TFACTOR: src = tfactor; break;
			case TA_SPECULAR: src = specular; break;
			case TA_TEMP: src = temp; break;
			default: src = current; break;
			}
			std::memcpy(out, src, 16);
			if (a & TA_ALPHAREPLICATE)
				out[0] = out[1] = out[2] = out[3];
			if (a & TA_COMPLEMENT)
				for (int k = 0; k < 4; ++k)
					out[k] = 1.0f - out[k];
		};
		auto apply = [&](uint32_t op, const float a0[4], const float a1[4], const float a2[4], int k) -> float {
			switch (op)
			{
			case TOP_SELECTARG1: return a1[k];
			case TOP_SELECTARG2: return a2[k];
			case TOP_MODULATE: case TOP_PREMODULATE: return a1[k] * a2[k];
			case TOP_MODULATE2X: return a1[k] * a2[k] * 2.0f;
			case TOP_MODULATE4X: return a1[k] * a2[k] * 4.0f;
			case TOP_ADD: return a1[k] + a2[k];
			case TOP_ADDSIGNED: return a1[k] + a2[k] - 0.5f;
			case TOP_ADDSIGNED2X: return (a1[k] + a2[k] - 0.5f) * 2.0f;
			case TOP_SUBTRACT: return a1[k] - a2[k];
			case TOP_ADDSMOOTH: return a1[k] + a2[k] - a1[k] * a2[k];
			case TOP_BLENDDIFFUSEALPHA: return a1[k] * diffuse[3] + a2[k] * (1.0f - diffuse[3]);
			case TOP_BLENDTEXTUREALPHA: return a1[k] * texel[3] + a2[k] * (1.0f - texel[3]);
			case TOP_BLENDFACTORALPHA: return a1[k] * tfactor[3] + a2[k] * (1.0f - tfactor[3]);
			case TOP_BLENDTEXTUREALPHAPM: return a1[k] + a2[k] * (1.0f - texel[3]);
			case TOP_BLENDCURRENTALPHA: return a1[k] * current[3] + a2[k] * (1.0f - current[3]);
			case TOP_MODULATEALPHA_ADDCOLOR: return k == 3 ? a1[3] : a1[k] + a1[3] * a2[k];
			case TOP_MODULATECOLOR_ADDALPHA: return k == 3 ? a1[3] : a1[k] * a2[k] + a1[3];
			case TOP_MODULATEINVALPHA_ADDCOLOR: return k == 3 ? a1[3] : (1.0f - a1[3]) * a2[k] + a1[k];
			case TOP_MODULATEINVCOLOR_ADDALPHA: return k == 3 ? a1[3] : (1.0f - a1[k]) * a2[k] + a1[3];
			case TOP_DOTPRODUCT3:
			{
				const float d = 4.0f * ((a1[0] - 0.5f) * (a2[0] - 0.5f) + (a1[1] - 0.5f) * (a2[1] - 0.5f) + (a1[2] - 0.5f) * (a2[2] - 0.5f));
				return d;
			}
			case TOP_MULTIPLYADD: return a0[k] + a1[k] * a2[k];
			case TOP_LERP: return a0[k] * a1[k] + (1.0f - a0[k]) * a2[k];
			default: return a1[k];
			}
		};
		float c0[4], c1[4], c2[4], al0[4], al1[4], al2[4];
		arg(ts[TSS_COLORARG0], c0);
		arg(ts[TSS_COLORARG1], c1);
		arg(ts[TSS_COLORARG2], c2);
		arg(ts[TSS_ALPHAARG0], al0);
		arg(ts[TSS_ALPHAARG1], al1);
		arg(ts[TSS_ALPHAARG2], al2);
		float result[4];
		for (int k = 0; k < 3; ++k)
			result[k] = clamp01(apply(colorOp, c0, c1, c2, k));
		if (colorOp == TOP_DOTPRODUCT3)
			result[3] = result[0];	// DOTPRODUCT3 replicates into alpha too
		else if (alphaOp == TOP_DISABLE)
			result[3] = current[3];
		else
			result[3] = clamp01(apply(alphaOp, al0, al1, al2, 3));
		float *dst = (ts[TSS_RESULTARG] & TA_SELECTMASK) == TA_TEMP ? temp : current;
		std::memcpy(dst, result, 16);
	}

	float color[4] = { current[0], current[1], current[2], current[3] };
	if (m_rs[RS_SPECULARENABLE])
		for (int k = 0; k < 3; ++k)
			color[k] = clamp01(color[k] + specular[k]);
	if (m_rs[RS_FOGENABLE])
	{
		float f;
		const uint32_t tmode = m_rs[RS_FOGTABLEMODE];
		if (tmode != FOG_NONE)
		{
			// Pixel fog on the eye distance w (1/rhw) when the projection is a
			// perspective one, else on the depth value z (D3D8's w-based and
			// z-based fog; the projection set decides for pretransformed
			// vertices too).
			const float dist = m_affineProjection ? float(depth)
				: (ws > 0.0 ? float(1.0 / (l[0] * v[0].rhw + l[1] * v[1].rhw + l[2] * v[2].rhw)) : 0.0f);
			const float start = asFloat(m_rs[RS_FOGSTART]), end = asFloat(m_rs[RS_FOGEND]), density = asFloat(m_rs[RS_FOGDENSITY]);
			if (tmode == FOG_LINEAR)
				f = end != start ? (end - dist) / (end - start) : 1.0f;
			else if (tmode == FOG_EXP)
				f = detmath::exp(-density * dist);
			else
				f = detmath::exp(-(density * dist) * (density * dist));
			f = clamp01(f);
		}
		else
			f = clamp01(interp(a.fog, b.fog, c.fog));
		float fog[4];
		colorFromArgb(m_rs[RS_FOGCOLOR], fog);
		for (int k = 0; k < 3; ++k)
			color[k] = color[k] * f + fog[k] * (1.0f - f);
	}

	// Alpha test on the 8-bit alpha.
	if (m_rs[RS_ALPHATESTENABLE] && !compare(m_rs[RS_ALPHAFUNC], quantize8(color[3]), m_rs[RS_ALPHAREF] & 0xff))
		return;

	// Stencil and depth.
	Texture *ds = m_ds;
	size_t di = 0;
	bool hasDs = ds && px < int(ds->desc.width) && py < int(ds->desc.height);
	if (hasDs)
		di = size_t(py) * ds->desc.width + px;
	bool depthPass = true;
	uint32_t zq = 0;
	if (hasDs && m_rs[RS_ZENABLE])
	{
		double z = depth;
		z = z > 0.0 ? (z < 1.0 ? z : 1.0) : 0.0;	// NaN gives 0
		int64_t q = int64_t(std::floor(z * 16777215.0 + 0.5)) - int64_t(m_rs[RS_ZBIAS]) * 256;
		zq = uint32_t(q < 0 ? 0 : q);
		depthPass = compare(m_rs[RS_ZFUNC], zq, ds->depth[di]);
	}
	if (hasDs && m_rs[RS_STENCILENABLE])
	{
		const uint8_t ref = uint8_t(m_rs[RS_STENCILREF]), mask = uint8_t(m_rs[RS_STENCILMASK]);
		const uint8_t wmask = uint8_t(m_rs[RS_STENCILWRITEMASK]);
		const uint8_t old = ds->stencil[di];
		const bool stencilPass = compare(m_rs[RS_STENCILFUNC], uint32_t(ref & mask), uint32_t(old & mask));
		const uint32_t op = !stencilPass ? m_rs[RS_STENCILFAIL] : (!depthPass ? m_rs[RS_STENCILZFAIL] : m_rs[RS_STENCILPASS]);
		const uint8_t nv = stencilOp(op, old, ref);
		ds->stencil[di] = uint8_t((old & ~wmask) | (nv & wmask));
		if (!stencilPass)
			return;
	}
	if (!depthPass)
		return;
	if (hasDs && m_rs[RS_ZENABLE] && m_rs[RS_ZWRITEENABLE])
		ds->depth[di] = zq;

	// Blend and write.
	Level &lv = m_rt->level(0, 0);
	const unsigned bpp = formatBytes(m_rt->desc.format);
	uint8_t *dstBytes = lv.bytes.data() + size_t(py) * lv.pitch + size_t(px) * bpp;
	float dst[4];
	decodeTexel(m_rt->desc.format, dstBytes, dst);
	float out[4] = { color[0], color[1], color[2], color[3] };
	if (m_rs[RS_ALPHABLENDENABLE])
	{
		float sf[4], df[4];
		const uint32_t srcBlend = m_rs[RS_SRCBLEND];
		blendFactor(srcBlend, color, dst, sf, true);
		// BOTHSRCALPHA / BOTHINVSRCALPHA as the source factor set the
		// destination factor too, whatever DESTBLEND says (D3D8).
		const bool both = srcBlend == BLEND_BOTHSRCALPHA || srcBlend == BLEND_BOTHINVSRCALPHA;
		blendFactor(both ? srcBlend : m_rs[RS_DESTBLEND], color, dst, df, false);
		for (int k = 0; k < 4; ++k)
		{
			const float s = color[k] * sf[k], d = dst[k] * df[k];
			switch (m_rs[RS_BLENDOP])
			{
			case BLENDOP_SUBTRACT: out[k] = s - d; break;
			case BLENDOP_REVSUBTRACT: out[k] = d - s; break;
			case BLENDOP_MIN: out[k] = std::min(color[k], dst[k]); break;
			case BLENDOP_MAX: out[k] = std::max(color[k], dst[k]); break;
			default: out[k] = s + d; break;
			}
			out[k] = clamp01(out[k]);
		}
	}
	const uint32_t writeMask = m_rs[RS_COLORWRITEENABLE];
	if ((writeMask & 0xf) != 0xf)
	{
		if (!(writeMask & COLORWRITE_RED)) out[0] = dst[0];
		if (!(writeMask & COLORWRITE_GREEN)) out[1] = dst[1];
		if (!(writeMask & COLORWRITE_BLUE)) out[2] = dst[2];
		if (!(writeMask & COLORWRITE_ALPHA)) out[3] = dst[3];
	}
	encodeTexel(m_rt->desc.format, out, dstBytes);
	lv.decodedValid = false;
	++m_stats.pixelsWritten;
}

} // namespace

Caps softwareDefaultCaps()
{
	Caps c = {};
	c.maxTextureWidth = c.maxTextureHeight = SOFTWARE_MAX_TEXTURE_SIDE;
	c.maxVolumeExtent = 256;
	c.maxSimultaneousTextures = 4;
	c.maxTextureBlendStages = 8;
	c.maxActiveLights = MAX_LIGHTS;
	c.maxUserClipPlanes = MAX_CLIP_PLANES;
	c.maxVertexBlendMatrices = 0;
	c.maxPrimitiveCount = 0xfffff;
	c.maxVertexIndex = 0xffffff;
	c.maxStreams = 1;
	// The largest FVF vertex is 184 bytes (XYZB5, normal, point size, two
	// colors, 8 sets of 4 floats); 256, the next power of two, is what D3D8
	// drivers commonly reported. Larger strides are refused.
	c.maxStreamStride = 256;
	c.vertexShaderVersion = 0;
	c.pixelShaderVersion = 0;
	c.maxAnisotropy = 1;
	c.maxPointSize = 1.0f;
	c.cubeMaps = c.volumeMaps = c.mipCubeMaps = c.mipVolumeMaps = true;
	c.bumpEnvMap = c.bumpEnvMapLuminance = c.dotProduct3 = true;
	c.hardwareTransformAndLight = true;
	c.fogRange = c.fogTable = c.fogVertex = true;
	c.zBias = true;
	c.wBuffer = false;
	c.separateAlphaBlendOps = false;
	c.textureOpCaps = 0;
	for (uint32_t op = TOP_DISABLE; op <= TOP_LERP; ++op)
		c.textureOpCaps |= 1u << (op - 1);
	// Point and linear minification, magnification and mip filtering; no
	// anisotropy (it would sample as linear and count as unsupported, and
	// texturefilter.cpp would choose it when reported).
	c.textureFilterCaps = FILTERCAPS_MINFPOINT | FILTERCAPS_MINFLINEAR | FILTERCAPS_MIPFPOINT | FILTERCAPS_MIPFLINEAR
		| FILTERCAPS_MAGFPOINT | FILTERCAPS_MAGFLINEAR;
	c.maxTextureAspectRatio = 0;	// any aspect ratio
	c.colorWriteEnable = true;		// COLORWRITEENABLE is emulated
	c.fullscreenGamma = false;		// the gamma ramp is accepted and ignored
	c.nPatches = false;
	c.wFog = true;					// table fog uses w for perspective projections
	return c;
}

std::unique_ptr<SoftwareDevice> createSoftwareDevice(uint32_t width, uint32_t height, const Caps *caps, uint64_t memoryBudget)
{
	const Caps c = caps ? *caps : softwareDefaultCaps();
	try
	{
		std::unique_ptr<SoftwareDeviceImpl> d(new SoftwareDeviceImpl(width, height, c, memoryBudget));
		if (!d->created())
			return nullptr;
		return std::unique_ptr<SoftwareDevice>(d.release());
	}
	catch (const std::exception &)
	{
		return nullptr;	// the device's own tables or scratch
	}
}

} // namespace rb
