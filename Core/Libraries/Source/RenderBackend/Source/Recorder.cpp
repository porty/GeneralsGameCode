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

// The command stream recorder. One line per call; floats as %08x bit
// patterns; resource contents as digests taken at unlock (the bytes the
// caller wrote) and, for draws, of the bytes the draw consumes.
//
// The recorder keeps its own copy of every buffer created through it (the
// bytes written through its locks) and of the state set through it, so it
// never locks the target's memory for reading and never asks the target for
// state per draw: a GPU backend's write-only dynamic buffers cannot be locked
// for reading. A buffer lock hands the caller the recorder's copy; the unlock
// copies the locked range to the target's lock. A DISCARD lock zero-fills the
// locked range of the copy first (D3D8 leaves it undefined: whatever the
// target's memory held must not reach a digest) and the unlock copies the
// zeros on, so the copy keeps matching the target's bytes.
//
// What it does ask the target, as answers to the call being recorded: the
// result of every forwarded call; textureDesc and levelExtent of a texture
// it locks or unlocks (the region to zero-fill or digest); renderTarget,
// depthStencil and viewport after setRenderTarget, destroyTexture and reset
// (whether the target took the call; D3D8's defaults after a reset: the
// render, stage and transform states, read once); caps, read with the
// defaults (the draw checks); textureLevels for createTexture's line,
// backBuffer and depthBuffer for reset's.
// Draw digests and records use only the recorder's copies, through the same
// checks as the software device (Validation.h), so a draw the device
// refuses records geometry 0 and the digest covers exactly the bytes the
// device reads.
//
// What it allocates, and the bound of each: a buffer copy (the buffer's
// size, charged against RecorderLimits::copyBudget with its lock stack's
// room before the call is forwarded); a texture lock's record (one per
// locked level: bounded by the target's textures); the lines and draw
// records (RecorderLimits::recordBudget, then truncated()). Draw digests
// allocate nothing. Every allocation is caught where it is made.

#include "RenderBackend/Recorder.h"

#include "Validation.h"

#include <cstdarg>
#include <cstring>
#include <exception>
#include <map>
#include <new>
#include <tuple>

namespace rb
{

namespace
{
inline uint32_t bits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }

struct LockState
{
	void *data;			// the target's lock
	uint32_t offset;	// buffers: the locked range
	uint32_t size;
	uint32_t flags;
	LockedBox box;		// textures
	Box region;
	bool whole;
};

/// The fixed-function state a draw record holds, as set through the recorder.
struct Shadow
{
	uint32_t rs[RS_COUNT];
	uint32_t tss[MAX_TEXTURE_STAGES][TSS_COUNT];
	TextureHandle textures[MAX_TEXTURE_STAGES];
	Matrix4 world, view, projection, texture[MAX_TEXTURE_STAGES];
	Viewport viewport;
	float clipPlanes[MAX_CLIP_PLANES][4];
	uint32_t fvf;
	ShaderHandle vertexShader, pixelShader;
	BufferHandle stream, indices;
	uint32_t stride, baseVertex;
	TextureHandle renderTarget;
	Material material;
	Light lights[MAX_LIGHTS];
	bool lightEnabled[MAX_LIGHTS];
	TextureHandle depthStencil;
};

/// A buffer created through the recorder: its description, the bytes written
/// through its locks, and its outstanding locks (they nest, innermost last).
struct BufferCopy
{
	BufferDesc desc;
	std::vector<uint8_t> bytes;
	std::vector<LockState> locks;
};

/// A texture lock's key: texture, face, level (each the full 32 bits).
typedef std::tuple<uint32_t, uint32_t, uint32_t> TextureLockKey;
} // namespace

struct Recorder::Impl
{
	Shadow st;
	Caps caps;	// the target's, read with the defaults (the draw checks use it)
	std::map<uint32_t, BufferCopy> buffers;
	uint64_t copyBytes = 0;		// the copies' charge (validate::bufferCharge each)
	std::map<TextureLockKey, LockState> textureLocks;	// one per locked level (a second lock is refused)

	const BufferCopy *buffer(BufferHandle h) const
	{
		auto it = buffers.find(h.id);
		return h.valid() && it != buffers.end() ? &it->second : nullptr;
	}
	void forgetTextureLocks(uint32_t id)
	{
		for (auto it = textureLocks.begin(); it != textureLocks.end();)
			it = std::get<0>(it->first) == id ? textureLocks.erase(it) : std::next(it);
	}

