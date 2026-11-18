// The render backend interface and its software reference backend over
// synthetic geometry (docs/renderer-backend-design.md):
//
//   native_render_backend_test --golden FILE --out DIR [--update] [--doc DESIGN.md]
//   native_render_backend_test --hostile CASE   (one hostile-argument case)
//
// Each case checks D3D8 fixed-function semantics with values worked out by
// hand (coverage and the top-left rule, interpolation, sampling, DXT decoding,
// the stage combiner, blending, alpha test, depth, stencil, culling, clipping,
// lighting, fog, mipmap selection, texture transforms), then a composite scene
// is rendered through the Recorder and its image and command stream digests
// are compared with the pins in FILE ("name image-hash stream-hash" lines).
// Images go to DIR as PPM files. --update rewrites FILE's composite line.

#include "RenderBackend/DetMath.h"
#include "RenderBackend/Recorder.h"
#include "RenderBackend/Software.h"

// The OpenGL 3.3 core backend (RenderBackend/GL.h) against the software
// reference backend (docs/renderer-backend-design.md, section 11):
//
// - every scene runs on a software device and on GL devices (with
//   ARB_clip_control and without it: both conventions of the generated
//   programs), with the software test's hand-worked expectations checked on
//   each, and the GL images compared with the software device's under the
//   scene's documented tolerance (exact where the state is flat);
// - the composite scene through a Recorder over each: the same command stream
//   (the readPixels lines, which carry each device's image digest, apart) and
//   images within tolerance;
// - GL-only features (points and sprites, lines, wireframe), DXT through
//   S3TC against the decoded path, render targets read back and locked;
// - the same random call sequence on both devices, every answer compared
//   (validation, handles, budgets, bindings);
// - no GL error (glGetError after every call), no KHR_debug message of
//   medium or high severity, no shader log.
//
// The context: SDL3's offscreen video driver and Mesa's llvmpipe (the tests'
// tolerances were measured there) unless --any-driver. Exit 77 when no GL
// 3.3 core context can be created, saying why.

#include "RenderBackend/GL.h"
#include "RenderBackend/Recorder.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace rb;

namespace
{

int s_failures = 0, s_checks = 0;
std::string s_label;	// the backend a check is about
std::string s_out;		// --out: where the images are written

void check(bool ok, const std::string &what)
{
	const std::string full = s_label.empty() ? what : s_label + ": " + what;
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", full.c_str());
	++s_checks;
	if (!ok)
		++s_failures;
}

} // namespace

#include "render_backend_scenes.h"

namespace
{

Image read(Device &d, TextureHandle t = TextureHandle{ 0 })
{
	Image img;
	if (!t.valid())
		t = d.renderTarget();
	const TextureDesc desc = d.textureDesc(t);
	img.w = desc.width;
	img.h = desc.height;
	img.rgba.resize(size_t(img.w) * img.h * 4);
	if (!d.readPixels(t, img.rgba.data(), img.w, img.h))
		check(false, "the texture reads back");
	return img;
}

/// How far two images are apart: pixels with any channel different, the
/// largest channel difference.
struct Diff
{
	uint32_t pixels = 0, maxChannel = 0, total = 0;
	uint32_t over = 0;	// pixels differing by more than the tolerance's channel bound
};

Diff compare(const Image &a, const Image &b, uint32_t bound = 0)
{
	Diff d;
	if (a.w != b.w || a.h != b.h)
	{
		d.pixels = d.total = 0xffffffffu;
		d.maxChannel = 255;
		return d;
	}
	d.total = a.w * a.h;
	for (uint32_t i = 0; i < d.total; ++i)
	{
		uint32_t m = 0;
		for (int c = 0; c < 4; ++c)
			m = std::max<uint32_t>(m, uint32_t(std::abs(int(a.rgba[i * 4 + c]) - int(b.rgba[i * 4 + c]))));
		if (m)
			++d.pixels;
		if (m > bound)
			++d.over;
		d.maxChannel = std::max(d.maxChannel, m);
	}
	return d;
}

/// The tolerance a scene's GL image is held to against the software image:
/// at most MAXPIXELS pixels may differ; all but TIES of them by at most
/// MAXCHANNEL in every channel (TIES: pixels whose point-sampled texel
/// coordinate lies exactly on a texel boundary, which GL's interpolation
/// rounds either way). {0, 0, 0}: identical.
struct Tolerance
{
	uint32_t maxChannel, maxPixels, ties;
	const char *why;
};

const Tolerance kExact = { 0, 0, 0, "identical" };

// --- Backends ---------------------------------------------------------------

enum Kind { SOFTWARE, GL_CLIP_CONTROL, GL_PLAIN };
const char *kindName(Kind k) { return k == SOFTWARE ? "software" : k == GL_CLIP_CONTROL ? "gl" : "gl-noclip"; }

GLDeviceOptions glOptions(Kind k, DxtUpload dxt = DxtUpload::Decode)
{
	GLDeviceOptions o;
	o.debug = true;
	o.dxt = dxt;
	o.clipControl = k == GL_CLIP_CONTROL;
	return o;
}

/// What a scene asks for: a device of the run's kind, fresh. Devices live
/// until the scene ends.
struct Ctx
{
	Kind kind;
	std::vector<std::unique_ptr<Device>> devices;
	std::vector<Image> snaps;	// the images the scene compares across backends
	bool gl() const { return kind != SOFTWARE; }

