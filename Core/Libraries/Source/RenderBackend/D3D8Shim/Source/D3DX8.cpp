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

// D3DX 8 over the shim's D3D8 interfaces: the functions the engine calls
// (D3DXCreateTexture, D3DXCreateCubeTexture, D3DXCreateVolumeTexture,
// D3DXCreateTextureFromFileExA, D3DXFilterTexture, D3DXLoadSurfaceFromSurface,
// D3DXGetFVFVertexSize, D3DXGetErrorStringA; D3DXAssembleShader is in
// D3DXAssemble.cpp) and D3DXCheckTextureRequirements, which the creation
// functions use as D3DX does. D3DX is a CPU library over D3D8: everything
// here goes through the public interfaces (CreateTexture, LockRect, ...), so
// D3D8's rules (lockable pools, formats) apply to it as to the engine.
//
// Texels are converted through rb's decoders (every rb::Format, the DX8
// SDK's DXT palettes) and this file's encoders (every rb::Format but the
// palettized P8 / A8P8: uncompressed formats round to nearest; DXT blocks
// take the bounding box of their colors as endpoints, DXT1 the three-color
// mode for blocks with alpha below one half, DXT5 the eight-alpha mode).
// Filters: D3DX_FILTER_POINT samples the nearest texel; LINEAR, TRIANGLE and
// BOX (and D3DX_DEFAULT) average each destination texel's footprint; the
// MIRROR and DITHER flags are not applied. D3DX's own encoder and filters
// differ in the low bits; nothing pinned depends on them.

#include "Device8.h"

#include "Texels.h"
#include "d3dx8.h"

#include <algorithm>
#include <filesystem>
#include <cmath>
#include <cstdio>
#include <new>
#include <stdexcept>
#include <string>

