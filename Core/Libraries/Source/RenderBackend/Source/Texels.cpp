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

// Texel decoding (every Format) and encoding (the render target formats).
// Channels widen by bit replication, as hardware does (5 bits abcde become
// abcdeabc); signed bump components divide by 127 and clamp to [-1, 1]. DXT
// blocks decode to the DX8 SDK's palette, with its rounding, on the endpoints
// widened to 8 bits: colors (2 c0 + c1 + 1) / 3 and (c0 + 2 c1 + 1) / 3;
// DXT1's three-color mode when color0 <= color1, (c0 + c1) / 2 (the SDK does
// not round this one) and transparent black; DXT5's eight alpha entries
// ((7 - i) a0 + i a1 + 3) / 7 when a0 > a1, else six ((5 - i) a0 + i a1 + 2) / 5
// then 0 and 255. Hardware decoders differ from this in the low bits. DXT2
// and DXT4 (premultiplied) decode as DXT3 and DXT5; the game ships neither.

#include "Texels.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rb
{
namespace
{

inline float unorm8(uint32_t v) { return float(v) * (1.0f / 255.0f); }
inline uint32_t widen(uint32_t v, unsigned bits)
{
	// Replicate BITS-bit V into 8 bits.
	uint32_t r = v << (8 - bits);
	for (unsigned have = bits; have < 8; have += bits)
		r |= r >> have;
	return r & 0xff;
}
inline float unormN(uint32_t v, unsigned bits) { return unorm8(widen(v & ((1u << bits) - 1), bits)); }
inline float snorm8(uint8_t v)
{
	const float f = float(int8_t(v)) * (1.0f / 127.0f);
	return f < -1.0f ? -1.0f : f;
}
inline float snorm5(uint32_t v)
{
	int s = int(v & 31);
	if (s & 16)
		s -= 32;
	const float f = float(s) * (1.0f / 15.0f);
	return f < -1.0f ? -1.0f : f;
}
inline uint16_t rd16(const uint8_t *p) { return uint16_t(p[0] | (p[1] << 8)); }
inline uint32_t rd32(const uint8_t *p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }

void dxtColors(const uint8_t *block, bool dxt1, uint8_t out[16][4])
{
	const uint32_t c0 = rd16(block), c1 = rd16(block + 2);
	uint32_t pal[4][4];
	const uint32_t e[2] = { c0, c1 };
	for (int i = 0; i < 2; ++i)
	{
		pal[i][0] = widen((e[i] >> 11) & 31, 5);
		pal[i][1] = widen((e[i] >> 5) & 63, 6);
		pal[i][2] = widen(e[i] & 31, 5);
		pal[i][3] = 255;
	}
	if (!dxt1 || c0 > c1)
	{
		for (int ch = 0; ch < 3; ++ch)
		{
			pal[2][ch] = (2 * pal[0][ch] + pal[1][ch] + 1) / 3;
			pal[3][ch] = (pal[0][ch] + 2 * pal[1][ch] + 1) / 3;
		}
		pal[2][3] = pal[3][3] = 255;
	}
	else
	{
		for (int ch = 0; ch < 3; ++ch)
		{
			pal[2][ch] = (pal[0][ch] + pal[1][ch]) / 2;
			pal[3][ch] = 0;
		}
		pal[2][3] = 255;
		pal[3][3] = 0;
	}
	const uint32_t bits = rd32(block + 4);
	for (int i = 0; i < 16; ++i)
	{
		const uint32_t idx = (bits >> (2 * i)) & 3;
		for (int ch = 0; ch < 4; ++ch)
			out[i][ch] = uint8_t(pal[idx][ch]);
	}
}

void dxt5Alpha(const uint8_t *block, uint8_t out[16][4])
{
	const uint32_t a0 = block[0], a1 = block[1];
	uint32_t pal[8];
	pal[0] = a0;
	pal[1] = a1;
	if (a0 > a1)
		for (int i = 1; i < 7; ++i)
			pal[i + 1] = ((7 - i) * a0 + i * a1 + 3) / 7;
	else
	{
		for (int i = 1; i < 5; ++i)
			pal[i + 1] = ((5 - i) * a0 + i * a1 + 2) / 5;
		pal[6] = 0;
		pal[7] = 255;
	}
	uint64_t bits = 0;
	for (int i = 0; i < 6; ++i)
		bits |= uint64_t(block[2 + i]) << (8 * i);
	for (int i = 0; i < 16; ++i)
		out[i][3] = uint8_t(pal[(bits >> (3 * i)) & 7]);
}

} // namespace

void decodeLevel(Format format, const uint8_t *src, uint32_t pitch, uint32_t width, uint32_t height, Texel *dst)
{
	if (formatIsCompressed(format))
	{
		const unsigned blockBytes = formatBytes(format);
		for (uint32_t by = 0; by < (height + 3) / 4; ++by)
			for (uint32_t bx = 0; bx < (width + 3) / 4; ++bx)
			{
				const uint8_t *block = src + by * pitch + bx * blockBytes;
				uint8_t texels[16][4];
				if (format == FMT_DXT1)
					dxtColors(block, true, texels);
				else
				{
					dxtColors(block + 8, false, texels);
					if (format == FMT_DXT2 || format == FMT_DXT3)
						for (int i = 0; i < 16; ++i)
							texels[i][3] = uint8_t(widen((block[i / 2] >> (4 * (i & 1))) & 15, 4));
					else
						dxt5Alpha(block, texels);
				}
				for (int i = 0; i < 16; ++i)
				{
					const uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
					if (x < width && y < height)
					{
						Texel &t = dst[size_t(y) * width + x];
						t.c[0] = unorm8(texels[i][0]);
						t.c[1] = unorm8(texels[i][1]);
						t.c[2] = unorm8(texels[i][2]);
						t.c[3] = unorm8(texels[i][3]);
					}
				}
			}
		return;
	}
	const unsigned bpp = formatBytes(format);
	for (uint32_t y = 0; y < height; ++y)
		for (uint32_t x = 0; x < width; ++x)
		{
			const uint8_t *p = src + size_t(y) * pitch + size_t(x) * bpp;
			Texel &t = dst[size_t(y) * width + x];
			float r = 0, g = 0, b = 0, a = 1;
			switch (format)
			{
			case FMT_R8G8B8: b = unorm8(p[0]); g = unorm8(p[1]); r = unorm8(p[2]); break;
			case FMT_A8R8G8B8: b = unorm8(p[0]); g = unorm8(p[1]); r = unorm8(p[2]); a = unorm8(p[3]); break;
			case FMT_X8R8G8B8: b = unorm8(p[0]); g = unorm8(p[1]); r = unorm8(p[2]); break;
			case FMT_R5G6B5: { const uint32_t v = rd16(p); r = unormN(v >> 11, 5); g = unormN(v >> 5, 6); b = unormN(v, 5); break; }
			case FMT_X1R5G5B5: { const uint32_t v = rd16(p); r = unormN(v >> 10, 5); g = unormN(v >> 5, 5); b = unormN(v, 5); break; }
			case FMT_A1R5G5B5: { const uint32_t v = rd16(p); r = unormN(v >> 10, 5); g = unormN(v >> 5, 5); b = unormN(v, 5); a = (v & 0x8000) ? 1.0f : 0.0f; break; }
			case FMT_A4R4G4B4: { const uint32_t v = rd16(p); a = unormN(v >> 12, 4); r = unormN(v >> 8, 4); g = unormN(v >> 4, 4); b = unormN(v, 4); break; }
			case FMT_X4R4G4B4: { const uint32_t v = rd16(p); r = unormN(v >> 8, 4); g = unormN(v >> 4, 4); b = unormN(v, 4); break; }
			case FMT_R3G3B2: r = unormN(p[0] >> 5, 3); g = unormN(p[0] >> 2, 3); b = unormN(p[0], 2); break;
			case FMT_A8R3G3B2: r = unormN(p[0] >> 5, 3); g = unormN(p[0] >> 2, 3); b = unormN(p[0], 2); a = unorm8(p[1]); break;
			case FMT_A8: a = unorm8(p[0]); break;
			case FMT_L8: case FMT_P8: r = g = b = unorm8(p[0]); break;	// no palettes: P8 reads as luminance
			case FMT_A8L8: case FMT_A8P8: r = g = b = unorm8(p[0]); a = unorm8(p[1]); break;
			case FMT_A4L4: r = g = b = unormN(p[0], 4); a = unormN(p[0] >> 4, 4); break;
			case FMT_U8V8: r = snorm8(p[0]); g = snorm8(p[1]); b = 1.0f; break;
			case FMT_L6V5U5: { const uint32_t v = rd16(p); r = snorm5(v); g = snorm5(v >> 5); b = unormN(v >> 10, 6); break; }
			case FMT_X8L8V8U8: r = snorm8(p[0]); g = snorm8(p[1]); b = unorm8(p[2]); break;
			default: break;
			}
			t.c[0] = r;
			t.c[1] = g;
			t.c[2] = b;
			t.c[3] = a;
		}
}

static inline uint32_t quantize(float v, unsigned bits)
{
	const float max = float((1u << bits) - 1);
	v = v > 0.0f ? (v < 1.0f ? v : 1.0f) : 0.0f;	// NaN gives 0
	return uint32_t(std::floor(v * max + 0.5f));
}

bool canEncode(Format format)
{
	switch (format)
	{
	case FMT_A8R8G8B8: case FMT_X8R8G8B8: case FMT_R5G6B5: case FMT_X1R5G5B5: case FMT_A1R5G5B5:
	case FMT_A4R4G4B4: case FMT_X4R4G4B4:
		return true;
	default:
		return false;
	}
}

void encodeTexel(Format format, const float c[4], uint8_t *dst)
{
	uint32_t v = 0;
	switch (format)
	{
	case FMT_A8R8G8B8: v = (quantize(c[3], 8) << 24) | (quantize(c[0], 8) << 16) | (quantize(c[1], 8) << 8) | quantize(c[2], 8); break;
	case FMT_X8R8G8B8: v = 0xff000000u | (quantize(c[0], 8) << 16) | (quantize(c[1], 8) << 8) | quantize(c[2], 8); break;
	case FMT_R5G6B5: v = (quantize(c[0], 5) << 11) | (quantize(c[1], 6) << 5) | quantize(c[2], 5); break;
	case FMT_X1R5G5B5: v = 0x8000u | (quantize(c[0], 5) << 10) | (quantize(c[1], 5) << 5) | quantize(c[2], 5); break;
	case FMT_A1R5G5B5: v = (quantize(c[3], 1) << 15) | (quantize(c[0], 5) << 10) | (quantize(c[1], 5) << 5) | quantize(c[2], 5); break;
	case FMT_A4R4G4B4: v = (quantize(c[3], 4) << 12) | (quantize(c[0], 4) << 8) | (quantize(c[1], 4) << 4) | quantize(c[2], 4); break;
	case FMT_X4R4G4B4: v = 0xf000u | (quantize(c[0], 4) << 8) | (quantize(c[1], 4) << 4) | quantize(c[2], 4); break;
	default: return;
	}
	const unsigned bytes = formatBytes(format);
	for (unsigned i = 0; i < bytes; ++i)
		dst[i] = uint8_t(v >> (8 * i));
}

void decodeTexel(Format format, const uint8_t *src, float c[4])
{
	Texel t;
	decodeLevel(format, src, formatBytes(format), 1, 1, &t);
	std::memcpy(c, t.c, sizeof(t.c));
}

uint8_t quantize8(float v)
{
	return uint8_t(quantize(v, 8));
}

} // namespace rb