	/// SoftwareDevice's test helper device(): lighting off, no culling,
	/// cleared to black (PLAIN: as created).
	Device &make(uint32_t w, uint32_t h, bool plain = false, DxtUpload dxt = DxtUpload::Decode)
	{
		std::unique_ptr<Device> d;
		if (kind == SOFTWARE)
			d = createSoftwareDevice(w, h);
		else
		{
			std::string why;
			d = createGLDevice(w, h, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(kind, dxt), &why);
			if (!d)
			{
				std::printf("FAIL: a GL device after the first one: %s\n", why.c_str());
				std::exit(1);
			}
		}
		if (!plain)
		{
			d->setRenderState(RS_LIGHTING, 0);
			d->setRenderState(RS_CULLMODE, CULL_NONE);
			d->clear(CLEAR_TARGET | CLEAR_ZBUFFER | CLEAR_STENCIL, 0xff000000, 1.0f, 0, nullptr, 0);
		}
		devices.push_back(std::move(d));
		return *devices.back();
	}
	/// The image compared across backends.
	Image snap(Device &d, TextureHandle t = TextureHandle{ 0 })
	{
		Image img = read(d, t);
		snaps.push_back(img);
		return img;
	}
};

/// Each GL device of the scene: no GL error, no debug message of medium or
/// high severity, no shader log, no program that failed.
void checkClean(Ctx &c)
{
	for (auto &d : c.devices)
	{
		GLDevice *g = dynamic_cast<GLDevice *>(d.get());
		if (!g)
			continue;
		const GLStats &s = g->stats();
		const bool clean = s.glErrors == 0 && s.debugMessages == 0 && s.shaderLogs == 0 && s.programFailures == 0;
		if (!clean)
		{
			std::printf("     GL: %u errors, %u debug messages, %u shader logs, %u failed programs\n", s.glErrors, s.debugMessages,
				s.shaderLogs, s.programFailures);
			for (const std::string &m : g->messages())
				std::printf("     | %s\n", m.c_str());
		}
		check(clean, "no GL error, debug message, shader log or failed program");
	}
}

struct SceneStats
{
	std::string name;
	Diff worst[2];	// per GL kind
	Tolerance tol;
};
std::vector<SceneStats> s_sceneStats;
std::vector<Kind> s_glKinds;

/// Runs SCENE on the software device and on each GL kind; checks the GL
/// images against the software ones under TOL.
void runScene(const char *name, void (*scene)(Ctx &), Tolerance tol)
{
	std::printf("-- %s\n", name);
	Ctx sw{ SOFTWARE, {}, {} };
	s_label = "software";
	scene(sw);
	SceneStats st;
	st.name = name;
	st.tol = tol;
	for (size_t i = 0; i < s_glKinds.size(); ++i)
	{
		Ctx g{ s_glKinds[i], {}, {} };
		s_label = kindName(s_glKinds[i]);
		scene(g);
		checkClean(g);
		Diff worst;
		bool same = g.snaps.size() == sw.snaps.size();
		for (size_t k = 0; same && k < g.snaps.size(); ++k)
		{
			const Diff d = compare(sw.snaps[k], g.snaps[k], tol.maxChannel);
			if (d.pixels > worst.pixels)
				worst.pixels = d.pixels, worst.total = d.total;
			worst.maxChannel = std::max(worst.maxChannel, d.maxChannel);
			worst.over = std::max(worst.over, d.over);
			if (d.pixels > tol.maxPixels || d.over > tol.ties)
			{
				std::printf("     image %zu: %u of %u pixels differ, by up to %u, %u beyond %u (tolerance %u pixels, %u ties)\n", k, d.pixels,
					d.total, d.maxChannel, d.over, tol.maxChannel, tol.maxPixels, tol.ties);
				for (uint32_t y = 0, shown = 0; y < g.snaps[k].h && shown < 8; ++y)
					for (uint32_t x = 0; x < g.snaps[k].w && shown < 8; ++x)
						if (sw.snaps[k].at(x, y) != g.snaps[k].at(x, y))
						{
							std::printf("       (%u, %u): software %08x gl %08x\n", x, y, sw.snaps[k].at(x, y), g.snaps[k].at(x, y));
							++shown;
						}
				same = false;
			}
		}
		char what[200];
		std::snprintf(what, sizeof(what), "%zu image(s) within tolerance of the software device's (%u pixels, %u, %u ties; worst %u pixels, %u, %u)",
			sw.snaps.size(), tol.maxPixels, tol.maxChannel, tol.ties, worst.pixels, worst.maxChannel, worst.over);
		check(same && g.snaps.size() == sw.snaps.size(), what);
		st.worst[i] = worst;
	}
	s_label.clear();
	s_sceneStats.push_back(st);
}

// --- The software test's cases (render_backend.cpp), as scenes ---------------

void sceneFillRule(Ctx &c)
{
	Device &d = c.make(8, 8);
	const TLVertex t[3] = { { 0, 0, 0.5f, 1, 0xffffffff }, { 4, 0, 0.5f, 1, 0xffffffff }, { 0, 4, 0.5f, 1, 0xffffffff } };
	d.setFvf(kTL);
	d.drawPrimitiveUP(PT_TRIANGLELIST, 1, t, sizeof(TLVertex));
	const Image img = c.snap(d);
	check(countPixels(img, 0xffffffff) == 10, "right triangle covers exactly the 10 pixels x+y<4");
	check(img.at(0, 0) == 0xffffffff && img.at(3, 0) == 0xffffffff && img.at(0, 3) == 0xffffffff && img.at(1, 2) == 0xffffffff,
		"top and left edges are inclusive");
	check(img.at(4, 0) == 0xff000000 && img.at(2, 2) == 0xff000000 && img.at(0, 4) == 0xff000000, "the hypotenuse is exclusive");
	// The other three right triangles of a 4x4 square: their right and
	// bottom edges are exclusive.
	Device &e = c.make(8, 8);
	const TLVertex u[3] = { { 4, 0, 0.5f, 1, 0xffffffff }, { 4, 4, 0.5f, 1, 0xffffffff }, { 0, 4, 0.5f, 1, 0xffffffff } };
	e.setFvf(kTL);
	e.drawPrimitiveUP(PT_TRIANGLELIST, 1, u, sizeof(TLVertex));
	const Image ui = c.snap(e);
	check(countPixels(ui, 0xffffffff) == 6 && ui.at(3, 1) == 0xffffffff && ui.at(4, 3) == 0xff000000 && ui.at(3, 4) == 0xff000000,
		"the other half: the hypotenuse's 4 centres and the right and bottom edges excluded (6 pixels)");
}

void sceneQuadDiagonals(Ctx &c)
{
	const float qx[4] = { 2.0f, 14.3f, 13.0f, 1.2f }, qy[4] = { 2.0f, 2.6f, 13.0f, 12.7f };
	Image ways[2];
	for (int way = 0; way < 2; ++way)
	{
		Device &q = c.make(16, 16);
		q.setRenderState(RS_ALPHABLENDENABLE, 1);
		q.setRenderState(RS_SRCBLEND, BLEND_ONE);
		q.setRenderState(RS_DESTBLEND, BLEND_ONE);
		q.setFvf(kTL);
		const int order[2][6] = { { 0, 1, 2, 0, 2, 3 }, { 1, 2, 3, 1, 3, 0 } };
		TLVertex v[6];
		for (int i = 0; i < 6; ++i)
			v[i] = TLVertex{ qx[order[way][i]], qy[order[way][i]], 0.5f, 1, 0xff404040 };
		q.drawPrimitiveUP(PT_TRIANGLELIST, 2, v, sizeof(TLVertex));
		ways[way] = c.snap(q);
	}
	bool single = true, same = true;
	for (uint32_t y = 0; y < 16; ++y)
		for (uint32_t x = 0; x < 16; ++x)
		{
			const uint32_t a = ways[0].at(x, y), b = ways[1].at(x, y);
			single = single && (a == 0xff000000 || a == 0xff404040) && (b == 0xff000000 || b == 0xff404040);
			same = same && a == b;
		}
	check(single, "quad halves: no pixel drawn twice along the shared diagonal");
	check(same, "quad: the same pixels whichever diagonal splits it");
	check(ways[0].at(7, 7) == 0xff404040 && ways[0].at(12, 12) == 0xff404040, "diagonal pixel centers are drawn once");
}

void sceneFan(Ctx &c)
{
	Device &f = c.make(16, 16);
	f.setRenderState(RS_ALPHABLENDENABLE, 1);
	f.setRenderState(RS_SRCBLEND, BLEND_ONE);
	f.setRenderState(RS_DESTBLEND, BLEND_ONE);
	std::vector<TLVertex> fan;
	fan.push_back(TLVertex{ 8, 8, 0.5f, 1, 0xff404040 });
	for (int i = 0; i <= 12; ++i)
	{
		const float a = float(i % 12) * 6.2831853f / 12.0f;
		fan.push_back(TLVertex{ 8.0f + 7.0f * std::cos(a), 8.0f + 7.0f * std::sin(a), 0.5f, 1, 0xff404040 });
	}
	f.setFvf(kTL);
	f.drawPrimitiveUP(PT_TRIANGLEFAN, 12, fan.data(), sizeof(TLVertex));
	const Image fi = c.snap(f);
	bool fanSingle = true;
	for (uint32_t i = 0; i < 16 * 16; ++i)
		fanSingle = fanSingle && (fi.at(i % 16, i / 16) == 0xff000000 || fi.at(i % 16, i / 16) == 0xff404040);
	check(fanSingle && fi.at(8, 8) == 0xff404040, "fan of 12: the center and every spoke drawn exactly once");
}

void sceneShading(Ctx &c)
{
	Device &d = c.make(16, 16);
	const TLVertex t[3] = { { 0, 0, 0.5f, 1, 0xffff0000 }, { 15, 0, 0.5f, 1, 0xff00ff00 }, { 0, 15, 0.5f, 1, 0xff0000ff } };
	d.setFvf(kTL);
	d.drawPrimitiveUP(PT_TRIANGLELIST, 1, t, sizeof(TLVertex));
	Image img = c.snap(d);
	check(img.at(0, 0) == 0xffff0000, "a pixel center on a vertex has the vertex color");
	check(img.at(5, 5) == 0xff555555, "the centroid is the average of the three colors");
	d.setRenderState(RS_SHADEMODE, SHADE_FLAT);
	d.clear(CLEAR_TARGET, 0xff000000, 1, 0, nullptr, 0);
	d.drawPrimitiveUP(PT_TRIANGLELIST, 1, t, sizeof(TLVertex));
	img = c.snap(d);
	check(img.at(5, 5) == 0xffff0000 && img.at(10, 2) == 0xffff0000, "flat shading takes the first vertex");
	const uint32_t colors[6] = { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff, 0xffffff00, 0xff00ffff };
	const float strip[6][2] = { { 0, 0 }, { 0, 8 }, { 8, 0 }, { 8, 8 }, { 16, 0 }, { 16, 8 } };
	const float fan[6][2] = { { 0, 0 }, { 16, 0 }, { 16, 8 }, { 16, 16 }, { 8, 16 }, { 0, 16 } };
	TLVertex sv[6], fv[6];
	for (int i = 0; i < 6; ++i)
	{
		sv[i] = TLVertex{ strip[i][0], strip[i][1], 0.5f, 1, colors[i] };
		fv[i] = TLVertex{ fan[i][0], fan[i][1], 0.5f, 1, colors[i] };
	}
	d.clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
	d.drawPrimitiveUP(PT_TRIANGLESTRIP, 4, sv, sizeof(TLVertex));
	img = c.snap(d);
	check(img.at(1, 1) == colors[0] && img.at(6, 6) == colors[1] && img.at(9, 1) == colors[2] && img.at(14, 6) == colors[3]
		&& countPixels(img, 0xff000000) == 16 * 8,
		"a flat strip: triangle i (even or odd) takes vertex i's colour; the four cover the 16x8 rectangle");
	uint32_t covered[2];
	for (int cw = 0; cw < 2; ++cw)
	{
		d.setRenderState(RS_CULLMODE, cw ? CULL_CW : CULL_CCW);
		d.clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 4, sv, sizeof(TLVertex));
		covered[cw] = 256 - countPixels(c.snap(d), 0xff000000);
	}
	d.setRenderState(RS_CULLMODE, CULL_NONE);
	check((covered[0] == 0 && covered[1] == 128) || (covered[0] == 128 && covered[1] == 0),
		"the strip's odd triangles keep its winding: one cull mode removes all four, the other none");
	d.clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
	d.drawPrimitiveUP(PT_TRIANGLEFAN, 4, fv, sizeof(TLVertex));
	img = c.snap(d);
	check(img.at(14, 2) == colors[1] && img.at(14, 10) == colors[2] && img.at(9, 14) == colors[3] && img.at(2, 12) == colors[4]
		&& countPixels(img, 0xff000000) == 0, "a flat fan: triangle i takes vertex i + 1's colour; the four cover the 16x16 target");
}