namespace d3d8shim
{

namespace
{

using Texels = std::vector<rb::Texel>;

uint32_t quantize(float v, unsigned bits)
{
	const float c = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
	return uint32_t(std::lround(c * float((1u << bits) - 1)));
}

int32_t quantizeSigned(float v, int maxValue)
{
	const float c = v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v);
	return int32_t(std::lround(c * float(maxValue)));
}

void put16(uint8_t *p, uint32_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
void put32(uint8_t *p, uint32_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24); }

/// One texel of an uncompressed FORMAT; false for formats without an encoder.
bool encodeTexelAny(rb::Format f, const float *c, uint8_t *p)
{
	const float r = c[0], g = c[1], b = c[2], a = c[3];
	switch (f)
	{
	case rb::FMT_R8G8B8: p[0] = uint8_t(quantize(b, 8)); p[1] = uint8_t(quantize(g, 8)); p[2] = uint8_t(quantize(r, 8)); return true;
	case rb::FMT_A8R8G8B8: put32(p, (quantize(a, 8) << 24) | (quantize(r, 8) << 16) | (quantize(g, 8) << 8) | quantize(b, 8)); return true;
	case rb::FMT_X8R8G8B8: put32(p, 0xff000000u | (quantize(r, 8) << 16) | (quantize(g, 8) << 8) | quantize(b, 8)); return true;
	case rb::FMT_R5G6B5: put16(p, (quantize(r, 5) << 11) | (quantize(g, 6) << 5) | quantize(b, 5)); return true;
	case rb::FMT_X1R5G5B5: put16(p, 0x8000u | (quantize(r, 5) << 10) | (quantize(g, 5) << 5) | quantize(b, 5)); return true;
	case rb::FMT_A1R5G5B5: put16(p, (quantize(a, 1) << 15) | (quantize(r, 5) << 10) | (quantize(g, 5) << 5) | quantize(b, 5)); return true;
	case rb::FMT_A4R4G4B4: put16(p, (quantize(a, 4) << 12) | (quantize(r, 4) << 8) | (quantize(g, 4) << 4) | quantize(b, 4)); return true;
	case rb::FMT_X4R4G4B4: put16(p, 0xf000u | (quantize(r, 4) << 8) | (quantize(g, 4) << 4) | quantize(b, 4)); return true;
	case rb::FMT_R3G3B2: p[0] = uint8_t((quantize(r, 3) << 5) | (quantize(g, 3) << 2) | quantize(b, 2)); return true;
	case rb::FMT_A8R3G3B2: p[0] = uint8_t((quantize(r, 3) << 5) | (quantize(g, 3) << 2) | quantize(b, 2)); p[1] = uint8_t(quantize(a, 8)); return true;
	case rb::FMT_A8: p[0] = uint8_t(quantize(a, 8)); return true;
	// Luminance from the red channel (rb decodes L into R, G and B alike).
	case rb::FMT_L8: p[0] = uint8_t(quantize(r, 8)); return true;
	case rb::FMT_A8L8: p[0] = uint8_t(quantize(r, 8)); p[1] = uint8_t(quantize(a, 8)); return true;
	case rb::FMT_A4L4: p[0] = uint8_t((quantize(a, 4) << 4) | quantize(r, 4)); return true;
	// Bump formats: du, dv signed in R, G; luminance in B (rb's decoding).
	case rb::FMT_U8V8: p[0] = uint8_t(int8_t(quantizeSigned(r, 127))); p[1] = uint8_t(int8_t(quantizeSigned(g, 127))); return true;
	case rb::FMT_L6V5U5:
		put16(p, (uint32_t(quantizeSigned(r, 15)) & 31) | ((uint32_t(quantizeSigned(g, 15)) & 31) << 5) | (quantize(b, 6) << 10));
		return true;
	case rb::FMT_X8L8V8U8:
		p[0] = uint8_t(int8_t(quantizeSigned(r, 127)));
		p[1] = uint8_t(int8_t(quantizeSigned(g, 127)));
		p[2] = uint8_t(quantize(b, 8));
		p[3] = 0xff;
		return true;
	default:
		return false;	// P8, A8P8 (no palettes), the DXT formats (blocks)
	}
}

/// The 8-bit color of a 565 endpoint, widened by bit replication (rb's rule).
void widen565(uint32_t c, int out[3])
{
	const uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
	out[0] = int((r << 3) | (r >> 2));
	out[1] = int((g << 2) | (g >> 4));
	out[2] = int((b << 3) | (b >> 2));
}

/// The color half of a DXT block from 16 texels (bounding-box endpoints).
void encodeColorBlock(const float px[16][4], bool dxt1, uint8_t *out)
{
	bool transparent = false;
	float lo[3] = { 1, 1, 1 }, hi[3] = { 0, 0, 0 };
	for (int i = 0; i < 16; ++i)
	{
		if (dxt1 && px[i][3] < 0.5f)
		{
			transparent = true;
			continue;
		}
		for (int k = 0; k < 3; ++k)
			lo[k] = std::min(lo[k], px[i][k]), hi[k] = std::max(hi[k], px[i][k]);
	}
	if (lo[0] > hi[0])	// every texel transparent
		lo[0] = lo[1] = lo[2] = hi[0] = hi[1] = hi[2] = 0;
	uint32_t c0 = (quantize(hi[0], 5) << 11) | (quantize(hi[1], 6) << 5) | quantize(hi[2], 5);
	uint32_t c1 = (quantize(lo[0], 5) << 11) | (quantize(lo[1], 6) << 5) | quantize(lo[2], 5);
	// Four colors need c0 > c1, three colors (DXT1 with transparency) c0 <= c1.
	if (transparent ? c0 > c1 : c0 < c1)
		std::swap(c0, c1);
	int e0[3], e1[3], pal[4][3];
	widen565(c0, e0);
	widen565(c1, e1);
	const bool four = !dxt1 || c0 > c1;
	for (int k = 0; k < 3; ++k)
	{
		pal[0][k] = e0[k];
		pal[1][k] = e1[k];
		pal[2][k] = four ? (2 * e0[k] + e1[k] + 1) / 3 : (e0[k] + e1[k]) / 2;
		pal[3][k] = four ? (e0[k] + 2 * e1[k] + 1) / 3 : 0;
	}
	uint32_t indices = 0;
	for (int i = 0; i < 16; ++i)
	{
		int best = 0;
		if (!four && px[i][3] < 0.5f)
			best = 3;
		else
		{
			long bestDist = -1;
			for (int j = 0; j < (four ? 4 : 3); ++j)
			{
				long d = 0;
				for (int k = 0; k < 3; ++k)
				{
					const long diff = long(std::lround(px[i][k] * 255.0f)) - pal[j][k];
					d += diff * diff;
				}
				if (bestDist < 0 || d < bestDist)
					bestDist = d, best = j;
			}
		}
		indices |= uint32_t(best) << (2 * i);
	}
	put16(out, c0);
	put16(out + 2, c1);
	put32(out + 4, indices);
}

void encodeDxtBlock(rb::Format f, const float px[16][4], uint8_t *out)
{
	if (f == rb::FMT_DXT1)
	{
		encodeColorBlock(px, true, out);
		return;
	}
	if (f == rb::FMT_DXT2 || f == rb::FMT_DXT3)
	{
		uint64_t alpha = 0;
		for (int i = 0; i < 16; ++i)
			alpha |= uint64_t(quantize(px[i][3], 4)) << (4 * i);
		for (int i = 0; i < 8; ++i)
			out[i] = uint8_t(alpha >> (8 * i));
	}
	else	// DXT4, DXT5: the eight-alpha mode, a0 > a1
	{
		uint32_t a0 = 0, a1 = 255;
		for (int i = 0; i < 16; ++i)
		{
			const uint32_t a = quantize(px[i][3], 8);
			a0 = std::max(a0, a), a1 = std::min(a1, a);
		}
		uint32_t pal[8] = { a0, a1 };
		for (int i = 1; i <= 6; ++i)
			pal[i + 1] = ((7 - i) * a0 + i * a1 + 3) / 7;
		uint64_t bits = 0;
		for (int i = 0; i < 16; ++i)
		{
			const int a = int(quantize(px[i][3], 8));
			int best = 0;
			for (int j = 1; j < (a0 > a1 ? 8 : 1); ++j)
				if (std::abs(int(pal[j]) - a) < std::abs(int(pal[best]) - a))
					best = j;
			bits |= uint64_t(best) << (3 * i);
		}
		out[0] = uint8_t(a0);
		out[1] = uint8_t(a1);
		for (int i = 0; i < 6; ++i)
			out[2 + i] = uint8_t(bits >> (8 * i));
	}
	encodeColorBlock(px, false, out + 8);
}

/// Encodes W x H texels into a level of FORMAT at DST (rows PITCH apart:
/// block rows for DXT). False for a format without an encoder.
bool encodeLevel(rb::Format f, const rb::Texel *src, uint32_t w, uint32_t h, uint8_t *dst, uint32_t pitch)
{
	if (rb::formatIsCompressed(f))
	{
		for (uint32_t by = 0; by < (h + 3) / 4; ++by)
			for (uint32_t bx = 0; bx < (w + 3) / 4; ++bx)
			{
				float px[16][4];
				for (uint32_t i = 0; i < 16; ++i)
				{
					// Texels past the edge repeat the last row / column.
					const uint32_t x = std::min(bx * 4 + i % 4, w - 1), y = std::min(by * 4 + i / 4, h - 1);
					std::memcpy(px[i], src[size_t(y) * w + x].c, sizeof(px[i]));
				}
				encodeDxtBlock(f, px, dst + size_t(by) * pitch + size_t(bx) * rb::formatBytes(f));
			}
		return true;
	}
	const unsigned bytes = rb::formatBytes(f);
	for (uint32_t y = 0; y < h; ++y)
		for (uint32_t x = 0; x < w; ++x)
			if (!encodeTexelAny(f, src[size_t(y) * w + x].c, dst + size_t(y) * pitch + size_t(x) * bytes))
				return false;
	return true;
}

bool canEncodeFormat(rb::Format f)
{
	return f != rb::FMT_UNKNOWN && f < rb::FMT_COUNT && f != rb::FMT_P8 && f != rb::FMT_A8P8;
}

/// Resamples SRC (SW x SH) to DW x DH: POINT the nearest texel, else the
/// average of each destination texel's footprint (at least one texel).
Texels resample(const Texels &src, uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh, bool point)
{
	Texels out(size_t(dw) * dh);
	for (uint32_t y = 0; y < dh; ++y)
	{
		const uint32_t y0 = uint32_t(uint64_t(y) * sh / dh), y1 = std::max(y0 + 1, uint32_t(uint64_t(y + 1) * sh / dh));
		for (uint32_t x = 0; x < dw; ++x)
		{
			const uint32_t x0 = uint32_t(uint64_t(x) * sw / dw), x1 = std::max(x0 + 1, uint32_t(uint64_t(x + 1) * sw / dw));
			rb::Texel &t = out[size_t(y) * dw + x];
			if (point)
			{
				const uint32_t px = uint32_t((uint64_t(2 * x + 1) * sw) / (2 * uint64_t(dw)));
				const uint32_t py = uint32_t((uint64_t(2 * y + 1) * sh) / (2 * uint64_t(dh)));
				t = src[size_t(std::min(py, sh - 1)) * sw + std::min(px, sw - 1)];
				continue;
			}
			double acc[4] = { 0, 0, 0, 0 };
			for (uint32_t yy = y0; yy < std::min(y1, sh); ++yy)
				for (uint32_t xx = x0; xx < std::min(x1, sw); ++xx)
					for (int k = 0; k < 4; ++k)
						acc[k] += src[size_t(yy) * sw + xx].c[k];
			const double n = double(std::min(y1, sh) - y0) * double(std::min(x1, sw) - x0);
			for (int k = 0; k < 4; ++k)
				t.c[k] = float(acc[k] / n);
		}
	}
	return out;
}

/// A surface's whole level, decoded (locked read-only).
HRESULT readSurface(IDirect3DSurface8 *s, Texels &out, uint32_t &w, uint32_t &h)
{
	D3DSURFACE_DESC desc;
	if (FAILED(s->GetDesc(&desc)))
		return D3DERR_INVALIDCALL;
	const rb::Format f = toRbFormat(desc.Format);
	if (f == rb::FMT_UNKNOWN)
		return D3DERR_INVALIDCALL;
	// Allocated before the lock: an allocation failure (an exception) leaves
	// no level locked.
	w = desc.Width, h = desc.Height;
	out.resize(size_t(w) * h);
	D3DLOCKED_RECT lr;
	if (FAILED(s->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
		return D3DERR_INVALIDCALL;
	rb::decodeLevel(f, static_cast<const uint8_t *>(lr.pBits), uint32_t(lr.Pitch), w, h, out.data());
	s->UnlockRect();
	return D3D_OK;
}

/// Writes W x H texels over a surface's whole level.
HRESULT writeSurface(IDirect3DSurface8 *s, const Texels &in, uint32_t w, uint32_t h)
{
	D3DSURFACE_DESC desc;
	if (FAILED(s->GetDesc(&desc)) || desc.Width != w || desc.Height != h)
		return D3DERR_INVALIDCALL;
	const rb::Format f = toRbFormat(desc.Format);
	if (!canEncodeFormat(f))
		return D3DERR_INVALIDCALL;
	D3DLOCKED_RECT lr;
	if (FAILED(s->LockRect(&lr, nullptr, 0)))
		return D3DERR_INVALIDCALL;
	encodeLevel(f, in.data(), w, h, static_cast<uint8_t *>(lr.pBits), uint32_t(lr.Pitch));
	s->UnlockRect();
	return D3D_OK;
}

/// D3DX's color key: texels equal to KEY (compared as A8R8G8B8) become
/// transparent black.
void applyColorKey(Texels &t, D3DCOLOR key)
{
	if (!key)
		return;
	for (rb::Texel &x : t)
	{
		const uint32_t argb = (quantize(x.c[3], 8) << 24) | (quantize(x.c[0], 8) << 16) | (quantize(x.c[1], 8) << 8)
			| quantize(x.c[2], 8);
		if (argb == key)
			x.c[0] = x.c[1] = x.c[2] = x.c[3] = 0.0f;
	}
}

bool pointFilter(DWORD filter) { return (filter & 0xffff) == D3DX_FILTER_POINT; }

/// The closest format the device supports for USAGE (D3DX's fallback): a
/// format with alpha keeps alpha, a bump format stays a bump format.
D3DFORMAT closestFormat(Device8 *device, D3DFORMAT format, DWORD usage, rb::TextureType type)
{
	auto ok = [&](D3DFORMAT f) {
		const rb::Format r = toRbFormat(f);
		return r != rb::FMT_UNKNOWN && device->backend().supportsFormat(r, usage & D3DUSAGE_RENDERTARGET, type);
	};
	if (format == D3DFMT_UNKNOWN || format == D3DFORMAT(D3DX_DEFAULT))
		format = D3DFMT_A8R8G8B8;
	if (ok(format))
		return format;
	static const D3DFORMAT alpha[] = { D3DFMT_A8R8G8B8, D3DFMT_A4R4G4B4, D3DFMT_A1R5G5B5 };
	static const D3DFORMAT bump[] = { D3DFMT_X8L8V8U8, D3DFMT_V8U8, D3DFMT_L6V5U5 };
	static const D3DFORMAT plain[] = { D3DFMT_X8R8G8B8, D3DFMT_R5G6B5, D3DFMT_X1R5G5B5, D3DFMT_A8R8G8B8 };
	const rb::Format r = toRbFormat(format);
	const bool isBump = format == D3DFMT_V8U8 || format == D3DFMT_L6V5U5 || format == D3DFMT_X8L8V8U8
		|| format == D3DFMT_Q8W8V8U8 || format == D3DFMT_V16U16 || format == D3DFMT_W11V11U10;
	const bool hasAlpha = (r != rb::FMT_UNKNOWN && rb::formatHasAlpha(r)) || format == D3DFMT_A2B10G10R10
		|| format == D3DFMT_A2W10V10U10;
	if (isBump)
	{
		for (D3DFORMAT f : bump)
			if (ok(f))
				return f;
	}
	else if (hasAlpha)
	{
		for (D3DFORMAT f : alpha)
			if (ok(f))
				return f;
	}
	for (D3DFORMAT f : plain)
		if (ok(f))
			return f;
	return D3DFMT_UNKNOWN;
}

Device8 *shimDevice(LPDIRECT3DDEVICE8 device)
{
	return static_cast<Device8 *>(device);
}

UINT fullChain(UINT w, UINT h, UINT d)
{
	UINT n = 1;
	while (w > 1 || h > 1 || d > 1)
		w = std::max(1u, w / 2), h = std::max(1u, h / 2), d = std::max(1u, d / 2), ++n;
	return n;
}

HRESULT checkRequirements(LPDIRECT3DDEVICE8 device, UINT *width, UINT *height, UINT *depth, UINT *levels, DWORD usage,
	D3DFORMAT *format, rb::TextureType type)
{
	if (!device)
		return D3DERR_INVALIDCALL;
	Device8 *d = shimDevice(device);
	const rb::Caps &c = d->caps();
	UINT w = width ? *width : 256, h = height ? *height : 256, z = depth ? *depth : 1;
	if (w == 0 || w == D3DX_DEFAULT)
		w = 256;
	if (h == 0 || h == D3DX_DEFAULT)
		h = 256;
	if (z == 0 || z == D3DX_DEFAULT)
		z = 1;
	const UINT maxW = type == rb::TextureType::Volume ? c.maxVolumeExtent : c.maxTextureWidth;
	const UINT maxH = type == rb::TextureType::Volume ? c.maxVolumeExtent : c.maxTextureHeight;
	w = std::min(w, maxW), h = std::min(h, maxH), z = std::min(z, type == rb::TextureType::Volume ? c.maxVolumeExtent : 1u);
	if (type == rb::TextureType::Cube)
		w = h = std::min(w, h);	// square, within both limits (the caps' may differ)
	if (format)
	{
		const D3DFORMAT f = closestFormat(d, *format, usage, type);
		if (f == D3DFMT_UNKNOWN)
			return D3DERR_NOTAVAILABLE;
		*format = f;
	}
	const UINT full = fullChain(w, h, z);
	if (levels)
		*levels = (*levels == 0 || *levels == D3DX_DEFAULT) ? full : std::min(*levels, full);
	if (usage & D3DUSAGE_RENDERTARGET)
	{
		if (levels)
			*levels = 1;
	}
	if (width)
		*width = w;
	if (height)
		*height = h;
	if (depth)
		*depth = z;
	return D3D_OK;
}

/// Filters level L of a 2D or cube texture's FACE from level L - 1.
/// Releases what it holds when it goes (an exception included).
template <typename T> struct Held
{
	T *p = nullptr;
	Held() = default;
	Held(const Held &) = delete;
	Held &operator=(const Held &) = delete;
	~Held()
	{
		if (p)
			p->Release();
	}
	T *release()
	{
		T *q = p;
		p = nullptr;
		return q;
	}
};

HRESULT filterSurfaceLevel(IDirect3DBaseTexture8 *base, D3DRESOURCETYPE type, UINT face, UINT level, bool point)
{
	Held<IDirect3DSurface8> heldSrc, heldDst;
	IDirect3DSurface8 *&src = heldSrc.p, *&dst = heldDst.p;
	HRESULT hr;
	if (type == D3DRTYPE_TEXTURE)
	{
		IDirect3DTexture8 *t = static_cast<IDirect3DTexture8 *>(base);
		hr = t->GetSurfaceLevel(level - 1, &src);
		if (SUCCEEDED(hr))
			hr = t->GetSurfaceLevel(level, &dst);
	}
	else
	{
		IDirect3DCubeTexture8 *t = static_cast<IDirect3DCubeTexture8 *>(base);
		hr = t->GetCubeMapSurface(D3DCUBEMAP_FACES(face), level - 1, &src);
		if (SUCCEEDED(hr))
			hr = t->GetCubeMapSurface(D3DCUBEMAP_FACES(face), level, &dst);
	}
	if (SUCCEEDED(hr))
	{
		Texels in;
		uint32_t sw = 0, sh = 0;
		hr = readSurface(src, in, sw, sh);
		D3DSURFACE_DESC dd;
		if (SUCCEEDED(hr))
			hr = dst->GetDesc(&dd);
		if (SUCCEEDED(hr))
			hr = writeSurface(dst, resample(in, sw, sh, dd.Width, dd.Height, point), dd.Width, dd.Height);
	}
	return hr;
}

HRESULT filterVolumeLevel(IDirect3DVolumeTexture8 *t, UINT level, bool point)
{
	D3DVOLUME_DESC sd, dd;
	if (FAILED(t->GetLevelDesc(level - 1, &sd)) || FAILED(t->GetLevelDesc(level, &dd)))
		return D3DERR_INVALIDCALL;
	const rb::Format f = toRbFormat(sd.Format);
	if (!canEncodeFormat(f))
		return D3DERR_INVALIDCALL;
	// Every allocation happens while no level is locked: an allocation
	// failure (an exception) leaves both levels unlocked.
	std::vector<Texels> slices(sd.Depth, Texels(size_t(sd.Width) * sd.Height));
	D3DLOCKED_BOX lb;
	if (FAILED(t->LockBox(level - 1, &lb, nullptr, D3DLOCK_READONLY)))
		return D3DERR_INVALIDCALL;
	for (UINT z = 0; z < sd.Depth; ++z)
		rb::decodeLevel(f, static_cast<const uint8_t *>(lb.pBits) + size_t(z) * lb.SlicePitch, uint32_t(lb.RowPitch),
			sd.Width, sd.Height, slices[z].data());
	t->UnlockBox(level - 1);
	std::vector<Texels> outs(dd.Depth);
	for (UINT z = 0; z < dd.Depth; ++z)
	{
		// Each destination slice from the source slices it covers.
		const UINT z0 = UINT(uint64_t(z) * sd.Depth / dd.Depth);
		const UINT z1 = std::max(z0 + 1, UINT(uint64_t(z + 1) * sd.Depth / dd.Depth));
		Texels merged(size_t(sd.Width) * sd.Height);
		const UINT zs = point ? std::min(UINT((uint64_t(2 * z + 1) * sd.Depth) / (2 * uint64_t(dd.Depth))), sd.Depth - 1) : z0;
		const UINT ze = point ? zs + 1 : std::min(z1, sd.Depth);
		for (size_t i = 0; i < merged.size(); ++i)
			for (int k = 0; k < 4; ++k)
			{
				double acc = 0;
				for (UINT zz = zs; zz < ze; ++zz)
					acc += slices[zz][i].c[k];
				merged[i].c[k] = float(acc / double(ze - zs));
			}
		outs[z] = resample(merged, sd.Width, sd.Height, dd.Width, dd.Height, point);
	}
	if (FAILED(t->LockBox(level, &lb, nullptr, 0)))
		return D3DERR_INVALIDCALL;
	for (UINT z = 0; z < dd.Depth; ++z)
		encodeLevel(f, outs[z].data(), dd.Width, dd.Height, static_cast<uint8_t *>(lb.pBits) + size_t(z) * lb.SlicePitch,
			uint32_t(lb.RowPitch));
	t->UnlockBox(level);
	return D3D_OK;
}

// --- Image files (D3DXCreateTextureFromFileExA) ---------------------------------

struct Image
{
	D3DFORMAT format = D3DFMT_UNKNOWN;
	uint32_t width = 0, height = 0;
	std::vector<std::vector<uint8_t>> levels;	// level data, rows packed (block rows for DXT)
	D3DXIMAGE_FILEFORMAT fileFormat = D3DXIFF_DDS;
};

uint32_t rd16(const uint8_t *p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8); }
uint32_t rd32(const uint8_t *p) { return rd16(p) | (rd16(p + 2) << 16); }

/// The largest image the loader decodes: the device's maximum texture size
/// (D3DX scales a larger file down; the shim refuses it, which bounds the
/// decode: no engine texture is larger than the caps allow).
struct Extent
{
	uint32_t width, height;
};

bool parseDds(const std::vector<uint8_t> &file, Image &img, Extent max)
{
	if (file.size() < 128 || std::memcmp(file.data(), "DDS ", 4) != 0 || rd32(&file[4]) != 124)
		return false;
	const uint8_t *h = &file[4];
	img.height = rd32(h + 8);
	img.width = rd32(h + 12);
	const uint32_t mips = std::max<uint32_t>(1, rd32(h + 24));
	const uint8_t *pf = h + 72;
	const uint32_t pfFlags = rd32(pf + 4), fourcc = rd32(pf + 8), bits = rd32(pf + 12);
	const uint32_t rm = rd32(pf + 16), gm = rd32(pf + 20), bm = rd32(pf + 24), am = rd32(pf + 28);
	if (pfFlags & 0x4)	// DDPF_FOURCC
	{
		// Checked as an integer first: D3DFORMAT's values end at
		// D3DFMT_FORCE_DWORD (0x7fffffff), and a FourCC at or above 0x80000000
		// is outside the enumeration's range (no D3DFORMAT is made of it; the
		// format stays unknown and the file is refused below).
		if (fourcc <= uint32_t(D3DFMT_FORCE_DWORD))
			img.format = D3DFORMAT(fourcc);
	}
	else if (bits == 32 && rm == 0xff0000 && gm == 0xff00 && bm == 0xff)
		img.format = (pfFlags & 0x1) && am == 0xff000000u ? D3DFMT_A8R8G8B8 : D3DFMT_X8R8G8B8;
	else if (bits == 24 && rm == 0xff0000)
		img.format = D3DFMT_R8G8B8;
	else if (bits == 16 && rm == 0xf800 && gm == 0x7e0)
		img.format = D3DFMT_R5G6B5;
	else if (bits == 16 && rm == 0x7c00)
		img.format = (pfFlags & 0x1) && am == 0x8000 ? D3DFMT_A1R5G5B5 : D3DFMT_X1R5G5B5;
	else if (bits == 16 && rm == 0xf00)
		img.format = (pfFlags & 0x1) && am == 0xf000 ? D3DFMT_A4R4G4B4 : D3DFMT_X4R4G4B4;
	else if (bits == 8 && (pfFlags & 0x20000))
		img.format = D3DFMT_L8;
	else if (bits == 16 && (pfFlags & 0x20000))
		img.format = D3DFMT_A8L8;
	else if (bits == 8 && (pfFlags & 0x2))
		img.format = D3DFMT_A8;
	if (toRbFormat(img.format) == rb::FMT_UNKNOWN || img.width == 0 || img.height == 0 || img.width > max.width
		|| img.height > max.height)
		return false;
	size_t offset = 128;
	uint32_t w = img.width, h2 = img.height;
	for (uint32_t l = 0; l < std::min(mips, fullChain(img.width, img.height, 1)); ++l)
	{
		// The level's size in 64 bits (levelBytes saturates) against what the
		// file holds past OFFSET: no sum that could wrap.
		const uint64_t n = levelBytes(img.format, w, h2);
		if (n == 0 || n > file.size() - offset)
			break;	// a file claiming more levels than it holds: the levels it holds
		img.levels.emplace_back(file.begin() + std::ptrdiff_t(offset), file.begin() + std::ptrdiff_t(offset + n));
		offset += size_t(n);
		w = std::max(1u, w / 2), h2 = std::max(1u, h2 / 2);
	}
	img.fileFormat = D3DXIFF_DDS;
	return !img.levels.empty();
}

bool parseTga(const std::vector<uint8_t> &file, Image &img, Extent max)
{
	if (file.size() < 18)
		return false;
	const uint8_t idLength = file[0], colorMapType = file[1], type = file[2];
	const uint32_t w = rd16(&file[12]), h = rd16(&file[14]);
	const uint8_t bpp = file[16], descriptor = file[17];
	if (colorMapType != 0 || w == 0 || h == 0 || !(type == 2 || type == 3 || type == 10 || type == 11))
		return false;
	const bool gray = type == 3 || type == 11;
	if (gray ? bpp != 8 : (bpp != 16 && bpp != 24 && bpp != 32))
		return false;
	if (w > max.width || h > max.height)
		return false;
	const unsigned px = bpp / 8;
	size_t in = 18 + idLength;
	if (in > file.size())
		return false;
	// What the file can hold, checked before anything is allocated for the
	// claim: an uncompressed image its bytes, a run-length one at most 128
	// pixels per packet of at least 1 + PX bytes.
	const uint64_t pixels = uint64_t(w) * h, available = file.size() - in;
	if ((type == 2 || type == 3) ? pixels * px > available : pixels > available / (1 + px) * 128)
		return false;
	std::vector<uint8_t> raw(size_t(pixels) * px);
	if (type == 2 || type == 3)
	{
		std::memcpy(raw.data(), &file[in], raw.size());
	}
	else
	{
		for (size_t out = 0; out < raw.size();)
		{
			if (in >= file.size())
				return false;
			const uint8_t head = file[in++];
			const size_t count = (head & 0x7f) + 1u;
			if (out + count * px > raw.size())
				return false;
			if (head & 0x80)
			{
				if (in + px > file.size())
					return false;
				for (size_t i = 0; i < count; ++i)
					std::memcpy(&raw[out + i * px], &file[in], px);
				in += px;
			}
			else
			{
				if (in + count * px > file.size())
					return false;
				std::memcpy(&raw[out], &file[in], count * px);
				in += count * px;
			}
			out += count * px;
		}
	}
	// Rows bottom-up unless descriptor bit 5; the pixel layouts are D3D's
	// (B, G, R[, A] little-endian; 16 bits A1R5G5B5).
	img.width = w, img.height = h;
	img.format = gray ? D3DFMT_L8 : bpp == 16 ? ((descriptor & 15) ? D3DFMT_A1R5G5B5 : D3DFMT_X1R5G5B5)
		: bpp == 24 ? D3DFMT_R8G8B8 : ((descriptor & 15) ? D3DFMT_A8R8G8B8 : D3DFMT_X8R8G8B8);
	std::vector<uint8_t> level(raw.size());
	const bool topDown = (descriptor & 0x20) != 0;
	for (uint32_t y = 0; y < h; ++y)
		std::memcpy(&level[size_t(y) * w * px], &raw[size_t(topDown ? y : h - 1 - y) * w * px], size_t(w) * px);
	img.levels.push_back(std::move(level));
	img.fileFormat = D3DXIFF_TGA;
	return true;
}

/// The texels of an image level (rows packed).
Texels decodeImageLevel(const Image &img, uint32_t level, uint32_t w, uint32_t h)
{
	const rb::Format f = toRbFormat(img.format);
	Texels t(size_t(w) * h);
	const uint32_t pitch = rb::formatIsCompressed(f) ? ((w + 3) / 4) * rb::formatBytes(f) : w * rb::formatBytes(f);	// w <= the caps' maximum
	rb::decodeLevel(f, img.levels[level].data(), pitch, w, h, t.data());
	return t;
}

const char *errorName(HRESULT hr)
{
	switch (hr)
	{
	case D3D_OK: return "D3D_OK";
	case S_FALSE: return "S_FALSE";
	case D3DERR_WRONGTEXTUREFORMAT: return "D3DERR_WRONGTEXTUREFORMAT";
	case D3DERR_UNSUPPORTEDCOLOROPERATION: return "D3DERR_UNSUPPORTEDCOLOROPERATION";
	case D3DERR_UNSUPPORTEDCOLORARG: return "D3DERR_UNSUPPORTEDCOLORARG";
	case D3DERR_UNSUPPORTEDALPHAOPERATION: return "D3DERR_UNSUPPORTEDALPHAOPERATION";
	case D3DERR_UNSUPPORTEDALPHAARG: return "D3DERR_UNSUPPORTEDALPHAARG";
	case D3DERR_TOOMANYOPERATIONS: return "D3DERR_TOOMANYOPERATIONS";
	case D3DERR_CONFLICTINGTEXTUREFILTER: return "D3DERR_CONFLICTINGTEXTUREFILTER";
	case D3DERR_UNSUPPORTEDFACTORVALUE: return "D3DERR_UNSUPPORTEDFACTORVALUE";
	case D3DERR_CONFLICTINGRENDERSTATE: return "D3DERR_CONFLICTINGRENDERSTATE";
	case D3DERR_UNSUPPORTEDTEXTUREFILTER: return "D3DERR_UNSUPPORTEDTEXTUREFILTER";
	case D3DERR_CONFLICTINGTEXTUREPALETTE: return "D3DERR_CONFLICTINGTEXTUREPALETTE";
	case D3DERR_DRIVERINTERNALERROR: return "D3DERR_DRIVERINTERNALERROR";
	case D3DERR_NOTFOUND: return "D3DERR_NOTFOUND";
	case D3DERR_MOREDATA: return "D3DERR_MOREDATA";
	case D3DERR_DEVICELOST: return "D3DERR_DEVICELOST";
	case D3DERR_DEVICENOTRESET: return "D3DERR_DEVICENOTRESET";
	case D3DERR_NOTAVAILABLE: return "D3DERR_NOTAVAILABLE";
	case D3DERR_OUTOFVIDEOMEMORY: return "D3DERR_OUTOFVIDEOMEMORY";
	case D3DERR_INVALIDDEVICE: return "D3DERR_INVALIDDEVICE";
	case D3DERR_INVALIDCALL: return "D3DERR_INVALIDCALL";
	case D3DERR_DRIVERINVALIDCALL: return "D3DERR_DRIVERINVALIDCALL";
	case D3DXERR_CANNOTMODIFYINDEXBUFFER: return "D3DXERR_CANNOTMODIFYINDEXBUFFER";
	case D3DXERR_INVALIDMESH: return "D3DXERR_INVALIDMESH";
	case D3DXERR_CANNOTATTRSORT: return "D3DXERR_CANNOTATTRSORT";
	case D3DXERR_SKINNINGNOTSUPPORTED: return "D3DXERR_SKINNINGNOTSUPPORTED";
	case D3DXERR_TOOMANYINFLUENCES: return "D3DXERR_TOOMANYINFLUENCES";
	case D3DXERR_INVALIDDATA: return "D3DXERR_INVALIDDATA";
	case D3DXERR_LOADEDMESHASNODATA: return "D3DXERR_LOADEDMESHASNODATA";
	case E_FAIL: return "E_FAIL";
	case E_NOTIMPL: return "E_NOTIMPL";
	case E_NOINTERFACE: return "E_NOINTERFACE";
	case E_POINTER: return "E_POINTER";
	case E_OUTOFMEMORY: return "E_OUTOFMEMORY";
	case E_INVALIDARG: return "E_INVALIDARG";
	default: return nullptr;
	}
}

/// A file's bytes, at most LIMIT of them (false for a larger file, refused
/// by its size before anything is read; the read stops at LIMIT too, for a
/// file that grows or whose size is not known).
bool readWholeFile(const std::string &path, std::vector<uint8_t> &out, uint64_t limit)
{
	std::error_code ec;
	const uintmax_t size = std::filesystem::file_size(path, ec);
	if (!ec && size > limit)
		return false;
	FILE *f = std::fopen(path.c_str(), "rb");
	if (!f)
		return false;
	bool ok = true;
	uint8_t buffer[65536];
	size_t n;
	while (ok && (n = std::fread(buffer, 1, sizeof(buffer), f)) > 0)
	{
		ok = out.size() + n <= limit;
		if (ok)
			out.insert(out.end(), buffer, buffer + n);
	}
	std::fclose(f);
	return ok;
}

} // namespace

} // namespace d3d8shim

