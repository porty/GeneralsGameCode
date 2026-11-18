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

// The shim's built-in bitmap font (WinGdi.cpp draws GDI text with it): one
// 5 x 9 glyph per printable ASCII character (rows 0-6 above the baseline,
// 7-8 the descenders), a hollow box for every other character. Written for
// this port (no font file, no third-party glyphs).

#pragma once

#include <cstdint>

namespace d3d8shim
{
namespace font
{

constexpr int GLYPH_WIDTH = 5;	///< columns of a glyph
constexpr int GLYPH_ROWS = 9;		///< rows: 7 above the baseline, 2 below
constexpr int ASCENT_ROWS = 7;

/// The glyph of CH: GLYPH_ROWS masks, bit 4 the leftmost column.
const uint8_t *glyph(uint32_t ch);
/// Whether CH has a glyph of its own (not the box).
bool hasGlyph(uint32_t ch);

} // namespace font
} // namespace d3d8shim
