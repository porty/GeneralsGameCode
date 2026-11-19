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


// The GL backend's fixed-function emulation (internal): a ProgramKey holds
// everything of a draw's state that changes the generated GLSL; generate()
// writes the vertex and fragment programs for it. Values that change no code
// (matrices, colours, fog distances, the alpha reference, light parameters)
// are uniforms. The arithmetic follows SoftwareDevice.cpp's step for step
// (transformVertex, shadePixel): the same lighting model, texture coordinate
// generation and transforms, stage combiner, fog and alpha test.

#pragma once

#include "RenderBackend/Types.h"

#include <string>

namespace rb
{
namespace glsl
{

enum : uint8_t { TEX_NONE = 0, TEX_2D, TEX_CUBE, TEX_3D };
enum : uint8_t { SRC_MATERIAL = 0, SRC_DIFFUSE, SRC_SPECULAR };

struct StageKey
{
	uint8_t colorOp, alphaOp;
	uint8_t colorArg[3], alphaArg[3];	// ARG0, ARG1, ARG2
	uint8_t resultTemp;					// RESULTARG is TEMP
	uint8_t texture;					// TEX_*: what is bound (TEX_NONE samples white)
	uint8_t coordCount;					// the PROJECTED divide's components (2 for 2D, 3 for cube / volume, else TTFF's)
	uint8_t projected;
	uint8_t tciMode;					// TCI_* >> 16 (0 for pretransformed vertices: generation is vertex processing)
	uint8_t tciSet;						// the low word & 7
	uint8_t ttffCount;					// 0: no texture matrix
	uint8_t filter;						// FILTER_* bits
};

enum : uint8_t
{
	FILTER_MAG_SPLIT = 1,	// magnified pixels sample u_texM<stage>: the kernels differ, or the stage is anisotropic
	FILTER_ANISOTROPIC = 2	// minified pixels through textureGrad (the driver's anisotropic footprint); always with FILTER_MAG_SPLIT
};

/// The texture unit of stage S's magnification sampler (FILTER_MAG_SPLIT).
const unsigned MAG_UNIT_BASE = 8;

struct ProgramKey
{
	uint32_t fvf;
	uint8_t pretransformed;
	uint8_t clipControl;				// ARB_clip_control: GL takes D3D's 0..1 depth
	uint8_t lighting;
	uint8_t lightCount;
	uint8_t lightTypes[MAX_LIGHTS];	// LIGHT_* of the enabled lights, in order
	uint8_t materialSource[4];			// diffuse, ambient, specular, emissive: SRC_*
	uint8_t localViewer, specular, normalize;
	uint8_t fog, fogTable, fogVertex, rangeFog, affine;
	uint8_t clipPlanes;					// mask
	uint8_t flat;
	uint8_t alphaFunc;					// CMP_*, 0 = no alpha test
	uint8_t zbias;
	uint8_t points, pointScale, pointSprite;
	uint8_t stages;						// active stages
	uint8_t pad[3];
	StageKey stage[MAX_TEXTURE_STAGES];
};

/// The uniform names generate() uses (GLDevice.cpp sets them).
struct Programs
{
	std::string vertex, fragment;
};

Programs generate(const ProgramKey &key);

/// D3D8 texture coordinate floats of set SET (FVF), 0 beyond the FVF's sets.
unsigned texCoordFloats(uint32_t fvf, unsigned set);

} // namespace glsl
} // namespace rb