void sceneTexturing(Ctx &c)
{
	Device &d = c.make(4, 4);
	const TextureHandle t = makeTexture(d, 2, 2, { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff });
	d.setTexture(0, t);
	quadTLT(d, -0.5f, -0.5f, 3.5f, 3.5f, 0xffffffff);
	Image img = c.snap(d);
	check(img.at(0, 0) == 0xffff0000 && img.at(1, 1) == 0xffff0000 && img.at(2, 0) == 0xff00ff00 && img.at(0, 3) == 0xff0000ff
		&& img.at(3, 3) == 0xffffffff, "2x2 texture magnified to 2x2 blocks");
	quadTLT(d, -0.5f, -0.5f, 3.5f, 3.5f, 0xff808080);
	img = c.snap(d);
	check(img.at(0, 0) == 0xff800000 && img.at(3, 3) == 0xff808080, "MODULATE by 0x80 diffuse halves the texel");
	Device &b = c.make(4, 1);
	const TextureHandle bw = makeTexture(b, 2, 1, { 0xff000000, 0xffffffff });
	b.setTexture(0, bw);
	b.setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
	b.setTextureStageState(0, TSS_ADDRESSU, TADDRESS_CLAMP);
	quadTLT(b, -0.5f, -0.5f, 3.5f, 0.5f, 0xffffffff);
	img = c.snap(b);
	check(img.at(0, 0) == 0xff000000 && img.at(1, 0) == 0xff404040 && img.at(2, 0) == 0xffbfbfbf && img.at(3, 0) == 0xffffffff,
		"linear filter weights at texel centers, clamped edges");
}

