// The native W3D client's cursor files (Core/GameEngineDevice/Source/
// W3DNativeDevice/AniCursor.cpp; batch 38):
//
//   native_ani_cursor_test           synthetic .CUR / .ICO / .ANI files built
//                                    here, decoded exactly; malformed ones
//                                    (and every truncation of a valid one)
//                                    refused, never read past (ASan)
//   native_ani_cursor_test --retail  every cursor of Data/Cursors of both
//                                    retail games ($RTS_RETAIL_ZH_DIR,
//                                    $RTS_RETAIL_GENERALS_DIR, else Steam's
//                                    default library): all decode; frames,
//                                    steps and an FNV-1a digest of every
//                                    frame's hot spot and RGBA equal those of
//                                    an independent decoder (a Python reading
//                                    of the same files, batch 38); 77 without
//                                    the installs
#include "W3DNativeDevice/AniCursor.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

void put16(std::vector<uint8_t> &v, uint16_t x)
{
	v.push_back(uint8_t(x)), v.push_back(uint8_t(x >> 8));
}

void put32(std::vector<uint8_t> &v, uint32_t x)
{
	for (int i = 0; i < 4; ++i)
		v.push_back(uint8_t(x >> (8 * i)));
}

void putId(std::vector<uint8_t> &v, const char *id)
{
	v.insert(v.end(), id, id + 4);
}

/// A 4 x 2 cursor (type 2) or icon (type 1) of BPP bits: pixel (x, y) is
/// palette entry / colour (x + 4 y) % 4: black, red, green, blue; the AND
/// mask is set (transparent) for x == 0, so black is see-through there only.
std::vector<uint8_t> makeIcon(uint16_t type, uint16_t bpp, uint16_t hotX, uint16_t hotY)
{
	const int w = 4, h = 2;
	const uint8_t colours[4][3] = { { 0, 0, 0 }, { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 } };	// R, G, B
	std::vector<uint8_t> dib;
	put32(dib, 40);
	put32(dib, w);
	put32(dib, h * 2);
	put16(dib, 1);
	put16(dib, bpp);
	put32(dib, 0);
	put32(dib, 0);
	put32(dib, 0);
	put32(dib, 0);
	const int paletteSize = bpp == 1 ? 2 : bpp <= 8 ? 4 : 0;
	put32(dib, uint32_t(paletteSize));	// colours used
	put32(dib, 0);
	for (int i = 0; i < paletteSize; ++i)
		dib.push_back(colours[i][2]), dib.push_back(colours[i][1]), dib.push_back(colours[i][0]), dib.push_back(0);
	const size_t stride = ((size_t(w) * bpp + 31) / 32) * 4;
	for (int row = 0; row < h; ++row)
	{
		const int y = h - 1 - row;
		std::vector<uint8_t> line(stride, 0);
		for (int x = 0; x < w; ++x)
		{
			const int index = (x + 4 * y) % (bpp == 1 ? 2 : 4);
			if (bpp <= 8)
			{
				const int perByte = 8 / bpp, shift = (perByte - 1 - (x % perByte)) * bpp;
				line[size_t(x / perByte)] |= uint8_t(index << shift);
			}
			else
			{
				uint8_t *p = &line[size_t(x) * (bpp / 8)];
				p[0] = colours[index][2], p[1] = colours[index][1], p[2] = colours[index][0];
				if (bpp == 32)
					p[3] = 0;
			}
		}
		dib.insert(dib.end(), line.begin(), line.end());
	}
	for (int row = 0; row < h; ++row)
	{
		std::vector<uint8_t> mask(4, 0);
		mask[0] = 0x80;	// x == 0
		dib.insert(dib.end(), mask.begin(), mask.end());
	}
	std::vector<uint8_t> file;
	put16(file, 0);
	put16(file, type);
	put16(file, 1);
	file.push_back(uint8_t(w));
	file.push_back(uint8_t(h));
	file.push_back(0);
	file.push_back(0);
	put16(file, hotX);
	put16(file, hotY);
	put32(file, uint32_t(dib.size()));
	put32(file, 22);
	file.insert(file.end(), dib.begin(), dib.end());
	return file;
}

void chunk(std::vector<uint8_t> &v, const char *id, const std::vector<uint8_t> &body)
{
	putId(v, id);
	put32(v, uint32_t(body.size()));
	v.insert(v.end(), body.begin(), body.end());
	if (body.size() & 1)
		v.push_back(0);
}

