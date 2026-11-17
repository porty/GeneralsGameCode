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

#include "RenderBackend/Recorder.h"

#include <cstdarg>
#include <cstring>
#include <map>

namespace rb
{

namespace
{
inline uint32_t bits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }

struct LockState
{
	void *data;
	uint32_t size;		// buffers: bytes locked
	LockedBox box;		// textures
	Box region;
	bool whole;
};
} // namespace

struct Recorder::Impl
{
	TextureHandle textures[MAX_TEXTURE_STAGES] = {};
	uint32_t fvf = 0;
	ShaderHandle vertexShader = { 0 }, pixelShader = { 0 };
	BufferHandle stream = { 0 }, indices = { 0 };
	uint32_t stride = 0, baseVertex = 0;
	Material material = {};
	Light lights[MAX_LIGHTS] = {};
	bool lightEnabled[MAX_LIGHTS] = {};
	std::map<uint32_t, LockState> bufferLocks;
	std::map<uint64_t, LockState> textureLocks;	// (id << 16) | (face << 8) | level
};

Recorder::Recorder(Device &target)
	: m_target(target), m_impl(new Impl)
{
}

Recorder::~Recorder() = default;

void Recorder::line(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	m_lines.emplace_back(buf);
}

uint64_t Recorder::hash() const
{
	uint64_t h = 0xcbf29ce484222325ull;
	for (const std::string &l : m_lines)
	{
		h = fnv1a64(l.data(), l.size(), h);
		h = fnv1a64("\n", 1, h);
	}
	return h;
}

bool Recorder::write(const char *path) const
{
	FILE *f = std::fopen(path, "w");
	if (!f)
		return false;
	bool ok = true;
	for (const std::string &l : m_lines)
		ok = ok && std::fprintf(f, "%s\n", l.c_str()) > 0;
	return std::fclose(f) == 0 && ok;
}

void Recorder::clearRecord()
{
	m_lines.clear();
	m_draws.clear();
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
	const bool ok = m_target.reset(p);
	line("reset %ux%u %s z=%u windowed=%d interval=%u -> %d backBuffer=#%u depth=#%u", p.backBufferWidth, p.backBufferHeight,
		formatName(p.backBufferFormat), unsigned(p.depthFormat), int(p.windowed), p.swapInterval, int(ok),
		m_target.backBuffer().id, m_target.depthBuffer().id);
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
	for (TextureHandle &s : m_impl->textures)
		if (s == t)
			s = TextureHandle{ 0 };
	m_target.destroyTexture(t);
}
LockedBox Recorder::lockTexture(TextureHandle t, uint32_t level, uint32_t face, const Box *region, uint32_t flags)
{
	const LockedBox b = m_target.lockTexture(t, level, face, region, flags);
	if (region)
		line("lockTexture #%u level=%u face=%u [%u,%u,%u,%u,%u,%u] flags=%x -> %s pitch=%u", t.id, level, face, region->left,
			region->top, region->right, region->bottom, region->front, region->back, flags, b.data ? "ok" : "null", b.pitch);
	else
		line("lockTexture #%u level=%u face=%u all flags=%x -> %s pitch=%u", t.id, level, face, flags, b.data ? "ok" : "null", b.pitch);
	LockState s = {};
	s.data = b.data;
	s.box = b;
	s.whole = region == nullptr;
	if (region)
		s.region = *region;
	m_impl->textureLocks[(uint64_t(t.id) << 16) | (face << 8) | level] = s;
	return b;
}
void Recorder::unlockTexture(TextureHandle t, uint32_t level, uint32_t face)
{
	// The digest of what the caller left in the locked region.
	uint64_t digest = 0;
	auto it = m_impl->textureLocks.find((uint64_t(t.id) << 16) | (face << 8) | level);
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
	const BufferHandle h = m_target.createBuffer(d);
	static const char *const kinds[] = { "VERTEX", "INDEX16", "INDEX32" };
	line("createBuffer %s size=%u usage=%x fvf=%x pool=%u -> #%u", kinds[unsigned(d.kind) % 3], d.size, d.usage, d.fvf, unsigned(d.pool), h.id);
	return h;
}
void Recorder::destroyBuffer(BufferHandle b)
{
	line("destroyBuffer #%u", b.id);
	if (m_impl->stream == b)
		m_impl->stream = BufferHandle{ 0 };
	if (m_impl->indices == b)
		m_impl->indices = BufferHandle{ 0 };
	m_target.destroyBuffer(b);
}
void *Recorder::lockBuffer(BufferHandle b, uint32_t offset, uint32_t size, uint32_t flags)
{
	void *p = m_target.lockBuffer(b, offset, size, flags);
	line("lockBuffer #%u offset=%u size=%u flags=%x -> %s", b.id, offset, size, flags, p ? "ok" : "null");
	LockState s = {};
	s.data = p;
	s.size = size ? size : m_target.bufferDesc(b).size - offset;
	m_impl->bufferLocks[b.id] = s;
	return p;
}
void Recorder::unlockBuffer(BufferHandle b)
{
	uint64_t digest = 0;
	auto it = m_impl->bufferLocks.find(b.id);
	if (it != m_impl->bufferLocks.end() && it->second.data)
	{
		digest = fnv1a64(it->second.data, it->second.size);
		m_impl->bufferLocks.erase(it);
	}
	line("unlockBuffer #%u data=%016llx", b.id, (unsigned long long)digest);
	m_target.unlockBuffer(b);
}