/// DXT blocks; DXT: Decode (the software device's palettes, exact) or Native.
void dxtBlocks(Ctx &c, DxtUpload dxt, bool checkValues)
{
	Device &x = c.make(4, 4, false, dxt);
	TextureDesc desc = {};
	desc.type = TextureType::Texture2D;
	desc.width = desc.height = 4;
	desc.depth = 1;
	desc.levels = 1;
	desc.format = FMT_DXT1;
	const TextureHandle t = x.createTexture(desc);
	auto block = [&](TextureHandle h, const uint8_t *bytes, size_t n) {
		LockedBox box = x.lockTexture(h, 0, 0, nullptr, 0);
		std::memcpy(box.data, bytes, n);
		x.unlockTexture(h, 0, 0);
		quadTLT(x, -0.5f, -0.5f, 3.5f, 3.5f, 0xffffffff);
		return c.snap(x);
	};
	x.setTexture(0, t);
	x.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	const uint8_t b4[8] = { 0x00, 0xf8, 0x1f, 0x00, 0xe4, 0x00, 0x00, 0x00 };
	Image img = block(t, b4, 8);
	if (checkValues)
		check(img.at(0, 0) == 0xffff0000 && img.at(1, 0) == 0xff0000ff && img.at(2, 0) == 0xffaa0055 && img.at(3, 0) == 0xff5500aa
			&& img.at(0, 3) == 0xffff0000, "four-color block: endpoints and the 1/3, 2/3 colors");
	const uint8_t b3[8] = { 0x1f, 0x00, 0x00, 0xf8, 0xe4, 0x00, 0x00, 0x00 };
	img = block(t, b3, 8);
	if (checkValues)
		check(img.at(2, 0) == 0xff7f007f && img.at(3, 0) == 0x00000000, "three-color block: the midpoint and transparent black");
	const uint8_t r4[8] = { 0xff, 0xff, 0x21, 0x00, 0xe4, 0x00, 0x00, 0x00 };
	img = block(t, r4, 8);
	if (checkValues)
		check(img.at(2, 0) == 0xffaaabad && img.at(3, 0) == 0xff55585a, "four-color block: 1/3 and 2/3 colors rounded as the SDK, not truncated");
	desc.format = FMT_DXT5;
	const TextureHandle t5 = x.createTexture(desc);
	x.setTexture(0, t5);
	x.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	x.setTextureStageState(0, TSS_ALPHAARG1, TA_TEXTURE);
	auto dxt5 = [&](uint8_t a0, uint8_t a1) {
		const uint8_t b[16] = { a0, a1, 0x88, 0xc6, 0xfa, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0 };
		const Image a = block(t5, b, 16);
		std::vector<uint32_t> alpha(8);
		for (uint32_t i = 0; i < 8; ++i)
			alpha[i] = a.at(i & 3, i >> 2) >> 24;
		return alpha;
	};
	const std::vector<uint32_t> eight = dxt5(250, 3), six = dxt5(1, 255);
	if (checkValues)
	{
		check(eight == std::vector<uint32_t>{ 250, 3, 215, 179, 144, 109, 74, 38 }, "DXT5 eight-alpha block rounded as the SDK");
		check(six == std::vector<uint32_t>{ 1, 255, 52, 103, 153, 204, 0, 255 }, "DXT5 six-alpha block rounded as the SDK, then 0 and 255");
	}
}

void sceneDxtDecoded(Ctx &c) { dxtBlocks(c, DxtUpload::Decode, true); }
void sceneDxtNative(Ctx &c) { dxtBlocks(c, c.gl() ? DxtUpload::Auto : DxtUpload::Decode, !c.gl()); }

void sceneCombiner(Ctx &c)
{
	Device &d = c.make(2, 2);
	const TextureHandle t = makeTexture(d, 1, 1, { 0x80402010 });
	d.setTexture(0, t);
	d.setRenderState(RS_TEXTUREFACTOR, 0x20101010);
	d.setTextureStageState(0, TSS_COLOROP, TOP_ADD);
	d.setTextureStageState(0, TSS_COLORARG1, TA_TEXTURE);
	d.setTextureStageState(0, TSS_COLORARG2, TA_TFACTOR);
	d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	d.setTextureStageState(0, TSS_ALPHAARG1, TA_TEXTURE);
	d.setTextureStageState(1, TSS_COLOROP, TOP_MODULATE2X);
	d.setTextureStageState(1, TSS_COLORARG1, TA_CURRENT);
	d.setTextureStageState(1, TSS_COLORARG2, TA_DIFFUSE);
	d.setTextureStageState(1, TSS_ALPHAOP, TOP_SELECTARG1);
	d.setTextureStageState(1, TSS_ALPHAARG1, TA_CURRENT | TA_COMPLEMENT);
	quadTLT(d, -0.5f, -0.5f, 1.5f, 1.5f, 0xff808080);
	Image img = c.snap(d);
	check(img.at(0, 0) == 0x7f503020, "ADD then MODULATE2X, complemented alpha");
	Device &e = c.make(2, 2);
	const TextureHandle n = makeTexture(e, 1, 1, { 0xff80ff80 });
	e.setTexture(0, n);
	e.setRenderState(RS_TEXTUREFACTOR, 0xff80ff80);
	e.setTextureStageState(0, TSS_COLOROP, TOP_DOTPRODUCT3);
	e.setTextureStageState(0, TSS_COLORARG1, TA_TEXTURE);
	e.setTextureStageState(0, TSS_COLORARG2, TA_TFACTOR);
	quadTLT(e, -0.5f, -0.5f, 1.5f, 1.5f, 0xffffffff);
	img = c.snap(e);
	check(img.at(1, 1) == 0xffffffff, "DOTPRODUCT3 of equal unit normals saturates to white, alpha included");
	Device &l = c.make(2, 2);
	const TextureHandle lt = makeTexture(l, 1, 1, { 0x40ffffff });
	l.setTexture(0, lt);
	l.setRenderState(RS_TEXTUREFACTOR, 0xff000000);
	l.setTextureStageState(0, TSS_COLOROP, TOP_BLENDTEXTUREALPHA);
	l.setTextureStageState(0, TSS_COLORARG1, TA_TEXTURE);
	l.setTextureStageState(0, TSS_COLORARG2, TA_TFACTOR);
	quadTLT(l, -0.5f, -0.5f, 1.5f, 1.5f, 0xffffffff);
	img = c.snap(l);
	check(img.at(0, 1) == 0x40404040, "BLENDTEXTUREALPHA: texel * 0x40 + black * (1 - 0x40)");
}

