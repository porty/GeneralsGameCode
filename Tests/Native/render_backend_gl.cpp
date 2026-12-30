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

#include "macos_test_windows.h"
#include <SDL3/SDL.h>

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
#include <chrono>
#include <initializer_list>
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
	uint32_t over = 0;		// pixels differing by more than the tolerance's channel bound (and not explained as ties)
	uint32_t explained = 0;	// of the rest: identified ties, within the bound of an alternative software image
	uint32_t inPatch = 0;	// of the rest: within the patch and its own bounds
};

/// A rectangle of every image of a scene that is held to bounds of its own
/// (R, G, B, A), for at most MAXPIXELS pixels beyond the scene's.
struct Patch
{
	uint32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
	uint8_t channels[4] = {};
	uint32_t maxPixels = 0;
	bool holds(uint32_t x, uint32_t y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
};

uint32_t pixelDiff(const Image &a, const Image &b, uint32_t i)
{
	uint32_t m = 0;
	for (int c = 0; c < 4; ++c)
		m = std::max<uint32_t>(m, uint32_t(std::abs(int(a.rgba[i * 4 + c]) - int(b.rgba[i * 4 + c]))));
	return m;
}

/// Whether pixel I of A and B differ beyond BOUNDS (R, G, B, A).
bool beyond(const Image &a, const Image &b, uint32_t i, const uint32_t bounds[4])
{
	for (int c = 0; c < 4; ++c)
		if (uint32_t(std::abs(int(a.rgba[i * 4 + c]) - int(b.rgba[i * 4 + c]))) > bounds[c])
			return true;
	return false;
}

/// A (the software image) against B (GL's), every channel within BOUND but
/// for the pixels counted in over; with ALTERNATIVES (the software device's
/// images with the scene's texel-boundary coordinates nudged either way), a
/// pixel beyond BOUND is a tie when an alternative differs from A there
/// (the sample lies on a texel boundary) and B is within BOUND of that
/// alternative: counted in explained, not in over. A pixel of PATCH within
/// PATCH's bounds is counted in inPatch instead.
Diff compare(const Image &a, const Image &b, uint32_t bound = 0, const std::vector<Image> *alternatives = nullptr,
	const uint8_t *channelBounds = nullptr, const Patch &patch = Patch())
{
	uint32_t bounds[4] = { bound, bound, bound, bound };
	if (channelBounds)
		for (int c = 0; c < 4; ++c)
			bounds[c] = channelBounds[c];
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
		const uint32_t m = pixelDiff(a, b, i);
		if (m)
			++d.pixels;
		d.maxChannel = std::max(d.maxChannel, m);
		if (!beyond(a, b, i, bounds))
			continue;
		bool tie = false;
		if (alternatives)
			for (const Image &alt : *alternatives)
				tie = tie || (alt.w == a.w && alt.h == a.h && pixelDiff(alt, a, i) != 0 && !beyond(alt, b, i, bounds));
		const uint32_t inside[4] = { patch.channels[0], patch.channels[1], patch.channels[2], patch.channels[3] };
		if (tie)
			++d.explained;
		else if (patch.holds(i % a.w, i / a.w) && !beyond(a, b, i, inside))
			++d.inPatch;
		else
			++d.over;
	}
	return d;
}

/// The tolerance a scene's GL image is held to against the software image:
/// at most MAXPIXELS pixels may differ, each by at most MAXCHANNEL in every
/// channel, but for at most TIES identified ties: pixels where the software
/// device's own sample changes when the scene's texel-boundary coordinates
/// are nudged either way (its alternative images, Ctx::alternatives), and
/// GL's pixel is within MAXCHANNEL of such an alternative (GL's
/// interpolation rounds a coordinate exactly on a boundary either way).
/// {0, 0, 0}: identical.
struct Tolerance
{
	uint32_t maxChannel, maxPixels, ties;
	const char *why;
	uint8_t channels[4] = {};	// R, G, B, A bounds instead of MAXCHANNEL when any is set
	Patch patch = {};			// the pixels held to bounds of their own
	const uint8_t *channelBounds() const { return channels[0] | channels[1] | channels[2] | channels[3] ? channels : nullptr; }
	/// Whether a comparison under this tolerance's bounds holds.
	bool holds(const Diff &d) const { return d.pixels <= maxPixels && d.over == 0 && d.explained <= ties && d.inPatch <= patch.maxPixels; }
};

const Tolerance kExact = { 0, 0, 0, "identical" };

// --- Backends ---------------------------------------------------------------

enum Kind { SOFTWARE, GL_CLIP_CONTROL, GL_PLAIN };
const char *kindName(Kind k) { return k == SOFTWARE ? "software" : k == GL_CLIP_CONTROL ? "gl" : "gl-noclip"; }

bool s_releaseDevices = false;	// --release-devices: GLDeviceOptions::debug off (no glGetError per call, no KHR_debug)

GLDeviceOptions glOptions(Kind k, DxtUpload dxt = DxtUpload::Decode)
{
	GLDeviceOptions o;
	o.debug = !s_releaseDevices;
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
	std::vector<std::vector<Image>> alternatives;	// per snap (software only): the tie analysis' images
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

/// Apple's OpenGL (4.1 over Metal, on Apple's GPUs), so on macOS only: Mesa's
/// driver for the same GPUs (Asahi Linux: "Apple M1 (G13G B1)") is another
/// implementation, which nobody has measured.
bool s_appleGpu = false;
bool isAppleOpenGL(const std::string &renderer)
{
#if defined(__APPLE__)
	return renderer.find("Apple") != std::string::npos;
#else
	(void)renderer;
	return false;
#endif
}

/// Where renderTargets blends with the target's own alpha: its second quad,
/// 8 to 15 in both directions, in the target's image, in its texels and,
/// sampled pixel by pixel, in the back buffer (the copy beside it holds only
/// the target's upper half).
const uint32_t kDestAlphaFrom = 8, kDestAlphaTo = 16;

/// The tolerances measured on an Apple M3 Pro (macOS 15.8, "4.1 Metal -
/// 89.4", batch 53) for the scenes that llvmpipe's do not fit; every other
/// scene keeps its own there. They replace a scene's tolerance on Apple's
/// renderer only.
struct AppleTolerance
{
	const char *scene;
	Tolerance tol;
};
const AppleTolerance kAppleTolerances[] = {
	{ "DXT1 and DXT5 blocks, S3TC", { 2, 4, 0, "Apple's S3TC palette rounding" } },
	{ "every texture operation and argument modifier, TEMP", { 1, 30, 0, "Apple's GPU arithmetic: a quantization step" } },
	{ "directional, point and spot lights, specular, material sources", { 1, 2200, 0, "Apple's Gouraud interpolation: a quantization step" } },
	{ "mipmapped cube and volume maps minified, trilinear", { 3, 700, 0, "trilinear: Apple's filter and level weights" } },
	{ "address modes and the border colour", { 1, 260, 0, "Apple's bilinear weights: a quantization step" } },
	{ "trilinear filtering, LOD bias, MAXMIPLEVEL, SetLOD", { 3, 500, 0, "trilinear: Apple's filter and level weights" } },
	// Apple's GPUs blend in tile memory, which keeps more than a 16-bit
	// format's bits until the pass ends; the software device rounds after each
	// draw. So where the software device's 1-bit alpha is 0, a DESTALPHA blend
	// takes the fraction there (the clear's 0x60 / 255: 33 becomes 115), and
	// the alpha falls on either side of a half. So in that quad, and only
	// there, A1R5G5B5's colours may be off by the alpha's error (the clear's
	// 0.38 is lost first, then what the triangle leaves: 0.61 at most, 156 of
	// 255) and the step of 5 bits, and its alpha is not compared
	// (testDestAlphaPatch).
	{ "X1R5G5B5 render targets: drawn, read, locked, copied, sampled", { 9, 110, 0, "one step of 5 bits: blended at a higher precision", { 9, 9, 9, 0 } } },
	{ "A1R5G5B5 render targets: drawn, read, locked, copied, sampled", { 9, 170, 0, "one step of 5 bits; the 1-bit alpha not rounded before DESTALPHA reads it", { 9, 9, 9, 0 },
		{ kDestAlphaFrom, kDestAlphaFrom, kDestAlphaTo, kDestAlphaTo, { 165, 165, 165, 255 }, 64 } } },
	{ "A4R4G4B4, X4R4G4B4 render targets: drawn, read, locked, copied, sampled",
		{ 17, 160, 0, "one step of 4 bits: blended at a higher precision", { 17, 17, 17, 17 } } },
	{ "index and vertex buffers, DISCARD and NOOVERWRITE, nested locks", { 1, 60, 0, "Apple's Gouraud interpolation: a quantization step" } },
	{ "bump environment mapping", { 1, 10, 0, "Apple's GPU arithmetic: a quantization step" } },
};

/// Runs SCENE on the software device and on each GL kind; checks the GL
/// images against the software ones under TOL.
void runScene(const char *name, void (*scene)(Ctx &), Tolerance tol)
{
	std::printf("-- %s\n", name);
	if (s_appleGpu)
		for (const AppleTolerance &a : kAppleTolerances)
			if (std::strcmp(a.scene, name) == 0)
				tol = a.tol;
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
		const size_t images = same ? g.snaps.size() : 0;
		for (size_t k = 0; k < images; ++k)
		{
			const Diff d = compare(sw.snaps[k], g.snaps[k], tol.maxChannel, k < sw.alternatives.size() ? &sw.alternatives[k] : nullptr,
				tol.channelBounds(), tol.patch);
			worst.inPatch = std::max(worst.inPatch, d.inPatch);
			worst.explained = std::max(worst.explained, d.explained);
			if (d.pixels > worst.pixels)
				worst.pixels = d.pixels, worst.total = d.total;
			worst.maxChannel = std::max(worst.maxChannel, d.maxChannel);
			worst.over = std::max(worst.over, d.over);
			if (d.inPatch)
				std::printf("     image %zu: %u pixel(s) of the patch beyond the scene's bounds, within its own (at most %u)\n", k, d.inPatch,
					tol.patch.maxPixels);
			if (!tol.holds(d))
			{
				std::printf("     image %zu: %u of %u pixels differ, by up to %u, %u beyond %u unexplained, %u identified ties (tolerance %u pixels, %u ties)\n",
					k, d.pixels, d.total, d.maxChannel, d.over, tol.maxChannel, d.explained, tol.maxPixels, tol.ties);
				for (uint32_t y = 0, shown = 0; y < g.snaps[k].h && shown < 8; ++y)
					for (uint32_t x = 0; x < g.snaps[k].w && shown < 8; ++x)
						if (sw.snaps[k].at(x, y) != g.snaps[k].at(x, y))
						{
							std::printf("       (%u, %u): software %08x gl %08x\n", x, y, sw.snaps[k].at(x, y), g.snaps[k].at(x, y));
							++shown;
						}
				// The ones beyond the channel bound, which the first eight need not hold.
				uint32_t bounds[4];
				for (int ch = 0; ch < 4; ++ch)
					bounds[ch] = tol.channelBounds() ? tol.channelBounds()[ch] : tol.maxChannel;
				for (uint32_t i = 0, shown = 0; d.over > 0 && i < d.total && shown < 8; ++i)
					if (beyond(sw.snaps[k], g.snaps[k], i, bounds))
					{
						const uint32_t x = i % g.snaps[k].w, y = i / g.snaps[k].w;
						std::printf("       beyond the bound (%u, %u): software %08x gl %08x\n", x, y, sw.snaps[k].at(x, y), g.snaps[k].at(x, y));
						++shown;
					}
				same = false;
			}
		}
		char what[200];
		std::snprintf(what, sizeof(what), "%zu image(s) within tolerance of the software device's (%u pixels, %u, %u ties; worst %u pixels, %u, %u ties, %u unexplained)",
			sw.snaps.size(), tol.maxPixels, tol.maxChannel, tol.ties, worst.pixels, worst.maxChannel, worst.explained, worst.over);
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

// --- Beyond the software test's cases: the rest of the interface ----------------

/// A pretransformed vertex with both colours and one coordinate set.
struct TV { float x, y, z, rhw; uint32_t diffuse, specular; float u, v; };
const uint32_t kTV = FVF_XYZRHW | FVF_DIFFUSE | FVF_SPECULAR | (1u << FVF_TEXCOUNT_SHIFT);

void quadTV(Device &d, float x0, float y0, float x1, float y1, uint32_t diffuse, uint32_t specular, float u0 = 0, float v0 = 0,
	float u1 = 1, float v1 = 1, float z = 0.5f)
{
	const TV v[4] = { { x0, y0, z, 1, diffuse, specular, u0, v0 }, { x1, y0, z, 1, diffuse, specular, u1, v0 },
		{ x0, y1, z, 1, diffuse, specular, u0, v1 }, { x1, y1, z, 1, diffuse, specular, u1, v1 } };
	d.setFvf(kTV);
	d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, v, sizeof(TV));
}

TextureHandle makeFormatTexture(Device &d, Format f, uint32_t w, uint32_t h, uint32_t seed, uint32_t levels = 1,
	TextureType type = TextureType::Texture2D, uint32_t depth = 1)
{
	TextureDesc desc = {};
	desc.type = type;
	desc.width = w;
	desc.height = h;
	desc.depth = depth;
	desc.levels = levels;
	desc.format = f;
	desc.pool = POOL_MANAGED;
	const TextureHandle t = d.createTexture(desc);
	uint32_t x = seed * 2654435761u + 1;
	const uint32_t faces = type == TextureType::Cube ? 6 : 1;
	for (uint32_t face = 0; face < faces; ++face)
		for (uint32_t l = 0; l < d.textureLevels(t); ++l)
		{
			const Box e = d.levelExtent(t, l);
			const LockedBox b = d.lockTexture(t, l, face, nullptr, 0);
			if (!b.data)
				continue;
			const uint32_t rows = formatIsCompressed(f) ? (e.bottom + 3) / 4 : e.bottom;
			const size_t bytes = size_t(b.slicePitch) * e.back;
			(void)rows;
			for (size_t i = 0; i < bytes; ++i)
			{
				x ^= x << 13, x ^= x >> 17, x ^= x << 5;
				static_cast<uint8_t *>(b.data)[i] = uint8_t(x >> 7);
			}
			d.unlockTexture(t, l, face);
		}
	return t;
}

/// Every D3DTOP (bump mapping apart) on the colour and the alpha, plain and
/// with COMPLEMENT / ALPHAREPLICATE / ARG0, a stage to TEMP read back by the
/// next.
void sceneAllOperations(Ctx &c)
{
	Device &d = c.make(64, 32);
	const TextureHandle t = makeTexture(d, 2, 2, { 0xc0804020, 0x40ff8000, 0x8010f0a0, 0xff606060 });
	d.setTexture(0, t);
	d.setRenderState(RS_TEXTUREFACTOR, 0x9030c070);
	int cell = 0;
	for (int variant = 0; variant < 2; ++variant)
		for (uint32_t op = TOP_SELECTARG1; op <= TOP_LERP; ++op)
		{
			if (op == TOP_BUMPENVMAP || op == TOP_BUMPENVMAPLUMINANCE)
				continue;
			const uint32_t a1 = TA_TEXTURE | (variant ? TA_COMPLEMENT : 0), a2 = TA_DIFFUSE | (variant ? TA_ALPHAREPLICATE : 0);
			d.setTextureStageState(0, TSS_COLOROP, op);
			d.setTextureStageState(0, TSS_COLORARG1, a1);
			d.setTextureStageState(0, TSS_COLORARG2, a2);
			d.setTextureStageState(0, TSS_COLORARG0, variant ? TA_SPECULAR : TA_TFACTOR);
			d.setTextureStageState(0, TSS_ALPHAOP, op);
			d.setTextureStageState(0, TSS_ALPHAARG1, a1);
			d.setTextureStageState(0, TSS_ALPHAARG2, a2);
			d.setTextureStageState(0, TSS_ALPHAARG0, TA_TFACTOR);
			const float x = float((cell % 16) * 4), y = float((cell / 16) * 4);
			quadTV(d, x - 0.5f, y - 0.5f, x + 3.5f, y + 3.5f, 0xa0408020 + uint32_t(cell) * 0x01020304u, 0x30a05010, 0, 0, 1, 1);
			++cell;
		}
	// TEMP: stage 0 to TEMP, stage 1 adds TEMP to CURRENT (the diffuse).
	d.setTextureStageState(0, TSS_COLOROP, TOP_MODULATE);
	d.setTextureStageState(0, TSS_COLORARG1, TA_TEXTURE);
	d.setTextureStageState(0, TSS_COLORARG2, TA_DIFFUSE);
	d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	d.setTextureStageState(0, TSS_ALPHAARG1, TA_TEXTURE);
	d.setTextureStageState(0, TSS_RESULTARG, TA_TEMP);
	d.setTextureStageState(1, TSS_COLOROP, TOP_ADD);
	d.setTextureStageState(1, TSS_COLORARG1, TA_TEMP);
	d.setTextureStageState(1, TSS_COLORARG2, TA_CURRENT);
	d.setTextureStageState(1, TSS_ALPHAOP, TOP_SELECTARG1);
	d.setTextureStageState(1, TSS_ALPHAARG1, TA_TEMP | TA_COMPLEMENT);
	quadTV(d, 47.5f, 27.5f, 63.5f, 31.5f, 0x80204060, 0, 0, 0, 1, 1);
	const Image img = c.snap(d);
	check(img.at(0, 0) == 0xc0804020, "SELECTARG1 passes the texel");
}

/// Draws an indexed triangle list from new vertex and index buffers
/// (INDEX32: 32-bit indices), BASE vertices in.
void drawMesh(Device &d, uint32_t fvf, const void *vertices, uint32_t vertexBytes, uint32_t stride, const std::vector<uint32_t> &indices,
	bool index32 = false, uint32_t base = 0)
{
	const BufferHandle vb = d.createBuffer(BufferDesc{ BufferKind::Vertex, vertexBytes + base * stride, USAGE_WRITEONLY, fvf, POOL_MANAGED });
	uint8_t *v = static_cast<uint8_t *>(d.lockBuffer(vb, 0, 0, 0));
	std::memset(v, 0, base * stride);
	std::memcpy(v + base * stride, vertices, vertexBytes);
	d.unlockBuffer(vb);
	const unsigned isz = index32 ? 4 : 2;
	const BufferHandle ib = d.createBuffer(BufferDesc{ index32 ? BufferKind::Index32 : BufferKind::Index16, uint32_t(indices.size() * isz),
		USAGE_WRITEONLY, 0, POOL_MANAGED });
	uint8_t *ip = static_cast<uint8_t *>(d.lockBuffer(ib, 0, 0, 0));
	for (size_t i = 0; i < indices.size(); ++i)
	{
		if (index32)
			std::memcpy(ip + i * 4, &indices[i], 4);
		else
		{
			const uint16_t x = uint16_t(indices[i]);
			std::memcpy(ip + i * 2, &x, 2);
		}
	}
	d.unlockBuffer(ib);
	d.setStreamSource(0, vb, stride);
	d.setIndices(ib, base);
	d.setFvf(fvf);
	d.drawIndexedPrimitive(PT_TRIANGLELIST, 0, vertexBytes / stride, 0, uint32_t(indices.size() / 3));
	d.setStreamSource(0, BufferHandle{ 0 }, 0);
	d.setIndices(BufferHandle{ 0 }, 0);
	d.destroyBuffer(vb);
	d.destroyBuffer(ib);
}

struct NC { float x, y, z, nx, ny, nz; uint32_t diffuse, specular; };
const uint32_t kNC = FVF_XYZ | FVF_NORMAL | FVF_DIFFUSE | FVF_SPECULAR;

/// A 12 x 12 grid in front of the camera, its normals tilted.
void lightGrid(std::vector<NC> &v, std::vector<uint32_t> &idx, float normalScale)
{
	const int n = 12;
	for (int j = 0; j <= n; ++j)
		for (int i = 0; i <= n; ++i)
		{
			const float x = -4.0f + 8.0f * float(i) / n, y = -4.0f + 8.0f * float(j) / n;
			const float nx = 0.6f * (float(i) / n - 0.5f), ny = 0.6f * (float(j) / n - 0.5f);
			v.push_back(NC{ x, y, 6.0f + 0.15f * float(i), nx * normalScale, ny * normalScale, -normalScale,
				0xc0000000u | uint32_t(i * 20) << 16 | uint32_t(j * 20), 0x80000000u | uint32_t(j * 18) << 8 });
		}
	for (int j = 0; j < n; ++j)
		for (int i = 0; i < n; ++i)
		{
			const uint32_t a = uint32_t(j * (n + 1) + i);
			idx.insert(idx.end(), { a, a + n + 1, a + 1, a + 1, a + n + 1, a + n + 2 });
		}
}

void lightSetup(Device &d)
{
	d.setTransform(TS_PROJECTION, perspective(1.0f, 1.0f, 1.0f, 50.0f));
	Matrix4 view = Matrix4::identity();
	view.m[3][0] = 0.25f;
	d.setTransform(TS_VIEW, view);
	d.setRenderState(RS_LIGHTING, 1);
	d.setRenderState(RS_AMBIENT, 0xff102030);
	Material m = {};
	m.diffuse = Color4{ 0.8f, 0.7f, 0.6f, 0.9f };
	m.ambient = Color4{ 0.5f, 0.5f, 0.5f, 1 };
	m.specular = Color4{ 1, 1, 1, 1 };
	m.emissive = Color4{ 0.05f, 0.0f, 0.1f, 0 };
	m.power = 8.0f;
	d.setMaterial(m);
	Light dir = {};
	dir.type = LIGHT_DIRECTIONAL;
	dir.diffuse = Color4{ 0.4f, 0.4f, 0.5f, 1 };
	dir.specular = Color4{ 0.5f, 0.5f, 0.5f, 1 };
	dir.direction = Vec3{ -0.2f, -0.3f, 1.0f };
	Light point = {};
	point.type = LIGHT_POINT;
	point.diffuse = Color4{ 0.9f, 0.3f, 0.1f, 1 };
	point.specular = Color4{ 0.7f, 0.7f, 0.2f, 1 };
	point.ambient = Color4{ 0.1f, 0.0f, 0.0f, 1 };
	point.position = Vec3{ 1.5f, 1.0f, 3.0f };
	point.range = 9.0f;
	point.attenuation0 = 0.3f;
	point.attenuation1 = 0.1f;
	point.attenuation2 = 0.02f;
	Light spot = point;
	spot.type = LIGHT_SPOT;
	spot.diffuse = Color4{ 0.1f, 0.6f, 0.9f, 1 };
	spot.position = Vec3{ -2.0f, -1.0f, 2.0f };
	spot.direction = Vec3{ 0.3f, 0.2f, 1.0f };
	spot.theta = 0.5f;
	spot.phi = 1.2f;
	spot.falloff = 2.0f;
	d.setLight(0, dir);
	d.setLight(1, point);
	d.setLight(3, spot);
	d.enableLight(0, true);
	d.enableLight(1, true);
	d.enableLight(3, true);
	d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG2);
	d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG2);
}

/// Directional, point and spot lights with specular; the material sources
/// from the vertex colours, local and non-local viewers, NORMALIZENORMALS.
void sceneLights(Ctx &c)
{
	std::vector<NC> v, scaled;
	std::vector<uint32_t> idx, idx2;
	lightGrid(v, idx, 1.0f);
	lightGrid(scaled, idx2, 3.0f);
	struct Variant { uint32_t diffuseSrc, ambientSrc, specularSrc, emissiveSrc, colorVertex, localViewer, specular, normalize; bool scaled; };
	const Variant variants[] = {
		{ MCS_MATERIAL, MCS_MATERIAL, MCS_MATERIAL, MCS_MATERIAL, 1, 1, 1, 0, false },
		{ MCS_COLOR1, MCS_COLOR1, MCS_COLOR2, MCS_MATERIAL, 1, 1, 1, 0, false },
		{ MCS_COLOR2, MCS_MATERIAL, MCS_COLOR1, MCS_COLOR2, 1, 0, 1, 0, false },
		{ MCS_COLOR1, MCS_COLOR1, MCS_COLOR2, MCS_MATERIAL, 0, 1, 1, 0, false },
		{ MCS_MATERIAL, MCS_MATERIAL, MCS_MATERIAL, MCS_MATERIAL, 1, 1, 0, 1, true },
	};
	for (const Variant &var : variants)
	{
		Device &d = c.make(48, 48);
		lightSetup(d);
		d.setRenderState(RS_DIFFUSEMATERIALSOURCE, var.diffuseSrc);
		d.setRenderState(RS_AMBIENTMATERIALSOURCE, var.ambientSrc);
		d.setRenderState(RS_SPECULARMATERIALSOURCE, var.specularSrc);
		d.setRenderState(RS_EMISSIVEMATERIALSOURCE, var.emissiveSrc);
		d.setRenderState(RS_COLORVERTEX, var.colorVertex);
		d.setRenderState(RS_LOCALVIEWER, var.localViewer);
		d.setRenderState(RS_SPECULARENABLE, var.specular);
		d.setRenderState(RS_NORMALIZENORMALS, var.normalize);
		const std::vector<NC> &mesh = var.scaled ? scaled : v;
		drawMesh(d, kNC, mesh.data(), uint32_t(mesh.size() * sizeof(NC)), sizeof(NC), idx);
		c.snap(d);
	}
}

/// EXP and EXP2, vertex and table fog, range fog; FOGDENSITY.
void sceneFogModes(Ctx &c)
{
	std::vector<NC> v;
	std::vector<uint32_t> idx;
	lightGrid(v, idx, 1.0f);
	for (int mode = 0; mode < 5; ++mode)
	{
		Device &d = c.make(32, 32);
		d.setTransform(TS_PROJECTION, perspective(1.0f, 1.0f, 1.0f, 50.0f));
		d.setRenderState(RS_FOGENABLE, 1);
		d.setRenderState(RS_FOGCOLOR, 0xff4080c0);
		d.setRenderState(RS_FOGSTART, bitsOf(4.0f));
		d.setRenderState(RS_FOGEND, bitsOf(9.0f));
		d.setRenderState(RS_FOGDENSITY, bitsOf(0.15f));
		const uint32_t fog[5][3] = { { FOG_EXP, FOG_NONE, 0 }, { FOG_EXP2, FOG_NONE, 0 }, { FOG_LINEAR, FOG_NONE, 1 },
			{ FOG_NONE, FOG_EXP, 0 }, { FOG_NONE, FOG_EXP2, 0 } };
		d.setRenderState(RS_FOGVERTEXMODE, fog[mode][0]);
		d.setRenderState(RS_FOGTABLEMODE, fog[mode][1]);
		d.setRenderState(RS_RANGEFOGENABLE, fog[mode][2]);
		drawMesh(d, kNC, v.data(), uint32_t(v.size() * sizeof(NC)), sizeof(NC), idx);
		c.snap(d);
	}
}