static uint64_t tokenDigest(const uint32_t *tokens, uint32_t end)
{
	if (!tokens)
		return 0;
	uint32_t n = 0;
	while (tokens[n] != end && n < 65536)
		++n;
	return fnv1a64(tokens, size_t(n + 1) * 4);
}
ShaderHandle Recorder::createVertexShader(const uint32_t *declaration, const uint32_t *function)
{
	const ShaderHandle h = m_target.createVertexShader(declaration, function);
	line("createVertexShader decl=%016llx code=%016llx -> #%u", (unsigned long long)tokenDigest(declaration, 0xffffffffu),
		(unsigned long long)tokenDigest(function, 0x0000ffffu), h.id);
	return h;
}
ShaderHandle Recorder::createPixelShader(const uint32_t *function)
{
	const ShaderHandle h = m_target.createPixelShader(function);
	line("createPixelShader code=%016llx -> #%u", (unsigned long long)tokenDigest(function, 0x0000ffffu), h.id);
	return h;
}
void Recorder::destroyShader(ShaderHandle s) { line("destroyShader #%u", s.id); m_target.destroyShader(s); }

// --- Targets and state ----------------------------------------------------------
void Recorder::setRenderTarget(TextureHandle color, TextureHandle depth)
{
	line("setRenderTarget #%u depth=#%u", color.id, depth.id);
	m_target.setRenderTarget(color, depth);
}
void Recorder::setRenderState(RenderState s, uint32_t v)
{
	const char *name = renderStateName(s);
	if (name)
		line("RS %s %u (%08x)", name, v, v);
	else
		line("RS %u %u (%08x)", unsigned(s), v, v);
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
	m_target.setTextureStageState(stage, s, v);
}
void Recorder::setTexture(uint32_t stage, TextureHandle t)
{
	line("setTexture %u #%u", stage, t.id);
	if (stage < MAX_TEXTURE_STAGES)
		m_impl->textures[stage] = t;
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
	m_target.setTransform(s, m);
}
void Recorder::setMaterial(const Material &m)
{
	m_impl->material = m;
	line("setMaterial %016llx", (unsigned long long)fnv1a64(&m, sizeof(m)));
	m_target.setMaterial(m);
}
void Recorder::setLight(uint32_t index, const Light &l)
{
	if (index < MAX_LIGHTS)
		m_impl->lights[index] = l;
	line("setLight %u type=%u %016llx", index, unsigned(l.type), (unsigned long long)fnv1a64(&l, sizeof(l)));
	m_target.setLight(index, l);
}
void Recorder::enableLight(uint32_t index, bool enable)
{
	if (index < MAX_LIGHTS)
		m_impl->lightEnabled[index] = enable;
	line("enableLight %u %d", index, int(enable));
	m_target.enableLight(index, enable);
}
void Recorder::setClipPlane(uint32_t index, const float p[4])
{
	line("setClipPlane %u %08x %08x %08x %08x", index, bits(p[0]), bits(p[1]), bits(p[2]), bits(p[3]));
	m_target.setClipPlane(index, p);
}
void Recorder::setViewport(const Viewport &v)
{
	line("setViewport %u %u %u %u %08x %08x", v.x, v.y, v.width, v.height, bits(v.minZ), bits(v.maxZ));
	m_target.setViewport(v);
}
void Recorder::setFvf(uint32_t fvf)
{
	m_impl->fvf = fvf;
	m_impl->vertexShader = ShaderHandle{ 0 };
	line("setFvf %x", fvf);
	m_target.setFvf(fvf);
}
void Recorder::setVertexShader(ShaderHandle s) { m_impl->vertexShader = s; line("setVertexShader #%u", s.id); m_target.setVertexShader(s); }
void Recorder::setPixelShader(ShaderHandle s) { m_impl->pixelShader = s; line("setPixelShader #%u", s.id); m_target.setPixelShader(s); }
void Recorder::setVertexShaderConstants(uint32_t reg, const float *d, uint32_t count)
{
	line("setVertexShaderConstants %u %u %016llx", reg, count, (unsigned long long)fnv1a64(d, size_t(count) * 16));
	m_target.setVertexShaderConstants(reg, d, count);
}
void Recorder::setPixelShaderConstants(uint32_t reg, const float *d, uint32_t count)
{
	line("setPixelShaderConstants %u %u %016llx", reg, count, (unsigned long long)fnv1a64(d, size_t(count) * 16));
	m_target.setPixelShaderConstants(reg, d, count);
}
void Recorder::setStreamSource(uint32_t stream, BufferHandle b, uint32_t stride)
{
	if (stream == 0)
		m_impl->stream = b, m_impl->stride = stride;
	line("setStreamSource %u #%u stride=%u", stream, b.id, stride);
	m_target.setStreamSource(stream, b, stride);
}
void Recorder::setIndices(BufferHandle b, uint32_t base)
{
	m_impl->indices = b;
	m_impl->baseVertex = base;
	line("setIndices #%u base=%u", b.id, base);
	m_target.setIndices(b, base);
}

