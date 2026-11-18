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

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace rb;

// Allocation failure injection (--hostile alloc-failure): the test's own
// operator new, which throws std::bad_alloc for the allocation numbered
// s_failAt after arming (counted in s_allocs) and is plain malloc otherwise.
// Works under ASan, where an address-space limit cannot be used.
namespace
{
long s_failAt = -1;
long s_allocs = 0;
bool s_injected = false;
}

void *operator new(std::size_t n)
{
	if (s_failAt >= 0 && s_allocs++ == s_failAt)
	{
		s_injected = true;
		throw std::bad_alloc();
	}
	if (void *p = std::malloc(n ? n : 1))
		return p;
	throw std::bad_alloc();
}
void *operator new[](std::size_t n) { return operator new(n); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }

namespace
{

int s_failures = 0, s_checks = 0, s_skipped = 0;

void check(bool ok, const char *what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	++s_checks;
	if (!ok)
		++s_failures;
}

/// A check this build cannot make (counted, so that every build reports the
/// same number of checks).
void skip(const char *what, const char *why)
{
	std::printf("skip %s (%s)\n", what, why);
	++s_checks;
	++s_skipped;
}

uint32_t bitsOf(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }

struct TLVertex { float x, y, z, rhw; uint32_t diffuse; };
const uint32_t kTL = FVF_XYZRHW | FVF_DIFFUSE;
struct TLTVertex { float x, y, z, rhw; uint32_t diffuse; float u, v; };
const uint32_t kTLT = FVF_XYZRHW | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT);
struct LVertex { float x, y, z, nx, ny, nz; float u, v; };
const uint32_t kL = FVF_XYZ | FVF_NORMAL | (1u << FVF_TEXCOUNT_SHIFT);
struct CVertex { float x, y, z; uint32_t diffuse; };
const uint32_t kC = FVF_XYZ | FVF_DIFFUSE;
/// A vertex declaration: stream 0, a FLOAT3 position in v0, D3DVSD_END.
const uint32_t kVsDecl[] = { 0x20000000, 0x40020000, 0xffffffff };

struct Image
{
	uint32_t w = 0, h = 0;
	std::vector<uint8_t> rgba;
	uint32_t at(uint32_t x, uint32_t y) const	// 0xAARRGGBB
	{
		const uint8_t *p = &rgba[(size_t(y) * w + x) * 4];
		return (uint32_t(p[3]) << 24) | (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2];
	}
};

Image read(Device &d)
{
	Image img;
	const TextureDesc desc = d.textureDesc(d.renderTarget());
	img.w = desc.width;
	img.h = desc.height;
	img.rgba.resize(size_t(img.w) * img.h * 4);
	if (!d.readPixels(d.renderTarget(), img.rgba.data(), img.w, img.h))
		check(false, "the render target reads back");
	return img;
}

void quadTL(Device &d, float x0, float y0, float x1, float y1, float z, uint32_t color)
{
	const TLVertex v[4] = { { x0, y0, z, 1, color }, { x1, y0, z, 1, color }, { x0, y1, z, 1, color }, { x1, y1, z, 1, color } };
	d.setFvf(kTL);
	d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, v, sizeof(TLVertex));
}

void quadTLT(Device &d, float x0, float y0, float x1, float y1, uint32_t color, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1)
{
	const TLTVertex v[4] = { { x0, y0, 0.5f, 1, color, u0, v0 }, { x1, y0, 0.5f, 1, color, u1, v0 },
		{ x0, y1, 0.5f, 1, color, u0, v1 }, { x1, y1, 0.5f, 1, color, u1, v1 } };
	d.setFvf(kTLT);
	d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, v, sizeof(TLTVertex));
}

TextureHandle makeTexture(Device &d, uint32_t w, uint32_t h, const std::vector<uint32_t> &argb, uint32_t levels = 1)
{
	TextureDesc desc = {};
	desc.type = TextureType::Texture2D;
	desc.width = w;
	desc.height = h;
	desc.depth = 1;
	desc.levels = levels;
	desc.format = FMT_A8R8G8B8;
	desc.pool = POOL_MANAGED;
	const TextureHandle t = d.createTexture(desc);
	const LockedBox box = d.lockTexture(t, 0, 0, nullptr, 0);
	for (uint32_t y = 0; y < h; ++y)
		std::memcpy(static_cast<uint8_t *>(box.data) + y * box.pitch, &argb[size_t(y) * w], w * 4);
	d.unlockTexture(t, 0, 0);
	return t;
}

void fillLevel(Device &d, TextureHandle t, uint32_t level, uint32_t argb)
{
	const Box e = d.levelExtent(t, level);
	const LockedBox box = d.lockTexture(t, level, 0, nullptr, 0);
	for (uint32_t y = 0; y < e.bottom; ++y)
		for (uint32_t x = 0; x < e.right; ++x)
			std::memcpy(static_cast<uint8_t *>(box.data) + y * box.pitch + x * 4, &argb, 4);
	d.unlockTexture(t, level, 0);
}

/// tan(FOVY / 2) for the angles the tests use, as constants (glibc's tanf
/// results): the pinned images must not depend on the C library's tanf.
float tanHalf(float fovY)
{
	if (fovY == 1.0f)
		return 0x1.17b4f6p-1f;	// tanf(0.5f)
	if (fovY == 1.5707963f)
		return 0x1.fffffep-1f;	// tanf(0.78539815f)
	std::printf("FAIL: no tan constant for %a\n", fovY);
	return 1.0f;
}

Matrix4 perspective(float fovY, float aspect, float zn, float zf)
{
	// D3DXMatrixPerspectiveFovLH
	const float ys = 1.0f / tanHalf(fovY), xs = ys / aspect;
	Matrix4 m = {};
	m.m[0][0] = xs;
	m.m[1][1] = ys;
	m.m[2][2] = zf / (zf - zn);
	m.m[2][3] = 1.0f;
	m.m[3][2] = -zn * zf / (zf - zn);
	return m;
}

std::unique_ptr<SoftwareDevice> device(uint32_t w, uint32_t h)
{
	std::unique_ptr<SoftwareDevice> d = createSoftwareDevice(w, h);
	d->setRenderState(RS_LIGHTING, 0);
	d->setRenderState(RS_CULLMODE, CULL_NONE);
	d->clear(CLEAR_TARGET | CLEAR_ZBUFFER | CLEAR_STENCIL, 0xff000000, 1.0f, 0, nullptr, 0);
	return d;
}

/// Stage 0 passes the diffuse color and alpha through, as W3D's untextured
/// shaders set it (what D3D8 samples from an unbound stage is not relied on).
void diffuseOnly(Device &d)
{
	d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG2);
	d.setTextureStageState(0, TSS_COLORARG2, TA_DIFFUSE);
	d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG2);
	d.setTextureStageState(0, TSS_ALPHAARG2, TA_DIFFUSE);
}

uint32_t countPixels(const Image &img, uint32_t argb)
{
	uint32_t n = 0;
	for (uint32_t y = 0; y < img.h; ++y)
		for (uint32_t x = 0; x < img.w; ++x)
			n += img.at(x, y) == argb;
	return n;
}

// --- Cases -------------------------------------------------------------------

void testFillRule()
{
	std::printf("-- coverage and the top-left rule\n");
	auto d = device(8, 8);
	// (0,0) (4,0) (0,4): pixel centers are integer points; the top edge and the
	// left edge own theirs, the hypotenuse (x + y = 4) does not: 4+3+2+1.
	const TLVertex t[3] = { { 0, 0, 0.5f, 1, 0xffffffff }, { 4, 0, 0.5f, 1, 0xffffffff }, { 0, 4, 0.5f, 1, 0xffffffff } };
	d->setFvf(kTL);
	d->drawPrimitiveUP(PT_TRIANGLELIST, 1, t, sizeof(TLVertex));
	Image img = read(*d);
	check(countPixels(img, 0xffffffff) == 10, "right triangle covers exactly the 10 pixels x+y<4");
	check(img.at(0, 0) == 0xffffffff && img.at(3, 0) == 0xffffffff && img.at(0, 3) == 0xffffffff && img.at(1, 2) == 0xffffffff,
		"top and left edges are inclusive");
	check(img.at(4, 0) == 0xff000000 && img.at(2, 2) == 0xff000000 && img.at(0, 4) == 0xff000000, "the hypotenuse is exclusive");

	// A quad split along either diagonal, drawn additively: no pixel twice,
	// none missed, the same pixels both ways (shared edges through pixel
	// centers: the diagonal from (2,2) to (13,13) passes through 12 of them).
	const float qx[4] = { 2.0f, 14.3f, 13.0f, 1.2f }, qy[4] = { 2.0f, 2.6f, 13.0f, 12.7f };
	Image ways[2];
	for (int way = 0; way < 2; ++way)
	{
		auto q = device(16, 16);
		q->setRenderState(RS_ALPHABLENDENABLE, 1);
		q->setRenderState(RS_SRCBLEND, BLEND_ONE);
		q->setRenderState(RS_DESTBLEND, BLEND_ONE);
		q->setFvf(kTL);
		const int order[2][6] = { { 0, 1, 2, 0, 2, 3 }, { 1, 2, 3, 1, 3, 0 } };
		TLVertex v[6];
		for (int i = 0; i < 6; ++i)
			v[i] = TLVertex{ qx[order[way][i]], qy[order[way][i]], 0.5f, 1, 0xff404040 };
		q->drawPrimitiveUP(PT_TRIANGLELIST, 2, v, sizeof(TLVertex));
		ways[way] = read(*q);
	}
	bool single = true, same = true;
	uint32_t covered = 0;
	for (uint32_t y = 0; y < 16; ++y)
		for (uint32_t x = 0; x < 16; ++x)
		{
			const uint32_t a = ways[0].at(x, y), b = ways[1].at(x, y);
			single = single && (a == 0xff000000 || a == 0xff404040) && (b == 0xff000000 || b == 0xff404040);
			same = same && a == b;
			covered += a == 0xff404040;
		}
	check(single, "quad halves: no pixel drawn twice along the shared diagonal");
	check(same, "quad: the same pixels whichever diagonal splits it");
	check(ways[0].at(7, 7) == 0xff404040 && ways[0].at(12, 12) == 0xff404040, "diagonal pixel centers are drawn once");
	std::printf("     quad covers %u pixels\n", covered);

	// A fan of 12 triangles around (8,8) closing on itself: every pixel once.
	auto f = device(16, 16);
	f->setRenderState(RS_ALPHABLENDENABLE, 1);
	f->setRenderState(RS_SRCBLEND, BLEND_ONE);
	f->setRenderState(RS_DESTBLEND, BLEND_ONE);
	std::vector<TLVertex> fan;
	fan.push_back(TLVertex{ 8, 8, 0.5f, 1, 0xff404040 });
	for (int i = 0; i <= 12; ++i)
	{
		const float a = float(i % 12) * 6.2831853f / 12.0f;
		fan.push_back(TLVertex{ 8.0f + 7.0f * std::cos(a), 8.0f + 7.0f * std::sin(a), 0.5f, 1, 0xff404040 });
	}
	f->setFvf(kTL);
	f->drawPrimitiveUP(PT_TRIANGLEFAN, 12, fan.data(), sizeof(TLVertex));
	Image fi = read(*f);
	bool fanSingle = true;
	for (uint32_t i = 0; i < 16 * 16; ++i)
		fanSingle = fanSingle && (fi.at(i % 16, i / 16) == 0xff000000 || fi.at(i % 16, i / 16) == 0xff404040);
	check(fanSingle && fi.at(8, 8) == 0xff404040, "fan of 12: the center and every spoke drawn exactly once");
}

void testInterpolation()
{
	std::printf("-- Gouraud and flat shading\n");
	auto d = device(16, 16);
	const TLVertex t[3] = { { 0, 0, 0.5f, 1, 0xffff0000 }, { 15, 0, 0.5f, 1, 0xff00ff00 }, { 0, 15, 0.5f, 1, 0xff0000ff } };
	d->setFvf(kTL);
	d->drawPrimitiveUP(PT_TRIANGLELIST, 1, t, sizeof(TLVertex));
	Image img = read(*d);
	check(img.at(0, 0) == 0xffff0000, "a pixel center on a vertex has the vertex color");
	// (5,5): barycentrics 1/3 each -> 255/3 = 85 per channel.
	check(img.at(5, 5) == 0xff555555, "the centroid is the average of the three colors");
	d->setRenderState(RS_SHADEMODE, SHADE_FLAT);
	d->clear(CLEAR_TARGET, 0xff000000, 1, 0, nullptr, 0);
	d->drawPrimitiveUP(PT_TRIANGLELIST, 1, t, sizeof(TLVertex));
	img = read(*d);
	check(img.at(5, 5) == 0xffff0000 && img.at(10, 2) == 0xffff0000, "flat shading takes the first vertex");

	// Which vertex a strip's and a fan's triangles take their flat colour
	// from (D3D8: a strip triangle i's first vertex, i, also for the odd
	// triangles, whose first two vertices swap to keep the winding; a fan
	// triangle i's second vertex, i + 1). Strip: four triangles over two
	// 8x8 squares, T0 = (0,0) (0,8) (8,0) holds pixel (1,1), T1 = (8,0)
	// (0,8) (8,8) pixel (6,6), T2 = (8,0) (8,8) (16,0) pixel (9,1), T3 =
	// (16,0) (8,8) (16,8) pixel (14,6). Fan from (0,0) over the right and
	// bottom edges: T0 to (16,0) (16,8) holds pixel (14,2), T1 to (16,8)
	// (16,16) pixel (14,10), T2 to (16,16) (8,16) pixel (9,14), T3 to (8,16)
	// (0,16) pixel (2,12). Every vertex has its own colour. (The depth
	// buffer is cleared too: the triangles above left z = 0.5 there.)
	const uint32_t colors[6] = { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff, 0xffffff00, 0xff00ffff };
	const float strip[6][2] = { { 0, 0 }, { 0, 8 }, { 8, 0 }, { 8, 8 }, { 16, 0 }, { 16, 8 } };
	const float fan[6][2] = { { 0, 0 }, { 16, 0 }, { 16, 8 }, { 16, 16 }, { 8, 16 }, { 0, 16 } };
	TLVertex sv[6], fv[6];
	for (int i = 0; i < 6; ++i)
	{
		sv[i] = TLVertex{ strip[i][0], strip[i][1], 0.5f, 1, colors[i] };
		fv[i] = TLVertex{ fan[i][0], fan[i][1], 0.5f, 1, colors[i] };
	}
	d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
	d->drawPrimitiveUP(PT_TRIANGLESTRIP, 4, sv, sizeof(TLVertex));
	img = read(*d);
	check(img.at(1, 1) == colors[0] && img.at(6, 6) == colors[1] && img.at(9, 1) == colors[2] && img.at(14, 6) == colors[3]
		&& countPixels(img, 0xff000000) == 16 * 8,
		"a flat strip: triangle i (even or odd) takes vertex i's colour; the four cover the 16x8 rectangle");
	uint32_t covered[2];
	for (int cw = 0; cw < 2; ++cw)
	{
		d->setRenderState(RS_CULLMODE, cw ? CULL_CW : CULL_CCW);
		d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
		d->drawPrimitiveUP(PT_TRIANGLESTRIP, 4, sv, sizeof(TLVertex));
		covered[cw] = 256 - countPixels(read(*d), 0xff000000);
	}
	d->setRenderState(RS_CULLMODE, CULL_NONE);
	check((covered[0] == 0 && covered[1] == 128) || (covered[0] == 128 && covered[1] == 0),
		"the strip's odd triangles keep its winding: one cull mode removes all four, the other none");
	d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
	d->drawPrimitiveUP(PT_TRIANGLEFAN, 4, fv, sizeof(TLVertex));
	img = read(*d);
	check(img.at(14, 2) == colors[1] && img.at(14, 10) == colors[2] && img.at(9, 14) == colors[3] && img.at(2, 12) == colors[4]
		&& countPixels(img, 0xff000000) == 0, "a flat fan: triangle i takes vertex i + 1's colour; the four cover the 16x16 target");
	d->setRenderState(RS_SHADEMODE, SHADE_GOURAUD);
}

void testTexturing()
{
	std::printf("-- point sampling and MODULATE\n");
	auto d = device(4, 4);
	const TextureHandle t = makeTexture(*d, 2, 2, { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff });
	d->setTexture(0, t);
	// D3D9 texel mapping: pixel x samples u = (x + 0.5) / 4 when the quad spans
	// -0.5 .. 3.5.
	quadTLT(*d, -0.5f, -0.5f, 3.5f, 3.5f, 0xffffffff);
	Image img = read(*d);
	check(img.at(0, 0) == 0xffff0000 && img.at(1, 1) == 0xffff0000 && img.at(2, 0) == 0xff00ff00 && img.at(0, 3) == 0xff0000ff
		&& img.at(3, 3) == 0xffffffff, "2x2 texture magnified to 2x2 blocks");
	quadTLT(*d, -0.5f, -0.5f, 3.5f, 3.5f, 0xff808080);
	img = read(*d);
	check(img.at(0, 0) == 0xff800000 && img.at(3, 3) == 0xff808080, "MODULATE by 0x80 diffuse halves the texel");

	std::printf("-- bilinear filtering\n");
	auto b = device(4, 1);
	const TextureHandle bw = makeTexture(*b, 2, 1, { 0xff000000, 0xffffffff });
	b->setTexture(0, bw);
	b->setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
	b->setTextureStageState(0, TSS_ADDRESSU, TADDRESS_CLAMP);
	quadTLT(*b, -0.5f, -0.5f, 3.5f, 0.5f, 0xffffffff);
	img = read(*b);
	// u = 0.125, 0.375, 0.625, 0.875 -> texel space 0.25 .. 1.75 - 0.5:
	// clamp, 0.25, 0.75, clamp -> 0, 64, 191, 255.
	check(img.at(0, 0) == 0xff000000 && img.at(1, 0) == 0xff404040 && img.at(2, 0) == 0xffbfbfbf && img.at(3, 0) == 0xffffffff,
		"linear filter weights at texel centers, clamped edges");

	std::printf("-- DXT1 blocks\n");
	auto x = device(4, 4);
	TextureDesc desc = {};
	desc.type = TextureType::Texture2D;
	desc.width = desc.height = 4;
	desc.depth = 1;
	desc.levels = 1;
	desc.format = FMT_DXT1;
	const TextureHandle dxt = x->createTexture(desc);
	LockedBox box = x->lockTexture(dxt, 0, 0, nullptr, 0);
	// color0 0xf800 (red) > color1 0x001f (blue): four colors; row 0 indices
	// 0 1 2 3, rows 1-3 index 0.
	const uint8_t block[8] = { 0x00, 0xf8, 0x1f, 0x00, 0xe4, 0x00, 0x00, 0x00 };
	std::memcpy(box.data, block, 8);
	x->unlockTexture(dxt, 0, 0);
	x->setTexture(0, dxt);
	x->setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	quadTLT(*x, -0.5f, -0.5f, 3.5f, 3.5f, 0xffffffff);
	img = read(*x);
	check(img.at(0, 0) == 0xffff0000 && img.at(1, 0) == 0xff0000ff && img.at(2, 0) == 0xffaa0055 && img.at(3, 0) == 0xff5500aa
		&& img.at(0, 3) == 0xffff0000, "four-color block: endpoints and the 1/3, 2/3 colors");
	// color0 <= color1: three colors and transparent black.
	box = x->lockTexture(dxt, 0, 0, nullptr, 0);
	const uint8_t block3[8] = { 0x1f, 0x00, 0x00, 0xf8, 0xe4, 0x00, 0x00, 0x00 };
	std::memcpy(box.data, block3, 8);
	x->unlockTexture(dxt, 0, 0);
	quadTLT(*x, -0.5f, -0.5f, 3.5f, 3.5f, 0xffffffff);
	img = read(*x);
	check(img.at(2, 0) == 0xff7f007f && img.at(3, 0) == 0x00000000, "three-color block: the midpoint and transparent black");

	// The DX8 SDK's palette rounds: (2 c0 + c1 + 1) / 3 and (c0 + 2 c1 + 1) / 3,
	// on the endpoints widened to 8 bits. White (0xffff) and (0, 4, 8)
	// (0x0021): color 2 is (170, 171, 173), color 3 (85, 88, 90); truncation
	// would give blue 172 and green 87.
	box = x->lockTexture(dxt, 0, 0, nullptr, 0);
	const uint8_t round4[8] = { 0xff, 0xff, 0x21, 0x00, 0xe4, 0x00, 0x00, 0x00 };
	std::memcpy(box.data, round4, 8);
	x->unlockTexture(dxt, 0, 0);
	quadTLT(*x, -0.5f, -0.5f, 3.5f, 3.5f, 0xffffffff);
	img = read(*x);
	check(img.at(2, 0) == 0xffaaabad && img.at(3, 0) == 0xff55585a, "four-color block: 1/3 and 2/3 colors rounded as the SDK, not truncated");

	std::printf("-- DXT5 alpha\n");
	desc.format = FMT_DXT5;
	const TextureHandle dxt5 = x->createTexture(desc);
	x->setTexture(0, dxt5);
	x->setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	x->setTextureStageState(0, TSS_ALPHAARG1, TA_TEXTURE);
	// Alpha indices 0-7 on texels 0-7 (rows 0 and 1), white color.
	auto dxt5Block = [&](uint8_t a0, uint8_t a1) {
		const uint8_t b[16] = { a0, a1, 0x88, 0xc6, 0xfa, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0 };
		LockedBox lb = x->lockTexture(dxt5, 0, 0, nullptr, 0);
		std::memcpy(lb.data, b, 16);
		x->unlockTexture(dxt5, 0, 0);
		quadTLT(*x, -0.5f, -0.5f, 3.5f, 3.5f, 0xffffffff);
		const Image a = read(*x);
		std::vector<uint32_t> alpha(8);
		for (uint32_t i = 0; i < 8; ++i)
			alpha[i] = a.at(i & 3, i >> 2) >> 24;
		return alpha;
	};
	// a0 > a1: (6 a0 + a1 + 3) / 7 ... (a0 + 6 a1 + 3) / 7; truncation gives 214, 108, 73.
	check(dxt5Block(250, 3) == std::vector<uint32_t>{ 250, 3, 215, 179, 144, 109, 74, 38 }, "DXT5 eight-alpha block rounded as the SDK");
	// a0 <= a1: (4 a0 + a1 + 2) / 5 ... (a0 + 4 a1 + 2) / 5, then 0 and 255; truncation gives 51, 102.
	check(dxt5Block(1, 255) == std::vector<uint32_t>{ 1, 255, 52, 103, 153, 204, 0, 255 }, "DXT5 six-alpha block rounded as the SDK, then 0 and 255");
}