/// Camera-space normal and reflection vector generation into a cube map, a
/// COUNT3 texture matrix, a volume texture with three coordinates.
void sceneCubeAndVolume(Ctx &c)
{
	const uint32_t faceColors[6] = { 0xffff0000, 0xff00ffff, 0xff00ff00, 0xffff00ff, 0xff0000ff, 0xffffff00 };
	for (int gen = 0; gen < 3; ++gen)
	{
		Device &d = c.make(32, 32);
		TextureDesc desc = {};
		desc.type = TextureType::Cube;
		desc.width = desc.height = 4;
		desc.depth = 1;
		desc.levels = 1;
		desc.format = FMT_A8R8G8B8;
		desc.pool = POOL_MANAGED;
		const TextureHandle cube = d.createTexture(desc);
		for (uint32_t f = 0; f < 6; ++f)
		{
			const LockedBox b = d.lockTexture(cube, 0, f, nullptr, 0);
			for (uint32_t y = 0; y < 4; ++y)
				for (uint32_t x = 0; x < 4; ++x)
				{
					const uint32_t col = faceColors[f] ^ ((x + y * 4) * 0x00080808u);
					std::memcpy(static_cast<uint8_t *>(b.data) + y * b.pitch + x * 4, &col, 4);
				}
			d.unlockTexture(cube, 0, f);
		}
		d.setTransform(TS_PROJECTION, perspective(1.0f, 1.0f, 1.0f, 50.0f));
		// Off the axes: no reflection vector with two equal major components,
		// no face coordinate on a texel boundary (ties either way).
		Matrix4 view = Matrix4::identity();
		view.m[3][0] = 0.37f;
		view.m[3][1] = -0.21f;
		d.setTransform(TS_VIEW, view);
		d.setTexture(0, cube);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_TEXCOORDINDEX, gen == 0 ? TCI_CAMERASPACENORMAL : TCI_CAMERASPACEREFLECTIONVECTOR);
		if (gen == 2)
		{
			Matrix4 r = Matrix4::identity();	// a rotation about y
			r.m[0][0] = 0.8f, r.m[0][2] = -0.6f, r.m[2][0] = 0.6f, r.m[2][2] = 0.8f;
			d.setTransform(TransformState(TS_TEXTURE0), r);
			d.setTextureStageState(0, TSS_TEXTURETRANSFORMFLAGS, TTFF_COUNT3);
		}
		std::vector<NC> v;
		std::vector<uint32_t> idx;
		lightGrid(v, idx, 1.0f);
		drawMesh(d, kNC, v.data(), uint32_t(v.size() * sizeof(NC)), sizeof(NC), idx);
		c.snap(d);
	}
	Device &d = c.make(16, 16);
	const TextureHandle vol = makeFormatTexture(d, FMT_A8R8G8B8, 4, 4, 7, 1, TextureType::Volume, 4);
	d.setTexture(0, vol);
	d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	struct V3 { float x, y, z, rhw; uint32_t diffuse; float u, v, w; };
	for (int slice = 0; slice < 4; ++slice)
	{
		const float w = 0.125f + 0.25f * float(slice), x0 = float(slice * 4) - 0.5f;
		const V3 q[4] = { { x0, -0.5f, 0.5f, 1, 0xffffffff, 0, 0, w }, { x0 + 4, -0.5f, 0.5f, 1, 0xffffffff, 1, 0, w },
			{ x0, 15.5f, 0.5f, 1, 0xffffffff, 0, 1, w }, { x0 + 4, 15.5f, 0.5f, 1, 0xffffffff, 1, 1, w } };
		d.setFvf(FVF_XYZRHW | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT) | fvfTexCoordSize3(0));
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(V3));
	}
	c.snap(d);
}

/// Mipmapped cube and volume maps minified with trilinear filtering (the
/// level of detail the program's, as for 2D: the software device's
/// derivatives): reflection vectors of the tilted grid into a 16x16 cube,
/// and the receding plane through a 16x16x16 volume.
void sceneMinifiedCubeVolume(Ctx &c)
{
	{
		Device &d = c.make(48, 48);
		const TextureHandle cube = makeFormatTexture(d, FMT_A8R8G8B8, 16, 16, 5, 0, TextureType::Cube);
		d.setTransform(TS_PROJECTION, perspective(1.0f, 1.0f, 1.0f, 50.0f));
		Matrix4 view = Matrix4::identity();
		view.m[3][0] = 0.37f;
		view.m[3][1] = -0.21f;
		view.m[3][2] = 9.0f;	// far: the grid minified
		d.setTransform(TS_VIEW, view);
		d.setTexture(0, cube);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_TEXCOORDINDEX, TCI_CAMERASPACEREFLECTIONVECTOR);
		d.setTextureStageState(0, TSS_MINFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MIPFILTER, TEXF_LINEAR);
		std::vector<NC> v;
		std::vector<uint32_t> idx;
		lightGrid(v, idx, 1.0f);
		drawMesh(d, kNC, v.data(), uint32_t(v.size() * sizeof(NC)), sizeof(NC), idx);
		c.snap(d);
	}
	{
		Device &d = c.make(48, 48);
		const TextureHandle vol = makeFormatTexture(d, FMT_A8R8G8B8, 16, 16, 9, 0, TextureType::Volume, 16);
		d.setTransform(TS_PROJECTION, perspective(1.0f, 1.0f, 1.0f, 50.0f));
		d.setTexture(0, vol);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_MINFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MIPFILTER, TEXF_LINEAR);
		struct XT3 { float x, y, z; uint32_t diffuse; float u, v, w; };
		const XT3 plane[4] = { { -4, -1, 1.5f, 0xffffffff, 0, 0, 0.3f }, { 4, -1, 1.5f, 0xffffffff, 4, 0, 0.3f },
			{ -4, -1, 30, 0xffffffff, 0, 30, 0.7f }, { 4, -1, 30, 0xffffffff, 4, 30, 0.7f } };
		d.setFvf(FVF_XYZ | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT) | fvfTexCoordSize3(0));
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, plane, sizeof(XT3));
		c.snap(d);
	}
	{
		// A cube face clamps at its edges whatever ADDRESSU / ADDRESSV say
		// (Wine's D3D8 cube maps): a 2x2 face, red left, blue right, bilinear
		// over 4 x 4 pixels; the left column samples s = 0.125 (a quarter
		// texel past the left texel's centre towards the edge): red, where
		// WRAP would mix in a quarter of blue.
		Device &d = c.make(4, 4);
		TextureDesc desc = {};
		desc.type = TextureType::Cube;
		desc.width = desc.height = 2;
		desc.depth = 1;
		desc.levels = 1;
		desc.format = FMT_A8R8G8B8;
		desc.pool = POOL_MANAGED;
		const TextureHandle cube = d.createTexture(desc);
		for (uint32_t f = 0; f < 6; ++f)
		{
			const LockedBox b = d.lockTexture(cube, 0, f, nullptr, 0);
			const uint32_t row[2] = { 0xffff0000, 0xff0000ff };
			for (uint32_t y = 0; y < 2; ++y)
				std::memcpy(static_cast<uint8_t *>(b.data) + y * b.pitch, row, 8);
			d.unlockTexture(cube, 0, f);
		}
		d.setTexture(0, cube);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_MINFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_ADDRESSU, TADDRESS_WRAP);
		d.setTextureStageState(0, TSS_ADDRESSV, TADDRESS_WRAP);
		struct V3 { float x, y, z, rhw; uint32_t diffuse; float u, v, w; };
		const V3 q[4] = { { -0.5f, -0.5f, 0.5f, 1, 0xffffffff, -1, 0.5f, 1 }, { 3.5f, -0.5f, 0.5f, 1, 0xffffffff, 1, 0.5f, 1 },
			{ -0.5f, 3.5f, 0.5f, 1, 0xffffffff, -1, -0.5f, 1 }, { 3.5f, 3.5f, 0.5f, 1, 0xffffffff, 1, -0.5f, 1 } };
		d.setFvf(FVF_XYZRHW | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT) | fvfTexCoordSize3(0));
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(V3));
		const Image img = c.snap(d);
		check(img.at(0, 1) == 0xffff0000 && img.at(3, 1) == 0xff0000ff, "a cube face clamps at its edges under WRAP (left column red, right blue)");
	}
}

/// ANISOTROPIC minification on the receding plane: the software device
/// filters it as LINEAR (counted unsupported); GL samples through
/// textureGrad with the analytic gradients, the driver's anisotropic
/// footprint (MAXANISOTROPY 8), so the images differ by design where the
/// footprint is long: the tolerance is that measured on llvmpipe.
void sceneAnisotropic(Ctx &c)
{
	struct XT { float x, y, z; uint32_t diffuse; float u, v; };
	const XT plane[4] = { { -4, -1, 1.5f, 0xffffffff, 0, 0 }, { 4, -1, 1.5f, 0xffffffff, 8, 0 }, { -4, -1, 30, 0xffffffff, 0, 60 },
		{ 4, -1, 30, 0xffffffff, 8, 60 } };
	Device &d = c.make(48, 48);
	d.setTransform(TS_PROJECTION, perspective(1.0f, 1.0f, 1.0f, 50.0f));
	const TextureHandle t = makeFormatTexture(d, FMT_R5G6B5, 32, 32, 11, 0);
	d.setTexture(0, t);
	d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	d.setTextureStageState(0, TSS_MINFILTER, TEXF_ANISOTROPIC);
	d.setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
	d.setTextureStageState(0, TSS_MIPFILTER, TEXF_LINEAR);
	d.setTextureStageState(0, TSS_MAXANISOTROPY, 8);
	d.setFvf(FVF_XYZ | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT));
	d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, plane, sizeof(XT));
	c.snap(d);
}

/// MIN ANISOTROPIC on the mip ladder with MIPMAPLODBIAS above, at and below
/// 0, under MAXMIPLEVEL and SetLOD (the review's scene, batch 36b): the levels
/// are flat colours, so the driver's footprint cannot matter and both devices
/// agree exactly. Magnified pixels take the base level whatever the bias (GL:
/// through the magnification sampler; the minification sampler carries the
/// bias for textureGrad, and GL adds a sampler's bias to an explicit level
/// too). Then a texture magnified 2x with a mip filter and a bias of 0.5:
/// level 0, for MAGFILTER LINEAR and ANISOTROPIC. Then a 64x64 texture of 3
/// levels, MAXMIPLEVEL 2 (its last), on a quad squashed 8:1 (level 3
/// computed): the software device takes level 2 (the base, the last); GL's
/// anisotropic level (log2(8 / 8) = 0) is clamped to the base too.
void sceneAnisotropicLadder(Ctx &c)
{
	struct Case { uint32_t lod, maxMip, mip; float bias; int level[4]; };
	const Case cases[] = { { 0, 0, TEXF_POINT, 0.0f, { 0, 1, 2, 3 } }, { 1, 2, TEXF_LINEAR, 0.0f, { 2, 2, 2, 3 } },
		{ 0, 2, TEXF_POINT, 1.0f, { 2, 2, 3, 4 } }, { 0, 0, TEXF_POINT, 1.0f, { 1, 2, 3, 4 } }, { 0, 2, TEXF_POINT, -1.0f, { 2, 2, 2, 2 } } };
	for (const Case &k : cases)
	{
		Device &d = c.make(128, 64);
		d.setTextureStageState(0, TSS_MINFILTER, TEXF_ANISOTROPIC);
		d.setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MAXANISOTROPY, 4);
		d.setTextureStageState(0, TSS_MIPMAPLODBIAS, bitsOf(k.bias));
		const uint32_t maxMip[1] = { k.maxMip };
		drawMipLadder(d, k.lod, maxMip, 1, k.mip);
		const Image img = c.snap(d);
		bool ok = true;
		for (int q = 0; q < 4; ++q)
			ok = ok && img.at(kMipLadderX[q] + 1, 1) == kMipColors[k.level[q]];
		char what[160];
		std::snprintf(what, sizeof(what), "anisotropic ladder, SetLOD(%u), MAXMIPLEVEL %u, mip filter %u, bias %+.0f: levels %d, %d, %d, %d", k.lod, k.maxMip,
			k.mip, double(k.bias), k.level[0], k.level[1], k.level[2], k.level[3]);
		check(ok, what);
	}
	for (uint32_t mag : { uint32_t(TEXF_LINEAR), uint32_t(TEXF_ANISOTROPIC) })
	{
		Device &d = c.make(128, 128);
		std::vector<uint32_t> level0(64 * 64, kMipColors[0]);
		const TextureHandle t = makeTexture(d, 64, 64, level0, 0);
		for (uint32_t l = 1; l < 7; ++l)
			fillLevel(d, t, l, kMipColors[l]);
		d.setTexture(0, t);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_MINFILTER, TEXF_ANISOTROPIC);
		d.setTextureStageState(0, TSS_MAGFILTER, mag);
		d.setTextureStageState(0, TSS_MIPFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MAXANISOTROPY, 4);
		d.setTextureStageState(0, TSS_MIPMAPLODBIAS, bitsOf(0.5f));
		quadTLT(d, -0.5f, -0.5f, 127.5f, 127.5f, 0xffffffff);	// level -1 computed, -0.5 with the bias: magnified
		const Image img = c.snap(d);
		check(countPixels(img, kMipColors[0]) == 128 * 128, mag == TEXF_LINEAR ? "magnified 2x, MIN ANISOTROPIC, MAG LINEAR, mip LINEAR, bias 0.5: level 0"
																				: "magnified 2x, MIN and MAG ANISOTROPIC, mip LINEAR, bias 0.5: level 0");
	}
	{
		Device &d = c.make(128, 64);
		std::vector<uint32_t> level0(64 * 64, kMipColors[0]);
		const TextureHandle t = makeTexture(d, 64, 64, level0, 3);
		fillLevel(d, t, 1, kMipColors[1]);
		fillLevel(d, t, 2, kMipColors[2]);
		d.setTexture(0, t);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_MINFILTER, TEXF_ANISOTROPIC);
		d.setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MIPFILTER, TEXF_POINT);
		d.setTextureStageState(0, TSS_MAXANISOTROPY, 16);
		d.setTextureStageState(0, TSS_MAXMIPLEVEL, 2);
		quadTLT(d, -0.5f, -0.5f, 63.5f, 7.5f, 0xffffffff);	// 64 x 64 texels on 64 x 8 pixels
		const Image img = c.snap(d);
		check(countPixels(img, kMipColors[2]) == 64 * 8, "a quad squashed 8:1, MIN ANISOTROPIC, MAXMIPLEVEL 2 (the last level): level 2");
	}
}

/// The address modes (point and linear) and the border colour.
void sceneAddressing(Ctx &c)
{
	Device &d = c.make(40, 40);
	const TextureHandle t = makeFormatTexture(d, FMT_A8R8G8B8, 4, 4, 3);
	d.setTexture(0, t);
	d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	d.setTextureStageState(0, TSS_BORDERCOLOR, 0x80ff00ff);
	const uint32_t modes[5] = { TADDRESS_WRAP, TADDRESS_MIRROR, TADDRESS_CLAMP, TADDRESS_BORDER,
		// OpenGL 4.1 without ARB_texture_mirror_clamp_to_edge (Apple's) has no
		// such mode: the device falls back to MIRROR. The game never sets it.
		s_appleGpu ? TADDRESS_MIRROR : TADDRESS_MIRRORONCE };
	if (s_appleGpu)
		std::printf("note: MIRRORONCE is not compared: Apple's OpenGL has no GL_MIRROR_CLAMP_TO_EDGE\n");
	for (int f = 0; f < 2; ++f)
		for (int m = 0; m < 5; ++m)
		{
			d.setTextureStageState(0, TSS_MAGFILTER, f ? TEXF_LINEAR : TEXF_POINT);
			d.setTextureStageState(0, TSS_MINFILTER, f ? TEXF_LINEAR : TEXF_POINT);
			d.setTextureStageState(0, TSS_ADDRESSU, modes[m]);
			d.setTextureStageState(0, TSS_ADDRESSV, modes[(m + 2) % 5]);
			const float x = float(m * 8), y = float(f * 20);
			// No pixel centre on a texel boundary (4u = 1.75x - 4.125, 4v = 0.82 (y + 0.5) - 4).
			quadTV(d, x - 0.5f, y - 0.5f, x + 7.5f, y + 19.5f, 0xffffffff, 0, -1.25f, -1.0f, 2.25f, 3.1f);
		}
	c.snap(d);
}

/// Trilinear filtering on a receding plane; MIPMAPLODBIAS, MAXMIPLEVEL and
/// SetLOD; point mips.
void sceneMipFiltering(Ctx &c)
{
	struct XT { float x, y, z; uint32_t diffuse; float u, v; };
	const XT plane[4] = { { -4, -1, 1.5f, 0xffffffff, 0, 0 }, { 4, -1, 1.5f, 0xffffffff, 8, 0 }, { -4, -1, 30, 0xffffffff, 0, 60 },
		{ 4, -1, 30, 0xffffffff, 8, 60 } };
	for (int variant = 0; variant < 5; ++variant)
	{
		Device &d = c.make(48, 48);
		d.setTransform(TS_PROJECTION, perspective(1.0f, 1.0f, 1.0f, 50.0f));
		const TextureHandle t = makeFormatTexture(d, FMT_R5G6B5, 32, 32, 11, 0);
		d.setTexture(0, t);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_MINFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MIPFILTER, variant == 4 ? TEXF_POINT : TEXF_LINEAR);
		if (variant == 1)
			d.setTextureStageState(0, TSS_MIPMAPLODBIAS, bitsOf(1.0f));
		// Point mips: a bias of 1/16 keeps every pixel's level more than
		// 1/128 from a half (a level of k + 0.5 rounds either way).
		if (variant == 4)
			d.setTextureStageState(0, TSS_MIPMAPLODBIAS, bitsOf(0.0625f));
		if (variant == 2)
			d.setTextureStageState(0, TSS_MAXMIPLEVEL, 2);
		if (variant == 3)
			d.setTextureLod(t, 1);
		d.setFvf(FVF_XYZ | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT));
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, plane, sizeof(XT));
		c.snap(d);
	}
}

/// NORMALIZENORMALS with lighting on and off (camera-space normal generation
/// reads the normal either way), a world scale of 1/4; and specular with a
/// material power of 0 (pow(x, 0) = 1: Wine's D3D8 lighting has no power-0
/// exception, ddraw's legacy lighting has).
void sceneNormalizeAndPower(Ctx &c)
{
	// Columns of an 8x1 texture; u = n.x / 2 + 1/2 (a COUNT2 texture matrix).
	std::vector<uint32_t> cols(8);
	for (uint32_t i = 0; i < 8; ++i)
		cols[i] = 0xff000000u | (i * 0x20u) << 16 | (0xe0u - i * 0x20u);
	struct NV { float x, y, z, nx, ny, nz; };
	const NV quad[4] = { { -4, 4, 2, 0.6f, 0, -0.8f }, { 4, 4, 2, 0.6f, 0, -0.8f }, { -4, -4, 2, 0.6f, 0, -0.8f },
		{ 4, -4, 2, 0.6f, 0, -0.8f } };
	for (int lit = 0; lit < 2; ++lit)
		for (int normalize = 0; normalize < 2; ++normalize)
		{
			Device &d = c.make(8, 8);
			const TextureHandle t = makeTexture(d, 8, 1, cols);
			d.setTexture(0, t);
			d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
			d.setTextureStageState(0, TSS_ADDRESSU, TADDRESS_CLAMP);
			d.setTextureStageState(0, TSS_TEXCOORDINDEX, TCI_CAMERASPACENORMAL);
			Matrix4 m = Matrix4::identity();
			m.m[0][0] = 0.5f, m.m[3][0] = 0.5f, m.m[1][1] = 0.0f, m.m[3][1] = 0.5f;	// (n, 1) * m: (u, v) = (n.x / 2 + 1/2, 1/2)
			d.setTransform(TransformState(TS_TEXTURE0), m);
			d.setTextureStageState(0, TSS_TEXTURETRANSFORMFLAGS, TTFF_COUNT2);
			Matrix4 world = Matrix4::identity();
			world.m[0][0] = world.m[1][1] = world.m[2][2] = 0.25f;
			d.setTransform(TS_WORLD, world);	// the quad (at 4 times the size) covers the target; normals scaled by 4
			d.setRenderState(RS_LIGHTING, lit);
			d.setRenderState(RS_NORMALIZENORMALS, normalize);
			d.setFvf(FVF_XYZ | FVF_NORMAL);
			d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, quad, sizeof(NV));
			const Image img = c.snap(d);
			// The world's scale of 1/4 makes the normal matrix 4: the normal (0.6,
			// 0, -0.8) becomes (2.4, 0, -3.2): u = 1.7, clamped (column 7);
			// normalized u = 0.8 (column 6).
			const uint32_t want = cols[normalize ? 6 : 7];
			char what[120];
			std::snprintf(what, sizeof(what), "lighting %s, NORMALIZENORMALS %s: the camera-space normal %s (column %d)", lit ? "on" : "off",
				normalize ? "on" : "off", normalize ? "normalized" : "as transformed", normalize ? 6 : 7);
			check(countPixels(img, want) == 64, what);
		}
	// Specular, material power 0: a directional light at 37 degrees, n.h =
	// 0.949; specular = material specular * light specular * 1.
	for (int power = 0; power < 2; ++power)
	{
		Device &d = c.make(8, 8);
		d.setRenderState(RS_LIGHTING, 1);
		d.setRenderState(RS_SPECULARENABLE, 1);
		d.setRenderState(RS_LOCALVIEWER, 0);
		Material mat = {};
		mat.diffuse = Color4{ 0, 0, 0, 1 };
		mat.specular = Color4{ 0.25f, 0.25f, 0.25f, 1 };
		mat.power = power ? 8.0f : 0.0f;
		d.setMaterial(mat);
		Light l = {};
		l.type = LIGHT_DIRECTIONAL;
		l.specular = Color4{ 1, 1, 1, 1 };
		l.direction = Vec3{ 0.6f, 0, 0.8f };
		d.setLight(0, l);
		d.enableLight(0, true);
		diffuseOnly(d);
		const NV flat[4] = { { -1, 1, 0.5f, 0, 0, -1 }, { 1, 1, 0.5f, 0, 0, -1 }, { -1, -1, 0.5f, 0, 0, -1 }, { 1, -1, 0.5f, 0, 0, -1 } };
		d.setFvf(FVF_XYZ | FVF_NORMAL);
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, flat, sizeof(NV));
		const Image img = c.snap(d);
		// power 0: 0.25 * 1 = 0x40; power 8: 0.25 * 0.949^8 = 0.1647 = 0x2a.
		const uint32_t want = power ? 0xff2a2a2a : 0xff404040;
		check(countPixels(img, want) == 64, power ? "specular, material power 8: 0.25 * (n.h)^8" : "specular, material power 0: 0.25 * (n.h)^0 = 0.25");
	}
}

/// MAXMIPLEVEL / SetLOD with the magnification and minification kernels
/// apart: magnified pixels take the magnification filter at the base level
/// (GL: a second sampler per stage).
void sceneMipKernels(Ctx &c)
{
	// Magnification and minification kernels apart: at SetLOD(1) a 40-pixel
	// quad (level 0.68) is magnified at level 1, a 24-pixel one (1.42)
	// minified (sizes off the switch-over at exactly 1.0); level 1 a checker,
	// so the kernel shows.
	for (int magLinear = 0; magLinear < 2; ++magLinear)
	{
		Device &d = c.make(128, 64);
		const uint32_t maxMip[1] = { 0 };
		const TextureHandle t = drawMipLadder(d, 1, maxMip, 1, TEXF_POINT);
		const LockedBox b = d.lockTexture(t, 1, 0, nullptr, 0);
		for (uint32_t y = 0; y < 32; ++y)
			for (uint32_t x = 0; x < 32; ++x)
			{
				const uint32_t v = ((x ^ y) & 1) ? 0xffe0c020 : 0xff2040a0;
				std::memcpy(static_cast<uint8_t *>(b.data) + y * b.pitch + x * 4, &v, 4);
			}
		d.unlockTexture(t, 1, 0);
		d.clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
		d.setTextureStageState(0, TSS_MAGFILTER, magLinear ? TEXF_LINEAR : TEXF_POINT);
		d.setTextureStageState(0, TSS_MINFILTER, magLinear ? TEXF_POINT : TEXF_LINEAR);
		quadTLT(d, -0.5f, -0.5f, 39.5f, 39.5f, 0xffffffff, 1.0f / 256.0f, 1.0f / 256.0f, 1.0f + 1.0f / 256.0f, 1.0f + 1.0f / 256.0f);
		quadTLT(d, 63.5f, -0.5f, 87.5f, 23.5f, 0xffffffff, 1.0f / 256.0f, 1.0f / 256.0f, 1.0f + 1.0f / 256.0f, 1.0f + 1.0f / 256.0f);
		c.snap(d);
	}
	// MAXMIPLEVEL beyond the last level (9 on a texture of 3 levels): the
	// base is the last level, 2 (a 16x16 checker); a quad minified past it
	// (64 texels on 8 pixels: level 3) takes the minification kernel
	// (LINEAR: the checker's two colours blended), not the magnification one.
	{
		Device &d = c.make(16, 16);
		const TextureHandle t = makeTexture(d, 64, 64, std::vector<uint32_t>(64 * 64, kMipColors[0]), 3);
		fillLevel(d, t, 1, kMipColors[1]);
		const LockedBox b = d.lockTexture(t, 2, 0, nullptr, 0);
		for (uint32_t y = 0; y < 16; ++y)
			for (uint32_t x = 0; x < 16; ++x)
			{
				const uint32_t v = ((x ^ y) & 1) ? 0xffe0c020 : 0xff2040a0;
				std::memcpy(static_cast<uint8_t *>(b.data) + y * b.pitch + x * 4, &v, 4);
			}
		d.unlockTexture(t, 2, 0);
		d.setTexture(0, t);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_MAGFILTER, TEXF_POINT);
		d.setTextureStageState(0, TSS_MINFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MIPFILTER, TEXF_POINT);
		d.setTextureStageState(0, TSS_MAXMIPLEVEL, 9);
		quadTLT(d, -0.5f, -0.5f, 7.5f, 7.5f, 0xffffffff, 1.0f / 256.0f, 1.0f / 256.0f, 1.0f + 1.0f / 256.0f, 1.0f + 1.0f / 256.0f);
		const Image img = c.snap(d);
		check(countPixels(img, 0xffe0c020) == 0 && countPixels(img, 0xff2040a0) == 0,
			"MAXMIPLEVEL 9 on 3 levels, minified past the last: the last level through the minification kernel (no texel of the checker unblended)");
	}
}

