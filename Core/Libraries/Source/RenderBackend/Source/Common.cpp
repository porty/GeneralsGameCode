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

// Formats, FVF layout, names, matrices, hashing and images.

#include "RenderBackend/Recorder.h"

#include <cstdio>

namespace rb
{

unsigned formatBytes(Format format)
{
	switch (format)
	{
	case FMT_R8G8B8: return 3;
	case FMT_A8R8G8B8: case FMT_X8R8G8B8: case FMT_X8L8V8U8: return 4;
	case FMT_R5G6B5: case FMT_X1R5G5B5: case FMT_A1R5G5B5: case FMT_A4R4G4B4: case FMT_A8R3G3B2:
	case FMT_X4R4G4B4: case FMT_A8P8: case FMT_A8L8: case FMT_U8V8: case FMT_L6V5U5: return 2;
	case FMT_R3G3B2: case FMT_A8: case FMT_P8: case FMT_L8: case FMT_A4L4: return 1;
	case FMT_DXT1: return 8;
	case FMT_DXT2: case FMT_DXT3: case FMT_DXT4: case FMT_DXT5: return 16;
	default: return 0;
	}
}

bool formatIsCompressed(Format format)
{
	return format >= FMT_DXT1 && format <= FMT_DXT5;
}

bool formatHasAlpha(Format format)
{
	switch (format)
	{
	case FMT_A8R8G8B8: case FMT_A1R5G5B5: case FMT_A4R4G4B4: case FMT_A8: case FMT_A8R3G3B2:
	case FMT_A8P8: case FMT_A8L8: case FMT_A4L4: case FMT_DXT2: case FMT_DXT3: case FMT_DXT4: case FMT_DXT5:
		return true;
	default:
		return false;
	}
}

const char *formatName(Format format)
{
	static const char *const names[] = {
		"UNKNOWN", "R8G8B8", "A8R8G8B8", "X8R8G8B8", "R5G6B5", "X1R5G5B5", "A1R5G5B5", "A4R4G4B4",
		"R3G3B2", "A8", "A8R3G3B2", "X4R4G4B4", "A8P8", "P8", "L8", "A8L8", "A4L4", "U8V8", "L6V5U5",
		"X8L8V8U8", "DXT1", "DXT2", "DXT3", "DXT4", "DXT5" };
	return format < FMT_COUNT ? names[format] : "?";
}

unsigned fvfTexCoordFloats(uint32_t fvf, unsigned set)
{
	switch ((fvf >> (set * 2 + 16)) & 3)
	{
	case 0: return 2;
	case 1: return 3;
	case 2: return 4;
	default: return 1;
	}
}

unsigned fvfStride(uint32_t fvf)
{
	unsigned size = 0;
	switch (fvf & FVF_POSITION_MASK)
	{
	case FVF_XYZ: size = 12; break;
	case FVF_XYZRHW: size = 16; break;
	case FVF_XYZB1: size = 16; break;
	case FVF_XYZB2: size = 20; break;
	case FVF_XYZB3: size = 24; break;
	case FVF_XYZB4: size = 28; break;
	case FVF_XYZB5: size = 32; break;
	default: break;
	}
	if (fvf & FVF_NORMAL) size += 12;
	if (fvf & FVF_PSIZE) size += 4;
	if (fvf & FVF_DIFFUSE) size += 4;
	if (fvf & FVF_SPECULAR) size += 4;
	const unsigned sets = (fvf & FVF_TEXCOUNT_MASK) >> FVF_TEXCOUNT_SHIFT;
	for (unsigned i = 0; i < sets && i < 8; ++i)
		size += 4 * fvfTexCoordFloats(fvf, i);
	return size;
}

uint64_t primitiveVertexCount(PrimitiveType type, uint32_t count)
{
	if (count == 0)
		return 0;
	const uint64_t n = count;
	switch (type)
	{
	case PT_POINTLIST: return n;
	case PT_LINELIST: return n * 2;
	case PT_LINESTRIP: return n + 1;
	case PT_TRIANGLELIST: return n * 3;
	case PT_TRIANGLESTRIP: case PT_TRIANGLEFAN: return n + 2;
	default: return 0;
	}
}

Matrix4 Matrix4::identity()
{
	Matrix4 r = {};
	r.m[0][0] = r.m[1][1] = r.m[2][2] = r.m[3][3] = 1.0f;
	return r;
}

Matrix4 operator*(const Matrix4 &a, const Matrix4 &b)
{
	Matrix4 r;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 4; ++j)
		{
			float s = a.m[i][0] * b.m[0][j];
			s += a.m[i][1] * b.m[1][j];
			s += a.m[i][2] * b.m[2][j];
			s += a.m[i][3] * b.m[3][j];
			r.m[i][j] = s;
		}
	return r;
}

