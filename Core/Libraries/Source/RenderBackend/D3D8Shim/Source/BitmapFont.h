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
// this port (no font file, no third-party glyphs). Laid out with Arial's
// metrics (below): WinGdi.cpp scales each glyph into its Arial advance.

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
/// The first and last columns of CH's glyph with a set pixel; false for a
/// blank glyph (the space).
bool inkColumns(uint32_t ch, int &first, int &last);

// The font's metrics are Arial's (batch 39; the engine asks for Arial and
// lays text out by GDI's extents): Arial's vertical metrics (units of its
// 2048-unit em: the Windows ascent and descent, the cap height, the average
// character width) and its advance widths, which are Helvetica's (Arial
// was drawn to Helvetica's widths, Liberation Sans to Arial's): the Adobe
// Core 14 metrics of Helvetica and Helvetica-Bold, in thousandths of the em.
constexpr int EM_UNITS = 2048;
constexpr int ASCENT_UNITS = 1854;		///< usWinAscent
constexpr int DESCENT_UNITS = 434;		///< usWinDescent
constexpr int CAP_UNITS = 1467;			///< sCapHeight
constexpr int AVERAGE_UNITS = 904;		///< xAvgCharWidth, regular
constexpr int AVERAGE_BOLD_UNITS = 983;	///< xAvgCharWidth, bold
/// CH's advance in thousandths of the em, regular or bold: Arial's for ' '
/// to '~', a digit's (556) for any other character (drawn as the box).
int advanceUnits(uint32_t ch, bool bold);
/// The widest advance of the table (thousandths of the em).
int maxAdvanceUnits(bool bold);

} // namespace font
} // namespace d3d8shim