/// MAXMIPLEVEL and SetLOD as a clamp of the computed level, per stage (the
/// review's scenes): the ladder (drawMipLadder) in every mode, checked by hand
/// on each backend; one texture on two stages with different MAXMIPLEVELs; a
/// 2-level texture (red, green) on two stages with MAXMIPLEVEL 0 and 1 drawn
/// 1:1 (yellow); magnification and minification kernels apart at the base;
/// mipmapped cube and volume maps under the same clamps.
void sceneMipClamp(Ctx &c)
{
	struct Case { uint32_t lod, maxMip, mip; int level[4]; };
	const Case cases[] = { { 0, 0, TEXF_POINT, { 0, 1, 2, 3 } }, { 1, 0, TEXF_POINT, { 1, 1, 2, 3 } }, { 1, 0, TEXF_LINEAR, { 1, 1, 2, 3 } },
		{ 0, 2, TEXF_POINT, { 2, 2, 2, 3 } }, { 1, 2, TEXF_LINEAR, { 2, 2, 2, 3 } }, { 0, 2, TEXF_NONE, { 0, 0, 0, 0 } },
		{ 1, 2, TEXF_NONE, { 1, 1, 1, 1 } } };
	for (const Case &k : cases)
	{
		Device &d = c.make(128, 64);
		const uint32_t maxMip[1] = { k.maxMip };
		drawMipLadder(d, k.lod, maxMip, 1, k.mip);
		const Image img = c.snap(d);
		bool ok = true;
		for (int q = 0; q < 4; ++q)
			ok = ok && img.at(kMipLadderX[q] + 1, 1) == kMipColors[k.level[q]];
		char what[120];
		std::snprintf(what, sizeof(what), "ladder, SetLOD(%u), MAXMIPLEVEL %u, mip filter %u: levels %d, %d, %d, %d", k.lod, k.maxMip, k.mip,
			k.level[0], k.level[1], k.level[2], k.level[3]);
		check(ok, what);
	}
	{
		Device &d = c.make(128, 64);
		const uint32_t maxMip[2] = { 0, 2 };
		drawMipLadder(d, 0, maxMip, 2, TEXF_POINT);
		const Image img = c.snap(d);
		const int second[4] = { 2, 2, 2, 3 };
		bool ok = true;
		for (int q = 0; q < 4; ++q)
			ok = ok && img.at(kMipLadderX[q] + 1, 1) == mipSum(q, second[q]);
		check(ok, "one texture on stages 0 and 1, MAXMIPLEVEL 0 and 2: each stage its own clamp");
	}
	{
		Device &d = c.make(16, 16);
		const TextureHandle t = makeTexture(d, 16, 16, std::vector<uint32_t>(256, 0xffff0000), 2);
		fillLevel(d, t, 1, 0xff00ff00);
		for (uint32_t s = 0; s < 2; ++s)
		{
			d.setTexture(s, t);
			d.setTextureStageState(s, TSS_COLOROP, s ? TOP_ADD : TOP_SELECTARG1);
			d.setTextureStageState(s, TSS_MIPFILTER, TEXF_POINT);
			d.setTextureStageState(s, TSS_MAXMIPLEVEL, s);
		}
		quadTLT(d, -0.5f, -0.5f, 15.5f, 15.5f, 0xffffffff);
		const Image img = c.snap(d);
		check(countPixels(img, 0xffffff00) == 256, "red level 0 plus green level 1 (MAXMIPLEVEL 0 and 1 on two stages): all 256 pixels yellow");
	}
	// Cube (8x8, 4 levels) and volume (8x8x8, 4 levels) maps, level k in
	// kMipColors[k] on every face and slice, on quads of 8, 4 and 2 pixels:
	// unclamped, MAXMIPLEVEL 1, SetLOD(2) without a mip filter. The cube's
	// directions have a major axis of 2 (the derivatives scaled by 0.5 / 2:
	// computed levels 0, 1, 2); the volume's w runs 0.25 .. 2.25 with u, so
	// its depth adds to the level (8 / S * sqrt(5): levels 1.16, 2.16, 3.16).
	for (int volume = 0; volume < 2; ++volume)
		for (int mode = 0; mode < 3; ++mode)
		{
			Device &d = c.make(16, 8);
			TextureDesc desc = {};
			desc.type = volume ? TextureType::Volume : TextureType::Cube;
			desc.width = desc.height = 8;
			desc.depth = volume ? 8 : 1;
			desc.levels = 4;
			desc.format = FMT_A8R8G8B8;
			desc.pool = POOL_MANAGED;
			const TextureHandle t = d.createTexture(desc);
			for (uint32_t f = 0; f < (volume ? 1u : 6u); ++f)
				for (uint32_t l = 0; l < 4; ++l)
				{
					const Box e = d.levelExtent(t, l);
					const LockedBox b = d.lockTexture(t, l, f, nullptr, 0);
					for (uint32_t z = 0; z < e.back; ++z)
						for (uint32_t y = 0; y < e.bottom; ++y)
							for (uint32_t x = 0; x < e.right; ++x)
								std::memcpy(static_cast<uint8_t *>(b.data) + z * b.slicePitch + y * b.pitch + x * 4, &kMipColors[l], 4);
					d.unlockTexture(t, l, f);
				}
			d.setTexture(0, t);
			d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
			d.setTextureStageState(0, TSS_MIPFILTER, mode == 2 ? TEXF_NONE : TEXF_POINT);
			d.setTextureStageState(0, TSS_MAXMIPLEVEL, mode == 1 ? 1 : 0);
			d.setTextureLod(t, mode == 2 ? 2 : 0);
			struct V3 { float x, y, z, rhw; uint32_t diffuse; float u, v, w; };
			d.setFvf(FVF_XYZRHW | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT) | fvfTexCoordSize3(0));
			const float xs[3] = { 0, 8, 12 };
			for (int q = 0; q < 3; ++q)
			{
				const float x0 = xs[q] - 0.5f, s = float(8 >> q), x1 = x0 + s, y1 = s - 0.5f;
				// Cube: the +z face, directions (-2..2, 2..-2, 2); volume: u, v in 0..1, w = 0.25 + 2u.
				const float lo = volume ? 0.0f : -2.0f, hi = volume ? 1.0f : 2.0f, top = volume ? 0.0f : 2.0f, bottom = volume ? 1.0f : -2.0f;
				const float w0 = volume ? 0.25f : 2.0f, w1 = volume ? 2.25f : 2.0f;
				const V3 v[4] = { { x0, -0.5f, 0.5f, 1, 0xffffffff, lo, top, w0 }, { x1, -0.5f, 0.5f, 1, 0xffffffff, hi, top, w1 },
					{ x0, y1, 0.5f, 1, 0xffffffff, lo, bottom, w0 }, { x1, y1, 0.5f, 1, 0xffffffff, hi, bottom, w1 } };
				d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, v, sizeof(V3));
			}
			const Image img = c.snap(d);
			const int cubeLevels[3][3] = { { 0, 1, 2 }, { 1, 1, 2 }, { 2, 2, 2 } }, volumeLevels[3][3] = { { 1, 2, 3 }, { 1, 2, 3 }, { 2, 2, 2 } };
			const int (&levels)[3][3] = volume ? volumeLevels : cubeLevels;
			bool ok = true;
			for (int q = 0; q < 3; ++q)
				ok = ok && img.at(uint32_t(xs[q]), 0) == kMipColors[levels[mode][q]];
			char what[120];
			std::snprintf(what, sizeof(what), "%s map on 8, 4, 2 pixels, %s: levels %d, %d, %d", volume ? "volume" : "cube",
				mode == 0 ? "unclamped" : mode == 1 ? "MAXMIPLEVEL 1" : "SetLOD(2), no mip filter", levels[mode][0], levels[mode][1], levels[mode][2]);
			check(ok, what);
		}
}

/// The state the review's surviving mutants changed unseen (Fable 5.2,
/// batch 36), each where it decides the image, checked by hand on both
/// backends and compared exactly: a viewport's own depth range deciding a
/// depth test; distinct STENCILFAIL / STENCILZFAIL / PASS operations, a
/// STENCILMASK below 0xff, a reference above 0x7f, STENCILWRITEMASK on a
/// draw and (ignored) on a clear; clip planes in world space under a
/// non-identity view; an asymmetric border colour; the alpha test on the
/// rounded 8-bit alpha; ZBIAS's magnitude; the viewport's scissor away from
/// the origin; pretransformed depth beyond 0..1 clamped, not clipped.
void sceneStateEdges(Ctx &c)
{
	// A viewport's depth range: a quad at z 0.6 through MinZ 0.5 .. MaxZ 1
	// lands at 0.8; a quad at z 0.7 through 0 .. 1 (0.7) then passes LESS.
	{
		Device &d = c.make(16, 16);
		d.setRenderState(RS_ZENABLE, 1);
		d.setRenderState(RS_ZFUNC, CMP_LESS);
		const Viewport near = { 0, 0, 16, 16, 0.5f, 1.0f }, full = { 0, 0, 16, 16, 0.0f, 1.0f };
		const CVertex blue[4] = { { -1, 1, 0.6f, 0xff0000ff }, { 1, 1, 0.6f, 0xff0000ff }, { -1, -1, 0.6f, 0xff0000ff }, { 1, -1, 0.6f, 0xff0000ff } };
		const CVertex red[4] = { { -1, 1, 0.7f, 0xffff0000 }, { 0, 1, 0.7f, 0xffff0000 }, { -1, -1, 0.7f, 0xffff0000 }, { 0, -1, 0.7f, 0xffff0000 } };
		diffuseOnly(d);
		d.setFvf(kC);
		d.setViewport(near);
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, blue, sizeof(CVertex));
		d.setViewport(full);
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, red, sizeof(CVertex));
		const Image img = c.snap(d);
		check(countPixels(img, 0xffff0000) == 128 && countPixels(img, 0xff0000ff) == 128,
			"depth range 0.5 .. 1 puts z 0.6 at 0.8: a later z 0.7 through 0 .. 1 passes LESS (the left half red)");
	}
	// Stencil: the left half REPLACEd with 0x8c; then EQUAL 0x0c under
	// STENCILMASK 0x0f with FAIL INCR, ZFAIL INVERT, PASS DECRSAT, the top
	// half failing the depth test: left top 0x73 (ZFAIL), left bottom 0x8b
	// (PASS), right 0x01 (FAIL). STENCILWRITEMASK 0xf0 on a REPLACE of 0x00
	// over the right bottom quarter: 0x01 kept (0x01 & 0x0f). Each value
	// shown by its own colour (EQUAL, mask 0xff).
	{
		Device &d = c.make(16, 16);
		diffuseOnly(d);
		d.setRenderState(RS_ZENABLE, 1);
		d.setRenderState(RS_ZFUNC, CMP_LESS);
		quadTL(d, -0.5f, -0.5f, 15.5f, 7.5f, 0.2f, 0xff000000);	// depth 0.2 over the top half
		d.setRenderState(RS_ZWRITEENABLE, 0);
		d.setRenderState(RS_STENCILENABLE, 1);
		d.setRenderState(RS_STENCILFUNC, CMP_ALWAYS);
		d.setRenderState(RS_STENCILPASS, STENCILOP_REPLACE);
		d.setRenderState(RS_STENCILZFAIL, STENCILOP_REPLACE);
		d.setRenderState(RS_STENCILREF, 0x8c);
		d.setRenderState(RS_ZFUNC, CMP_ALWAYS);
		quadTL(d, -0.5f, -0.5f, 7.5f, 15.5f, 0.5f, 0xff000000);
		d.setRenderState(RS_ZFUNC, CMP_LESS);
		d.setRenderState(RS_STENCILFUNC, CMP_EQUAL);
		d.setRenderState(RS_STENCILREF, 0x0c);
		d.setRenderState(RS_STENCILMASK, 0x0f);
		d.setRenderState(RS_STENCILFAIL, STENCILOP_INCR);
		d.setRenderState(RS_STENCILZFAIL, STENCILOP_INVERT);
		d.setRenderState(RS_STENCILPASS, STENCILOP_DECRSAT);
		quadTL(d, -0.5f, -0.5f, 15.5f, 15.5f, 0.5f, 0xff000000);
		d.setRenderState(RS_STENCILFUNC, CMP_ALWAYS);
		d.setRenderState(RS_STENCILPASS, STENCILOP_REPLACE);
		d.setRenderState(RS_STENCILFAIL, STENCILOP_KEEP);
		d.setRenderState(RS_STENCILZFAIL, STENCILOP_KEEP);
		d.setRenderState(RS_STENCILREF, 0x00);
		d.setRenderState(RS_STENCILMASK, 0xff);
		d.setRenderState(RS_STENCILWRITEMASK, 0xf0);
		d.setRenderState(RS_ZFUNC, CMP_ALWAYS);
		quadTL(d, 7.5f, 7.5f, 15.5f, 15.5f, 0.5f, 0xff000000);
		d.setRenderState(RS_STENCILWRITEMASK, 0xff);
		d.setRenderState(RS_STENCILPASS, STENCILOP_KEEP);
		d.setRenderState(RS_STENCILFUNC, CMP_EQUAL);
		const uint32_t values[3] = { 0x73, 0x8b, 0x01 }, colours[3] = { 0xffff0000, 0xff00ff00, 0xff0000ff };
		for (int k = 0; k < 3; ++k)
		{
			d.setRenderState(RS_STENCILREF, values[k]);
			quadTL(d, -0.5f, -0.5f, 15.5f, 15.5f, 0.5f, colours[k]);
		}
		Image img = c.snap(d);
		check(countPixels(img, 0xffff0000) == 64 && countPixels(img, 0xff00ff00) == 64 && countPixels(img, 0xff0000ff) == 128
				&& img.at(2, 2) == 0xffff0000 && img.at(2, 12) == 0xff00ff00 && img.at(12, 12) == 0xff0000ff,
			"stencil fail INCR, zfail INVERT, pass DECRSAT under STENCILMASK 0x0f, reference 0x8c, WRITEMASK 0xf0");
		// A clear sets every stencil bit whatever STENCILWRITEMASK says
		// (D3D8; Wine clears with the mask at ~0).
		d.setRenderState(RS_STENCILWRITEMASK, 0x0f);
		d.clear(CLEAR_STENCIL, 0, 1.0f, 0xa5, nullptr, 0);
		d.setRenderState(RS_STENCILWRITEMASK, 0xff);
		d.setRenderState(RS_STENCILREF, 0xa5);
		quadTL(d, -0.5f, -0.5f, 15.5f, 15.5f, 0.5f, 0xffffffff);
		img = c.snap(d);
		check(countPixels(img, 0xffffffff) == 256, "a stencil clear under STENCILWRITEMASK 0x0f sets every bit (0xa5 everywhere)");
	}
	// A clip plane in world space under a view that moves and turns the
	// scene: x < 0.25 (world) clipped away.
	{
		Device &d = c.make(16, 16);
		diffuseOnly(d);
		Matrix4 view = Matrix4::identity();
		view.m[0][0] = 0.8f, view.m[0][1] = 0.6f, view.m[1][0] = -0.6f, view.m[1][1] = 0.8f;	// turned about z
		view.m[3][0] = 0.3f;
		d.setTransform(TS_VIEW, view);
		const float plane[4] = { 1, 0, 0, -0.25f };
		d.setClipPlane(0, plane);
		d.setRenderState(RS_CLIPPLANEENABLE, 1);
		const CVertex q[4] = { { -2, 2, 0.5f, 0xffffff00 }, { 2, 2, 0.5f, 0xffffff00 }, { -2, -2, 0.5f, 0xffffff00 }, { 2, -2, 0.5f, 0xffffff00 } };
		d.setFvf(kC);
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(CVertex));
		const Image img = c.snap(d);
		const uint32_t n = countPixels(img, 0xffffff00);
		char what[120];
		std::snprintf(what, sizeof(what), "a world-space clip plane under a turned and moved view keeps part of the target (%u pixels)", n);
		check(n > 40 && n < 216, what);
	}
	// An asymmetric border colour.
	{
		Device &d = c.make(8, 8);
		const TextureHandle t = makeTexture(d, 2, 2, { 0xff808080, 0xff808080, 0xff808080, 0xff808080 });
		d.setTexture(0, t);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_ADDRESSU, TADDRESS_BORDER);
		d.setTextureStageState(0, TSS_ADDRESSV, TADDRESS_BORDER);
		d.setTextureStageState(0, TSS_BORDERCOLOR, 0xc02060e0);
		quadTLT(d, -0.5f, -0.5f, 7.5f, 7.5f, 0xffffffff, -0.5f, -0.5f, 1.5f, 1.5f);
		const Image img = c.snap(d);
		check(img.at(0, 0) == 0xc02060e0 && img.at(4, 4) == 0xff808080, "BORDER: the border colour 0xc02060e0 (red, green, blue, alpha apart)");
	}
	// The alpha test on the rounded 8-bit alpha: alpha falls from 0x84 to
	// 0x7c across 64 pixels (an eighth of a step a pixel); EQUAL 0x80 keeps
	// the pixels whose alpha rounds to 0x80.
	{
		Device &d = c.make(64, 4);
		diffuseOnly(d);
		d.setRenderState(RS_ALPHATESTENABLE, 1);
		d.setRenderState(RS_ALPHAFUNC, CMP_EQUAL);
		d.setRenderState(RS_ALPHAREF, 0x80);
		const TLVertex q[4] = { { -0.5f, -0.5f, 0.5f, 1, 0x84ffffff }, { 63.5f, -0.5f, 0.5f, 1, 0x7cffffff }, { -0.5f, 3.5f, 0.5f, 1, 0x84ffffff },
			{ 63.5f, 3.5f, 0.5f, 1, 0x7cffffff } };
		d.setFvf(kTL);
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(TLVertex));
		const Image img = c.snap(d);
		uint32_t kept = 0;
		for (uint32_t x = 0; x < 64; ++x)
			kept += (img.at(x, 1) & 0x00ffffff) == 0x00ffffff;
		char what[120];
		std::snprintf(what, sizeof(what), "alpha EQUAL 0x80 on a gradient 0x84 .. 0x7c: the pixels rounding to 0x80 kept (%u of 64: x = 28 .. 35)", kept);
		// alpha(x) = 132 - (x + 0.5) / 8: rounds to 128 for x = 28 .. 35 (truncation would keep 32 .. 39).
		const auto keptAt = [&](uint32_t x) { return (img.at(x, 1) & 0x00ffffff) == 0x00ffffff; };
		check(kept == 8 && keptAt(28) && keptAt(35) && !keptAt(27) && !keptAt(36), what);
	}
	// ZBIAS's magnitude: 256 units of the 24-bit depth a step. A quad 200
	// units behind one drawn first passes LESS with ZBIAS 1; one 320 units
	// behind does not.
	{
		Device &d = c.make(16, 8);
		diffuseOnly(d);
		d.setRenderState(RS_ZENABLE, 1);
		d.setRenderState(RS_ZFUNC, CMP_LESS);
		quadTL(d, -0.5f, -0.5f, 15.5f, 7.5f, 0.5f, 0xff000000);
		d.setRenderState(RS_ZBIAS, 1);
		quadTL(d, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f + 200.0f / 16777215.0f, 0xff00ff00);
		quadTL(d, 7.5f, -0.5f, 15.5f, 7.5f, 0.5f + 320.0f / 16777215.0f, 0xffff0000);
		const Image img = c.snap(d);
		check(countPixels(img, 0xff00ff00) == 64 && countPixels(img, 0xffff0000) == 0,
			"ZBIAS 1 (256 depth units): 200 units behind passes, 320 units behind does not");
	}
	// The viewport's scissor away from the origin: a pretransformed quad over
	// the whole target drawn within the viewport (3, 5) 6 x 4 only.
	{
		Device &d = c.make(16, 16);
		diffuseOnly(d);
		const Viewport vp = { 3, 5, 6, 4, 0.0f, 1.0f };
		d.setViewport(vp);
		quadTL(d, -0.5f, -0.5f, 15.5f, 15.5f, 0.5f, 0xff00ffff);
		const Image img = c.snap(d);
		check(countPixels(img, 0xff00ffff) == 24 && img.at(3, 5) == 0xff00ffff && img.at(8, 8) == 0xff00ffff && img.at(2, 5) == 0xff000000,
			"a pretransformed quad within the viewport (3, 5) 6 x 4: 24 pixels");
	}
	// GREATER on an equal depth fails (GREATEREQUAL would pass); DECR from
	// 0 wraps to 0xff (DECRSAT would stay); a clear rectangle beyond the
	// viewport clears within it only; XYZB2 vertices (two blend weights
	// skipped) drawn where they are.
	{
		Device &d = c.make(16, 16);
		diffuseOnly(d);
		d.setRenderState(RS_ZENABLE, 1);
		d.setRenderState(RS_ZFUNC, CMP_LESSEQUAL);
		quadTL(d, -0.5f, -0.5f, 15.5f, 15.5f, 0.5f, 0xff202020);
		d.setRenderState(RS_ZFUNC, CMP_GREATER);
		quadTL(d, -0.5f, -0.5f, 7.5f, 15.5f, 0.5f, 0xffff0000);
		d.setRenderState(RS_ZFUNC, CMP_ALWAYS);
		d.setRenderState(RS_STENCILENABLE, 1);
		d.setRenderState(RS_STENCILFUNC, CMP_ALWAYS);
		d.setRenderState(RS_STENCILPASS, STENCILOP_DECR);
		d.setRenderState(RS_COLORWRITEENABLE, 0);
		quadTL(d, 7.5f, -0.5f, 15.5f, 7.5f, 0.5f, 0xffffffff);
		d.setRenderState(RS_COLORWRITEENABLE, 0xf);
		d.setRenderState(RS_STENCILPASS, STENCILOP_KEEP);
		d.setRenderState(RS_STENCILFUNC, CMP_EQUAL);
		d.setRenderState(RS_STENCILREF, 0xff);
		quadTL(d, -0.5f, -0.5f, 15.5f, 15.5f, 0.5f, 0xff00ff00);
		d.setRenderState(RS_STENCILENABLE, 0);
		const Viewport vp = { 2, 10, 4, 4, 0.0f, 1.0f };
		d.setViewport(vp);
		const Rect all = { 0, 0, 16, 16 };
		d.clear(CLEAR_TARGET, 0xff0000ff, 1.0f, 0, &all, 1);
		const Viewport whole = { 0, 0, 16, 16, 0.0f, 1.0f };
		d.setViewport(whole);
		struct B2 { float x, y, z, b0, b1; uint32_t c; };
		const B2 q[4] = { { 0.0f, 0.0f, 0.5f, 0.3f, 0.7f, 0xffffff00 }, { 1.0f, 0.0f, 0.5f, 0.3f, 0.7f, 0xffffff00 },
			{ 0.0f, -1.0f, 0.5f, 0.3f, 0.7f, 0xffffff00 }, { 1.0f, -1.0f, 0.5f, 0.3f, 0.7f, 0xffffff00 } };
		d.setFvf(FVF_XYZB2 | FVF_DIFFUSE);
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(B2));
		const Image img = c.snap(d);
		check(img.at(3, 3) == 0xff202020 && countPixels(img, 0xffff0000) == 0, "GREATER on an equal depth fails");
		check(img.at(12, 3) == 0xff00ff00 && img.at(12, 6) == 0xff00ff00, "stencil DECR from 0 wraps to 0xff");
		check(countPixels(img, 0xff0000ff) == 16 && img.at(2, 10) == 0xff0000ff && img.at(1, 10) != 0xff0000ff,
			"a clear rectangle over the target clears the viewport (2, 10) 4 x 4 only");
		check(countPixels(img, 0xffffff00) == 64 && img.at(12, 12) == 0xffffff00, "XYZB2 vertices: the bottom right quarter");
	}
	// Pretransformed depth beyond 0 .. 1: clamped, never clipped.
	{
		Device &d = c.make(16, 8);
		diffuseOnly(d);
		d.setRenderState(RS_ZENABLE, 1);
		d.setRenderState(RS_ZFUNC, CMP_LESSEQUAL);
		quadTL(d, -0.5f, -0.5f, 7.5f, 7.5f, 1.5f, 0xffff00ff);
		quadTL(d, 7.5f, -0.5f, 15.5f, 7.5f, -0.5f, 0xff00ff00);
		const Image img = c.snap(d);
		check(countPixels(img, 0xffff00ff) == 64 && countPixels(img, 0xff00ff00) == 64,
			"pretransformed z 1.5 and -0.5 clamped to 1 and 0 (drawn, LESSEQUAL against the clear's 1.0)");
	}
}

/// Stage combinations where CURRENT's alpha is not the diffuse alpha: a
/// BLENDCURRENTALPHA stage, an alpha DISABLE stage passing CURRENT on,
/// DOTPRODUCT3 replicated into the alpha (read back from the target).
void sceneCurrentAlpha(Ctx &c)
{
	Device &d = c.make(24, 8);
	const TextureHandle t = makeTexture(d, 2, 2, { 0x40c08040, 0x40c08040, 0x40c08040, 0x40c08040 });
	d.setTexture(0, t);
	d.setRenderState(RS_TEXTUREFACTOR, 0xff20e060);
	d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	d.setTextureStageState(0, TSS_COLORARG1, TA_TEXTURE);
	d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	d.setTextureStageState(0, TSS_ALPHAARG1, TA_TEXTURE);	// CURRENT's alpha 0x40, the diffuse alpha 0xc0
	// BLENDCURRENTALPHA: TFACTOR * 0.25 + DIFFUSE * 0.75.
	d.setTextureStageState(1, TSS_COLOROP, TOP_BLENDCURRENTALPHA);
	d.setTextureStageState(1, TSS_COLORARG1, TA_TFACTOR);
	d.setTextureStageState(1, TSS_COLORARG2, TA_DIFFUSE);
	d.setTextureStageState(1, TSS_ALPHAOP, TOP_DISABLE);	// CURRENT's alpha (0x40) on
	quadTLT(d, -0.5f, -0.5f, 7.5f, 7.5f, 0xc0000000 | 0x00406080);
	// DOTPRODUCT3 of the texture and TFACTOR, replicated into the alpha.
	d.setTextureStageState(1, TSS_COLOROP, TOP_DISABLE);
	d.setTextureStageState(0, TSS_COLOROP, TOP_DOTPRODUCT3);
	d.setTextureStageState(0, TSS_COLORARG2, TA_TFACTOR);
	d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	d.setTextureStageState(0, TSS_ALPHAARG1, TA_DIFFUSE);
	quadTLT(d, 7.5f, -0.5f, 15.5f, 7.5f, 0xc0406080);
	const Image img = c.snap(d);
	// 0.25 * (0x20, 0xe0, 0x60) + 0.75 * (0x40, 0x60, 0x80) = (0x38, 0x80, 0x78), alpha 0x40.
	check(img.at(3, 3) == 0x40388078, "BLENDCURRENTALPHA weights by CURRENT's alpha (0x40), an alpha DISABLE stage passes CURRENT's alpha");
	const uint32_t dot = img.at(11, 3);
	check((dot >> 24) == (dot & 0xff) && ((dot >> 16) & 0xff) == (dot & 0xff), "DOTPRODUCT3's result replicated into the alpha");
}

/// Under a view that turns the scene (its normal matrix not symmetric):
/// lighting a tilted quad, CAMERASPACEPOSITION coordinates; and
/// pretransformed vertices with RHW varying (perspective-correct
/// coordinates through a linear-filtered gradient).
void sceneTurnedView(Ctx &c)
{
	{
		Device &d = c.make(16, 16);
		Matrix4 view = Matrix4::identity();
		view.m[0][0] = 0.8f, view.m[0][1] = 0.6f, view.m[1][0] = -0.6f, view.m[1][1] = 0.8f;
		view.m[3][2] = 2.0f;
		d.setTransform(TS_VIEW, view);
		d.setTransform(TS_PROJECTION, perspective(1.0f, 1.0f, 1.0f, 50.0f));
		d.setRenderState(RS_LIGHTING, 1);
		Material m = {};
		m.diffuse = Color4{ 1, 1, 1, 1 };
		d.setMaterial(m);
		Light l = {};
		l.type = LIGHT_DIRECTIONAL;
		l.diffuse = Color4{ 1, 1, 1, 1 };
		l.direction = Vec3{ 0.0f, 0.6f, 0.8f };
		d.setLight(0, l);
		d.enableLight(0, true);
		const TextureHandle t = makeTexture(d, 4, 4, { 0xff000000, 0xff404040, 0xff808080, 0xffc0c0c0, 0xff400000, 0xff404000, 0xff408000, 0xff40c000,
			0xff800000, 0xff804000, 0xff808000, 0xff80c000, 0xffc00000, 0xffc04000, 0xffc08000, 0xffc0c000 });
		d.setTexture(0, t);
		d.setTextureStageState(0, TSS_COLOROP, TOP_MODULATE);
		d.setTextureStageState(0, TSS_MINFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_TEXCOORDINDEX, TCI_CAMERASPACEPOSITION);
		struct NV { float x, y, z, nx, ny, nz; };
		const NV q[4] = { { -1, 1, 0, 0.6f, 0, -0.8f }, { 1, 1, 0, 0.6f, 0, -0.8f }, { -1, -1, 0, 0.6f, 0, -0.8f }, { 1, -1, 0, 0.6f, 0, -0.8f } };
		d.setFvf(FVF_XYZ | FVF_NORMAL);
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(NV));
		c.snap(d);
	}
	{
		Device &d = c.make(32, 16);
		std::vector<uint32_t> ramp(16);
		for (uint32_t i = 0; i < 16; ++i)
			ramp[i] = 0xff000000u | (i * 0x10u) << 16 | (0xf0u - i * 0x10u);
		const TextureHandle t = makeTexture(d, 16, 1, ramp);
		d.setTexture(0, t);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_MINFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
		d.setTextureStageState(0, TSS_ADDRESSU, TADDRESS_CLAMP);
		// The right edge four times as far: u perspective-correct.
		const TLTVertex q[4] = { { -0.5f, -0.5f, 0.5f, 1.0f, 0xffffffff, 0, 0.5f }, { 31.5f, -0.5f, 0.5f, 0.25f, 0xffffffff, 1, 0.5f },
			{ -0.5f, 15.5f, 0.5f, 1.0f, 0xffffffff, 0, 0.5f }, { 31.5f, 15.5f, 0.5f, 0.25f, 0xffffffff, 1, 0.5f } };
		d.setFvf(kTLT);
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(TLTVertex));
		const Image img = c.snap(d);
		// At the middle column u = (0.5 * 0.25) / (0.5 * 1 + 0.5 * 0.25) = 0.2, not 0.5.
		const uint32_t mid = img.at(16, 8);
		char what[120];
		std::snprintf(what, sizeof(what), "RHW 1 to 0.25: the middle column samples u = 0.2 (red %u, not near 128)", (mid >> 16) & 0xff);
		check(((mid >> 16) & 0xff) < 64, what);
	}
}

