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

// The game's cursor files natively (native builds; W3DNativeMouse): Windows
// animated cursors (.ANI: RIFF "ACON" with an "anih" header, optional "rate"
// and "seq " chunks and a LIST "fram" of "icon" chunks, each a .CUR or .ICO
// file) decoded to RGBA images, what LoadCursorFromFile gives Win32Mouse on
// Windows. Free of engine and SDL types; every offset and size is checked
// against the data (a malformed file is refused with a reason, never read
// past).
//
// The retail cursors (Data/Cursors of both games, 52 files each) are all
// 32 x 32, 4 bits per pixel with a 16-colour palette and an AND mask, as .CUR
// frames with their hot spot; 38 are animated (8 of them with AF_SEQUENCE,
// rate and sequence chunks). Decoded: 1, 4 and 8 bit palettes, 24 and 32 bit pixels
// (32 bit: the alpha channel when any pixel has one, else the AND mask),
// BI_RGB only; PNG frames (Vista icons) are refused. A pixel the AND mask
// keeps (1) whose colour is not black would invert the screen on Windows:
// none of the retail cursors has one; it is decoded as opaque in its colour.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace w3dnative
{

struct CursorImage
{
	int width = 0, height = 0;
	int hotX = 0, hotY = 0;			///< the hot spot (a .CUR's; 0, 0 for an .ICO)
	std::vector<uint8_t> rgba;		///< width * height * 4, top row first, straight alpha
};

struct AniCursor
{
	std::vector<CursorImage> frames;	///< the icons, in file order
	std::vector<int> sequence;			///< per step, its frame (the "seq " chunk, else 0, 1, ...)
	std::vector<uint32_t> rates;		///< per step, its time in jiffies (1/60 s; "rate", else the header's)
	bool animated() const { return sequence.size() > 1; }
	/// One cycle's time in milliseconds (the steps' times summed in 64 bits:
	/// 4096 steps of up to 0xFFFFFF ms exceed 32 bits; never 0 with steps).
	uint64_t cycleMs() const;
	/// The step shown MS milliseconds after the animation started (cycling).
	size_t stepAt(uint64_t ms) const;
	/// A step's time in milliseconds (jiffies * 1000 / 60, rounded down, at least 1).
	uint32_t stepMs(size_t step) const;
};

/// How the OS display shows a cursor file as one SDL cursor
/// (W3DNativeMouse): a colour cursor of one frame, or an animated cursor of
/// the steps' frames and times, at one hot spot.
struct OsCursorPlan
{
	bool supported = false;
	std::vector<int> frames;		///< per SDL frame, the file's frame
	std::vector<uint32_t> ms;		///< per SDL frame, its time (0: static)
	int hotX = 0, hotY = 0;
	std::string why;				///< when not supported
};
OsCursorPlan planOsCursor(const AniCursor &cursor);

/// Decodes one .CUR or .ICO file (its first image).
bool decodeCursorImage(const uint8_t *data, size_t size, CursorImage &out, std::string *why = nullptr);
/// Decodes an .ANI file; a plain .CUR / .ICO is accepted as a one-frame cursor
/// (LoadCursorFromFile takes both).
bool decodeAniCursor(const uint8_t *data, size_t size, AniCursor &out, std::string *why = nullptr);

} // namespace w3dnative