using namespace d3d8shim;

UINT WINAPI D3DXGetFVFVertexSize(DWORD fvf)
{
	return rb::fvfStride(fvf);
}

HRESULT WINAPI D3DXGetErrorStringA(HRESULT hr, LPSTR buffer, UINT bufferLen)
{
	if (!buffer || bufferLen == 0)
		return D3DERR_INVALIDCALL;
	const char *name = errorName(hr);
	if (name)
		std::snprintf(buffer, bufferLen, "%s", name);
	else
		std::snprintf(buffer, bufferLen, "Unknown error 0x%08x", unsigned(hr));
	return D3D_OK;
}

HRESULT WINAPI D3DXCheckTextureRequirements(LPDIRECT3DDEVICE8 device, UINT *width, UINT *height, UINT *numMipLevels,
	DWORD usage, D3DFORMAT *format, D3DPOOL)
{
	return guarded([&]() -> HRESULT {
		return checkRequirements(device, width, height, nullptr, numMipLevels, usage, format, rb::TextureType::Texture2D);
	});
}

HRESULT WINAPI D3DXCreateTexture(LPDIRECT3DDEVICE8 device, UINT width, UINT height, UINT mipLevels, DWORD usage,
	D3DFORMAT format, D3DPOOL pool, LPDIRECT3DTEXTURE8 *texture)
{
	return guarded([&]() -> HRESULT {
		if (!device || !texture)
			return D3DERR_INVALIDCALL;
		const HRESULT hr = checkRequirements(device, &width, &height, nullptr, &mipLevels, usage, &format, rb::TextureType::Texture2D);
		if (FAILED(hr))
			return hr;
		return device->CreateTexture(width, height, mipLevels, usage, format, pool, texture);
	});
}

