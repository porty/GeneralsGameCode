// The mirror device (render_mirror.h) compares every backend-independent
// getter's answer across its devices (batch 37b; Astra's and Fable's review
// of batch 37: the getters were the primary's alone, and a secondary
// answering renderState(ZENABLE) with 0xdeadbeef after it was set to 1 gave
// no mismatch). Software devices only: a primary, an honest secondary and a
// lying one (a ForwardingDevice that changes one getter's answer), for each
// getter in turn; the exempt getters (the driver's identity, caps, modes,
// formats, memory) and the primary's own context loss give none.

#include "render_mirror.h"
#include "RenderBackend/Software.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

enum Lie
{
	LIE_NONE,
	LIE_RENDER_STATE,
	LIE_STAGE_STATE,
	LIE_TRANSFORM,
	LIE_VIEWPORT,
	LIE_BACK_BUFFER,
	LIE_DEPTH_BUFFER,
	LIE_RENDER_TARGET,
	LIE_DEPTH_STENCIL,
	LIE_TEXTURE_DESC,
	LIE_TEXTURE_LEVELS,
	LIE_LEVEL_EXTENT,
	LIE_BUFFER_DESC,
	LIE_STATUS_LOST,
	LIE_EXEMPT,	// different identity, caps, modes, formats and memory: no mismatch
	LIE_COUNT
};

const char *const kLieNames[LIE_COUNT] = { "none", "renderState", "textureStageState", "transform", "viewport", "backBuffer", "depthBuffer",
	"renderTarget", "depthStencil", "textureDesc", "textureLevels", "levelExtent", "bufferDesc", "status", "exempt getters" };

/// A device answering one getter wrongly.
class LyingDevice : public rb_mirror::ForwardingDevice
{
public:
	LyingDevice(std::unique_ptr<rb::Device> owned, Lie lie) : ForwardingDevice(*owned), m_owned(std::move(owned)), m_lie(lie) {}

	uint32_t renderState(rb::RenderState s) const override
	{
		const uint32_t v = ForwardingDevice::renderState(s);
		return m_lie == LIE_RENDER_STATE && s == rb::RS_ZENABLE ? 0xdeadbeefu : v;
	}
	uint32_t textureStageState(uint32_t st, rb::TextureStageState s) const override
	{
		const uint32_t v = ForwardingDevice::textureStageState(st, s);
		return m_lie == LIE_STAGE_STATE && st == 1 ? v + 1 : v;
	}
	rb::Matrix4 transform(rb::TransformState s) const override
	{
		rb::Matrix4 m = ForwardingDevice::transform(s);
		if (m_lie == LIE_TRANSFORM)
			m.m[3][2] += 0.5f;
		return m;
	}
	rb::Viewport viewport() const override
	{
		rb::Viewport v = ForwardingDevice::viewport();
		if (m_lie == LIE_VIEWPORT)
			v.maxZ = 0.5f;
		return v;
	}
	rb::TextureHandle backBuffer() const override { return shift(ForwardingDevice::backBuffer(), LIE_BACK_BUFFER); }
	rb::TextureHandle depthBuffer() const override { return shift(ForwardingDevice::depthBuffer(), LIE_DEPTH_BUFFER); }
	rb::TextureHandle renderTarget() const override { return shift(ForwardingDevice::renderTarget(), LIE_RENDER_TARGET); }
	rb::TextureHandle depthStencil() const override { return shift(ForwardingDevice::depthStencil(), LIE_DEPTH_STENCIL); }
	rb::TextureDesc textureDesc(rb::TextureHandle h) const override
	{
		rb::TextureDesc d = ForwardingDevice::textureDesc(h);
		if (m_lie == LIE_TEXTURE_DESC)
			d.pool = rb::POOL_SYSTEMMEM;
		return d;
	}
	uint32_t textureLevels(rb::TextureHandle h) const override
	{
		return ForwardingDevice::textureLevels(h) + (m_lie == LIE_TEXTURE_LEVELS ? 1 : 0);
	}
	rb::Box levelExtent(rb::TextureHandle h, uint32_t l) const override
	{
		rb::Box b = ForwardingDevice::levelExtent(h, l);
		if (m_lie == LIE_LEVEL_EXTENT)
			b.right += 1;
		return b;
	}
	rb::BufferDesc bufferDesc(rb::BufferHandle h) const override
	{
		rb::BufferDesc d = ForwardingDevice::bufferDesc(h);
		if (m_lie == LIE_BUFFER_DESC)
			d.fvf ^= rb::FVF_DIFFUSE;
		return d;
	}
	rb::DeviceStatus status() override { return m_lie == LIE_STATUS_LOST ? rb::STATUS_LOST : ForwardingDevice::status(); }
	const rb::AdapterIdentity &adapterIdentity() const override { return m_lie == LIE_EXEMPT ? m_identity : ForwardingDevice::adapterIdentity(); }
	const rb::Caps &caps() const override { return m_lie == LIE_EXEMPT ? m_caps : ForwardingDevice::caps(); }
	unsigned displayModeCount() const override { return ForwardingDevice::displayModeCount() + (m_lie == LIE_EXEMPT ? 1 : 0); }
	rb::DisplayMode currentDisplayMode() const override
	{
		rb::DisplayMode m = ForwardingDevice::currentDisplayMode();
		if (m_lie == LIE_EXEMPT)
			m.refreshRate += 1;
		return m;
	}
	bool supportsFormat(rb::Format f, uint32_t u, rb::TextureType t) const override
	{
		return m_lie == LIE_EXEMPT ? !ForwardingDevice::supportsFormat(f, u, t) : ForwardingDevice::supportsFormat(f, u, t);
	}
	uint32_t availableTextureMemory() const override { return ForwardingDevice::availableTextureMemory() + (m_lie == LIE_EXEMPT ? 4096 : 0); }

private:
	rb::TextureHandle shift(rb::TextureHandle h, Lie when) const
	{
		if (m_lie == when)
			h.id += 100;
		return h;
	}
	std::unique_ptr<rb::Device> m_owned;
	Lie m_lie;
	rb::AdapterIdentity m_identity = {};
	rb::Caps m_caps = {};
};

