// A test device that drives several rb::Devices with the same calls: a
// primary (whose answers the caller gets: handles, locks, results) and
// secondaries (each called the same way, its answers compared with the
// primary's). The engine's frame through the D3D8 shim then runs on a GL
// device and on the software reference device at once, and each image can be
// compared pixel against pixel (ww3d2_render.cpp --gl, the W3DDisplay test).
//
// Locks: the caller writes through the primary's pointer; at the unlock the
// locked region (rows of the level's format, whole 4x4 blocks for DXT; a
// buffer's locked bytes) is copied into each secondary's lock before it is
// unlocked, unless the lock was READONLY. The backends keep the same CPU
// storage layout (GL.h: "every texture level and buffer has CPU storage in
// its rb format"), so the copy is the caller's write. Locks may be taken and
// released on another thread (WW3D's texture loader): the lock table is
// guarded.
//
// A secondary may be a NudgedDevice: a software device whose draws read
// their 2-D texture coordinates moved by (DU, DV) (a texture transform
// applied around each draw on stages that have none) and whose mip level of
// detail is biased by BIAS: the images that identify texel-boundary and
// level-boundary ties (renderer-backend-design.md, section 11: a pixel may
// differ beyond the tolerance only where a nudged software image changes and
// the GL pixel is within the tolerance of it).
//
// Answer mismatches (a handle, a lock's success or pitch, a copy, a read, a
// reset, and every getter whose answer does not depend on the backend) are
// counted and their first lines kept: a test requires none. The getters
// compared: renderState, textureStageState, transform, viewport,
// backBuffer, depthBuffer, renderTarget, depthStencil, textureDesc,
// textureLevels, levelExtent, bufferDesc, status. Exempt, answered by the
// primary alone (they differ between backends by design): adapterIdentity,
// caps, displayModeCount / displayMode / currentDisplayMode,
// supportsFormat / supportsDepthFormat (the driver's identity and caps) and
// availableTextureMemory (each device's own budget); status where the
// primary reports a lost or not-reset device and a secondary does not (a
// context loss is the GL device's own: the software devices have none;
// ww3d2_render.cpp --window loses GL's on purpose). A secondary reporting a
// loss the primary does not is a mismatch.

#pragma once

