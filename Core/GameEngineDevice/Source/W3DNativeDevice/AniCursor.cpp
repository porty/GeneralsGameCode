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

// The game's .ANI / .CUR cursors decoded (AniCursor.h).

#include "W3DNativeDevice/AniCursor.h"

#include <algorithm>
#include <cstring>

namespace w3dnative
{

namespace
{

uint16_t le16(const uint8_t *p)
{
	return uint16_t(p[0] | (p[1] << 8));
}

uint32_t le32(const uint8_t *p)
{
	return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

bool fail(std::string *why, const char *what)
{
	if (why)
		*why = what;
	return false;
}

/// A DIB as an icon stores it: BITMAPINFOHEADER, the palette, the XOR
/// (colour) rows, then the AND mask's rows, bottom-up, the header's height
/// both together.
bool decodeDib(const uint8_t *data, size_t size, CursorImage &out, std::string *why)
{
	if (size < 40)
		return fail(why, "a frame's bitmap header is cut short");
	if (size >= 8 && std::memcmp(data, "\x89PNG", 4) == 0)
		return fail(why, "a PNG frame (not decoded)");
	const uint32_t headerSize = le32(data);
	const int32_t width = int32_t(le32(data + 4));
	const int32_t doubledHeight = int32_t(le32(data + 8));
	const uint16_t bpp = le16(data + 14);
	const uint32_t compression = le32(data + 16);
	const uint32_t colorsUsed = le32(data + 32);
	if (headerSize < 40 || headerSize > size)
		return fail(why, "a frame's bitmap header size is wrong");
	if (width <= 0 || width > 256 || doubledHeight <= 0 || doubledHeight > 512 || (doubledHeight & 1))
		return fail(why, "a frame's size is out of range (1 to 256 pixels; the height field covers colour and mask)");
	if (compression != 0)
		return fail(why, "a frame is compressed (only BI_RGB is decoded)");
	if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)
		return fail(why, "a frame's bits per pixel are not 1, 4, 8, 24 or 32");
	const int w = width, h = doubledHeight / 2;
	size_t paletteCount = 0;
	if (bpp <= 8)
	{
		paletteCount = colorsUsed ? colorsUsed : (size_t(1) << bpp);
		if (paletteCount > (size_t(1) << bpp))
			return fail(why, "a frame's palette is larger than its bits allow");
	}
	const size_t paletteAt = headerSize;
	const size_t xorAt = paletteAt + paletteCount * 4;
	const size_t xorStride = ((size_t(w) * bpp + 31) / 32) * 4;
	const size_t andStride = ((size_t(w) + 31) / 32) * 4;
	const size_t andAt = xorAt + xorStride * h;
	if (xorAt > size || andAt > size || andStride * h > size - andAt)
		return fail(why, "a frame's pixels or mask run past its data");
	out.width = w;
	out.height = h;
	out.rgba.assign(size_t(w) * h * 4, 0);
	bool anyAlpha = false;
	if (bpp == 32)
		for (int y = 0; y < h && !anyAlpha; ++y)
			for (int x = 0; x < w; ++x)
				if (data[xorAt + y * xorStride + x * 4 + 3] != 0)
				{
					anyAlpha = true;
					break;
				}
	for (int row = 0; row < h; ++row)
	{
		const int y = h - 1 - row;	// bottom-up
		const uint8_t *xr = data + xorAt + row * xorStride;
		const uint8_t *ar = data + andAt + row * andStride;
		for (int x = 0; x < w; ++x)
		{
			uint8_t b = 0, g = 0, r = 0, a = 255;
			if (bpp <= 8)
			{
				const int perByte = 8 / bpp;
				const int shift = (perByte - 1 - (x % perByte)) * bpp;
				const size_t index = (xr[x / perByte] >> shift) & ((1u << bpp) - 1);
				if (index < paletteCount)
				{
					const uint8_t *p = data + paletteAt + index * 4;
					b = p[0], g = p[1], r = p[2];
				}
			}
			else
			{
				const uint8_t *p = xr + x * (bpp / 8);
				b = p[0], g = p[1], r = p[2];
				if (bpp == 32 && anyAlpha)
					a = p[3];
			}
			if (!(bpp == 32 && anyAlpha))
			{
				const bool masked = (ar[x / 8] >> (7 - (x % 8))) & 1;
				// AND 1, colour black: the screen shows through. (AND 1 with a
				// colour would invert the screen; kept as an opaque colour.)
				if (masked && r == 0 && g == 0 && b == 0)
					a = 0;
			}
			uint8_t *o = &out.rgba[(size_t(y) * w + x) * 4];
			o[0] = r, o[1] = g, o[2] = b, o[3] = a;
		}
	}
	return true;
}

} // namespace

bool decodeCursorImage(const uint8_t *data, size_t size, CursorImage &out, std::string *why)
{
	// ICONDIR: reserved 0, type 1 (icon) or 2 (cursor), count; then 16-byte entries.
	if (!data || size < 6 + 16)
		return fail(why, "an icon file is cut short");
	const uint16_t type = le16(data + 2), count = le16(data + 4);
	if (le16(data) != 0 || (type != 1 && type != 2) || count == 0)
		return fail(why, "not an icon or cursor file");
	if (size_t(count) * 16 > size - 6)
		return fail(why, "an icon file's directory runs past its data");
	const uint8_t *entry = data + 6;
	const uint32_t bytes = le32(entry + 8), offset = le32(entry + 12);
	if (offset > size || bytes > size - offset)
		return fail(why, "an icon's image runs past its data");
	if (!decodeDib(data + offset, bytes, out, why))
		return false;
	out.hotX = type == 2 ? le16(entry + 4) : 0;
	out.hotY = type == 2 ? le16(entry + 6) : 0;
	if (out.hotX >= out.width || out.hotY >= out.height)
		return fail(why, "a cursor's hot spot lies outside its image");
	return true;
}

bool decodeAniCursor(const uint8_t *data, size_t size, AniCursor &out, std::string *why)
{
	out = AniCursor();
	if (!data || size < 12 || std::memcmp(data, "RIFF", 4) != 0)
	{
		CursorImage image;
		if (!decodeCursorImage(data, size, image, why))
			return false;
		out.frames.push_back(image);
		out.sequence.push_back(0);
		out.rates.push_back(0);
		return true;
	}
	if (std::memcmp(data + 8, "ACON", 4) != 0)
		return fail(why, "a RIFF file that is not an animated cursor (ACON)");
	// The RIFF's length: the file's size less its 8-byte header (the
	// standard), or the whole file's size, which every retail cursor of both
	// games declares (an authoring tool's count; Windows loads them). Any
	// other length is refused, as is anything the chunks do not cover: they
	// tile the file exactly, each odd chunk with its pad byte.
	const size_t declared = le32(data + 4);
	if (declared != size - 8 && declared != size)
		return fail(why, "the RIFF length disagrees with the file's size");
	const size_t end = size;
	uint32_t steps = 0, frames = 0, headerRate = 0, flags = 0;
	bool haveHeader = false;
	std::vector<uint32_t> rates, sequence;
	for (size_t at = 12; at < end;)
	{
		if (end - at < 8)
			return fail(why, "a chunk header is cut short");
		const uint8_t *id = data + at;
		const uint32_t chunk = le32(data + at + 4);
		const size_t body = at + 8;
		if (chunk > end - body)
			return fail(why, "a chunk runs past the file");
		if ((chunk & 1) && chunk + size_t(1) > end - body)
			return fail(why, "an odd chunk's pad byte is missing");
		if (std::memcmp(id, "anih", 4) == 0)
		{
			if (chunk < 36)
				return fail(why, "the anih header is cut short");
			frames = le32(data + body + 4);
			steps = le32(data + body + 8);
			headerRate = le32(data + body + 28);
			flags = le32(data + body + 32);
			haveHeader = true;
		}
		else if (std::memcmp(id, "rate", 4) == 0 || std::memcmp(id, "seq ", 4) == 0)
		{
			std::vector<uint32_t> &v = id[0] == 'r' ? rates : sequence;
			v.clear();
			for (size_t i = 0; i + 4 <= chunk; i += 4)
				v.push_back(le32(data + body + i));
		}
		else if (std::memcmp(id, "LIST", 4) == 0 && chunk >= 4 && std::memcmp(data + body, "fram", 4) == 0)
		{
			const size_t listEnd = body + chunk;
			for (size_t f = body + 4; f < listEnd;)
			{
				if (listEnd - f < 8)
					return fail(why, "an icon chunk's header is cut short");
				const uint32_t iconSize = le32(data + f + 4);
				if (iconSize > listEnd - (f + 8))
					return fail(why, "an icon chunk runs past its list");
				if ((iconSize & 1) && iconSize + size_t(1) > listEnd - (f + 8))
					return fail(why, "an odd icon chunk's pad byte is missing");
				if (std::memcmp(data + f, "icon", 4) == 0)
				{
					CursorImage image;
					if (!decodeCursorImage(data + f + 8, iconSize, image, why))
						return false;
					out.frames.push_back(image);
				}
				f += 8 + iconSize + (iconSize & 1);
			}
		}
		at = body + chunk + (chunk & 1);
	}
	if (!haveHeader)
		return fail(why, "no anih header");
	if (out.frames.empty() || frames != out.frames.size())
		return fail(why, "the frame count differs from the anih header's");
	for (const CursorImage &f : out.frames)
		if (f.width != out.frames[0].width || f.height != out.frames[0].height)
			return fail(why, "frames of different sizes");
	const bool sequenced = (flags & 2) != 0;	// AF_SEQUENCE
	if (steps == 0 || steps > 4096)
		return fail(why, "the step count is out of range");
	if (sequenced)
	{
		if (sequence.size() != steps)
			return fail(why, "AF_SEQUENCE without a sequence of the header's step count");
	}
	else
	{
		if (!sequence.empty() || steps != frames)
			return fail(why, "a sequence or a step count other than the frame count without AF_SEQUENCE");
		for (uint32_t i = 0; i < steps; ++i)
			sequence.push_back(i);
	}
	for (uint32_t s : sequence)
	{
		if (s >= frames)
			return fail(why, "a sequence step names a frame that does not exist");
		out.sequence.push_back(int(s));
	}
	if (!rates.empty() && rates.size() != steps)
		return fail(why, "the rate chunk's length differs from the step count");
	for (uint32_t i = 0; i < steps; ++i)
		out.rates.push_back(rates.empty() ? headerRate : rates[i]);
	return true;
}

uint32_t AniCursor::stepMs(size_t step) const
{
	if (step >= rates.size())
		return 1;
	const uint64_t ms = uint64_t(rates[step]) * 1000 / 60;
	return ms == 0 ? 1 : uint32_t(ms > 0xFFFFFFu ? 0xFFFFFFu : ms);
}

uint64_t AniCursor::cycleMs() const
{
	// 64 bits: up to 4096 steps of at most 0xFFFFFF ms each (2^36), never 0
	// for a sequence (each step at least 1 ms). In 32 bits the sum could
	// wrap to 0 (a division by zero in stepAt: the review of batch 38).
	uint64_t total = 0;
	for (size_t i = 0; i < sequence.size(); ++i)
		total += stepMs(i);
	return total;
}

size_t AniCursor::stepAt(uint64_t ms) const
{
	const uint64_t cycle = cycleMs();
	if (sequence.size() <= 1 || cycle == 0)
		return 0;
	uint64_t t = ms % cycle;
	for (size_t i = 0; i < sequence.size(); ++i)
	{
		const uint32_t d = stepMs(i);
		if (t < d)
			return i;
		t -= d;
	}
	return sequence.size() - 1;
}

// One SDL cursor per file: a single step is a colour cursor of the frame
// that step names (not frame 0), at that frame's hot spot; an animation
// is SDL's animated cursor, which takes one hot spot for all its frames:
// the steps' frames must share theirs (the retail cursors' do), otherwise
// the file is not made an SDL cursor (W3DNativeMouse draws it instead,
// where each frame has its own).
OsCursorPlan planOsCursor(const AniCursor &f)
{
	OsCursorPlan plan;
	if (f.frames.empty() || f.sequence.empty())
	{
		plan.why = "no frames";
		return plan;
	}
	for (size_t step = 0; step < f.sequence.size(); ++step)
	{
		const int frame = f.sequence[step];
		if (frame < 0 || size_t(frame) >= f.frames.size())
		{
			plan.why = "a step names a frame that does not exist";
			return plan;
		}
		const CursorImage &image = f.frames[size_t(frame)];
		if (step == 0)
			plan.hotX = image.hotX, plan.hotY = image.hotY;
		else if (image.hotX != plan.hotX || image.hotY != plan.hotY)
		{
			plan = OsCursorPlan();
			plan.why = "the animation's frames have different hot spots (an SDL animated cursor has one)";
			return plan;
		}
		plan.frames.push_back(frame);
		plan.ms.push_back(f.animated() ? f.stepMs(step) : 0);
	}
	plan.supported = true;
	return plan;
}

} // namespace w3dnative