void testCombiner()
{
	std::printf("-- texture stages\n");
	auto d = device(2, 2);
	const TextureHandle t = makeTexture(*d, 1, 1, { 0x80402010 });
	d->setTexture(0, t);
	d->setRenderState(RS_TEXTUREFACTOR, 0x20101010);
	// Stage 0: texture + tfactor (ADD); stage 1: current * 2 (MODULATE2X with diffuse 0x80).
	d->setTextureStageState(0, TSS_COLOROP, TOP_ADD);
	d->setTextureStageState(0, TSS_COLORARG1, TA_TEXTURE);
	d->setTextureStageState(0, TSS_COLORARG2, TA_TFACTOR);
	d->setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	d->setTextureStageState(0, TSS_ALPHAARG1, TA_TEXTURE);
	d->setTextureStageState(1, TSS_COLOROP, TOP_MODULATE2X);
	d->setTextureStageState(1, TSS_COLORARG1, TA_CURRENT);
	d->setTextureStageState(1, TSS_COLORARG2, TA_DIFFUSE);
	d->setTextureStageState(1, TSS_ALPHAOP, TOP_SELECTARG1);
	d->setTextureStageState(1, TSS_ALPHAARG1, TA_CURRENT | TA_COMPLEMENT);
	quadTLT(*d, -0.5f, -0.5f, 1.5f, 1.5f, 0xff808080);
	Image img = read(*d);
	// R: (0x40+0x10)/255 * 2 * 128/255 = 0x50 * 1.00392 -> 80.3 -> 80 = 0x50
	// alpha: 1 - 0x80/255 = 127/255 -> 0x7f
	check(img.at(0, 0) == 0x7f503020, "ADD then MODULATE2X, complemented alpha");

	auto e = device(2, 2);
	const TextureHandle n = makeTexture(*e, 1, 1, { 0xff80ff80 });	// a normal (0, 1, 0) in [0,1] encoding
	e->setTexture(0, n);
	e->setRenderState(RS_TEXTUREFACTOR, 0xff80ff80);
	e->setTextureStageState(0, TSS_COLOROP, TOP_DOTPRODUCT3);
	e->setTextureStageState(0, TSS_COLORARG1, TA_TEXTURE);
	e->setTextureStageState(0, TSS_COLORARG2, TA_TFACTOR);
	quadTLT(*e, -0.5f, -0.5f, 1.5f, 1.5f, 0xffffffff);
	img = read(*e);
	check(img.at(1, 1) == 0xffffffff, "DOTPRODUCT3 of equal unit normals saturates to white, alpha included");

	auto l = device(2, 2);
	const TextureHandle lt = makeTexture(*l, 1, 1, { 0x40ffffff });
	l->setTexture(0, lt);
	l->setRenderState(RS_TEXTUREFACTOR, 0xff000000);
	l->setTextureStageState(0, TSS_COLOROP, TOP_BLENDTEXTUREALPHA);
	l->setTextureStageState(0, TSS_COLORARG1, TA_TEXTURE);
	l->setTextureStageState(0, TSS_COLORARG2, TA_TFACTOR);
	quadTLT(*l, -0.5f, -0.5f, 1.5f, 1.5f, 0xffffffff);
	img = read(*l);
	check(img.at(0, 1) == 0x40404040, "BLENDTEXTUREALPHA: texel * 0x40 + black * (1 - 0x40)");
}

void testBlendAlphaDepthStencil()
{
	std::printf("-- blending, alpha test, depth, stencil\n");
	auto d = device(4, 4);
	d->clear(CLEAR_TARGET, 0xff0000ff, 1, 0, nullptr, 0);
	diffuseOnly(*d);
	d->setRenderState(RS_ALPHABLENDENABLE, 1);
	d->setRenderState(RS_SRCBLEND, BLEND_SRCALPHA);
	d->setRenderState(RS_DESTBLEND, BLEND_INVSRCALPHA);
	quadTL(*d, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0x80ff0000);
	Image img = read(*d);
	// a = 128/255: r = a -> 128, b = 1 - a -> 127, alpha = a*a + (1 - a) -> 191
	check(img.at(2, 2) == 0xbf80007f, "SRCALPHA / INVSRCALPHA over blue");
	// BOTHSRCALPHA as the source factor sets both factors: DESTBLEND is ignored.
	auto both = device(4, 4);
	both->clear(CLEAR_TARGET, 0xff0000ff, 1, 0, nullptr, 0);
	diffuseOnly(*both);
	both->setRenderState(RS_ALPHABLENDENABLE, 1);
	both->setRenderState(RS_SRCBLEND, BLEND_BOTHSRCALPHA);
	both->setRenderState(RS_DESTBLEND, BLEND_ZERO);
	quadTL(*both, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0x80ff0000);
	img = read(*both);
	check(img.at(2, 2) == 0xbf80007f, "SRCBLEND BOTHSRCALPHA overrides DESTBLEND ZERO: SRCALPHA / INVSRCALPHA");
	both->clear(CLEAR_TARGET, 0xff0000ff, 1, 0, nullptr, 0);
	both->setRenderState(RS_SRCBLEND, BLEND_BOTHINVSRCALPHA);
	both->setRenderState(RS_DESTBLEND, BLEND_ONE);
	quadTL(*both, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0x80ff0000);
	img = read(*both);
	// a = 128/255: red * (1 - a) = 127, blue * a = 128; alpha a * (1 - a) + 1 * a = 0.752 -> 192
	check(img.at(2, 2) == 0xc07f0080, "SRCBLEND BOTHINVSRCALPHA overrides DESTBLEND ONE: INVSRCALPHA / SRCALPHA");

	auto a = device(4, 4);
	diffuseOnly(*a);
	a->setRenderState(RS_ALPHATESTENABLE, 1);
	a->setRenderState(RS_ALPHAREF, 0x80);
	a->setRenderState(RS_ALPHAFUNC, CMP_GREATEREQUAL);
	quadTL(*a, -0.5f, -0.5f, 1.5f, 3.5f, 0.5f, 0x7fffffff);
	quadTL(*a, 1.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0x80ffffff);
	img = read(*a);
	check(img.at(0, 0) == 0xff000000 && img.at(3, 0) == 0x80ffffff, "alpha test GREATEREQUAL 0x80: 0x7f rejected, 0x80 kept");

	for (int order = 0; order < 2; ++order)
	{
		auto z = device(4, 4);
		if (order == 0)
		{
			quadTL(*z, -0.5f, -0.5f, 3.5f, 3.5f, 0.2f, 0xffff0000);
			quadTL(*z, -0.5f, -0.5f, 3.5f, 3.5f, 0.8f, 0xff00ff00);
		}
		else
		{
			quadTL(*z, -0.5f, -0.5f, 3.5f, 3.5f, 0.8f, 0xff00ff00);
			quadTL(*z, -0.5f, -0.5f, 3.5f, 3.5f, 0.2f, 0xffff0000);
		}
		img = read(*z);
		check(img.at(1, 1) == 0xffff0000, order == 0 ? "depth: near then far keeps near" : "depth: far then near keeps near");
	}
	auto zw = device(4, 4);
	zw->setRenderState(RS_ZWRITEENABLE, 0);
	quadTL(*zw, -0.5f, -0.5f, 3.5f, 3.5f, 0.2f, 0xffff0000);
	quadTL(*zw, -0.5f, -0.5f, 3.5f, 3.5f, 0.8f, 0xff00ff00);
	img = read(*zw);
	check(img.at(1, 1) == 0xff00ff00, "depth writes off: the far quad passes");

	auto s = device(8, 8);
	s->setRenderState(RS_STENCILENABLE, 1);
	s->setRenderState(RS_STENCILPASS, STENCILOP_INCR);
	s->setRenderState(RS_COLORWRITEENABLE, 0);
	quadTL(*s, 1.5f, 1.5f, 5.5f, 5.5f, 0.5f, 0xffffffff);	// marks pixels 2..5
	quadTL(*s, 3.5f, 3.5f, 7.5f, 7.5f, 0.5f, 0xffffffff);	// pixels 4..7: 4..5 reach 2
	s->setRenderState(RS_COLORWRITEENABLE, 0xf);
	s->setRenderState(RS_STENCILPASS, STENCILOP_KEEP);
	s->setRenderState(RS_STENCILFUNC, CMP_EQUAL);
	s->setRenderState(RS_STENCILREF, 2);
	s->setRenderState(RS_ZENABLE, 0);
	quadTL(*s, -0.5f, -0.5f, 7.5f, 7.5f, 0.5f, 0xffffff00);
	img = read(*s);
	check(countPixels(img, 0xffffff00) == 4 && img.at(4, 4) == 0xffffff00 && img.at(5, 5) == 0xffffff00,
		"stencil INCR twice, then EQUAL 2: only the 2x2 overlap");
	check(img.at(2, 2) == 0xff000000, "color writes masked while marking");
}

void testCullAndClip()
{
	std::printf("-- culling and clipping\n");
	auto d = createSoftwareDevice(8, 8);
	d->setRenderState(RS_LIGHTING, 0);
	d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
	const TLVertex cw[3] = { { 0, 0, 0.5f, 1, 0xffffffff }, { 6, 0, 0.5f, 1, 0xffffffff }, { 0, 6, 0.5f, 1, 0xffffffff } };
	const TLVertex ccw[3] = { cw[0], cw[2], cw[1] };
	d->setFvf(kTL);
	d->drawPrimitiveUP(PT_TRIANGLELIST, 1, ccw, sizeof(TLVertex));
	check(d->stats().trianglesCulled == 1 && d->stats().pixelsWritten == 0, "default CULL_CCW culls a counterclockwise triangle");
	d->drawPrimitiveUP(PT_TRIANGLELIST, 1, cw, sizeof(TLVertex));
	check(d->stats().pixelsWritten > 0, "and draws the clockwise one");
	d->setRenderState(RS_CULLMODE, CULL_CW);
	d->resetStats();
	d->drawPrimitiveUP(PT_TRIANGLELIST, 1, cw, sizeof(TLVertex));
	check(d->stats().trianglesCulled == 1, "CULL_CW culls the clockwise one");

	// Perspective: a triangle crossing the near plane, one behind the camera.
	auto p = device(32, 32);
	p->setTransform(TS_PROJECTION, perspective(1.5707963f, 1.0f, 1.0f, 100.0f));
	const CVertex crossing[3] = { { -2, -1, 0.5f, 0xffffffff }, { 2, -1, 0.5f, 0xffffffff }, { 0, -1, 8.0f, 0xffffffff } };
	p->setFvf(kC);
	p->drawPrimitiveUP(PT_TRIANGLELIST, 1, crossing, sizeof(CVertex));
	check(p->stats().trianglesRasterized >= 1 && p->stats().pixelsWritten > 0, "near-plane crossing triangle is clipped and drawn");
	const uint32_t before = p->stats().pixelsWritten;
	const CVertex behind[3] = { { -1, 0, -3, 0xffffffff }, { 1, 0, -3, 0xffffffff }, { 0, 1, -3, 0xffffffff } };
	p->drawPrimitiveUP(PT_TRIANGLELIST, 1, behind, sizeof(CVertex));
	check(p->stats().trianglesClipped == 1 && p->stats().pixelsWritten == before, "a triangle behind the camera is clipped away");

	// A user clip plane (world space): keep x >= 0.
	auto c = device(16, 16);
	c->setTransform(TS_PROJECTION, perspective(1.5707963f, 1.0f, 1.0f, 100.0f));
	const float plane[4] = { 1, 0, 0, 0 };
	c->setClipPlane(0, plane);
	c->setRenderState(RS_CLIPPLANEENABLE, 1);
	const CVertex quad[4] = { { -4, -4, 4, 0xffffffff }, { 4, -4, 4, 0xffffffff }, { -4, 4, 4, 0xffffffff }, { 4, 4, 4, 0xffffffff } };
	c->setFvf(kC);
	c->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, quad, sizeof(CVertex));
	Image img = read(*c);
	check(img.at(3, 8) == 0xff000000 && img.at(12, 8) == 0xffffffff, "clip plane x >= 0 keeps the right half");
}

void testLightingAndFog()
{
	std::printf("-- lighting and fog\n");
	auto d = createSoftwareDevice(16, 16);
	d->setRenderState(RS_CULLMODE, CULL_NONE);
	d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
	d->setTransform(TS_PROJECTION, perspective(1.5707963f, 1.0f, 1.0f, 100.0f));
	Material m = {};
	m.diffuse = Color4{ 0.5f, 0.25f, 1.0f, 1.0f };
	d->setMaterial(m);
	Light l = {};
	l.type = LIGHT_DIRECTIONAL;
	l.diffuse = Color4{ 1, 1, 1, 1 };
	l.direction = Vec3{ 0, 0, 1 };	// into the screen
	d->setLight(0, l);
	d->enableLight(0, true);
	// A quad facing the camera (normal toward -z), no vertex colors: the
	// material is the diffuse source.
	const LVertex q[4] = { { -5, -5, 5, 0, 0, -1, 0, 0 }, { 5, -5, 5, 0, 0, -1, 1, 0 }, { -5, 5, 5, 0, 0, -1, 0, 1 }, { 5, 5, 5, 0, 0, -1, 1, 1 } };
	d->setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG2);
	d->setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG2);
	d->setFvf(kL);
	d->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(LVertex));
	Image img = read(*d);
	check(img.at(8, 8) == 0xff8040ff, "directional light head-on: the material diffuse");
	l.direction = Vec3{ 0.70710678f, 0, 0.70710678f };
	d->setLight(0, l);
	d->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, q, sizeof(LVertex));
	img = read(*d);
	// N.L = cos 45: 0.5 * 0.7071 * 255 = 90.2, 0.25 -> 45.1, 1.0 -> 180.3
	check(img.at(8, 8) == 0xff5a2db4, "directional light at 45 degrees: diffuse * cos");

	// Vertex fog: eye z = 5 with start 0 and end 10 is half fog.
	auto f = device(16, 16);
	f->setTransform(TS_PROJECTION, perspective(1.5707963f, 1.0f, 1.0f, 100.0f));
	f->setRenderState(RS_FOGENABLE, 1);
	f->setRenderState(RS_FOGVERTEXMODE, FOG_LINEAR);
	f->setRenderState(RS_FOGCOLOR, 0xffffffff);
	f->setRenderState(RS_FOGSTART, bitsOf(0.0f));
	f->setRenderState(RS_FOGEND, bitsOf(10.0f));
	const CVertex fq[4] = { { -5, -5, 5, 0xff000000 }, { 5, -5, 5, 0xff000000 }, { -5, 5, 5, 0xff000000 }, { 5, 5, 5, 0xff000000 } };
	f->setFvf(kC);
	f->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, fq, sizeof(CVertex));
	img = read(*f);
	check(img.at(8, 8) == 0xff808080, "linear vertex fog halfway: black vertices turn mid gray");
	// W3D's camera is right-handed: camera space looks down -z, so eye z is
	// negative in front of it. D3D8 fogs on the distance |z| (Wine:
	// abs(ec_pos.z)), not on the signed z, which would clamp to no fog.
	auto rh = device(16, 16);
	Matrix4 prh = {};	// D3DXMatrixPerspectiveFovRH(pi/2, 1, 1, 100)
	prh.m[0][0] = prh.m[1][1] = 1.0f;
	prh.m[2][2] = 100.0f / (1.0f - 100.0f);
	prh.m[2][3] = -1.0f;
	prh.m[3][2] = 100.0f / (1.0f - 100.0f);
	rh->setTransform(TS_PROJECTION, prh);
	rh->setRenderState(RS_FOGENABLE, 1);
	rh->setRenderState(RS_FOGVERTEXMODE, FOG_LINEAR);
	rh->setRenderState(RS_FOGCOLOR, 0xffffffff);
	rh->setRenderState(RS_FOGSTART, bitsOf(0.0f));
	rh->setRenderState(RS_FOGEND, bitsOf(10.0f));
	const CVertex rq[4] = { { -5, -5, -5, 0xff000000 }, { 5, -5, -5, 0xff000000 }, { -5, 5, -5, 0xff000000 }, { 5, 5, -5, 0xff000000 } };
	rh->setFvf(kC);
	rh->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, rq, sizeof(CVertex));
	img = read(*rh);
	check(img.at(8, 8) == 0xff808080, "right-handed camera (eye z = -5): linear vertex fog on |z| is halfway");
	// Table (pixel) fog: eye distance w for a perspective projection, the
	// depth value z for an affine one (D3D8's z-based fog; Wine's ortho_fog).
	rh->setRenderState(RS_FOGVERTEXMODE, FOG_NONE);
	rh->setRenderState(RS_FOGTABLEMODE, FOG_LINEAR);
	rh->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff000000, 1, 0, nullptr, 0);
	rh->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, rq, sizeof(CVertex));
	img = read(*rh);
	check(img.at(8, 8) == 0xff808080, "table fog, perspective projection: on w = 5 of 10, halfway");
	auto af = device(4, 4);	// identity projection: affine, depth = z
	af->setRenderState(RS_FOGENABLE, 1);
	af->setRenderState(RS_FOGTABLEMODE, FOG_LINEAR);
	af->setRenderState(RS_FOGCOLOR, 0xffffffff);
	af->setRenderState(RS_FOGSTART, bitsOf(0.0f));
	af->setRenderState(RS_FOGEND, bitsOf(1.0f));
	const CVertex aq[4] = { { -1, 1, 0.5f, 0xff000000 }, { 1, 1, 0.5f, 0xff000000 }, { -1, -1, 0.5f, 0xff000000 }, { 1, -1, 0.5f, 0xff000000 } };
	af->setFvf(kC);
	af->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, aq, sizeof(CVertex));
	img = read(*af);
	check(img.at(1, 1) == 0xff808080, "table fog, affine projection: on the depth z = 0.5 of 0..1, halfway (not 1/rhw = 1)");

	// Lighting on with no normal in the FVF: D3D8 lights with a zero dot
	// product, so only emissive and ambient remain; the vertex color is a
	// material source, not passed through.
	auto nn = device(4, 4);
	nn->setRenderState(RS_LIGHTING, 1);
	nn->setRenderState(RS_AMBIENT, 0);
	nn->setFvf(kC);
	const CVertex red[4] = { { -1, 1, 0.5f, 0xffff0000 }, { 1, 1, 0.5f, 0xffff0000 }, { -1, -1, 0.5f, 0xffff0000 }, { 1, -1, 0.5f, 0xffff0000 } };
	nn->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xff0000ff, 1, 0, nullptr, 0);
	nn->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, red, sizeof(CVertex));
	img = read(*nn);
	check(img.at(1, 1) == 0xff000000, "lit, no normal, no lights, ambient 0: a red vertex color gives black");
	Light amb = {};
	amb.type = LIGHT_DIRECTIONAL;
	amb.ambient = Color4{ 0.5f, 0.5f, 0.5f, 1 };
	amb.diffuse = Color4{ 1, 1, 1, 1 };
	amb.direction = Vec3{ 0, 0, 1 };
	nn->setLight(0, amb);
	nn->enableLight(0, true);
	Material am = {};
	am.ambient = Color4{ 1, 1, 1, 1 };
	nn->setMaterial(am);
	nn->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, red, sizeof(CVertex));
	img = read(*nn);
	check(img.at(1, 1) == 0xff808080, "lit, no normal: a light's ambient term remains, its diffuse term is zero");
	// Pretransformed vertices without vertex fog: the specular alpha is the fog factor.
	auto s = device(4, 4);
	s->setRenderState(RS_FOGENABLE, 1);
	s->setRenderState(RS_FOGCOLOR, 0xff00ff00);
	struct V { float x, y, z, rhw; uint32_t diffuse, specular; };
	const V sv[4] = { { -0.5f, -0.5f, 0.5f, 1, 0xffff0000, 0x40000000 }, { 3.5f, -0.5f, 0.5f, 1, 0xffff0000, 0x40000000 },
		{ -0.5f, 3.5f, 0.5f, 1, 0xffff0000, 0x40000000 }, { 3.5f, 3.5f, 0.5f, 1, 0xffff0000, 0x40000000 } };
	s->setFvf(FVF_XYZRHW | FVF_DIFFUSE | FVF_SPECULAR);
	s->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, sv, sizeof(V));
	img = read(*s);
	// f = 0x40/255: red * f + green * (1 - f) -> 64, 191
	check(img.at(1, 1) == 0xff40bf00, "pretransformed fog from the specular alpha");
}