	Matrix4 *transform(TransformState t)
	{
		if (t == TS_WORLD) return &st.world;
		if (t == TS_VIEW) return &st.view;
		if (t == TS_PROJECTION) return &st.projection;
		if (t >= TS_TEXTURE0 && t <= TS_TEXTURE7) return &st.texture[t - TS_TEXTURE0];
		return nullptr;
	}
	/// D3D8's state after CreateDevice / Reset: the render, stage and
	/// transform states and the viewport as the target reports them (read
	/// once here, never per draw), nothing bound, a zero material, the
	/// default lights disabled.
	void defaults(const Device &target)
	{
		for (uint32_t i = 0; i < RS_COUNT; ++i)
			st.rs[i] = target.renderState(RenderState(i));
		for (uint32_t s = 0; s < MAX_TEXTURE_STAGES; ++s)
		{
			for (uint32_t i = 0; i < TSS_COUNT; ++i)
				st.tss[s][i] = target.textureStageState(s, TextureStageState(i));
			st.textures[s] = TextureHandle{ 0 };
			st.texture[s] = target.transform(TransformState(TS_TEXTURE0 + s));
		}
		st.world = target.transform(TS_WORLD);
		st.view = target.transform(TS_VIEW);
		st.projection = target.transform(TS_PROJECTION);
		st.viewport = target.viewport();
		std::memset(st.clipPlanes, 0, sizeof(st.clipPlanes));
		st.fvf = 0;
		st.vertexShader = st.pixelShader = ShaderHandle{ 0 };
		st.stream = st.indices = BufferHandle{ 0 };
		st.stride = st.baseVertex = 0;
		st.renderTarget = target.renderTarget();
		st.depthStencil = target.depthStencil();
		caps = target.caps();
		std::memset(&st.material, 0, sizeof(st.material));
		std::memset(st.lights, 0, sizeof(st.lights));
		for (uint32_t i = 0; i < MAX_LIGHTS; ++i)
		{
			st.lights[i].type = LIGHT_DIRECTIONAL;
			st.lights[i].diffuse = Color4{ 1, 1, 1, 0 };
			st.lights[i].direction = Vec3{ 0, 0, 1 };
			st.lightEnabled[i] = false;
		}
	}
};

Recorder::Recorder(Device &target, const RecorderLimits &limits)
	: m_target(target), m_limits(limits), m_impl(new Impl)
{
	m_impl->defaults(m_target);
}

Recorder::~Recorder() = default;

uint64_t Recorder::copyBytes() const { return m_impl->copyBytes; }

bool Recorder::recordRoom(uint64_t bytes)
{
	if (!m_truncated && bytes <= m_limits.recordBudget && m_recordBytes <= m_limits.recordBudget - bytes)
		return true;
	m_truncated = true;
	return false;
}

void Recorder::line(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, fmt);
	int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	n = n < 0 ? 0 : n >= int(sizeof(buf)) ? int(sizeof(buf)) - 1 : n;
	// The stream's digest covers every line; the record keeps lines while its
	// budget lasts.
	m_hash = fnv1a64(buf, size_t(n), m_hash);
	m_hash = fnv1a64("\n", 1, m_hash);
	++m_lineCount;
	if (!recordRoom(uint64_t(n) + sizeof(std::string)))
		return;
	try
	{
		m_lines.emplace_back(buf, size_t(n));
		m_recordBytes += uint64_t(n) + sizeof(std::string);
	}
	catch (const std::exception &)
	{
		m_truncated = true;
	}
}

bool Recorder::write(const char *path) const
{
	FILE *f = createNew(path, false);
	if (!f)
		return false;
	bool ok = !m_truncated;
	for (const std::string &l : m_lines)
		ok = std::fprintf(f, "%s\n", l.c_str()) > 0 && ok;
	return std::fclose(f) == 0 && ok;
}

void Recorder::clearRecord()
{
	m_lines.clear();
	m_lines.shrink_to_fit();
	m_draws.clear();
	m_draws.shrink_to_fit();
	m_hash = 0xcbf29ce484222325ull;
	m_lineCount = 0;
	m_recordBytes = 0;
	m_truncated = false;
}

// --- Queries pass through unrecorded ----------------------------------------
const AdapterIdentity &Recorder::adapterIdentity() const { return m_target.adapterIdentity(); }
const Caps &Recorder::caps() const { return m_target.caps(); }
unsigned Recorder::displayModeCount() const { return m_target.displayModeCount(); }
DisplayMode Recorder::displayMode(unsigned index) const { return m_target.displayMode(index); }
DisplayMode Recorder::currentDisplayMode() const { return m_target.currentDisplayMode(); }
bool Recorder::supportsFormat(Format format, uint32_t usage, TextureType type) const { return m_target.supportsFormat(format, usage, type); }
bool Recorder::supportsDepthFormat(DepthFormat format) const { return m_target.supportsDepthFormat(format); }
DeviceStatus Recorder::status() { return m_target.status(); }
uint32_t Recorder::availableTextureMemory() const { return m_target.availableTextureMemory(); }
TextureDesc Recorder::textureDesc(TextureHandle t) const { return m_target.textureDesc(t); }
uint32_t Recorder::textureLevels(TextureHandle t) const { return m_target.textureLevels(t); }
Box Recorder::levelExtent(TextureHandle t, uint32_t level) const { return m_target.levelExtent(t, level); }
BufferDesc Recorder::bufferDesc(BufferHandle b) const { return m_target.bufferDesc(b); }
TextureHandle Recorder::backBuffer() const { return m_target.backBuffer(); }
TextureHandle Recorder::depthBuffer() const { return m_target.depthBuffer(); }
TextureHandle Recorder::renderTarget() const { return m_target.renderTarget(); }
TextureHandle Recorder::depthStencil() const { return m_target.depthStencil(); }
uint32_t Recorder::renderState(RenderState s) const { return m_target.renderState(s); }
uint32_t Recorder::textureStageState(uint32_t stage, TextureStageState s) const { return m_target.textureStageState(stage, s); }
Matrix4 Recorder::transform(TransformState s) const { return m_target.transform(s); }
Viewport Recorder::viewport() const { return m_target.viewport(); }