/// Every render target format: cleared, drawn into with blending (DESTALPHA
/// where there is alpha), read back, locked (its bytes compared), copied and
/// sampled into the back buffer; a viewport within the target with its own
/// depth range, clear rectangles.
void renderTargets(Ctx &c, const std::vector<Format> &formats)
{
	for (Format f : formats)
	{
		Device &d = c.make(24, 24);
		TextureDesc desc = {};
		desc.type = TextureType::Texture2D;
		desc.width = desc.height = 16;
		desc.depth = 1;
		desc.levels = 1;
		desc.format = f;
		desc.usage = USAGE_RENDERTARGET;
		desc.pool = POOL_DEFAULT;
		const TextureHandle rt = d.createTexture(desc);
		d.setRenderTarget(rt, d.depthBuffer());
		d.clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0x60204080, 1.0f, 0, nullptr, 0);
		const Rect rects[2] = { { 1, 1, 5, 4 }, { 10, 12, 20, 20 } };
		d.clear(CLEAR_TARGET, 0xc0f0e0d0, 1.0f, 0, rects, 2);
		diffuseOnly(d);
		d.setRenderState(RS_ALPHABLENDENABLE, 1);
		d.setRenderState(RS_SRCBLEND, BLEND_SRCALPHA);
		d.setRenderState(RS_DESTBLEND, BLEND_INVSRCALPHA);
		const TLVertex tri[3] = { { 1, 1, 0.5f, 1, 0xa0ff8000 }, { 15, 3, 0.5f, 1, 0x4000ff40 }, { 5, 15, 0.5f, 1, 0xff2020ff } };
		d.setFvf(kTL);
		d.drawPrimitiveUP(PT_TRIANGLELIST, 1, tri, sizeof(TLVertex));
		d.setRenderState(RS_SRCBLEND, BLEND_DESTALPHA);
		d.setRenderState(RS_DESTBLEND, BLEND_INVDESTALPHA);
		quadTL(d, 7.5f, 7.5f, 15.5f, 15.5f, 0.5f, 0x80ffffff);
		d.setRenderState(RS_ALPHABLENDENABLE, 0);
		// A viewport within the target with depth 0.25 .. 0.5: the quad's z
		// 0.5 lands at 0.375, in front of the cleared 1.0.
		const Viewport vp = { 2, 9, 6, 5, 0.25f, 0.5f };
		d.setViewport(vp);
		d.setRenderState(RS_ZENABLE, 1);
		const CVertex q[4] = { { -1, 1, 0.5f, 0xff00ff00 }, { 1, 1, 0.5f, 0xff00ff00 }, { -1, -1, 0.5f, 0xff00ff00 }, { 1, -1, 0.5f, 0xff00ff00 } };
		d.setFvf(kC);
		d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(CVertex));
		c.snap(d, rt);
		// The locked texels, decoded here (bit replication) into an image of
		// their own: what a lock of the target hands the CPU.
		const LockedBox lb = d.lockTexture(rt, 0, 0, nullptr, LOCK_READONLY);
		check(lb.data != nullptr, "the render target locks");
		Image texels;
		texels.w = texels.h = 16;
		texels.rgba.assign(16 * 16 * 4, 0);
		auto widen = [](uint32_t v, unsigned bits) { uint32_t r = v << (8 - bits); for (unsigned h = bits; h < 8; h += bits) r |= r >> h; return uint8_t(r); };
		for (uint32_t y = 0; y < 16 && lb.data; ++y)
			for (uint32_t x = 0; x < 16; ++x)
			{
				const uint8_t *p = static_cast<const uint8_t *>(lb.data) + y * lb.pitch + x * formatBytes(f);
				const uint32_t v = formatBytes(f) == 4 ? uint32_t(p[0] | p[1] << 8 | p[2] << 16 | p[3] << 24) : uint32_t(p[0] | p[1] << 8);
				uint8_t *o = &texels.rgba[(y * 16 + x) * 4];
				switch (f)
				{
				case FMT_A8R8G8B8: case FMT_X8R8G8B8: o[0] = uint8_t(v >> 16); o[1] = uint8_t(v >> 8); o[2] = uint8_t(v); o[3] = f == FMT_X8R8G8B8 ? 255 : uint8_t(v >> 24); break;
				case FMT_R5G6B5: o[0] = widen((v >> 11) & 31, 5); o[1] = widen((v >> 5) & 63, 6); o[2] = widen(v & 31, 5); o[3] = 255; break;
				case FMT_X1R5G5B5: case FMT_A1R5G5B5:
					o[0] = widen((v >> 10) & 31, 5); o[1] = widen((v >> 5) & 31, 5); o[2] = widen(v & 31, 5);
					o[3] = f == FMT_X1R5G5B5 || (v & 0x8000) ? 255 : 0;
					break;
				default:
					o[0] = widen((v >> 8) & 15, 4); o[1] = widen((v >> 4) & 15, 4); o[2] = widen(v & 15, 4);
					o[3] = f == FMT_X4R4G4B4 ? 255 : widen(v >> 12, 4);
					break;
				}
			}
		d.unlockTexture(rt, 0, 0);
		c.snaps.push_back(texels);
		// Copied to a managed texture and sampled in the back buffer.
		desc.usage = 0;
		desc.pool = POOL_MANAGED;
		const TextureHandle copy = d.createTexture(desc);
		const Rect part = { 0, 0, 16, 8 };
		check(d.copyTexture(rt, 0, &part, copy, 0, 0, 8) && d.copyTexture(rt, 0, &part, copy, 0, 0, 0), "a render target copies");
		d.setRenderTarget(d.backBuffer(), d.depthBuffer());
		d.clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1.0f, 0, nullptr, 0);
		d.setTexture(0, rt);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
		quadTLT(d, -0.5f, -0.5f, 15.5f, 15.5f, 0xffffffff);
		d.setTexture(0, copy);
		// Coordinates a quarter texel on (1/64): 16 texels on 8 x 24 pixels
		// would put pixel centres exactly on texel boundaries (ties).
		quadTLT(d, 15.5f, -0.5f, 23.5f, 23.5f, 0xffffffff, 1.0f / 64.0f, 1.0f / 64.0f, 1.0f + 1.0f / 64.0f, 1.0f + 1.0f / 64.0f);
		c.snap(d);
	}
}

void sceneRenderTargets32(Ctx &c) { renderTargets(c, { FMT_A8R8G8B8, FMT_X8R8G8B8 }); }
void sceneRenderTarget565(Ctx &c) { renderTargets(c, { FMT_R5G6B5 }); }
void sceneRenderTarget1555(Ctx &c) { renderTargets(c, { FMT_X1R5G5B5, FMT_A1R5G5B5 }); }
void sceneRenderTargetX1555(Ctx &c) { renderTargets(c, { FMT_X1R5G5B5 }); }
void sceneRenderTargetA1555(Ctx &c) { renderTargets(c, { FMT_A1R5G5B5 }); }
void sceneRenderTarget4444(Ctx &c) { renderTargets(c, { FMT_A4R4G4B4, FMT_X4R4G4B4 }); }

/// The patch of Apple's A1R5G5B5 tolerance (kAppleTolerances), on every
/// platform: a target that keeps its alpha's bits (A8R8G8B8 on the software
/// device, much as Apple's tile memory does) is beyond A1R5G5B5's bounds in
/// that quad only and there within the patch's; and a pixel off anywhere else,
/// or by more, is seen.
void testDestAlphaPatch()
{
	std::printf("-- A1R5G5B5's DESTALPHA patch (Apple's tolerance)\n");
	Tolerance tol = {};
	for (const AppleTolerance &a : kAppleTolerances)
		if (std::strncmp(a.scene, "A1R5G5B5", 8) == 0)
			tol = a.tol;
	Ctx rounded{ SOFTWARE, {}, {} }, kept{ SOFTWARE, {}, {} };
	renderTargets(rounded, { FMT_A1R5G5B5 });
	renderTargets(kept, { FMT_A8R8G8B8 });
	check(tol.patch.maxPixels == 64 && rounded.snaps.size() == 3 && kept.snaps.size() == 3, "the scene's three images, and its patch");
	const uint8_t colours[4] = { 9, 9, 9, 255 };	// (8 bits of alpha against 1: compared in the patch only)
	for (size_t k = 0; k < rounded.snaps.size() && k < kept.snaps.size(); ++k)
	{
		const Image &a = rounded.snaps[k];
		const Diff d = compare(a, kept.snaps[k], 9, nullptr, colours, tol.patch);
		const Diff whole = compare(a, kept.snaps[k], 9, nullptr, colours);
		char what[200];
		std::snprintf(what, sizeof(what), "image %zu: %u pixels part by the unrounded alpha, all in the patch (%u outside or by more)", k, whole.over, d.over);
		check(whole.over > 0 && d.over == 0 && d.inPatch == whole.over, what);
		const uint32_t outside[4] = { 9, 9, 9, 255 },
			inside[4] = { tol.patch.channels[0], tol.patch.channels[1], tol.patch.channels[2], tol.patch.channels[3] };
		for (uint32_t i = 0; d.over > 0 && i < a.w * a.h; ++i)
			if (beyond(a, kept.snaps[k], i, tol.patch.holds(i % a.w, i / a.w) ? inside : outside))
				std::printf("       (%u, %u): rounded %08x kept %08x\n", i % a.w, i / a.w, a.at(i % a.w, i / a.w), kept.snaps[k].at(i % a.w, i / a.w));
		Image off = a;
		off.rgba[(size_t(kDestAlphaFrom) * a.w + kDestAlphaFrom - 1) * 4] ^= 0x80;	// left of the patch
		off.rgba[(size_t(kDestAlphaTo) * a.w - a.w + kDestAlphaFrom) * 4 + 1] ^= 0x7f;	// its last row
		const Diff one = compare(a, off, 9, nullptr, tol.channels, tol.patch);
		check(one.over == 1 && one.pixels == 2, "a red off by 128 beside the patch is seen");
	}
}

/// What a patch and a tolerance let through, to the pixel and the unit (batch
/// 53c), on every platform: the patches themselves apply on Apple's GPUs only.
void testPatchBounds()
{
	std::printf("-- a tolerance's patch: its edges, its channels, its count\n");
	Image a;
	a.w = 8, a.h = 6;
	a.rgba.assign(size_t(a.w) * a.h * 4, 100);
	const Patch patch = { 2, 1, 6, 4, { 10, 20, 30, 40 }, 3 };
	Tolerance tol = { 5, 48, 0, "", {}, patch };
	const auto with = [&](std::vector<std::pair<uint32_t, uint32_t>> at, int channel, int by) {
		Image b = a;
		for (const auto &p : at)
			b.rgba[(size_t(p.second) * a.w + p.first) * 4 + size_t(channel)] = uint8_t(100 + by);
		return compare(a, b, tol.maxChannel, nullptr, tol.channelBounds(), tol.patch);
	};
	uint32_t wrong = 0;
	for (uint32_t y = 0; y < a.h; ++y)
		for (uint32_t x = 0; x < a.w; ++x)
		{
			const bool inside = x >= 2 && x <= 5 && y >= 1 && y <= 3;
			const Diff d = with({ { x, y } }, 0, 10);
			wrong += d.inPatch != uint32_t(inside) || d.over != uint32_t(!inside) || tol.holds(d) != inside;
		}
	check(wrong == 0, "the patch is x 2 to 5, y 1 to 3: a pixel within its bounds counts there and nowhere else");
	for (int c = 0; c < 4; ++c)
		for (int sign : { 1, -1 })
		{
			const Diff at = with({ { 2, 1 } }, c, sign * patch.channels[c]), beyondIt = with({ { 2, 1 } }, c, sign * (patch.channels[c] + 1));
			wrong += at.inPatch != 1 || at.over != 0 || beyondIt.inPatch != 0 || beyondIt.over != 1 || tol.holds(beyondIt);
		}
	check(wrong == 0, "each channel within its own bound there, and not one more");
	const Diff atMost = with({ { 2, 1 }, { 5, 1 }, { 2, 3 } }, 1, 20), tooMany = with({ { 2, 1 }, { 5, 1 }, { 2, 3 }, { 5, 3 } }, 1, 20);
	check(atMost.inPatch == 3 && tol.holds(atMost) && tooMany.inPatch == 4 && tooMany.over == 0 && !tol.holds(tooMany), "three such pixels, not four");
	Diff d;
	tol.maxPixels = 7, tol.ties = 2;
	d.pixels = 7, d.explained = 2, d.inPatch = 3;
	const bool full = tol.holds(d);
	const auto more = [&](uint32_t Diff::*count) { Diff e = d; ++(e.*count); return !tol.holds(e); };
	check(full && more(&Diff::pixels) && more(&Diff::explained) && more(&Diff::inPatch) && more(&Diff::over), "every count of a tolerance is held to its limit");
	for (const AppleTolerance &t : kAppleTolerances)
	{
		const Patch &p = t.tol.patch;
		const bool none = p.maxPixels == 0 && p.x1 == 0 && p.y1 == 0;
		check(none || (p.x0 == 8 && p.y0 == 8 && p.x1 == 16 && p.y1 == 16 && p.maxPixels == 64 && p.channels[0] == 165 && p.channels[1] == 165 && p.channels[2] == 165
			&& p.channels[3] == 255), std::string("the patch of: ") + t.scene);
	}
}

/// What a program's log counts for (RenderBackend/GL.h, programLogMatters), and
/// that a device goes by it: given a driver's log in place of its own (macOS's
/// warnings, which Mesa does not write; batch 53c).
void testProgramLogs()
{
	std::printf("-- the program log's filter\n");
	const std::string unread = "WARNING: Output of vertex shader 'v_fog' not read by fragment shader\n";
	check(!programLogMatters(true, "") && !programLogMatters(true, unread) && !programLogMatters(true, unread + unread + std::string(1, '\0')),
		"macOS's warnings of unread vertex outputs do not count");
	check(programLogMatters(false, unread), "they do when the program did not link");
	check(programLogMatters(true, "WARNING: something else\n") && programLogMatters(true, unread + "ERROR: 0:1\n") && programLogMatters(true, "ERROR: 0:1\n" + unread)
			&& programLogMatters(true, "WARNING: Output of vertex shader 'v_fog' was undefined\n") && programLogMatters(true, "note: " + unread),
		"any other line counts, before or after them");
	struct { const char *what; std::string log; bool links; uint32_t logs, failures; } cases[] = {
		{ "a program with unread outputs only: no shader log", unread + unread, true, 0, 0 },
		{ "one with another line: a shader log", unread + "WARNING: something else\n", true, 1, 0 },
		{ "one that did not link: a shader log, whatever it says", unread, false, 1, 1 },
	};
	for (const auto &c : cases)
	{
		std::string why;
		const std::unique_ptr<GLDevice> d = createGLDevice(8, 8, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(GL_PLAIN), &why);
		check(d != nullptr, why.empty() ? "a device" : why);
		if (!d)
			continue;
		d->injectProgramLog(c.log);
		if (!c.links)
			d->injectGLError("glLinkProgram", 0);
		const TLVertex t[3] = { { 0, 0, 0.5f, 1, 0xffffffff }, { 4, 0, 0.5f, 1, 0xffffffff }, { 0, 4, 0.5f, 1, 0xffffffff } };
		d->setFvf(kTL);
		d->drawPrimitiveUP(PT_TRIANGLELIST, 1, t, sizeof(TLVertex));
		const GLStats &s = d->stats();
		char what[200];
		std::snprintf(what, sizeof(what), "%s (%u of %u; %u failed)", c.what, s.shaderLogs, c.logs, s.programFailures);
		check(s.shaderLogs == c.logs && s.programFailures == c.failures, what);
	}
}

/// Bump environment mapping: BUMPENVMAP (U8V8) and BUMPENVMAPLUMINANCE
/// (X8L8V8U8, L6V5U5) perturbing the next stage's coordinates.
void sceneBump(Ctx &c)
{
	const Format bumps[3] = { FMT_U8V8, FMT_X8L8V8U8, FMT_L6V5U5 };
	for (int i = 0; i < 3; ++i)
	{
		Device &d = c.make(32, 32);
		const TextureHandle bump = makeFormatTexture(d, bumps[i], 8, 8, 21 + i);
		const TextureHandle base = makeFormatTexture(d, FMT_A8R8G8B8, 16, 16, 5);
		d.setTexture(0, bump);
		d.setTexture(1, base);
		d.setTextureStageState(0, TSS_COLOROP, i ? TOP_BUMPENVMAPLUMINANCE : TOP_BUMPENVMAP);
		d.setTextureStageState(0, TSS_BUMPENVMAT00, bitsOf(0.05f));
		d.setTextureStageState(0, TSS_BUMPENVMAT01, bitsOf(0.02f));
		d.setTextureStageState(0, TSS_BUMPENVMAT10, bitsOf(-0.03f));
		d.setTextureStageState(0, TSS_BUMPENVMAT11, bitsOf(0.06f));
		d.setTextureStageState(0, TSS_BUMPENVLSCALE, bitsOf(1.5f));
		d.setTextureStageState(0, TSS_BUMPENVLOFFSET, bitsOf(0.1f));
		d.setTextureStageState(1, TSS_COLOROP, TOP_SELECTARG1);
		d.setTextureStageState(1, TSS_COLORARG1, TA_TEXTURE);
		d.setTextureStageState(1, TSS_ALPHAOP, TOP_SELECTARG1);
		d.setTextureStageState(1, TSS_TEXCOORDINDEX, 0);
		quadTLT(d, -0.5f, -0.5f, 31.5f, 31.5f, 0xffffffff, 0.03125f, 0.03125f, 1.03125f, 1.03125f);
		c.snap(d);
	}
}

/// Stencil operations (all 8, wrapping and saturating), the compare
/// functions on depth and stencil, blend operations and factors, the colour
/// write mask, ZBIAS.
void sceneRasterState(Ctx &c)
{
	Device &s = c.make(32, 8);
	s.setRenderState(RS_STENCILENABLE, 1);
	s.setRenderState(RS_COLORWRITEENABLE, 0);
	s.setRenderState(RS_ZENABLE, 0);
	s.setRenderState(RS_STENCILREF, 0x5a);
	s.setRenderState(RS_STENCILWRITEMASK, 0xf3);
	s.clear(CLEAR_STENCIL, 0, 1.0f, 0xfe, nullptr, 0);
	for (uint32_t op = STENCILOP_KEEP; op <= STENCILOP_DECR; ++op)
	{
		s.setRenderState(RS_STENCILPASS, op);
		const float x = float((op - 1) * 4);
		for (int k = 0; k < 3; ++k)
			quadTL(s, x - 0.5f, -0.5f, x + 3.5f, 7.5f, 0.5f, 0xffffffff);
	}
	// Read the stencil values back through EQUAL tests, one per value of interest.
	s.setRenderState(RS_STENCILPASS, STENCILOP_KEEP);
	s.setRenderState(RS_COLORWRITEENABLE, 0xf);
	s.setRenderState(RS_ALPHABLENDENABLE, 1);
	s.setRenderState(RS_SRCBLEND, BLEND_ONE);
	s.setRenderState(RS_DESTBLEND, BLEND_ONE);
	s.setRenderState(RS_STENCILMASK, 0xff);
	s.setRenderState(RS_STENCILWRITEMASK, 0);
	for (uint32_t v = 0; v < 256; ++v)
	{
		s.setRenderState(RS_STENCILFUNC, CMP_EQUAL);
		s.setRenderState(RS_STENCILREF, v);
		quadTL(s, -0.5f, -0.5f, 31.5f, 7.5f, 0.5f, 0xff000000u | (v << 16) | ((v * 7) & 0xff) << 8 | ((v * 13) & 0xff));
	}
	c.snap(s);
	for (uint32_t func = CMP_NEVER; func <= CMP_ALWAYS; ++func)
	{
		Device &z = c.make(16, 4);
		quadTL(z, -0.5f, -0.5f, 15.5f, 3.5f, 0.5f, 0xff0000ff);
		z.setRenderState(RS_ZFUNC, func);
		z.setRenderState(RS_STENCILENABLE, 1);
		z.setRenderState(RS_STENCILFUNC, func);
		z.setRenderState(RS_STENCILREF, 1);
		const TLVertex ramp[4] = { { -0.5f, -0.5f, 0.0f, 1, 0xffff0000 }, { 15.5f, -0.5f, 1.0f, 1, 0xff00ff00 },
			{ -0.5f, 3.5f, 0.0f, 1, 0xffff0000 }, { 15.5f, 3.5f, 1.0f, 1, 0xff00ff00 } };
		z.setFvf(kTL);
		z.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, ramp, sizeof(TLVertex));
		c.snap(z);
	}
	Device &b = c.make(52, 20);
	b.clear(CLEAR_TARGET, 0x80406080, 1.0f, 0, nullptr, 0);
	diffuseOnly(b);
	b.setRenderState(RS_ALPHABLENDENABLE, 1);
	b.setRenderState(RS_ZENABLE, 0);
	for (uint32_t op = BLENDOP_ADD; op <= BLENDOP_MAX; ++op)
		for (uint32_t f = BLEND_ZERO; f <= BLEND_SRCALPHASAT; ++f)
		{
			b.setRenderState(RS_BLENDOP, op);
			b.setRenderState(RS_SRCBLEND, f);
			b.setRenderState(RS_DESTBLEND, BLEND_SRCALPHASAT + 1 - f);
			const float x = float((f - 1) * 4), y = float((op - 1) * 4);
			quadTL(b, x - 0.5f, y - 0.5f, x + 3.5f, y + 3.5f, 0.5f, 0x9060c030);
		}
	b.setRenderState(RS_ALPHABLENDENABLE, 0);
	for (uint32_t mask = 0; mask < 16; ++mask)
	{
		b.setRenderState(RS_COLORWRITEENABLE, mask);
		quadTL(b, float(mask * 3) - 0.5f, 19.5f - 1.0f, float(mask * 3) + 2.5f, 19.5f, 0.5f, 0x33cc99ff);
	}
	c.snap(b);
	Device &zb = c.make(8, 8);
	quadTL(zb, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xffff0000);
	zb.setRenderState(RS_ZFUNC, CMP_LESS);
	zb.setRenderState(RS_ZBIAS, 1);
	quadTL(zb, -0.5f, -0.5f, 3.5f, 7.5f, 0.5f, 0xff00ff00);
	zb.setRenderState(RS_ZBIAS, 0);
	quadTL(zb, 3.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xff0000ff);
	const Image img = c.snap(zb);
	check(img.at(1, 1) == 0xff00ff00 && img.at(6, 1) == 0xffff0000, "ZBIAS 1 pulls a coplanar quad in front; without it LESS fails");
}

/// Indexed lists, strips and fans from 16- and 32-bit index buffers through a
/// base vertex; a dynamic buffer appended to with NOOVERWRITE and renewed with
/// DISCARD; a range lock in the middle of a buffer; nested locks.
void sceneBuffers(Ctx &c)
{
	Device &d = c.make(32, 32);
	std::vector<TLVertex> verts;
	for (int i = 0; i < 16; ++i)
		verts.push_back(TLVertex{ float(i % 4) * 8.0f + 2.0f, float(i / 4) * 8.0f + 2.0f, 0.5f, 1, 0xff000000u | uint32_t(i * 0x0f1f2f) });
	drawMesh(d, kTL, verts.data(), uint32_t(verts.size() * sizeof(TLVertex)), sizeof(TLVertex), { 0, 1, 4, 5, 6, 9, 10, 11, 14 }, false, 3);
	drawMesh(d, kTL, verts.data(), uint32_t(verts.size() * sizeof(TLVertex)), sizeof(TLVertex), { 2, 3, 6, 12, 13, 8 }, true, 5);
	// A strip and a fan through one index buffer.
	const BufferHandle vb = d.createBuffer(BufferDesc{ BufferKind::Vertex, uint32_t(verts.size() * sizeof(TLVertex)), USAGE_WRITEONLY | USAGE_DYNAMIC,
		kTL, POOL_DEFAULT });
	std::memcpy(d.lockBuffer(vb, 0, 0, LOCK_DISCARD), verts.data(), verts.size() * sizeof(TLVertex));
	d.unlockBuffer(vb);
	const BufferHandle ib = d.createBuffer(BufferDesc{ BufferKind::Index16, 32, USAGE_WRITEONLY, 0, POOL_MANAGED });
	const uint16_t strip[8] = { 8, 12, 9, 13, 10, 14, 11, 15 };
	std::memcpy(d.lockBuffer(ib, 0, 0, 0), strip, sizeof(strip));
	d.unlockBuffer(ib);
	d.setFvf(kTL);
	d.setStreamSource(0, vb, sizeof(TLVertex));
	d.setIndices(ib, 0);
	d.drawIndexedPrimitive(PT_TRIANGLESTRIP, 8, 8, 0, 6);
	d.drawIndexedPrimitive(PT_TRIANGLEFAN, 8, 8, 2, 3);
	// Appends: vertices 16 bytes at a time with NOOVERWRITE, each drawn.
	const BufferHandle dyn = d.createBuffer(BufferDesc{ BufferKind::Vertex, 6 * sizeof(TLVertex), USAGE_WRITEONLY | USAGE_DYNAMIC, kTL, POOL_DEFAULT });
	for (int round = 0; round < 3; ++round)
	{
		for (int k = 0; k < 2; ++k)
		{
			TLVertex t[3] = { { 20.0f + float(k * 5), 20.0f + float(round * 3), 0.4f, 1, 0xffff00ff },
				{ 25.0f + float(k * 5), 20.0f + float(round * 3), 0.4f, 1, 0xff00ffff }, { 20.0f + float(k * 5), 23.0f + float(round * 3), 0.4f, 1, 0xffffff00 } };
			void *p = d.lockBuffer(dyn, uint32_t(k * 3 * sizeof(TLVertex)), 3 * sizeof(TLVertex), k == 0 ? LOCK_DISCARD : LOCK_NOOVERWRITE);
			std::memcpy(p, t, sizeof(t));
			d.unlockBuffer(dyn);
			d.setStreamSource(0, dyn, sizeof(TLVertex));
			d.drawPrimitive(PT_TRIANGLELIST, uint32_t(k * 3), 1);
		}
	}
	// Nested locks of one buffer: each unlock uploads its own range.
	uint8_t *outer = static_cast<uint8_t *>(d.lockBuffer(vb, 0, 0, 0));
	uint8_t *inner = static_cast<uint8_t *>(d.lockBuffer(vb, 4 * sizeof(TLVertex), sizeof(TLVertex), 0));
	TLVertex moved = verts[4];
	moved.diffuse = 0xffffffff;
	std::memcpy(inner, &moved, sizeof(moved));
	d.unlockBuffer(vb);
	reinterpret_cast<TLVertex *>(outer)[0].diffuse = 0xff808080;
	d.unlockBuffer(vb);
	const uint16_t list[3] = { 0, 1, 4 };
	std::memcpy(d.lockBuffer(ib, 16, 6, 0), list, sizeof(list));
	d.unlockBuffer(ib);
	d.setStreamSource(0, vb, sizeof(TLVertex));
	d.drawIndexedPrimitive(PT_TRIANGLELIST, 0, 5, 8, 1);
	c.snap(d);
}