HRESULT WINAPI D3DXCreateCubeTexture(LPDIRECT3DDEVICE8 device, UINT size, UINT mipLevels, DWORD usage, D3DFORMAT format,
	D3DPOOL pool, LPDIRECT3DCUBETEXTURE8 *cubeTexture)
{
	return guarded([&]() -> HRESULT {
		if (!device || !cubeTexture)
			return D3DERR_INVALIDCALL;
		if (!shimDevice(device)->caps().cubeMaps)
			return D3DERR_NOTAVAILABLE;
		UINT w = size, h = size;
		const HRESULT hr = checkRequirements(device, &w, &h, nullptr, &mipLevels, usage, &format, rb::TextureType::Cube);
		if (FAILED(hr))
			return hr;
		return device->CreateCubeTexture(w, mipLevels, usage, format, pool, cubeTexture);
	});
}

HRESULT WINAPI D3DXCreateVolumeTexture(LPDIRECT3DDEVICE8 device, UINT width, UINT height, UINT depth, UINT mipLevels,
	DWORD usage, D3DFORMAT format, D3DPOOL pool, LPDIRECT3DVOLUMETEXTURE8 *volumeTexture)
{
	return guarded([&]() -> HRESULT {
		if (!device || !volumeTexture)
			return D3DERR_INVALIDCALL;
		if (!shimDevice(device)->caps().volumeMaps)
			return D3DERR_NOTAVAILABLE;
		const HRESULT hr = checkRequirements(device, &width, &height, &depth, &mipLevels, usage, &format, rb::TextureType::Volume);
		if (FAILED(hr))
			return hr;
		return device->CreateVolumeTexture(width, height, depth, mipLevels, usage, format, pool, volumeTexture);
	});
}