bool Recorder::readPixels(TextureHandle t, uint8_t *rgba, uint32_t width, uint32_t height)
{
	const bool ok = m_target.readPixels(t, rgba, width, height);
	if (ok)
		line("readPixels #%u %ux%u -> %016llx", t.id, width, height, (unsigned long long)imageHash(rgba, width, height));
	return ok;
}

// --- Lifetime -----------------------------------------------------------------
bool Recorder::reset(const PresentParams &p)
{
	const TextureHandle oldBack = m_target.backBuffer(), oldDepth = m_target.depthBuffer();
	const bool ok = m_target.reset(p);
	// A successful reset replaces the back and depth buffers: locks of the old
	// ones point at freed memory.
	if (ok && oldBack.valid() && !(m_target.backBuffer() == oldBack))
		m_impl->forgetTextureLocks(oldBack.id);
	if (ok && oldDepth.valid() && !(m_target.depthBuffer() == oldDepth))
		m_impl->forgetTextureLocks(oldDepth.id);
	line("reset %ux%u %s z=%u windowed=%d interval=%u -> %d backBuffer=#%u depth=#%u", p.backBufferWidth, p.backBufferHeight,
		formatName(p.backBufferFormat), unsigned(p.depthFormat), int(p.windowed), p.swapInterval, int(ok),
		m_target.backBuffer().id, m_target.depthBuffer().id);
	// A reset restores the default state (a failed one leaves the device as it was).
	if (ok)
		m_impl->defaults(m_target);
	return ok;
}
void Recorder::beginScene() { line("beginScene"); m_target.beginScene(); }
void Recorder::endScene() { line("endScene"); m_target.endScene(); }
void Recorder::present() { line("present"); m_target.present(); }
void Recorder::setGammaRamp(const GammaRamp &r)
{
	line("setGammaRamp %016llx", (unsigned long long)fnv1a64(&r, sizeof(r)));
	m_target.setGammaRamp(r);
}
void Recorder::evictManagedResources() { line("evictManagedResources"); m_target.evictManagedResources(); }

// --- Resources ----------------------------------------------------------------
TextureHandle Recorder::createTexture(const TextureDesc &d)
{
	const TextureHandle h = m_target.createTexture(d);
	static const char *const types[] = { "2D", "CUBE", "VOLUME" };
	line("createTexture %s %ux%ux%u levels=%u %s z=%u usage=%x pool=%u -> #%u levels=%u", types[unsigned(d.type) % 3],
		d.width, d.height, d.depth, d.levels, formatName(d.format), unsigned(d.depthFormat), d.usage, unsigned(d.pool), h.id,
		m_target.textureLevels(h));
	return h;
}
void Recorder::destroyTexture(TextureHandle t)
{
	line("destroyTexture #%u", t.id);
	// The device unbinds any nonzero handle, existing or not (Device.h).
	if (t.valid())
		for (TextureHandle &s : m_impl->st.textures)
			if (s == t)
				s = TextureHandle{ 0 };
	m_impl->forgetTextureLocks(t.id);
	m_target.destroyTexture(t);
	m_impl->st.renderTarget = m_target.renderTarget();
	m_impl->st.depthStencil = m_target.depthStencil();
}
LockedBox Recorder::lockTexture(TextureHandle t, uint32_t level, uint32_t face, const Box *region, uint32_t flags)
{
	const LockedBox b = m_target.lockTexture(t, level, face, region, flags);
	if (b.data && (flags & LOCK_DISCARD))
	{
		// Undefined contents: zero them, so only what the caller writes is digested.
		const TextureDesc d = m_target.textureDesc(t);
		const Box e = m_target.levelExtent(t, level);
		const Box r = region ? *region : Box{ 0, 0, e.right, e.bottom, 0, e.back };
		const uint32_t unit = formatIsCompressed(d.format) ? 4 : 1;
		const uint32_t slices = d.type == TextureType::Volume ? r.back - r.front : 1;
		for (uint32_t z = 0; z < slices; ++z)
			for (uint32_t y = 0; y < (r.bottom - r.top + unit - 1) / unit; ++y)
				std::memset(static_cast<uint8_t *>(b.data) + size_t(z) * b.slicePitch + size_t(y) * b.pitch, 0,
					(r.right - r.left + unit - 1) / unit * formatBytes(d.format));
	}
	// A refused lock leaves any lock of the level alone (the device refuses a
	// second lock of a locked level). A lock the recorder cannot keep a
	// record of (its allocation failed) is undone and refused.
	LockedBox out = b;
	if (b.data)
	{
		LockState s = {};
		s.data = b.data;
		s.box = b;
		s.whole = region == nullptr;
		if (region)
			s.region = *region;
		try
		{
			m_impl->textureLocks[TextureLockKey(t.id, face, level)] = s;
		}
		catch (const std::exception &)
		{
			m_target.unlockTexture(t, level, face);
			out = LockedBox{ nullptr, 0, 0 };
		}
	}
	if (region)
		line("lockTexture #%u level=%u face=%u [%u,%u,%u,%u,%u,%u] flags=%x -> %s pitch=%u", t.id, level, face, region->left,
			region->top, region->right, region->bottom, region->front, region->back, flags, out.data ? "ok" : "null", out.pitch);
	else
		line("lockTexture #%u level=%u face=%u all flags=%x -> %s pitch=%u", t.id, level, face, flags, out.data ? "ok" : "null", out.pitch);
	return out;
}
void Recorder::unlockTexture(TextureHandle t, uint32_t level, uint32_t face)
{
	// The digest of what the caller left in the locked region.
	uint64_t digest = 0;
	auto it = m_impl->textureLocks.find(TextureLockKey(t.id, face, level));
	if (it != m_impl->textureLocks.end() && it->second.data)
	{
		const LockState &s = it->second;
		const TextureDesc d = m_target.textureDesc(t);
		const Box e = m_target.levelExtent(t, level);
		Box r = s.whole ? Box{ 0, 0, e.right, e.bottom, 0, e.back } : s.region;
		// A 2D lock (LockRect) has no front and back: one slice.
		if (d.type != TextureType::Volume || r.back <= r.front)
			r.front = 0, r.back = 1;
		const bool compressed = formatIsCompressed(d.format);
		const uint32_t unit = compressed ? 4 : 1;
		const uint32_t rowBytes = (r.right - r.left + unit - 1) / unit * formatBytes(d.format);
		const uint32_t rows = (r.bottom - r.top + unit - 1) / unit;
		digest = 0xcbf29ce484222325ull;
		for (uint32_t z = 0; z < r.back - r.front; ++z)
			for (uint32_t y = 0; y < rows; ++y)
				digest = fnv1a64(static_cast<const uint8_t *>(s.data) + size_t(z) * s.box.slicePitch + size_t(y) * s.box.pitch, rowBytes, digest);
		m_impl->textureLocks.erase(it);
	}
	line("unlockTexture #%u level=%u face=%u data=%016llx", t.id, level, face, (unsigned long long)digest);
	m_target.unlockTexture(t, level, face);
}
bool Recorder::copyTexture(TextureHandle src, uint32_t srcLevel, const Rect *r, TextureHandle dst, uint32_t dstLevel, int32_t x, int32_t y)
{
	const bool ok = m_target.copyTexture(src, srcLevel, r, dst, dstLevel, x, y);
	if (r)
		line("copyTexture #%u level=%u [%d,%d,%d,%d] -> #%u level=%u at %d,%d -> %d", src.id, srcLevel, r->left, r->top, r->right,
			r->bottom, dst.id, dstLevel, x, y, int(ok));
	else
		line("copyTexture #%u level=%u all -> #%u level=%u at %d,%d -> %d", src.id, srcLevel, dst.id, dstLevel, x, y, int(ok));
	return ok;
}
void Recorder::setTextureLod(TextureHandle t, uint32_t lod) { line("setTextureLod #%u %u", t.id, lod); m_target.setTextureLod(t, lod); }