std::unique_ptr<rb::Device> software()
{
	return rb::createSoftwareDevice(32, 32);
}

/// A mirror of a software primary (lying with PRIMARYLIE), an honest
/// software secondary and one lying with LIE; every getter asked once.
uint32_t run(Lie lie, Lie primaryLie, std::vector<std::string> &lines)
{
	std::vector<std::unique_ptr<rb::Device>> secondaries;
	secondaries.push_back(software());
	secondaries.push_back(std::unique_ptr<rb::Device>(new LyingDevice(software(), lie)));
	rb_mirror::MirrorDevice m(std::unique_ptr<rb::Device>(new LyingDevice(software(), primaryLie)), std::move(secondaries));
	m.setRenderState(rb::RS_ZENABLE, 1);
	m.setTextureStageState(1, rb::TSS_COLOROP, 4);
	rb::Matrix4 world = rb::Matrix4::identity();
	world.m[3][0] = 2.0f;
	m.setTransform(rb::TS_WORLD, world);
	const rb::Viewport vp = { 0, 0, 16, 16, 0.0f, 1.0f };
	m.setViewport(vp);
	rb::TextureDesc td = {};
	td.type = rb::TextureType::Texture2D;
	td.width = td.height = 8;
	td.depth = 1;
	td.levels = 0;
	td.format = rb::FMT_A8R8G8B8;
	td.pool = rb::POOL_MANAGED;
	const rb::TextureHandle tex = m.createTexture(td);
	rb::BufferDesc bd = {};
	bd.kind = rb::BufferKind::Vertex;
	bd.size = 64;
	bd.fvf = rb::FVF_XYZ | rb::FVF_DIFFUSE;
	bd.pool = rb::POOL_MANAGED;
	const rb::BufferHandle buf = m.createBuffer(bd);
	const uint32_t before = m.mismatches();
	// Every getter, through the mirror.
	m.renderState(rb::RS_ZENABLE);
	m.textureStageState(1, rb::TSS_COLOROP);
	m.transform(rb::TS_WORLD);
	m.viewport();
	m.backBuffer();
	m.depthBuffer();
	m.renderTarget();
	m.depthStencil();
	m.textureDesc(tex);
	m.textureLevels(tex);
	m.levelExtent(tex, 1);
	m.bufferDesc(buf);
	m.status();
	m.adapterIdentity();
	m.caps();
	m.displayModeCount();
	m.displayMode(0);
	m.currentDisplayMode();
	m.supportsFormat(rb::FMT_A8R8G8B8, 0, rb::TextureType::Texture2D);
	m.supportsDepthFormat(rb::ZFMT_D24S8);
	m.availableTextureMemory();
	lines = m.mismatchLines();
	return m.mismatches() - before;
}

} // namespace

int main()
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	std::vector<std::string> lines;
	const uint32_t none = run(LIE_NONE, LIE_NONE, lines);
	check(none == 0, "honest devices: every getter agrees (" + std::to_string(none) + " mismatches)");
	for (int lie = LIE_RENDER_STATE; lie < LIE_EXEMPT; ++lie)
	{
		const uint32_t n = run(Lie(lie), LIE_NONE, lines);
		const std::string first = lines.empty() ? std::string() : lines.front();
		check(n == 1 && first.rfind(kLieNames[lie], 0) == 0,
			std::string("a secondary answering ") + kLieNames[lie] + " wrongly is one mismatch: " + first);
	}
	// Astra's case, with the values in the line.
	run(LIE_RENDER_STATE, LIE_NONE, lines);
	check(!lines.empty() && lines.front() == "renderState(7): primary 1 (0x1), secondary 3735928559 (0xdeadbeef)",
		"renderState(ZENABLE) set to 1, a secondary answering 0xdeadbeef: " + (lines.empty() ? std::string() : lines.front()));
	const uint32_t exempt = run(LIE_EXEMPT, LIE_NONE, lines);
	check(exempt == 0, "a secondary with another identity, caps, modes, formats and memory: no mismatch (exempt; " + std::to_string(exempt) + ")");
	const uint32_t lost = run(LIE_NONE, LIE_STATUS_LOST, lines);
	check(lost == 0, "the primary's own context loss (status lost, the secondaries OK): exempt (" + std::to_string(lost) + ")");
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