void testMipmapsAndTransforms()
{
	std::printf("-- mipmap selection, texture transforms\n");
	const uint32_t colors[4] = { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffff00 };
	for (uint32_t size : { 8u, 4u, 2u })
	{
		auto d = device(16, 16);
		std::vector<uint32_t> base(64, colors[0]);
		const TextureHandle t = makeTexture(*d, 8, 8, base, 0);
		check(d->textureLevels(t) == 4, "8x8 texture with a full chain has 4 levels");
		for (uint32_t l = 1; l < 4; ++l)
			fillLevel(*d, t, l, colors[l]);
		d->setTexture(0, t);
		d->setTextureStageState(0, TSS_MIPFILTER, TEXF_POINT);
		d->setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
		quadTLT(*d, -0.5f, -0.5f, float(size) - 0.5f, float(size) - 0.5f, 0xffffffff);
		Image img = read(*d);
		const uint32_t expected = colors[size == 8 ? 0 : (size == 4 ? 1 : 2)];
		char what[96];
		std::snprintf(what, sizeof(what), "8x8 texture on %ux%u pixels samples level %u", size, size, size == 8 ? 0 : (size == 4 ? 1 : 2));
		check(img.at(0, 0) == expected, what);
	}
	// D3D's 2D texture transform takes its translation from the third row. It
	// is vertex processing: untransformed (FVF_XYZ) vertices only.
	auto d = device(2, 2);
	const TextureHandle t = makeTexture(*d, 2, 1, { 0xffff0000, 0xff00ff00 });
	d->setTexture(0, t);
	d->setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG1);
	// Identity transforms: clip space is the position; the quad covers the target.
	struct XT { float x, y, z; uint32_t diffuse; float u, v; };
	const XT xq[4] = { { -1, 1, 0.5f, 0xffffffff, 0.25f, 0.5f }, { 1, 1, 0.5f, 0xffffffff, 0.25f, 0.5f },
		{ -1, -1, 0.5f, 0xffffffff, 0.25f, 0.5f }, { 1, -1, 0.5f, 0xffffffff, 0.25f, 0.5f } };
	const uint32_t kXT = FVF_XYZ | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT);
	d->setFvf(kXT);
	d->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, xq, sizeof(XT));
	Image img = read(*d);
	check(img.at(0, 0) == 0xffff0000, "u = 0.25 samples the left texel");
	Matrix4 m = Matrix4::identity();
	m.m[2][0] = 0.5f;
	d->setTransform(TransformState(TS_TEXTURE0), m);
	d->setTextureStageState(0, TSS_TEXTURETRANSFORMFLAGS, TTFF_COUNT2);
	d->setFvf(kXT);
	d->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, xq, sizeof(XT));
	img = read(*d);
	check(img.at(0, 0) == 0xff00ff00, "XYZ vertices: COUNT2 transform translating u by 0.5 (row 3) samples the right texel");
	// Pretransformed (XYZRHW) vertices bypass vertex processing: D3D8 neither
	// applies the texture matrix nor generates coordinates for them (Wine's
	// compute_texture_matrix returns identity for transformed vertices).
	quadTLT(*d, -0.5f, -0.5f, 1.5f, 1.5f, 0xffffffff, 0.25f, 0.5f, 0.25f, 0.5f);
	img = read(*d);
	check(img.at(0, 0) == 0xffff0000, "XYZRHW vertices: the COUNT2 texture transform is not applied");
	d->setTextureStageState(0, TSS_TEXTURETRANSFORMFLAGS, TTFF_DISABLE);
	d->setTextureStageState(0, TSS_TEXCOORDINDEX, TCI_CAMERASPACEPOSITION | 0);
	quadTLT(*d, -0.5f, -0.5f, 1.5f, 1.5f, 0xffffffff, 0.75f, 0.5f, 0.75f, 0.5f);
	img = read(*d);
	check(img.at(0, 0) == 0xff00ff00, "XYZRHW vertices: TCI_CAMERASPACEPOSITION is ignored, set 0 passes through");
	d->setTextureStageState(0, TSS_TEXCOORDINDEX, 0);
	// The PROJECTED divide is the rasterizer's: it still applies.
	struct TLT3 { float x, y, z, rhw; uint32_t diffuse; float u, v, q; };
	const TLT3 pq[4] = { { -0.5f, -0.5f, 0.5f, 1, 0xffffffff, 0.375f, 0.25f, 0.5f }, { 1.5f, -0.5f, 0.5f, 1, 0xffffffff, 0.375f, 0.25f, 0.5f },
		{ -0.5f, 1.5f, 0.5f, 1, 0xffffffff, 0.375f, 0.25f, 0.5f }, { 1.5f, 1.5f, 0.5f, 1, 0xffffffff, 0.375f, 0.25f, 0.5f } };
	d->setTextureStageState(0, TSS_TEXTURETRANSFORMFLAGS, TTFF_COUNT3 | TTFF_PROJECTED);
	d->setFvf(FVF_XYZRHW | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT) | fvfTexCoordSize3(0));
	d->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, pq, sizeof(TLT3));
	img = read(*d);
	check(img.at(0, 0) == 0xff00ff00, "XYZRHW vertices: COUNT3 | PROJECTED divides u by q (0.375 / 0.5 = 0.75)");
}

// The composite scene: perspective, lighting, a mipmapped bilinear checker, an
// indexed vertex and index buffer, fog, a blended overlay, an alpha-tested
// cutout and a stencil mask, through the recorder.
void composite(Device &d)
{
	d.reset(PresentParams{ 96, 96, FMT_A8R8G8B8, ZFMT_D24S8, true, 0, nullptr });
	d.beginScene();
	d.clear(CLEAR_TARGET | CLEAR_ZBUFFER | CLEAR_STENCIL, 0xff203040, 1.0f, 0, nullptr, 0);
	d.setTransform(TS_PROJECTION, perspective(1.0f, 1.0f, 1.0f, 50.0f));
	Matrix4 view = Matrix4::identity();
	view.m[3][2] = 6.0f;
	d.setTransform(TS_VIEW, view);
	// A checker with a full mip chain.
	TextureDesc td = {};
	td.type = TextureType::Texture2D;
	td.width = td.height = 16;
	td.depth = 1;
	td.levels = 0;
	td.format = FMT_R5G6B5;
	td.pool = POOL_MANAGED;
	const TextureHandle checker = d.createTexture(td);
	for (uint32_t l = 0; l < d.textureLevels(checker); ++l)
	{
		const Box e = d.levelExtent(checker, l);
		const LockedBox b = d.lockTexture(checker, l, 0, nullptr, 0);
		for (uint32_t y = 0; y < e.bottom; ++y)
			for (uint32_t x = 0; x < e.right; ++x)
			{
				const bool on = ((x >> (l < 2 ? 2 - l : 0)) ^ (y >> (l < 2 ? 2 - l : 0))) & 1;
				const uint16_t c = l >= 2 ? 0x7bef : (on ? 0xffe0 : 0x001f);
				std::memcpy(static_cast<uint8_t *>(b.data) + y * b.pitch + x * 2, &c, 2);
			}
		d.unlockTexture(checker, l, 0);
	}
	// A lit, textured floor from a vertex and an index buffer.
	BufferDesc vbd = { BufferKind::Vertex, 4 * sizeof(LVertex), USAGE_WRITEONLY, kL, POOL_MANAGED };
	const BufferHandle vb = d.createBuffer(vbd);
	const LVertex floorV[4] = { { -4, -1, -2, 0, 1, 0, 0, 0 }, { 4, -1, -2, 0, 1, 0, 4, 0 }, { -4, -1, 12, 0, 1, 0, 0, 8 }, { 4, -1, 12, 0, 1, 0, 4, 8 } };
	std::memcpy(d.lockBuffer(vb, 0, 0, 0), floorV, sizeof(floorV));
	d.unlockBuffer(vb);
	BufferDesc ibd = { BufferKind::Index16, 12, USAGE_WRITEONLY, 0, POOL_MANAGED };
	const BufferHandle ib = d.createBuffer(ibd);
	const uint16_t idx[6] = { 0, 2, 1, 1, 2, 3 };
	std::memcpy(d.lockBuffer(ib, 0, 0, 0), idx, sizeof(idx));
	d.unlockBuffer(ib);
	Material m = {};
	m.diffuse = Color4{ 1, 1, 1, 1 };
	m.ambient = Color4{ 1, 1, 1, 1 };
	d.setMaterial(m);
	d.setRenderState(RS_AMBIENT, 0xff303030);
	Light sun = {};
	sun.type = LIGHT_DIRECTIONAL;
	sun.diffuse = Color4{ 0.9f, 0.85f, 0.7f, 1 };
	sun.direction = Vec3{ 0.3f, -0.8f, 0.5f };
	d.setLight(0, sun);
	d.enableLight(0, true);
	Light lamp = {};
	lamp.type = LIGHT_POINT;
	lamp.diffuse = Color4{ 0.6f, 0.2f, 0.1f, 1 };
	lamp.position = Vec3{ -1.5f, -0.5f, 3.0f };
	lamp.range = 6.0f;
	lamp.attenuation0 = 0.2f;
	lamp.attenuation1 = 0.3f;
	d.setLight(1, lamp);
	d.enableLight(1, true);
	d.setRenderState(RS_FOGENABLE, 1);
	d.setRenderState(RS_FOGVERTEXMODE, FOG_LINEAR);
	d.setRenderState(RS_FOGCOLOR, 0xff203040);
	d.setRenderState(RS_FOGSTART, bitsOf(6.0f));
	d.setRenderState(RS_FOGEND, bitsOf(18.0f));
	d.setTexture(0, checker);
	d.setTextureStageState(0, TSS_MINFILTER, TEXF_LINEAR);
	d.setTextureStageState(0, TSS_MAGFILTER, TEXF_LINEAR);
	d.setTextureStageState(0, TSS_MIPFILTER, TEXF_LINEAR);
	d.setStreamSource(0, vb, sizeof(LVertex));
	d.setIndices(ib, 0);
	d.setFvf(kL);
	d.drawIndexedPrimitive(PT_TRIANGLELIST, 0, 4, 0, 2);
	// A stencil mask from an untextured, unlit quad (color writes off).
	d.setRenderState(RS_FOGENABLE, 0);
	d.setRenderState(RS_LIGHTING, 0);
	d.setTexture(0, TextureHandle{ 0 });
	d.setRenderState(RS_STENCILENABLE, 1);
	d.setRenderState(RS_STENCILPASS, STENCILOP_REPLACE);
	d.setRenderState(RS_STENCILREF, 1);
	d.setRenderState(RS_COLORWRITEENABLE, 0);
	d.setRenderState(RS_ZWRITEENABLE, 0);
	const CVertex mask[4] = { { -1, -1, 2, 0xffffffff }, { 1, -1, 2, 0xffffffff }, { -1, 1, 2, 0xffffffff }, { 1, 1, 2, 0xffffffff } };
	d.setRenderState(RS_CULLMODE, CULL_NONE);
	d.setFvf(kC);
	d.drawPrimitiveUP(PT_TRIANGLESTRIP, 2, mask, sizeof(CVertex));
	// Through the mask: a blended Gouraud triangle.
	d.setRenderState(RS_COLORWRITEENABLE, 0xf);
	d.setRenderState(RS_STENCILPASS, STENCILOP_KEEP);
	d.setRenderState(RS_STENCILFUNC, CMP_EQUAL);
	d.setRenderState(RS_ALPHABLENDENABLE, 1);
	d.setRenderState(RS_SRCBLEND, BLEND_SRCALPHA);
	d.setRenderState(RS_DESTBLEND, BLEND_INVSRCALPHA);
	d.setTextureStageState(0, TSS_COLOROP, TOP_SELECTARG2);
	d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG2);
	const CVertex tri[3] = { { -2, 1.5f, 3, 0xc0ff4000 }, { 2, 1.0f, 3, 0x6000ff80 }, { 0, -2, 3, 0xa08040ff } };
	d.drawPrimitiveUP(PT_TRIANGLELIST, 1, tri, sizeof(CVertex));
	d.setRenderState(RS_STENCILENABLE, 0);
	d.setRenderState(RS_ALPHABLENDENABLE, 0);
	// An alpha-tested cutout, pretransformed, sampling an A8R8G8B8 texture.
	std::vector<uint32_t> ring(64);
	for (int y = 0; y < 8; ++y)
		for (int x = 0; x < 8; ++x)
		{
			const int dx = 2 * x - 7, dy = 2 * y - 7, r2 = dx * dx + dy * dy;
			ring[size_t(y) * 8 + x] = (r2 >= 20 && r2 <= 52 ? 0xff000000u : 0x00000000u) | 0x00ffd040u;
		}
	const TextureHandle cut = makeTexture(d, 8, 8, ring);
	d.setTexture(0, cut);
	d.setTextureStageState(0, TSS_COLOROP, TOP_MODULATE);
	d.setTextureStageState(0, TSS_COLORARG1, TA_TEXTURE);
	d.setTextureStageState(0, TSS_COLORARG2, TA_DIFFUSE);
	d.setTextureStageState(0, TSS_ALPHAOP, TOP_SELECTARG1);
	d.setTextureStageState(0, TSS_ALPHAARG1, TA_TEXTURE);
	d.setTextureStageState(0, TSS_MINFILTER, TEXF_POINT);
	d.setTextureStageState(0, TSS_MAGFILTER, TEXF_POINT);
	d.setTextureStageState(0, TSS_MIPFILTER, TEXF_NONE);
	d.setRenderState(RS_ALPHATESTENABLE, 1);
	d.setRenderState(RS_ALPHAREF, 0x80);
	d.setRenderState(RS_ALPHAFUNC, CMP_GREATEREQUAL);
	d.setRenderState(RS_ZENABLE, 0);
	quadTLT(d, 60.0f, 4.0f, 92.0f, 36.0f, 0xffffffff);
	d.setRenderState(RS_ALPHATESTENABLE, 0);
	d.setRenderState(RS_ZENABLE, 1);
	d.setRenderState(RS_ZWRITEENABLE, 1);
	d.endScene();
	d.present();
	d.setTexture(0, TextureHandle{ 0 });
	d.destroyTexture(cut);
	d.destroyTexture(checker);
	d.destroyBuffer(vb);
	d.destroyBuffer(ib);
}

// Arguments a caller can get wrong. Each case must be refused or clamped
// without touching memory outside the device's own storage (ASan and UBSan
// watch, through the test's FAIL_REGULAR_EXPRESSION) and leave the device
// usable. Runnable one at a time: --hostile NAME.
struct HostileCase { const char *name; void (*run)(); };

void hostileStride()
{
	// Stride 4 under a 16-byte FVF: the buffer holds 3 * 4 bytes, the fetch
	// would read 16 at offset 8.
	auto d = device(4, 4);
	const BufferHandle vb = d->createBuffer(BufferDesc{ BufferKind::Vertex, 12, 0, kC, POOL_MANAGED });
	d->setFvf(kC);
	d->setStreamSource(0, vb, 4);
	d->drawPrimitive(PT_TRIANGLELIST, 0, 1);
	const BufferHandle ib = d->createBuffer(BufferDesc{ BufferKind::Index16, 6, 0, 0, POOL_MANAGED });
	uint16_t *idx = static_cast<uint16_t *>(d->lockBuffer(ib, 0, 0, 0));
	idx[0] = 0, idx[1] = 1, idx[2] = 2;
	d->unlockBuffer(ib);
	d->setIndices(ib, 0);
	d->drawIndexedPrimitive(PT_TRIANGLELIST, 0, 3, 0, 1);
	std::vector<uint8_t> up(12);
	d->drawPrimitiveUP(PT_TRIANGLELIST, 1, up.data(), 4);
	check(d->stats().pixelsShaded == 0 && d->stats().invalidDraws == 3, "a stride below the FVF's size is refused (3 draws)");
}

void hostilePrimitiveCount()
{
	// 0x55555556 triangles: 3 * count wraps to 2 in 32 bits.
	auto d = device(4, 4);
	std::vector<CVertex> v(3, CVertex{ 0, 0, 0.5f, 0xffffffff });
	d->setFvf(kC);
	d->drawPrimitiveUP(PT_TRIANGLELIST, 0x55555556u, v.data(), sizeof(CVertex));
	const BufferHandle vb = d->createBuffer(BufferDesc{ BufferKind::Vertex, 3 * sizeof(CVertex), 0, kC, POOL_MANAGED });
	d->setStreamSource(0, vb, sizeof(CVertex));
	d->drawPrimitive(PT_TRIANGLELIST, 0, 0x55555556u);
	d->drawPrimitive(PT_TRIANGLESTRIP, 0xffffffffu, 1);
	check(primitiveVertexCount(PT_TRIANGLELIST, 0x55555556u) == 0x100000002ull, "primitiveVertexCount does not wrap");
	check(d->stats().pixelsShaded == 0 && d->stats().invalidDraws == 3, "primitive counts beyond the caps and the buffer are refused");
}

void hostileViewport()
{
	// x >= 2^31 went negative through int(); x + width wrapped in 32 bits.
	auto d = device(4, 4);
	d->setViewport(Viewport{ 0x80000000u, 0, 4, 4, 0, 1 });
	d->clear(CLEAR_TARGET | CLEAR_ZBUFFER | CLEAR_STENCIL, 0xffff0000, 1, 0, nullptr, 0);
	quadTL(*d, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0xffff0000);
	d->setViewport(Viewport{ 2, 0xfffffffeu, 0xffffffffu, 0xffffffffu, 0, 1 });
	d->clear(CLEAR_TARGET, 0xffff0000, 1, 0, nullptr, 0);
	quadTL(*d, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0xffff0000);
	const Rect r = { -2147483647 - 1, -2147483647 - 1, 2147483647, 2147483647 };
	d->setViewport(Viewport{ 0, 0, 4, 4, 0, 1 });
	d->clear(CLEAR_TARGET, 0xff00ff00, 1, 0, &r, 1);
	const Image img = read(*d);
	check(countPixels(img, 0xff00ff00) == 16, "viewports outside the target clip to it; a huge clear rectangle clears the viewport");
}

void hostileRhwRange()
{
	// Pretransformed coordinates near 3e9: the signed area overflowed 64 bits.
	auto d = device(4, 4);
	const TLVertex t[3] = { { -3.0e9f, -3.0e9f, 0.5f, 1, 0xffffffff }, { 3.0e9f, -3.0e9f, 0.5f, 1, 0xffffffff },
		{ -3.0e9f, 3.0e9f, 0.5f, 1, 0xffffffff } };
	d->setFvf(kTL);
	d->drawPrimitiveUP(PT_TRIANGLELIST, 1, t, sizeof(TLVertex));
	const float nan = std::nanf("");
	const TLVertex n[3] = { { nan, 0, nan, nan, 0xffffffff }, { 3, 0, 0.5f, 1, 0xffffffff }, { 0, 3, 0.5f, 1, 0xffffffff } };
	d->drawPrimitiveUP(PT_TRIANGLELIST, 1, n, sizeof(TLVertex));
	check(d->stats().pixelsWritten < 16, "pretransformed coordinates beyond the rasterizer's range are refused, NaN does not crash");
}

void hostileVolumeLock()
{
	auto d = device(4, 4);
	TextureDesc vd = {};
	vd.type = TextureType::Volume;
	vd.width = vd.height = 4;
	vd.depth = 2;
	vd.levels = 1;
	vd.format = FMT_A8R8G8B8;
	const TextureHandle v = d->createTexture(vd);
	const Box beyond = { 0, 0, 4, 4, 5, 6 }, inverted = { 0, 0, 4, 4, 1, 1 }, ok = { 0, 0, 4, 4, 1, 2 };
	const LockedBox a = d->lockTexture(v, 0, 0, &beyond, 0), b = d->lockTexture(v, 0, 0, &inverted, 0);
	const LockedBox c = d->lockTexture(v, 0, 0, &ok, 0);
	if (c.data)
		std::memset(c.data, 0xff, size_t(c.pitch) * 4);
	d->unlockTexture(v, 0, 0);
	vd.depth = 0x40000000u;
	const TextureHandle huge = d->createTexture(vd);
	check(!a.data && !b.data && c.data && !huge.valid(), "volume locks check front and back; volume extents beyond the caps are refused");
	// A 2D lock's front and back are not a volume's: the recorder digests one slice.
	Recorder rec(*d);
	const TextureHandle t = makeTexture(rec, 4, 4, std::vector<uint32_t>(16, 0xff00ff00));
	const Box flat = { 0, 0, 4, 4, 0, 1000000 };
	const LockedBox l = rec.lockTexture(t, 0, 0, &flat, 0);
	rec.unlockTexture(t, 0, 0);
	check(l.data != nullptr, "a 2D region lock ignores front and back");
}