// --- Drawing ---------------------------------------------------------------------
void Recorder::clear(uint32_t flags, uint32_t color, float z, uint32_t stencil, const Rect *rects, uint32_t count)
{
	line("clear flags=%x color=%08x z=%08x stencil=%u rects=%u", flags, color, bits(z), stencil, rects ? count : 0);
	m_target.clear(flags, color, z, stencil, rects, count);
}

void Recorder::recordDraw(PrimitiveType type, uint32_t count, bool indexed, bool userPointer, uint64_t geometryDigest)
{
	DrawRecord r = {};
	r.sequence = uint32_t(m_lines.size() - 1);
	r.type = type;
	r.primitiveCount = count;
	const uint64_t vertices = primitiveVertexCount(type, count);
	r.vertexCount = vertices > 0xffffffffu ? 0xffffffffu : uint32_t(vertices);
	r.indexed = indexed;
	r.userPointer = userPointer;
	r.fvf = m_impl->vertexShader.valid() ? 0 : m_impl->fvf;
	r.vertexShader = m_impl->vertexShader;
	r.pixelShader = m_impl->pixelShader;
	std::memcpy(r.textures, m_impl->textures, sizeof(r.textures));
	r.renderTarget = m_target.renderTarget();
	for (uint32_t s = 0; s < RS_COUNT; ++s)
		r.renderStates[s] = m_target.renderState(RenderState(s));
	for (uint32_t st = 0; st < MAX_TEXTURE_STAGES; ++st)
		for (uint32_t s = 0; s < TSS_COUNT; ++s)
			r.stageStates[st][s] = m_target.textureStageState(st, TextureStageState(s));
	uint64_t h = fnv1a64(r.renderStates, sizeof(r.renderStates));
	h = fnv1a64(r.stageStates, sizeof(r.stageStates), h);
	h = fnv1a64(r.textures, sizeof(r.textures), h);
	static const TransformState transforms[] = { TS_WORLD, TS_VIEW, TS_PROJECTION, TransformState(16), TransformState(17),
		TransformState(18), TransformState(19), TransformState(20), TransformState(21), TransformState(22), TransformState(23) };
	for (TransformState t : transforms)
	{
		const Matrix4 m = m_target.transform(t);
		h = fnv1a64(&m, sizeof(m), h);
	}
	h = fnv1a64(&m_impl->material, sizeof(m_impl->material), h);
	for (uint32_t i = 0; i < MAX_LIGHTS; ++i)
		if (m_impl->lightEnabled[i])
			h = fnv1a64(&m_impl->lights[i], sizeof(Light), h);
	const Viewport vp = m_target.viewport();
	h = fnv1a64(&vp, sizeof(vp), h);
	h = fnv1a64(&r.fvf, sizeof(r.fvf), h);
	h = fnv1a64(&r.renderTarget, sizeof(r.renderTarget), h);
	r.stateDigest = h;
	r.geometryDigest = geometryDigest;
	m_draws.push_back(r);
}