BufferHandle Recorder::createBuffer(const BufferDesc &d)
{
	static const char *const kinds[] = { "VERTEX", "INDEX16", "INDEX32" };
	// The copy first, within the copy budget and before TARGET sees the call:
	// a copy that cannot be made refuses the call with nothing created
	// anywhere (the map node is staged and moved in without allocating).
	const bool valid = validate::bufferDesc(d);
	const uint64_t charge = validate::bufferCharge(d);
	const bool overBudget = valid && (charge > m_limits.copyBudget || m_impl->copyBytes > m_limits.copyBudget - charge);
	std::map<uint32_t, BufferCopy> staged;
	if (valid && !overBudget)
	{
		try
		{
			BufferCopy &c = staged[0];
			c.desc = d;
			c.bytes.assign(d.size, 0);
			c.locks.reserve(MAX_BUFFER_LOCKS);
		}
		catch (const std::exception &)
		{
			line("createBuffer %s size=%u usage=%x fvf=%x pool=%u -> #0 (recorder: no memory for the copy)", kinds[unsigned(d.kind) % 3],
				d.size, d.usage, d.fvf, unsigned(d.pool));
			return BufferHandle{ 0 };
		}
	}
	BufferHandle h = m_target.createBuffer(d);
	const char *note = "";
	if (h.valid() && overBudget)
	{
		// TARGET holds more than the recorder may copy: undone (TARGET has
		// consumed the handle number; a copy budget at least TARGET's avoids it).
		// The destroy unbinds the number wherever TARGET has it bound (a
		// stream or indices set before the buffer existed): so does the
		// shadow, as destroyBuffer does.
		m_target.destroyBuffer(h);
		if (m_impl->st.stream == h)
			m_impl->st.stream = BufferHandle{ 0 };
		if (m_impl->st.indices == h)
			m_impl->st.indices = BufferHandle{ 0 };
		h = BufferHandle{ 0 };
		note = " (recorder: beyond the copy budget)";
	}
	else if (h.valid() && valid)
	{
		auto old = m_impl->buffers.find(h.id);	// a target that reuses handle numbers
		if (old != m_impl->buffers.end())
		{
			m_impl->copyBytes -= validate::bufferCharge(old->second.desc);
			m_impl->buffers.erase(old);
		}
		auto node = staged.extract(staged.begin());
		node.key() = h.id;
		m_impl->buffers.insert(std::move(node));
		m_impl->copyBytes += charge;
	}
	// (A buffer TARGET creates although the shared rules refuse it keeps no
	// copy: the recorder refuses its locks and records its draws as refused.)
	line("createBuffer %s size=%u usage=%x fvf=%x pool=%u -> #%u%s", kinds[unsigned(d.kind) % 3], d.size, d.usage, d.fvf, unsigned(d.pool),
		h.id, note);
	return h;
}
void Recorder::destroyBuffer(BufferHandle b)
{
	line("destroyBuffer #%u", b.id);
	// The device unbinds any nonzero handle, existing or not (Device.h).
	if (b.valid() && m_impl->st.stream == b)
		m_impl->st.stream = BufferHandle{ 0 };
	if (b.valid() && m_impl->st.indices == b)
		m_impl->st.indices = BufferHandle{ 0 };
	auto it = m_impl->buffers.find(b.id);
	if (it != m_impl->buffers.end())
	{
		m_impl->copyBytes -= validate::bufferCharge(it->second.desc);
		m_impl->buffers.erase(it);
	}
	m_target.destroyBuffer(b);
}
void *Recorder::lockBuffer(BufferHandle b, uint32_t offset, uint32_t size, uint32_t flags)
{
	void *p = m_target.lockBuffer(b, offset, size, flags);
	line("lockBuffer #%u offset=%u size=%u flags=%x -> %s", b.id, offset, size, flags, p ? "ok" : "null");
	// A refused lock leaves the buffer's outstanding locks alone.
	if (!p)
		return nullptr;
	auto copy = m_impl->buffers.find(b.id);
	if (copy == m_impl->buffers.end() || offset > copy->second.bytes.size() || (size && size > copy->second.bytes.size() - offset)
		|| copy->second.locks.size() >= MAX_BUFFER_LOCKS)
	{
		// A buffer (or range) the recorder's copy does not have, or locks
		// nested deeper than the stack reserved for them: refused.
		m_target.unlockBuffer(b);
		return nullptr;
	}
	LockState s = {};
	s.data = p;
	s.offset = offset;
	s.size = size ? size : uint32_t(copy->second.bytes.size()) - offset;
	s.flags = flags;
	copy->second.locks.push_back(s);	// locks nest, as the device's do (within the reserved MAX_BUFFER_LOCKS)
	// DISCARD: the locked range's contents are undefined; zeroed, so that
	// only what the caller writes is digested, and the unlock copies the
	// zeros to the target too (the copy keeps matching the target's bytes).
	if (flags & LOCK_DISCARD)
		std::fill(copy->second.bytes.begin() + s.offset, copy->second.bytes.begin() + s.offset + s.size, uint8_t(0));
	return copy->second.bytes.data() + offset;
}
void Recorder::unlockBuffer(BufferHandle b)
{
	// Ends the innermost outstanding lock: its range is digested and copied
	// to the target's lock.
	uint64_t digest = 0;
	auto copy = m_impl->buffers.find(b.id);
	if (copy != m_impl->buffers.end() && !copy->second.locks.empty())
	{
		const LockState s = copy->second.locks.back();
		copy->second.locks.pop_back();
		const uint8_t *bytes = copy->second.bytes.data() + s.offset;
		digest = fnv1a64(bytes, s.size);
		if (!(s.flags & LOCK_READONLY))
			std::memcpy(s.data, bytes, s.size);
	}
	line("unlockBuffer #%u data=%016llx", b.id, (unsigned long long)digest);
	m_target.unlockBuffer(b);
}