void hostileDeviceSize()
{
	check(createSoftwareDevice(0, 0) == nullptr, "a 0x0 software device is not created");
	check(createSoftwareDevice(8192, 8192) == nullptr, "a back buffer beyond the caps (8192x8192) fails creation");
	auto d = device(4, 4);
	const TextureHandle bb = d->backBuffer();
	check(!d->reset(PresentParams{ 8192, 8192, FMT_A8R8G8B8, ZFMT_D24S8, true, 0, nullptr }) && d->backBuffer() == bb && bb.valid(),
		"reset to 8192x8192 fails and keeps the old back buffer");
	check(!d->reset(PresentParams{ 4, 4, FMT_DXT1, ZFMT_D24S8, true, 0, nullptr }) && !d->reset(PresentParams{ 4, 4, FMT_A8R8G8B8, ZFMT_D24X4S4, true, 0, nullptr }),
		"reset refuses a back buffer or depth format it cannot render to");
	quadTL(*d, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0xff00ff00);
	check(countPixels(read(*d), 0xff00ff00) == 16, "the device still draws after the failed resets");
}

/// Resets of D to WxH (A8R8G8B8, D24S8).
bool resetTo(Device &d, uint32_t w, uint32_t h) { return d.reset(PresentParams{ w, h, FMT_A8R8G8B8, ZFMT_D24S8, true, 0, nullptr }); }

void hostileResetBudget()
{
	// Batch 31's reset created the new back and depth buffers before it
	// destroyed the old ones: a 3840x2160 device (197.8 MiB of the default
	// 256) could not reset to its own mode. D3D8 releases the old buffers
	// first, and the engine resets on every mode change.
	auto d = createSoftwareDevice(3840, 2160);
	const uint64_t u4k = d ? d->memoryUsed() : 0;
	std::printf("     3840x2160: %llu bytes of %llu\n", (unsigned long long)u4k, (unsigned long long)DEFAULT_MEMORY_BUDGET);
	const bool same = d && resetTo(*d, 3840, 2160) && resetTo(*d, 3840, 2160) && d->memoryUsed() == u4k + 4 * sizeof(void *);
	const bool down = same && resetTo(*d, 1920, 1080) && d->memoryUsed() < u4k && resetTo(*d, 3840, 2160)
		&& d->memoryUsed() == u4k + 8 * sizeof(void *);
	if (d)
		quadTL(*d, 99.5f, 99.5f, 103.5f, 103.5f, 0.5f, 0xff00ff00);
	check(same && down && countPixels(read(*d), 0xff00ff00) == 16 && d->stats().budgetRefusals == 0,
		"a 3840x2160 device resets to its own mode twice, to 1920x1080 and back, within the default budget, and draws");
	// A 1920x1080 device with 4 KiB to spare: its own mode again (the old
	// buffers' charge credited), not 1920x1200 (the colour buffer fits in
	// the credit, the depth buffer not) nor 2560x1440 (the colour buffer
	// not): those fail and leave the device as it was.
	const uint64_t u1080 = createSoftwareDevice(1920, 1080)->memoryUsed();
	auto e = createSoftwareDevice(1920, 1080, nullptr, u1080 + 4096);
	const bool again = e && resetTo(*e, 1920, 1080) && e->memoryUsed() == u1080 + 2 * sizeof(void *);
	const TextureHandle back = e ? e->backBuffer() : TextureHandle{ 0 }, depth = e ? e->depthBuffer() : TextureHandle{ 0 };
	const uint64_t used = e ? e->memoryUsed() : 0;
	const bool refused = e && !resetTo(*e, 1920, 1200) && !resetTo(*e, 2560, 1440) && e->backBuffer() == back
		&& e->depthBuffer() == depth && e->renderTarget() == back && e->memoryUsed() == used && e->stats().budgetRefusals == 2;
	TextureDesc one = {};
	one.type = TextureType::Texture2D;
	one.width = one.height = one.depth = 1;
	one.format = FMT_A8R8G8B8;
	const bool numbers = e && e->createTexture(one).id == depth.id + 1;
	if (e)
		quadTL(*e, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0xff00ff00);
	check(again && refused && numbers && countPixels(read(*e), 0xff00ff00) == 16,
		"1920x1080 with 4 KiB to spare: its own mode resets; larger modes fail with the old buffers kept, no handle number "
		"consumed, the device drawing");
}

void hostileIndexed()
{
	// vertexCount allocates per-vertex storage: 2^32 - 1 would ask for ~800 GB.
	auto d = device(4, 4);
	const BufferHandle vb = d->createBuffer(BufferDesc{ BufferKind::Vertex, 3 * sizeof(CVertex), 0, kC, POOL_MANAGED });
	const BufferHandle ib = d->createBuffer(BufferDesc{ BufferKind::Index16, 6, 0, 0, POOL_MANAGED });
	d->setFvf(kC);
	d->setStreamSource(0, vb, sizeof(CVertex));
	d->setIndices(ib, 0x7fffffffu);
	d->drawIndexedPrimitive(PT_TRIANGLELIST, 0, 0xffffffffu, 0, 1);
	d->setIndices(ib, 0);
	d->drawIndexedPrimitive(PT_TRIANGLELIST, 0xfffffff0u, 0x20, 0, 1);
	// No position in the FVF: nothing to fetch 12 bytes of.
	d->setFvf(FVF_DIFFUSE);
	d->setStreamSource(0, vb, 4);
	d->drawPrimitive(PT_TRIANGLELIST, 0, 1);
	d->drawPrimitiveUP(PT_TRIANGLELIST, 1, nullptr, 16);
	check(d->stats().invalidDraws == 4, "vertex ranges beyond the buffer, an FVF without a position and null vertices are refused");
}

void hostileCopy()
{
	auto d = device(4, 4);
	const TextureHandle a = makeTexture(*d, 4, 4, std::vector<uint32_t>(16, 0xff0000ff));
	const TextureHandle b = makeTexture(*d, 4, 4, std::vector<uint32_t>(16, 0xff00ff00));
	const Rect r = { 0, 0, 4, 4 };
	check(!d->copyTexture(a, 0, &r, b, 0, 2147483647, 0) && !d->copyTexture(a, 0, &r, b, 0, 0, 2147483646),
		"a copy to a destination offset near INT_MAX is refused");
}

void hostileRecorderDraws()
{
	// The recorder digests what a draw consumes: it must not read past what
	// the caller wrote either.
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(4, 4);
	Recorder rec(*sw);
	const BufferHandle vb = rec.createBuffer(BufferDesc{ BufferKind::Vertex, 3 * sizeof(CVertex), 0, kC, POOL_MANAGED });
	rec.setFvf(kC);
	rec.setStreamSource(0, vb, sizeof(CVertex));
	rec.drawPrimitive(PT_TRIANGLELIST, 0x55555555u, 0x55555556u);
	rec.drawPrimitive(PT_TRIANGLELIST, 1, 1);
	rec.setIndices(vb, 0);
	rec.drawIndexedPrimitive(PT_TRIANGLELIST, 0xfffffff0u, 0x40, 0, 1);
	std::vector<CVertex> v(3, CVertex{ 0, 0, 0.5f, 0xffffffff });
	rec.drawPrimitiveUP(PT_TRIANGLELIST, 0x55555556u, v.data(), sizeof(CVertex));
	check(rec.draws().size() == 4 && sw->stats().invalidDraws == 4, "the recorder records refused draws without reading past the data");
}

// Batch 30: the review of batch 29 (Fable 5.2, Astra) reproduced these.

struct XyzTexVertex { float x, y, z; uint32_t diffuse; float u, v; };
const uint32_t kXyzTex = FVF_XYZ | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT);

uint64_t hashOf(Device &d)
{
	const Image img = read(d);
	return imageHash(img.rgba.data(), img.w, img.h);
}

void hostileTtffCount()
{
	// TEXTURETRANSFORMFLAGS' count byte above 4 (D3D8 knows COUNT1-4): the
	// PROJECTED divide indexed the 4-component coordinate at count - 1 (a
	// stack overflow), and the vertex stage applied the matrix. An invalid
	// count is the stage's transform disabled, PROJECTED bit and all.
	const uint32_t tex[4] = { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff };
	auto pretransformed = [&](uint32_t flags, uint32_t *written) {
		auto d = device(4, 4);
		d->setTexture(0, makeTexture(*d, 2, 2, std::vector<uint32_t>(tex, tex + 4)));
		d->setTextureStageState(0, TSS_TEXTURETRANSFORMFLAGS, flags);
		quadTLT(*d, -0.5f, -0.5f, 3.5f, 3.5f, 0xffffffff, 0.1f, 0.2f, 0.9f, 0.8f);
		*written = d->stats().pixelsWritten;
		return hashOf(*d);
	};
	auto untransformed = [&](uint32_t flags, uint32_t *written) {
		auto d = device(4, 4);
		d->setTexture(0, makeTexture(*d, 2, 2, std::vector<uint32_t>(tex, tex + 4)));
		Matrix4 m = Matrix4::identity();
		m.m[0][0] = 0.25f;
		m.m[2][0] = 0.5f;	// a 2D coordinate's translation row
		d->setTransform(TS_TEXTURE0, m);
		d->setTextureStageState(0, TSS_TEXTURETRANSFORMFLAGS, flags);
		const XyzTexVertex v[4] = { { -1, 1, 0.5f, 0xffffffff, 0, 0 }, { 1, 1, 0.5f, 0xffffffff, 1, 0 },
			{ -1, -1, 0.5f, 0xffffffff, 0, 1 }, { 1, -1, 0.5f, 0xffffffff, 1, 1 } };
		d->setFvf(kXyzTex);
		d->drawPrimitiveUP(PT_TRIANGLESTRIP, 2, v, sizeof(XyzTexVertex));
		*written = d->stats().pixelsWritten;
		return hashOf(*d);
	};
	uint32_t w[8] = {};
	const uint64_t refP = pretransformed(TTFF_PROJECTED, &w[0]);
	const uint64_t badP = pretransformed(TTFF_PROJECTED | 0xff, &w[1]);
	const uint64_t bad5 = pretransformed(TTFF_PROJECTED | 5, &w[2]);
	const uint64_t refU = untransformed(TTFF_DISABLE, &w[3]);
	const uint64_t badU = untransformed(0xff, &w[4]);
	const uint64_t badUP = untransformed(TTFF_PROJECTED | 0x80, &w[5]);
	const uint64_t refUP = untransformed(TTFF_PROJECTED, &w[6]);
	const uint64_t two = untransformed(TTFF_COUNT2, &w[7]);
	check(badP == refP && bad5 == refP && w[1] == 16 && w[2] == 16,
		"pretransformed: a TTFF count of 0xff or 5 with PROJECTED draws as DISABLE | PROJECTED");
	check(badU == refU && badUP == refUP && w[4] == 16 && w[5] == 16 && two != refU,
		"untransformed: a TTFF count above 4 applies no matrix (COUNT2 does)");
}

void hostileStrideWrap()
{
	// A 32-bit stride the range check multiplied into a wrapping 64-bit
	// product: a SEGV, a heap overflow before the buffer, an 875 GB scratch
	// allocation. Strides above caps().maxStreamStride are refused.
	auto d = device(4, 4);
	const BufferHandle vb = d->createBuffer(BufferDesc{ BufferKind::Vertex, 3 * sizeof(CVertex), 0, kC, POOL_MANAGED });
	const BufferHandle ib = d->createBuffer(BufferDesc{ BufferKind::Index16, 6, 0, 0, POOL_MANAGED });
	uint16_t *idx = static_cast<uint16_t *>(d->lockBuffer(ib, 0, 0, 0));
	idx[0] = idx[1] = idx[2] = 2;
	d->unlockBuffer(ib);
	d->setFvf(kC);
	d->setStreamSource(0, vb, 0xffffffffu);
	d->drawPrimitive(PT_TRIANGLELIST, 0xffffffffu, 1);
	d->setIndices(ib, 0xffffffffu);
	d->drawIndexedPrimitive(PT_TRIANGLELIST, 2, 1, 0, 1);
	d->setStreamSource(0, vb, 0x80000000u);
	d->drawIndexedPrimitive(PT_TRIANGLELIST, 3, 0xffffffffu, 0, 1);
	check(d->stats().invalidDraws == 3 && d->stats().pixelsShaded == 0, "strides that wrapped the range check are refused (3 draws)");
	// The largest stride the caps allow draws; one more is refused.
	const uint32_t maxStride = d->caps().maxStreamStride;
	const BufferHandle wide = d->createBuffer(BufferDesc{ BufferKind::Vertex, 3 * (maxStride + 1), 0, kTL, POOL_MANAGED });
	uint8_t *p = static_cast<uint8_t *>(d->lockBuffer(wide, 0, 0, 0));
	const TLVertex t[3] = { { -1, -1, 0.5f, 1, 0xff00ff00 }, { 9, -1, 0.5f, 1, 0xff00ff00 }, { -1, 9, 0.5f, 1, 0xff00ff00 } };
	for (int i = 0; i < 3; ++i)
		std::memcpy(p + size_t(i) * maxStride, &t[i], sizeof(TLVertex));
	d->unlockBuffer(wide);
	d->setFvf(kTL);
	d->setStreamSource(0, wide, maxStride + 1);
	d->drawPrimitive(PT_TRIANGLELIST, 0, 1);
	const uint32_t refused = d->stats().invalidDraws;
	d->setStreamSource(0, wide, maxStride);
	d->drawPrimitive(PT_TRIANGLELIST, 0, 1);
	const uint32_t largest = FVF_XYZB5 | FVF_NORMAL | FVF_PSIZE | FVF_DIFFUSE | FVF_SPECULAR | (8u << FVF_TEXCOUNT_SHIFT) | 0xaaaa0000u;
	check(fvfStride(largest) == 184 && maxStride >= 184 && refused == 4 && d->stats().invalidDraws == 4 && countPixels(read(*d), 0xff00ff00) == 16,
		"caps().maxStreamStride draws (it holds the largest FVF vertex, 184 bytes), one more is refused");
}

void hostileRenderTargetFormat()
{
	// Render targets the device cannot encode (compressed, 24-bit, 8-bit,
	// bump), a render target that is also a depth-stencil surface, cube and
	// volume render targets: createTexture refuses them (they over-read and
	// overran the level, sampled freed memory, indexed an empty level list).
	auto d = device(4, 4);
	const TextureHandle bb = d->backBuffer();
	const Format bad[] = { FMT_DXT1, FMT_DXT3, FMT_DXT5, FMT_R8G8B8, FMT_A8, FMT_L8, FMT_P8, FMT_A8L8, FMT_U8V8, FMT_A8R3G3B2 };
	int created = 0;
	for (Format f : bad)
	{
		const TextureHandle t = d->createTexture(TextureDesc{ TextureType::Texture2D, 4, 4, 1, 1, f, ZFMT_UNKNOWN, USAGE_RENDERTARGET, POOL_DEFAULT });
		if (!t.valid())
			continue;
		++created;
		d->setRenderTarget(t, d->depthBuffer());
		d->clear(CLEAR_TARGET | CLEAR_ZBUFFER, 0xffff0000, 1, 0, nullptr, 0);
		quadTL(*d, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0xffff0000);
		quadTL(*d, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0xff00ff00);
	}
	const TextureHandle both = d->createTexture(TextureDesc{ TextureType::Texture2D, 4, 4, 1, 1, FMT_A8R8G8B8, ZFMT_D24S8,
		USAGE_RENDERTARGET | USAGE_DEPTHSTENCIL, POOL_DEFAULT });
	if (both.valid())
	{
		d->setRenderTarget(both, TextureHandle{ 0 });
		d->clear(CLEAR_TARGET, 0xffff0000, 1, 0, nullptr, 0);
		quadTL(*d, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0xffff0000);
	}
	const TextureHandle cube = d->createTexture(TextureDesc{ TextureType::Cube, 4, 4, 1, 1, FMT_A8R8G8B8, ZFMT_UNKNOWN, USAGE_RENDERTARGET, POOL_DEFAULT });
	const TextureHandle vol = d->createTexture(TextureDesc{ TextureType::Volume, 4, 4, 2, 1, FMT_A8R8G8B8, ZFMT_UNKNOWN, USAGE_RENDERTARGET, POOL_DEFAULT });
	const TextureHandle depthBadFormat = d->createTexture(TextureDesc{ TextureType::Texture2D, 4, 4, 1, 1, FMT_UNKNOWN, ZFMT_D24X4S4, USAGE_DEPTHSTENCIL, POOL_DEFAULT });
	check(created == 0 && !both.valid() && !cube.valid() && !vol.valid() && !depthBadFormat.valid(),
		"render targets of formats the device cannot encode, RT|DS, cube and volume targets, unsupported depth formats are refused");
	d->setRenderTarget(bb, d->depthBuffer());
	// setRenderTarget: a depth-stencil surface smaller than the target, or a
	// colour texture as the depth-stencil surface, is refused (D3D8).
	const TextureHandle big = d->createTexture(TextureDesc{ TextureType::Texture2D, 8, 8, 1, 1, FMT_A8R8G8B8, ZFMT_UNKNOWN, USAGE_RENDERTARGET, POOL_DEFAULT });
	const TextureHandle plain = makeTexture(*d, 8, 8, std::vector<uint32_t>(64, 0xffffffff));
	d->setRenderTarget(big, d->depthBuffer());
	const bool smallDepthRefused = d->renderTarget() == bb;
	d->setRenderTarget(big, plain);
	const bool colourAsDepthRefused = d->renderTarget() == bb && d->depthStencil() == d->depthBuffer();
	d->setRenderTarget(plain, TextureHandle{ 0 });
	const bool plainRefused = d->renderTarget() == bb;
	d->setRenderTarget(big, TextureHandle{ 0 });
	check(big.valid() && smallDepthRefused && colourAsDepthRefused && plainRefused && d->renderTarget() == big && !d->depthStencil().valid(),
		"setRenderTarget refuses a smaller depth surface, a colour texture as depth, a non-target; takes a target without depth");
}

void hostileCopyOverlap()
{
	// A copy within one level overlapped source and destination in memcpy.
	auto d = device(4, 4);
	std::vector<uint32_t> px(16);
	for (uint32_t i = 0; i < 16; ++i)
		px[i] = 0xff000000u | (i * 0x0f0f0f);
	const TextureHandle a = makeTexture(*d, 4, 4, px, 0);
	const Rect r = { 0, 0, 3, 4 };
	const bool same = d->copyTexture(a, 0, &r, a, 0, 1, 0);
	const Rect small = { 0, 0, 2, 2 };
	const bool otherLevel = d->copyTexture(a, 0, &small, a, 1, 0, 0);
	check(!same && otherLevel, "a copy onto the same level is refused; onto another level of the same texture it works");
}

void hostileUpUnbinds()
{
	// drawPrimitiveUP unbinds stream 0 whatever happens to the draw (D3D8);
	// the device returned early for lines and invalid arguments and kept it,
	// while the recorder unbound it.
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(4, 4);
	Recorder rec(*sw);
	rec.setRenderState(RS_LIGHTING, 0);
	rec.setRenderState(RS_CULLMODE, CULL_NONE);
	diffuseOnly(rec);
	const TLVertex t[3] = { { -1, -1, 0.5f, 1, 0xff00ff00 }, { 9, -1, 0.5f, 1, 0xff00ff00 }, { -1, 9, 0.5f, 1, 0xff00ff00 } };
	const BufferHandle vb = rec.createBuffer(BufferDesc{ BufferKind::Vertex, sizeof(t), 0, kTL, POOL_MANAGED });
	void *p = rec.lockBuffer(vb, 0, 0, 0);
	std::memcpy(p, t, sizeof(t));
	rec.unlockBuffer(vb);
	rec.setFvf(kTL);
	uint32_t drawnAfter[3] = {};
	for (int i = 0; i < 3; ++i)
	{
		rec.setStreamSource(0, vb, sizeof(TLVertex));
		if (i == 0)
			rec.drawPrimitiveUP(PT_LINELIST, 1, t, sizeof(TLVertex));	// not rasterized
		else if (i == 1)
			rec.drawPrimitiveUP(PT_TRIANGLELIST, 1, nullptr, sizeof(TLVertex));	// invalid
		else
			rec.drawPrimitiveUP(PT_TRIANGLELIST, 0, t, sizeof(TLVertex));	// nothing
		const uint32_t before = sw->stats().pixelsWritten;
		rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
		drawnAfter[i] = sw->stats().pixelsWritten - before;
		check(rec.draws().back().geometryDigest == 0 && rec.lines()[rec.lines().size() - 2].find("vb=#0 stride=0") != std::string::npos,
			"the recorder: the draw after drawPrimitiveUP has no vertex buffer");
	}
	check(drawnAfter[0] == 0 && drawnAfter[1] == 0 && drawnAfter[2] == 0,
		"the device: after a line, an invalid and an empty drawPrimitiveUP, stream 0 is unbound (nothing drawn)");
}