const char *renderStateName(uint32_t state)
{
	switch (state)
	{
#define RB_NAME(x) case RS_##x: return #x;
	RB_NAME(ZENABLE) RB_NAME(FILLMODE) RB_NAME(SHADEMODE) RB_NAME(ZWRITEENABLE) RB_NAME(ALPHATESTENABLE)
	RB_NAME(LASTPIXEL) RB_NAME(SRCBLEND) RB_NAME(DESTBLEND) RB_NAME(CULLMODE) RB_NAME(ZFUNC) RB_NAME(ALPHAREF)
	RB_NAME(ALPHAFUNC) RB_NAME(DITHERENABLE) RB_NAME(ALPHABLENDENABLE) RB_NAME(FOGENABLE) RB_NAME(SPECULARENABLE)
	RB_NAME(FOGCOLOR) RB_NAME(FOGTABLEMODE) RB_NAME(FOGSTART) RB_NAME(FOGEND) RB_NAME(FOGDENSITY) RB_NAME(ZBIAS)
	RB_NAME(RANGEFOGENABLE) RB_NAME(STENCILENABLE) RB_NAME(STENCILFAIL) RB_NAME(STENCILZFAIL) RB_NAME(STENCILPASS)
	RB_NAME(STENCILFUNC) RB_NAME(STENCILREF) RB_NAME(STENCILMASK) RB_NAME(STENCILWRITEMASK) RB_NAME(TEXTUREFACTOR)
	RB_NAME(WRAP0) RB_NAME(WRAP7) RB_NAME(CLIPPING) RB_NAME(LIGHTING) RB_NAME(AMBIENT) RB_NAME(FOGVERTEXMODE)
	RB_NAME(COLORVERTEX) RB_NAME(LOCALVIEWER) RB_NAME(NORMALIZENORMALS) RB_NAME(DIFFUSEMATERIALSOURCE)
	RB_NAME(SPECULARMATERIALSOURCE) RB_NAME(AMBIENTMATERIALSOURCE) RB_NAME(EMISSIVEMATERIALSOURCE)
	RB_NAME(VERTEXBLEND) RB_NAME(CLIPPLANEENABLE) RB_NAME(SOFTWAREVERTEXPROCESSING) RB_NAME(POINTSIZE)
	RB_NAME(POINTSIZE_MIN) RB_NAME(POINTSPRITEENABLE) RB_NAME(POINTSCALEENABLE) RB_NAME(POINTSCALE_A)
	RB_NAME(POINTSCALE_B) RB_NAME(POINTSCALE_C) RB_NAME(MULTISAMPLEANTIALIAS) RB_NAME(MULTISAMPLEMASK)
	RB_NAME(PATCHSEGMENTS) RB_NAME(POINTSIZE_MAX) RB_NAME(INDEXEDVERTEXBLENDENABLE) RB_NAME(COLORWRITEENABLE)
	RB_NAME(TWEENFACTOR) RB_NAME(BLENDOP)
#undef RB_NAME
	case 129: return "WRAP1";
	case 130: return "WRAP2";
	case 131: return "WRAP3";
	case 132: return "WRAP4";
	case 133: return "WRAP5";
	case 134: return "WRAP6";
	default: return nullptr;
	}
}