// Shader tokens are digested only for a shader the target created, and only
// within the length the caller gave (validate::declarationTokens /
// functionTokens): a refused creation inspects nothing, and an array without
// its END is never read past its length. 0 when there is nothing to digest
// (a refused call, or an array the shared parse refuses although the target
// took it).
ShaderHandle Recorder::createVertexShader(const uint32_t *declaration, uint32_t declarationCount, const uint32_t *function,
	uint32_t functionCount)
{
	const ShaderHandle h = m_target.createVertexShader(declaration, declarationCount, function, functionCount);
	uint64_t decl = 0, code = 0;
	uint32_t length = 0;
	if (h.valid() && validate::declarationTokens(declaration, declarationCount, length))
		decl = fnv1a64(declaration, size_t(length) * 4);
	if (h.valid() && validate::functionTokens(function, functionCount, false, length))
		code = fnv1a64(function, size_t(length) * 4);
	line("createVertexShader decl=%016llx code=%016llx tokens=%u,%u -> #%u", (unsigned long long)decl, (unsigned long long)code,
		declarationCount, functionCount, h.id);
	return h;
}
ShaderHandle Recorder::createPixelShader(const uint32_t *function, uint32_t functionCount)
{
	const ShaderHandle h = m_target.createPixelShader(function, functionCount);
	uint64_t code = 0;
	uint32_t length = 0;
	if (h.valid() && validate::functionTokens(function, functionCount, true, length))
		code = fnv1a64(function, size_t(length) * 4);
	line("createPixelShader code=%016llx tokens=%u -> #%u", (unsigned long long)code, functionCount, h.id);
	return h;
}
void Recorder::destroyShader(ShaderHandle s)
{
	line("destroyShader #%u", s.id);
	if (m_impl->st.vertexShader == s)
		m_impl->st.vertexShader = ShaderHandle{ 0 };
	if (m_impl->st.pixelShader == s)
		m_impl->st.pixelShader = ShaderHandle{ 0 };
	m_target.destroyShader(s);
}