HRESULT WINAPI D3DXFilterTexture(LPDIRECT3DBASETEXTURE8 baseTexture, CONST PALETTEENTRY *, UINT srcLevel, DWORD filter)
{
	return guarded([&]() -> HRESULT {
		if (!baseTexture)
			return D3DERR_INVALIDCALL;
		if (srcLevel == D3DX_DEFAULT)
			srcLevel = 0;
		if (filter == D3DX_DEFAULT)
			filter = D3DX_FILTER_BOX;
		const DWORD kind = filter & 0xffff;
		if (kind < D3DX_FILTER_POINT || kind > D3DX_FILTER_BOX)
			return D3DERR_INVALIDCALL;	// NONE (nothing to filter with) or unknown
		const bool point = pointFilter(filter);
		const D3DRESOURCETYPE type = baseTexture->GetType();
		const UINT levels = baseTexture->GetLevelCount();
		if (srcLevel >= levels)
			return D3DERR_INVALIDCALL;
		for (UINT l = srcLevel + 1; l < levels; ++l)
		{
			HRESULT hr = D3D_OK;
			if (type == D3DRTYPE_TEXTURE)
				hr = filterSurfaceLevel(baseTexture, type, 0, l, point);
			else if (type == D3DRTYPE_CUBETEXTURE)
				for (UINT f = 0; f < 6 && SUCCEEDED(hr); ++f)
					hr = filterSurfaceLevel(baseTexture, type, f, l, point);
			else if (type == D3DRTYPE_VOLUMETEXTURE)
				hr = filterVolumeLevel(static_cast<IDirect3DVolumeTexture8 *>(baseTexture), l, point);
			else
				hr = D3DERR_INVALIDCALL;
			if (FAILED(hr))
				return hr;
		}
		return D3D_OK;
	});
}