/// An .ANI of FRAMES icons (hot spots 1, 0 then 2, 1, ...), STEPS steps;
/// with SEQ (AF_SEQUENCE) the sequence 0, N-1, 0, ...; RATES per step (or
/// the header's rate 6 alone).
std::vector<uint8_t> makeAni(uint32_t frames, uint32_t steps, bool seq, bool rates, uint32_t anihFrames = 0)
{
	std::vector<uint8_t> anih;
	put32(anih, 36);
	put32(anih, anihFrames ? anihFrames : frames);
	put32(anih, steps);
	for (int i = 0; i < 4; ++i)
		put32(anih, 0);
	put32(anih, 6);	// jiffies
	put32(anih, 1 | (seq ? 2 : 0));
	std::vector<uint8_t> body;
	putId(body, "ACON");
	chunk(body, "anih", anih);
	if (rates)
	{
		std::vector<uint8_t> r;
		for (uint32_t i = 0; i < steps; ++i)
			put32(r, 3 + i);
		chunk(body, "rate", r);
	}
	if (seq)
	{
		std::vector<uint8_t> s;
		for (uint32_t i = 0; i < steps; ++i)
			put32(s, (i % 2) ? frames - 1 : 0);
		chunk(body, "seq ", s);
	}
	std::vector<uint8_t> list;
	putId(list, "fram");
	for (uint32_t i = 0; i < frames; ++i)
		chunk(list, "icon", makeIcon(2, 4, uint16_t(1 + i % 3), uint16_t(i % 2)));
	chunk(body, "LIST", list);
	std::vector<uint8_t> file;
	putId(file, "RIFF");
	put32(file, uint32_t(body.size()));
	file.insert(file.end(), body.begin(), body.end());
	return file;
}

/// An .ANI of FRAMES icons (frame i's hot spot (i % 4, i % 2)) with explicit
/// steps: RATES (jiffies) per step, and SEQ (AF_SEQUENCE) when not empty.
std::vector<uint8_t> makeAniSteps(uint32_t frames, const std::vector<uint32_t> &rates, const std::vector<uint32_t> &seq)
{
	const uint32_t steps = uint32_t(rates.size());
	std::vector<uint8_t> anih;
	put32(anih, 36);
	put32(anih, frames);
	put32(anih, steps);
	for (int i = 0; i < 4; ++i)
		put32(anih, 0);
	put32(anih, 6);
	put32(anih, 1 | (seq.empty() ? 0 : 2));
	std::vector<uint8_t> body;
	putId(body, "ACON");
	chunk(body, "anih", anih);
	std::vector<uint8_t> r, s;
	for (uint32_t x : rates)
		put32(r, x);
	chunk(body, "rate", r);
	if (!seq.empty())
	{
		for (uint32_t x : seq)
			put32(s, x);
		chunk(body, "seq ", s);
	}
	std::vector<uint8_t> list;
	putId(list, "fram");
	for (uint32_t i = 0; i < frames; ++i)
		chunk(list, "icon", makeIcon(2, 4, uint16_t(i % 4), uint16_t(i % 2)));
	chunk(body, "LIST", list);
	std::vector<uint8_t> file;
	putId(file, "RIFF");
	put32(file, uint32_t(body.size()));
	file.insert(file.end(), body.begin(), body.end());
	return file;
}

/// The RIFF header's length field set to LENGTH.
std::vector<uint8_t> withRiffLength(std::vector<uint8_t> f, uint32_t length)
{
	f[4] = uint8_t(length), f[5] = uint8_t(length >> 8), f[6] = uint8_t(length >> 16), f[7] = uint8_t(length >> 24);
	return f;
}

bool pixelIs(const w3dnative::CursorImage &im, int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
	const uint8_t *p = &im.rgba[(size_t(y) * im.width + x) * 4];
	return p[0] == r && p[1] == g && p[2] == b && p[3] == a;
}