// --- Targets and state ----------------------------------------------------------
void Recorder::setRenderTarget(TextureHandle color, TextureHandle depth)
{
	line("setRenderTarget #%u depth=#%u", color.id, depth.id);
	m_target.setRenderTarget(color, depth);
	// D3D8 resets the viewport to the new target; the target says whether it took it.
	m_impl->st.renderTarget = m_target.renderTarget();
	m_impl->st.depthStencil = m_target.depthStencil();
	m_impl->st.viewport = m_target.viewport();
}
void Recorder::setRenderState(RenderState s, uint32_t v)
{
	const char *name = renderStateName(s);
	if (name)
		line("RS %s %u (%08x)", name, v, v);
	else
		line("RS %u %u (%08x)", unsigned(s), v, v);
	if (s < RS_COUNT)
		m_impl->st.rs[s] = v;
	m_target.setRenderState(s, v);
}
void Recorder::setTextureStageState(uint32_t stage, TextureStageState s, uint32_t v)
{
	const char *name = textureStageStateName(s);
	if (s == TSS_COLOROP || s == TSS_ALPHAOP)
		line("TSS %u %s %s", stage, name, textureOpName(v));
	else if (name)
		line("TSS %u %s %u (%08x)", stage, name, v, v);
	else
		line("TSS %u %u %u (%08x)", stage, unsigned(s), v, v);
	if (stage < MAX_TEXTURE_STAGES && s < TSS_COUNT)
		m_impl->st.tss[stage][s] = v;
	m_target.setTextureStageState(stage, s, v);
}
void Recorder::setTexture(uint32_t stage, TextureHandle t)
{
	line("setTexture %u #%u", stage, t.id);
	if (stage < MAX_TEXTURE_STAGES)
		m_impl->st.textures[stage] = t;
	m_target.setTexture(stage, t);
}
void Recorder::setTransform(TransformState s, const Matrix4 &m)
{
	char buf[160];
	int n = 0;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 4; ++j)
			n += std::snprintf(buf + n, sizeof(buf) - n, "%s%08x", (i | j) ? " " : "", bits(m.m[i][j]));
	line("setTransform %u %s", unsigned(s), buf);
	if (Matrix4 *slot = m_impl->transform(s))
		*slot = m;
	m_target.setTransform(s, m);
}
void Recorder::setMaterial(const Material &m)
{
	m_impl->st.material = m;
	line("setMaterial %016llx", (unsigned long long)fnv1a64(&m, sizeof(m)));
	m_target.setMaterial(m);
}
void Recorder::setLight(uint32_t index, const Light &l)
{
	if (index < MAX_LIGHTS)
		m_impl->st.lights[index] = l;
	line("setLight %u type=%u %016llx", index, unsigned(l.type), (unsigned long long)fnv1a64(&l, sizeof(l)));
	m_target.setLight(index, l);
}
void Recorder::enableLight(uint32_t index, bool enable)
{
	if (index < MAX_LIGHTS)
		m_impl->st.lightEnabled[index] = enable;
	line("enableLight %u %d", index, int(enable));
	m_target.enableLight(index, enable);
}
void Recorder::setClipPlane(uint32_t index, const float p[4])
{
	if (!p)
		line("setClipPlane %u null", index);	// refused (D3DERR_INVALIDCALL)
	else
		line("setClipPlane %u %08x %08x %08x %08x", index, bits(p[0]), bits(p[1]), bits(p[2]), bits(p[3]));
	if (index < MAX_CLIP_PLANES && p)
		std::memcpy(m_impl->st.clipPlanes[index], p, sizeof(m_impl->st.clipPlanes[index]));
	m_target.setClipPlane(index, p);
}
void Recorder::setViewport(const Viewport &v)
{
	line("setViewport %u %u %u %u %08x %08x", v.x, v.y, v.width, v.height, bits(v.minZ), bits(v.maxZ));
	m_impl->st.viewport = v;
	m_target.setViewport(v);
}
void Recorder::setFvf(uint32_t fvf)
{
	m_impl->st.fvf = fvf;
	m_impl->st.vertexShader = ShaderHandle{ 0 };
	line("setFvf %x", fvf);
	m_target.setFvf(fvf);
}
void Recorder::setVertexShader(ShaderHandle s) { m_impl->st.vertexShader = s; line("setVertexShader #%u", s.id); m_target.setVertexShader(s); }
void Recorder::setPixelShader(ShaderHandle s) { m_impl->st.pixelShader = s; line("setPixelShader #%u", s.id); m_target.setPixelShader(s); }
/// The digest of COUNT 4-float constants at D, 0 when D is null or the range
/// [REG, REG + COUNT) leaves D3D8's register file of LIMIT registers (the
/// call D3D8 refuses: nothing of D is read).
static uint64_t constantDigest(uint32_t reg, const float *d, uint32_t count, uint32_t limit)
{
	if (!d || reg > limit || count > limit - reg)
		return 0;
	return fnv1a64(d, size_t(count) * 16);
}
void Recorder::setVertexShaderConstants(uint32_t reg, const float *d, uint32_t count)
{
	line("setVertexShaderConstants %u %u %016llx", reg, count,
		(unsigned long long)constantDigest(reg, d, count, MAX_VERTEX_SHADER_CONSTANTS));
	m_target.setVertexShaderConstants(reg, d, count);
}
void Recorder::setPixelShaderConstants(uint32_t reg, const float *d, uint32_t count)
{
	line("setPixelShaderConstants %u %u %016llx", reg, count,
		(unsigned long long)constantDigest(reg, d, count, MAX_PIXEL_SHADER_CONSTANTS));
	m_target.setPixelShaderConstants(reg, d, count);
}
void Recorder::setStreamSource(uint32_t stream, BufferHandle b, uint32_t stride)
{
	if (stream == 0)
		m_impl->st.stream = b, m_impl->st.stride = stride;
	line("setStreamSource %u #%u stride=%u", stream, b.id, stride);
	m_target.setStreamSource(stream, b, stride);
}
void Recorder::setIndices(BufferHandle b, uint32_t base)
{
	m_impl->st.indices = b;
	m_impl->st.baseVertex = base;
	line("setIndices #%u base=%u", b.id, base);
	m_target.setIndices(b, base);
}