void sceneBlendAlphaDepthStencil(Ctx &c)
{
	Device &d = c.make(4, 4);
	d.clear(CLEAR_TARGET, 0xff0000ff, 1, 0, nullptr, 0);
	diffuseOnly(d);
	d.setRenderState(RS_ALPHABLENDENABLE, 1);
	d.setRenderState(RS_SRCBLEND, BLEND_SRCALPHA);
	d.setRenderState(RS_DESTBLEND, BLEND_INVSRCALPHA);
	quadTL(d, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0x80ff0000);
	Image img = c.snap(d);
	check(img.at(2, 2) == 0xbf80007f, "SRCALPHA / INVSRCALPHA over blue");
	Device &both = c.make(4, 4);
	both.clear(CLEAR_TARGET, 0xff0000ff, 1, 0, nullptr, 0);
	diffuseOnly(both);
	both.setRenderState(RS_ALPHABLENDENABLE, 1);
	both.setRenderState(RS_SRCBLEND, BLEND_BOTHSRCALPHA);
	both.setRenderState(RS_DESTBLEND, BLEND_ZERO);
	quadTL(both, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0x80ff0000);
	img = c.snap(both);
	check(img.at(2, 2) == 0xbf80007f, "SRCBLEND BOTHSRCALPHA overrides DESTBLEND ZERO: SRCALPHA / INVSRCALPHA");
	both.clear(CLEAR_TARGET, 0xff0000ff, 1, 0, nullptr, 0);
	both.setRenderState(RS_SRCBLEND, BLEND_BOTHINVSRCALPHA);
	both.setRenderState(RS_DESTBLEND, BLEND_ONE);
	quadTL(both, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0x80ff0000);
	img = c.snap(both);
	check(img.at(2, 2) == 0xc07f0080, "SRCBLEND BOTHINVSRCALPHA overrides DESTBLEND ONE: INVSRCALPHA / SRCALPHA");
	Device &a = c.make(4, 4);
	diffuseOnly(a);
	a.setRenderState(RS_ALPHATESTENABLE, 1);
	a.setRenderState(RS_ALPHAREF, 0x80);
	a.setRenderState(RS_ALPHAFUNC, CMP_GREATEREQUAL);
	quadTL(a, -0.5f, -0.5f, 1.5f, 3.5f, 0.5f, 0x7fffffff);
	quadTL(a, 1.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0x80ffffff);
	img = c.snap(a);
	check(img.at(0, 0) == 0xff000000 && img.at(3, 0) == 0x80ffffff, "alpha test GREATEREQUAL 0x80: 0x7f rejected, 0x80 kept");
	for (int order = 0; order < 2; ++order)
	{
		Device &z = c.make(4, 4);
		if (order == 0)
		{
			quadTL(z, -0.5f, -0.5f, 3.5f, 3.5f, 0.2f, 0xffff0000);
			quadTL(z, -0.5f, -0.5f, 3.5f, 3.5f, 0.8f, 0xff00ff00);
		}
		else
		{
			quadTL(z, -0.5f, -0.5f, 3.5f, 3.5f, 0.8f, 0xff00ff00);
			quadTL(z, -0.5f, -0.5f, 3.5f, 3.5f, 0.2f, 0xffff0000);
		}
		img = c.snap(z);
		check(img.at(1, 1) == 0xffff0000, order == 0 ? "depth: near then far keeps near" : "depth: far then near keeps near");
	}
	Device &zw = c.make(4, 4);
	zw.setRenderState(RS_ZWRITEENABLE, 0);
	quadTL(zw, -0.5f, -0.5f, 3.5f, 3.5f, 0.2f, 0xffff0000);
	quadTL(zw, -0.5f, -0.5f, 3.5f, 3.5f, 0.8f, 0xff00ff00);
	img = c.snap(zw);
	check(img.at(1, 1) == 0xff00ff00, "depth writes off: the far quad passes");
	Device &s = c.make(8, 8);
	s.setRenderState(RS_STENCILENABLE, 1);
	s.setRenderState(RS_STENCILPASS, STENCILOP_INCR);
	s.setRenderState(RS_COLORWRITEENABLE, 0);
	quadTL(s, 1.5f, 1.5f, 5.5f, 5.5f, 0.5f, 0xffffffff);
	quadTL(s, 3.5f, 3.5f, 7.5f, 7.5f, 0.5f, 0xffffffff);
	s.setRenderState(RS_COLORWRITEENABLE, 0xf);
	s.setRenderState(RS_STENCILPASS, STENCILOP_KEEP);
	s.setRenderState(RS_STENCILFUNC, CMP_EQUAL);
	s.setRenderState(RS_STENCILREF, 2);
	s.setRenderState(RS_ZENABLE, 0);
	quadTL(s, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xffffff00);
	img = c.snap(s);
	check(countPixels(img, 0xffffff00) == 4 && img.at(4, 4) == 0xffffff00 && img.at(5, 5) == 0xffffff00,
		"stencil INCR twice, then EQUAL 2: only the 2x2 overlap");
	check(img.at(2, 2) == 0xff000000, "color writes masked while marking");
}

void sceneCullAndClip(Ctx &c)
{
	// Culling by image (the software test reads its stats).
	Device &d = c.make(8, 8, true);
	d.setRenderState(RS_LIGHTING, 0);
	d.clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
	const TLVertex cw[3] = { { 0, 0, 0.5f, 1, 0xffffffff }, { 6, 0, 0.5f, 1, 0xffffffff }, { 0, 6, 0.5f, 1, 0xffffffff } };
	const TLVertex ccw[3] = { cw[0], cw[2], cw[1] };
	d.setFvf(kTL);
	d.drawPrimitiveUP(PT_TRIANGLELIST, 1, ccw, sizeof(TLVertex));
	check(countPixels(c.snap(d), 0xff000000) == 64, "default CULL_CCW culls a counterclockwise triangle");
	d.drawPrimitiveUP(PT_TRIANGLELIST, 1, cw, sizeof(TLVertex));
	check(countPixels(c.snap(d), 0xffffffff) == 21, "and draws the clockwise one (21 pixels)");
	d.setRenderState(RS_CULLMODE, CULL_CW);
	d.clear(CLEAR_TARGET, 0xff000000, 1, 0, nullptr, 0);
	d.drawPrimitiveUP(PT_TRIANGLELIST, 1, cw, sizeof(TLVertex));
	check(countPixels(c.snap(d), 0xff000000) == 64, "CULL_CW culls the clockwise one");
	d.drawPrimitiveUP(PT_TRIANGLELIST, 1, ccw, sizeof(TLVertex));
	check(countPixels(c.snap(d), 0xffffffff) == 21, "and draws the counterclockwise one");

	Device &p = c.make(32, 32);
	p.setTransform(TS_PROJECTION, perspective(1.5707963f, 1.0f, 1.0f, 100.0f));
	const CVertex crossing[3] = { { -2, -1, 0.5f, 0xffffffff }, { 2, -1, 0.5f, 0xffffffff }, { 0, -1, 8.0f, 0xffffffff } };
	p.setFvf(kC);
	p.drawPrimitiveUP(PT_TRIANGLELIST, 1, crossing, sizeof(CVertex));
	const Image crossed = c.snap(p);
	check(countPixels(crossed, 0xffffffff) > 0, "near-plane crossing triangle is clipped and drawn");
	const CVertex behind[3] = { { -1, 0, -3, 0xffffffff }, { 1, 0, -3, 0xffffffff }, { 0, 1, -3, 0xffffffff } };
	p.drawPrimitiveUP(PT_TRIANGLELIST, 1, behind, sizeof(CVertex));
	check(compare(c.snap(p), crossed).pixels == 0, "a triangle behind the camera is clipped away");
	Device &cl = c.make(16, 16);
	cl.setTransform(TS_PROJECTION, perspective(1.5707963f, 1.0f, 1.0f, 100.0f));
	const float plane[4] = { 1, 0, 0, 0 };
	cl.setClipPlane(0, plane);
	cl.setRenderState(RS_CLIPPLANEENABLE, 1);
	const CVertex quad[4] = { { -4, -4, 4, 0xffffffff }, { 4, -4, 4, 0xffffffff }, { -4, 4, 4, 0xffffffff }, { 4, 4, 4, 0xffffffff } };
	cl.setFvf(kC);
	cl.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, quad, sizeof(CVertex));
	const Image img = c.snap(cl);
	check(img.at(3, 8) == 0xff000000 && img.at(12, 8) == 0xffffffff, "clip plane x >= 0 keeps the right half");
}