void hostileRecorderNestedLocks()
{
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(4, 4);
	Recorder rec(*sw);
	rec.setRenderState(RS_LIGHTING, 0);
	rec.setRenderState(RS_CULLMODE, CULL_NONE);
	diffuseOnly(rec);
	rec.setFvf(kTL);
	const TLVertex t[3] = { { -1, -1, 0.5f, 1, 0xff00ff00 }, { 9, -1, 0.5f, 1, 0xff00ff00 }, { -1, 9, 0.5f, 1, 0xff00ff00 } };
	// A refused second lock left the first lock's state alone? Its unlock
	// must still copy to the device and digest the bytes.
	const BufferHandle a = rec.createBuffer(BufferDesc{ BufferKind::Vertex, sizeof(t), 0, kTL, POOL_MANAGED });
	void *pa = rec.lockBuffer(a, 0, 0, 0);
	const void *refused = rec.lockBuffer(a, sizeof(t) + 4, 4, 0);
	if (pa)
		std::memcpy(pa, t, sizeof(t));
	rec.unlockBuffer(a);
	const bool digested = rec.lines().back().find("data=0000000000000000") == std::string::npos;
	rec.setStreamSource(0, a, sizeof(TLVertex));
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	check(pa && !refused && digested && countPixels(read(rec), 0xff00ff00) == 16,
		"a refused second buffer lock keeps the first: its unlock digests and copies the bytes");
	// Nested locks (D3D8 buffers allow them): the outer lock's bytes written
	// after the inner unlock reach the device at the outer unlock.
	rec.clear(CLEAR_TARGET, 0xff000000, 1, 0, nullptr, 0);
	const BufferHandle b = rec.createBuffer(BufferDesc{ BufferKind::Vertex, sizeof(t), 0, kTL, POOL_MANAGED });
	uint8_t *outer = static_cast<uint8_t *>(rec.lockBuffer(b, 0, 0, 0));
	uint8_t *inner = static_cast<uint8_t *>(rec.lockBuffer(b, 0, sizeof(TLVertex), 0));
	if (inner)
		std::memcpy(inner, &t[0], sizeof(TLVertex));
	rec.unlockBuffer(b);
	if (outer)
		std::memcpy(outer + sizeof(TLVertex), &t[1], 2 * sizeof(TLVertex));
	rec.unlockBuffer(b);
	const bool outerDigested = rec.lines().back().find("data=0000000000000000") == std::string::npos;
	rec.setStreamSource(0, b, sizeof(TLVertex));
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	check(outer && inner && outerDigested && countPixels(read(rec), 0xff00ff00) == 16,
		"nested buffer locks: each unlock copies its own range (the outer one's last)");
}

void hostileRecorderDestroyUnbound()
{
	// Destroying a handle that does not exist yet unbinds it in the device as
	// in the recorder, so the texture or buffer later created under that
	// number is not bound in one and unbound in the other.
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(4, 4);
	Recorder rec(*sw);
	rec.setRenderState(RS_LIGHTING, 0);
	rec.setRenderState(RS_CULLMODE, CULL_NONE);
	const TextureHandle first = makeTexture(rec, 1, 1, { 0xffffffff });
	const TextureHandle next = { first.id + 1 };
	rec.setTexture(0, next);
	rec.destroyTexture(next);
	const TextureHandle red = makeTexture(rec, 1, 1, { 0xffff0000 });
	quadTLT(rec, -0.5f, -0.5f, 3.5f, 3.5f, 0xffffffff);	// stage 0: TEXTURE * DIFFUSE
	const bool same = red == next;
	check(same && !rec.draws().back().textures[0].valid() && countPixels(read(rec), 0xffffffff) == 16,
		"a texture destroyed before it existed: unbound in the recorder and the device (the unbound stage reads white)");
	const BufferHandle vb0 = rec.createBuffer(BufferDesc{ BufferKind::Vertex, 3 * sizeof(TLVertex), 0, kTL, POOL_MANAGED });
	const BufferHandle nextVb = { vb0.id + 1 };
	rec.setStreamSource(0, nextVb, sizeof(TLVertex));
	rec.destroyBuffer(nextVb);
	const TLVertex t[3] = { { -1, -1, 0.5f, 1, 0xff00ff00 }, { 9, -1, 0.5f, 1, 0xff00ff00 }, { -1, 9, 0.5f, 1, 0xff00ff00 } };
	const BufferHandle vb1 = rec.createBuffer(BufferDesc{ BufferKind::Vertex, sizeof(t), 0, kTL, POOL_MANAGED });
	void *p = rec.lockBuffer(vb1, 0, 0, 0);
	std::memcpy(p, t, sizeof(t));
	rec.unlockBuffer(vb1);
	diffuseOnly(rec);
	rec.setFvf(kTL);
	const uint32_t before = sw->stats().pixelsWritten;
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	check(vb1 == nextVb && rec.draws().back().geometryDigest == 0 && sw->stats().pixelsWritten == before,
		"a buffer destroyed before it existed: unbound in the recorder and the device");
}

void hostilePaddedStride()
{
	// A stride above the FVF's size: the last vertex needs only its FVF's
	// bytes. Device and recorder agree on the bytes a draw consumes,
	// (n - 1) * stride + FVF size, from a buffer or from the caller's memory.
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(4, 4);
	Recorder rec(*sw);
	rec.setRenderState(RS_LIGHTING, 0);
	rec.setRenderState(RS_CULLMODE, CULL_NONE);
	diffuseOnly(rec);
	rec.setFvf(kTL);
	const uint32_t stride = 32, tight = 2 * stride + sizeof(TLVertex);
	std::vector<uint8_t> bytes(tight);
	const TLVertex t[3] = { { -1, -1, 0.5f, 1, 0xff00ff00 }, { 9, -1, 0.5f, 1, 0xff00ff00 }, { -1, 9, 0.5f, 1, 0xff00ff00 } };
	for (int i = 0; i < 3; ++i)
		std::memcpy(&bytes[size_t(i) * stride], &t[i], sizeof(TLVertex));
	const BufferHandle vb = rec.createBuffer(BufferDesc{ BufferKind::Vertex, tight, 0, kTL, POOL_MANAGED });
	const BufferHandle short1 = rec.createBuffer(BufferDesc{ BufferKind::Vertex, tight - 1, 0, kTL, POOL_MANAGED });
	void *p = rec.lockBuffer(vb, 0, 0, 0);
	std::memcpy(p, bytes.data(), tight);
	rec.unlockBuffer(vb);
	rec.setStreamSource(0, vb, stride);
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	const bool bufferAgrees = rec.draws().back().geometryDigest != 0 && sw->stats().invalidDraws == 0 && sw->stats().pixelsWritten == 16;
	rec.setStreamSource(0, short1, stride);
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	const bool shortAgrees = rec.draws().back().geometryDigest == 0 && sw->stats().invalidDraws == 1;
	// The caller's array of exactly the bytes consumed (heap: ASan sees a read past it).
	std::unique_ptr<uint8_t[]> up(new uint8_t[tight]);
	std::memcpy(up.get(), bytes.data(), tight);
	rec.drawPrimitiveUP(PT_TRIANGLELIST, 1, up.get(), stride);
	const bool upAgrees = rec.draws().back().geometryDigest != 0 && sw->stats().invalidDraws == 1 && sw->stats().pixelsWritten == 32;
	check(bufferAgrees, "a buffer ending at the last vertex's FVF bytes: drawn and its geometry digested");
	check(shortAgrees, "a byte less: refused by the device, no geometry in the record");
	check(upAgrees, "a user-pointer array of exactly those bytes: drawn, digested, nothing read past it");
}

void hostileRecorderLockKeys()
{
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(4, 4);
	Recorder rec(*sw);
	// A refused lock of level 256 shared face 1 level 0's key and erased its
	// lock: face 1's unlock then digested nothing.
	const TextureHandle cube = rec.createTexture(TextureDesc{ TextureType::Cube, 4, 4, 1, 1, FMT_A8R8G8B8, ZFMT_UNKNOWN, 0, POOL_MANAGED });
	const LockedBox face1 = rec.lockTexture(cube, 0, 1, nullptr, 0);
	if (face1.data)
		std::memset(face1.data, 0x5a, size_t(face1.pitch) * 4);
	const LockedBox level256 = rec.lockTexture(cube, 256, 0, nullptr, 0);
	rec.unlockTexture(cube, 0, 1);
	check(face1.data && !level256.data && rec.lines().back().find("data=0000000000000000") == std::string::npos,
		"a refused lock of level 256 does not erase face 1 level 0's lock");
	// A second lock of a locked level is refused (D3D8, Wine: already mapped)
	// and leaves the first lock alone.
	const TextureHandle t = makeTexture(rec, 4, 4, std::vector<uint32_t>(16, 0xff102030));
	const LockedBox l1 = rec.lockTexture(t, 0, 0, nullptr, 0);
	const LockedBox l2 = rec.lockTexture(t, 0, 0, nullptr, 0);
	rec.unlockTexture(t, 0, 0);
	const bool firstDigested = rec.lines().back().find("data=0000000000000000") == std::string::npos;
	if (l2.data)
		rec.unlockTexture(t, 0, 0);
	check(l1.data && !l2.data && firstDigested, "a second lock of a locked texture level is refused; the first one's unlock digests");
	// DISCARD | READONLY zero-filled the recorder's copy and never copied it
	// back: the recorder then digested zeros the device never had. Refused.
	rec.setRenderState(RS_LIGHTING, 0);
	rec.setRenderState(RS_CULLMODE, CULL_NONE);
	diffuseOnly(rec);
	rec.setFvf(kTL);
	const TLVertex v[3] = { { -1, -1, 0.5f, 1, 0xff00ff00 }, { 9, -1, 0.5f, 1, 0xff00ff00 }, { -1, 9, 0.5f, 1, 0xff00ff00 } };
	const BufferHandle vb = rec.createBuffer(BufferDesc{ BufferKind::Vertex, sizeof(v), USAGE_DYNAMIC, kTL, POOL_DEFAULT });
	void *p = rec.lockBuffer(vb, 0, 0, 0);
	std::memcpy(p, v, sizeof(v));
	rec.unlockBuffer(vb);
	rec.setStreamSource(0, vb, sizeof(TLVertex));
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	const uint64_t g1 = rec.draws().back().geometryDigest;
	const void *dr = rec.lockBuffer(vb, 0, 0, LOCK_DISCARD | LOCK_READONLY);
	if (dr)
		rec.unlockBuffer(vb);
	const LockedBox tr = rec.lockTexture(t, 0, 0, nullptr, LOCK_DISCARD | LOCK_READONLY);
	if (tr.data)
		rec.unlockTexture(t, 0, 0);
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	check(!dr && !tr.data && rec.draws().back().geometryDigest == g1 && g1 != 0,
		"DISCARD | READONLY locks are refused; the recorder's copy keeps what the device has");
	// The state digest covers the depth-stencil target and the shaders.
	rec.setRenderTarget(rec.backBuffer(), rec.depthBuffer());
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	const uint64_t withDepth = rec.draws().back().stateDigest;
	rec.setRenderTarget(rec.backBuffer(), TextureHandle{ 0 });
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	const uint64_t withoutDepth = rec.draws().back().stateDigest;
	const uint32_t ps[] = { 0xffff0101, 0x0000ffff };
	rec.setPixelShader(rec.createPixelShader(ps, 2));
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	const uint64_t withPs = rec.draws().back().stateDigest;
	const uint32_t vs[] = { 0xfffe0101, 0x0000ffff };
	rec.setPixelShader(ShaderHandle{ 0 });
	rec.setVertexShader(rec.createVertexShader(kVsDecl, 3, vs, 2));
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	const uint64_t withVs = rec.draws().back().stateDigest;
	check(withDepth != withoutDepth && withPs != withoutDepth && withVs != withoutDepth && withVs != withPs,
		"the state digest tells the depth-stencil target and the bound shaders apart");
}

void hostileNullPointers()
{
	// D3D8 answers INVALIDCALL; the device and the recorder dereferenced them.
	auto d = device(4, 4);
	d->setClipPlane(0, nullptr);
	const bool devRead = d->readPixels(d->backBuffer(), nullptr, 4, 4);
	Recorder rec(*d);
	rec.setClipPlane(1, nullptr);
	const bool recRead = rec.readPixels(rec.backBuffer(), nullptr, 4, 4);
	rec.setVertexShaderConstants(0, nullptr, 4);
	rec.setPixelShaderConstants(0, nullptr, 4);
	// Beyond D3D8's constant registers (96 vertex, 8 pixel): not read.
	const float four[16] = {};
	rec.setVertexShaderConstants(95, four, 0x7fffffff);
	rec.setPixelShaderConstants(4, four, 0x40000000);
	quadTL(rec, -0.5f, -0.5f, 3.5f, 3.5f, 0.5f, 0xff00ff00);
	check(!devRead && !recRead && countPixels(read(rec), 0xff00ff00) == 16,
		"null clip planes, pixel buffers and constants, constant ranges beyond the registers: refused, the device still draws");
}

/// A copy of N tokens in a heap block of exactly N tokens (ASan sees a read
/// past the length the caller gave).
std::unique_ptr<uint32_t[]> exactTokens(const uint32_t *tokens, size_t n)
{
	std::unique_ptr<uint32_t[]> p(new uint32_t[n]);
	std::memcpy(p.get(), tokens, n * 4);
	return p;
}

void hostileShaderTokens()
{
	// Batch 30: the device read tokens until an END or 65,537 of them, the
	// recorder hashed up to its END (reading word 65,537 of a 65,536-word
	// array without one), and it scanned a declaration the target refused.
	// The lengths are now arguments; nothing past them is read.
	auto d = device(4, 4);
	Recorder rec(*d);
	const uint32_t vs[] = { 0xfffe0101, 0x0000ffff };
	const uint32_t ps[] = { 0xffff0101, 0x0000ffff };
	bool refused = true;
	// Unterminated arrays of varied lengths, each exactly that long.
	std::vector<uint32_t> zeros(65536, 0), noEnd(65536, 0x20000000);
	zeros[0] = 0xffff0101;
	for (size_t n : { size_t(1), size_t(2), size_t(3), size_t(17), size_t(4096), size_t(65535), size_t(65536) })
	{
		auto fn = exactTokens(zeros.data(), n);
		auto decl = exactTokens(noEnd.data(), n);
		fn[0] = 0xffff0101;
		refused = refused && !d->createPixelShader(fn.get(), uint32_t(n)).valid() && !rec.createPixelShader(fn.get(), uint32_t(n)).valid();
		fn[0] = 0xfffe0101;
		refused = refused && !d->createVertexShader(kVsDecl, 3, fn.get(), uint32_t(n)).valid()
			&& !rec.createVertexShader(kVsDecl, 3, fn.get(), uint32_t(n)).valid();
		refused = refused && !d->createVertexShader(decl.get(), uint32_t(n), vs, 2).valid()
			&& !rec.createVertexShader(decl.get(), uint32_t(n), vs, 2).valid() && !rec.createVertexShader(decl.get(), uint32_t(n), nullptr, 0).valid();
	}
	check(refused, "token arrays without their END (1 to 65,536 tokens, each exactly that long) are refused; nothing past them is read");
	// A declaration whose constant data runs past its length, an END inside
	// a declaration's constant data or a function's comment (not the END).
	const uint32_t constPastEnd[] = { 0x20000000, 0x82000000, 0xffffffff, 0xffffffff };	// D3DVSD_CONST(0, 1): 4 data tokens
	const uint32_t constThenEnd[] = { 0x20000000, 0x82000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff };
	const uint32_t commentThenEnd[] = { 0xfffe0101, 0x0002fffe, 0x0000ffff, 0x12345678, 0x0000ffff, 0xdeadbeef };
	const uint32_t commentPastEnd[] = { 0xfffe0101, 0x0003fffe, 0x0000ffff, 0x0000ffff };
	auto c1 = exactTokens(constPastEnd, 4);
	auto c2 = exactTokens(constThenEnd, 7);
	auto c3 = exactTokens(commentThenEnd, 6);
	auto c4 = exactTokens(commentPastEnd, 4);
	const size_t before = rec.lines().size();
	const ShaderHandle h1 = rec.createVertexShader(c1.get(), 4, vs, 2);
	const ShaderHandle h2 = rec.createVertexShader(c2.get(), 7, c3.get(), 6);
	const ShaderHandle h3 = rec.createVertexShader(kVsDecl, 3, c4.get(), 4);
	char expect[160];
	std::snprintf(expect, sizeof(expect), "createVertexShader decl=%016llx code=%016llx tokens=7,6 -> #%u",
		(unsigned long long)fnv1a64(constThenEnd, 7 * 4), (unsigned long long)fnv1a64(commentThenEnd, 5 * 4), h2.id);
	check(!h1.valid() && h2.valid() && !h3.valid() && rec.lines().size() == before + 3 && rec.lines()[before + 1] == expect,
		"constant data and comments are skipped: an END among them is data; the digests cover the tokens up to the END");
	// Lengths 0 and above MAX_SHADER_TOKENS, null arrays, a version token of
	// the wrong kind; a refused creation's line digests nothing.
	auto big = exactTokens(zeros.data(), 65536);
	big[0] = 0xffff0101;
	big[65535] = 0x0000ffff;
	const ShaderHandle atMax = d->createPixelShader(big.get(), 65536);
	check(atMax.valid() && !d->createPixelShader(ps, 0).valid() && !d->createPixelShader(nullptr, 2).valid()
		&& !d->createPixelShader(vs, 2).valid() && !d->createVertexShader(kVsDecl, 3, ps, 2).valid()
		&& !d->createVertexShader(nullptr, 3, vs, 2).valid() && !d->createVertexShader(kVsDecl, 0, vs, 2).valid()
		&& !d->createVertexShader(kVsDecl, 3, nullptr, 0).valid(),
		"lengths 0, null arrays, a pixel version in a vertex shader and the reverse are refused; MAX_SHADER_TOKENS is accepted");
	const size_t n = rec.lines().size();
	const ShaderHandle refusedHandle = rec.createVertexShader(constPastEnd, 4, nullptr, 0);
	check(!refusedHandle.valid() && rec.lines().size() == n + 1
		&& rec.lines()[n] == "createVertexShader decl=0000000000000000 code=0000000000000000 tokens=4,0 -> #0",
		"a refused creation records the call without inspecting its tokens");
	// Valid arrays the target refuses for its budget: the recorder digests
	// nothing of them either (batch 31 digested a refused pixel shader's
	// tokens; the fuzz reached that only on its 14th seed).
	auto full = createSoftwareDevice(4, 4);
	auto tight = createSoftwareDevice(4, 4, nullptr, full->memoryUsed() + 64);
	Recorder tr(*tight);
	const ShaderHandle tp = tr.createPixelShader(ps, 2), tv = tr.createVertexShader(kVsDecl, 3, vs, 2);
	const std::vector<std::string> &tl = tr.lines();
	check(!tp.valid() && !tv.valid() && tight->stats().budgetRefusals == 2 && tl.size() == 2
		&& tl[0] == "createPixelShader code=0000000000000000 tokens=2 -> #0"
		&& tl[1] == "createVertexShader decl=0000000000000000 code=0000000000000000 tokens=3,2 -> #0",
		"valid shaders the target's budget refuses: the recorder's lines digest no tokens");
	// Refusals consume no handle; tokens after the END are not the shader's.
	const uint32_t trailing[] = { 0xffff0101, 0x0000ffff, 0x11111111, 0x22222222 };
	const ShaderHandle a = rec.createPixelShader(ps, 2), b = rec.createPixelShader(trailing, 4);
	const std::string la = rec.lines()[rec.lines().size() - 2], lb = rec.lines().back();
	check(a.valid() && b.id == a.id + 1 && la.substr(0, 40) == lb.substr(0, 40),
		"refused creations consume no handle; tokens after the END are not digested");
}

/// The recorder's line for a shader of the tokens at P, the first LENGTH of
/// them digested, created as handle H.
std::string shaderLine(bool pixel, const uint32_t *p, uint32_t count, uint32_t length, ShaderHandle h)
{
	char line[160];
	if (pixel)
		std::snprintf(line, sizeof(line), "createPixelShader code=%016llx tokens=%u -> #%u",
			(unsigned long long)fnv1a64(p, size_t(length) * 4), count, h.id);
	else
		std::snprintf(line, sizeof(line), "createVertexShader decl=%016llx code=%016llx tokens=3,%u -> #%u",
			(unsigned long long)fnv1a64(kVsDecl, 12), (unsigned long long)fnv1a64(p, size_t(length) * 4), count, h.id);
	return line;
}

