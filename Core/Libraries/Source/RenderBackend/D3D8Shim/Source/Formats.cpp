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

// D3DFORMAT at the seam (Shim.h): formconv.cpp's tables, value for value
// (WW3DFormatToD3DFormatConversionArray, WW3DZFormatToD3DFormatConversionArray
// and their inverses), so the shim and the engine agree on every format.

#include "D3D8Shim/Shim.h"

namespace d3d8shim
{

namespace
{

// formconv.cpp's WW3DFormatToD3DFormatConversionArray, indexed by rb::Format
// (= WW3DFormat).
const D3DFORMAT kFromRb[rb::FMT_COUNT] = {
	D3DFMT_UNKNOWN, D3DFMT_R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_R5G6B5, D3DFMT_X1R5G5B5,
	D3DFMT_A1R5G5B5, D3DFMT_A4R4G4B4, D3DFMT_R3G3B2, D3DFMT_A8, D3DFMT_A8R3G3B2, D3DFMT_X4R4G4B4,
	D3DFMT_A8P8, D3DFMT_P8, D3DFMT_L8, D3DFMT_A8L8, D3DFMT_A4L4, D3DFMT_V8U8, D3DFMT_L6V5U5,
	D3DFMT_X8L8V8U8, D3DFMT_DXT1, D3DFMT_DXT2, D3DFMT_DXT3, D3DFMT_DXT4, D3DFMT_DXT5,
};

// formconv.cpp's WW3DZFormatToD3DFormatConversionArray, indexed by rb::DepthFormat.
const D3DFORMAT kFromRbDepth[rb::ZFMT_COUNT] = {
	D3DFMT_UNKNOWN, D3DFMT_D16_LOCKABLE, D3DFMT_D32, D3DFMT_D15S1, D3DFMT_D24S8, D3DFMT_D16, D3DFMT_D24X8,
	D3DFMT_D24X4S4,
};

} // namespace

D3DFORMAT fromRbFormat(rb::Format format)
{
	return format < rb::FMT_COUNT ? kFromRb[format] : D3DFMT_UNKNOWN;
}

rb::Format toRbFormat(D3DFORMAT format)
{
	// formconv.cpp's D3DFormat_To_WW3DFormat: the inverse of the table (its
	// Init_D3D_To_WW3_Conversion fills exactly the table's formats; every
	// other value, D3DFMT_UNKNOWN included, is WW3D_FORMAT_UNKNOWN).
	if (format == D3DFMT_UNKNOWN)
		return rb::FMT_UNKNOWN;
	for (uint32_t i = 1; i < rb::FMT_COUNT; ++i)
		if (kFromRb[i] == format)
			return rb::Format(i);
	return rb::FMT_UNKNOWN;
}

D3DFORMAT fromRbDepthFormat(rb::DepthFormat format)
{
	return format < rb::ZFMT_COUNT ? kFromRbDepth[format] : D3DFMT_UNKNOWN;
}

rb::DepthFormat toRbDepthFormat(D3DFORMAT format)
{
	if (format == D3DFMT_UNKNOWN)
		return rb::ZFMT_UNKNOWN;
	for (uint32_t i = 1; i < rb::ZFMT_COUNT; ++i)
		if (kFromRbDepth[i] == format)
			return rb::DepthFormat(i);
	return rb::ZFMT_UNKNOWN;
}

namespace
{

/// A * B, or UINT64_MAX when the product does not fit.
uint64_t mulSaturated(uint64_t a, uint64_t b)
{
	return a != 0 && b > UINT64_MAX / a ? UINT64_MAX : a * b;
}

} // namespace

uint64_t levelBytes(D3DFORMAT format, uint32_t width, uint32_t height, uint32_t depth)
{
	// In 64 bits throughout (the block rounding too: (2^32 - 1 + 3) / 4 in
	// 32 bits is 0), saturating rather than wrapping: a file's header claiming
	// 2^31 x 2^31 x 4 bytes must not look like an empty level.
	uint64_t units = width, rows = height, unitBytes = 0;
	const rb::Format f = toRbFormat(format);
	if (f != rb::FMT_UNKNOWN)
	{
		unitBytes = rb::formatBytes(f);
		if (rb::formatIsCompressed(f))
			units = (uint64_t(width) + 3) / 4, rows = (uint64_t(height) + 3) / 4;
	}
	else
		switch (format)
		{
		case D3DFMT_D16_LOCKABLE: case D3DFMT_D16: case D3DFMT_D15S1: unitBytes = 2; break;
		case D3DFMT_D32: case D3DFMT_D24S8: case D3DFMT_D24X8: case D3DFMT_D24X4S4: unitBytes = 4; break;
		default: return 0;
		}
	return mulSaturated(mulSaturated(mulSaturated(units, rows), unitBytes), depth);
}

} // namespace d3d8shim