void sceneLightingAndFog(Ctx &c)
{
	Device &d = c.make(16, 16, true);
	d.setRenderState(RS_CULLMODE, CULL_NONE);
	d.clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
	d.setTransform(TS_PROJECTION, perspective(1.5707963f, 1.0f, 1.0f, 100.0f));
	Material m = {};
	m.diffuse = Color4{ 0.5f, 0.25f, 1.0f, 1.0f };
	d.setMaterial(m);
	Light l = {};
	l.type = LIGHT_DIRECTIONAL;
	l.diffuse = Color4{ 1, 1, 1, 1 };
	l.direction = Vec3{ 0, 0, 1 };
	d.setLight(0, l);
	d.enableLight(0, true);
	const LVertex q[4] = { { -5, -5, 5, 0, 0, -1, 0, 0 }, { 5, -5, 5, 0, 0, -1, 1, 0 }, { -5, 5, 5, 0, 0, -1, 0, 1 }, { 5, 5, 5, 0, 0, -1, 1, 1 } };
	d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG2);
	d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG2);
	d.setFvf(kL);
	d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(LVertex));
	Image img = c.snap(d);
	check(img.at(8, 8) == 0xff8040ff, "directional light head-on: the material diffuse");
	l.direction = Vec3{ 0.70710678f, 0, 0.70710678f };
	d.setLight(0, l);
	d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(LVertex));
	img = c.snap(d);
	check(img.at(8, 8) == 0xff5a2db4, "directional light at 45 degrees: diffuse * cos");
	Device &f = c.make(16, 16);
	f.setTransform(TS_PROJECTION, perspective(1.5707963f, 1.0f, 1.0f, 100.0f));
	f.setRenderState(RS_FOGENABLE, 1);
	f.setRenderState(RS_FOGVERTEXMODE, FOG_LINEAR);
	f.setRenderState(RS_FOGCOLOR, 0xffffffff);
	f.setRenderState(RS_FOGSTART, bitsOf(0.0f));
	f.setRenderState(RS_FOGEND, bitsOf(10.0f));
	const CVertex fq[4] = { { -5, -5, 5, 0xff000000 }, { 5, -5, 5, 0xff000000 }, { -5, 5, 5, 0xff000000 }, { 5, 5, 5, 0xff000000 } };
	f.setFvf(kC);
	f.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, fq, sizeof(CVertex));
	img = c.snap(f);
	check(img.at(8, 8) == 0xff808080, "linear vertex fog halfway: black vertices turn mid gray");
	Device &rh = c.make(16, 16);
	Matrix4 prh = {};
	prh.m[0][0] = prh.m[1][1] = 1.0f;
	prh.m[2][2] = 100.0f / (1.0f - 100.0f);
	prh.m[2][3] = -1.0f;
	prh.m[3][2] = 100.0f / (1.0f - 100.0f);
	rh.setTransform(TS_PROJECTION, prh);
	rh.setRenderState(RS_FOGENABLE, 1);
	rh.setRenderState(RS_FOGVERTEXMODE, FOG_LINEAR);
	rh.setRenderState(RS_FOGCOLOR, 0xffffffff);
	rh.setRenderState(RS_FOGSTART, bitsOf(0.0f));
	rh.setRenderState(RS_FOGEND, bitsOf(10.0f));
	const CVertex rq[4] = { { -5, -5, -5, 0xff000000 }, { 5, -5, -5, 0xff000000 }, { -5, 5, -5, 0xff000000 }, { 5, 5, -5, 0xff000000 } };
	rh.setFvf(kC);
	rh.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, rq, sizeof(CVertex));
	img = c.snap(rh);
	check(img.at(8, 8) == 0xff808080, "right-handed camera (eye z = -5): linear vertex fog on |z| is halfway");
	rh.setRenderState(RS_FOGVERTEXMODE, FOG_NONE);
	rh.setRenderState(RS_FOGTABLEMODE, FOG_LINEAR);
	rh.clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
	rh.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, rq, sizeof(CVertex));
	img = c.snap(rh);
	check(img.at(8, 8) == 0xff808080, "table fog, perspective projection: on w = 5 of 10, halfway");
	Device &af = c.make(4, 4);
	af.setRenderState(RS_FOGENABLE, 1);
	af.setRenderState(RS_FOGTABLEMODE, FOG_LINEAR);
	af.setRenderState(RS_FOGCOLOR, 0xffffffff);
	af.setRenderState(RS_FOGSTART, bitsOf(0.0f));
	af.setRenderState(RS_FOGEND, bitsOf(1.0f));
	const CVertex aq[4] = { { -1, 1, 0.5f, 0xff000000 }, { 1, 1, 0.5f, 0xff000000 }, { -1, -1, 0.5f, 0xff000000 }, { 1, -1, 0.5f, 0xff000000 } };
	af.setFvf(kC);
	af.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, aq, sizeof(CVertex));
	img = c.snap(af);
	check(img.at(1, 1) == 0xff808080, "table fog, affine projection: on the depth z = 0.5 of 0..1, halfway (not 1/rhw = 1)");
	Device &nn = c.make(4, 4);
	nn.setRenderState(RS_LIGHTING, 1);
	nn.setRenderState(RS_AMBIENT, 0);
	nn.setFvf(kC);
	const CVertex red[4] = { { -1, 1, 0.5f, 0xffff0000 }, { 1, 1, 0.5f, 0xffff0000 }, { -1, -1, 0.5f, 0xffff0000 }, { 1, -1, 0.5f, 0xffff0000 } };
	nn.clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff0000ff, 1, 0, nullptr, 0);
	nn.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, red, sizeof(CVertex));
	img = c.snap(nn);
	check(img.at(1, 1) == 0xff000000, "lit, no normal, no lights, ambient 0: a red vertex color gives black");
	Light amb = {};
	amb.type = LIGHT_DIRECTIONAL;
	amb.ambient = Color4{ 0.5f, 0.5f, 0.5f, 1 };
	amb.diffuse = Color4{ 1, 1, 1, 1 };
	amb.direction = Vec3{ 0, 0, 1 };
	nn.setLight(0, amb);
	nn.enableLight(0, true);
	Material am = {};
	am.ambient = Color4{ 1, 1, 1, 1 };
	nn.setMaterial(am);
	nn.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, red, sizeof(CVertex));
	img = c.snap(nn);
	check(img.at(1, 1) == 0xff808080, "lit, no normal: a light's ambient term remains, its diffuse term is zero");
	Device &s = c.make(4, 4);
	s.setRenderState(RS_FOGENABLE, 1);
	s.setRenderState(RS_FOGCOLOR, 0xff00ff00);
	struct V { float x, y, z, rhw; uint32_t diffuse, specular; };
	const V sv[4] = { { -0.5f, -0.5f, 0.5f, 1, 0xffff0000, 0x40000000 }, { 3.5f, -0.5f, 0.5f, 1, 0xffff0000, 0x40000000 },
		{ -0.5f, 3.5f, 0.5f, 1, 0xffff0000, 0x40000000 }, { 3.5f, 3.5f, 0.5f, 1, 0xffff0000, 0x40000000 } };
	s.setFvf(FVF_XYZRHW | FVF_DIFFUSE | FVF_SPECULAR);
	s.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, sv, sizeof(V));
	img = c.snap(s);
	check(img.at(1, 1) == 0xff40bf00, "pretransformed fog from the specular alpha");
}