HRESULT WINAPI D3DXLoadSurfaceFromSurface(LPDIRECT3DSURFACE8 destSurface, CONST PALETTEENTRY *, CONST RECT *destRect,
	LPDIRECT3DSURFACE8 srcSurface, CONST PALETTEENTRY *, CONST RECT *srcRect, DWORD filter, D3DCOLOR colorKey)
{
	return guarded([&]() -> HRESULT {
		if (!destSurface || !srcSurface)
			return D3DERR_INVALIDCALL;
		if (filter == D3DX_DEFAULT)
			filter = D3DX_FILTER_TRIANGLE | D3DX_FILTER_DITHER;
		const DWORD kind = filter & 0xffff;
		if (kind < D3DX_FILTER_NONE || kind > D3DX_FILTER_BOX)
			return D3DERR_INVALIDCALL;
		Texels src;
		uint32_t sw = 0, sh = 0;
		if (FAILED(readSurface(srcSurface, src, sw, sh)))
			return D3DERR_INVALIDCALL;
		D3DSURFACE_DESC dd;
		if (FAILED(destSurface->GetDesc(&dd)))
			return D3DERR_INVALIDCALL;
		const RECT s = srcRect ? *srcRect : RECT{ 0, 0, LONG(sw), LONG(sh) };
		const RECT d = destRect ? *destRect : RECT{ 0, 0, LONG(dd.Width), LONG(dd.Height) };
		if (s.left < 0 || s.top < 0 || s.left >= s.right || s.top >= s.bottom || s.right > LONG(sw) || s.bottom > LONG(sh)
			|| d.left < 0 || d.top < 0 || d.left >= d.right || d.top >= d.bottom || d.right > LONG(dd.Width)
			|| d.bottom > LONG(dd.Height))
			return D3DERR_INVALIDCALL;
		const uint32_t cw = uint32_t(s.right - s.left), ch = uint32_t(s.bottom - s.top);
		const uint32_t dw = uint32_t(d.right - d.left), dh = uint32_t(d.bottom - d.top);
		Texels crop(size_t(cw) * ch);
		for (uint32_t y = 0; y < ch; ++y)
			for (uint32_t x = 0; x < cw; ++x)
				crop[size_t(y) * cw + x] = src[size_t(s.top + y) * sw + uint32_t(s.left) + x];
		Texels scaled;
		if (kind == D3DX_FILTER_NONE)
		{
			// No scaling: the overlap is copied, the rest of DESTRECT is transparent black.
			scaled.assign(size_t(dw) * dh, rb::Texel{ { 0, 0, 0, 0 } });
			for (uint32_t y = 0; y < std::min(ch, dh); ++y)
				for (uint32_t x = 0; x < std::min(cw, dw); ++x)
					scaled[size_t(y) * dw + x] = crop[size_t(y) * cw + x];
		}
		else
			scaled = resample(crop, cw, ch, dw, dh, kind == D3DX_FILTER_POINT);
		applyColorKey(scaled, colorKey);
		// The destination's whole level (DXT blocks re-encode whole).
		Texels whole;
		uint32_t ww = 0, wh = 0;
		if (FAILED(readSurface(destSurface, whole, ww, wh)))
			return D3DERR_INVALIDCALL;
		for (uint32_t y = 0; y < dh; ++y)
			for (uint32_t x = 0; x < dw; ++x)
				whole[size_t(d.top + y) * ww + uint32_t(d.left) + x] = scaled[size_t(y) * dw + x];
		return writeSurface(destSurface, whole, ww, wh);
	});
}