/// Every texture format the device creates, decoded and sampled (point): the
/// software device's codecs on both sides.
void sceneFormats(Ctx &c)
{
	Device &d = c.make(64, 32);
	d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	for (uint32_t f = FMT_R8G8B8; f < FMT_COUNT; ++f)
	{
		const TextureHandle t = makeFormatTexture(d, Format(f), 8, 8, f);
		d.setTexture(0, t);
		const float x = float(((f - 1) % 8) * 8), y = float(((f - 1) / 8) * 8);
		quadTLT(d, x - 0.5f, y - 0.5f, x + 7.5f, y + 7.5f, 0xffffffff);
	}
	c.snap(d);
}

/// GL-only: what the software device does not rasterize (points, sprites,
/// lines, wireframe and point fill), checked by hand.
void testGLOnly(Kind k)
{
	std::printf("-- %s: points, point sprites, lines, wireframe (the software device counts them unsupported)\n", kindName(k));
	s_label = kindName(k);
	Caps caps = softwareDefaultCaps();
	caps.maxPointSize = 64.0f;
	std::unique_ptr<GLDevice> d = createGLDevice(32, 32, &caps, DEFAULT_MEMORY_BUDGET, glOptions(k));
	d->setRenderState(RS_LIGHTING, 0);
	d->setRenderState(RS_CULLMODE, CULL_NONE);
	d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1.0f, 0, nullptr, 0);
	diffuseOnly(*d);
	const TLVertex pts[2] = { { 4, 4, 0.5f, 1, 0xffff0000 }, { 20, 20, 0.5f, 1, 0xff00ff00 } };
	d->setFvf(kTL);
	d->drawPrimitiveUP(PT_POINTLIST, 2, pts, sizeof(TLVertex));
	Image img = read(*d);
	check(img.at(4, 4) == 0xffff0000 && img.at(20, 20) == 0xff00ff00 && countPixels(img, 0xff000000) == 32 * 32 - 2,
		"POINTSIZE 1: one pixel per point, at its centre");
	d->setRenderState(RS_POINTSIZE, bitsOf(4.0f));
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	d->drawPrimitiveUP(PT_POINTLIST, 2, pts, sizeof(TLVertex));
	img = read(*d);
	check(countPixels(img, 0xffff0000) == 16 && countPixels(img, 0xff00ff00) == 16 && img.at(2, 2) == 0xffff0000 && img.at(5, 5) == 0xffff0000
		&& img.at(6, 6) == 0xff000000, "POINTSIZE 4: 4 x 4 pixels around each point");
	d->setRenderState(RS_POINTSIZE, bitsOf(100.0f));
	d->setRenderState(RS_POINTSIZE_MAX, bitsOf(6.0f));
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	d->drawPrimitiveUP(PT_POINTLIST, 1, pts, sizeof(TLVertex));
	check(countPixels(read(*d), 0xffff0000) == 36, "POINTSIZE_MAX clamps the size (6 x 6)");
	// A sprite: the texture's top-left texel at the sprite's top left.
	const TextureHandle t = makeTexture(*d, 2, 2, { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff });
	d->setTexture(0, t);
	d->setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	d->setRenderState(RS_POINTSPRITEENABLE, 1);
	d->setRenderState(RS_POINTSIZE, bitsOf(8.0f));
	d->setRenderState(RS_POINTSIZE_MAX, bitsOf(64.0f));
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	const TLVertex sprite = { 16, 16, 0.5f, 1, 0xffffffff };
	d->drawPrimitiveUP(PT_POINTLIST, 1, &sprite, sizeof(TLVertex));
	img = read(*d);
	check(img.at(13, 13) == 0xffff0000 && img.at(18, 13) == 0xff00ff00 && img.at(13, 18) == 0xff0000ff && img.at(18, 18) == 0xffffffff,
		"a point sprite maps the texture with (0, 0) at its top left");
	d->setRenderState(RS_POINTSPRITEENABLE, 0);
	d->setTexture(0, TextureHandle{ 0 });
	diffuseOnly(*d);
	// Lines and wireframe.
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	const TLVertex line[2] = { { 2, 10, 0.5f, 1, 0xffffffff }, { 30, 10, 0.5f, 1, 0xffffffff } };
	d->drawPrimitiveUP(PT_LINELIST, 1, line, sizeof(TLVertex));
	img = read(*d);
	check(countPixels(img, 0xffffffff) >= 27 && countPixels(img, 0xffffffff) <= 29 && img.at(15, 10) == 0xffffffff, "a horizontal line");
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	d->setRenderState(RS_FILLMODE, FILL_WIREFRAME);
	quadTL(*d, 4, 4, 28, 28, 0.5f, 0xffffffff);
	img = read(*d);
	check(img.at(10, 10) == 0xff000000 && img.at(16, 4) == 0xffffffff && img.at(4, 16) == 0xffffffff && img.at(16, 16) == 0xffffffff,
		"FILL_WIREFRAME draws the edges only (the strip's shared diagonal among them)");
	d->setRenderState(RS_FILLMODE, FILL_POINT);
	d->setRenderState(RS_POINTSIZE, bitsOf(1.0f));	// point fill takes the point size too
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	quadTL(*d, 4, 4, 28, 28, 0.5f, 0xffffffff);
	img = read(*d);
	check(countPixels(img, 0xffffffff) == 4, "FILL_POINT draws the vertices");
	// POINTSCALEENABLE: size = viewport height * POINTSIZE * sqrt(1 / (A +
	// B d + C d^2)); A = B = 0, C = 1, an XYZ point 4 in front of the eye:
	// 32 * 1 / 4 = 8 pixels.
	d->setTexture(0, TextureHandle{ 0 });
	diffuseOnly(*d);
	d->setRenderState(RS_POINTSPRITEENABLE, 0);
	d->setRenderState(RS_FILLMODE, FILL_SOLID);
	d->setRenderState(RS_POINTSIZE, bitsOf(1.0f));
	d->setRenderState(RS_POINTSIZE_MAX, bitsOf(64.0f));
	d->setRenderState(RS_POINTSCALEENABLE, 1);
	d->setRenderState(RS_POINTSCALE_A, bitsOf(0.0f));
	d->setRenderState(RS_POINTSCALE_B, bitsOf(0.0f));
	d->setRenderState(RS_POINTSCALE_C, bitsOf(1.0f));
	d->setTransform(TS_PROJECTION, perspective(1.0f, 1.0f, 1.0f, 50.0f));
	d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1.0f, 0, nullptr, 0);
	const CVertex scaled = { 0, 0, 4, 0xffffff00 };
	d->setFvf(kC);
	d->drawPrimitiveUP(PT_POINTLIST, 1, &scaled, sizeof(CVertex));
	check(countPixels(read(*d), 0xffffff00) == 64, "POINTSCALE (A 0, B 0, C 1) at eye distance 4: 32 * 1 / 4 = 8 x 8 pixels");
	d->setRenderState(RS_POINTSCALEENABLE, 0);
	d->setTransform(TS_PROJECTION, Matrix4::identity());
	// POINTSIZE_MIN raises a size of 1 to 6.
	d->setRenderState(RS_POINTSIZE_MIN, bitsOf(6.0f));
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	d->setFvf(kTL);
	d->drawPrimitiveUP(PT_POINTLIST, 1, pts, sizeof(TLVertex));
	check(countPixels(read(*d), 0xffff0000) == 36, "POINTSIZE_MIN 6 raises POINTSIZE 1 (6 x 6)");
	d->setRenderState(RS_POINTSIZE_MIN, bitsOf(0.0f));
	// The FVF's per-vertex point size: 5 and 3.
	struct PV { float x, y, z, rhw, size; uint32_t c; };
	const PV sized[2] = { { 8, 8, 0.5f, 1, 5.0f, 0xff00ffff }, { 20, 20, 0.5f, 1, 3.0f, 0xffff00ff } };
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	d->setFvf(FVF_XYZRHW | FVF_PSIZE | FVF_DIFFUSE);
	d->drawPrimitiveUP(PT_POINTLIST, 2, sized, sizeof(PV));
	img = read(*d);
	check(countPixels(img, 0xff00ffff) == 25 && countPixels(img, 0xffff00ff) == 9, "FVF_PSIZE: the vertices' own sizes (5 x 5 and 3 x 3)");
	const GLStats &st = d->stats();
	check(st.unsupportedDraws == 0 && st.drawsIssued == 10, "every one of them reached GL");
	check(st.glErrors == 0 && st.debugMessages == 0 && st.shaderLogs == 0, "no GL error, debug message or shader log");
	s_label.clear();
}

// --- The composite scene through Recorders ------------------------------------

/// The composite's tie analysis: its image on the software device with the
/// cutout ring's texture coordinates (u, v = k / 8 exactly at every fourth
/// pixel centre) nudged by -1/1024, 0 or +1/1024 each, independently (eight
/// alternatives: a pixel on a boundary in u and v has four samples).
std::vector<Image> compositeAlternatives()
{
	std::vector<Image> alts;
	const float n[3] = { -1.0f / 1024.0f, 0.0f, 1.0f / 1024.0f };
	for (int u = 0; u < 3; ++u)
		for (int v = 0; v < 3; ++v)
			if (u != 1 || v != 1)
			{
				std::unique_ptr<SoftwareDevice> d = createSoftwareDevice(16, 16);
				composite(*d, n[u], n[v]);
				alts.push_back(read(*d));
			}
	return alts;
}