const char *textureStageStateName(uint32_t state)
{
	switch (state)
	{
#define RB_NAME(x) case TSS_##x: return #x;
	RB_NAME(COLOROP) RB_NAME(COLORARG1) RB_NAME(COLORARG2) RB_NAME(ALPHAOP) RB_NAME(ALPHAARG1) RB_NAME(ALPHAARG2)
	RB_NAME(BUMPENVMAT00) RB_NAME(BUMPENVMAT01) RB_NAME(BUMPENVMAT10) RB_NAME(BUMPENVMAT11) RB_NAME(TEXCOORDINDEX)
	RB_NAME(ADDRESSU) RB_NAME(ADDRESSV) RB_NAME(BORDERCOLOR) RB_NAME(MAGFILTER) RB_NAME(MINFILTER) RB_NAME(MIPFILTER)
	RB_NAME(MIPMAPLODBIAS) RB_NAME(MAXMIPLEVEL) RB_NAME(MAXANISOTROPY) RB_NAME(BUMPENVLSCALE) RB_NAME(BUMPENVLOFFSET)
	RB_NAME(TEXTURETRANSFORMFLAGS) RB_NAME(ADDRESSW) RB_NAME(COLORARG0) RB_NAME(ALPHAARG0) RB_NAME(RESULTARG)
#undef RB_NAME
	default: return nullptr;
	}
}

const char *textureOpName(uint32_t op)
{
	static const char *const names[] = { "?", "DISABLE", "SELECTARG1", "SELECTARG2", "MODULATE", "MODULATE2X",
		"MODULATE4X", "ADD", "ADDSIGNED", "ADDSIGNED2X", "SUBTRACT", "ADDSMOOTH", "BLENDDIFFUSEALPHA",
		"BLENDTEXTUREALPHA", "BLENDFACTORALPHA", "BLENDTEXTUREALPHAPM", "BLENDCURRENTALPHA", "PREMODULATE",
		"MODULATEALPHA_ADDCOLOR", "MODULATECOLOR_ADDALPHA", "MODULATEINVALPHA_ADDCOLOR",
		"MODULATEINVCOLOR_ADDALPHA", "BUMPENVMAP", "BUMPENVMAPLUMINANCE", "DOTPRODUCT3", "MULTIPLYADD", "LERP" };
	return op <= TOP_LERP ? names[op] : "?";
}

const char *primitiveTypeName(uint32_t type)
{
	static const char *const names[] = { "?", "POINTLIST", "LINELIST", "LINESTRIP", "TRIANGLELIST",
		"TRIANGLESTRIP", "TRIANGLEFAN" };
	return type <= PT_TRIANGLEFAN ? names[type] : "?";
}

uint64_t fnv1a64(const void *bytes, size_t size, uint64_t seed)
{
	const uint8_t *p = static_cast<const uint8_t *>(bytes);
	uint64_t h = seed;
	for (size_t i = 0; i < size; ++i)
	{
		h ^= p[i];
		h *= 0x100000001b3ull;
	}
	return h;
}

uint64_t imageHash(const uint8_t *rgba, uint32_t width, uint32_t height)
{
	const uint8_t dims[8] = {
		uint8_t(width), uint8_t(width >> 8), uint8_t(width >> 16), uint8_t(width >> 24),
		uint8_t(height), uint8_t(height >> 8), uint8_t(height >> 16), uint8_t(height >> 24) };
	return fnv1a64(rgba, size_t(width) * height * 4, fnv1a64(dims, sizeof(dims)));
}

FILE *createNew(const char *path, bool binary)
{
	// Whatever is at PATH goes first (remove() takes a link itself, never its
	// target), then the file is created exclusively ("x": O_EXCL, which fails
	// on anything at PATH, a link included): a link planted at an output name
	// is never written through.
	std::remove(path);
	return std::fopen(path, binary ? "wbx" : "wx");
}

bool writePpm(const char *path, const uint8_t *rgba, uint32_t width, uint32_t height)
{
	FILE *f = createNew(path, true);
	if (!f)
		return false;
	std::fprintf(f, "P6\n%u %u\n255\n", width, height);
	bool ok = true;
	for (size_t i = 0; i < size_t(width) * height && ok; ++i)
		ok = std::fwrite(rgba + i * 4, 1, 3, f) == 3;
	return std::fclose(f) == 0 && ok;
}

} // namespace rb
