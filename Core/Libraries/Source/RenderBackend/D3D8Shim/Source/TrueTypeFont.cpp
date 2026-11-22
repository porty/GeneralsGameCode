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

// The font files behind the shim's GDI text and stb_truetype's rasterizer
// (TrueTypeFont.h says what is searched and why).

#include "TrueTypeFont.h"

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <string>
#include <strings.h>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// stb_truetype, its functions local to this unit (another library of the
// process may carry its own copy). Third-party code: its warnings are not
// this project's.
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wold-style-cast"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
// Its allocations (batch 41b, the review): through operator new's nothrow
// form (a test's allocation-injection harness sees them), a failure noted
// for the thread, so that the glyph code tells a glyph stb_truetype could not
// build from an empty one (stb_truetype answers both with no vertices). Its
// assertions hold as before, but for those a failed allocation leads to
// (stbtt__new_active asserts its allocation).
namespace d3d8shim
{
namespace ttf
{
namespace stbmem
{
thread_local bool t_failed = false;
inline void *allocate(size_t n)
{
	void *p = ::operator new(n ? n : 1, std::nothrow);
	if (!p)
		t_failed = true;
	return p;
}
inline void release(void *p)
{
	::operator delete(p);
}
} // namespace stbmem
} // namespace ttf
} // namespace d3d8shim
#define STBTT_malloc(x, u) ((void)(u), d3d8shim::ttf::stbmem::allocate(x))
#define STBTT_free(x, u) ((void)(u), d3d8shim::ttf::stbmem::release(x))
#define STBTT_assert(x) assert((x) || d3d8shim::ttf::stbmem::t_failed)
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace d3d8shim
{
namespace ttf
{

namespace
{

/// Arial's xAvgCharWidth (2048ths, regular and bold), which Windows' GDI
/// reports as tmAveCharWidth and scales a width asked for by (FontCharsClass's
/// "Generals" fonts ask for 0.4 em). Liberation Sans and Arimo have Arial's
/// advances but an OS/2 table of version 3, whose xAvgCharWidth averages
/// every glyph (1187 and 1248): taken from them, the "Generals" text would
/// come out a quarter narrower than Windows draws it.
constexpr int ARIAL_AVERAGE = 904, ARIAL_BOLD_AVERAGE = 983;

/// The file names tried for a family and weight, best first (lower case).
/// "arial.ttf" etc. are Windows' own files (and macOS's, as "Arial.ttf",
/// "Arial Bold.ttf"; Debian's ttf-mscorefonts-installer names them
/// "Arial_Bold.ttf", "Times_New_Roman.ttf", ...).
const char *const kSansRegular[] = { "arial.ttf", "liberationsans-regular.ttf", "arimo-regular.ttf", nullptr };
const char *const kSansBold[] = { "arialbd.ttf", "arial bold.ttf", "arial_bold.ttf", "liberationsans-bold.ttf", "arimo-bold.ttf", nullptr };
const char *const kSerifRegular[] = { "times.ttf", "times new roman.ttf", "times_new_roman.ttf", "liberationserif-regular.ttf", "tinos-regular.ttf",
	nullptr };
const char *const kSerifBold[] = { "timesbd.ttf", "times new roman bold.ttf", "times_new_roman_bold.ttf", "liberationserif-bold.ttf",
	"tinos-bold.ttf", nullptr };
const char *const kMonoRegular[] = { "cour.ttf", "courier new.ttf", "courier_new.ttf", "liberationmono-regular.ttf", "cousine-regular.ttf",
	nullptr };
const char *const kMonoBold[] = { "courbd.ttf", "courier new bold.ttf", "courier_new_bold.ttf", "liberationmono-bold.ttf", "cousine-bold.ttf",
	nullptr };
const char *const kTahomaRegular[] = { "tahoma.ttf", nullptr };
const char *const kTahomaBold[] = { "tahomabd.ttf", "tahoma bold.ttf", nullptr };

const char *const *chain(Family family, bool bold)
{
	switch (family)
	{
	case Family::Serif: return bold ? kSerifBold : kSerifRegular;
	case Family::Mono: return bold ? kMonoBold : kMonoRegular;
	case Family::Tahoma: return bold ? kTahomaBold : kTahomaRegular;
	default: return bold ? kSansBold : kSansRegular;
	}
}

/// Whether NAME (a chain entry) is one of Windows' own Arial files.
bool arialFile(const char *name)
{
	return std::strcmp(name, "arial.ttf") == 0 || std::strcmp(name, "arialbd.ttf") == 0 || std::strcmp(name, "arial bold.ttf") == 0
		|| std::strcmp(name, "arial_bold.ttf") == 0;
}

/// Every name of every chain, once (the search looks for these).
std::vector<const char *> allNames()
{
	std::vector<const char *> names;
	for (int f = 0; f < FAMILY_COUNT; ++f)
		for (int b = 0; b < 2; ++b)
			for (const char *const *n = chain(Family(f), b != 0); *n; ++n)
			{
				bool seen = false;
				for (const char *m : names)
					seen = seen || std::strcmp(m, *n) == 0;
				if (!seen)
					names.push_back(*n);
			}
	return names;
}

uint16_t u16(const uint8_t *p) { return uint16_t(p[0] << 8 | p[1]); }
int16_t s16(const uint8_t *p) { return int16_t(u16(p)); }
uint32_t u32(const uint8_t *p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

/// A table of the file at DATA (SIZE bytes, its table directory inside it):
/// its offset and length, the table inside the file and after the
/// directory; false when absent (the first entry with TAG counts, as for
/// stb_truetype). Batch 41c (the review of 41b): an offset of 0 passed, and
/// stb_truetype takes a table at offset 0 for none (a glyf there sent it to
/// the CFF outlines, which nothing had checked).
bool table(const uint8_t *data, size_t size, const char *tag, uint32_t &offset, uint32_t &length)
{
	const uint16_t n = u16(data + 4);
	for (uint32_t i = 0; i < n; ++i)
	{
		const uint8_t *e = data + 12 + 16 * size_t(i);
		if (std::memcmp(e, tag, 4) != 0)
			continue;
		offset = u32(e + 8);
		length = u32(e + 12);
		return offset >= 12 + 16 * uint64_t(n) && uint64_t(offset) + length <= size;
	}
	return false;
}

/// Whether the file's table directory names TAG at all.
bool hasTable(const uint8_t *data, const char *tag)
{
	const uint16_t n = u16(data + 4);
	for (uint32_t i = 0; i < n; ++i)
		if (std::memcmp(data + 12 + 16 * size_t(i), tag, 4) == 0)
			return true;
	return false;
}

/// A loaded file: the face, its fontinfo, the path's storage and which
/// glyphs stb_truetype may be handed (usable()).
struct Loaded
{
	Face face;
	stbtt_fontinfo info;
	std::string path;
	std::vector<uint8_t> usable;
};

/// What load() made of a file: a face, a file that is no usable font (the
/// next name is tried, and the answer kept), or no answer yet (memory or a
/// descriptor could not be had: asked again next time, nothing kept).
enum class LoadResult { Loaded, Refused, Transient };

/// Whether an errno of open, opendir or mmap means "not now" rather than
/// "not this file": descriptors or memory running out, an interruption.
bool transientErrno(int e)
{
	return e == EMFILE || e == ENFILE || e == ENOMEM || e == EINTR || e == EAGAIN || e == ENOBUFS;
}

/// Whether the character map stb_truetype reads lies inside the file: the
/// subtable stbtt_InitFont picks (the last record of Microsoft Unicode BMP or
/// full, or of the Unicode platform, as it does), with every read
/// stbtt_FindGlyphIndex makes in it (formats 0, 4, 6, 12, 13; format 4's
/// binary search driven by its header, which must therefore be the
/// specification's). Other formats are refused (stb_truetype asserts or
/// knows none). The glyphs it maps to are checked when used (Face::glyph).
bool cmapUsable(const uint8_t *data, size_t size, uint32_t cmap, uint32_t cmapLen)
{
	const unsigned records = u16(data + cmap + 2);
	if (4 + 8 * uint64_t(records) > cmapLen)
		return false;
	uint32_t indexMap = 0;
	for (unsigned i = 0; i < records; ++i)
	{
		const uint8_t *r = data + cmap + 4 + 8 * size_t(i);
		const unsigned platform = u16(r), encoding = u16(r + 2);
		if ((platform == 3 && (encoding == 1 || encoding == 10)) || platform == 0)
			indexMap = uint32_t(cmap + u32(r + 4));	// stb_truetype's 32-bit sum
	}
	const uint64_t at = indexMap;
	if (at == 0 || at + 4 > size)
		return false;
	switch (u16(data + at))
	{
	case 0:
		// stbtt_FindGlyphIndex reads the byte at + 6 + c for c < length - 6.
		return at + 6 <= size && at + std::max<uint64_t>(6, u16(data + at + 2)) <= size;
	case 6:
		return at + 10 <= size && at + 10 + 2 * uint64_t(u16(data + at + 8)) <= size;
	case 4:
	{
		if (at + 14 > size)
			return false;
		const uint32_t segments = u16(data + at + 6) >> 1;
		uint32_t range = 1, selector = 0;
		while (range * 2 <= segments)
			range *= 2, ++selector;
		// searchRange, entrySelector and rangeShift as the specification
		// derives them from the segment count: stb_truetype's search then
		// reads endCode[0 .. segments - 1] only.
		if (segments == 0 || (u16(data + at + 8) >> 1) != range || u16(data + at + 10) != selector || (u16(data + at + 12) >> 1) != segments - range
			|| at + 16 + 8 * uint64_t(segments) > size)
			return false;
		for (uint32_t i = 0; i < segments; ++i)
		{
			const uint64_t rangeAt = at + 16 + 6 * uint64_t(segments) + 2 * uint64_t(i);
			const unsigned last = u16(data + at + 14 + 2 * size_t(i)), start = u16(data + at + 16 + 2 * size_t(segments) + 2 * size_t(i));
			const unsigned offset = u16(data + rangeAt);
			// The glyph-index array's entries for start .. last.
			if (offset != 0 && start <= last && rangeAt + offset + 2 * uint64_t(last - start) + 2 > size)
				return false;
		}
		return true;
	}
	case 12:
	case 13:
		return at + 16 <= size && at + 16 + 12 * uint64_t(u32(data + at + 12)) <= size;
	default:
		return false;
	}
}

/// The most composite levels a glyph may have (real fonts use one or two;
/// stb_truetype recurses once per level, whatever a component holds: batch
/// 41c, the review of 41b, a chain of composites ending in an empty glyph
/// had been counted as no levels), the most outlines stb_truetype may expand
/// for it (one stbtt_GetGlyphShape call each: the glyph itself and every
/// component, repeats counted, so that components referring to the same
/// glyph many times cannot make the work exponential while adding no
/// vertices), and the most vertices it may expand to (stb_truetype's
/// allocations for it, and the rasterizer's work).
constexpr int MAX_COMPONENT_DEPTH = 8;
constexpr uint32_t MAX_GLYPH_EXPANSIONS = 4096;
/// The rasterizer's column width (Face::rasterize): stb_truetype's stack scanline's.
constexpr int TILE = 64;
/// The rows of a column rasterized in one call (Face::rasterize).
constexpr int64_t TILE_ROWS = 4096;
constexpr uint64_t MAX_GLYPH_VERTICES = uint64_t(1) << 20;
/// The coordinates a composite may place its components' vertices at
/// (stb_truetype stores them as 16 bits, through a float: beyond those a
/// conversion out of range), with a margin for the float's rounding.
constexpr double MAX_COORDINATE = 32000.0;

/// Every glyph's outline checked as stbtt__GetGlyphShapeTT reads it: inside
/// the glyph's own bytes (loca's range), a simple glyph's contours as
/// stb_truetype walks them (it reads the point after a contour's off-curve
/// first point), a composite's records with offsets (stb_truetype asserts on
/// matching points), its components' levels bounded and acyclic, their
/// vertices inside 16 bits once placed, the expansion bounded (levels,
/// outlines expanded and vertices). Each glyph's facts are worked out once
/// (batch 41c: also when it is first met as another's component, so a
/// verdict never depends on the path it was reached by), by a walk with a
/// stack of its own (a chain of 65535 composites does not recurse).
class GlyphCheck
{
public:
	GlyphCheck(const uint8_t *data, uint64_t glyf, uint64_t loca, int locaFormat, int glyphs)
		: m_data(data), m_glyf(glyf), m_loca(loca), m_locaFormat(locaFormat), m_glyphs(glyphs), m_facts(size_t(glyphs))
	{
	}
	/// Each glyph's verdict (1: stb_truetype may be handed it).
	std::vector<uint8_t> run()
	{
		std::vector<uint8_t> usable(size_t(m_glyphs), 0);
		for (int g = 0; g < m_glyphs; ++g)
			usable[size_t(g)] = check(g) ? 1 : 0;
		return usable;
	}

private:
	enum State : uint8_t { Unknown, Visiting, Good, Bad };
	struct Facts
	{
		State state = Unknown;
		uint8_t height = 0;			///< composite levels below it (stb_truetype's recursion)
		uint32_t expansions = 0;	///< the outlines stb_truetype expands for it, itself included
		uint64_t vertices = 0;		///< stb_truetype's vertex count (its allocation's)
		double x0 = 0, y0 = 0, x1 = 0, y1 = 0;	///< its vertices' coordinates (the origin included)
	};
	/// A composite being walked: its next record at P (before END), and the
	/// component (CHILD, placed by M) whose facts are awaited.
	struct Frame
	{
		int glyph;
		uint64_t p, end;
		bool more = true;
		int child = -1;
		double m[6] = { 1, 0, 0, 1, 0, 0 };
	};

	/// Glyph G's bytes (stbtt__GetGlyfOffset; equal ends: empty).
	void bytes(int g, uint64_t &start, uint64_t &end) const
	{
		const uint8_t *l = m_data + m_loca;
		start = m_glyf + (m_locaFormat ? u32(l + 4 * size_t(g)) : 2 * uint64_t(u16(l + 2 * size_t(g))));
		end = m_glyf + (m_locaFormat ? u32(l + 4 * size_t(g) + 4) : 2 * uint64_t(u16(l + 2 * size_t(g) + 2)));
	}

	/// Starts glyph G's facts: an empty or simple glyph (or a bad header) is
	/// decided at once; a composite is pushed to be walked.
	void begin(int g)
	{
		Facts &f = m_facts[size_t(g)];
		f = Facts();
		f.expansions = 1;
		uint64_t start = 0, end = 0;
		bytes(g, start, end);
		if (end <= start)
			f.state = Good;	// empty: stb_truetype gives it no vertices
		else if (end - start < 10)
			f.state = Bad;
		else if (int16_t(u16(m_data + start)) >= 0)
			f.state = simple(f, start, end) ? Good : Bad;
		else
		{
			f.state = Visiting;
			Frame frame;
			frame.glyph = g;
			frame.p = start + 10;
			frame.end = end;
			m_stack.push_back(frame);
		}
	}

	bool check(int root)
	{
		if (m_facts[size_t(root)].state == Unknown)
		{
			m_stack.clear();
			begin(root);
			while (!m_stack.empty())
			{
				const size_t top = m_stack.size() - 1;
				Facts &f = m_facts[size_t(m_stack[top].glyph)];
				bool ok = true;
				if (m_stack[top].child >= 0)
				{
					// The component's facts are known: added to the composite's.
					const Facts &c = m_facts[size_t(m_stack[top].child)];
					ok = c.state == Good && add(f, c, m_stack[top].m);
					m_stack[top].child = -1;
				}
				if (ok && !m_stack[top].more)
				{
					f.state = Good;
					m_stack.pop_back();
					continue;
				}
				int child = -1;
				ok = ok && next(m_stack[top], f, child);
				if (!ok)
				{
					// (Its composites, up the stack, fail through it.)
					f.state = Bad;
					m_stack.pop_back();
					continue;
				}
				if (child < 0)
					continue;	// a component past the font's glyphs: counted, no vertices
				const State cs = m_facts[size_t(child)].state;
				if (cs == Visiting)
				{
					f.state = Bad;	// a cycle
					m_stack.pop_back();
					continue;
				}
				m_stack[top].child = child;
				if (cs == Unknown)
					begin(child);	// (may push: m_stack[top] is not kept across it)
			}
		}
		return m_facts[size_t(root)].state == Good;
	}

	/// The composite's next record into FRAME (its placement) and CHILD (-1:
	/// a glyph the font does not have, which stb_truetype expands to nothing).
	bool next(Frame &frame, Facts &f, int &child)
	{
		const uint8_t *d = m_data;
		uint64_t p = frame.p;
		if (p + 4 > frame.end)
			return false;
		const unsigned flags = u16(d + p), index = u16(d + p + 2);
		p += 4;
		if (!(flags & 2))
			return false;	// placed by matching points: stb_truetype asserts (and misreads)
		double *m = frame.m;
		m[0] = 1, m[1] = 0, m[2] = 0, m[3] = 1;
		const uint64_t args = (flags & 1) ? 4 : 2;
		const uint64_t scale = (flags & 8) ? 2 : (flags & 0x40) ? 4 : (flags & 0x80) ? 8 : 0;
		if (p + args + scale > frame.end)
			return false;
		if (flags & 1)
			m[4] = int16_t(u16(d + p)), m[5] = int16_t(u16(d + p + 2));
		else
			m[4] = int8_t(d[p]), m[5] = int8_t(d[p + 1]);
		p += args;
		const auto f2dot14 = [&](uint64_t at) { return double(float(int16_t(u16(d + at))) / 16384.0f); };
		if (flags & 8)
			m[0] = m[3] = f2dot14(p);
		else if (flags & 0x40)
			m[0] = f2dot14(p), m[3] = f2dot14(p + 2);
		else if (flags & 0x80)
			m[0] = f2dot14(p), m[1] = f2dot14(p + 2), m[2] = f2dot14(p + 4), m[3] = f2dot14(p + 6);
		p += scale;
		frame.p = p;
		frame.more = (flags & 0x20) != 0;
		// stb_truetype expands every component, one level down, whatever it holds.
		f.height = uint8_t(std::max<int>(f.height, 1));
		if (int(index) >= m_glyphs)
		{
			child = -1;
			return ++f.expansions <= MAX_GLYPH_EXPANSIONS;
		}
		child = int(index);
		return true;
	}

	/// Component C, placed by M, added to composite F.
	static bool add(Facts &f, const Facts &c, const double *m)
	{
		f.height = uint8_t(std::max<int>(f.height, int(c.height) + 1));
		f.expansions += c.expansions;	// (both at most MAX_GLYPH_EXPANSIONS: no overflow)
		if (f.height > MAX_COMPONENT_DEPTH || f.expansions > MAX_GLYPH_EXPANSIONS)
			return false;
		if (c.vertices == 0)
			return true;
		f.vertices += c.vertices;
		if (f.vertices > MAX_GLYPH_VERTICES)
			return false;
		// stb_truetype's placement: x' = |(a, b)| (a x + c y + e), y' = |(c, d)| (b x + d y + f).
		const double sx = std::sqrt(m[0] * m[0] + m[1] * m[1]), sy = std::sqrt(m[2] * m[2] + m[3] * m[3]);
		for (const double x : { c.x0, c.x1 })
			for (const double y : { c.y0, c.y1 })
			{
				const double px = sx * (m[0] * x + m[2] * y + m[4]), py = sy * (m[1] * x + m[3] * y + m[5]);
				if (!(std::fabs(px) <= MAX_COORDINATE && std::fabs(py) <= MAX_COORDINATE))
					return false;
				f.x0 = std::min(f.x0, std::floor(px)), f.x1 = std::max(f.x1, std::ceil(px));
				f.y0 = std::min(f.y0, std::floor(py)), f.y1 = std::max(f.y1, std::ceil(py));
			}
		return true;
	}

	bool simple(Facts &f, uint64_t start, uint64_t end)
	{
		const uint8_t *d = m_data;
		const int contours = int16_t(u16(d + start));
		f.x0 = f.y0 = f.x1 = f.y1 = 0;
		if (contours == 0)
			return true;
		uint64_t p = start + 10 + 2 * uint64_t(contours);
		if (p + 2 > end)
			return false;
		const uint64_t endPts = start + 10;
		const int points = 1 + u16(d + endPts + 2 * size_t(contours - 1));
		p += 2 + u16(d + p);	// the instructions
		if (p > end)
			return false;
		f.vertices = uint64_t(points) + 2 * uint64_t(contours);
		m_flags.resize(size_t(points));
		unsigned repeat = 0;
		uint8_t flag = 0;
		for (int i = 0; i < points; ++i)
		{
			if (repeat == 0)
			{
				if (p >= end)
					return false;
				flag = d[p++];
				if (flag & 8)
				{
					if (p >= end)
						return false;
					repeat = d[p++];
				}
			}
			else
				--repeat;
			m_flags[size_t(i)] = flag;
		}
		// The coordinates, as stb_truetype accumulates them (into 16 bits).
		for (int axis = 0; axis < 2; ++axis)
		{
			const uint8_t shortBit = axis ? 4 : 2, sameBit = axis ? 32 : 16;
			int32_t v = 0;
			for (int i = 0; i < points; ++i)
			{
				const uint8_t fl = m_flags[size_t(i)];
				if (fl & shortBit)
				{
					if (p >= end)
						return false;
					const int16_t dv = d[p++];
					v += (fl & sameBit) ? dv : -dv;
				}
				else if (!(fl & sameBit))
				{
					if (p + 2 > end)
						return false;
					v += int16_t(u16(d + p));
					p += 2;
				}
				const int16_t stored = int16_t(v);
				(axis ? f.y0 : f.x0) = std::min<double>(axis ? f.y0 : f.x0, stored);
				(axis ? f.y1 : f.x1) = std::max<double>(axis ? f.y1 : f.x1, stored);
			}
		}
		// The contours as stb_truetype starts them: a contour beginning with
		// an off-curve point looks at the next point, which must exist.
		int nextMove = 0, contour = 0;
		for (int i = 0; i < points; ++i)
		{
			if (nextMove != i)
				continue;
			if (!(m_flags[size_t(i)] & 1))
			{
				if (i + 1 >= points)
					return false;
				if (m_flags[size_t(i) + 1] & 1)
					++i;
			}
			if (contour >= contours)
				return false;
			nextMove = 1 + u16(d + endPts + 2 * size_t(contour++));
		}
		return true;
	}

	const uint8_t *m_data;
	uint64_t m_glyf, m_loca;
	int m_locaFormat, m_glyphs;
	std::vector<Facts> m_facts;
	std::vector<uint8_t> m_flags;
	std::vector<Frame> m_stack;
};

/// The file at PATH mapped and checked into OUT; NAME is the chain entry it
/// was found as. Refused: not a TrueType font these checks accept.
/// Transient: memory, a descriptor or a mapping could not be had.
LoadResult load(const std::string &path, const char *name, Family family, Loaded *&out)
{
	out = nullptr;
	const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return transientErrno(errno) ? LoadResult::Transient : LoadResult::Refused;
	struct stat st;
	if (::fstat(fd, &st) != 0)
	{
		const int e = errno;
		::close(fd);
		return transientErrno(e) ? LoadResult::Transient : LoadResult::Refused;
	}
	if (!S_ISREG(st.st_mode) || st.st_size < 12 || st.st_size > (int64_t(64) << 20))
	{
		::close(fd);
		return LoadResult::Refused;
	}
	const size_t size = size_t(st.st_size);
	void *map = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
	const int mapErrno = errno;
	::close(fd);
	if (map == MAP_FAILED)
		return transientErrno(mapErrno) ? LoadResult::Transient : LoadResult::Refused;
	const uint8_t *data = static_cast<const uint8_t *>(map);
	bool ok = false;
	uint32_t head = 0, headLen = 0, hhea = 0, hheaLen = 0, hmtx = 0, hmtxLen = 0, maxp = 0, maxpLen = 0, cmap = 0, cmapLen = 0;
	uint32_t loca = 0, locaLen = 0, glyf = 0, glyfLen = 0, os2 = 0, os2Len = 0, post = 0, postLen = 0;
	const uint32_t version = u32(data);
	// TrueType outlines only (glyf and loca; no CFF, no collections): every
	// file the chains name is one. A file with a CFF or CFF2 table besides is
	// refused (batch 41c: stb_truetype reads CFF outlines unchecked whenever
	// it finds no glyf), and glyf must hold something.
	if ((version == 0x00010000 || version == 0x74727565) && 12 + 16 * size_t(u16(data + 4)) <= size && !hasTable(data, "CFF ")
		&& !hasTable(data, "CFF2"))
	{
		ok = table(data, size, "head", head, headLen) && headLen >= 54 && table(data, size, "hhea", hhea, hheaLen) && hheaLen >= 36
			&& table(data, size, "hmtx", hmtx, hmtxLen) && table(data, size, "maxp", maxp, maxpLen) && maxpLen >= 6
			&& table(data, size, "cmap", cmap, cmapLen) && cmapLen >= 4 && table(data, size, "loca", loca, locaLen)
			&& table(data, size, "glyf", glyf, glyfLen) && glyfLen > 0;
	}
	int numGlyphs = 0, numMetrics = 0, unitsPerEm = 0, locaFormat = 0;
	if (ok)
	{
		numGlyphs = u16(data + maxp + 4);
		numMetrics = u16(data + hhea + 34);
		unitsPerEm = u16(data + head + 18);
		locaFormat = s16(data + head + 50);
		ok = numGlyphs > 0 && numMetrics > 0 && numMetrics <= numGlyphs && unitsPerEm >= 16 && unitsPerEm <= 16384
			&& uint64_t(numMetrics) * 4 + uint64_t(numGlyphs - numMetrics) * 2 <= hmtxLen && (locaFormat == 0 || locaFormat == 1)
			&& uint64_t(numGlyphs + 1) * (locaFormat ? 4 : 2) <= locaLen;
		// Every glyph's outline inside glyf, in order.
		for (int g = 0; ok && g <= numGlyphs; ++g)
		{
			const uint64_t at = locaFormat ? u32(data + loca + 4 * size_t(g)) : uint64_t(u16(data + loca + 2 * size_t(g))) * 2;
			const uint64_t next = g < numGlyphs
				? (locaFormat ? u32(data + loca + 4 * size_t(g + 1)) : uint64_t(u16(data + loca + 2 * size_t(g + 1))) * 2) : at;
			ok = at <= glyfLen && next >= at;
		}
		// The character map stb_truetype will read (batch 41b).
		ok = ok && cmapUsable(data, size, cmap, cmapLen);
	}
	Loaded *l = nullptr;
	bool transient = false;
	if (ok)
	{
		l = new (std::nothrow) Loaded;
		transient = l == nullptr;
	}
	if (l)
	{
		try
		{
			l->path = path;
			// Each glyph's outline (batch 41b): those stb_truetype could not
			// read safely are drawn as .notdef (Face::glyph).
			l->usable = GlyphCheck(data, glyf, loca, locaFormat, numGlyphs).run();
		}
		catch (const std::bad_alloc &)
		{
			transient = true;
		}
	}
	if (l && !transient)
	{
		l->face.numGlyphs = numGlyphs;
		l->face.usable = l->usable.data();
		l->face.info = &l->info;
		ok = ok && stbtt_InitFont(&l->info, data, 0) != 0 && l->face.glyph('a') != 0;
	}
	if (!ok || transient)
	{
		delete l;
		::munmap(map, size);
		return transient ? LoadResult::Transient : LoadResult::Refused;
	}
	Face &f = l->face;
	f.path = l->path.c_str();
	f.family = family;
	f.unitsPerEm = unitsPerEm;
	f.hheaAscent = s16(data + hhea + 4);
	f.hheaDescent = s16(data + hhea + 6);
	f.hheaLineGap = s16(data + hhea + 8);
	f.advanceWidthMax = u16(data + hhea + 10);
	f.winAscent = f.hheaAscent;
	f.winDescent = -f.hheaDescent;
	f.averageUnits = unitsPerEm / 2;
	if (table(data, size, "OS/2", os2, os2Len) && os2Len >= 78)
	{
		f.averageUnits = s16(data + os2 + 2);
		f.winAscent = u16(data + os2 + 74);
		f.winDescent = u16(data + os2 + 76);
		f.boldFile = (u16(data + os2 + 62) & 0x20) != 0 || u16(data + os2 + 4) >= 600;	// fsSelection BOLD, usWeightClass
	}
	if (table(data, size, "post", post, postLen) && postLen >= 16)
		f.fixedPitch = u32(data + post + 12) != 0;
	if ((family == Family::Sans || family == Family::Tahoma) && !arialFile(name) && std::strncmp(name, "tahoma", 6) != 0)
		f.averageUnits = f.boldFile ? ARIAL_BOLD_AVERAGE : ARIAL_AVERAGE;
	if (f.averageUnits <= 0)
		f.averageUnits = unitsPerEm / 2;
	if (f.winAscent + f.winDescent <= 0)
	{
		f.winAscent = unitsPerEm * 9 / 10;
		f.winDescent = unitsPerEm / 5;
	}
	out = l;
	return LoadResult::Loaded;
}

std::mutex g_mutex;

/// The search's state: what the directories hold (each chain name's first
/// file) and the faces picked.
struct Search
{
	bool scanned = false;
	bool bitmapOnly = false;
	bool transient = false;					///< a directory could not be listed for now (scan)
	std::vector<const char *> names;		///< allNames()
	std::vector<std::string> found;			///< per name: its first path, or empty
	const Face *picked[FAMILY_COUNT][2] = {};
	bool decided[FAMILY_COUNT][2] = {};
};

// The search's state and the files loaded, in static storage: never
// destroyed (faces outlive static destructors; files stay mapped for the
// process), and made without allocating (batch 41b, the review: the first
// search's "new Search" could throw out of CreateFontA). Their constructors
// allocate nothing (empty vectors).
Search &search()
{
	alignas(Search) static unsigned char storage[sizeof(Search)];
	static Search *s = new (storage) Search;
	return *s;
}

std::vector<Loaded *> &loadedFiles()
{
	alignas(std::vector<Loaded *>) static unsigned char storage[sizeof(std::vector<Loaded *>)];
	static std::vector<Loaded *> *v = new (storage) std::vector<Loaded *>;
	return *v;
}

/// The directories to search, in order (TrueTypeFont.h).
std::vector<std::string> directories()
{
	std::vector<std::string> dirs;
	const auto split = [&dirs](const char *list, const char *suffix) {
		std::string item;
		for (const char *p = list;; ++p)
		{
			if (*p == ':' || *p == '\0')
			{
				if (!item.empty())
					dirs.push_back(item + suffix);
				item.clear();
				if (*p == '\0')
					break;
			}
			else
				item += *p;
		}
	};
	if (const char *env = std::getenv("RTS_NATIVE_FONT_DIR"))
	{
		split(env, "");
		return dirs;
	}
	const char *home = std::getenv("HOME");
	const std::string h = home && *home ? home : "";
#if defined(__APPLE__)
	dirs.push_back("/System/Library/Fonts/Supplemental");
	dirs.push_back("/System/Library/Fonts");
	dirs.push_back("/Library/Fonts");
	if (!h.empty())
		dirs.push_back(h + "/Library/Fonts");
#endif
	const char *dataHome = std::getenv("XDG_DATA_HOME");
	if (dataHome && *dataHome == '/')
		dirs.push_back(std::string(dataHome) + "/fonts");
	else if (!h.empty())
		dirs.push_back(h + "/.local/share/fonts");
	if (!h.empty())
		dirs.push_back(h + "/.fonts");
	const char *dataDirs = std::getenv("XDG_DATA_DIRS");
	split(dataDirs && *dataDirs ? dataDirs : "/usr/local/share:/usr/share", "/fonts");
	return dirs;
}

/// Records, below DIR (DEPTH levels at most), the first file of each name.
void scan(Search &s, const std::string &dir, int depth, int &budget)
{
	DIR *d = ::opendir(dir.c_str());
	if (!d)
	{
		// (Descriptors or memory running out: no answer about what the
		// directory holds; the search is made again next time.)
		if (transientErrno(errno))
			s.transient = true;
		return;
	}
	std::vector<std::string> subdirs;
	try
	{
		while (const dirent *e = ::readdir(d))
		{
			if (--budget < 0)
				break;
			if (e->d_name[0] == '.')
				continue;
			const std::string path = dir + "/" + e->d_name;
			struct stat st;
			if (::stat(path.c_str(), &st) != 0)
				continue;
			if (S_ISDIR(st.st_mode))
			{
				if (depth > 0)
					subdirs.push_back(path);
				continue;
			}
			if (!S_ISREG(st.st_mode))
				continue;
			for (size_t i = 0; i < s.names.size(); ++i)
				if (s.found[i].empty() && strcasecmp(e->d_name, s.names[i]) == 0)
					s.found[i] = path;
		}
	}
	catch (...)
	{
		::closedir(d);
		throw;
	}
	::closedir(d);
	// Files of a directory before its subdirectories'; those in name order
	// (readdir's order is the file system's).
	std::sort(subdirs.begin(), subdirs.end());
	for (const std::string &sub : subdirs)
		scan(s, sub, depth - 1, budget);
}

/// The face picked for FAMILY and BOLD (the search done once): the first
/// name of the chain whose file loads. TRANSIENT: a file could not be read
/// for now (memory, descriptors; batch 41b): no face, and no answer (the
/// caller keeps nothing, the next names are not tried in its place).
const Face *pick(Search &s, Family family, bool bold, bool &transient)
{
	for (const char *const *n = chain(family, bold); *n; ++n)
	{
		size_t i = 0;
		while (i < s.names.size() && std::strcmp(s.names[i], *n) != 0)
			++i;
		if (i == s.names.size() || s.found[i].empty())
			continue;
		for (Loaded *l : loadedFiles())
			if (l->path == s.found[i] && l->face.family == family)
				return &l->face;
		loadedFiles().reserve(loadedFiles().size() + 1);
		Loaded *l = nullptr;
		const LoadResult r = load(s.found[i], *n, family, l);
		if (r == LoadResult::Loaded)
		{
			loadedFiles().push_back(l);
			return &l->face;
		}
		if (r == LoadResult::Transient)
		{
			transient = true;
			return nullptr;
		}
	}
	return nullptr;
}

} // namespace

Family familyOf(const char *face)
{
	if (!face)
		return Family::Sans;
	if (strncasecmp(face, "courier", 7) == 0 || strcasecmp(face, "fixedsys") == 0 || strcasecmp(face, "lucida console") == 0
		|| strcasecmp(face, "consolas") == 0 || strcasecmp(face, "terminal") == 0)
		return Family::Mono;
	if (strcasecmp(face, "times new roman") == 0 || strcasecmp(face, "times") == 0)
		return Family::Serif;
	if (strcasecmp(face, "tahoma") == 0)
		return Family::Tahoma;
	return Family::Sans;
}

const Face *find(Family family, bool bold)
{
	std::lock_guard<std::mutex> lock(g_mutex);
	Search &s = search();
	const int f = int(family), b = bold ? 1 : 0;
	if (f < 0 || f >= FAMILY_COUNT)
		return nullptr;
	try
	{
		if (!s.scanned)
		{
			const char *mode = std::getenv("RTS_NATIVE_FONT");
			s.bitmapOnly = mode && strcasecmp(mode, "bitmap") == 0;
			s.names = allNames();
			s.found.assign(s.names.size(), std::string());
			s.transient = false;
			if (!s.bitmapOnly)
			{
				int budget = 200000;	// directory entries read at most
				for (const std::string &dir : directories())
					scan(s, dir, 6, budget);
			}
			if (s.transient)
			{
				// A directory could not be listed for now: no answer (batch
				// 41b), the search made again next time.
				s = Search();
				return nullptr;
			}
			s.scanned = true;
		}
		if (!s.decided[f][b])
		{
			bool transient = false;
			const Face *face = s.bitmapOnly ? nullptr : pick(s, family, bold, transient);
			// Bold without a bold file: the regular face, the weight simulated.
			if (!face && !transient && bold && !s.bitmapOnly)
				face = pick(s, family, false, transient);
			// Tahoma without its own file: Sans's (GDI's substitute).
			if (!face && !transient && family == Family::Tahoma && !s.bitmapOnly)
			{
				face = pick(s, Family::Sans, bold, transient);
				if (!face && !transient && bold)
					face = pick(s, Family::Sans, false, transient);
			}
			// A file that could not be read for now (memory, descriptors):
			// no answer kept, asked again next time (batch 41b, the review:
			// one failed allocation had left the family the bitmap font's
			// for the rest of the process).
			if (transient)
				return nullptr;
			s.picked[f][b] = face;
			s.decided[f][b] = true;
		}
		return s.picked[f][b];
	}
	catch (const std::bad_alloc &)
	{
		// Asked again next time; nothing half-decided is kept.
		s = Search();
		return nullptr;
	}
}

void resetSearch()
{
	std::lock_guard<std::mutex> lock(g_mutex);
	search() = Search();
}

int Face::glyph(uint32_t cp) const
{
	if (cp > 0x10FFFF)
		return 0;
	// (A cmap may name a glyph the font does not have, or one whose outline
	// stb_truetype cannot read safely: .notdef for both; batch 41b.)
	const int g = stbtt_FindGlyphIndex(static_cast<const stbtt_fontinfo *>(info), int(cp));
	return g > 0 && g < numGlyphs && usable[g] ? g : 0;
}

int Face::advanceUnits(int glyph) const
{
	if (glyph < 0 || glyph >= numGlyphs)
		glyph = 0;
	int advance = 0, lsb = 0;
	stbtt_GetGlyphHMetrics(static_cast<const stbtt_fontinfo *>(info), glyph, &advance, &lsb);
	return advance;
}

bool Face::box(int glyph, double sx, double sy, int &x0, int &y0, int &x1, int &y1) const
{
	x0 = y0 = x1 = y1 = 0;
	if (glyph < 0 || glyph >= numGlyphs || !usable[glyph])
		return false;
	stbtt_GetGlyphBitmapBoxSubpixel(static_cast<const stbtt_fontinfo *>(info), glyph, float(sx), float(sy), 0.0f, 0.0f, &x0, &y0, &x1, &y1);
	return x1 > x0 && y1 > y0;
}

namespace
{
/// N / Q rounded down (Q > 0, N of either sign).
int64_t floorDiv(int64_t n, int64_t q)
{
	return n >= 0 ? n / q : -((-n + q - 1) / q);
}
} // namespace

bool Face::rasterize(int glyph, double sx, double sy, int x0, int y0, int w, int h, uint8_t *out) const
{
	int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
	if (w <= 0 || h <= 0 || !box(glyph, sx, sy, bx0, by0, bx1, by1))
		return true;
	// The part of the box asked for.
	const int64_t left = std::max<int64_t>(x0, bx0), right = std::min<int64_t>(int64_t(x0) + w, bx1);
	const int64_t top = std::max<int64_t>(y0, by0), bottom = std::min<int64_t>(int64_t(y0) + h, by1);
	if (left >= right || top >= bottom)
		return true;
	const stbtt_fontinfo *fi = static_cast<const stbtt_fontinfo *>(info);
	stbmem::t_failed = false;
	stbtt_vertex *vertices = nullptr;
	const int n = stbtt_GetGlyphShape(fi, glyph, &vertices);
	if (stbmem::t_failed || n <= 0 || !vertices)
	{
		// (No vertices: an empty outline, or an allocation of stb_truetype's failed.)
		if (vertices)
			stbtt_FreeShape(fi, vertices);
		return !stbmem::t_failed;
	}
	// The glyph is rasterized in columns of at most TILE pixels on a grid
	// fixed by its box (batch 41b, the review), only those meeting the part
	// asked for, each from the box's top down to the part's bottom (batch 41c,
	// the review of 41b: rows are no longer split), so that each pixel comes
	// from the same call whatever part is asked (stb_truetype starts an edge
	// that crosses a window's top at that top: a window of the part's own
	// would round differently). A glyph at most TILE pixels wide is then
	// exactly stbtt_MakeGlyphBitmapSubpixel's single pass; a wider one is
	// split into columns, whose pixels next to a column's left edge may differ
	// from the single pass by one coverage level (stb_truetype keeps edge
	// positions relative to the window's left edge, in floats: another origin
	// rounds differently). That is kept: a single pass over more than TILE
	// columns takes stb_truetype's heap scanline, an allocation it does not
	// check (dereferenced when it fails), and no glyph of the engine's sizes
	// is that wide (d3d8_shim_truetype.cpp's reference test measures both).
	// Columns are also cut every TILE_ROWS rows on the same grid (from the
	// box's top), so that a crafted glyph millions of rows tall costs at most
	// TILE x (TILE_ROWS + 1) bytes and the rows of one cut a call (glyphs up
	// to TILE_ROWS rows tall, every real one, are one cut). No cut starts at
	// row 0, where stb_truetype does not clamp edges that end above the
	// window (it asserts, or adds them wrongly): such a cut starts a row above.
	// (A cut's rows: at most TILE_ROWS, one more for a cut starting a row above.)
	const int64_t maxRows = std::min<int64_t>(TILE_ROWS + 1, bottom - by0 + 1);
	uint8_t *column = new (std::nothrow) uint8_t[size_t(TILE) * size_t(maxRows)];
	if (!column)
	{
		stbtt_FreeShape(fi, vertices);
		return false;
	}
	bool ok = true;
	for (int64_t cut = by0 + floorDiv(top - by0, TILE_ROWS) * TILE_ROWS; ok && cut < bottom; cut += TILE_ROWS)
	{
		const int64_t cutTop = cut == 0 ? -1 : cut, cutBottom = std::min<int64_t>(cut + TILE_ROWS, bottom);
		const int64_t rows = cutBottom - cutTop;
		for (int64_t tx = bx0 + floorDiv(left - bx0, TILE) * TILE; ok && tx < right; tx += TILE)
		{
			const int tw = int(std::min<int64_t>(TILE, bx1 - tx));
			std::memset(column, 0, size_t(tw) * size_t(rows));
			stbtt__bitmap bitmap;
			bitmap.w = tw;
			bitmap.h = int(rows);
			bitmap.stride = tw;
			bitmap.pixels = column;
			// stbtt_MakeGlyphBitmapSubpixel's call, with the column's origin in
			// place of the box's.
			stbtt_Rasterize(&bitmap, 0.35f, vertices, n, float(sx), float(sy), 0.0f, 0.0f, int(tx), int(cutTop), 1, fi->userdata);
			if (stbmem::t_failed)
			{
				ok = false;
				break;
			}
			const int64_t cx0 = std::max(tx, left), cx1 = std::min<int64_t>(tx + tw, right);
			for (int64_t y = std::max(top, cut); y < cutBottom; ++y)
				std::memcpy(out + size_t(y - y0) * size_t(w) + size_t(cx0 - x0), column + size_t(y - cutTop) * size_t(tw) + size_t(cx0 - tx),
					size_t(cx1 - cx0));
		}
	}
	delete[] column;
	stbtt_FreeShape(fi, vertices);
	return ok;
}

} // namespace ttf
} // namespace d3d8shim