void Recorder::drawPrimitive(PrimitiveType type, uint32_t startVertex, uint32_t count)
{
	uint64_t g = 0;
	const uint64_t n = primitiveVertexCount(type, count);
	const uint64_t offset = uint64_t(startVertex) * m_impl->stride, bytes = n * m_impl->stride;
	if (m_impl->stream.valid() && m_impl->stride && n && offset <= 0xffffffffu && bytes <= 0xffffffffu)
		if (const void *p = m_target.lockBuffer(m_impl->stream, uint32_t(offset), uint32_t(bytes), LOCK_READONLY))
		{
			g = fnv1a64(p, size_t(bytes));
			m_target.unlockBuffer(m_impl->stream);
		}
	line("drawPrimitive %s start=%u count=%u fvf=%x vb=#%u stride=%u geometry=%016llx", primitiveTypeName(type), startVertex, count,
		m_impl->fvf, m_impl->stream.id, m_impl->stride, (unsigned long long)g);
	recordDraw(type, count, false, false, g);
	line("  state=%016llx", (unsigned long long)m_draws.back().stateDigest);
	m_target.drawPrimitive(type, startVertex, count);
}

void Recorder::drawIndexedPrimitive(PrimitiveType type, uint32_t minIndex, uint32_t vertexCount, uint32_t startIndex, uint32_t count)
{
	uint64_t g = 0xcbf29ce484222325ull;
	const uint64_t n = primitiveVertexCount(type, count);
	const BufferDesc ibd = m_target.bufferDesc(m_impl->indices);
	const unsigned isz = ibd.kind == BufferKind::Index32 ? 4 : 2;
	const uint64_t indexOffset = uint64_t(startIndex) * isz, indexBytes = n * isz;
	if (m_impl->indices.valid() && n && indexOffset <= 0xffffffffu && indexBytes <= 0xffffffffu)
		if (const void *p = m_target.lockBuffer(m_impl->indices, uint32_t(indexOffset), uint32_t(indexBytes), LOCK_READONLY))
		{
			g = fnv1a64(p, size_t(indexBytes), g);
			m_target.unlockBuffer(m_impl->indices);
		}
	const uint64_t vertexOffset = (uint64_t(m_impl->baseVertex) + minIndex) * m_impl->stride;
	const uint64_t vertexBytes = uint64_t(vertexCount) * m_impl->stride;
	if (m_impl->stream.valid() && m_impl->stride && vertexCount && vertexOffset <= 0xffffffffu && vertexBytes <= 0xffffffffu)
		if (const void *p = m_target.lockBuffer(m_impl->stream, uint32_t(vertexOffset), uint32_t(vertexBytes), LOCK_READONLY))
		{
			g = fnv1a64(p, size_t(vertexBytes), g);
			m_target.unlockBuffer(m_impl->stream);
		}
	line("drawIndexedPrimitive %s min=%u vertices=%u start=%u count=%u fvf=%x vb=#%u stride=%u ib=#%u base=%u geometry=%016llx",
		primitiveTypeName(type), minIndex, vertexCount, startIndex, count, m_impl->fvf, m_impl->stream.id, m_impl->stride,
		m_impl->indices.id, m_impl->baseVertex, (unsigned long long)g);
	recordDraw(type, count, true, false, g);
	line("  state=%016llx", (unsigned long long)m_draws.back().stateDigest);
	m_target.drawIndexedPrimitive(type, minIndex, vertexCount, startIndex, count);
}

void Recorder::drawPrimitiveUP(PrimitiveType type, uint32_t count, const void *vertices, uint32_t stride)
{
	// The caller's memory, as much as the draw may consume: nothing for a
	// count the device refuses.
	const uint64_t g = vertices && count <= m_target.caps().maxPrimitiveCount
		? fnv1a64(vertices, size_t(primitiveVertexCount(type, count)) * stride) : 0;
	line("drawPrimitiveUP %s count=%u fvf=%x stride=%u geometry=%016llx", primitiveTypeName(type), count, m_impl->fvf, stride,
		(unsigned long long)g);
	recordDraw(type, count, false, true, g);
	line("  state=%016llx", (unsigned long long)m_draws.back().stateDigest);
	// D3D8 unbinds stream 0 after a UP draw.
	m_impl->stream = BufferHandle{ 0 };
	m_impl->stride = 0;
	m_target.drawPrimitiveUP(type, count, vertices, stride);
}

} // namespace rb