HRESULT WINAPI D3DXCreateTextureFromFileExA(LPDIRECT3DDEVICE8 device, LPCSTR srcFile, UINT width, UINT height,
	UINT mipLevels, DWORD usage, D3DFORMAT format, D3DPOOL pool, DWORD filter, DWORD mipFilter, D3DCOLOR colorKey,
	D3DXIMAGE_INFO *srcInfo, PALETTEENTRY *, LPDIRECT3DTEXTURE8 *texture)
{
	return guarded([&]() -> HRESULT {
		if (!device || !srcFile || !texture)
			return D3DERR_INVALIDCALL;
		*texture = nullptr;
		// The engine's paths use backslashes.
		std::string path(srcFile);
		std::replace(path.begin(), path.end(), '\\', '/');
		// A file larger than any image within the caps could be (a 4096 x 4096
		// A8R8G8B8 chain is 85 MiB) is not read whole.
		std::vector<uint8_t> file;
		if (!readWholeFile(path, file, uint64_t(512) << 20))
			return D3DXERR_INVALIDDATA;
		// Images within the device's maximum texture size only: checked, with
		// what the file holds, before anything is allocated for the image.
		const rb::Caps &caps = shimDevice(device)->caps();
		const Extent max = { caps.maxTextureWidth, caps.maxTextureHeight };
		Image img;
		if (!parseDds(file, img, max) && !parseTga(file, img, max))
			return D3DXERR_INVALIDDATA;
		if (srcInfo)
		{
			srcInfo->Width = img.width;
			srcInfo->Height = img.height;
			srcInfo->Depth = 1;
			srcInfo->MipLevels = UINT(img.levels.size());
			srcInfo->Format = img.format;
			srcInfo->ResourceType = D3DRTYPE_TEXTURE;
			srcInfo->ImageFileFormat = img.fileFormat;
		}
		UINT w = (width == 0 || width == D3DX_DEFAULT) ? img.width : width;
		UINT h = (height == 0 || height == D3DX_DEFAULT) ? img.height : height;
		D3DFORMAT fmt = (format == D3DFMT_UNKNOWN || format == D3DFORMAT(D3DX_DEFAULT)) ? img.format : format;
		HRESULT hr = checkRequirements(device, &w, &h, nullptr, &mipLevels, usage, &fmt, rb::TextureType::Texture2D);
		if (FAILED(hr))
			return hr;
		Held<IDirect3DTexture8> held;	// released unless handed out (an exception included)
		IDirect3DTexture8 *&t = held.p;
		hr = device->CreateTexture(w, h, mipLevels, usage, fmt, pool, &t);
		if (FAILED(hr))
			return hr;
		// The file's own levels where they fit unchanged; level 0 converted
		// otherwise, and the levels the file lacks filtered from the one above.
		UINT filled = 0;
		if (fmt == img.format && w == img.width && h == img.height && !colorKey)
			for (; filled < std::min<UINT>(t->GetLevelCount(), UINT(img.levels.size())); ++filled)
			{
				D3DLOCKED_RECT lr;
				if (FAILED(t->LockRect(filled, &lr, nullptr, 0)))
					break;
				const UINT lw = std::max(1u, w >> filled), lh = std::max(1u, h >> filled);
				const rb::Format rf = toRbFormat(fmt);
				const UINT rowBytes = rb::formatIsCompressed(rf) ? ((lw + 3) / 4) * rb::formatBytes(rf) : lw * rb::formatBytes(rf);
				const UINT rows = rb::formatIsCompressed(rf) ? (lh + 3) / 4 : lh;
				for (UINT y = 0; y < rows; ++y)
					std::memcpy(static_cast<uint8_t *>(lr.pBits) + size_t(y) * lr.Pitch, &img.levels[filled][size_t(y) * rowBytes], rowBytes);
				t->UnlockRect(filled);
			}
		if (filled == 0)
		{
			Texels top = decodeImageLevel(img, 0, img.width, img.height);
			if (filter == D3DX_DEFAULT)
				filter = D3DX_FILTER_TRIANGLE | D3DX_FILTER_DITHER;
			Texels scaled = resample(top, img.width, img.height, w, h, pointFilter(filter));
			applyColorKey(scaled, colorKey);
			Held<IDirect3DSurface8> s;
			hr = t->GetSurfaceLevel(0, &s.p);
			if (SUCCEEDED(hr))
				hr = writeSurface(s.p, scaled, w, h);
			if (FAILED(hr))
				return hr;
			filled = 1;
		}
		if (filled < t->GetLevelCount())
		{
			hr = D3DXFilterTexture(t, nullptr, filled - 1, mipFilter);
			if (FAILED(hr))
				return hr;
		}
		*texture = held.release();
		return D3D_OK;
	});
}