// --- Drawing ---------------------------------------------------------------------
void Recorder::clear(uint32_t flags, uint32_t color, float z, uint32_t stencil, const Rect *rects, uint32_t count)
{
	line("clear flags=%x color=%08x z=%08x stencil=%u rects=%u", flags, color, bits(z), stencil, rects ? count : 0);
	m_target.clear(flags, color, z, stencil, rects, count);
}

uint64_t Recorder::recordDraw(PrimitiveType type, uint32_t count, bool indexed, bool userPointer, uint64_t geometryDigest)
{
	const Shadow &st = m_impl->st;
	DrawRecord r = {};
	r.sequence = m_lineCount - 1;
	r.type = type;
	r.primitiveCount = count;
	const uint64_t vertices = primitiveVertexCount(type, count);
	r.vertexCount = vertices > 0xffffffffu ? 0xffffffffu : uint32_t(vertices);
	r.indexed = indexed;
	r.userPointer = userPointer;
	r.fvf = st.vertexShader.valid() ? 0 : st.fvf;
	r.vertexShader = st.vertexShader;
	r.pixelShader = st.pixelShader;
	std::memcpy(r.textures, st.textures, sizeof(r.textures));
	r.renderTarget = st.renderTarget;
	r.depthStencil = st.depthStencil;
	r.stream = st.stream;
	r.stride = st.stride;
	r.indices = st.indices;
	r.baseVertex = st.baseVertex;
	std::memcpy(r.renderStates, st.rs, sizeof(r.renderStates));
	std::memcpy(r.stageStates, st.tss, sizeof(r.stageStates));
	uint64_t h = fnv1a64(r.renderStates, sizeof(r.renderStates));
	h = fnv1a64(r.stageStates, sizeof(r.stageStates), h);
	h = fnv1a64(r.textures, sizeof(r.textures), h);
	h = fnv1a64(&st.world, sizeof(Matrix4), h);
	h = fnv1a64(&st.view, sizeof(Matrix4), h);
	h = fnv1a64(&st.projection, sizeof(Matrix4), h);
	for (uint32_t i = 0; i < MAX_TEXTURE_STAGES; ++i)
		h = fnv1a64(&st.texture[i], sizeof(Matrix4), h);
	h = fnv1a64(&st.material, sizeof(st.material), h);
	for (uint32_t i = 0; i < MAX_LIGHTS; ++i)
		if (st.lightEnabled[i])
			h = fnv1a64(&st.lights[i], sizeof(Light), h);
	h = fnv1a64(&st.viewport, sizeof(st.viewport), h);
	h = fnv1a64(&r.fvf, sizeof(r.fvf), h);
	h = fnv1a64(&r.renderTarget, sizeof(r.renderTarget), h);
	for (uint32_t i = 0; i < MAX_CLIP_PLANES; ++i)
		if (st.rs[RS_CLIPPLANEENABLE] & (1u << i))
			h = fnv1a64(st.clipPlanes[i], sizeof(st.clipPlanes[i]), h);
	h = fnv1a64(&r.depthStencil, sizeof(r.depthStencil), h);
	h = fnv1a64(&r.vertexShader, sizeof(r.vertexShader), h);
	h = fnv1a64(&r.pixelShader, sizeof(r.pixelShader), h);
	r.stateDigest = h;
	r.geometryDigest = geometryDigest;
	if (recordRoom(sizeof(DrawRecord)))
	{
		try
		{
			m_draws.push_back(r);
			m_recordBytes += sizeof(DrawRecord);
		}
		catch (const std::exception &)
		{
			m_truncated = true;
		}
	}
	return h;
}