void hostileShaderDef()
{
	// Batch 31's parse skipped comments but not the four raw floats of a
	// D3DSIO_DEF (0x51): 0.9999999 (0x3F7FFFFE) read as a comment of 16,255
	// tokens refused a valid ps.1.1 shader, and a denormal 0x0000FFFF ended a
	// shader inside its constant. Instruction tokens have bit 31 clear; a
	// parameter token whose low word is 0xFFFE is not a comment.
	auto d = device(4, 4);
	Recorder rec(*d);
	// ps.1.1: def c0, 0.9999999, 0.5, 0.25, 1.0; mov r0, c0; end.
	const uint32_t psDef[] = { 0xffff0101, 0x00000051, 0xa00f0000, 0x3f7ffffe, 0x3f000000, 0x3e800000, 0x3f800000, 0x00000001,
		0x800f0000, 0xa0e40000, 0x0000ffff };
	auto a = exactTokens(psDef, 11);
	const ShaderHandle ha = rec.createPixelShader(a.get(), 11);
	check(ha.valid() && rec.lines().back() == shaderLine(true, psDef, 11, 11, ha) && d->createPixelShader(a.get(), 11).valid(),
		"ps.1.1 def c0, 0.9999999 (0x3F7FFFFE), ...: accepted, all 11 tokens digested (not a comment of 16,255 tokens)");
	// vs.1.1: def c4, <denormal 0x0000FFFF>, 0, 0, 0; mov oPos, c4; end: the
	// denormal is data, the END the last token.
	const uint32_t vsDef[] = { 0xfffe0101, 0x00000051, 0xa00f0004, 0x0000ffff, 0x00000000, 0x00000000, 0x00000000, 0x00000001,
		0xc00f0000, 0xa0e40004, 0x0000ffff };
	auto b = exactTokens(vsDef, 11);
	const ShaderHandle hb = rec.createVertexShader(kVsDecl, 3, b.get(), 11);
	check(hb.valid() && rec.lines().back() == shaderLine(false, vsDef, 11, 11, hb),
		"vs.1.1 def c4 with a float of bits 0x0000FFFF: the float is data, the shader ends at its END (11 tokens digested)");
	// A def whose floats run past the length is refused, an END among them
	// or not; a parameter token with the low word 0xFFFE (bit 31 set) is a
	// register, not a comment.
	const uint32_t defCut[] = { 0xffff0101, 0x00000051, 0xa00f0000, 0x0000ffff, 0x0000ffff };
	auto c = exactTokens(defCut, 5);
	const uint32_t paramFffe[] = { 0xffff0101, 0x00000001, 0x800ffffe, 0xa0e40000, 0x0000ffff };
	auto e = exactTokens(paramFffe, 5);
	const ShaderHandle hc = rec.createPixelShader(c.get(), 5), he = rec.createPixelShader(e.get(), 5);
	check(!hc.valid() && !d->createPixelShader(c.get(), 5).valid() && he.valid() && rec.lines().back() == shaderLine(true, paramFffe, 5, 5, he),
		"a def cut short by the length is refused (its floats are not an END); a parameter token 0x800FFFFE is not a comment");
}

/// One draw of the triangle (1, 2, 3) of four TL vertices 24 bytes apart (4
/// bytes of padding each) through a recorder: KIND 0 drawIndexedPrimitive
/// with indices {1, 2, 3}, minIndex 0 and vertexCount 1 (a range that holds
/// only vertex 0), 1 drawPrimitive from vertex 1, 2 drawPrimitiveUP, 3
/// drawIndexedPrimitive with indices {0, 1, 2} and baseVertex 1 (the same
/// vertices named through the base).
/// PERTURB: 0 none, 1 the colors of vertices 1-3, 2 vertex 0 (position and
/// color), 3 the padding of every vertex. The geometry digest and the image.
std::pair<uint64_t, uint64_t> drawNamedVertices(int kind, int perturb)
{
	auto sw = device(16, 16);
	Recorder rec(*sw);
	rec.setRenderState(RS_CULLMODE, CULL_NONE);
	rec.setRenderState(RS_LIGHTING, 0);
	diffuseOnly(rec);
	rec.setFvf(kTL);
	uint8_t vertices[4 * 24];
	std::memset(vertices, 0x5a, sizeof(vertices));
	const TLVertex v[4] = { { 14, 14, 0.5f, 1, 0xffffffff }, { 1, 1, 0.5f, 1, 0xffff0000 }, { 12, 1, 0.5f, 1, 0xffff0000 },
		{ 1, 12, 0.5f, 1, 0xffff0000 } };
	for (int i = 0; i < 4; ++i)
		std::memcpy(vertices + i * 24, &v[i], sizeof(TLVertex));
	if (perturb == 1)
		for (int i = 1; i < 4; ++i)
			std::memcpy(vertices + i * 24 + 16, "\x00\xff\x00\xff", 4);	// green
	if (perturb == 2)
	{
		const TLVertex other = { 3, 3, 0.25f, 1, 0xff0000ff };
		std::memcpy(vertices, &other, sizeof(other));
	}
	if (perturb == 3)
		for (int i = 0; i < 4; ++i)
			std::memset(vertices + i * 24 + 20, 0xa5, 4);
	const BufferHandle vb = rec.createBuffer(BufferDesc{ BufferKind::Vertex, sizeof(vertices), 0, kTL, POOL_MANAGED });
	const BufferHandle ib = rec.createBuffer(BufferDesc{ BufferKind::Index16, 6, 0, 0, POOL_MANAGED });
	std::memcpy(rec.lockBuffer(vb, 0, 0, 0), vertices, sizeof(vertices));
	rec.unlockBuffer(vb);
	const uint16_t indices[3] = { 1, 2, 3 }, based[3] = { 0, 1, 2 };
	std::memcpy(rec.lockBuffer(ib, 0, 0, 0), kind == 3 ? based : indices, sizeof(indices));
	rec.unlockBuffer(ib);
	rec.setStreamSource(0, vb, 24);
	rec.setIndices(ib, kind == 3 ? 1 : 0);
	rec.clear(CLEAR_TARGET, 0xff000000, 1.0f, 0, nullptr, 0);
	if (kind == 0)
		rec.drawIndexedPrimitive(PT_TRIANGLELIST, 0, 1, 0, 1);
	else if (kind == 1)
		rec.drawPrimitive(PT_TRIANGLELIST, 1, 1);
	else if (kind == 3)
		rec.drawIndexedPrimitive(PT_TRIANGLELIST, 0, 3, 0, 1);
	else
	{
		std::unique_ptr<uint8_t[]> up(new uint8_t[2 * 24 + 20]);	// exactly what the draw reads
		std::memcpy(up.get(), vertices + 24, 2 * 24 + 20);
		rec.drawPrimitiveUP(PT_TRIANGLELIST, 1, up.get(), 24);
	}
	const Image img = read(rec);
	return { rec.draws().empty() ? 0 : rec.draws().back().geometryDigest, imageHash(img.rgba.data(), img.w, img.h) };
}

void hostileIndexedDigest()
{
	// Batch 30: with indices {1, 2, 3}, minIndex 0, vertexCount 1 the device
	// rendered vertices 1-3 and the recorder digested vertex 0: two scenes
	// differing only in the rendered vertices had one geometry digest.
	// Batch 31's tests drew every indexed draw with baseVertex 0, so a digest
	// ignoring the base passed them: kind 3 names vertices 1-3 as base 1 +
	// indices {0, 1, 2}, and vertex 0 must not reach its digest.
	static const char *const kinds[] = { "indexed (indices outside minIndex/vertexCount)", "drawPrimitive", "drawPrimitiveUP",
		"indexed (baseVertex 1)" };
	for (int kind = 0; kind < 4; ++kind)
	{
		const auto base = drawNamedVertices(kind, 0), touched = drawNamedVertices(kind, 1), vertex0 = drawNamedVertices(kind, 2),
			padding = drawNamedVertices(kind, 3);
		char what[200];
		std::snprintf(what, sizeof(what), "%s: the digest changes with the vertices the device renders (and the image does)", kinds[kind]);
		check(base.first != 0 && touched.first != base.first && touched.second != base.second, what);
		std::snprintf(what, sizeof(what), "%s: a vertex it does not read and the padding beyond the FVF's size leave digest and image", kinds[kind]);
		check(vertex0.first == base.first && vertex0.second == base.second && padding.first == base.first && padding.second == base.second, what);
	}
}

void hostileMemoryBudget()
{
	// Batch 30: createBuffer({size = UINT32_MAX}) allocated 4 GiB (std::bad_alloc
	// escaped under a 256 MiB address-space limit), the recorder a second copy.
	auto d = device(16, 16);
	const uint64_t used = d->memoryUsed();
	const BufferDesc huge = { BufferKind::Vertex, 0xffffffffu, 0, kTL, POOL_DEFAULT };
	const BufferDesc small = { BufferKind::Vertex, 60, 0, kTL, POOL_DEFAULT };
	const BufferHandle h0 = d->createBuffer(huge), s0 = d->createBuffer(small);
	check(!h0.valid() && s0.id == 1 && d->stats().budgetRefusals == 1 && d->memoryUsed() == used + 60 + 1024 + sizeof(void *)
		&& d->availableTextureMemory() == uint32_t(d->memoryBudget() - d->memoryUsed()),
		"a 4 GiB buffer is refused by the default budget before any allocation; the refusal consumes no handle");
	Recorder rec(*d);
	const BufferHandle h1 = rec.createBuffer(huge), s1 = rec.createBuffer(small);
	check(!h1.valid() && s1.id == 2 && rec.copyBytes() == 60 + 1024 && d->stats().budgetRefusals == 2,
		"the recorder copies nothing beyond its budget, the target's budget refuses the call, no handle is consumed");
	// The caps' largest textures: their storage and texel caches exceed 256 MiB.
	TextureDesc big = {};
	big.type = TextureType::Texture2D;
	big.width = big.height = 4096;
	big.depth = 1;
	big.format = FMT_A8R8G8B8;
	TextureDesc cube = big, volume = big;
	cube.type = TextureType::Cube;
	cube.format = FMT_DXT1;
	volume.type = TextureType::Volume;
	volume.width = volume.height = volume.depth = 256;
	const uint64_t before = d->memoryUsed();
	check(!d->createTexture(big).valid() && !rec.createTexture(cube).valid() && !d->createTexture(volume).valid()
		&& d->stats().budgetRefusals == 5 && d->memoryUsed() == before,
		"4096x4096 A8R8G8B8 with mipmaps, a 4096 DXT1 cube, a 256^3 volume: refused by the budget, nothing held");
	// Caps without limits: pitches beyond 32 bits, products beyond 64.
	Caps unlimited = softwareDefaultCaps();
	unlimited.maxTextureWidth = unlimited.maxTextureHeight = unlimited.maxVolumeExtent = 0xffffffffu;
	auto wide = createSoftwareDevice(4, 4, &unlimited);
	TextureDesc w1 = big, w2 = big, w3 = volume;
	w1.width = w1.height = 0xffffffffu;
	w1.format = FMT_A8R8G8B8;
	w2.width = 0x40000000u;
	w2.height = 1;
	w2.levels = 1;
	w3.width = w3.height = w3.depth = 0xffffffffu;
	w3.format = FMT_DXT5;
	check(wide && !wide->createTexture(w1).valid() && !wide->createTexture(w2).valid() && !wide->createTexture(w3).valid()
		&& wide->stats().budgetRefusals == 3, "extents of 2^32 - 1 (caps without limits): refused, no size wraps");
	// A 64 KiB budget: what fits, what is refused, what a destroy gives back.
	auto s = createSoftwareDevice(16, 16, nullptr, 64 << 10);
	uint32_t made = 0;
	BufferHandle last = { 0 };
	for (int i = 0; i < 16; ++i)
	{
		const BufferHandle b = s->createBuffer(BufferDesc{ BufferKind::Vertex, 8192, 0, kTL, POOL_DEFAULT });
		made += b.valid();
		last = b.valid() ? b : last;
	}
	const bool within = s->memoryUsed() <= s->memoryBudget() && s->stats().budgetRefusals == 16 - made;
	s->destroyBuffer(last);
	const BufferHandle again = s->createBuffer(BufferDesc{ BufferKind::Vertex, 8192, 0, kTL, POOL_DEFAULT });
	check(s && s->memoryBudget() == (64 << 10) && made > 0 && made < 16 && within && again.id == last.id + 1,
		"a 64 KiB budget holds some 8 KiB buffers, refuses the rest; a destroy makes room again");
	std::vector<uint32_t> tokens(MAX_SHADER_TOKENS, 0);
	tokens[0] = 0xffff0101;
	tokens.back() = 0x0000ffff;
	const uint32_t ps[] = { 0xffff0101, 0x0000ffff };
	const TextureHandle back = s->backBuffer();
	const bool resetRefused = !s->reset(PresentParams{ 128, 128, FMT_A8R8G8B8, ZFMT_D24S8, true, 0, nullptr });
	check(!s->createPixelShader(tokens.data(), MAX_SHADER_TOKENS).valid() && s->createPixelShader(ps, 2).valid() && resetRefused
		&& s->backBuffer() == back, "a shader and a reset the budget cannot hold are refused (the back buffer kept); a small shader fits");
	// Buffer locks nest MAX_BUFFER_LOCKS deep, in the device and the recorder.
	auto n = device(4, 4);
	Recorder nr(*n);
	const BufferHandle nb = nr.createBuffer(small);
	uint32_t granted = 0;
	for (uint32_t i = 0; i <= MAX_BUFFER_LOCKS; ++i)
		granted += nr.lockBuffer(nb, 0, 0, 0) != nullptr;
	const bool deeper = n->lockBuffer(nb, 0, 0, 0) == nullptr;
	for (uint32_t i = 0; i < MAX_BUFFER_LOCKS; ++i)
		nr.unlockBuffer(nb);
	const bool afterwards = nr.lockBuffer(nb, 0, 0, 0) != nullptr;
	nr.unlockBuffer(nb);
	check(granted == MAX_BUFFER_LOCKS && deeper && afterwards, "16 nested buffer locks are granted, a 17th is refused (device and recorder)");
	// A recorder whose copy budget is below its target's: refused, undone.
	auto t = device(4, 4);
	RecorderLimits limits;
	limits.copyBudget = 4096;
	Recorder tr(*t, limits);
	const uint64_t tUsed = t->memoryUsed();
	const BufferHandle tb = tr.createBuffer(BufferDesc{ BufferKind::Vertex, 8192, 0, kTL, POOL_DEFAULT });
	check(!tb.valid() && tr.copyBytes() == 0 && t->memoryUsed() == tUsed + sizeof(void *) && !t->bufferDesc(BufferHandle{ 1 }).size,
		"beyond the recorder's copy budget (smaller than the target's): the target's buffer is destroyed again, the call refused");
	// The review's case (batch 31): stream 0 and the indices bound to #2
	// before #2 exists; the 1 MiB buffer the target creates as #2 is beyond
	// the copy budget and destroyed again, which unbinds #2 in the target;
	// the recorder's shadow kept it, and its next draw recorded #2.
	auto u = device(4, 4);
	Recorder ur(*u, limits);
	const BufferHandle first = ur.createBuffer(BufferDesc{ BufferKind::Vertex, 60, 0, kTL, POOL_DEFAULT });
	ur.setFvf(kTL);
	ur.setStreamSource(0, BufferHandle{ first.id + 1 }, 20);
	ur.setIndices(BufferHandle{ first.id + 1 }, 0);
	const BufferHandle large = ur.createBuffer(BufferDesc{ BufferKind::Vertex, 1u << 20, 0, kTL, POOL_DEFAULT });
	ur.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	const SoftwareBindings ub = u->bindings();
	check(first.id == 1 && !large.valid() && !ub.stream.valid() && !ub.indices.valid() && !ur.draws().empty()
		&& ur.draws().back().stream == ub.stream && ur.draws().back().indices == ub.indices,
		"a buffer beyond the copy budget, destroyed again, is unbound in the recorder's shadow as in the target");
	// The record's budget: lines stop being kept, the stream's digest does not.
	auto r1 = device(4, 4), r2 = device(4, 4);
	RecorderLimits tiny;
	tiny.recordBudget = 4096;
	Recorder a(*r1, tiny), b(*r2);
	for (Recorder *r : { &a, &b })
		for (uint32_t i = 0; i < 300; ++i)
		{
			r->setRenderState(RS_ALPHAREF, i);
			if (i % 10 == 0)
				r->drawPrimitiveUP(PT_TRIANGLELIST, 1, nullptr, 0);
		}
	uint64_t kept = 0;
	for (const std::string &l : a.lines())
		kept += l.size() + sizeof(std::string);
	kept += a.draws().size() * sizeof(DrawRecord);
	const bool sequences = !a.draws().empty() && a.draws().size() < b.draws().size()
		&& a.draws().back().sequence == b.draws()[a.draws().size() - 1].sequence
		&& b.lines()[b.draws().back().sequence].rfind("drawPrimitiveUP", 0) == 0;
	check(a.truncated() && !b.truncated() && kept <= 4096 && a.lines().size() < b.lines().size() && a.hash() == b.hash()
		&& b.draws().size() == 30 && sequences,
		"a 4 KiB record keeps its beginning and says so; hash() still digests the whole stream");
	a.clearRecord();
	check(!a.truncated() && a.lines().empty(), "clearRecord restarts a truncated record");
}

void hostileHugeArrays()
{
	// Batch 31 caught only std::bad_alloc. Under caps without size limits and
	// a budget of 2^64 - 1, a 0x60000000^2 depth-stencil surface's charge
	// (5 bytes a pixel, 2^63.5) fits, and depth.assign threw
	// std::length_error (more than PTRDIFF_MAX bytes), which escaped
	// createTexture. A volume whose texel cache would exceed PTRDIFF_MAX bytes
	// fit the charge too, and its storage allocation was tried (2^59 bytes).
	Caps unlimited = softwareDefaultCaps();
	unlimited.maxTextureWidth = unlimited.maxTextureHeight = unlimited.maxVolumeExtent = 0xffffffffu;
	auto d = createSoftwareDevice(4, 4, &unlimited, UINT64_MAX);
	Recorder rec(*d);
	TextureDesc depth = {};
	depth.type = TextureType::Texture2D;
	depth.width = depth.height = 0x60000000u;
	depth.depth = depth.levels = 1;
	depth.depthFormat = ZFMT_D24S8;
	depth.usage = USAGE_DEPTHSTENCIL;
	TextureDesc volume = {};
	volume.type = TextureType::Volume;
	volume.width = 65536;
	volume.height = 65535;
	volume.depth = 0x08100000u;	// 2^59.01 texels: 2^63.01 bytes of cache, 2^59.01 of storage
	volume.levels = 1;
	volume.format = FMT_A8;
	const uint64_t used = d->memoryUsed();
	bool escaped = false, made = false;
	for (Device *dev : { static_cast<Device *>(d.get()), static_cast<Device *>(&rec) })
		for (const TextureDesc *desc : { &depth, &volume })
			try
			{
				made = dev->createTexture(*desc).valid() || made;
			}
			catch (...)
			{
				escaped = true;
			}
	std::printf("     %u budget refusals, %u allocation failures\n", d->stats().budgetRefusals, d->stats().allocationFailures);
	check(!escaped && !made && d->stats().budgetRefusals == 4 && d->stats().allocationFailures == 0 && d->memoryUsed() == used,
		"budget 2^64 - 1, caps without limits: a 0x60000000^2 depth surface and a volume with a cache above PTRDIFF_MAX bytes are refused "
		"before any allocation, no exception leaves the device or the recorder");
}

/// Vertex I's colour in a large draw: (I + 1) * 0x9E3779 mod 2^24, a
/// bijection, so every vertex below 2^24 - 1 has its own colour, never black,
/// and neighbours differ in every channel; alpha one half.
uint32_t largeDrawColor(uint64_t i) { return 0x80000000u | uint32_t(((i + 1) * 0x9e3779u) & 0xffffffu); }

/// What a large draw left: the image's digest and the device's counts.
struct LargeDraw
{
	uint64_t image = 0;
	uint32_t pixels = 0, rasterized = 0, culled = 0;
	bool operator==(const LargeDraw &o) const
	{
		return image == o.image && pixels == o.pixels && rasterized == o.rasterized && culled == o.culled;
	}
};

/// COUNT triangles of TYPE over a 16x16 target, flat shaded, culling CCW,
/// blended SRCALPHA / INVSRCALPHA (so the order matters: a pixel shows its
/// last few triangles), every vertex its own colour (largeDrawColor): a
/// zigzag one pixel a step, the fan's centre at the top left. REFERENCE
/// false: one draw, from user memory (SOURCE 0), a vertex buffer (1, from
/// vertex 1) or a vertex and index buffer (2, base vertex 1, indices 0..n-1).
/// REFERENCE true: each triangle alone, a one-triangle list of the vertices
/// D3D8 gives triangle i (a list's 3i..3i+2; a strip's i, i+1, i+2, the
/// first two swapped when i is odd; a fan's 0, i+1, i+2), all three the
/// colour of its provoking vertex (a list's or strip's first, i for a
/// strip, a fan's second, i + 1): nothing of drawBatched's batches is used.
LargeDraw largeDraw(PrimitiveType type, uint32_t count, bool reference, int source)
{
	auto d = device(16, 16);
	diffuseOnly(*d);
	d->setRenderState(RS_ALPHABLENDENABLE, 1);
	d->setRenderState(RS_SRCBLEND, BLEND_SRCALPHA);
	d->setRenderState(RS_DESTBLEND, BLEND_INVSRCALPHA);
	d->setRenderState(RS_CULLMODE, CULL_CCW);
	d->setRenderState(RS_SHADEMODE, SHADE_FLAT);
	d->setFvf(kTL);
	const uint64_t n = primitiveVertexCount(type, count);
	std::vector<TLVertex> v(n);
	for (uint64_t i = 0; i < n; ++i)
		v[i] = TLVertex{ float(i / 2 % 16), i % 2 ? 14.0f : 2.0f, 0.5f, 1, largeDrawColor(i) };
	if (type == PT_TRIANGLELIST)
		for (uint64_t i = 0; i < n; i += 3)
			v[i + 1].y = 14.0f, v[i + 2].x += 1.0f;
	if (reference)
		for (uint64_t t = 0; t < count; ++t)
		{
			uint64_t a = 3 * t, b = 3 * t + 1, c = 3 * t + 2, provoking = 3 * t;
			if (type == PT_TRIANGLESTRIP)
				a = t % 2 ? t + 1 : t, b = t % 2 ? t : t + 1, c = t + 2, provoking = t;
			else if (type == PT_TRIANGLEFAN)
				a = 0, b = t + 1, c = t + 2, provoking = t + 1;
			TLVertex tri[3] = { v[a], v[b], v[c] };
			for (TLVertex &x : tri)
				x.diffuse = v[provoking].diffuse;
			d->drawPrimitiveUP(PT_TRIANGLELIST, 1, tri, sizeof(TLVertex));
		}
	else if (source == 0)
	{
		std::unique_ptr<TLVertex[]> exact(new TLVertex[n]);	// exactly the vertices: ASan sees a read past them
		std::copy(v.begin(), v.end(), exact.get());
		d->drawPrimitiveUP(type, count, exact.get(), sizeof(TLVertex));
	}
	else
	{
		const BufferHandle vb = d->createBuffer(BufferDesc{ BufferKind::Vertex, uint32_t((n + 1) * sizeof(TLVertex)), 0, kTL, POOL_MANAGED });
		const BufferHandle ib = d->createBuffer(BufferDesc{ BufferKind::Index32, uint32_t(n * 4), 0, 0, POOL_MANAGED });
		TLVertex *p = static_cast<TLVertex *>(d->lockBuffer(vb, 0, 0, 0));
		uint32_t *q = static_cast<uint32_t *>(d->lockBuffer(ib, 0, 0, 0));
		if (!p || !q)
			return LargeDraw{};
		p[0] = TLVertex{ 8, 8, 0.5f, 1, 0xffffffff };	// vertex 0: never drawn
		std::copy(v.begin(), v.end(), p + 1);
		for (uint64_t i = 0; i < n; ++i)
			q[i] = uint32_t(i);
		d->unlockBuffer(vb);
		d->unlockBuffer(ib);
		d->setStreamSource(0, vb, sizeof(TLVertex));
		d->setIndices(ib, 1);
		if (source == 1)
			d->drawPrimitive(type, 1, count);
		else
			d->drawIndexedPrimitive(type, 0, uint32_t(n), 0, count);
	}
	const Image img = read(*d);
	LargeDraw r;
	r.image = imageHash(img.rgba.data(), img.w, img.h);
	r.pixels = d->stats().pixelsWritten;
	r.rasterized = d->stats().trianglesRasterized;
	r.culled = d->stats().trianglesCulled;
	return r;
}