/// The test image's expected pixels: colour (x + 4 y) % 4, black at x == 0
/// transparent (the mask), elsewhere opaque (black too: AND 0).
bool imageRight(const w3dnative::CursorImage &im)
{
	if (im.width != 4 || im.height != 2 || im.rgba.size() != 32)
		return false;
	const uint8_t colours[4][3] = { { 0, 0, 0 }, { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 } };
	for (int y = 0; y < 2; ++y)
		for (int x = 0; x < 4; ++x)
		{
			const int index = (x + 4 * y) % 4;
			const uint8_t alpha = (x == 0 && index == 0) ? 0 : 255;
			const uint8_t *c = colours[index];
			if (!pixelIs(im, x, y, alpha ? c[0] : 0, alpha ? c[1] : 0, alpha ? c[2] : 0, alpha))
				return false;
		}
	return true;
}

int synthetic()
{
	for (uint16_t bpp : { 1, 4, 8, 24, 32 })
	{
		if (bpp == 1)
			continue;	// four colours need two bits: 1 bit is checked below
		w3dnative::CursorImage im;
		std::string why;
		const std::vector<uint8_t> cur = makeIcon(2, bpp, 3, 1);
		const bool ok = w3dnative::decodeCursorImage(cur.data(), cur.size(), im, &why);
		check(ok && imageRight(im) && im.hotX == 3 && im.hotY == 1,
			std::to_string(bpp) + "-bit .CUR: pixels, mask and hot spot (3, 1) decoded" + (ok ? "" : ": " + why));
	}
	{
		// One bit: entries 0 and 1 (black, red) only; the index bit of x + 4y.
		std::vector<uint8_t> ico = makeIcon(1, 1, 0, 0);
		w3dnative::CursorImage im;
		const bool ok = w3dnative::decodeCursorImage(ico.data(), ico.size(), im);
		// With 1 bit the pattern is (x + 4 y) % 2: red at odd x.
		bool right = ok && im.width == 4 && im.height == 2;
		for (int y = 0; right && y < 2; ++y)
			for (int x = 0; x < 4; ++x)
			{
				const bool red = ((x + 4 * y) % 4) & 1;
				const bool seeThrough = !red && x == 0;
				right = right && pixelIs(im, x, y, red ? 255 : 0, 0, 0, seeThrough ? 0 : 255);
			}
		check(right && im.hotX == 0 && im.hotY == 0, "1-bit .ICO: two colours, the mask, no hot spot (an icon)");
	}
	{
		// 32 bits with an alpha channel: the alpha decides, not the mask.
		std::vector<uint8_t> cur = makeIcon(2, 32, 0, 0);
		const size_t pixels = 22 + 40;	// no palette for 32 bits
		cur[pixels + 3] = 128;	// row 0 of the file (bottom row), x 0
		w3dnative::CursorImage im;
		const bool ok = w3dnative::decodeCursorImage(cur.data(), cur.size(), im);
		check(ok && im.rgba[(size_t(1) * 4 + 0) * 4 + 3] == 128 && im.rgba[(size_t(1) * 4 + 1) * 4 + 3] == 0,
			"32-bit with alpha: the channel decides (128 kept, 0 transparent), the mask is not read");
	}
	{
		w3dnative::AniCursor ani;
		std::string why;
		const std::vector<uint8_t> file = makeAni(3, 5, true, true);
		const bool ok = w3dnative::decodeAniCursor(file.data(), file.size(), ani, &why);
		const std::vector<int> seq = { 0, 2, 0, 2, 0 };
		const std::vector<uint32_t> rates = { 3, 4, 5, 6, 7 };
		check(ok && ani.frames.size() == 3 && ani.sequence == seq && ani.rates == rates && imageRight(ani.frames[2])
				&& ani.frames[1].hotX == 2 && ani.frames[1].hotY == 1 && ani.animated(),
			"an .ANI with AF_SEQUENCE, a sequence and rates: frames, steps, hot spots" + (ok ? "" : ": " + why));
		// Steps of 3, 4, 5, 6, 7 jiffies: 50, 66, 83, 100, 116 ms (cycle 415).
		check(ani.stepMs(0) == 50 && ani.stepMs(1) == 66 && ani.cycleMs() == 415 && ani.stepAt(0) == 0 && ani.stepAt(49) == 0
				&& ani.stepAt(50) == 1 && ani.stepAt(116) == 2 && ani.stepAt(414) == 4 && ani.stepAt(415) == 0 && ani.stepAt(415 * 7 + 60) == 1,
			"the animation's timing: jiffies to milliseconds, steps found by time, cycling");
	}
	{
		w3dnative::AniCursor ani;
		const std::vector<uint8_t> file = makeAni(2, 2, false, false);
		const bool ok = w3dnative::decodeAniCursor(file.data(), file.size(), ani);
		check(ok && ani.sequence == std::vector<int>({ 0, 1 }) && ani.rates == std::vector<uint32_t>({ 6, 6 }),
			"an .ANI without a sequence: frames in order at the header's rate");
	}
	{
		w3dnative::AniCursor ani;
		const std::vector<uint8_t> cur = makeIcon(2, 4, 1, 1);
		check(w3dnative::decodeAniCursor(cur.data(), cur.size(), ani) && ani.frames.size() == 1 && !ani.animated() && ani.stepAt(12345) == 0,
			"a plain .CUR given as a cursor file: one frame, not animated (LoadCursorFromFile takes both)");
	}
	// Refused: each with its reason.
	struct Bad
	{
		const char *what;
		std::vector<uint8_t> data;
	};
	std::vector<Bad> bad;
	bad.push_back({ "the header's frame count differs from the icons", makeAni(3, 3, false, false, 4) });
	bad.push_back({ "AF_SEQUENCE without a sequence", [] {
		std::vector<uint8_t> f = makeAni(2, 2, false, false);
		f[12 + 8 + 32] |= 2;	// the anih flags
		return f;
	}() });
	bad.push_back({ "more steps than frames without a sequence", makeAni(2, 3, false, false) });
	{
		std::vector<uint8_t> f = makeIcon(2, 4, 9, 0);	// hot spot outside 4 x 2
		bad.push_back({ "a hot spot outside the image", f });
	}
	{
		std::vector<uint8_t> f = makeIcon(2, 4, 0, 0);
		f[22 + 16] = 1;	// BI_RLE8
		bad.push_back({ "a compressed bitmap", f });
	}
	{
		std::vector<uint8_t> f = makeIcon(2, 4, 0, 0);
		f[22 + 14] = 2;	// 2 bits per pixel
		bad.push_back({ "2 bits per pixel", f });
	}
	{
		std::vector<uint8_t> f = makeIcon(2, 4, 0, 0);
		f[18] = 0xFF, f[19] = 0xFF;	// the image's offset
		bad.push_back({ "an image offset past the file", f });
	}
	{
		std::vector<uint8_t> f = makeIcon(2, 4, 0, 0);
		f[22 + 4] = 0, f[22 + 5] = 2;	// width 512
		bad.push_back({ "a width past 256", f });
	}
	{
		std::vector<uint8_t> f = makeIcon(2, 4, 0, 0);
		f[22 + 32] = 200;	// 200 palette entries for 4 bits
		bad.push_back({ "a palette larger than its bits", f });
	}
	{
		std::vector<uint8_t> f = makeIcon(2, 4, 0, 0);
		const uint8_t png[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
		std::memcpy(&f[22], png, 8);
		bad.push_back({ "a PNG frame", f });
	}
	{
		std::vector<uint8_t> f = makeAni(1, 1, false, false);
		std::memcpy(&f[8], "WAVE", 4);
		bad.push_back({ "a RIFF file of another kind", f });
	}
	for (const Bad &b : bad)
	{
		w3dnative::AniCursor ani;
		std::string why;
		const bool ok = w3dnative::decodeAniCursor(b.data.data(), b.data.size(), ani, &why);
		check(!ok && !why.empty(), std::string("refused: ") + b.what + " (" + why + ")");
	}
	// A sequence step naming a missing frame.
	{
		std::vector<uint8_t> f = makeAni(2, 2, true, false);
		// The seq chunk follows anih (8 + 36): its second entry (1) becomes 5.
		const size_t seqBody = 12 + 8 + 36 + 8;
		f[seqBody + 4] = 5;
		w3dnative::AniCursor ani;
		std::string why;
		check(!w3dnative::decodeAniCursor(f.data(), f.size(), ani, &why) && why.find("frame") != std::string::npos,
			"refused: a sequence step naming frame 5 of 2 (" + why + ")");
	}
	// Step times summing to 2^32 ms or more (review of batch 38: a 32-bit sum
	// wrapped to 0 and stepAt divided by it, SIGFPE): Fable's case, 256 steps
	// at the 0xFFFFFF ms clamp and 16 of one jiffy (16 ms); Astra's, 256
	// rates of UINT32_MAX, one of 15 jiffies (250 ms) and six of 0 (1 ms each).
	{
		struct Long
		{
			const char *what;
			std::vector<uint32_t> rates;
		};
		std::vector<Long> cases(2);
		cases[0].what = "256 x 0x7FFFFFFF jiffies (clamped) + 16 x 1";
		cases[0].rates.assign(256, 0x7FFFFFFFu);
		cases[0].rates.insert(cases[0].rates.end(), 16, 1u);
		cases[1].what = "256 x UINT32_MAX + 15 + 6 x 0 jiffies";
		cases[1].rates.assign(256, 0xFFFFFFFFu);
		cases[1].rates.push_back(15);
		cases[1].rates.insert(cases[1].rates.end(), 6, 0u);
		for (const Long &c : cases)
		{
			const std::vector<uint32_t> seq(c.rates.size(), 0);
			const std::vector<uint8_t> file = makeAniSteps(1, c.rates, seq);
			w3dnative::AniCursor ani;
			std::string why;
			const bool ok = w3dnative::decodeAniCursor(file.data(), file.size(), ani, &why);
			const uint64_t cycle = ok ? uint64_t(ani.cycleMs()) : 0;
			check(ok && cycle == (uint64_t(1) << 32), std::string("a cycle of 2^32 ms (") + c.what + "): decoded, cycleMs() "
				+ std::to_string(cycle) + (ok ? "" : ": " + why));
			if (!ok || cycle == 0)
				continue;	// (stepAt would divide by zero: the defect itself)
			const size_t last = c.rates.size() - 1;
			const uint64_t clampEnd = uint64_t(256) * 0xFFFFFFu;
			check(ani.stepAt(0) == 0 && ani.stepAt(clampEnd - 1) == 255 && ani.stepAt(clampEnd) == 256 && ani.stepAt((uint64_t(1) << 32) - 1) == last
					&& ani.stepAt(uint64_t(1) << 32) == 0 && ani.stepAt((uint64_t(1) << 32) * 3 + clampEnd) == 256,
				std::string("its steps found by time across 2^32 ms, cycling (") + c.what + ")");
		}
	}
	// The RIFF length (review of batch 38: a declared length past the data was
	// clamped, trailing bytes ignored). Accepted: the standard length (the
	// file's size less the 8-byte header) and the retail files' (all 52 of
	// both games declare the whole file's size); refused: anything else, a
	// partial chunk header, a missing pad byte, a partial icon header.
	{
		const std::vector<uint8_t> good = makeAni(3, 5, true, true);
		const uint32_t size = uint32_t(good.size());
		w3dnative::AniCursor ani;
		std::string why;
		check(w3dnative::decodeAniCursor(good.data(), good.size(), ani, &why), "the standard RIFF length (size - 8) is accepted" + why);
		const std::vector<uint8_t> retailLength = withRiffLength(good, size);
		check(w3dnative::decodeAniCursor(retailLength.data(), retailLength.size(), ani, &why),
			"the retail files' RIFF length (the whole file's size) is accepted" + why);
		std::vector<Bad> riff;
		riff.push_back({ "a RIFF length 100 bytes past the data", withRiffLength(good, size + 100) });
		riff.push_back({ "a RIFF length 2 bytes short of the chunks", withRiffLength(good, size - 10) });
		{
			std::vector<uint8_t> f = good;
			f.insert(f.end(), { 1, 2, 3 });
			riff.push_back({ "3 bytes after the RIFF's length", f });
		}
		{
			std::vector<uint8_t> f = good;
			f.insert(f.end(), { 'j', 'u', 'n' });
			riff.push_back({ "a partial chunk header inside the RIFF's length", withRiffLength(f, size - 8 + 3) });
		}
		{
			std::vector<uint8_t> f = good;
			putId(f, "junk");
			put32(f, 3);
			f.insert(f.end(), { 1, 2, 3 });	// no pad byte
			riff.push_back({ "an odd chunk without its pad byte", withRiffLength(f, uint32_t(f.size()) - 8) });
		}
		{
			// The LIST "fram" (the last chunk) 4 bytes longer: a partial icon header.
			std::vector<uint8_t> f = good;
			size_t at = 12;
			while (at + 8 <= f.size() && std::memcmp(&f[at], "LIST", 4) != 0)
				at += 8 + (f[at + 4] | (f[at + 5] << 8)) + ((f[at + 4] & 1));
			const uint32_t list = uint32_t(f[at + 4] | (f[at + 5] << 8) | (f[at + 6] << 16));
			f[at + 4] = uint8_t(list + 4), f[at + 5] = uint8_t((list + 4) >> 8), f[at + 6] = uint8_t((list + 4) >> 16);
			f.insert(f.end(), { 'i', 'c', 'o', 'n' });
			riff.push_back({ "a partial icon header at the end of the frame list", withRiffLength(f, uint32_t(f.size()) - 8) });
		}
		for (const Bad &b : riff)
		{
			why.clear();
			const bool ok = w3dnative::decodeAniCursor(b.data.data(), b.data.size(), ani, &why);
			check(!ok && !why.empty(), std::string("refused: ") + b.what + " (" + why + ")");
		}
		// Every truncation of the retail-length file is refused too.
		int decoded = 0;
		for (size_t n = 0; n < retailLength.size(); ++n)
		{
			std::vector<uint8_t> cut(retailLength.begin(), retailLength.begin() + ptrdiff_t(n));
			decoded += w3dnative::decodeAniCursor(cut.data(), cut.size(), ani) ? 1 : 0;
		}
		check(decoded == 0, "every truncation of the retail-length .ANI is refused (" + std::to_string(decoded) + " decoded)");
	}
	// What SDL shows in the OS display (W3DNativeMouse; review of batch 38: a
	// one-step sequence naming frame 1 showed frame 0 with frame 0's hot spot).
	{
		const std::vector<uint8_t> one = makeAniSteps(2, { 6 }, { 1 });
		w3dnative::AniCursor ani;
		std::string why;
		const bool ok = w3dnative::decodeAniCursor(one.data(), one.size(), ani, &why);
		const w3dnative::OsCursorPlan plan = w3dnative::planOsCursor(ani);
		check(ok && plan.supported && plan.frames == std::vector<int>({ 1 }) && plan.hotX == 1 && plan.hotY == 1,
			"a one-step sequence naming frame 1: SDL's static cursor is frame 1 with its hot spot (1, 1) (frames "
				+ std::string(plan.frames.empty() ? "none" : std::to_string(plan.frames[0])) + ", hot spot " + std::to_string(plan.hotX) + ", "
				+ std::to_string(plan.hotY) + ")" + (ok ? "" : ": " + why));
		const std::vector<uint8_t> two = makeAniSteps(3, { 6, 7, 8 }, { 2, 1, 2 });
		w3dnative::AniCursor ani2;
		const bool ok2 = w3dnative::decodeAniCursor(two.data(), two.size(), ani2, &why);
		const w3dnative::OsCursorPlan differ = w3dnative::planOsCursor(ani2);
		check(ok2 && !differ.supported && !differ.why.empty(),
			"an animation whose frames have different hot spots is not made an SDL cursor (one hot spot for all): " + differ.why);
		const std::vector<uint8_t> same = makeAniSteps(5, { 6, 7, 8 }, { 4, 0, 4 });	// frames 0 and 4: hot spot (0, 0)
		w3dnative::AniCursor ani3;
		const bool ok3 = w3dnative::decodeAniCursor(same.data(), same.size(), ani3, &why);
		const w3dnative::OsCursorPlan animated = w3dnative::planOsCursor(ani3);
		check(ok3 && animated.supported && animated.frames == std::vector<int>({ 4, 0, 4 }) && animated.ms == std::vector<uint32_t>({ 100, 116, 133 })
				&& animated.hotX == 0 && animated.hotY == 0,
			"an animation of frames sharing a hot spot: SDL's frames in sequence order with their times");
	}
	// Every truncation of a valid animated file is refused or decodes, never
	// reads past (ASan builds check the latter).
	{
		const std::vector<uint8_t> file = makeAni(3, 5, true, true);
		int decoded = 0;
		for (size_t n = 0; n < file.size(); ++n)
		{
			std::vector<uint8_t> cut(file.begin(), file.begin() + ptrdiff_t(n));
			w3dnative::AniCursor ani;
			decoded += w3dnative::decodeAniCursor(cut.data(), cut.size(), ani) ? 1 : 0;
		}
		check(decoded == 0, "every truncation of a valid .ANI is refused (" + std::to_string(file.size()) + " lengths, " + std::to_string(decoded)
			+ " decoded)");
	}
	return s_failures;
}

uint64_t fnv(uint64_t h, const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; ++i)
		h = (h ^ p[i]) * 0x100000001b3ull;
	return h;
}