void sceneMipmapsAndTransforms(Ctx &c)
{
	const uint32_t colors[4] = { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffff00 };
	for (uint32_t size : { 8u, 4u, 2u })
	{
		Device &d = c.make(16, 16);
		std::vector<uint32_t> base(64, colors[0]);
		const TextureHandle t = makeTexture(d, 8, 8, base, 0);
		for (uint32_t l = 1; l < 4; ++l)
			fillLevel(d, t, l, colors[l]);
		d.setTexture(0, t);
		d.setTextureStageState(0, TSS_MIPFILTER, TEXF_POINT);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		quadTLT(d, -0.5f, -0.5f, float(size) - 0.5f, float(size) - 0.5f, 0xffffffff);
		const Image img = c.snap(d);
		char what[96];
		std::snprintf(what, sizeof(what), "8x8 texture on %ux%u pixels samples level %u", size, size, size == 8 ? 0 : (size == 4 ? 1 : 2));
		check(img.at(0, 0) == colors[size == 8 ? 0 : (size == 4 ? 1 : 2)], what);
	}
	Device &d = c.make(2, 2);
	const TextureHandle t = makeTexture(d, 2, 1, { 0xffff0000, 0xff00ff00 });
	d.setTexture(0, t);
	d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	struct XT { float x, y, z; uint32_t diffuse; float u, v; };
	const XT xq[4] = { { -1, 1, 0.5f, 0xffffffff, 0.25f, 0.5f }, { 1, 1, 0.5f, 0xffffffff, 0.25f, 0.5f },
		{ -1, -1, 0.5f, 0xffffffff, 0.25f, 0.5f }, { 1, -1, 0.5f, 0xffffffff, 0.25f, 0.5f } };
	const uint32_t kXT = FVF_XYZ | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT);
	d.setFvf(kXT);
	d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, xq, sizeof(XT));
	Image img = c.snap(d);
	check(img.at(0, 0) == 0xffff0000, "u = 0.25 samples the left texel");
	Matrix4 m = Matrix4::identity();
	m.m[2][0] = 0.5f;
	d.setTransform(TransformState(TS_TEXTURE0), m);
	d.setTextureStageState(0, TSS_TEXTURETRANSFORMFLAGS, TTFF_COUNT2);
	d.setFvf(kXT);
	d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, xq, sizeof(XT));
	img = c.snap(d);
	check(img.at(0, 0) == 0xff00ff00, "XYZ vertices: COUNT2 transform translating u by 0.5 (row 3) samples the right texel");
	quadTLT(d, -0.5f, -0.5f, 1.5f, 1.5f, 0xffffffff, 0.25f, 0.5f, 0.25f, 0.5f);
	img = c.snap(d);
	check(img.at(0, 0) == 0xffff0000, "XYZRHW vertices: the COUNT2 texture transform is not applied");
	d.setTextureStageState(0, TSS_TEXTURETRANSFORMFLAGS, TTFF_DISABLE);
	d.setTextureStageState(0, TSS_TEXCOORDINDEX, TCI_CAMERASPACEPOSITION | 0);
	quadTLT(d, -0.5f, -0.5f, 1.5f, 1.5f, 0xffffffff, 0.75f, 0.5f, 0.75f, 0.5f);
	img = c.snap(d);
	check(img.at(0, 0) == 0xff00ff00, "XYZRHW vertices: TCI_CAMERASPACEPOSITION is ignored, set 0 passes through");
	d.setTextureStageState(0, TSS_TEXCOORDINDEX, 0);
	struct TLT3 { float x, y, z, rhw; uint32_t diffuse; float u, v, q; };
	const TLT3 pq[4] = { { -0.5f, -0.5f, 0.5f, 1, 0xffffffff, 0.375f, 0.25f, 0.5f }, { 1.5f, -0.5f, 0.5f, 1, 0xffffffff, 0.375f, 0.25f, 0.5f },
		{ -0.5f, 1.5f, 0.5f, 1, 0xffffffff, 0.375f, 0.25f, 0.5f }, { 1.5f, 1.5f, 0.5f, 1, 0xffffffff, 0.375f, 0.25f, 0.5f } };
	d.setTextureStageState(0, TSS_TEXTURETRANSFORMFLAGS, TTFF_COUNT3 | TTFF_PROJECTED);
	d.setFvf(FVF_XYZRHW | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT) | fvfTexCoordSize3(0));
	d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, pq, sizeof(TLT3));
	img = c.snap(d);
	check(img.at(0, 0) == 0xff00ff00, "XYZRHW vertices: COUNT3 | PROJECTED divides u by q (0.375 / 0.5 = 0.75)");
}

// --- The composite scene through Recorders ------------------------------------

void sceneComposite(Ctx &c)
{
	Device &d = c.make(16, 16, true);
	Recorder rec(d);
	composite(rec);
	const Image img = c.snap(rec);
	if (!s_out.empty())
		writePpm((s_out + "/composite-" + kindName(c.kind) + ".ppm").c_str(), img.rgba.data(), img.w, img.h);
	check(rec.draws().size() == 4, "four draws recorded");
	check(img.at(2, 2) == 0xff203040, "the background keeps the clear color");
	uint32_t ringPixels = 0;
	for (uint32_t y = 4; y < 36; ++y)
		for (uint32_t x = 60; x < 92; ++x)
			ringPixels += (img.at(x, y) & 0x00ffffff) == 0x00ffd040;
	check(ringPixels > 200 && img.at(76, 20) != 0xffffd040, "the cutout ring is drawn and its center is cut out");
}