#include "RenderBackend/Device.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace rb_mirror
{

/// Forwards every call to TARGET (a base for decorators).
class ForwardingDevice : public rb::Device
{
public:
	explicit ForwardingDevice(rb::Device &target) : m_t(target) {}
	rb::Device &target() const { return m_t; }

	const rb::AdapterIdentity &adapterIdentity() const override { return m_t.adapterIdentity(); }
	const rb::Caps &caps() const override { return m_t.caps(); }
	unsigned displayModeCount() const override { return m_t.displayModeCount(); }
	rb::DisplayMode displayMode(unsigned i) const override { return m_t.displayMode(i); }
	rb::DisplayMode currentDisplayMode() const override { return m_t.currentDisplayMode(); }
	bool supportsFormat(rb::Format f, uint32_t u, rb::TextureType t) const override { return m_t.supportsFormat(f, u, t); }
	bool supportsDepthFormat(rb::DepthFormat f) const override { return m_t.supportsDepthFormat(f); }
	bool reset(const rb::PresentParams &p) override { return m_t.reset(p); }
	rb::DeviceStatus status() override { return m_t.status(); }
	void beginScene() override { m_t.beginScene(); }
	void endScene() override { m_t.endScene(); }
	void present() override { m_t.present(); }
	void setGammaRamp(const rb::GammaRamp &r) override { m_t.setGammaRamp(r); }
	uint32_t availableTextureMemory() const override { return m_t.availableTextureMemory(); }
	void evictManagedResources() override { m_t.evictManagedResources(); }
	rb::TextureHandle createTexture(const rb::TextureDesc &d) override { return m_t.createTexture(d); }
	void destroyTexture(rb::TextureHandle h) override { m_t.destroyTexture(h); }
	rb::TextureDesc textureDesc(rb::TextureHandle h) const override { return m_t.textureDesc(h); }
	uint32_t textureLevels(rb::TextureHandle h) const override { return m_t.textureLevels(h); }
	rb::Box levelExtent(rb::TextureHandle h, uint32_t l) const override { return m_t.levelExtent(h, l); }
	rb::LockedBox lockTexture(rb::TextureHandle h, uint32_t l, uint32_t f, const rb::Box *r, uint32_t fl) override { return m_t.lockTexture(h, l, f, r, fl); }
	void unlockTexture(rb::TextureHandle h, uint32_t l, uint32_t f) override { m_t.unlockTexture(h, l, f); }
	bool copyTexture(rb::TextureHandle s, uint32_t sl, const rb::Rect *sr, rb::TextureHandle d, uint32_t dl, int32_t x, int32_t y) override
	{
		return m_t.copyTexture(s, sl, sr, d, dl, x, y);
	}
	void setTextureLod(rb::TextureHandle h, uint32_t lod) override { m_t.setTextureLod(h, lod); }
	rb::BufferHandle createBuffer(const rb::BufferDesc &d) override { return m_t.createBuffer(d); }
	void destroyBuffer(rb::BufferHandle h) override { m_t.destroyBuffer(h); }
	rb::BufferDesc bufferDesc(rb::BufferHandle h) const override { return m_t.bufferDesc(h); }
	void *lockBuffer(rb::BufferHandle h, uint32_t o, uint32_t s, uint32_t f) override { return m_t.lockBuffer(h, o, s, f); }
	void unlockBuffer(rb::BufferHandle h) override { m_t.unlockBuffer(h); }
	rb::ShaderHandle createVertexShader(const uint32_t *d, uint32_t dn, const uint32_t *f, uint32_t fn) override { return m_t.createVertexShader(d, dn, f, fn); }
	rb::ShaderHandle createPixelShader(const uint32_t *f, uint32_t fn) override { return m_t.createPixelShader(f, fn); }
	void destroyShader(rb::ShaderHandle h) override { m_t.destroyShader(h); }
	rb::TextureHandle backBuffer() const override { return m_t.backBuffer(); }
	rb::TextureHandle depthBuffer() const override { return m_t.depthBuffer(); }
	void setRenderTarget(rb::TextureHandle c, rb::TextureHandle d) override { m_t.setRenderTarget(c, d); }
	rb::TextureHandle renderTarget() const override { return m_t.renderTarget(); }
	rb::TextureHandle depthStencil() const override { return m_t.depthStencil(); }
	bool readPixels(rb::TextureHandle h, uint8_t *rgba, uint32_t w, uint32_t hh) override { return m_t.readPixels(h, rgba, w, hh); }
	void setRenderState(rb::RenderState s, uint32_t v) override { m_t.setRenderState(s, v); }
	uint32_t renderState(rb::RenderState s) const override { return m_t.renderState(s); }
	void setTextureStageState(uint32_t st, rb::TextureStageState s, uint32_t v) override { m_t.setTextureStageState(st, s, v); }
	uint32_t textureStageState(uint32_t st, rb::TextureStageState s) const override { return m_t.textureStageState(st, s); }
	void setTexture(uint32_t st, rb::TextureHandle h) override { m_t.setTexture(st, h); }
	void setTransform(rb::TransformState s, const rb::Matrix4 &m) override { m_t.setTransform(s, m); }
	rb::Matrix4 transform(rb::TransformState s) const override { return m_t.transform(s); }
	void setMaterial(const rb::Material &m) override { m_t.setMaterial(m); }
	void setLight(uint32_t i, const rb::Light &l) override { m_t.setLight(i, l); }
	void enableLight(uint32_t i, bool e) override { m_t.enableLight(i, e); }
	void setClipPlane(uint32_t i, const float p[4]) override { m_t.setClipPlane(i, p); }
	void setViewport(const rb::Viewport &v) override { m_t.setViewport(v); }
	rb::Viewport viewport() const override { return m_t.viewport(); }
	void setFvf(uint32_t f) override { m_t.setFvf(f); }
	void setVertexShader(rb::ShaderHandle h) override { m_t.setVertexShader(h); }
	void setPixelShader(rb::ShaderHandle h) override { m_t.setPixelShader(h); }
	void setVertexShaderConstants(uint32_t r, const float *d, uint32_t c) override { m_t.setVertexShaderConstants(r, d, c); }
	void setPixelShaderConstants(uint32_t r, const float *d, uint32_t c) override { m_t.setPixelShaderConstants(r, d, c); }
	void setStreamSource(uint32_t s, rb::BufferHandle h, uint32_t stride) override { m_t.setStreamSource(s, h, stride); }
	void setIndices(rb::BufferHandle h, uint32_t b) override { m_t.setIndices(h, b); }
	void clear(uint32_t f, uint32_t c, float z, uint32_t s, const rb::Rect *r, uint32_t n) override { m_t.clear(f, c, z, s, r, n); }
	void drawPrimitive(rb::PrimitiveType t, uint32_t s, uint32_t n) override { m_t.drawPrimitive(t, s, n); }
	void drawIndexedPrimitive(rb::PrimitiveType t, uint32_t mi, uint32_t vc, uint32_t si, uint32_t n) override
	{
		m_t.drawIndexedPrimitive(t, mi, vc, si, n);
	}
	void drawPrimitiveUP(rb::PrimitiveType t, uint32_t n, const void *v, uint32_t stride) override { m_t.drawPrimitiveUP(t, n, v, stride); }

private:
	rb::Device &m_t;
};

/// A device (owned) whose draws sample with their 2-D texture coordinates
/// moved by (DU, DV) on every stage without a texture transform of its own,
/// and with the mip level of detail biased by BIAS more: the tie images.
class NudgedDevice : public ForwardingDevice
{
public:
	NudgedDevice(std::unique_ptr<rb::Device> owned, float du, float dv, float bias)
		: ForwardingDevice(*owned), m_owned(std::move(owned)), m_du(du), m_dv(dv), m_bias(bias)
	{
	}
	void setFvf(uint32_t f) override
	{
		m_fvf = f;
		ForwardingDevice::setFvf(f);
	}
	void setVertexShader(rb::ShaderHandle h) override
	{
		m_fvf = 0;
		ForwardingDevice::setVertexShader(h);
	}
	void drawPrimitive(rb::PrimitiveType t, uint32_t s, uint32_t n) override
	{
		Saved saved = apply();
		ForwardingDevice::drawPrimitive(t, s, n);
		restore(saved);
	}
	void drawIndexedPrimitive(rb::PrimitiveType t, uint32_t mi, uint32_t vc, uint32_t si, uint32_t n) override
	{
		Saved saved = apply();
		ForwardingDevice::drawIndexedPrimitive(t, mi, vc, si, n);
		restore(saved);
	}
	void drawPrimitiveUP(rb::PrimitiveType t, uint32_t n, const void *v, uint32_t stride) override
	{
		Saved saved = apply();
		ForwardingDevice::drawPrimitiveUP(t, n, v, stride);
		restore(saved);
	}

private:
	struct Saved
	{
		bool nudged[rb::MAX_TEXTURE_STAGES] = {};
		uint32_t ttff[rb::MAX_TEXTURE_STAGES] = {};
		rb::Matrix4 matrix[rb::MAX_TEXTURE_STAGES] = {};
		uint32_t bias[rb::MAX_TEXTURE_STAGES] = {};
	};
	Saved apply()
	{
		Saved s;
		rb::Device &t = target();
		const bool pretransformed = (m_fvf & rb::FVF_POSITION_MASK) == rb::FVF_XYZRHW;
		const unsigned sets = (m_fvf & rb::FVF_TEXCOUNT_MASK) >> rb::FVF_TEXCOUNT_SHIFT;
		for (uint32_t st = 0; st < rb::MAX_TEXTURE_STAGES; ++st)
		{
			s.bias[st] = t.textureStageState(st, rb::TSS_MIPMAPLODBIAS);
			if (m_bias != 0.0f)
			{
				float b;
				std::memcpy(&b, &s.bias[st], 4);
				b += m_bias;
				uint32_t bits;
				std::memcpy(&bits, &b, 4);
				t.setTextureStageState(st, rb::TSS_MIPMAPLODBIAS, bits);
			}
			// Texture transforms apply to untransformed vertices only; a
			// stage reading a 2-D set as it is gets the translation.
			const uint32_t tci = t.textureStageState(st, rb::TSS_TEXCOORDINDEX);
			s.ttff[st] = t.textureStageState(st, rb::TSS_TEXTURETRANSFORMFLAGS);
			if (m_fvf == 0 || pretransformed || (m_du == 0.0f && m_dv == 0.0f) || (tci >> 16) != 0 || (tci & 0xffff) >= sets
				|| rb::fvfTexCoordFloats(m_fvf, tci & 0xffff) != 2 || s.ttff[st] != rb::TTFF_DISABLE)
				continue;
			s.nudged[st] = true;
			s.matrix[st] = t.transform(rb::TransformState(rb::TS_TEXTURE0 + st));
			rb::Matrix4 m = rb::Matrix4::identity();
			m.m[2][0] = m_du;
			m.m[2][1] = m_dv;
			t.setTransform(rb::TransformState(rb::TS_TEXTURE0 + st), m);
			t.setTextureStageState(st, rb::TSS_TEXTURETRANSFORMFLAGS, rb::TTFF_COUNT2);
		}
		return s;
	}
	void restore(const Saved &s)
	{
		rb::Device &t = target();
		for (uint32_t st = 0; st < rb::MAX_TEXTURE_STAGES; ++st)
		{
			if (s.nudged[st])
			{
				t.setTextureStageState(st, rb::TSS_TEXTURETRANSFORMFLAGS, s.ttff[st]);
				t.setTransform(rb::TransformState(rb::TS_TEXTURE0 + st), s.matrix[st]);
			}
			if (m_bias != 0.0f)
				t.setTextureStageState(st, rb::TSS_MIPMAPLODBIAS, s.bias[st]);
		}
	}

	std::unique_ptr<rb::Device> m_owned;
	float m_du, m_dv, m_bias;
	uint32_t m_fvf = 0;
};

/// PRIMARY and SECONDARIES (owned) driven by the same calls.
class MirrorDevice : public rb::Device
{
public:
	MirrorDevice(std::unique_ptr<rb::Device> primary, std::vector<std::unique_ptr<rb::Device>> secondaries)
		: m_p(std::move(primary)), m_s(std::move(secondaries))
	{
	}
	rb::Device &primary() const { return *m_p; }
	size_t secondaryCount() const { return m_s.size(); }
	rb::Device &secondary(size_t i) const { return *m_s[i]; }
	uint32_t mismatches() const
	{
		std::lock_guard<std::mutex> g(m_mutex);
		return m_mismatches;
	}
	/// Writable locks of render targets unlocked: the primary's pixels
	/// (what GL drew, read back) were copied into the secondaries' targets,
	/// so their images are no longer independent there.
	uint32_t renderTargetCopies() const
	{
		std::lock_guard<std::mutex> g(m_mutex);
		return m_targetCopies;
	}
	std::vector<std::string> mismatchLines() const
	{
		std::lock_guard<std::mutex> g(m_mutex);
		return m_lines;
	}

	// Exempt (the header): the driver's identity, caps, modes and formats.
	const rb::AdapterIdentity &adapterIdentity() const override { return m_p->adapterIdentity(); }
	const rb::Caps &caps() const override { return m_p->caps(); }
	unsigned displayModeCount() const override { return m_p->displayModeCount(); }
	rb::DisplayMode displayMode(unsigned i) const override { return m_p->displayMode(i); }
	rb::DisplayMode currentDisplayMode() const override { return m_p->currentDisplayMode(); }
	bool supportsFormat(rb::Format f, uint32_t u, rb::TextureType t) const override { return m_p->supportsFormat(f, u, t); }
	bool supportsDepthFormat(rb::DepthFormat f) const override { return m_p->supportsDepthFormat(f); }
	bool reset(const rb::PresentParams &p) override
	{
		const bool r = m_p->reset(p);
		for (auto &s : m_s)
			expect(s->reset(p) == r, "reset");
		return r;
	}
	rb::DeviceStatus status() override
	{
		const rb::DeviceStatus p = m_p->status();
		for (auto &s : m_s)
		{
			const rb::DeviceStatus q = s->status();
			// The primary's own context loss is exempt (the header).
			if (q != p && !(p != rb::STATUS_OK && q == rb::STATUS_OK))
				expect(false, "status", unsigned(p), unsigned(q));
		}
		return p;
	}
	void beginScene() override { each([](rb::Device &d) { d.beginScene(); }); }
	void endScene() override { each([](rb::Device &d) { d.endScene(); }); }
	void present() override { each([](rb::Device &d) { d.present(); }); }
	void setGammaRamp(const rb::GammaRamp &r) override { each([&](rb::Device &d) { d.setGammaRamp(r); }); }
	// Exempt (the header): each device's own budget.
	uint32_t availableTextureMemory() const override { return m_p->availableTextureMemory(); }
	void evictManagedResources() override { each([](rb::Device &d) { d.evictManagedResources(); }); }

	rb::TextureHandle createTexture(const rb::TextureDesc &d) override
	{
		const rb::TextureHandle h = m_p->createTexture(d);
		for (auto &s : m_s)
			expect(s->createTexture(d).id == h.id, "createTexture handle");
		return h;
	}
	void destroyTexture(rb::TextureHandle h) override { each([&](rb::Device &d) { d.destroyTexture(h); }); }
	rb::TextureDesc textureDesc(rb::TextureHandle h) const override
	{
		return same(m_p->textureDesc(h), [&](const rb::Device &d) { return d.textureDesc(h); }, "textureDesc");
	}
	uint32_t textureLevels(rb::TextureHandle h) const override
	{
		return same(m_p->textureLevels(h), [&](const rb::Device &d) { return d.textureLevels(h); }, "textureLevels");
	}
	rb::Box levelExtent(rb::TextureHandle h, uint32_t l) const override
	{
		return same(m_p->levelExtent(h, l), [&](const rb::Device &d) { return d.levelExtent(h, l); }, "levelExtent");
	}
	rb::LockedBox lockTexture(rb::TextureHandle h, uint32_t l, uint32_t f, const rb::Box *r, uint32_t fl) override
	{
		TexLock lk;
		lk.p = m_p->lockTexture(h, l, f, r, fl);
		lk.flags = fl;
		const rb::Box whole = m_p->levelExtent(h, l);
		lk.region = r ? *r : whole;
		if (!r)
			lk.region.front = 0, lk.region.back = whole.back ? whole.back : 1;
		if (lk.region.back == 0)
			lk.region.back = 1;
		const rb::TextureDesc desc = m_p->textureDesc(h);
		lk.format = desc.format;
		lk.renderTarget = (desc.usage & rb::USAGE_RENDERTARGET) != 0;
		for (auto &s : m_s)
		{
			const rb::LockedBox b = s->lockTexture(h, l, f, r, fl);
			expect((b.data != nullptr) == (lk.p.data != nullptr) && (!b.data || (b.pitch == lk.p.pitch && b.slicePitch == lk.p.slicePitch)),
				"lockTexture result or pitch");
			lk.s.push_back(b);
		}
		if (lk.p.data)
		{
			std::lock_guard<std::mutex> g(m_mutex);
			m_texLocks[std::make_tuple(h.id, l, f)] = lk;
		}
		return lk.p;
	}
	void unlockTexture(rb::TextureHandle h, uint32_t l, uint32_t f) override
	{
		TexLock lk;
		bool known = false;
		{
			std::lock_guard<std::mutex> g(m_mutex);
			auto it = m_texLocks.find(std::make_tuple(h.id, l, f));
			if (it != m_texLocks.end())
			{
				lk = it->second;
				known = true;
				m_texLocks.erase(it);
			}
		}
		if (known && !(lk.flags & rb::LOCK_READONLY))
		{
			copyRegion(lk);
			if (lk.renderTarget)
			{
				std::lock_guard<std::mutex> g(m_mutex);
				++m_targetCopies;
			}
		}
		each([&](rb::Device &d) { d.unlockTexture(h, l, f); });
	}
	bool copyTexture(rb::TextureHandle s, uint32_t sl, const rb::Rect *sr, rb::TextureHandle d, uint32_t dl, int32_t x, int32_t y) override
	{
		const bool r = m_p->copyTexture(s, sl, sr, d, dl, x, y);
		for (auto &sec : m_s)
			expect(sec->copyTexture(s, sl, sr, d, dl, x, y) == r, "copyTexture");
		return r;
	}
	void setTextureLod(rb::TextureHandle h, uint32_t lod) override { each([&](rb::Device &d) { d.setTextureLod(h, lod); }); }
	rb::BufferHandle createBuffer(const rb::BufferDesc &d) override
	{
		const rb::BufferHandle h = m_p->createBuffer(d);
		for (auto &s : m_s)
			expect(s->createBuffer(d).id == h.id, "createBuffer handle");
		return h;
	}
	void destroyBuffer(rb::BufferHandle h) override { each([&](rb::Device &d) { d.destroyBuffer(h); }); }
	rb::BufferDesc bufferDesc(rb::BufferHandle h) const override
	{
		return same(m_p->bufferDesc(h), [&](const rb::Device &d) { return d.bufferDesc(h); }, "bufferDesc");
	}
	void *lockBuffer(rb::BufferHandle h, uint32_t o, uint32_t sz, uint32_t f) override
	{
		BufLock lk;
		lk.p = m_p->lockBuffer(h, o, sz, f);
		lk.flags = f;
		const rb::BufferDesc desc = m_p->bufferDesc(h);
		lk.size = sz ? sz : (o < desc.size ? desc.size - o : 0);
		for (auto &s : m_s)
		{
			void *q = s->lockBuffer(h, o, sz, f);
			expect((q != nullptr) == (lk.p != nullptr), "lockBuffer result");
			lk.s.push_back(q);
		}
		std::lock_guard<std::mutex> g(m_mutex);
		// Every lock is pushed, failed ones too: each unlockBuffer ends the
		// innermost one on every device alike.
		m_bufLocks[h.id].push_back(lk);
		return lk.p;
	}
	void unlockBuffer(rb::BufferHandle h) override
	{
		BufLock lk;
		bool known = false;
		{
			std::lock_guard<std::mutex> g(m_mutex);
			auto it = m_bufLocks.find(h.id);
			if (it != m_bufLocks.end() && !it->second.empty())
			{
				lk = it->second.back();
				it->second.pop_back();
				known = true;
			}
		}
		if (known && lk.p && !(lk.flags & rb::LOCK_READONLY))
			for (void *q : lk.s)
				if (q)
					std::memcpy(q, lk.p, lk.size);
		each([&](rb::Device &d) { d.unlockBuffer(h); });
	}
	rb::ShaderHandle createVertexShader(const uint32_t *d, uint32_t dn, const uint32_t *f, uint32_t fn) override
	{
		const rb::ShaderHandle h = m_p->createVertexShader(d, dn, f, fn);
		for (auto &s : m_s)
			expect(s->createVertexShader(d, dn, f, fn).id == h.id, "createVertexShader handle");
		return h;
	}
	rb::ShaderHandle createPixelShader(const uint32_t *f, uint32_t fn) override
	{
		const rb::ShaderHandle h = m_p->createPixelShader(f, fn);
		for (auto &s : m_s)
			expect(s->createPixelShader(f, fn).id == h.id, "createPixelShader handle");
		return h;
	}
	void destroyShader(rb::ShaderHandle h) override { each([&](rb::Device &d) { d.destroyShader(h); }); }
	rb::TextureHandle backBuffer() const override
	{
		return same(m_p->backBuffer(), [](const rb::Device &d) { return d.backBuffer(); }, "backBuffer");
	}
	rb::TextureHandle depthBuffer() const override
	{
		return same(m_p->depthBuffer(), [](const rb::Device &d) { return d.depthBuffer(); }, "depthBuffer");
	}
	void setRenderTarget(rb::TextureHandle c, rb::TextureHandle d) override { each([&](rb::Device &x) { x.setRenderTarget(c, d); }); }
	rb::TextureHandle renderTarget() const override
	{
		return same(m_p->renderTarget(), [](const rb::Device &d) { return d.renderTarget(); }, "renderTarget");
	}
	rb::TextureHandle depthStencil() const override
	{
		return same(m_p->depthStencil(), [](const rb::Device &d) { return d.depthStencil(); }, "depthStencil");
	}
	bool readPixels(rb::TextureHandle h, uint8_t *rgba, uint32_t w, uint32_t hh) override
	{
		// The secondaries read the same (each records it, if recorded) into
		// images of their own: lastRead(i).
		const bool r = m_p->readPixels(h, rgba, w, hh);
		m_read.resize(m_s.size());
		for (size_t i = 0; i < m_s.size(); ++i)
		{
			m_read[i].assign(size_t(w) * hh * 4, 0);
			expect(m_s[i]->readPixels(h, m_read[i].data(), w, hh) == r, "readPixels");
		}
		return r;
	}
	/// What secondary I read at the last readPixels.
	const std::vector<uint8_t> &lastRead(size_t i) const { return m_read.at(i); }
	void setRenderState(rb::RenderState s, uint32_t v) override { each([&](rb::Device &d) { d.setRenderState(s, v); }); }
	uint32_t renderState(rb::RenderState s) const override
	{
		return same(m_p->renderState(s), [&](const rb::Device &d) { return d.renderState(s); }, "renderState", unsigned(s));
	}
	void setTextureStageState(uint32_t st, rb::TextureStageState s, uint32_t v) override { each([&](rb::Device &d) { d.setTextureStageState(st, s, v); }); }
	uint32_t textureStageState(uint32_t st, rb::TextureStageState s) const override
	{
		return same(m_p->textureStageState(st, s), [&](const rb::Device &d) { return d.textureStageState(st, s); }, "textureStageState",
			st * 1000 + unsigned(s));
	}
	void setTexture(uint32_t st, rb::TextureHandle h) override { each([&](rb::Device &d) { d.setTexture(st, h); }); }
	void setTransform(rb::TransformState s, const rb::Matrix4 &m) override { each([&](rb::Device &d) { d.setTransform(s, m); }); }
	rb::Matrix4 transform(rb::TransformState s) const override
	{
		return same(m_p->transform(s), [&](const rb::Device &d) { return d.transform(s); }, "transform", unsigned(s));
	}
	void setMaterial(const rb::Material &m) override { each([&](rb::Device &d) { d.setMaterial(m); }); }
	void setLight(uint32_t i, const rb::Light &l) override { each([&](rb::Device &d) { d.setLight(i, l); }); }
	void enableLight(uint32_t i, bool e) override { each([&](rb::Device &d) { d.enableLight(i, e); }); }
	void setClipPlane(uint32_t i, const float p[4]) override { each([&](rb::Device &d) { d.setClipPlane(i, p); }); }
	void setViewport(const rb::Viewport &v) override { each([&](rb::Device &d) { d.setViewport(v); }); }
	rb::Viewport viewport() const override
	{
		return same(m_p->viewport(), [](const rb::Device &d) { return d.viewport(); }, "viewport");
	}
	void setFvf(uint32_t f) override { each([&](rb::Device &d) { d.setFvf(f); }); }
	void setVertexShader(rb::ShaderHandle h) override { each([&](rb::Device &d) { d.setVertexShader(h); }); }
	void setPixelShader(rb::ShaderHandle h) override { each([&](rb::Device &d) { d.setPixelShader(h); }); }
	void setVertexShaderConstants(uint32_t r, const float *d, uint32_t c) override { each([&](rb::Device &x) { x.setVertexShaderConstants(r, d, c); }); }
	void setPixelShaderConstants(uint32_t r, const float *d, uint32_t c) override { each([&](rb::Device &x) { x.setPixelShaderConstants(r, d, c); }); }
	void setStreamSource(uint32_t s, rb::BufferHandle h, uint32_t stride) override { each([&](rb::Device &d) { d.setStreamSource(s, h, stride); }); }
	void setIndices(rb::BufferHandle h, uint32_t b) override { each([&](rb::Device &d) { d.setIndices(h, b); }); }
	void clear(uint32_t f, uint32_t c, float z, uint32_t s, const rb::Rect *r, uint32_t n) override { each([&](rb::Device &d) { d.clear(f, c, z, s, r, n); }); }
	void drawPrimitive(rb::PrimitiveType t, uint32_t s, uint32_t n) override { each([&](rb::Device &d) { d.drawPrimitive(t, s, n); }); }
	void drawIndexedPrimitive(rb::PrimitiveType t, uint32_t mi, uint32_t vc, uint32_t si, uint32_t n) override
	{
		each([&](rb::Device &d) { d.drawIndexedPrimitive(t, mi, vc, si, n); });
	}
	void drawPrimitiveUP(rb::PrimitiveType t, uint32_t n, const void *v, uint32_t stride) override
	{
		each([&](rb::Device &d) { d.drawPrimitiveUP(t, n, v, stride); });
	}

private:
	struct TexLock
	{
		rb::LockedBox p = { nullptr, 0, 0 };
		std::vector<rb::LockedBox> s;
		rb::Box region = {};
		rb::Format format = rb::FMT_UNKNOWN;
		uint32_t flags = 0;
		bool renderTarget = false;
	};
	struct BufLock
	{
		void *p = nullptr;
		std::vector<void *> s;
		uint32_t size = 0, flags = 0;
	};

	template <class F> void each(F f)
	{
		f(*m_p);
		for (auto &s : m_s)
			f(*s);
	}
	void expect(bool ok, const char *what) const
	{
		if (ok)
			return;
		std::lock_guard<std::mutex> g(m_mutex);
		if (m_lines.size() < 32)
			m_lines.push_back(what);
		++m_mismatches;
	}
	/// A mismatch line with the primary's and the secondary's values (their
	/// first 32 bits) and an argument (a state's number).
	void expect(bool ok, const char *what, unsigned primary, unsigned secondary, long argument = -1) const
	{
		if (ok)
			return;
		char line[160];
		if (argument >= 0)
			std::snprintf(line, sizeof(line), "%s(%ld): primary %u (0x%x), secondary %u (0x%x)", what, argument, primary, primary, secondary,
				secondary);
		else
			std::snprintf(line, sizeof(line), "%s: primary %u (0x%x), secondary %u (0x%x)", what, primary, primary, secondary, secondary);
		std::lock_guard<std::mutex> g(m_mutex);
		if (m_lines.size() < 32)
			m_lines.push_back(line);
		++m_mismatches;
	}
	template <class T> static unsigned first32(const T &v)
	{
		unsigned u = 0;
		std::memcpy(&u, &v, sizeof(v) < sizeof(u) ? sizeof(v) : sizeof(u));
		return u;
	}
	/// VALUE, the primary's answer, compared with each secondary's (ASK);
	/// the backend-independent answers are plain data: compared bytewise.
	template <class T, class F> T same(const T &value, F ask, const char *what, long argument = -1) const
	{
		for (const auto &s : m_s)
		{
			const T q = ask(*s);
			if (std::memcmp(&q, &value, sizeof(T)) != 0)
			{
				unsigned at = 0;	// the first differing 32-bit word
				for (size_t i = 0; i + 4 <= sizeof(T); i += 4)
					if (std::memcmp(reinterpret_cast<const char *>(&q) + i, reinterpret_cast<const char *>(&value) + i, 4) != 0)
					{
						at = unsigned(i);
						break;
					}
				unsigned a = 0, b = 0;
				if (sizeof(T) >= 4)
				{
					std::memcpy(&a, reinterpret_cast<const char *>(&value) + at, 4);
					std::memcpy(&b, reinterpret_cast<const char *>(&q) + at, 4);
				}
				else
					a = first32(value), b = first32(q);
				expect(false, what, a, b, argument);
			}
		}
		return value;
	}
	/// The locked region's rows of the primary's storage into each secondary's.
	void copyRegion(const TexLock &lk)
	{
		const unsigned bytes = rb::formatBytes(lk.format);
		if (bytes == 0)
		{
			expect(false, "unlockTexture of a format the mirror cannot copy");
			return;
		}
		const bool blocks = rb::formatIsCompressed(lk.format);
		const uint32_t unit = blocks ? 4 : 1;
		const uint32_t cols = (lk.region.right - lk.region.left + unit - 1) / unit;
		const uint32_t rows = (lk.region.bottom - lk.region.top + unit - 1) / unit;
		const uint32_t slices = lk.region.back - lk.region.front;
		const size_t rowBytes = size_t(cols) * bytes;
		for (const rb::LockedBox &b : lk.s)
		{
			if (!b.data)
				continue;
			for (uint32_t z = 0; z < slices; ++z)
				for (uint32_t y = 0; y < rows; ++y)
					std::memcpy(static_cast<uint8_t *>(b.data) + size_t(z) * b.slicePitch + size_t(y) * b.pitch,
						static_cast<const uint8_t *>(lk.p.data) + size_t(z) * lk.p.slicePitch + size_t(y) * lk.p.pitch, rowBytes);
		}
	}

	std::unique_ptr<rb::Device> m_p;
	std::vector<std::unique_ptr<rb::Device>> m_s;
	mutable std::mutex m_mutex;
	std::map<std::tuple<uint32_t, uint32_t, uint32_t>, TexLock> m_texLocks;
	std::map<uint32_t, std::vector<BufLock>> m_bufLocks;
	std::vector<std::vector<uint8_t>> m_read;
	mutable uint32_t m_mismatches = 0;
	uint32_t m_targetCopies = 0;
	mutable std::vector<std::string> m_lines;
};

} // namespace rb_mirror