int retail()
{
	struct Game
	{
		const char *name, *env, *steam;
	};
	const Game games[] = {
		{ "Zero Hour", "RTS_RETAIL_ZH_DIR", "Command & Conquer Generals - Zero Hour" },
		{ "Generals", "RTS_RETAIL_GENERALS_DIR", "Command and Conquer Generals" },
	};
	int found = 0;
	for (const Game &g : games)
	{
		std::filesystem::path dir;
		if (const char *e = std::getenv(g.env))
			dir = e;
		else if (const char *home = std::getenv("HOME"))
			dir = std::filesystem::path(home) / ".local/share/Steam/steamapps/common" / g.steam;
		std::filesystem::path cursors;
		std::error_code ec;
		for (const auto &entry : std::filesystem::directory_iterator(dir / "Data", ec))
		{
			std::string n = entry.path().filename().string();
			std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return char(std::tolower(c)); });
			if (n == "cursors")
				cursors = entry.path();
		}
		if (cursors.empty())
		{
			std::printf("%s: no Data/Cursors under %s\n", g.name, dir.c_str());
			continue;
		}
		++found;
		std::vector<std::filesystem::path> files;
		for (const auto &entry : std::filesystem::directory_iterator(cursors, ec))
			if (entry.is_regular_file())
				files.push_back(entry.path());
		auto lower = [](const std::filesystem::path &p) {
			std::string n = p.filename().string();
			std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return char(std::tolower(c)); });
			return n;
		};
		std::sort(files.begin(), files.end(), [&](const auto &a, const auto &b) { return lower(a) < lower(b); });
		int decoded = 0, frames = 0, steps = 0, animated = 0, size32 = 0, osPlans = 0;
		uint64_t digest = 0xcbf29ce484222325ull;
		std::string failed;
		for (const auto &path : files)
		{
			std::ifstream in(path, std::ios::binary);
			const std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
			w3dnative::AniCursor ani;
			std::string why;
			if (!w3dnative::decodeAniCursor(data.data(), data.size(), ani, &why))
			{
				failed += " " + path.filename().string() + " (" + why + ")";
				continue;
			}
			++decoded;
			frames += int(ani.frames.size());
			steps += int(ani.sequence.size());
			animated += ani.animated() ? 1 : 0;
			osPlans += w3dnative::planOsCursor(ani).supported ? 1 : 0;
			for (const w3dnative::CursorImage &f : ani.frames)
			{
				size32 += (f.width == 32 && f.height == 32) ? 1 : 0;
				const uint8_t hot[2] = { uint8_t(f.hotX), uint8_t(f.hotY) };
				digest = fnv(digest, hot, 2);
				digest = fnv(digest, f.rgba.data(), f.rgba.size());
			}
		}
		char text[256];
		std::snprintf(text, sizeof(text), "%s: %d of %zu cursor files decode; %d frames (all 32 x 32: %d), %d steps, %d animated; digest %016llx; SDL cursors %d",
			g.name, decoded, files.size(), frames, size32, steps, animated, (unsigned long long)digest, osPlans);
		// The independent decoder's numbers (both games ship the same 52 files).
		check(decoded == 52 && files.size() == 52 && frames == 296 && size32 == 296 && steps == 325 && animated == 38
				&& digest == 0xa1cf9a946c6cf868ull && osPlans == 52,
			std::string(text) + (failed.empty() ? "" : "; failed:" + failed));
	}
	if (found == 0)
	{
		std::printf("SKIP: no retail install's Data/Cursors\n");
		return -1;
	}
	return s_failures;
}

} // namespace

int main(int argc, char **argv)
{
	const bool wantRetail = argc > 1 && std::strcmp(argv[1], "--retail") == 0;
	const int failures = wantRetail ? retail() : synthetic();
	if (failures < 0)
		return 77;
	std::printf("%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
	return failures == 0 ? 0 : 1;
}