void hostileLargeDraws()
{
	// Batch 30 sized a draw's scratch by its vertex count: 3 * 0xfffff
	// vertices of 204 bytes (640 MiB) for a valid draw from a 48 MiB buffer.
	// Triangles are transformed 4096 at a time now. Batch 31 compared a
	// 9000-triangle draw with the same triangles in 1000-triangle draws,
	// additively, colouring only every 7th (a fan's every 97th) vertex: a
	// triangle duplicated or dropped at a batch boundary was black, and both
	// sides shared the strip's provoking-vertex rule, so the review's mutants
	// passed. Now every triangle has its own colour under an order-sensitive
	// blend, and the reference draws each triangle alone by D3D8's rules;
	// the counts end just before, at and after the boundaries (4096, 8192),
	// where a batch's last triangles are the ones the image shows. The
	// device's counts (pixels written, triangles rasterized and culled) see
	// every triangle, wherever it lies.
	const uint32_t counts[] = { 4095, 4096, 4097, 8193, 9000 };
	for (PrimitiveType type : { PT_TRIANGLESTRIP, PT_TRIANGLEFAN, PT_TRIANGLELIST })
	{
		bool same = true, drawn = true;
		for (size_t i = 0; i < sizeof(counts) / sizeof(counts[0]); ++i)
		{
			const LargeDraw whole = largeDraw(type, counts[i], false, int(i % 3)), ref = largeDraw(type, counts[i], true, 0);
			if (!(whole == ref))
				std::printf("     %s of %u (source %d): image %016llx / %016llx, pixels %u / %u, rasterized %u / %u, culled %u / %u\n",
					primitiveTypeName(type), counts[i], int(i % 3), (unsigned long long)whole.image, (unsigned long long)ref.image,
					whole.pixels, ref.pixels, whole.rasterized, ref.rasterized, whole.culled, ref.culled);
			same = same && whole == ref;
			drawn = drawn && ref.pixels > 0 && ref.rasterized > 0;
		}
		char what[200];
		std::snprintf(what, sizeof(what), "%ss of 4095 to 9000 triangles (up to three batches; user memory, a vertex buffer, indexed with a "
			"base): the image and counts of each triangle drawn alone", primitiveTypeName(type));
		check(same && drawn, what);
	}
	// The caps' largest draw from a vertex buffer (all vertices at the origin:
	// every triangle degenerate, culled after its transform).
	auto d = device(4, 4);
	d->setFvf(FVF_XYZRHW);
	const uint32_t count = d->caps().maxPrimitiveCount;
	const BufferHandle vb = d->createBuffer(BufferDesc{ BufferKind::Vertex, count * 3 * 16, 0, FVF_XYZRHW, POOL_DEFAULT });
	d->setStreamSource(0, vb, 16);
	d->drawPrimitive(PT_TRIANGLELIST, 0, count);
	check(vb.valid() && d->stats().trianglesSubmitted == count && d->stats().trianglesCulled == count && d->stats().invalidDraws == 0
		&& d->stats().allocationFailures == 0, "0xfffff triangles (3 * 0xfffff vertices) from a 48 MiB buffer: drawn in batches");
}

/// The sequence the allocation failure sweep repeats: creations, locks,
/// draws, a read-back and a reset through a recorder, then everything
/// destroyed. Returns false if an exception left a Device method.
bool allocationSequence(Recorder &rec, std::vector<TextureHandle> &textures, std::vector<BufferHandle> &buffers,
	std::vector<ShaderHandle> &shaders, std::vector<uint8_t> &pixels)
{
	try
	{
		TextureDesc td = {};
		td.type = TextureType::Texture2D;
		td.width = td.height = 8;
		td.depth = 1;
		td.format = FMT_A8R8G8B8;
		const TextureHandle t = rec.createTexture(td);
		const BufferHandle vb = rec.createBuffer(BufferDesc{ BufferKind::Vertex, 3 * sizeof(TLTVertex), 0, kTLT, POOL_DEFAULT });
		const BufferHandle ib = rec.createBuffer(BufferDesc{ BufferKind::Index16, 6, 0, 0, POOL_DEFAULT });
		const uint32_t ps[] = { 0xffff0101, 0x0000ffff }, vs[] = { 0xfffe0101, 0x0000ffff };
		const ShaderHandle p = rec.createPixelShader(ps, 2), v = rec.createVertexShader(kVsDecl, 3, vs, 2);
		textures.push_back(t);
		buffers.push_back(vb);
		buffers.push_back(ib);
		shaders.push_back(p);
		shaders.push_back(v);
		const LockedBox box = rec.lockTexture(t, 0, 0, nullptr, 0);
		if (box.data)
			for (uint32_t y = 0; y < 8; ++y)
				std::memset(static_cast<uint8_t *>(box.data) + y * box.pitch, 0x80, 32);
		rec.unlockTexture(t, 0, 0);
		const TLTVertex tri[3] = { { 0, 0, 0.5f, 1, 0xffffffff, 0, 0 }, { 16, 0, 0.5f, 1, 0xffffffff, 1, 0 },
			{ 0, 16, 0.5f, 1, 0xffffffff, 0, 1 } };
		if (void *q = rec.lockBuffer(vb, 0, 0, LOCK_DISCARD))
			std::memcpy(q, tri, sizeof(tri));
		rec.unlockBuffer(vb);
		const uint16_t idx[3] = { 0, 1, 2 };
		if (void *q = rec.lockBuffer(ib, 0, 0, 0))
			std::memcpy(q, idx, sizeof(idx));
		rec.unlockBuffer(ib);
		rec.setFvf(kTLT);
		rec.setTexture(0, t);
		rec.setStreamSource(0, vb, sizeof(TLTVertex));
		rec.setIndices(ib, 0);
		rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
		rec.drawIndexedPrimitive(PT_TRIANGLELIST, 0, 3, 0, 1);
		rec.drawPrimitiveUP(PT_TRIANGLELIST, 1, tri, sizeof(TLTVertex));
		rec.readPixels(rec.backBuffer(), pixels.data(), 16, 16);
		rec.reset(PresentParams{ 16, 16, FMT_A8R8G8B8, ZFMT_D24S8, true, 0, nullptr });
		for (TextureHandle h : textures)
			rec.destroyTexture(h);
		for (BufferHandle h : buffers)
			rec.destroyBuffer(h);
		for (ShaderHandle h : shaders)
			rec.destroyShader(h);
		return true;
	}
	catch (...)
	{
		return false;
	}
}

void hostileAllocationFailure()
{
	// Batch 30 let std::bad_alloc out of every creation, draw and recorder
	// call. Each allocation of the sequence above fails in turn (the test's
	// operator new): no exception may leave the device or the recorder, a
	// failed creation consumes no handle number in the device (the recorder
	// refuses before forwarding), and afterwards the device holds exactly
	// its back buffers plus 8 bytes per handle number issued.
	bool escaped = false, ids = true, memory = true, copies = true;
	long points = 0;
	for (long k = 0; k < 100000; ++k)
	{
		auto sw = device(16, 16);
		std::vector<uint8_t> pixels(16 * 16 * 4);
		std::vector<TextureHandle> textures;
		std::vector<BufferHandle> buffers;
		std::vector<ShaderHandle> shaders;
		textures.reserve(4), buffers.reserve(4), shaders.reserve(4);
		bool ok;
		uint64_t used, copyBytes;
		{
			Recorder rec(*sw);
			used = sw->memoryUsed();
			s_injected = false;
			s_allocs = 0;
			s_failAt = k;
			ok = allocationSequence(rec, textures, buffers, shaders, pixels);
			s_failAt = -1;
			copyBytes = rec.copyBytes();
		}
		if (!s_injected)
			break;	// every allocation of the sequence has failed once
		++points;
		escaped = escaped || !ok;
		if (!ok)
			continue;
		// The handle numbers issued: the successful creations' (a reset's new
		// back buffers among them, after the sequence's textures).
		uint32_t nextTexture = 3, nextBuffer = 1, nextShader = 1, issued = 0;
		for (TextureHandle h : textures)
			nextTexture = h.valid() ? h.id + 1 : nextTexture;
		nextTexture = std::max(nextTexture, std::max(sw->backBuffer().id, sw->depthBuffer().id) + 1);
		for (BufferHandle h : buffers)
			nextBuffer = h.valid() ? std::max(nextBuffer, h.id + 1) : nextBuffer;
		for (ShaderHandle h : shaders)
			nextShader = h.valid() ? std::max(nextShader, h.id + 1) : nextShader;
		issued = (nextTexture - 3) + (nextBuffer - 1) + (nextShader - 1);
		memory = memory && sw->memoryUsed() == used + issued * sizeof(void *);
		copies = copies && copyBytes == 0;
		const uint32_t ps[] = { 0xffff0101, 0x0000ffff };
		TextureDesc td = {};
		td.type = TextureType::Texture2D;
		td.width = td.height = td.depth = 1;
		td.format = FMT_A8R8G8B8;
		ids = ids && sw->createTexture(td).id == nextTexture && sw->createBuffer(BufferDesc{ BufferKind::Vertex, 4, 0, 0, POOL_DEFAULT }).id == nextBuffer
			&& sw->createPixelShader(ps, 2).id == nextShader;
	}
	std::printf("     %ld allocation(s) failed in turn\n", points);
	check(points > 20 && !escaped, "no std::bad_alloc leaves the device or the recorder, whichever allocation fails");
	check(ids, "a creation whose allocation failed consumed no handle number");
	check(memory && copies, "afterwards the device holds its back buffers and 8 bytes per handle issued; the recorder no copies");
}

/// The address-space limit the review used, in a child process: the device
/// and recorder must refuse (or fail and recover), never throw. Not under the
/// sanitizers, whose shadow memory an RLIMIT_AS does not allow.
const char *const kAddressSpaceCheck =
	"under a 256 MiB address-space limit (RLIMIT_AS): huge creations refused, the largest draw drawn, the budget filled without a throw";

void hostileAddressSpace()
{
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
	skip(kAddressSpaceCheck, "a sanitizer build; alloc-failure covers it there");
	return;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
	skip(kAddressSpaceCheck, "a sanitizer build; alloc-failure covers it there");
	return;
#endif
#endif
	long pages = 0;
	if (FILE *f = std::fopen("/proc/self/statm", "r"))
	{
		if (std::fscanf(f, "%ld", &pages) != 1)
			pages = 0;
		std::fclose(f);
	}
	std::fflush(stdout);
	const pid_t pid = fork();
	if (pid == 0)
	{
		const rlim_t limit = rlim_t(pages) * rlim_t(sysconf(_SC_PAGESIZE)) + (rlim_t(256) << 20);
		const rlimit r = { limit, limit };
		int failures = setrlimit(RLIMIT_AS, &r) == 0 ? 0 : 100;
		try
		{
			auto d = device(16, 16);
			Recorder rec(*d);
			const BufferDesc huge = { BufferKind::Vertex, 0xffffffffu, 0, kTL, POOL_DEFAULT };
			failures += d->createBuffer(huge).valid() + rec.createBuffer(huge).valid();
			TextureDesc big = {};
			big.type = TextureType::Texture2D;
			big.width = big.height = 4096;
			big.depth = 1;
			big.format = FMT_A8R8G8B8;
			failures += rec.createTexture(big).valid();
			// The largest draw: its scratch no longer scales with it.
			const uint32_t count = d->caps().maxPrimitiveCount;
			rec.setFvf(FVF_XYZRHW);
			const BufferHandle vb = rec.createBuffer(BufferDesc{ BufferKind::Vertex, count * 3 * 16, 0, FVF_XYZRHW, POOL_DEFAULT });
			rec.setStreamSource(0, vb, 16);
			rec.drawPrimitive(PT_TRIANGLELIST, 0, count);
			failures += !vb.valid() || d->stats().trianglesCulled != count;
			rec.destroyBuffer(vb);
			// Fill the budget: refusals (budget or allocation), never a throw.
			uint32_t made = 0;
			for (int i = 0; i < 12; ++i)
				made += d->createBuffer(BufferDesc{ BufferKind::Vertex, 32u << 20, 0, kTL, POOL_DEFAULT }).valid();
			failures += made == 0 || made == 12;
			std::printf("     child: %u of 12 32 MiB buffers made; %u budget refusals, %u allocation failures\n", made,
				d->stats().budgetRefusals, d->stats().allocationFailures);
		}
		catch (...)
		{
			std::printf("FAIL an exception left the device under the address-space limit\n");
			failures += 1000;
		}
		std::fflush(stdout);
		_exit(failures > 255 ? 255 : failures);
	}
	int status = 0;
	const bool waited = pid > 0 && waitpid(pid, &status, 0) == pid;
	if (waited && !WIFEXITED(status))
		std::printf("     child: killed by signal %d\n", WIFSIGNALED(status) ? WTERMSIG(status) : 0);
	check(waited && WIFEXITED(status) && WEXITSTATUS(status) == 0, kAddressSpaceCheck);
}

const HostileCase kHostile[] = {
	{ "stride", hostileStride }, { "primitive-count", hostilePrimitiveCount }, { "viewport", hostileViewport },
	{ "rhw-range", hostileRhwRange }, { "volume-lock", hostileVolumeLock }, { "device-size", hostileDeviceSize }, { "reset-budget", hostileResetBudget },
	{ "indexed", hostileIndexed }, { "copy", hostileCopy }, { "recorder-draws", hostileRecorderDraws },
	{ "ttff-count", hostileTtffCount }, { "stride-wrap", hostileStrideWrap }, { "render-target-format", hostileRenderTargetFormat },
	{ "copy-overlap", hostileCopyOverlap }, { "up-unbinds", hostileUpUnbinds }, { "recorder-nested-locks", hostileRecorderNestedLocks },
	{ "recorder-destroy-unbound", hostileRecorderDestroyUnbound }, { "padded-stride", hostilePaddedStride },
	{ "recorder-lock-keys", hostileRecorderLockKeys }, { "null-pointers", hostileNullPointers },
	{ "shader-tokens", hostileShaderTokens }, { "shader-def", hostileShaderDef }, { "indexed-digest", hostileIndexedDigest }, { "memory-budget", hostileMemoryBudget }, { "huge-arrays", hostileHugeArrays },
	{ "large-draws", hostileLargeDraws }, { "alloc-failure", hostileAllocationFailure }, { "address-space", hostileAddressSpace },
};

void testHostileArguments(const char *only)
{
	std::printf("-- hostile arguments\n");
	bool ran = false;
	for (const HostileCase &c : kHostile)
		if (!only || std::strcmp(only, c.name) == 0)
		{
			std::printf("   %s\n", c.name);
			c.run();
			ran = true;
		}
	check(ran, "the hostile case named exists");
}

// A target like a GPU backend's: DISCARD locks hand out memory with stale or
// uninitialized contents (here a pattern seeded per run), and buffers created
// write-only cannot be locked for reading.
class GpuLikeTarget final : public Device
{
public:
	GpuLikeTarget(Device &d, uint8_t seed) : m_d(d), m_seed(seed) {}
	uint32_t readLocksRefused = 0;
	const AdapterIdentity &adapterIdentity() const override { return m_d.adapterIdentity(); }
	const Caps &caps() const override { return m_d.caps(); }
	unsigned displayModeCount() const override { return m_d.displayModeCount(); }
	DisplayMode displayMode(unsigned i) const override { return m_d.displayMode(i); }
	DisplayMode currentDisplayMode() const override { return m_d.currentDisplayMode(); }
	bool supportsFormat(Format f, uint32_t u, TextureType t) const override { return m_d.supportsFormat(f, u, t); }
	bool supportsDepthFormat(DepthFormat f) const override { return m_d.supportsDepthFormat(f); }
	bool reset(const PresentParams &p) override { return m_d.reset(p); }
	DeviceStatus status() override { return m_d.status(); }
	void beginScene() override { m_d.beginScene(); }
	void endScene() override { m_d.endScene(); }
	void present() override { m_d.present(); }
	void setGammaRamp(const GammaRamp &r) override { m_d.setGammaRamp(r); }
	uint32_t availableTextureMemory() const override { return m_d.availableTextureMemory(); }
	void evictManagedResources() override { m_d.evictManagedResources(); }
	TextureHandle createTexture(const TextureDesc &d) override { return m_d.createTexture(d); }
	void destroyTexture(TextureHandle t) override { m_d.destroyTexture(t); }
	TextureDesc textureDesc(TextureHandle t) const override { return m_d.textureDesc(t); }
	uint32_t textureLevels(TextureHandle t) const override { return m_d.textureLevels(t); }
	Box levelExtent(TextureHandle t, uint32_t l) const override { return m_d.levelExtent(t, l); }
	LockedBox lockTexture(TextureHandle t, uint32_t l, uint32_t f, const Box *r, uint32_t fl) override { return m_d.lockTexture(t, l, f, r, fl); }
	void unlockTexture(TextureHandle t, uint32_t l, uint32_t f) override { m_d.unlockTexture(t, l, f); }
	bool copyTexture(TextureHandle s, uint32_t sl, const Rect *r, TextureHandle d, uint32_t dl, int32_t x, int32_t y) override { return m_d.copyTexture(s, sl, r, d, dl, x, y); }
	void setTextureLod(TextureHandle t, uint32_t l) override { m_d.setTextureLod(t, l); }
	BufferHandle createBuffer(const BufferDesc &d) override { return m_d.createBuffer(d); }
	void destroyBuffer(BufferHandle b) override { m_d.destroyBuffer(b); }
	BufferDesc bufferDesc(BufferHandle b) const override { return m_d.bufferDesc(b); }
	void *lockBuffer(BufferHandle b, uint32_t offset, uint32_t size, uint32_t flags) override
	{
		if ((flags & LOCK_READONLY) && (m_d.bufferDesc(b).usage & USAGE_WRITEONLY))
		{
			++readLocksRefused;
			return nullptr;
		}
		uint8_t *p = static_cast<uint8_t *>(m_d.lockBuffer(b, offset, size, flags));
		if (p && (flags & LOCK_DISCARD))
		{
			const uint32_t n = size ? size : m_d.bufferDesc(b).size - offset;
			for (uint32_t i = 0; i < n; ++i)
				p[i] = uint8_t(m_seed * 31 + i * 7);
		}
		return p;
	}
	void unlockBuffer(BufferHandle b) override { m_d.unlockBuffer(b); }
	ShaderHandle createVertexShader(const uint32_t *d, uint32_t dn, const uint32_t *f, uint32_t fn) override { return m_d.createVertexShader(d, dn, f, fn); }
	ShaderHandle createPixelShader(const uint32_t *f, uint32_t fn) override { return m_d.createPixelShader(f, fn); }
	void destroyShader(ShaderHandle s) override { m_d.destroyShader(s); }
	TextureHandle backBuffer() const override { return m_d.backBuffer(); }
	TextureHandle depthBuffer() const override { return m_d.depthBuffer(); }
	void setRenderTarget(TextureHandle c, TextureHandle d) override { m_d.setRenderTarget(c, d); }
	TextureHandle renderTarget() const override { return m_d.renderTarget(); }
	TextureHandle depthStencil() const override { return m_d.depthStencil(); }
	bool readPixels(TextureHandle t, uint8_t *p, uint32_t w, uint32_t h) override { return m_d.readPixels(t, p, w, h); }
	void setRenderState(RenderState s, uint32_t v) override { m_d.setRenderState(s, v); }
	uint32_t renderState(RenderState s) const override { return m_d.renderState(s); }
	void setTextureStageState(uint32_t st, TextureStageState s, uint32_t v) override { m_d.setTextureStageState(st, s, v); }
	uint32_t textureStageState(uint32_t st, TextureStageState s) const override { return m_d.textureStageState(st, s); }
	void setTexture(uint32_t st, TextureHandle t) override { m_d.setTexture(st, t); }
	void setTransform(TransformState s, const Matrix4 &m) override { m_d.setTransform(s, m); }
	Matrix4 transform(TransformState s) const override { return m_d.transform(s); }
	void setMaterial(const Material &m) override { m_d.setMaterial(m); }
	void setLight(uint32_t i, const Light &l) override { m_d.setLight(i, l); }
	void enableLight(uint32_t i, bool e) override { m_d.enableLight(i, e); }
	void setClipPlane(uint32_t i, const float p[4]) override { m_d.setClipPlane(i, p); }
	void setViewport(const Viewport &v) override { m_d.setViewport(v); }
	Viewport viewport() const override { return m_d.viewport(); }
	void setFvf(uint32_t f) override { m_d.setFvf(f); }
	void setVertexShader(ShaderHandle s) override { m_d.setVertexShader(s); }
	void setPixelShader(ShaderHandle s) override { m_d.setPixelShader(s); }
	void setVertexShaderConstants(uint32_t r, const float *d, uint32_t c) override { m_d.setVertexShaderConstants(r, d, c); }
	void setPixelShaderConstants(uint32_t r, const float *d, uint32_t c) override { m_d.setPixelShaderConstants(r, d, c); }
	void setStreamSource(uint32_t s, BufferHandle b, uint32_t st) override { m_d.setStreamSource(s, b, st); }
	void setIndices(BufferHandle b, uint32_t base) override { m_d.setIndices(b, base); }
	void clear(uint32_t f, uint32_t c, float z, uint32_t s, const Rect *r, uint32_t n) override { m_d.clear(f, c, z, s, r, n); }
	void drawPrimitive(PrimitiveType t, uint32_t s, uint32_t c) override { m_d.drawPrimitive(t, s, c); }
	void drawIndexedPrimitive(PrimitiveType t, uint32_t mi, uint32_t vc, uint32_t si, uint32_t c) override { m_d.drawIndexedPrimitive(t, mi, vc, si, c); }
	void drawPrimitiveUP(PrimitiveType t, uint32_t c, const void *v, uint32_t s) override { m_d.drawPrimitiveUP(t, c, v, s); }

private:
	Device &m_d;
	uint8_t m_seed;
};