// The draws' geometry: a digest of the bytes the device reads, 0 for a draw
// the device refuses or that has no primitives (validate::*, the device's own
// checks, over the recorder's copies of the buffers). The device reads each
// vertex's FVF-sized bytes (not the padding up to the stride) of the vertices
// the draw names: for an indexed draw the vertices its indices name, in index
// order, whatever minIndex and vertexCount claim (the device renders those).

/// FNV-1a 64 of N vertices from BASE, STRIDE apart, VERTEXSIZE bytes of each,
/// continuing from SEED.
static uint64_t vertexDigest(const uint8_t *base, uint64_t n, uint32_t stride, uint32_t vertexSize, uint64_t seed)
{
	for (uint64_t i = 0; i < n; ++i)
		seed = fnv1a64(base + i * stride, vertexSize, seed);
	return seed;
}

void Recorder::drawPrimitive(PrimitiveType type, uint32_t startVertex, uint32_t count)
{
	const Shadow &st = m_impl->st;
	uint64_t g = 0;
	const uint64_t n = primitiveVertexCount(type, count);
	const BufferCopy *vb = m_impl->buffer(st.stream);
	uint64_t offset = 0, size = 0;
	if (validate::drawCommon(type, count, st.fvf, m_impl->caps) == validate::DRAW_OK && vb && vb->desc.kind == BufferKind::Vertex
		&& validate::vertexRange(st.fvf, st.stride, m_impl->caps, startVertex, n, vb->bytes.size(), offset, size))
		g = vertexDigest(vb->bytes.data() + offset, n, st.stride, fvfStride(st.fvf), 0xcbf29ce484222325ull);
	line("drawPrimitive %s start=%u count=%u fvf=%x vb=#%u stride=%u geometry=%016llx", primitiveTypeName(type), startVertex, count,
		st.fvf, st.stream.id, st.stride, (unsigned long long)g);
	line("  state=%016llx", (unsigned long long)recordDraw(type, count, false, false, g));
	m_target.drawPrimitive(type, startVertex, count);
}

void Recorder::drawIndexedPrimitive(PrimitiveType type, uint32_t minIndex, uint32_t vertexCount, uint32_t startIndex, uint32_t count)
{
	const Shadow &st = m_impl->st;
	uint64_t g = 0;
	const uint64_t n = primitiveVertexCount(type, count);
	const BufferCopy *vb = m_impl->buffer(st.stream), *ib = m_impl->buffer(st.indices);
	if (validate::drawCommon(type, count, st.fvf, m_impl->caps) == validate::DRAW_OK && vb && ib
		&& validate::indexedDraw(st.fvf, st.stride, m_impl->caps, vb->desc.kind, vb->bytes.size(), ib->desc.kind, ib->bytes.data(),
			ib->bytes.size(), st.baseVertex, minIndex, vertexCount, startIndex, n))
	{
		// The indices, then the vertex each names (every one inside the buffer:
		// indexedDraw checked them).
		const unsigned isz = validate::indexSize(ib->desc.kind);
		const uint8_t *indices = ib->bytes.data() + uint64_t(startIndex) * isz;
		const uint32_t vertexSize = fvfStride(st.fvf);
		g = fnv1a64(indices, size_t(n * isz));
		for (uint64_t i = 0; i < n; ++i)
			g = fnv1a64(vb->bytes.data() + (uint64_t(st.baseVertex) + validate::readIndex(indices + i * isz, isz)) * st.stride,
				vertexSize, g);
	}
	line("drawIndexedPrimitive %s min=%u vertices=%u start=%u count=%u fvf=%x vb=#%u stride=%u ib=#%u base=%u geometry=%016llx",
		primitiveTypeName(type), minIndex, vertexCount, startIndex, count, st.fvf, st.stream.id, st.stride,
		st.indices.id, st.baseVertex, (unsigned long long)g);
	line("  state=%016llx", (unsigned long long)recordDraw(type, count, true, false, g));
	m_target.drawIndexedPrimitive(type, minIndex, vertexCount, startIndex, count);
}

void Recorder::drawPrimitiveUP(PrimitiveType type, uint32_t count, const void *vertices, uint32_t stride)
{
	// The caller's memory, exactly what the device reads (each vertex's FVF
	// size, (n - 1) * stride + fvfStride in all): nothing for a draw the
	// device refuses.
	uint64_t g = 0, size = 0;
	const uint64_t n = primitiveVertexCount(type, count);
	if (validate::drawCommon(type, count, m_impl->st.fvf, m_impl->caps) == validate::DRAW_OK && vertices
		&& validate::userPointerBytes(m_impl->st.fvf, stride, m_impl->caps, n, size))
		g = vertexDigest(static_cast<const uint8_t *>(vertices), n, stride, fvfStride(m_impl->st.fvf), 0xcbf29ce484222325ull);
	line("drawPrimitiveUP %s count=%u fvf=%x stride=%u geometry=%016llx", primitiveTypeName(type), count, m_impl->st.fvf, stride,
		(unsigned long long)g);
	line("  state=%016llx", (unsigned long long)recordDraw(type, count, false, true, g));
	// D3D8 unbinds stream 0 after a UP draw.
	m_impl->st.stream = BufferHandle{ 0 };
	m_impl->st.stride = 0;
	m_target.drawPrimitiveUP(type, count, vertices, stride);
}

} // namespace rb