void sceneComposite(Ctx &c)
{
	Device &d = c.make(16, 16, true);
	Recorder rec(d);
	composite(rec);
	const Image img = c.snap(rec);
	if (!c.gl())
		c.alternatives.push_back(compositeAlternatives());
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

/// The composite's tolerance cannot pass a wrong pixel off as a tie: the GL
/// image with the red channel moved by 128 on seven pixels where it equals
/// the software image (none of them a tie), then on seven of the identified
/// tie pixels (where a nudged software image differs), must each fail the
/// comparison; the image itself passes.
void testTieRestriction()
{
	std::printf("-- the composite's tie allowance: identified pixels only\n");
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(16, 16);
	composite(*sw);
	const Image swImg = read(*sw);
	const std::vector<Image> alts = compositeAlternatives();
	std::unique_ptr<GLDevice> gl = createGLDevice(16, 16, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(s_glKinds[0]));
	composite(*gl);
	const Image glImg = read(*gl);
	const Diff d = compare(swImg, glImg, 2, &alts);
	std::vector<uint32_t> identical, ties;
	uint32_t otherWay = 0;	// tie pixels GL drew the other way (llvmpipe: 40; NVIDIA and radeonsi: 0)
	for (uint32_t i = 0; i < swImg.w * swImg.h; ++i)
	{
		bool tie = false;
		for (const Image &alt : alts)
			tie = tie || pixelDiff(alt, swImg, i);
		if (tie)
		{
			ties.push_back(i);
			otherWay += pixelDiff(swImg, glImg, i) > 2;
		}
		else if (!pixelDiff(swImg, glImg, i))
			identical.push_back(i);
	}
	char what[200];
	std::snprintf(what, sizeof(what), "the GL composite: %u pixels differ, %u identified ties, %u unexplained (of %zu tie pixels, %u drawn the other way)",
		d.pixels, d.explained, d.over, ties.size(), otherWay);
	check(d.over == 0 && d.explained == otherWay && ties.size() >= 7, what);
	for (int which = 0; which < 2; ++which)
	{
		const std::vector<uint32_t> &set = which ? ties : identical;
		Image mutant = glImg;
		for (size_t k = 0; k < 7 && k < set.size(); ++k)
			mutant.rgba[set[k * (set.size() / 7)] * 4] += 128;
		const Diff m = compare(swImg, mutant, 2, &alts);
		std::snprintf(what, sizeof(what), "red moved by 128 on 7 %s pixels: rejected (%u unexplained)", which ? "identified tie" : "identical", m.over);
		check(m.over >= 7 && set.size() >= 7, what);
	}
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

// --- The same calls on both devices: every answer compared -----------------------

struct Rng
{
	uint64_t s;
	uint64_t next() { uint64_t z = (s += 0x9e3779b97f4a7c15ull); z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull; z = (z ^ (z >> 27)) * 0x94d049bb133111ebull; return z ^ (z >> 31); }
	uint32_t below(uint32_t n) { return uint32_t(next() % n); }
	template <class T> T pick(std::initializer_list<T> list) { return *(list.begin() + below(uint32_t(list.size()))); }
};

/// SEED's sequence of CALLS random (and hostile) calls on a software device
/// and a GL device with the same 4 MiB budget: the same handles, the same
/// refusals (draws, locks, creations, copies, targets, budget), the same
/// bindings and charges after every call; no GL error.
void lockstep(Kind kind, uint64_t seed, int calls, uint32_t &compared)
{
	const uint64_t budget = uint64_t(4) << 20;
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(32, 32, nullptr, budget);
	std::string why;
	std::unique_ptr<GLDevice> gl = createGLDevice(32, 32, nullptr, budget, glOptions(kind), &why);
	if (!sw || !gl)
	{
		check(false, "the devices of seed " + std::to_string(seed) + ": " + why);
		return;
	}
	Device *dev[2] = { sw.get(), gl.get() };
	Rng r{ seed };
	uint32_t textures = 2, buffers = 0, shaders = 0;
	std::vector<bool> rendered(4096, false);	// textures holding rendered pixels (copies of render targets)
	std::vector<uint32_t> locks(4096, 0);		// levels locked (reading one is undefined: the devices' answers may differ)
	std::vector<uint8_t> vertices(15 * 300 + 64);
	auto agree = [&](bool same, const char *what, int call) {
		++compared;
		if (!same)
		{
			char msg[200];
			std::snprintf(msg, sizeof(msg), "seed %llu call %d: %s differs", (unsigned long long)seed, call, what);
			check(false, msg);
			return false;
		}
		return true;
	};
	const uint32_t fvfs[] = { kTL, kTLT, kC, kL, kTV, 0, FVF_XYZB2 | FVF_DIFFUSE, FVF_XYZ | FVF_NORMAL | FVF_PSIZE | (3u << FVF_TEXCOUNT_SHIFT) };
	for (int call = 0; call < calls; ++call)
	{
		const uint32_t what = r.below(24);
		const uint64_t sub = r.next();	// both devices get the same arguments
		Rng a{ sub };
		bool ok = true;
		switch (what)
		{
		case 0: case 1:
		{
			TextureDesc d = {};
			d.type = TextureType(a.below(4));
			d.width = a.pick({ 0u, 1u, 3u, 4u, 8u, 16u, 33u, 5000u });
			d.height = a.pick({ 0u, 1u, 4u, 8u, 16u, 64u });
			d.depth = a.pick({ 0u, 1u, 2u, 4u });
			d.levels = a.below(7);
			d.format = Format(a.below(FMT_COUNT + 2));
			d.depthFormat = DepthFormat(a.below(ZFMT_COUNT + 1));
			d.usage = a.pick({ 0u, uint32_t(USAGE_RENDERTARGET), uint32_t(USAGE_DEPTHSTENCIL), uint32_t(USAGE_DYNAMIC), 3u });
			d.pool = Pool(a.below(3));
			const TextureHandle h0 = sw->createTexture(d), h1 = gl->createTexture(d);
			ok = agree(h0.id == h1.id, "createTexture", call);
			textures = std::max(textures, h0.id + 1);
			break;
		}
		case 2:
		{
			const TextureHandle h = { a.below(textures + 2) };
			sw->destroyTexture(h);
			gl->destroyTexture(h);
			break;
		}
		case 3: case 4:
		{
			const TextureHandle h = { a.below(textures + 1) };
			const uint32_t level = a.below(4), face = a.below(7);
			Box box = { a.below(9), a.below(9), a.below(17), a.below(17), a.below(3), a.below(5) };
			const bool region = a.below(2);
			const uint32_t flags = a.pick({ 0u, uint32_t(LOCK_READONLY), uint32_t(LOCK_DISCARD), uint32_t(LOCK_DISCARD | LOCK_READONLY), uint32_t(LOCK_NOOVERWRITE) });
			const uint8_t byte = uint8_t(a.below(256));
			LockedBox l[2];
			for (int i = 0; i < 2; ++i)
			{
				l[i] = dev[i]->lockTexture(h, level, face, region ? &box : nullptr, flags);
				if (l[i].data && !(flags & LOCK_READONLY))
					*static_cast<uint8_t *>(l[i].data) = byte;
			}
			ok = agree((l[0].data != nullptr) == (l[1].data != nullptr) && l[0].pitch == l[1].pitch && l[0].slicePitch == l[1].slicePitch,
				"lockTexture", call);
			if (l[0].data && h.id < locks.size())
				locks[h.id] |= 1u << (face * 4 + level);
			if (a.below(4))
			{
				for (Device *d : dev)
					d->unlockTexture(h, level, face);
				if (h.id < locks.size() && face < 7 && level < 4)
					locks[h.id] &= ~(1u << (face * 4 + level));
			}
			break;
		}
		case 5:
		{
			const TextureHandle h = { a.below(textures + 1) };
			const uint32_t level = a.below(4), face = a.below(7);
			for (Device *d : dev)
				d->unlockTexture(h, level, face);
			if (h.id < locks.size() && face < 7 && level < 4)
				locks[h.id] &= ~(1u << (face * 4 + level));
			break;
		}
		case 6:
		{
			BufferDesc d = {};
			d.kind = BufferKind(a.below(4));
			d.size = a.pick({ 0u, 12u, 64u, 1000u, 4096u, 5000000u });
			d.usage = a.pick({ 0u, uint32_t(USAGE_WRITEONLY), uint32_t(USAGE_DYNAMIC | USAGE_WRITEONLY) });
			d.fvf = 0;
			d.pool = Pool(a.below(3));
			const BufferHandle h0 = sw->createBuffer(d), h1 = gl->createBuffer(d);
			ok = agree(h0.id == h1.id, "createBuffer", call);
			buffers = std::max(buffers, h0.id + 1);
			break;
		}
		case 7:
		{
			const BufferHandle h = { a.below(buffers + 2) };
			sw->destroyBuffer(h);
			gl->destroyBuffer(h);
			break;
		}
		case 8: case 9:
		{
			const BufferHandle h = { a.below(buffers + 1) };
			const uint32_t offset = a.pick({ 0u, 4u, 12u, 100u, 5000u }), size = a.pick({ 0u, 4u, 8u, 60u, 1000u });
			const uint32_t flags = a.pick({ 0u, uint32_t(LOCK_READONLY), uint32_t(LOCK_DISCARD), uint32_t(LOCK_NOOVERWRITE), uint32_t(LOCK_DISCARD | LOCK_READONLY) });
			const uint8_t fill = uint8_t(a.below(256));
			void *p[2];
			for (int i = 0; i < 2; ++i)
			{
				p[i] = dev[i]->lockBuffer(h, offset, size, flags);
				if (p[i] && !(flags & LOCK_READONLY))
				{
					const uint32_t n = size ? size : dev[i]->bufferDesc(h).size - offset;
					for (uint32_t k = 0; k < n; ++k)
						static_cast<uint8_t *>(p[i])[k] = uint8_t(fill + k * 37);
				}
			}
			ok = agree((p[0] != nullptr) == (p[1] != nullptr), "lockBuffer", call);
			if (a.below(3))
				for (Device *d : dev)
					d->unlockBuffer(h);
			break;
		}
		case 10:
		{
			const BufferHandle h = { a.below(buffers + 1) };
			const uint32_t stream = a.below(2), stride = a.pick({ 0u, 16u, 20u, 24u, 28u, 32u, 300u });
			for (Device *d : dev)
				d->setStreamSource(stream, h, stride);
			const BufferHandle ib = { a.below(buffers + 1) };
			const uint32_t base = a.below(4);
			for (Device *d : dev)
				d->setIndices(ib, base);
			break;
		}
		case 11:
		{
			const uint32_t fvf = fvfs[a.below(8)];
			const TextureHandle t = { a.below(textures + 1) };
			const uint32_t stage = a.below(9);
			for (Device *d : dev)
			{
				d->setFvf(fvf);
				d->setTexture(stage, t);
			}
			break;
		}
		case 12: case 13:
		{
			const RenderState rs = a.pick({ RS_CULLMODE, RS_ZENABLE, RS_ALPHABLENDENABLE, RS_SRCBLEND, RS_DESTBLEND, RS_FOGENABLE,
				RS_LIGHTING, RS_STENCILENABLE, RS_FILLMODE, RS_ALPHATESTENABLE, RS_SHADEMODE, RS_COLORWRITEENABLE, RS_ZBIAS, RS_BLENDOP,
				RS_NORMALIZENORMALS });
			const uint32_t v = a.below(10);
			for (Device *d : dev)
				d->setRenderState(rs, v);
			const TextureStageState ts = a.pick({ TSS_COLOROP, TSS_ALPHAOP, TSS_COLORARG1, TSS_MINFILTER, TSS_MIPFILTER, TSS_ADDRESSU,
				TSS_TEXTURETRANSFORMFLAGS, TSS_TEXCOORDINDEX, TSS_MAXMIPLEVEL, TSS_MAGFILTER, TSS_MIPMAPLODBIAS });
			const uint32_t stage = a.below(3), sv = a.below(28);
			for (Device *d : dev)
				d->setTextureStageState(stage, ts, sv);
			break;
		}
		case 14: case 15: case 16: case 17:
		{
			const PrimitiveType type = PrimitiveType(a.below(8));
			const uint32_t count = a.below(6);
			const uint32_t before0 = sw->stats().invalidDraws, before1 = gl->stats().invalidDraws;
			if (what == 14)
			{
				const uint32_t start = a.below(20);
				for (Device *d : dev)
					d->drawPrimitive(type, start, count);
			}
			else if (what == 15)
			{
				const uint32_t minIndex = a.below(4), n = a.below(20), start = a.below(10);
				for (Device *d : dev)
					d->drawIndexedPrimitive(type, minIndex, n, start, count);
			}
			else
			{
				for (size_t k = 0; k < vertices.size(); ++k)
					vertices[k] = uint8_t(a.below(256));
				// Positions within reach: every float the FVFs read starts as a small value.
				for (size_t k = 0; k + 4 <= vertices.size(); k += 4)
				{
					const float f = float(int(a.below(64)) - 16) * 0.5f;
					std::memcpy(&vertices[k], &f, 4);
				}
				const uint32_t stride = a.pick({ 0u, 16u, 20u, 24u, 28u, 32u, 64u, 300u });
				const bool null = a.below(8) == 0;
				if (what == 17)
				{
					// Well formed: pretransformed triangles within the target,
					// no shader bound, whatever else the state is.
					for (size_t k = 0; k + 20 <= vertices.size(); k += 20)
					{
						const float xyzw[4] = { float(a.below(40)) - 4.0f, float(a.below(40)) - 4.0f, float(a.below(5)) * 0.25f, 1.0f };
						std::memcpy(&vertices[k], xyzw, 16);
					}
					const PrimitiveType tri = a.pick({ PT_TRIANGLELIST, PT_TRIANGLESTRIP, PT_TRIANGLEFAN, PT_POINTLIST, PT_LINELIST });
					for (Device *d : dev)
					{
						d->setVertexShader(ShaderHandle{ 0 });
						d->setPixelShader(ShaderHandle{ 0 });
						d->setFvf(kTL);
						d->drawPrimitiveUP(tri, count + 1, vertices.data(), 20);
					}
				}
				else
					for (Device *d : dev)
						d->drawPrimitiveUP(type, count, null ? nullptr : vertices.data(), stride);
			}
			ok = agree(sw->stats().invalidDraws - before0 == gl->stats().invalidDraws - before1, "a draw's validity", call);
			break;
		}
		case 18:
		{
			const TextureHandle c = { a.below(textures + 1) }, z = { a.below(3) ? a.below(textures + 1) : 0 };
			for (Device *d : dev)
				d->setRenderTarget(c, z);
			const Viewport v0 = sw->viewport(), v1 = gl->viewport();
			ok = agree(sw->renderTarget().id == gl->renderTarget().id && sw->depthStencil().id == gl->depthStencil().id
				&& std::memcmp(&v0, &v1, sizeof(v0)) == 0, "setRenderTarget", call);
			if (!ok)
				std::printf("     targets #%u #%u / #%u #%u, viewports %u %u %u %u %g %g / %u %u %u %u %g %g\n", sw->renderTarget().id,
					sw->depthStencil().id, gl->renderTarget().id, gl->depthStencil().id, v0.x, v0.y, v0.width, v0.height, v0.minZ, v0.maxZ,
					v1.x, v1.y, v1.width, v1.height, v1.minZ, v1.maxZ);
			break;
		}
		case 19:
		{
			const TextureHandle s = { a.below(textures + 1) }, t = { a.below(textures + 1) };
			const Rect rect = { int32_t(a.below(6)) - 1, int32_t(a.below(6)), int32_t(a.below(20)), int32_t(a.below(20)) };
			const uint32_t sl = a.below(3), dl = a.below(3);
			const int32_t x = int32_t(a.below(10)) - 2, y = int32_t(a.below(10));
			const bool full = a.below(2);
			const bool c0 = sw->copyTexture(s, sl, full ? nullptr : &rect, t, dl, x, y);
			const bool c1 = gl->copyTexture(s, sl, full ? nullptr : &rect, t, dl, x, y);
			ok = agree(c0 == c1, "copyTexture", call);
			if (c0 && t.id < rendered.size() && s.id < rendered.size())
				rendered[t.id] = rendered[t.id] || rendered[s.id] || (sw->textureDesc(s).usage & USAGE_RENDERTARGET);
			break;
		}
		case 20:
		{
			const TextureHandle t = { a.below(textures + 1) };
			const TextureDesc d = sw->textureDesc(t);
			const bool right = a.below(4);
			const uint32_t w = right ? d.width : a.below(40), h = right ? d.height : a.below(40);
			std::vector<uint8_t> px[2];
			bool got[2];
			for (int i = 0; i < 2; ++i)
			{
				px[i].assign(size_t(w) * h * 4 + 4, 0);
				got[i] = dev[i]->readPixels(t, px[i].data(), w, h);
			}
			ok = agree(got[0] == got[1], "readPixels", call);
			// Untouched by GL rendering (never a target): the same texels.
			if (ok && got[0] && !(d.usage & USAGE_RENDERTARGET) && !(t.id < rendered.size() && (rendered[t.id] || locks[t.id])))
			{
				ok = agree(px[0] == px[1], "readPixels of a texture the CPU wrote", call);
				if (!ok)
				{
					size_t i = 0;
					while (px[0][i] == px[1][i])
						++i;
					std::printf("     #%u %ux%u format %s usage %x levels %u: byte %zu: %02x / %02x\n", t.id, d.width, d.height, formatName(d.format),
						d.usage, d.levels, i, px[0][i], px[1][i]);
				}
			}
			break;
		}
		case 21:
		{
			const uint32_t flags = a.below(8), color = uint32_t(a.next()), stencil = a.below(256);
			const float z = float(a.below(5)) * 0.25f;
			const Rect rects[2] = { { int32_t(a.below(20)) - 4, int32_t(a.below(20)), int32_t(a.below(40)), int32_t(a.below(40)) }, { 0, 0, 3, 3 } };
			const uint32_t n = a.below(3);
			for (Device *d : dev)
				d->clear(flags, color, z, stencil, n ? rects : nullptr, n);
			Viewport v = { a.below(40), a.below(40), a.pick({ 0u, 8u, 32u, 0xffffffffu }), a.pick({ 0u, 8u, 32u, 0x80000000u }), 0.0f, 1.0f };
			if (a.below(2))
				for (Device *d : dev)
					d->setViewport(v);
			break;
		}
		case 22:
		{
			const uint32_t vs[] = { 0xfffe0101, 0x0000ffff }, ps[] = { 0xffff0101, 0x0000ffff }, decl[] = { 0x20000000, 0xffffffff };
			const bool pixel = a.below(2), valid = a.below(4);
			const uint32_t n = valid ? 2 : 1;
			ShaderHandle h[2];
			for (int i = 0; i < 2; ++i)
				h[i] = pixel ? dev[i]->createPixelShader(ps, n) : dev[i]->createVertexShader(decl, 2, vs, n);
			ok = agree(h[0].id == h[1].id, "shader creation", call);
			shaders = std::max(shaders, h[0].id + 1);
			const ShaderHandle bind = { a.below(shaders + 1) };
			const int op = int(a.below(4));
			for (Device *d : dev)
			{
				if (op == 0) d->setVertexShader(bind);
				else if (op == 1) d->setPixelShader(bind);
				else if (op == 2) d->destroyShader(bind);
				else setVertexShaderCode(*d, vertexShaderCode(bind));
			}
			break;
		}
		default:
		{
			const TextureHandle t = { a.below(textures + 1) };
			const uint32_t lod = a.below(5);
			for (Device *d : dev)
				d->setTextureLod(t, lod);
			if (a.below(16) == 0)
			{
				const PresentParams p = { a.pick({ 0u, 16u, 32u, 40u }), a.pick({ 8u, 32u }), a.pick({ FMT_A8R8G8B8, FMT_R5G6B5, FMT_DXT1 }),
					a.pick({ ZFMT_D24S8, ZFMT_UNKNOWN, ZFMT_D16 }), true, 0, nullptr };
				const bool r0 = sw->reset(p), r1 = gl->reset(p);
				ok = agree(r0 == r1 && sw->backBuffer().id == gl->backBuffer().id, "reset", call);
				textures = std::max(textures, sw->backBuffer().id + 2);
			}
			break;
		}
		}
		const SoftwareBindings b0 = sw->bindings(), b1 = gl->bindings();
		ok = ok && agree(std::memcmp(&b0, &b1, sizeof(b0)) == 0, "the bindings", call)
			&& agree(sw->memoryUsed() == gl->memoryUsed() && sw->availableTextureMemory() == gl->availableTextureMemory(), "the budget's charges", call)
			&& agree(sw->stats().budgetRefusals == gl->stats().budgetRefusals, "the budget refusals", call);
		if (!ok)
			break;
	}
	const GLStats &st = gl->stats();
	if (st.glErrors || st.debugMessages || st.shaderLogs)
		for (const std::string &m : gl->messages())
			std::printf("     | %s\n", m.c_str());
	char what[160];
	std::snprintf(what, sizeof(what), "seed %llu: no GL error (%u), debug message (%u) or shader log (%u) over %d calls; %u draws issued",
		(unsigned long long)seed, st.glErrors, st.debugMessages, st.shaderLogs, calls, st.drawsIssued);
	check(st.glErrors == 0 && st.debugMessages == 0 && st.shaderLogs == 0 && st.programFailures == 0, what);
}

void testLockstep(int first, int seeds, int calls)
{
	for (Kind k : s_glKinds)
	{
		std::printf("-- %s: the same %d random calls as a software device, %d seeds\n", kindName(k), calls, seeds);
		s_label = kindName(k);
		const int before = s_failures;
		uint32_t compared = 0;
		for (int seed = first; seed < first + seeds; ++seed)
			lockstep(k, uint64_t(seed), calls, compared);
		char what[120];
		std::snprintf(what, sizeof(what), "%u answers compared, all equal", compared);
		check(s_failures == before, what);
	}
	s_label.clear();
}

/// Draws and clears refused for a locked render target (stats().lockedTargetDraws).
uint32_t lockedTargetDraws(Device &d)
{
	if (GLDevice *g = dynamic_cast<GLDevice *>(&d))
		return g->stats().lockedTargetDraws;
	if (SoftwareDevice *s = dynamic_cast<SoftwareDevice *>(&d))
		return s->stats().lockedTargetDraws;
	return 0;
}

/// Locks and what a backend keeps of them (the review's cases): a DISCARD
/// lock of a region of a render target keeps the rest of it; a draw while
/// the index buffer is locked (written through the lock, also through a
/// READONLY one) draws the bytes as they are, on both backends; indices
/// rewritten under a lock for a smaller vertex buffer.
void sceneLocks(Ctx &c)
{
	{
		Device &d = c.make(8, 8);
		TextureDesc desc = {};
		desc.type = TextureType::Texture2D;
		desc.width = desc.height = 8;
		desc.depth = 1;
		desc.levels = 1;
		desc.format = FMT_A8R8G8B8;
		desc.usage = USAGE_RENDERTARGET;
		desc.pool = POOL_DEFAULT;
		const TextureHandle rt = d.createTexture(desc);
		const TextureHandle back = d.backBuffer();
		d.setRenderTarget(rt, TextureHandle{ 0 });
		d.clear(CLEAR_TARGET, 0xff123456, 1.0f, 0, nullptr, 0);
		const Box region = { 0, 0, 2, 2, 0, 1 };
		const LockedBox b = d.lockTexture(rt, 0, 0, &region, LOCK_DISCARD);
		for (uint32_t y = 0; y < 2; ++y)
			for (uint32_t x = 0; x < 2; ++x)
			{
				const uint32_t red = 0xffff0000;
				std::memcpy(static_cast<uint8_t *>(b.data) + y * b.pitch + x * 4, &red, 4);
			}
		d.unlockTexture(rt, 0, 0);
		// Sampled into the back buffer (GL: the level goes back up whole).
		d.setRenderTarget(back, d.depthBuffer());
		d.setTexture(0, rt);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		quadTLT(d, -0.5f, -0.5f, 7.5f, 7.5f, 0xffffffff);
		const Image img = c.snap(d);
		check(img.at(0, 0) == 0xffff0000 && img.at(5, 5) == 0xff123456 && countPixels(img, 0xff123456) == 60,
			"a DISCARD lock of a 2x2 region of a cleared target: the region written, the other 60 pixels kept");
	}
	struct V { float x, y, z, rhw; uint32_t c; };
	const V quad[8] = { { -0.5f, -0.5f, 0.5f, 1, 0xffff0000 }, { 7.5f, -0.5f, 0.5f, 1, 0xffff0000 }, { -0.5f, 7.5f, 0.5f, 1, 0xffff0000 },
		{ 7.5f, 7.5f, 0.5f, 1, 0xffff0000 }, { -0.5f, -0.5f, 0.5f, 1, 0xff00ff00 }, { 3.5f, -0.5f, 0.5f, 1, 0xff00ff00 },
		{ -0.5f, 7.5f, 0.5f, 1, 0xff00ff00 }, { 3.5f, 7.5f, 0.5f, 1, 0xff00ff00 } };
	for (int readOnly = 0; readOnly < 2; ++readOnly)
	{
		Device &d = c.make(8, 8);
		const BufferHandle vb = d.createBuffer(BufferDesc{ BufferKind::Vertex, sizeof(quad), USAGE_WRITEONLY, kTL, POOL_MANAGED });
		std::memcpy(d.lockBuffer(vb, 0, 0, 0), quad, sizeof(quad));
		d.unlockBuffer(vb);
		const BufferHandle ib = d.createBuffer(BufferDesc{ BufferKind::Index16, 12, USAGE_WRITEONLY, 0, POOL_MANAGED });
		const uint16_t red[6] = { 0, 1, 2, 2, 1, 3 }, green[6] = { 4, 5, 6, 6, 5, 7 };
		std::memcpy(d.lockBuffer(ib, 0, 0, 0), red, sizeof(red));
		d.unlockBuffer(ib);
		d.setFvf(kTL);
		diffuseOnly(d);
		d.setStreamSource(0, vb, sizeof(V));
		d.setIndices(ib, 0);
		d.drawIndexedPrimitive(PT_TRIANGLELIST, 0, 8, 0, 2);	// all red
		// Rewritten under a lock, drawn before the unlock: the left half green.
		void *p = d.lockBuffer(ib, 0, 0, readOnly ? LOCK_READONLY : 0);
		std::memcpy(p, green, sizeof(green));
		if (readOnly)
			d.unlockBuffer(ib);	// a write through a READONLY lock (undefined in D3D8): drawn as written
		d.drawIndexedPrimitive(PT_TRIANGLELIST, 0, 8, 0, 2);
		if (!readOnly)
			d.unlockBuffer(ib);
		const Image img = c.snap(d);
		check(countPixels(img, 0xff00ff00) == 32 && countPixels(img, 0xffff0000) == 32,
			readOnly ? "indices written through a READONLY lock: drawn as written (the left half green)"
					 : "indices rewritten under a lock, drawn before the unlock: drawn as written (the left half green)");
	}
	{
		// Indices up to 7 drawn from an 8-vertex buffer; rewritten under a lock
		// for a 4-vertex one (checked against it) and drawn before the unlock.
		Device &d = c.make(8, 8);
		const BufferHandle vb8 = d.createBuffer(BufferDesc{ BufferKind::Vertex, sizeof(quad), USAGE_WRITEONLY, kTL, POOL_MANAGED });
		std::memcpy(d.lockBuffer(vb8, 0, 0, 0), quad, sizeof(quad));
		d.unlockBuffer(vb8);
		const BufferHandle vb4 = d.createBuffer(BufferDesc{ BufferKind::Vertex, 4 * sizeof(V), USAGE_WRITEONLY, kTL, POOL_MANAGED });
		std::memcpy(d.lockBuffer(vb4, 0, 0, 0), quad + 4, 4 * sizeof(V));
		d.unlockBuffer(vb4);
		const BufferHandle ib = d.createBuffer(BufferDesc{ BufferKind::Index16, 12, USAGE_WRITEONLY, 0, POOL_MANAGED });
		const uint16_t high[6] = { 4, 5, 6, 6, 5, 7 }, low[6] = { 0, 1, 2, 2, 1, 3 };
		std::memcpy(d.lockBuffer(ib, 0, 0, 0), high, sizeof(high));
		d.unlockBuffer(ib);
		d.setFvf(kTL);
		diffuseOnly(d);
		d.setStreamSource(0, vb8, sizeof(V));
		d.setIndices(ib, 0);
		d.drawIndexedPrimitive(PT_TRIANGLELIST, 4, 4, 0, 2);
		std::memcpy(d.lockBuffer(ib, 0, 0, 0), low, sizeof(low));
		d.setStreamSource(0, vb4, sizeof(V));
		d.clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
		d.drawIndexedPrimitive(PT_TRIANGLELIST, 0, 4, 0, 2);
		d.unlockBuffer(ib);
		const Image img = c.snap(d);
		check(countPixels(img, 0xff00ff00) == 32, "indices rewritten under a lock for a smaller vertex buffer: the checked indices drawn");
	}
	{
		// Vertices recoloured under a lock and drawn before the unlock; then
		// two nested locks recolouring two halves, both closed, drawn.
		Device &d = c.make(8, 8);
		const BufferHandle vb = d.createBuffer(BufferDesc{ BufferKind::Vertex, 4 * sizeof(V), USAGE_WRITEONLY, kTL, POOL_MANAGED });
		std::memcpy(d.lockBuffer(vb, 0, 0, 0), quad, 4 * sizeof(V));
		d.unlockBuffer(vb);
		d.setFvf(kTL);
		diffuseOnly(d);
		d.setStreamSource(0, vb, sizeof(V));
		d.drawPrimitive(PT_TRIANGLESTRIP, 0, 2);
		// Indexed, then not: each draw with the lock still outstanding.
		const BufferHandle ib = d.createBuffer(BufferDesc{ BufferKind::Index16, 12, USAGE_WRITEONLY, 0, POOL_MANAGED });
		const uint16_t idx[6] = { 0, 1, 2, 2, 1, 3 };
		std::memcpy(d.lockBuffer(ib, 0, 0, 0), idx, sizeof(idx));
		d.unlockBuffer(ib);
		d.setIndices(ib, 0);
		V *p = static_cast<V *>(d.lockBuffer(vb, 0, 0, 0));
		for (int i = 0; i < 4; ++i)
			p[i].c = 0xff00ff00;
		d.drawIndexedPrimitive(PT_TRIANGLELIST, 0, 4, 0, 2);
		Image img = c.snap(d);
		check(countPixels(img, 0xff00ff00) == 64, "vertices recoloured under a lock, an indexed draw before the unlock: drawn as written");
		for (int i = 0; i < 4; ++i)
			p[i].c = 0xff0000ff;
		d.drawPrimitive(PT_TRIANGLESTRIP, 0, 2);
		d.unlockBuffer(vb);
		img = c.snap(d);
		check(countPixels(img, 0xff0000ff) == 64, "vertices recoloured under a lock, drawn before the unlock: drawn as written");
		V *outer = static_cast<V *>(d.lockBuffer(vb, 0, 2 * sizeof(V), 0));
		V *inner = static_cast<V *>(d.lockBuffer(vb, 2 * sizeof(V), 2 * sizeof(V), 0));
		outer[0].c = outer[1].c = 0xffffff00;
		inner[0].c = inner[1].c = 0xff00ffff;
		d.unlockBuffer(vb);
		d.unlockBuffer(vb);
		d.drawPrimitive(PT_TRIANGLESTRIP, 0, 2);
		img = c.snap(d);
		// Gouraud from yellow (top) to cyan (bottom): the top row mostly red, the bottom row mostly blue.
		const uint32_t top = img.at(0, 0), bottom = img.at(0, 7);
		check(((top >> 16) & 0xff) > 200 && (top & 0xff) < 64 && ((bottom >> 16) & 0xff) < 64 && (bottom & 0xff) > 200,
			"two nested locks' writes (yellow above, cyan below) both drawn after both close");
	}
	{
		// A copy into a texture GL already holds; a target the CPU wrote (a
		// lock) and then drawn into keeps the CPU's pixels.
		Device &d = c.make(8, 8);
		const TextureHandle a = makeTexture(d, 2, 2, { 0xffff0000, 0xffff0000, 0xffff0000, 0xffff0000 });
		const TextureHandle b = makeTexture(d, 2, 2, { 0xff00ff00, 0xff00ff00, 0xff00ff00, 0xff00ff00 });
		d.setTexture(0, a);
		d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		quadTLT(d, -0.5f, -0.5f, 7.5f, 7.5f, 0xffffffff);
		check(d.copyTexture(b, 0, nullptr, a, 0, 0, 0), "a texture copies");
		quadTLT(d, -0.5f, -0.5f, 7.5f, 7.5f, 0xffffffff);
		Image img = c.snap(d);
		check(countPixels(img, 0xff00ff00) == 64, "a copy into a texture already drawn: drawn with the copied texels");
		const TextureHandle back = d.backBuffer();
		const LockedBox lb = d.lockTexture(back, 0, 0, nullptr, 0);
		for (uint32_t y = 0; y < 4; ++y)
			for (uint32_t x = 0; x < 8; ++x)
			{
				const uint32_t magenta = 0xffff00ff;
				std::memcpy(static_cast<uint8_t *>(lb.data) + y * lb.pitch + x * 4, &magenta, 4);
			}
		d.unlockTexture(back, 0, 0);
		d.setTexture(0, TextureHandle{ 0 });
		diffuseOnly(d);
		quadTL(d, -0.5f, 5.5f, 7.5f, 7.5f, 0.5f, 0xff0000ff);
		img = c.snap(d);
		check(countPixels(img, 0xffff00ff) == 32 && countPixels(img, 0xff0000ff) == 16 && countPixels(img, 0xff00ff00) == 16,
			"the target's top half written through a lock, then drawn into: the CPU's pixels kept");
	}
	{
		// A draw and a clear into the back buffer while it is locked: not
		// done on either backend (Device.h; D3D8 leaves it undefined, and GL
		// would lose the draw at the unlock), counted; the pixel written
		// through the lock kept; a draw after the unlock done.
		Device &d = c.make(8, 8);
		diffuseOnly(d);
		const TextureHandle back = d.backBuffer();
		const LockedBox lb = d.lockTexture(back, 0, 0, nullptr, 0);
		quadTL(d, -0.5f, 3.5f, 7.5f, 7.5f, 0.5f, 0xff0000ff);	// the bottom half blue: refused
		d.clear(CLEAR_TARGET, 0xffffffff, 1.0f, 0, nullptr, 0);	// refused
		const uint32_t magenta = 0xffff00ff;
		if (lb.data)
			std::memcpy(lb.data, &magenta, 4);
		d.unlockTexture(back, 0, 0);
		quadTL(d, 3.5f, -0.5f, 7.5f, 0.5f, 0.5f, 0xff00ff00);	// four green pixels of row 0
		const Image img = c.snap(d);
		check(img.at(0, 0) == magenta && countPixels(img, 0xff00ff00) == 4 && countPixels(img, 0xff000000) == 59 && lockedTargetDraws(d) == 2,
			"a draw and a clear into the locked back buffer: neither done, both counted; the texel written through the lock and a later draw kept");
	}
}

/// GL-only: uploads and read-backs GL refuses (an injected GL_OUT_OF_MEMORY)
/// leave the level or range dirty and abandon what needed them; buffer
/// uploads wait for the outstanding locks; a DISCARD lock of a whole target
/// reads nothing back.
void testTransfers(Kind k)
{
	std::printf("-- %s: transfers GL refuses; uploads deferred while locks are outstanding\n", kindName(k));
	s_label = kindName(k);
	std::unique_ptr<GLDevice> d = createGLDevice(8, 8, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(k));
	d->setRenderState(RS_LIGHTING, 0);
	d->setRenderState(RS_CULLMODE, CULL_NONE);
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	const TextureHandle t = makeTexture(*d, 2, 2, { 0xff00ff00, 0xff00ff00, 0xff00ff00, 0xff00ff00 });
	d->setTexture(0, t);
	d->setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	d->setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	// A texture upload refused: the draw is not issued; the next one uploads.
	d->injectGLError("glTexSubImage2D", 0);
	const uint32_t issued = d->stats().drawsIssued;
	quadTLT(*d, -0.5f, -0.5f, 7.5f, 7.5f, 0xffffffff);
	Image img = read(*d);
	check(d->stats().transferFailures == 1 && d->stats().drawsIssued == issued && countPixels(img, 0xff000000) == 64,
		"a refused texture upload: the draw is abandoned (nothing drawn)");
	quadTLT(*d, -0.5f, -0.5f, 7.5f, 7.5f, 0xffffffff);
	img = read(*d);
	check(countPixels(img, 0xff00ff00) == 64, "the next draw uploads the texture again: drawn");
	// A read-back refused: readPixels and a lock fail; the next ones read.
	d->clear(CLEAR_TARGET, 0xff0000ff, 1.0f, 0, nullptr, 0);
	std::vector<uint8_t> px(8 * 8 * 4);
	d->injectGLError("glReadPixels", 0);
	const bool refused = !d->readPixels(d->backBuffer(), px.data(), 8, 8);
	d->injectGLError("glReadPixels", 0);
	const LockedBox lb = d->lockTexture(d->backBuffer(), 0, 0, nullptr, LOCK_READONLY);
	if (lb.data)
		d->unlockTexture(d->backBuffer(), 0, 0);
	img = read(*d);
	check(refused && !lb.data && countPixels(img, 0xff0000ff) == 64, "a refused read-back fails readPixels and the lock; the next one reads the clear");
	// A buffer upload refused at the unlock: the draw uploads it again.
	struct V { float x, y, z, rhw; uint32_t c; };
	const V q[4] = { { -0.5f, -0.5f, 0.5f, 1, 0xffffff00 }, { 7.5f, -0.5f, 0.5f, 1, 0xffffff00 }, { -0.5f, 7.5f, 0.5f, 1, 0xffffff00 },
		{ 7.5f, 7.5f, 0.5f, 1, 0xffffff00 } };
	const BufferHandle vb = d->createBuffer(BufferDesc{ BufferKind::Vertex, sizeof(q), USAGE_WRITEONLY, kTL, POOL_MANAGED });
	d->injectGLError("glBufferSubData", 0);
	std::memcpy(d->lockBuffer(vb, 0, 0, 0), q, sizeof(q));
	d->unlockBuffer(vb);
	diffuseOnly(*d);
	d->setFvf(kTL);
	d->setStreamSource(0, vb, sizeof(V));
	d->drawPrimitive(PT_TRIANGLESTRIP, 0, 2);
	img = read(*d);
	check(countPixels(img, 0xffffff00) == 64, "a refused buffer upload at the unlock: the draw uploads it again");
	// Nested locks: no upload while one is outstanding (its bytes may still
	// be written); the outer unlock uploads both.
	const uint32_t uploads = d->stats().bufferUploads;
	uint8_t *outer = static_cast<uint8_t *>(d->lockBuffer(vb, 0, 2 * sizeof(V), 0));
	uint8_t *inner = static_cast<uint8_t *>(d->lockBuffer(vb, 2 * sizeof(V), 2 * sizeof(V), LOCK_DISCARD));
	(void)outer;
	(void)inner;
	d->unlockBuffer(vb);
	const uint32_t afterInner = d->stats().bufferUploads;
	d->unlockBuffer(vb);
	check(afterInner == uploads && d->stats().bufferUploads == uploads + 1,
		"a nested DISCARD lock's unlock uploads nothing while the outer lock is outstanding; the outer unlock does");
	// A DISCARD lock of the whole target reads nothing back; of a region it does.
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	const uint32_t readbacks = d->stats().readbacks;
	if (d->lockTexture(d->backBuffer(), 0, 0, nullptr, LOCK_DISCARD).data)
		d->unlockTexture(d->backBuffer(), 0, 0);
	const uint32_t afterWhole = d->stats().readbacks;
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	const Box region = { 0, 0, 2, 2, 0, 1 };
	if (d->lockTexture(d->backBuffer(), 0, 0, &region, LOCK_DISCARD).data)
		d->unlockTexture(d->backBuffer(), 0, 0);
	check(afterWhole == readbacks && d->stats().readbacks == readbacks + 1,
		"a DISCARD lock of the whole target reads nothing back, of a region the rest");
	// A user-pointer draw whose upload GL refuses: abandoned (GL's buffer
	// holds the previous draw's vertices: drawn again, they would show on the
	// cleared target); the next draw uploads.
	d->setTexture(0, TextureHandle{ 0 });
	diffuseOnly(*d);
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	quadTL(*d, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xffff0000);
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	{
		const GLStats before = d->stats();
		d->injectGLError("glBufferData", 0);
		quadTL(*d, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xff00ff00);
		img = read(*d);
		const GLStats &after = d->stats();
		check(after.drawsIssued == before.drawsIssued && after.transferFailures == before.transferFailures + 1
				&& after.bufferUploads == before.bufferUploads && countPixels(img, 0xff000000) == 64,
			"a refused user-pointer upload: the draw is abandoned, the upload not counted (the previous draw's vertices not drawn again)");
		quadTL(*d, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xff00ff00);
		img = read(*d);
		check(countPixels(img, 0xff00ff00) == 64, "the next user-pointer draw uploads: drawn");
	}
	// An indexed draw with the index buffer locked whose copy of the indices
	// GL refuses: abandoned (GL's buffer holds the locked range uploaded a
	// moment before, not the checked copy); the next draw is done.
	struct V2 { float x, y, z, rhw; uint32_t c; };
	const V2 two[8] = { { -0.5f, -0.5f, 0.5f, 1, 0xffff0000 }, { 7.5f, -0.5f, 0.5f, 1, 0xffff0000 }, { -0.5f, 7.5f, 0.5f, 1, 0xffff0000 },
		{ 7.5f, 7.5f, 0.5f, 1, 0xffff0000 }, { -0.5f, -0.5f, 0.5f, 1, 0xff00ff00 }, { 7.5f, -0.5f, 0.5f, 1, 0xff00ff00 },
		{ -0.5f, 7.5f, 0.5f, 1, 0xff00ff00 }, { 7.5f, 7.5f, 0.5f, 1, 0xff00ff00 } };
	const BufferHandle vb8 = d->createBuffer(BufferDesc{ BufferKind::Vertex, sizeof(two), USAGE_WRITEONLY, kTL, POOL_MANAGED });
	std::memcpy(d->lockBuffer(vb8, 0, 0, 0), two, sizeof(two));
	d->unlockBuffer(vb8);
	const BufferHandle ib = d->createBuffer(BufferDesc{ BufferKind::Index16, 12, USAGE_WRITEONLY, 0, POOL_MANAGED });
	const uint16_t red[6] = { 0, 1, 2, 2, 1, 3 }, green[6] = { 4, 5, 6, 6, 5, 7 };
	std::memcpy(d->lockBuffer(ib, 0, 0, 0), red, sizeof(red));
	d->unlockBuffer(ib);
	d->setFvf(kTL);
	d->setStreamSource(0, vb8, sizeof(V2));
	d->setIndices(ib, 0);
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	uint16_t *locked = static_cast<uint16_t *>(d->lockBuffer(ib, 0, 0, 0));
	std::memcpy(locked, green, sizeof(green));
	{
		const GLStats before = d->stats();
		d->injectGLError("glBufferSubData", 1);	// the locked range's upload done, the copy's refused
		d->drawIndexedPrimitive(PT_TRIANGLELIST, 0, 8, 0, 2);
		img = read(*d);
		const GLStats &after = d->stats();
		check(after.drawsIssued == before.drawsIssued && after.transferFailures == before.transferFailures + 1 && countPixels(img, 0xff000000) == 64,
			"an indexed draw with the index buffer locked, the copy of its indices refused: abandoned");
	}
	d->drawIndexedPrimitive(PT_TRIANGLELIST, 0, 8, 0, 2);
	img = read(*d);
	check(countPixels(img, 0xff00ff00) == 64, "the next draw (the lock still outstanding): the indices as written");
	// The indices GL draws are the checked copy even when the locked bytes
	// change between the check's read and GL's (another thread writing at
	// the worst moment: the test-only hook rewrites them there).
	struct Rewrite { uint16_t *to; const uint16_t *from; } rewrite = { locked, red };
	d->betweenIndexReadsForTest([](void *u) { const Rewrite *r = static_cast<const Rewrite *>(u); std::memcpy(r->to, r->from, 12); }, &rewrite);
	std::memcpy(locked, green, sizeof(green));
	d->clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	d->drawIndexedPrimitive(PT_TRIANGLELIST, 0, 8, 0, 2);
	d->betweenIndexReadsForTest(nullptr, nullptr);
	img = read(*d);
	check(countPixels(img, 0xff00ff00) == 64 && locked[0] == 0,
		"indices rewritten between the check's read and GL's (the test hook): GL draws the checked copy (green), not the rewritten bytes (red)");
	d->unlockBuffer(ib);
	// A clear (of a rectangle: the rest of the target kept) whose target's
	// CPU pixels GL refuses: not done (GL's pixels around the rectangle would
	// be stale); counted; the CPU's pixels kept.
	d->setIndices(BufferHandle{ 0 }, 0);
	const TextureHandle back = d->backBuffer();
	const LockedBox top = d->lockTexture(back, 0, 0, nullptr, 0);
	for (uint32_t y = 0; y < 8; ++y)
		for (uint32_t x = 0; x < 8; ++x)
		{
			const uint32_t v = y < 4 ? 0xffff00ff : 0xff000000;
			std::memcpy(static_cast<uint8_t *>(top.data) + y * top.pitch + x * 4, &v, 4);
		}
	d->unlockTexture(back, 0, 0);
	{
		const uint32_t failures = d->stats().transferFailures;
		d->injectGLError("glTexSubImage2D", 0);
		const Rect bottom = { 0, 4, 8, 8 };
		d->clear(CLEAR_TARGET, 0xff0000ff, 1.0f, 0, &bottom, 1);
		img = read(*d);
		check(d->stats().transferFailures == failures + 1 && countPixels(img, 0xffff00ff) == 32 && countPixels(img, 0xff0000ff) == 0,
			"a rectangle clear whose target upload GL refused: not done, the CPU's pixels kept");
	}
	char what[120];
	std::snprintf(what, sizeof(what), "no GL error but the seven injected (%u), no debug message (%u)", d->stats().glErrors, d->stats().debugMessages);
	check(d->stats().glErrors == 7 && d->stats().debugMessages == 0, what);
	if (d->stats().glErrors != 7 || d->stats().debugMessages)
		for (const std::string &m : d->messages())
			std::printf("     | %s\n", m.c_str());
	s_label.clear();
}

/// Programs and shaders alive in the current context (the first 4096 names).
void liveNames(uint32_t &programs, uint32_t &shaders)
{
	typedef unsigned char (*IsName)(unsigned);
	const IsName isProgram = reinterpret_cast<IsName>(SDL_GL_GetProcAddress("glIsProgram"));
	const IsName isShader = reinterpret_cast<IsName>(SDL_GL_GetProcAddress("glIsShader"));
	programs = shaders = 0;
	for (unsigned id = 1; id <= 4096 && isProgram && isShader; ++id)
	{
		programs += isProgram(id) ? 1 : 0;
		shaders += isShader(id) ? 1 : 0;
	}
}

/// GL-only: the generated programs' GL names. Linked programs keep no shader
/// alive (detached before deletion); an allocation failing at any point of a
/// program's creation (the sources, the shaders' and the program's logs, the
/// cache entry) leaks no name and caches nothing; a program that fails to
/// compile is cached as failed and its draws counted.
void testProgramNames(Kind k)
{
	std::printf("-- %s: program creation's GL names under allocation failures\n", kindName(k));
	s_label = kindName(k);
	std::unique_ptr<GLDevice> d = createGLDevice(8, 8, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(k));
	d->setRenderState(RS_LIGHTING, 0);
	d->setRenderState(RS_CULLMODE, CULL_NONE);
	d->setRenderState(RS_ALPHATESTENABLE, 1);
	diffuseOnly(*d);
	uint32_t programs = 0, shaders = 0;
	auto names = [&](const char *what) {
		liveNames(programs, shaders);
		char msg[200];
		const size_t linked = d->programCount() - d->stats().programFailures;	// failed programs are cached without a name
		std::snprintf(msg, sizeof(msg), "%s: %u programs alive, %zu linked in the cache; %u shaders alive", what, programs, linked, shaders);
		check(programs == linked && shaders == 0, msg);
	};
	// Each alpha function makes a new program.
	for (uint32_t f = CMP_LESS; f <= CMP_NOTEQUAL; ++f)
	{
		d->setRenderState(RS_ALPHAFUNC, f);
		quadTL(*d, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xffffffff);
	}
	names("five programs linked");
	// Five allocation points per program (sources, two shader logs, the
	// program log, the cache entry): each failing in turn, then none.
	bool sweep = true;
	for (uint32_t point = 0; point < 6; ++point)
	{
		const size_t cached = d->programCount();
		const uint32_t failures = d->stats().allocationFailures;
		d->injectAllocationFailure(point);
		d->setRenderState(RS_ALPHAFUNC, CMP_GREATEREQUAL);
		d->setTextureStageState(0, TSS_COLORARG2, point & 1 ? TA_SPECULAR : TA_DIFFUSE);
		d->setTextureStageState(0, TSS_ALPHAARG2, TA_DIFFUSE | (point << 4 & TA_COMPLEMENT));
		quadTL(*d, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xffffffff);
		const bool failed = d->stats().allocationFailures == failures + 1;
		sweep = sweep && (point < 5 ? failed && d->programCount() == cached : !failed && d->programCount() == cached + 1);
		d->injectAllocationFailure(0xffffffffu);
		char what[80];
		std::snprintf(what, sizeof(what), "allocation point %u %s", point, point < 5 ? "failing" : "(none failing)");
		names(what);
	}
	check(sweep, "points 0-4 fail the draw and cache nothing; with none failing the program is linked and cached");
	// A program that does not compile: cached as failed, each draw counted.
	d->setTextureStageState(0, TSS_COLOROP, TOP_ADD);
	d->injectGLError("glCompileShader", 0);
	quadTL(*d, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xffffffff);
	quadTL(*d, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xffffffff);
	check(d->stats().programFailures == 1 && d->stats().failedProgramDraws == 2, "a program that failed to compile: failed once, both its draws counted");
	names("after the failed program");
	s_label.clear();
}

/// GL-only: a lost context (simulated: loseContext, as a driver reset
/// reported through glGetGraphicsResetStatus) makes status() NOT_RESET;
/// reset() replaces the context and rebuilds every GL object from the CPU
/// storage: the same texture and buffer handles draw the same image. A
/// reset with parameters it refuses leaves the device lost; while lost no
/// draw is issued; a recovery GL refuses any object of (each of the device's
/// own objects, a texture, a depth surface, a buffer) fails and leaves the
/// device lost, and the next reset recovers; a render target drawn after its
/// last read-back holds what the CPU last held; a context without
/// glGetGraphicsResetStatus claims no reset notification.
void testContextLoss(Kind k)
{
	std::printf("-- %s: a lost context recovered by reset()\n", kindName(k));
	s_label = kindName(k);
	std::unique_ptr<GLDevice> d = createGLDevice(8, 8, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(k));
	std::printf("     reset notification: %s\n", d->usesResetNotification() ? "granted" : "not granted (resets go unreported)");
	std::vector<uint32_t> texels(16);
	for (uint32_t i = 0; i < 16; ++i)
		texels[i] = 0xff000000u | (i * 0x101010u) | (i & 1 ? 0xff0000u : 0);
	const TextureHandle t = makeTexture(*d, 4, 4, texels);
	struct V { float x, y, z, rhw; uint32_t c; float u, v; };
	const V q[4] = { { -0.5f, -0.5f, 0.5f, 1, 0xffffffff, 0, 0 }, { 7.5f, -0.5f, 0.5f, 1, 0xffffffff, 1, 0 },
		{ -0.5f, 7.5f, 0.5f, 1, 0xffffffff, 0, 1 }, { 7.5f, 7.5f, 0.5f, 1, 0xffffffff, 1, 1 } };
	const BufferHandle vb = d->createBuffer(BufferDesc{ BufferKind::Vertex, sizeof(q), USAGE_WRITEONLY, kTLT, POOL_MANAGED });
	std::memcpy(d->lockBuffer(vb, 0, 0, 0), q, sizeof(q));
	d->unlockBuffer(vb);
	auto draw = [&] {
		d->setRenderState(RS_LIGHTING, 0);
		d->setRenderState(RS_CULLMODE, CULL_NONE);
		d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1.0f, 0, nullptr, 0);
		d->setTexture(0, t);
		d->setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		d->setFvf(kTLT);
		d->setStreamSource(0, vb, sizeof(V));
		d->drawPrimitive(PT_TRIANGLESTRIP, 0, 2);
		return read(*d);
	};
	const Image before = draw();
	check(d->status() == STATUS_OK, "status() OK before");
	d->loseContext();
	check(d->status() == STATUS_NOT_RESET, "a lost context: status() NOT_RESET");
	const PresentParams p = { 8, 8, FMT_A8R8G8B8, ZFMT_D24S8, true, 0, nullptr };
	check(d->reset(p) && d->status() == STATUS_OK && d->stats().contextRecoveries == 1, "reset() replaces the context: status() OK");
	const Image after = draw();
	check(compare(before, after).pixels == 0 && countPixels(after, 0xff000000) < 64,
		"the texture and vertex buffer created before the loss draw the same image after the reset");
	check(d->stats().glErrors == 0 && d->stats().debugMessages == 0, "no GL error or debug message");
	// Refused parameters: nothing changes, the device stays lost (no
	// recovery attempted); draws are dropped and counted, no GL call made.
	d->loseContext();
	const PresentParams bad = { 0, 0, FMT_A8R8G8B8, ZFMT_D24S8, true, 0, nullptr };
	check(!d->reset(bad) && d->status() == STATUS_NOT_RESET && d->stats().contextRecoveries == 1,
		"a lost device, reset() with a 0x0 back buffer: refused, still NOT_RESET, no recovery attempted");
	auto lostDraw = [&] {
		const GLStats s0 = d->stats();
		const Image img = draw();
		quadTL(*d, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xffffffff);
		const GLStats &s1 = d->stats();
		return s1.drawsIssued == s0.drawsIssued && s1.lostDraws == s0.lostDraws + 2 && s1.glErrors == s0.glErrors && img.w == 8;
	};
	check(lostDraw(), "two draws on a lost device: dropped (lostDraws), none issued, no GL error");
	check(d->reset(p) && d->status() == STATUS_OK && d->stats().contextRecoveries == 2 && compare(before, draw()).pixels == 0,
		"the next reset() recovers: the same image");
	// Each object of a recovery refused in turn: reset() fails, the device
	// stays lost (no draw issued against a missing object), the next reset()
	// recovers.
	const struct { const char *function; uint32_t skip; const char *what; } refusals[] = {
		{ "glGenVertexArrays", 0, "the vertex array" }, { "glGenBuffers", 0, "the user-pointer buffer" },
		{ "glGenFramebuffers", 0, "the draw framebuffer" }, { "glGenFramebuffers", 1, "the read framebuffer" },
		{ "glGenSamplers", 0, "the samplers" }, { "glGenSamplers", 1, "the magnification samplers" },
		{ "glGenTextures", 0, "the packed formats' probe" }, { "glTexImage2D", 3, "a texture's level" },
		{ "glRenderbufferStorage", 0, "the depth surface" }, { "glGenBuffers", 1, "a vertex buffer's name" },
		{ "glBufferData", 0, "a vertex buffer's storage" } };
	uint32_t injected = 0;
	for (const auto &r : refusals)
	{
		d->loseContext();
		d->injectGLError(r.function, r.skip);
		const uint32_t errors = d->stats().glErrors;
		const bool refused = !d->reset(p) && d->status() == STATUS_NOT_RESET && d->stats().glErrors == errors + 1;
		++injected;
		const bool dropped = lostDraw();
		const bool recovered = d->reset(p) && d->status() == STATUS_OK && compare(before, draw()).pixels == 0;
		char what[200];
		std::snprintf(what, sizeof(what), "a recovery with %s refused (%s #%u): reset() fails, the device stays lost, draws dropped; the next reset() recovers",
			r.what, r.function, r.skip + 1);
		check(refused && dropped && recovered, what);
	}
	// A render target drawn after its last read-back: after a recovery it
	// holds what the CPU last held (D3D8 loses default-pool contents).
	{
		TextureDesc desc = {};
		desc.type = TextureType::Texture2D;
		desc.width = desc.height = 8;
		desc.depth = 1;
		desc.levels = 1;
		desc.format = FMT_A8R8G8B8;
		desc.usage = USAGE_RENDERTARGET;
		desc.pool = POOL_DEFAULT;
		const TextureHandle rt = d->createTexture(desc);
		d->setRenderTarget(rt, TextureHandle{ 0 });
		d->clear(CLEAR_TARGET, 0xff123456, 1.0f, 0, nullptr, 0);
		const bool held = countPixels(read(*d, rt), 0xff123456) == 64;
		d->clear(CLEAR_TARGET, 0xff654321, 1.0f, 0, nullptr, 0);	// GL's newer than the CPU's
		d->loseContext();
		const bool reset = d->reset(p);
		check(held && reset && countPixels(read(*d, rt), 0xff123456) == 64,
			"a render target cleared after its last read-back: after the recovery it reads what the CPU last held");
		d->destroyTexture(rt);
	}
	// A context without glGetGraphicsResetStatus (hidden: the next context's
	// entry points) claims no reset notification.
	if (d->usesResetNotification())
	{
		d->hideEntryPointForTest("glGetGraphicsResetStatus");
		d->loseContext();
		const bool reset = d->reset(p);
		const bool without = !d->usesResetNotification();
		d->hideEntryPointForTest(nullptr);
		d->loseContext();
		check(reset && without && d->reset(p) && d->usesResetNotification(),
			"a context without glGetGraphicsResetStatus: no reset notification claimed (the next one with it: claimed)");
	}
	char what[120];
	std::snprintf(what, sizeof(what), "no GL error but the %u injected (%u), no debug message (%u)", injected, d->stats().glErrors, d->stats().debugMessages);
	check(d->stats().glErrors == injected && d->stats().debugMessages == 0, what);
	if (d->stats().glErrors != injected || d->stats().debugMessages)
		for (const std::string &m : d->messages())
			std::printf("     | %s\n", m.c_str());
	s_label.clear();
}

// --- Random scenes, image against image --------------------------------------------

/// SEED's random scene drawn on a software device and a GL device: mipmapped
/// 2D, cube and volume textures (levels in distinct colours, a texture often
/// bound to both stages), per stage the filters (ANISOTROPIC minification
/// with MAXANISOTROPY 1 among them), the mip filter, MAXMIPLEVEL,
/// MIPMAPLODBIAS, the coordinate source (the set, camera-space position,
/// normal or reflection vector) and the operation; SetLOD; lighting on or off
/// with a directional light; NORMALIZENORMALS; a world scale; receding and
/// tilted quads with normals under a perspective projection. The images may
/// differ by GL's rounding (one or two steps where filtered or lit) and at the
/// rare pixel whose sample lies on a texel boundary or half a level from the
/// next: at most 3% of the pixels by more than 8 in a channel. A per-stage
/// state lost (one texture object's state shared by two stages, an ignored
/// MAXMIPLEVEL, an unnormalized normal) changes whole regions.
bool imageFuzz(Kind kind, uint64_t seed, uint32_t &worstOver, std::string &what)
{
	Rng r{ seed * 0x9e3779b97f4a7c15ull + 7 };
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(32, 32);
	std::unique_ptr<GLDevice> gl = createGLDevice(32, 32, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(kind));
	if (!gl)
		return false;
	Device *dev[2] = { sw.get(), gl.get() };
	// The scene's choices, made once, then applied to both devices.
	const TextureType types[3] = { TextureType::Texture2D, TextureType::Cube, TextureType::Volume };
	struct Tex { TextureType type; uint32_t size, levels, lod; } texs[2];
	for (Tex &t : texs)
	{
		t.type = types[r.below(5) < 3 ? 0 : 1 + r.below(2)];
		t.size = r.pick({ 8u, 16u, 32u });
		t.levels = 2 + r.below(4);
		t.lod = r.below(t.levels);
	}
	struct Stage { uint32_t tex, op, mip, minF, magF, maxMip, tci, set; float bias; } st[2];
	const uint32_t stages = 1 + r.below(2);
	const bool shared = r.below(2) == 0;
	for (uint32_t s = 0; s < stages; ++s)
	{
		Stage &k = st[s];
		k.tex = shared ? 0 : s;
		k.op = s == 0 ? TOP_SELECTARG1 : r.pick({ uint32_t(TOP_ADD), uint32_t(TOP_MODULATE), uint32_t(TOP_SUBTRACT) });
		k.mip = r.pick({ uint32_t(TEXF_NONE), uint32_t(TEXF_POINT), uint32_t(TEXF_LINEAR) });
		k.minF = r.pick({ uint32_t(TEXF_POINT), uint32_t(TEXF_LINEAR) });
		k.magF = r.pick({ uint32_t(TEXF_POINT), uint32_t(TEXF_LINEAR) });
		k.maxMip = r.below(5);
		k.tci = r.pick({ 0u, 0u, uint32_t(TCI_CAMERASPACEPOSITION), uint32_t(TCI_CAMERASPACENORMAL), uint32_t(TCI_CAMERASPACEREFLECTIONVECTOR) });
		k.bias = float(int(r.below(9)) - 4) * 0.25f + 1.0f / 32.0f;	// off the half levels
	}
	const bool lighting = r.below(2) == 0, normalize = r.below(2) == 0;
	const float scale = r.pick({ 1.0f, 0.25f, 2.0f });
	struct NT { float x, y, z, nx, ny, nz; uint32_t diffuse; float u, v, w; };
	std::vector<NT> verts;
	for (int q = 0; q < 2; ++q)
	{
		// A quad receding from z0 to z1, tilted; its normals tilted too.
		const float x0 = float(int(r.below(5)) - 3), x1 = x0 + 1.0f + float(r.below(4)), y = float(int(r.below(3)) - 2) * 0.5f;
		const float z0 = 1.6f + float(r.below(4)), z1 = z0 + 1.0f + float(r.below(20));
		const float uMax = float(1 + r.below(4)) + 0.013f, vMax = float(1 + r.below(8)) + 0.029f;
		// Normals off the ties: no two components of equal size (a cube
		// direction on a face boundary) and no coordinate a whole number (a
		// texel boundary) when camera-space normals are the coordinates.
		const float nx = float(int(r.below(5)) - 2) * 0.31f, nz = -1.07f + float(r.below(3)) * 0.23f;
		const uint32_t c = 0xff000000u | uint32_t(r.next() & 0x00ffffffu) | 0x00404040u;
		const NT quad[6] = { { x0, y, z0, nx, 0.93f, nz, c, 0.011f, 0.017f, 0.3f }, { x1, y, z0, nx, 0.93f, nz, c, uMax, 0.017f, 0.3f },
			{ x0, y + 2.0f, z1, nx, 0.93f, nz, c, 0.011f, vMax, 0.7f }, { x0, y + 2.0f, z1, nx, 0.93f, nz, c, 0.011f, vMax, 0.7f },
			{ x1, y, z0, nx, 0.93f, nz, c, uMax, 0.017f, 0.3f }, { x1, y + 2.0f, z1, nx, 0.93f, nz, c, uMax, vMax, 0.7f } };
		verts.insert(verts.end(), quad, quad + 6);
	}
	// MINFILTER ANISOTROPIC on some LINEAR stages (drawn last, so that the
	// scenes before it are unchanged), with MAXANISOTROPY 1: the driver's
	// footprint is then isotropic and the software device's LINEAR its
	// reference, while GL takes the anisotropic path (textureGrad, the bias
	// in the sampler, the base as its MIN_LOD, magnified pixels through the
	// magnification sampler).
	// Not on cube maps: textureGrad takes GL's own cube level of detail (the
	// direction's derivatives projected on the face), where both devices'
	// own approximate it from the derivatives' x and y. Not with a POINT mip
	// filter: the level is the driver's own on this path, and hardware
	// rounds one near k + 0.5 otherwise than llvmpipe (NVIDIA and radeonsi:
	// 49 pixels of seed 9 took the other level).
	for (uint32_t s = 0; s < stages; ++s)
		if (r.below(3) == 0 && st[s].minF == TEXF_LINEAR && st[s].mip != TEXF_POINT && texs[st[s].tex].type != TextureType::Cube)
			st[s].minF = TEXF_ANISOTROPIC;
	Image img[2];
	for (int i = 0; i < 2; ++i)
	{
		Device &d = *dev[i];
		d.setRenderState(RS_CULLMODE, CULL_NONE);
		d.clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1.0f, 0, nullptr, 0);
		TextureHandle handles[2];
		for (int t = 0; t < 2; ++t)
		{
			TextureDesc desc = {};
			desc.type = texs[t].type;
			desc.width = desc.height = texs[t].size;
			desc.depth = texs[t].type == TextureType::Volume ? texs[t].size : 1;
			desc.levels = texs[t].levels;
			desc.format = FMT_A8R8G8B8;
			desc.pool = POOL_MANAGED;
			handles[t] = d.createTexture(desc);
			for (uint32_t f = 0; f < (desc.type == TextureType::Cube ? 6u : 1u); ++f)
				for (uint32_t l = 0; l < d.textureLevels(handles[t]); ++l)
				{
					const Box e = d.levelExtent(handles[t], l);
					const LockedBox b = d.lockTexture(handles[t], l, f, nullptr, 0);
					for (uint32_t z = 0; z < e.back; ++z)
						for (uint32_t y = 0; y < e.bottom; ++y)
							for (uint32_t x = 0; x < e.right; ++x)
							{
								// The level's colour, a checker of two shades: levels and kernels both show.
								const uint32_t v = (kMipColors[(l + t * 3) % 7] | 0x00101010u) + (((x ^ y ^ z ^ f) & 1) ? 0x00303030u : 0);
								std::memcpy(static_cast<uint8_t *>(b.data) + z * b.slicePitch + y * b.pitch + x * 4, &v, 4);
							}
					d.unlockTexture(handles[t], l, f);
				}
			d.setTextureLod(handles[t], texs[t].lod);
		}
		for (uint32_t s = 0; s < stages; ++s)
		{
			const Stage &k = st[s];
			d.setTexture(s, handles[k.tex]);
			d.setTextureStageState(s, TSS_COLOROP, k.op);
			d.setTextureStageState(s, TSS_COLORARG1, TA_TEXTURE);
			d.setTextureStageState(s, TSS_COLORARG2, TA_CURRENT);
			d.setTextureStageState(s, TSS_ALPHAOP, TOP_SELECTARG1);
			d.setTextureStageState(s, TSS_ALPHAARG1, TA_DIFFUSE);
			d.setTextureStageState(s, TSS_MIPFILTER, k.mip);
			d.setTextureStageState(s, TSS_MINFILTER, k.minF);
			d.setTextureStageState(s, TSS_MAXANISOTROPY, 1);
			d.setTextureStageState(s, TSS_MAGFILTER, k.magF);
			d.setTextureStageState(s, TSS_MAXMIPLEVEL, k.maxMip);
			d.setTextureStageState(s, TSS_MIPMAPLODBIAS, bitsOf(k.bias));
			d.setTextureStageState(s, TSS_TEXCOORDINDEX, k.tci);
		}
		d.setRenderState(RS_LIGHTING, lighting);
		d.setRenderState(RS_NORMALIZENORMALS, normalize);
		Material m = {};
		m.diffuse = Color4{ 0.9f, 0.8f, 0.7f, 1 };
		m.ambient = Color4{ 0.3f, 0.3f, 0.3f, 1 };
		d.setMaterial(m);
		d.setRenderState(RS_AMBIENT, 0xff404040);
		Light l = {};
		l.type = LIGHT_DIRECTIONAL;
		l.diffuse = Color4{ 1, 1, 1, 1 };
		l.direction = Vec3{ 0.3f, -0.7f, 0.6f };
		d.setLight(0, l);
		d.enableLight(0, true);
		Matrix4 world = Matrix4::identity();
		world.m[0][0] = world.m[1][1] = world.m[2][2] = scale;
		Matrix4 view = Matrix4::identity();	// the inverse scale: the geometry in view whatever SCALE is
		view.m[0][0] = view.m[1][1] = view.m[2][2] = 1.0f / scale;
		d.setTransform(TS_WORLD, world);
		d.setTransform(TS_VIEW, view);
		d.setTransform(TS_PROJECTION, perspective(1.0f, 1.0f, 1.0f, 50.0f));
		d.setFvf(FVF_XYZ | FVF_NORMAL | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT) | fvfTexCoordSize3(0));
		d.drawPrimitiveUP(PT_TRIANGLELIST, 4, verts.data(), sizeof(NT));
		img[i] = read(d);
	}
	const Diff diff = compare(img[0], img[1], 8);
	worstOver = std::max(worstOver, diff.over);
	if (diff.over > 1024 * 3 / 100)
	{
		// What the scene was, for the failure's reader.
		for (int i = 0; i < 2; ++i)
			std::printf("     | texture %d: type %d, %u texels, %u levels, SetLOD %u\n", i, int(texs[i].type), texs[i].size, texs[i].levels, texs[i].lod);
		for (uint32_t s = 0; s < stages; ++s)
			std::printf("     | stage %u: texture %u, op %u, mip %u, min %u, mag %u, MAXMIPLEVEL %u, TCI %#x, bias %g\n", s, st[s].tex, st[s].op, st[s].mip,
				st[s].minF, st[s].magF, st[s].maxMip, st[s].tci, double(st[s].bias));
	}
	char buf[200];
	std::snprintf(buf, sizeof(buf), "seed %llu: %u pixels differ, %u by more than 8 (stages %u, shared %d, lighting %d, normalize %d, scale %g)",
		(unsigned long long)seed, diff.pixels, diff.over, stages, shared, lighting, normalize, double(scale));
	what = buf;
	const GLStats &s = gl->stats();
	return diff.over <= 1024 * 3 / 100 && s.glErrors == 0 && s.debugMessages == 0 && s.shaderLogs == 0 && s.programFailures == 0;
}