struct RecordedRun { uint64_t stream; std::vector<DrawRecord> draws; std::vector<std::string> lines; uint32_t readLocksRefused; uint64_t image; };

/// A dynamic write-only vertex buffer filled through a DISCARD lock that
/// writes only the first triangle of the range it locks, drawn; then a reset,
/// a draw with nothing bound, a vertex shader destroyed while bound.
RecordedRun recordDynamic(uint8_t seed)
{
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(8, 8);
	GpuLikeTarget gpu(*sw, seed);
	Recorder rec(gpu);
	RecordedRun out = {};
	rec.setRenderState(RS_LIGHTING, 0);
	rec.setRenderState(RS_CULLMODE, CULL_NONE);
	diffuseOnly(rec);
	const BufferHandle vb = rec.createBuffer(BufferDesc{ BufferKind::Vertex, 6 * sizeof(TLVertex), USAGE_WRITEONLY | USAGE_DYNAMIC, kTL, POOL_DEFAULT });
	TLVertex *v = static_cast<TLVertex *>(rec.lockBuffer(vb, 0, 6 * sizeof(TLVertex), LOCK_DISCARD));
	if (v)
	{
		v[0] = TLVertex{ 0, 0, 0.5f, 1, 0xffff0000 };
		v[1] = TLVertex{ 8, 0, 0.5f, 1, 0xffff0000 };
		v[2] = TLVertex{ 0, 8, 0.5f, 1, 0xffff0000 };
	}
	rec.unlockBuffer(vb);
	rec.setFvf(kTL);
	rec.setStreamSource(0, vb, sizeof(TLVertex));
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	Image img = read(rec);
	out.image = imageHash(img.rgba.data(), img.w, img.h);
	// D3D8's Reset restores the default state: no FVF, no stream, no textures.
	const TextureHandle t = makeTexture(rec, 1, 1, { 0xffffffff });
	rec.setTexture(0, t);
	rec.reset(PresentParams{ 8, 8, FMT_A8R8G8B8, ZFMT_D24S8, true, 0, nullptr });
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	// A shader destroyed while bound is unbound.
	const uint32_t vs[] = { 0xfffe0101, 0x0000ffff };
	const ShaderHandle sh = rec.createVertexShader(kVsDecl, 3, vs, 2);
	rec.setFvf(kTL);
	rec.setVertexShader(sh);
	rec.destroyShader(sh);
	rec.setStreamSource(0, vb, sizeof(TLVertex));
	rec.drawPrimitive(PT_TRIANGLELIST, 0, 1);
	out.stream = rec.hash();
	out.draws = rec.draws();
	out.lines = rec.lines();
	out.readLocksRefused = gpu.readLocksRefused;
	return out;
}

void testRecorderTargets()
{
	std::printf("-- the recorder over a GPU-like target\n");
	const RecordedRun a = recordDynamic(1), b = recordDynamic(2);
	check(a.readLocksRefused == 0, "draw digests never read-lock the target (its write-only buffer refuses)");
	check(a.stream == b.stream, "a DISCARD lock's unwritten bytes do not reach the stream (two targets' stale bytes differ)");
	check(a.draws.size() == 3 && a.draws[0].geometryDigest != 0 && a.draws[0].geometryDigest == b.draws[0].geometryDigest,
		"the first draw's geometry digest is of the bytes written through the lock");
	check(a.image == b.image, "the device drew the written triangle the same way under both targets");
	if (a.draws.size() == 3)
	{
		const DrawRecord &r = a.draws[1];
		check(r.fvf == 0 && !r.textures[0].valid() && r.geometryDigest == 0, "after reset: the draw records no FVF, no texture, no geometry");
		bool streamCleared = false;
		for (const std::string &l : a.lines)
			streamCleared = streamCleared || (l.rfind("drawPrimitive", 0) == 0 && l.find("vb=#0 stride=0") != std::string::npos);
		check(streamCleared, "after reset: the draw line names no vertex buffer");
		check(!a.draws[2].vertexShader.valid() && a.draws[2].fvf == kTL, "a destroyed vertex shader is no longer recorded as bound");
	}
}

// The software device's transcendental functions (RenderBackend/DetMath.h):
// close to the C library's, and the same bits everywhere. The bit patterns
// below are this implementation's; a compiler that contracted or reordered
// its arithmetic, or a change to it, shows here before it shows in a pin.
void testDetMath()
{
	std::printf("-- deterministic log2, exp, pow, cos\n");
	auto ulps = [](float a, float b) {
		if (a == b)
			return 0.0;
		const float m = std::fabs(a) > std::fabs(b) ? std::fabs(a) : std::fabs(b);
		return double(std::fabs(a - b)) / double(std::nextafter(m, 2.0f * m + 1.0f) - m);
	};
	double worst[4] = { 0, 0, 0, 0 };
	for (int i = 1; i <= 4000; ++i)
	{
		const float x = float(i) * 0.0173f;
		worst[0] = std::max(worst[0], ulps(detmath::log2(x), std::log2(x)));
		worst[1] = std::max(worst[1], ulps(detmath::exp(-x * 0.02f), std::exp(-x * 0.02f)));
		const float b = float(i % 97) / 97.0f + 0.001f, e = float(i % 61) + 0.5f;
		worst[2] = std::max(worst[2], ulps(detmath::pow(b, e), std::pow(b, e)));
		worst[3] = std::max(worst[3], std::fabs(double(detmath::cos(x * 0.05f)) - double(std::cos(x * 0.05f))) / 0x1p-24);
	}
	std::printf("     worst against the C library: log2 %.2f ulp, exp %.2f ulp, pow %.2f ulp, cos %.2f * 2^-24\n", worst[0], worst[1],
		worst[2], worst[3]);
	check(worst[0] <= 1.0 && worst[1] <= 1.0 && worst[2] <= 2.0 && worst[3] <= 1.0, "within one float ulp of the C library (pow two)");
	check(detmath::log2(8.0f) == 3.0f && detmath::log2(1.0f) == 0.0f && detmath::exp2(-2.0f) == 0.25f && detmath::pow(0.0f, 3.0f) == 0.0f
		&& detmath::pow(0.5f, 0.0f) == 1.0f && detmath::cos(0.0f) == 1.0f, "exact cases");
	check(detmath::log2(0.0f) == -INFINITY && !(detmath::log2(-1.0f) == detmath::log2(-1.0f)) && detmath::exp(-200.0f) == 0.0f
		&& detmath::exp2(200.0f) == INFINITY, "edges: log2(0), log2(-1), underflow, overflow");
	const uint32_t got[6] = { bitsOf(detmath::log2(3.0f)), bitsOf(detmath::log2(0.3f)), bitsOf(detmath::exp(-0.7f)),
		bitsOf(detmath::pow(0.8f, 12.5f)), bitsOf(detmath::cos(0.3f)), bitsOf(detmath::cos(2.5f)) };
	const uint32_t pinned[6] = { 0x3fcae00d, 0xbfde54e3, 0x3efe406e, 0x3d7bc249, 0x3f7490ef, 0xbf4d17bf };
	bool same = true;
	for (int i = 0; i < 6; ++i)
	{
		std::printf("     %08x", got[i]);
		same = same && got[i] == pinned[i];
	}
	std::printf("\n");
	check(same, "the bit patterns at six arguments are the pinned ones");
	// cos beyond [-pi, pi] (batch 30): reduced by quadrant, near a zero of cos
	// at a large argument it is cosl rounded (batch 29's reduction by a
	// rounded 2 pi was 72.8 ulp off at -39086.125); any finite argument gives
	// a bounded result without undefined behaviour (5e29 converted k to an
	// integer type and overflowed; both gave inf or NaN).
	const float huge[4] = { detmath::cos(5.0e29f), detmath::cos(-5.0e29f), detmath::cos(3.4e38f), detmath::cos(1.0e7f) };
	bool bounded = true;
	for (float c : huge)
		bounded = bounded && c >= -1.0f && c <= 1.0f;
	check(detmath::cos(-39086.125f) == 0x1.855346p-22f && bounded, "cos at -39086.125 is cosl rounded; huge arguments stay in [-1, 1]");
}

// The caps fields the engine reads beyond the first set, and the one-DWORD
// SetVertexShader encoding (FVF codes and shader handles never collide).
void testCapsAndShaderCodes()
{
	std::printf("-- caps the engine reads, SetVertexShader codes\n");
	const Caps c = softwareDefaultCaps();
	const uint32_t filters = FILTERCAPS_MINFPOINT | FILTERCAPS_MINFLINEAR | FILTERCAPS_MIPFPOINT | FILTERCAPS_MIPFLINEAR
		| FILTERCAPS_MAGFPOINT | FILTERCAPS_MAGFLINEAR;
	check(c.textureFilterCaps == filters, "texture filter caps: point and linear min/mag/mip, no anisotropy (sampled as linear)");
	check(c.colorWriteEnable && !c.fullscreenGamma && !c.nPatches && c.maxTextureAspectRatio == 0 && c.wFog,
		"COLORWRITEENABLE yes, fullscreen gamma no (ignored), N-patches no, any aspect ratio, w fog");
	std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(4, 4);
	Recorder rec(*sw);
	const uint32_t vs[] = { 0xfffe0101, 0x0000ffff };
	ShaderHandle h[4];
	for (ShaderHandle &x : h)
		x = rec.createVertexShader(kVsDecl, 3, vs, 2);
	bool distinct = true;
	for (const ShaderHandle &x : h)
		distinct = distinct && isVertexShaderCode(vertexShaderCode(x)) && vertexShaderFromCode(vertexShaderCode(x)) == x
			&& vertexShaderCode(x) != FVF_XYZ && vertexShaderCode(x) != FVF_XYZRHW && !isVertexShaderCode(x.id & ~1u);
	check(h[1].id == 2 && h[3].id == 4 && distinct,
		"handles 2 and 4 (= FVF_XYZ, FVF_XYZRHW as integers) encode as odd codes that no FVF equals, and decode back");
	setVertexShaderCode(rec, vertexShaderCode(h[1]));
	rec.drawPrimitiveUP(PT_TRIANGLELIST, 1, nullptr, 0);
	setVertexShaderCode(rec, FVF_XYZ | FVF_DIFFUSE);
	rec.drawPrimitiveUP(PT_TRIANGLELIST, 1, nullptr, 0);
	check(rec.draws().size() == 2 && rec.draws()[0].vertexShader == h[1] && rec.draws()[1].fvf == (FVF_XYZ | FVF_DIFFUSE)
		&& !rec.draws()[1].vertexShader.valid(), "setVertexShaderCode routes a shader code to setVertexShader, an FVF to setFvf");
}

std::map<std::string, std::pair<std::string, std::string>> loadGolden(const std::string &path)
{
	std::map<std::string, std::pair<std::string, std::string>> out;
	std::ifstream in(path);
	std::string line;
	while (std::getline(in, line))
	{
		if (line.empty() || line[0] == '#')
			continue;
		std::istringstream ss(line);
		std::string name, image, stream;
		if (ss >> name >> image >> stream)
			out[name] = { image, stream };
	}
	return out;
}

std::string hex(uint64_t v)
{
	char b[20];
	std::snprintf(b, sizeof(b), "%016llx", (unsigned long long)v);
	return b;
}

void testRecorderAndGolden(const std::string &goldenPath, const std::string &outDir, bool update)
{
	std::printf("-- recorder determinism and the composite scene\n");
	uint64_t imageHashes[2], streamHashes[2];
	size_t lineCounts[2];
	Image img;
	std::vector<DrawRecord> draws;
	SoftwareStats stats = {};
	for (int run = 0; run < 2; ++run)
	{
		std::unique_ptr<SoftwareDevice> sw = createSoftwareDevice(16, 16);
		Recorder rec(*sw);
		composite(rec);
		img = read(rec);
		imageHashes[run] = imageHash(img.rgba.data(), img.w, img.h);
		streamHashes[run] = rec.hash();
		lineCounts[run] = rec.lines().size();
		if (run == 0)
		{
			draws = rec.draws();
			stats = sw->stats();
			// Links planted at the output names (a symbolic link and a hard
			// link to files elsewhere) are replaced, never written through.
			const std::string victimS = outDir + "/composite.victim-symlink", victimH = outDir + "/composite.victim-hardlink";
			const std::string stream = outDir + "/composite.stream.txt", ppm = outDir + "/composite.ppm";
			for (const std::string &f : { victimS, victimH, stream, ppm })
				std::remove(f.c_str());
			std::ofstream(victimS) << "must not change\n";
			std::ofstream(victimH) << "must not change\n";
			const bool planted = symlink(victimS.c_str(), stream.c_str()) == 0 && link(victimH.c_str(), ppm.c_str()) == 0;
			check(planted, "links planted at composite.stream.txt (symbolic) and composite.ppm (hard)");
			check(rec.write(stream.c_str()), "the stream is written");
			check(writePpm(ppm.c_str(), img.rgba.data(), img.w, img.h), "the image is written");
			auto content = [](const std::string &f) { std::ifstream in(f); std::stringstream ss; ss << in.rdbuf(); return ss.str(); };
			struct stat sv = {}, pv = {};
			check(content(victimS) == "must not change\n" && content(victimH) == "must not change\n"
				&& lstat(stream.c_str(), &sv) == 0 && S_ISREG(sv.st_mode) && lstat(ppm.c_str(), &pv) == 0 && S_ISREG(pv.st_mode)
				&& pv.st_nlink == 1, "nothing is written through them: the outputs are new plain files");
			std::remove(victimS.c_str());
			std::remove(victimH.c_str());
		}
	}
	check(imageHashes[0] == imageHashes[1] && streamHashes[0] == streamHashes[1] && lineCounts[0] == lineCounts[1],
		"two runs give the same image and the same command stream");
	check(draws.size() == 4, "four draws recorded");
	if (draws.size() == 4)
	{
		check(draws[0].indexed && draws[0].type == PT_TRIANGLELIST && draws[0].primitiveCount == 2 && draws[0].fvf == kL
			&& draws[0].textures[0].valid() && draws[0].renderStates[RS_FOGENABLE] == 1 && draws[0].renderStates[RS_LIGHTING] == 1,
			"draw 0: indexed lit textured fogged floor");
		check(draws[1].userPointer && draws[1].renderStates[RS_COLORWRITEENABLE] == 0 && draws[1].renderStates[RS_STENCILPASS] == STENCILOP_REPLACE,
			"draw 1: the stencil mask, color writes off");
		check(draws[2].renderStates[RS_STENCILFUNC] == CMP_EQUAL && draws[2].stageStates[0][TSS_COLOROP] == TOP_SELECTARG2,
			"draw 2: blended through the mask");
		check(draws[3].renderStates[RS_ALPHATESTENABLE] == 1 && draws[3].fvf == kTLT, "draw 3: the alpha-tested cutout");
		check(draws[0].stateDigest != draws[1].stateDigest && draws[1].stateDigest != draws[2].stateDigest, "state digests tell the draws apart");
	}
	check(stats.unsupportedDraws == 0 && stats.unsupportedStates == 0, "nothing in the scene is outside the emulated set");
	std::printf("     stats: %u draws, %u triangles rasterized, %u pixels shaded, %u written\n", stats.draws,
		stats.trianglesRasterized, stats.pixelsShaded, stats.pixelsWritten);
	// Spot checks of the composite itself.
	check(img.at(2, 2) == 0xff203040, "the background keeps the clear color");
	uint32_t ringPixels = 0;
	for (uint32_t y = 4; y < 36; ++y)
		for (uint32_t x = 60; x < 92; ++x)
			ringPixels += (img.at(x, y) & 0x00ffffff) == 0x00ffd040;
	check(ringPixels > 200 && img.at(76, 20) != 0xffffd040, "the cutout ring is drawn and its center is cut out");

	const std::string ppm = outDir + "/composite.ppm";
	const std::string image = hex(imageHashes[0]), stream = hex(streamHashes[0]);
	std::printf("     composite: image %s stream %s (%s)\n", image.c_str(), stream.c_str(), ppm.c_str());
	auto golden = loadGolden(goldenPath);
	if (update)
	{
		std::vector<std::string> keep;
		std::ifstream in(goldenPath);
		std::string line;
		while (std::getline(in, line))
			if (line.rfind("composite ", 0) != 0)
				keep.push_back(line);
		std::ofstream out(goldenPath);
		for (const std::string &l : keep)
			out << l << "\n";
		out << "composite " << image << " " << stream << "\n";
		std::printf("     updated %s\n", goldenPath.c_str());
		return;
	}
	auto it = golden.find("composite");
	check(it != golden.end(), "the golden file pins the composite");
	if (it != golden.end())
	{
		check(it->second.first == image, "composite image hash equals the pin");
		check(it->second.second == stream, "composite command stream hash equals the pin");
	}
}

} // namespace

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	std::string golden, out = ".", doc;
	bool update = false;
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--golden") == 0 && i + 1 < argc)
			golden = argv[++i];
		else if (std::strcmp(argv[i], "--doc") == 0 && i + 1 < argc)
			doc = argv[++i];
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			out = argv[++i];
		else if (std::strcmp(argv[i], "--update") == 0)
			update = true;
	}
	for (int i = 1; i + 1 < argc; ++i)
		if (std::strcmp(argv[i], "--hostile") == 0)
		{
			testHostileArguments(argv[i + 1]);
			std::printf("%s (%d checks, %d skipped, %d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_checks, s_skipped, s_failures);
			return s_failures == 0 ? 0 : 1;
		}
	if (golden.empty())
	{
		std::printf("usage: native_render_backend_test --golden FILE --out DIR [--update]\n");
		return 2;
	}
	testDetMath();
	testFillRule();
	testInterpolation();
	testTexturing();
	testCombiner();
	testBlendAlphaDepthStencil();
	testCullAndClip();
	testLightingAndFog();
	testMipmapsAndTransforms();
	testHostileArguments(nullptr);
	testRecorderTargets();
	testCapsAndShaderCodes();
	testRecorderAndGolden(golden, out, update);
	// The design document states the number of checks: it must be this
	// run's (the same in every build: a skipped check counts).
	if (!doc.empty())
	{
		std::ifstream f(doc);
		std::stringstream text;
		text << f.rdbuf();
		char stated[160];
		std::snprintf(stated, sizeof(stated), "`native_render_backend` (`Tests/Native/render_backend.cpp`): %d checks", s_checks + 1);
		std::printf("     the document should say: %s\n", stated);
		check(f.is_open() && text.str().find(stated) != std::string::npos, "the design document states this test's number of checks");
	}
	std::printf("%s (%d checks, %d skipped, %d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_checks, s_skipped, s_failures);
	return s_failures == 0 ? 0 : 1;
}