/// The composite's command stream over a software device and over a GL one:
/// the same lines, but for readPixels' image digests.
std::vector<std::string> compositeStream(Device &d, uint64_t &imageHash)
{
	Recorder rec(d);
	composite(rec);
	const Image img = read(rec);
	imageHash = fnv1a64(img.rgba.data(), img.rgba.size());
	std::vector<std::string> lines = rec.lines();
	for (std::string &l : lines)
		if (l.rfind("readPixels ", 0) == 0)
			l = l.substr(0, l.find(" -> "));
	return lines;
}

void testRecorderStreams()
{
	std::printf("-- the composite's command stream over each backend\n");
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(16, 16);
	uint64_t swImage = 0;
	const std::vector<std::string> swLines = compositeStream(*sw, swImage);
	for (Kind k : s_glKinds)
	{
		s_label = kindName(k);
		std::unique_ptr<GLDevice> gl = createGLDevice(16, 16, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(k));
		uint64_t glImage = 0;
		const std::vector<std::string> glLines = compositeStream(*gl, glImage);
		size_t first = 0;
		while (first < swLines.size() && first < glLines.size() && swLines[first] == glLines[first])
			++first;
		if (first < swLines.size() || first < glLines.size())
			std::printf("     first difference at line %zu:\n     software: %s\n     gl:       %s\n", first,
				first < swLines.size() ? swLines[first].c_str() : "(end)", first < glLines.size() ? glLines[first].c_str() : "(end)");
		char what[160];
		std::snprintf(what, sizeof(what), "the recorded command stream equals the software device's (%zu lines; readPixels digests aside)",
			swLines.size());
		check(swLines == glLines, what);
		check(gl->memoryUsed() == sw->memoryUsed(), "the memory budget's charges equal the software device's");
		std::printf("     image digests: software %016llx, %s %016llx\n", (unsigned long long)swImage, kindName(k), (unsigned long long)glImage);
	}
	s_label.clear();
}

// --- main ------------------------------------------------------------------------

/// SDL's offscreen driver and Mesa's llvmpipe through EGL, unless the caller
/// set them (or --any-driver): the tolerances were measured on llvmpipe.
void softwareContext()
{
	setenv("SDL_VIDEO_DRIVER", "offscreen", 0);
	setenv("LIBGL_ALWAYS_SOFTWARE", "1", 0);
	setenv("GALLIUM_DRIVER", "llvmpipe", 0);
	if (!getenv("__EGL_VENDOR_LIBRARY_FILENAMES"))
		for (const char *dir : { "/usr/share/glvnd/egl_vendor.d", "/etc/glvnd/egl_vendor.d", "/usr/local/share/glvnd/egl_vendor.d" })
			if (DIR *d = opendir(dir))
			{
				std::string found;
				while (dirent *e = readdir(d))
					if (std::strstr(e->d_name, "mesa") && std::strstr(e->d_name, ".json"))
						found = std::string(dir) + "/" + e->d_name;
				closedir(d);
				if (!found.empty())
				{
					setenv("__EGL_VENDOR_LIBRARY_FILENAMES", found.c_str(), 1);
					break;
				}
			}
}

} // namespace

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	bool anyDriver = false;
	for (int i = 1; i < argc; ++i)
		if (std::strcmp(argv[i], "--any-driver") == 0)
			anyDriver = true;
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			s_out = argv[++i];
	if (!anyDriver)
		softwareContext();
	std::string why;
	std::unique_ptr<GLDevice> probe = createGLDevice(16, 16, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(GL_CLIP_CONTROL), &why);
	if (!probe)
	{
		std::printf("SKIP: no OpenGL 3.3 core context: %s (SDL_VIDEO_DRIVER=%s)\n", why.c_str(),
			getenv("SDL_VIDEO_DRIVER") ? getenv("SDL_VIDEO_DRIVER") : "(default)");
		return 77;
	}
	std::printf("GL: %s, %s; clip control %s, S3TC %s\n", probe->renderer().c_str(), probe->version().c_str(),
		probe->usesClipControl() ? "yes" : "no", probe->usesNativeDxt() ? "yes" : "no");
	if (!anyDriver && probe->renderer().find("llvmpipe") == std::string::npos)
		std::printf("note: not llvmpipe; the tolerances were measured there\n");
	s_glKinds.push_back(probe->usesClipControl() ? GL_CLIP_CONTROL : GL_PLAIN);
	if (probe->usesClipControl())
		s_glKinds.push_back(GL_PLAIN);
	probe.reset();

	runScene("coverage and the top-left rule", sceneFillRule, kExact);
	runScene("a quad split along either diagonal", sceneQuadDiagonals, kExact);
	runScene("a closed fan of 12", sceneFan, kExact);
	runScene("Gouraud and flat shading", sceneShading, kExact);
	runScene("point sampling, MODULATE, bilinear filtering", sceneTexturing, kExact);
	runScene("DXT1 and DXT5 blocks, decoded", sceneDxtDecoded, kExact);
	runScene("DXT1 and DXT5 blocks, S3TC", sceneDxtNative, { 1, 4, 0, "the driver's S3TC palette rounding (truncating 1/3, 2/3)" });
	runScene("texture stages", sceneCombiner, kExact);
	runScene("blending, alpha test, depth, stencil", sceneBlendAlphaDepthStencil, kExact);
	runScene("culling and clipping", sceneCullAndClip, kExact);
	runScene("lighting and fog", sceneLightingAndFog, kExact);
	runScene("mipmap selection, texture transforms", sceneMipmapsAndTransforms, kExact);
	runScene("the composite scene", sceneComposite,
		{ 1, 700, 48, "Gouraud, blending and trilinear rounding; the ring's texel-boundary ties" });
	testRecorderStreams();

	std::printf("-- image differences against the software device\n");
	for (const SceneStats &s : s_sceneStats)
		for (size_t i = 0; i < s_glKinds.size(); ++i)
			std::printf("     %-48s %-10s %5u of %5u pixels differ, max %3u, %3u beyond %u (tolerance %u pixels, %u ties: %s)\n", s.name.c_str(),
				kindName(s_glKinds[i]), s.worst[i].pixels, s.worst[i].total, s.worst[i].maxChannel, s.worst[i].over, s.tol.maxChannel,
				s.tol.maxPixels, s.tol.ties, s.tol.why);
	std::printf("%s (%d checks, %d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_checks, s_failures);
	return s_failures == 0 ? 0 : 1;
}