void testImageFuzz(int first, int seeds)
{
	for (Kind k : s_glKinds)
	{
		std::printf("-- %s: %d random scenes (per-stage mip state, SetLOD, shared textures, NORMALIZENORMALS), image against image\n", kindName(k), seeds);
		s_label = kindName(k);
		uint32_t worst = 0, failed = 0;
		for (int seed = first; seed < first + seeds; ++seed)
		{
			std::string what;
			if (!imageFuzz(k, uint64_t(seed), worst, what))
			{
				++failed;
				check(false, what);
			}
		}
		char what[160];
		std::snprintf(what, sizeof(what), "%d scenes within 3%% of pixels beyond 8 of the software device's (worst %u of 1024)", seeds, worst);
		check(failed == 0, what);
	}
	s_label.clear();
}

// --- A lock written from another thread across frames (Device.h) ---------------------

/// Where BYTES (N of them) occur in the current context's GL buffers and
/// compressed 2D textures (names 1-4096, read with GL 4.5's named reads, which
/// bind nothing): the number of objects holding them, -1 when the context is
/// older than 4.5 (not searchable). The test's own calls raise no GL error.
int glObjectsHolding(const uint8_t *bytes, size_t n)
{
	typedef void (*GetIntegerv)(unsigned, int *);
	typedef unsigned char (*IsName)(unsigned);
	typedef void (*NamedParameter)(unsigned, unsigned, int *);
	typedef void (*LevelParameter)(unsigned, int, unsigned, int *);
	typedef void (*NamedBufferSubData)(unsigned, intptr_t, intptr_t, void *);
	typedef void (*CompressedImage)(unsigned, int, int, void *);
	auto proc = [](const char *name) { return SDL_GL_GetProcAddress(name); };
	const GetIntegerv getIntegerv = reinterpret_cast<GetIntegerv>(proc("glGetIntegerv"));
	int major = 0, minor = 0;
	if (getIntegerv)
	{
		getIntegerv(0x821B /* GL_MAJOR_VERSION */, &major);
		getIntegerv(0x821C /* GL_MINOR_VERSION */, &minor);
	}
	const IsName isBuffer = reinterpret_cast<IsName>(proc("glIsBuffer")), isTexture = reinterpret_cast<IsName>(proc("glIsTexture"));
	const NamedParameter bufferParameter = reinterpret_cast<NamedParameter>(proc("glGetNamedBufferParameteriv"));
	const NamedParameter textureParameter = reinterpret_cast<NamedParameter>(proc("glGetTextureParameteriv"));
	const LevelParameter levelParameter = reinterpret_cast<LevelParameter>(proc("glGetTextureLevelParameteriv"));
	const NamedBufferSubData bufferData = reinterpret_cast<NamedBufferSubData>(proc("glGetNamedBufferSubData"));
	const CompressedImage compressedImage = reinterpret_cast<CompressedImage>(proc("glGetCompressedTextureImage"));
	if (major * 10 + minor < 45 || !isBuffer || !isTexture || !bufferParameter || !textureParameter || !levelParameter || !bufferData || !compressedImage)
		return -1;
	auto holds = [&](const std::vector<uint8_t> &v) { return std::search(v.begin(), v.end(), bytes, bytes + n) != v.end(); };
	int found = 0;
	for (unsigned id = 1; id <= 4096; ++id)
	{
		if (isBuffer(id))
		{
			int size = 0;
			bufferParameter(id, 0x8764 /* GL_BUFFER_SIZE */, &size);
			std::vector<uint8_t> v(size_t(std::max(size, 0)));
			if (size > 0)
				bufferData(id, 0, size, v.data());
			found += holds(v);
		}
		if (isTexture(id))
		{
			int target = 0, compressed = 0, size = 0;
			textureParameter(id, 0x1006 /* GL_TEXTURE_TARGET */, &target);
			if (target != 0x0DE1 /* GL_TEXTURE_2D */)
				continue;
			levelParameter(id, 0, 0x86A1 /* GL_TEXTURE_COMPRESSED */, &compressed);
			if (!compressed)
				continue;
			levelParameter(id, 0, 0x86A0 /* GL_TEXTURE_COMPRESSED_IMAGE_SIZE */, &size);
			std::vector<uint8_t> v(size_t(std::max(size, 0)));
			if (size > 0)
				compressedImage(id, 0, size, v.data());
			found += holds(v);
		}
	}
	return found;
}

