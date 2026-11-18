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

// Scenes and helpers the render backend tests share (render_backend.cpp,
// render_backend_gl.cpp): vertex layouts, quads, textures, the projection,
// and the composite scene whose image and command stream are pinned
// (Data/render_backend_golden.txt). Included by one unit each, after
// "RenderBackend/Recorder.h" and "using namespace rb".

#pragma once

#include <cstdio>
#include <cstring>
#include <vector>

namespace
{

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

/// MAXMIPLEVEL and SetLOD: a 64x64 texture whose level k is kMipColors[k],
/// point-sampled (MIPFILTER as given) on quads of 64, 32, 16 and 8 pixels at x
/// = 0, 64, 96, 112 of a 128x64 target: computed levels 0, 1, 2 and 3 (exact
/// powers of two: no rounding tie). STAGES copies of stage 0 (stage s > 0
/// adds its sample to CURRENT with MAXMIPLEVEL maxMip[s]).
const uint32_t kMipColors[7] = { 0xff800000, 0xff008000, 0xff000080, 0xff404000, 0xff400040, 0xff004040, 0xff202020 };
const uint32_t kMipLadderX[4] = { 0, 64, 96, 112 };
TextureHandle drawMipLadder(Device &d, uint32_t lod, const uint32_t *maxMip, uint32_t stages, uint32_t mipFilter)
{
	std::vector<uint32_t> level0(64 * 64, kMipColors[0]);
	const TextureHandle t = makeTexture(d, 64, 64, level0, 0);
	for (uint32_t l = 1; l < 7; ++l)
		fillLevel(d, t, l, kMipColors[l]);
	d.setTextureLod(t, lod);
	for (uint32_t s = 0; s < stages; ++s)
	{
		d.setTexture(s, t);
		d.setTextureStageState(s, TSS_COLOROP, s ? TOP_ADD : TOP_SELECTARG1);
		d.setTextureStageState(s, TSS_COLORARG1, TA_TEXTURE);
		d.setTextureStageState(s, TSS_COLORARG2, TA_CURRENT);
		d.setTextureStageState(s, TSS_ALPHAOP, TOP_SELECTARG1);
		d.setTextureStageState(s, TSS_ALPHAARG1, TA_DIFFUSE);
		d.setTextureStageState(s, TSS_MIPFILTER, mipFilter);
		d.setTextureStageState(s, TSS_MAXMIPLEVEL, maxMip[s]);
		d.setTextureStageState(s, TSS_TEXCOORDINDEX, 0);
	}
	for (int q = 0; q < 4; ++q)
	{
		const float x = float(kMipLadderX[q]), size = float(64 >> q);
		quadTLT(d, x - 0.5f, -0.5f, x + size - 0.5f, size - 0.5f, 0xffffffff);
	}
	return t;
}

/// The colour of levels A (stage 0) plus B (stage 1, -1: none), saturated.
uint32_t mipSum(int a, int b)
{
	uint32_t out = 0xff000000;
	for (int shift = 0; shift < 24; shift += 8)
	{
		uint32_t c = (kMipColors[a] >> shift & 0xff) + (b >= 0 ? (kMipColors[b] >> shift & 0xff) : 0);
		out |= std::min(c, 255u) << shift;
	}
	return out;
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

// The composite scene: perspective, lighting, a mipmapped bilinear checker, an
// indexed vertex and index buffer, fog, a blended overlay, an alpha-tested
// cutout and a stencil mask, through the recorder.
// NUDGEU, NUDGEV (default 0, the pinned scene) move the cutout's texture
// coordinates by that much: render_backend_gl.cpp's tie analysis.
void composite(Device &d, float nudgeU = 0.0f, float nudgeV = 0.0f)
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
	quadTLT(d, 60.0f, 4.0f, 92.0f, 36.0f, 0xffffffff, nudgeU, nudgeV, 1.0f + nudgeU, 1.0f + nudgeV);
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

} // namespace