/// A context lost and recovered (reset()) while a buffer range and a DXT1
/// level (S3TC where the driver has it: the recovery allocates the
/// compressed level) are locked and written by another thread: the recovery
/// uploads nothing (no upload counter moves, and no GL buffer or compressed
/// texture holds the marker written through the locks); after the unlocks
/// both draw what was written last.
void testRecoveryAcrossLocks(Kind k)
{
	std::unique_ptr<GLDevice> d = createGLDevice(16, 16, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(k, DxtUpload::Auto));
	TextureDesc desc = {};
	desc.type = TextureType::Texture2D;
	desc.width = desc.height = 16;
	desc.depth = 1;
	desc.levels = 1;
	desc.format = FMT_DXT1;
	desc.pool = POOL_MANAGED;
	const TextureHandle t = d->createTexture(desc);
	struct V { float x, y, z, rhw; uint32_t c; float u, v; };
	const BufferHandle vb = d->createBuffer(BufferDesc{ BufferKind::Vertex, 4 * sizeof(V), USAGE_WRITEONLY, kTLT, POOL_MANAGED });
	const LockedBox tb = d->lockTexture(t, 0, 0, nullptr, 0);
	uint8_t *vp = static_cast<uint8_t *>(d->lockBuffer(vb, 0, 0, 0));
	static const uint8_t kMark[16] = { 'r', 'b', '3', '6', 'c', ' ', 'l', 'o', 'c', 'k', ' ', 'm', 'a', 'r', 'k', '!' };
	const size_t texBytes = size_t(tb.pitch) * 4, bufBytes = 4 * sizeof(V);	// 16x16 DXT1: 4 rows of 4 blocks
	std::atomic<bool> stop(false), marked(false);
	std::thread writer([&] {
		while (!stop.load(std::memory_order_relaxed))
		{
			for (size_t i = 0; i + 16 <= texBytes; i += 16)
				std::memcpy(static_cast<uint8_t *>(tb.data) + i, kMark, 16);
			for (size_t i = 0; i + 16 <= bufBytes; i += 16)
				std::memcpy(vp + i, kMark, 16);
			marked.store(true, std::memory_order_release);
		}
	});
	while (!marked.load(std::memory_order_acquire))
		std::this_thread::yield();
	const uint32_t bufferUploads = d->stats().bufferUploads, textureUploads = d->stats().textureUploads;
	d->loseContext();
	const bool reset = d->reset(PresentParams{ 16, 16, FMT_A8R8G8B8, ZFMT_D24S8, true, 0, nullptr });
	const bool still = d->stats().bufferUploads == bufferUploads && d->stats().textureUploads == textureUploads;
	const int holding = glObjectsHolding(kMark, sizeof(kMark));
	stop.store(true);
	writer.join();
	// What is written last: solid red blocks (both colours 0xf800, indices 0)
	// and a quad over the target.
	for (size_t i = 0; i < texBytes; i += 8)
	{
		const uint8_t block[8] = { 0x00, 0xf8, 0x00, 0xf8, 0, 0, 0, 0 };
		std::memcpy(static_cast<uint8_t *>(tb.data) + i, block, 8);
	}
	const V q[4] = { { -0.5f, -0.5f, 0.5f, 1, 0xffffffff, 0, 0 }, { 15.5f, -0.5f, 0.5f, 1, 0xffffffff, 1, 0 },
		{ -0.5f, 15.5f, 0.5f, 1, 0xffffffff, 0, 1 }, { 15.5f, 15.5f, 0.5f, 1, 0xffffffff, 1, 1 } };
	std::memcpy(vp, q, sizeof(q));
	d->unlockTexture(t, 0, 0);
	d->unlockBuffer(vb);
	d->setRenderState(RS_LIGHTING, 0);
	d->setRenderState(RS_CULLMODE, CULL_NONE);
	d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1.0f, 0, nullptr, 0);
	d->setTexture(0, t);
	d->setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	d->setFvf(kTLT);
	d->setStreamSource(0, vb, sizeof(V));
	d->drawPrimitive(PT_TRIANGLESTRIP, 0, 2);
	const Image img = read(*d);
	char what[240];
	std::snprintf(what, sizeof(what), "a reset of a lost device with a buffer and a DXT1 level (%s) locked and written on another thread: "
		"no upload counted, %s; drawn after the unlocks", d->usesNativeDxt() ? "S3TC" : "decoded",
		holding < 0 ? "GL's objects not searchable (GL older than 4.5)" : holding == 0 ? "no GL object holds a byte written through the locks"
																		  : "a GL object holds bytes written through the locks");
	check(reset && still && holding <= 0 && countPixels(img, 0xffff0000) == 256, what);
	if (holding < 0)
		std::printf("     note: the GL objects were not searched (GL older than 4.5)\n");
	check(d->stats().glErrors == 0 && d->stats().debugMessages == 0, "no GL error or debug message (recovery across locks)");
}

void testLockAcrossThreads(Kind k)
{
	std::printf("-- %s: texture and buffer locks written from another thread while frames are drawn and presented\n", kindName(k));
	s_label = kindName(k);
	std::unique_ptr<GLDevice> d = createGLDevice(64, 64, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(k));
	d->setRenderState(RS_LIGHTING, 0);
	d->setRenderState(RS_CULLMODE, CULL_NONE);
	// A8R8G8B8 goes to GL as stored (the driver copies it), R5G6B5 decoded
	// first (the backend's own code reads the texels).
	TextureHandle tex[2];
	LockedBox box[2];
	for (int i = 0; i < 2; ++i)
	{
		TextureDesc desc = {};
		desc.type = TextureType::Texture2D;
		desc.width = desc.height = 64;
		desc.depth = 1;
		desc.levels = 1;
		desc.format = i ? FMT_R5G6B5 : FMT_A8R8G8B8;
		desc.pool = POOL_MANAGED;
		tex[i] = d->createTexture(desc);
	}
	diffuseOnly(*d);
	d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff102030, 1.0f, 0, nullptr, 0);
	for (int i = 0; i < 2; ++i)
		box[i] = d->lockTexture(tex[i], 0, 0, nullptr, 0);
	auto pattern = [](uint32_t x, uint32_t y) { return 0xff000000u | (x * 4) << 16 | (y * 4) << 8 | ((x ^ y) * 4); };
	auto pattern565 = [](uint32_t x, uint32_t y) { return uint16_t((x >> 1) << 11 | y << 5 | ((x ^ y) >> 1)); };
	std::atomic<uint32_t> rows(0);
	std::thread writer([&] {
		for (uint32_t y = 0; y < 64; ++y)
		{
			for (uint32_t x = 0; x < 64; ++x)
			{
				const uint32_t v = pattern(x, y);
				const uint16_t w = pattern565(x, y);
				std::memcpy(static_cast<uint8_t *>(box[0].data) + y * box[0].pitch + x * 4, &v, 4);
				std::memcpy(static_cast<uint8_t *>(box[1].data) + y * box[1].pitch + x * 2, &w, 2);
			}
			rows.store(y + 1, std::memory_order_release);
			if (y % 8 == 7)
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	});
	uint32_t frames = 0;
	const uint32_t uploads = d->stats().textureUploads;
	while (rows.load(std::memory_order_acquire) < 64 || frames < 3)
	{
		d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff102030, 1.0f, 0, nullptr, 0);
		d->setTexture(0, tex[frames & 1]);	// bound while locked: GL keeps its old copy until the unlock
		quadTL(*d, 8, 8, 24, 24, 0.5f, 0xffff0000);
		d->present();
		++frames;
	}
	writer.join();
	char what[200];
	std::snprintf(what, sizeof(what), "no texture uploaded while its level is locked (%u frames drawn with them bound: %u uploads)", frames,
		d->stats().textureUploads - uploads);
	check(d->stats().textureUploads == uploads, what);
	for (int i = 0; i < 2; ++i)
		d->unlockTexture(tex[i], 0, 0);
	d->setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	d->setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	bool same = true;
	for (int i = 0; i < 2; ++i)
	{
		d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1.0f, 0, nullptr, 0);
		d->setTexture(0, tex[i]);
		quadTLT(*d, -0.5f, -0.5f, 63.5f, 63.5f, 0xffffffff);
		const Image img = read(*d);
		for (uint32_t y = 0; y < 64; ++y)
			for (uint32_t x = 0; x < 64; ++x)
			{
				uint32_t want = pattern(x, y);
				if (i)
				{
					const uint16_t w = pattern565(x, y);
					auto widen = [](uint32_t v, unsigned bits) { uint32_t r = v << (8 - bits); for (unsigned h = bits; h < 8; h += bits) r |= r >> h; return r; };
					want = 0xff000000u | widen(w >> 11, 5) << 16 | widen((w >> 5) & 63, 6) << 8 | widen(w & 31, 5);
				}
				same = same && img.at(x, y) == want;
			}
	}
	std::snprintf(what, sizeof(what), "the texels written on the other thread over %u presented frames are drawn after the unlock (both formats)", frames);
	check(same && frames >= 3 && d->presentedFrames() == frames, what);
	// A buffer range written on another thread while a nested DISCARD lock
	// of another range is written and closed on this one: the inner unlock
	// uploads nothing (an upload would read the range still being
	// written); the outer unlock uploads both; the draw shows both.
	struct V { float x, y, z, rhw; uint32_t c; };
	const BufferHandle vb = d->createBuffer(BufferDesc{ BufferKind::Vertex, 8 * sizeof(V), USAGE_WRITEONLY | USAGE_DYNAMIC, kTL, POOL_DEFAULT });
	V *a = static_cast<V *>(d->lockBuffer(vb, 0, 4 * sizeof(V), 0));
	std::atomic<bool> started(false);
	std::thread buffers([&] {
		started.store(true, std::memory_order_release);
		for (int round = 0; round < 2000; ++round)
			for (int i = 0; i < 4; ++i)
				a[i] = V{ i & 1 ? 31.5f : -0.5f, i & 2 ? 31.5f : -0.5f, 0.5f, 1, 0xff00ff00 };
	});
	while (!started.load(std::memory_order_acquire))
		std::this_thread::yield();
	const uint32_t bufferUploads = d->stats().bufferUploads;
	V *b = static_cast<V *>(d->lockBuffer(vb, 4 * sizeof(V), 4 * sizeof(V), LOCK_DISCARD));
	for (int i = 0; i < 4; ++i)
		b[i] = V{ i & 1 ? 63.5f : 31.5f, i & 2 ? 63.5f : 31.5f, 0.5f, 1, 0xff0000ff };
	d->unlockBuffer(vb);
	const uint32_t afterInner = d->stats().bufferUploads;
	buffers.join();
	d->unlockBuffer(vb);
	diffuseOnly(*d);
	d->setTexture(0, TextureHandle{ 0 });
	d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1.0f, 0, nullptr, 0);
	d->setFvf(kTL);
	d->setStreamSource(0, vb, sizeof(V));
	d->drawPrimitive(PT_TRIANGLESTRIP, 0, 2);
	d->drawPrimitive(PT_TRIANGLESTRIP, 4, 2);
	const Image img = read(*d);
	check(afterInner == bufferUploads && d->stats().bufferUploads > bufferUploads && countPixels(img, 0xff00ff00) == 1024
			&& countPixels(img, 0xff0000ff) == 1024,
		"a nested DISCARD unlock while another thread writes the outer range uploads nothing; both ranges drawn after the outer unlock");
	check(d->stats().glErrors == 0 && d->stats().debugMessages == 0, "no GL error or debug message");
	d.reset();
	testRecoveryAcrossLocks(k);
	s_label.clear();
}

/// --planted-race (native_render_backend_gl_tsan_planted, ThreadSanitizer
/// trees): an R5G6B5 texture's locked level written on another thread while
/// the test-only hook uploads it anyway (decoding it in the backend's own
/// code): ThreadSanitizer must report the race under the test's
/// suppressions (Data/render_backend_gl.tsan.supp), which therefore cannot
/// hide a race on the backend's memory.
int plantedRace()
{
	std::unique_ptr<GLDevice> d = createGLDevice(16, 16, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(GL_CLIP_CONTROL));
	if (!d)
		return 77;
	TextureDesc desc = {};
	desc.type = TextureType::Texture2D;
	desc.width = desc.height = 64;
	desc.depth = 1;
	desc.levels = 1;
	desc.format = FMT_R5G6B5;
	desc.pool = POOL_MANAGED;
	const TextureHandle t = d->createTexture(desc);
	const LockedBox box = d->lockTexture(t, 0, 0, nullptr, 0);
	std::atomic<bool> stop(false);
	std::thread writer([&] {
		uint16_t v = 0;
		while (!stop.load(std::memory_order_relaxed))
			for (uint32_t y = 0; y < 64; ++y)
				std::memcpy(static_cast<uint8_t *>(box.data) + y * box.pitch, &++v, 2);
	});
	for (int i = 0; i < 50; ++i)
		d->uploadLockedForTest(t);
	stop.store(true);
	writer.join();
	d->unlockTexture(t, 0, 0);
	std::printf("planted race: done (a ThreadSanitizer build reports it above)\n");
	return 0;
}

// --- Presenting into a window of the caller's ---------------------------------

/// GLDeviceOptions::window: the device renders into the back buffer and
/// present() shows it in the window (a blit, flipped, and a swap); read back
/// from the window's framebuffer, the image is the back buffer's.
void testPresentToWindow()
{
	std::printf("-- present() into an SDL window of the caller's\n");
	s_label = "gl";
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
	{
		check(false, std::string("SDL video: ") + SDL_GetError());
		return;
	}
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_Window *window = SDL_CreateWindow("render_backend_gl", 32, 32, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
	check(window != nullptr, "an SDL_WINDOW_OPENGL window");
	if (window)
	{
		GLDeviceOptions o = glOptions(GL_CLIP_CONTROL);
		o.window = window;
		std::string why;
		std::unique_ptr<GLDevice> d = createGLDevice(32, 32, nullptr, DEFAULT_MEMORY_BUDGET, o, &why);
		check(d != nullptr, "a device on it: " + why);
		if (d)
		{
			d->setRenderState(RS_LIGHTING, 0);
			d->clear(CLEAR_TARGET, 0xff000080, 1.0f, 0, nullptr, 0);
			diffuseOnly(*d);
			quadTL(*d, -0.5f, -0.5f, 31.5f, 7.5f, 0.5f, 0xffff0000);	// the top rows red
			for (int frame = 0; frame < 3; ++frame)
				d->present();
			// (Before the test's own GL calls below, which the device's debug
			// output would count.)
			check(d->presentedFrames() == 3 && d->stats().glErrors == 0 && d->stats().debugMessages == 0, "three frames presented, no GL error");
			// The window's framebuffer: its row 0 is the bottom one.
			typedef void (*ReadPixels)(int, int, int, int, unsigned, unsigned, void *);
			typedef void (*BindFramebuffer)(unsigned, unsigned);
			typedef void (*ReadBuffer)(unsigned);
			auto bind = reinterpret_cast<BindFramebuffer>(SDL_GL_GetProcAddress("glBindFramebuffer"));
			auto readBuffer = reinterpret_cast<ReadBuffer>(SDL_GL_GetProcAddress("glReadBuffer"));
			auto readPixels = reinterpret_cast<ReadPixels>(SDL_GL_GetProcAddress("glReadPixels"));
			uint8_t top[4] = {}, bottom[4] = {};
			if (bind && readBuffer && readPixels)
			{
				bind(0x8CA8 /* GL_READ_FRAMEBUFFER */, 0);
				readBuffer(0x0404 /* GL_FRONT */);
				readPixels(4, 31, 1, 1, 0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, top);
				readPixels(4, 0, 1, 1, 0x1908, 0x1401, bottom);
			}
			std::printf("     window: top %02x%02x%02x, bottom %02x%02x%02x\n", top[0], top[1], top[2], bottom[0], bottom[1], bottom[2]);
			check(top[0] == 0xff && top[2] == 0 && bottom[0] == 0 && bottom[2] == 0x80, "the window shows the back buffer, top row up");
		}
		d.reset();
		SDL_DestroyWindow(window);
	}
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
	s_label.clear();
}

// --- main ------------------------------------------------------------------------

/// SDL's offscreen driver and Mesa's llvmpipe through EGL, unless the caller
/// set them (or --any-driver): the tolerances were measured on llvmpipe.
void softwareContext()
{
	if (macosTestWindows(false))
		return;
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
	bool anyDriver = false, threadsOnly = false, planted = false;
	int seeds = 12, calls = 1500, first = 1, imageSeeds = 24;
	for (int i = 1; i < argc; ++i)
		if (std::strcmp(argv[i], "--any-driver") == 0)
			anyDriver = true;
		else if (std::strcmp(argv[i], "--threads") == 0)
			threadsOnly = true;
		else if (std::strcmp(argv[i], "--release-devices") == 0)
			s_releaseDevices = true;
		else if (std::strcmp(argv[i], "--planted-race") == 0)
			planted = true;
		else if (std::strcmp(argv[i], "--seeds") == 0 && i + 1 < argc)
			seeds = std::atoi(argv[++i]);
		else if (std::strcmp(argv[i], "--first") == 0 && i + 1 < argc)
			first = std::atoi(argv[++i]);
		else if (std::strcmp(argv[i], "--calls") == 0 && i + 1 < argc)
			calls = std::atoi(argv[++i]);
		else if (std::strcmp(argv[i], "--image-seeds") == 0 && i + 1 < argc)
			imageSeeds = std::atoi(argv[++i]);
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			s_out = argv[++i];
	if (!anyDriver)
		softwareContext();
	// SDL's video subsystem and GL library held for the whole run: SDL loads
	// and unloads EGL with its first and last GL window, and through the
	// offscreen driver each load enumerates and initializes an EGL device
	// again, which Mesa 26.2.5 with SDL 3.4.18 refused after 188 cycles here
	// (RenderBackend/GL.h). This test creates several hundred devices.
	const bool sdl = SDL_InitSubSystem(SDL_INIT_VIDEO) && SDL_GL_LoadLibrary(nullptr);
	std::string why;
	std::unique_ptr<GLDevice> probe = createGLDevice(16, 16, nullptr, DEFAULT_MEMORY_BUDGET, glOptions(GL_CLIP_CONTROL, DxtUpload::Auto), &why);
	if (!probe)
	{
		std::printf("SKIP: no OpenGL 3.3 core context: %s (SDL_VIDEO_DRIVER=%s%s%s)\n", why.c_str(),
			getenv("SDL_VIDEO_DRIVER") ? getenv("SDL_VIDEO_DRIVER") : "(default)", sdl ? "" : "; SDL: ", sdl ? "" : SDL_GetError());
		return 77;
	}
	std::printf("GL: %s, %s; clip control (0..1 depth) %s, DXT through S3TC by default %s\n", probe->renderer().c_str(), probe->version().c_str(),
		probe->usesClipControl() ? "yes" : "no", probe->usesNativeDxt() ? "yes" : "no");
	s_appleGpu = isAppleOpenGL(probe->renderer());
	if (!anyDriver && !s_appleGpu && probe->renderer().find("llvmpipe") == std::string::npos)
		std::printf("note: not llvmpipe; the tolerances were measured there\n");
	s_glKinds.push_back(probe->usesClipControl() ? GL_CLIP_CONTROL : GL_PLAIN);
	if (probe->usesClipControl())
		s_glKinds.push_back(GL_PLAIN);
	probe.reset();
	if (planted)
		return plantedRace();
	if (threadsOnly)
	{
		for (Kind k : s_glKinds)
			testLockAcrossThreads(k);
		std::printf("%s (%d checks, %d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_checks, s_failures);
		return s_failures == 0 ? 0 : 1;
	}

	testProgramLogs();
	testDestAlphaPatch();
	testPatchBounds();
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
	runScene("every texture operation and argument modifier, TEMP", sceneAllOperations, { 1, 8, 0, "GPU single-precision arithmetic: a quantization step" });
	runScene("directional, point and spot lights, specular, material sources", sceneLights,
		{ 1, 800, 0, "per-vertex lighting in GLSL (pow, the half vector) and Gouraud interpolation: a quantization step" });
	runScene("EXP and EXP2 fog, vertex and table; range fog", sceneFogModes, kExact);
	runScene("cube maps from generated coordinates, volume textures", sceneCubeAndVolume, kExact);
	runScene("mipmapped cube and volume maps minified, trilinear", sceneMinifiedCubeVolume,
		{ 2, 700, 0, "trilinear: llvmpipe's fixed-point filter and level weights (the level of detail the program's, as for 2D)" });
	runScene("anisotropic minification (GL: the driver's footprint)", sceneAnisotropic,
		{ 160, 1000, 0, "by design: GL takes the driver's anisotropic footprint (textureGrad, analytic gradients), "
			"the software device filters ANISOTROPIC as LINEAR; llvmpipe's measured" });
	runScene("anisotropic minification on the mip ladder: bias, MAXMIPLEVEL, SetLOD, magnified pixels", sceneAnisotropicLadder, kExact);
	runScene("address modes and the border colour", sceneAddressing, { 1, 60, 0, "llvmpipe's fixed-point bilinear weights: a quantization step" });
	runScene("trilinear filtering, LOD bias, MAXMIPLEVEL, SetLOD", sceneMipFiltering, { 2, 450, 0, "trilinear: llvmpipe's fixed-point filter and level weights" });
	runScene("NORMALIZENORMALS lit and unlit, specular power 0", sceneNormalizeAndPower, kExact);
	runScene("MAXMIPLEVEL and SetLOD: a clamp, per stage; 2D, cube and volume maps", sceneMipClamp, kExact);
	runScene("MAXMIPLEVEL and SetLOD with the magnification and minification kernels apart", sceneMipKernels,
		{ 1, 400, 0, "llvmpipe's fixed-point bilinear weights: a quantization step" });
	runScene("32-bit render targets: drawn, read, locked, copied, sampled", sceneRenderTargets32,
		{ 1, 200, 0, "8-bit blending (llvmpipe) against the software device's float blend" });
	// 16-bit targets: one step of each channel's own precision (a 5-bit step
	// is 8 or 9 in 8 bits, 6-bit 4 or 5, 4-bit 17): llvmpipe packs 8-bit
	// results by truncation, GL and the software device round; sampled as
	// n / 31, not bit-replicated.
	Tolerance t565 = { 9, 100, 0, "one step of each channel's precision (R5 9, G6 5, B5 9); llvmpipe truncates when packing" };
	t565.channels[0] = 9, t565.channels[1] = 5, t565.channels[2] = 9, t565.channels[3] = 0;
	Tolerance t1555 = { 9, 100, 0, "one step of each channel's precision (5 bits: 9; the 1-bit alpha exact); llvmpipe truncates when packing" };
	t1555.channels[0] = t1555.channels[1] = t1555.channels[2] = 9, t1555.channels[3] = 0;
	Tolerance t4444 = { 17, 40, 0, "one step of each channel's precision (4 bits: 17); llvmpipe truncates when packing" };
	t4444.channels[0] = t4444.channels[1] = t4444.channels[2] = t4444.channels[3] = 17;
	runScene("R5G6B5 render targets: drawn, read, locked, copied, sampled", sceneRenderTarget565, t565);
	if (s_appleGpu)
	{
		runScene("X1R5G5B5 render targets: drawn, read, locked, copied, sampled", sceneRenderTargetX1555, t1555);
		runScene("A1R5G5B5 render targets: drawn, read, locked, copied, sampled", sceneRenderTargetA1555, t1555);
	}
	else
		runScene("X1R5G5B5, A1R5G5B5 render targets: drawn, read, locked, copied, sampled", sceneRenderTarget1555, t1555);
	runScene("A4R4G4B4, X4R4G4B4 render targets: drawn, read, locked, copied, sampled", sceneRenderTarget4444, t4444);
	runScene("bump environment mapping", sceneBump, kExact);
	runScene("stencil operations, compare functions, blending, write masks, ZBIAS", sceneRasterState, { 1, 180, 0, "blending in 8 bits (llvmpipe) against the software device's float blend" });
	runScene("index and vertex buffers, DISCARD and NOOVERWRITE, nested locks", sceneBuffers, { 1, 40, 0, "Gouraud interpolation in single precision" });
	runScene("every texture format", sceneFormats, kExact);
	runScene("state edges: depth range, stencil operations and masks, world clip planes, border colour, alpha rounding, ZBIAS, scissor, depth clamp",
		sceneStateEdges, kExact);
	runScene("stages where CURRENT's alpha is not the diffuse alpha", sceneCurrentAlpha, kExact);
	runScene("a turned view (lighting, camera-space position), perspective-correct pretransformed coordinates", sceneTurnedView,
		{ 1, 120, 0, "per-vertex lighting and bilinear weights: a quantization step" });
	runScene("locks: a DISCARD region of a target, draws with an index buffer locked", sceneLocks, kExact);
	for (Kind k : s_glKinds)
		testGLOnly(k);
	runScene("the composite scene", sceneComposite,
		{ 2, 700, 48, "Gouraud, blending and trilinear rounding (one pixel by 2); the ring's identified texel-boundary ties" });
	testTieRestriction();
	testRecorderStreams();
	testLockstep(first, seeds, calls);
	testImageFuzz(first, imageSeeds);
	for (Kind k : s_glKinds)
		testTransfers(k);
	for (Kind k : s_glKinds)
		testProgramNames(k);
	for (Kind k : s_glKinds)
		testContextLoss(k);
	for (Kind k : s_glKinds)
		testLockAcrossThreads(k);
	testPresentToWindow();

	std::printf("-- image differences against the software device\n");
	for (const SceneStats &s : s_sceneStats)
		for (size_t i = 0; i < s_glKinds.size(); ++i)
			std::printf("     %-48s %-10s %5u of %5u pixels differ, max %3u, %3u beyond %u (tolerance %u pixels, %u ties: %s)\n", s.name.c_str(),
				kindName(s_glKinds[i]), s.worst[i].pixels, s.worst[i].total, s.worst[i].maxChannel, s.worst[i].over, s.tol.maxChannel,
				s.tol.maxPixels, s.tol.ties, s.tol.why);
	std::printf("%s (%d checks, %d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_checks, s_failures);
	return s_failures == 0 ? 0 : 1;
}
