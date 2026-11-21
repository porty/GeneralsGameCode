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
#include <cerrno>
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

/// A table of the file at DATA (SIZE bytes): its offset and length, both
/// inside the file; false when absent.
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
		return uint64_t(offset) + length <= size;
	}
	return false;
}

/// A loaded file: the face, its fontinfo and the path's storage.
struct Loaded
{
	Face face;
	stbtt_fontinfo info;
	std::string path;
};

/// The file at PATH mapped and checked (null when it is not a TrueType font
/// these checks accept); NAME is the chain entry it was found as.
Loaded *load(const std::string &path, const char *name, Family family)
{
	const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return nullptr;
	struct stat st;
	if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 12 || st.st_size > (int64_t(64) << 20))
	{
		::close(fd);
		return nullptr;
	}
	const size_t size = size_t(st.st_size);
	void *map = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
	::close(fd);
	if (map == MAP_FAILED)
		return nullptr;
	const uint8_t *data = static_cast<const uint8_t *>(map);
	bool ok = false;
	uint32_t head = 0, headLen = 0, hhea = 0, hheaLen = 0, hmtx = 0, hmtxLen = 0, maxp = 0, maxpLen = 0, cmap = 0, cmapLen = 0;
	uint32_t loca = 0, locaLen = 0, glyf = 0, glyfLen = 0, os2 = 0, os2Len = 0, post = 0, postLen = 0;
	const uint32_t version = u32(data);
	// TrueType outlines only (glyf and loca; no CFF, no collections): every
	// file the chains name is one.
	if ((version == 0x00010000 || version == 0x74727565) && 12 + 16 * size_t(u16(data + 4)) <= size)
	{
		ok = table(data, size, "head", head, headLen) && headLen >= 54 && table(data, size, "hhea", hhea, hheaLen) && hheaLen >= 36
			&& table(data, size, "hmtx", hmtx, hmtxLen) && table(data, size, "maxp", maxp, maxpLen) && maxpLen >= 6
			&& table(data, size, "cmap", cmap, cmapLen) && cmapLen >= 4 && table(data, size, "loca", loca, locaLen)
			&& table(data, size, "glyf", glyf, glyfLen);
	}
	int numGlyphs = 0, numMetrics = 0, unitsPerEm = 0;
	if (ok)
	{
		numGlyphs = u16(data + maxp + 4);
		numMetrics = u16(data + hhea + 34);
		unitsPerEm = u16(data + head + 18);
		const int locaFormat = s16(data + head + 50);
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
	}
	Loaded *l = nullptr;
	if (ok)
	{
		l = new (std::nothrow) Loaded;
		ok = l != nullptr;
	}
	if (ok)
	{
		try
		{
			l->path = path;
		}
		catch (const std::bad_alloc &)
		{
			ok = false;
		}
	}
	if (ok)
		ok = stbtt_InitFont(&l->info, data, 0) != 0 && stbtt_FindGlyphIndex(&l->info, 'a') != 0;
	if (!ok)
	{
		delete l;
		::munmap(map, size);
		return nullptr;
	}
	Face &f = l->face;
	f.path = l->path.c_str();
	f.info = &l->info;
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
	return l;
}

std::mutex g_mutex;

/// The search's state: what the directories hold (each chain name's first
/// file) and the faces picked.
struct Search
{
	bool scanned = false;
	bool bitmapOnly = false;
	std::vector<const char *> names;		///< allNames()
	std::vector<std::string> found;			///< per name: its first path, or empty
	const Face *picked[FAMILY_COUNT][2] = {};
	bool decided[FAMILY_COUNT][2] = {};
};

Search &search()
{
	static Search *s = new Search;	// never destroyed: faces outlive static destructors
	return *s;
}

std::vector<Loaded *> &loadedFiles()
{
	static std::vector<Loaded *> *v = new std::vector<Loaded *>;	// never freed (mapped for the process)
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
		return;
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

/// The face picked for FAMILY and BOLD (the search done once).
const Face *pick(Search &s, Family family, bool bold)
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
		if (Loaded *l = load(s.found[i], *n, family))
		{
			loadedFiles().push_back(l);
			return &l->face;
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
			if (!s.bitmapOnly)
			{
				int budget = 200000;	// directory entries read at most
				for (const std::string &dir : directories())
					scan(s, dir, 6, budget);
			}
			s.scanned = true;
		}
		if (!s.decided[f][b])
		{
			const Face *face = s.bitmapOnly ? nullptr : pick(s, family, bold);
			// Bold without a bold file: the regular face, the weight simulated.
			if (!face && bold && !s.bitmapOnly)
				face = pick(s, family, false);
			// Tahoma without its own file: Sans's (GDI's substitute).
			if (!face && family == Family::Tahoma && !s.bitmapOnly)
			{
				face = pick(s, Family::Sans, bold);
				if (!face && bold)
					face = pick(s, Family::Sans, false);
			}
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
	return stbtt_FindGlyphIndex(static_cast<const stbtt_fontinfo *>(info), int(cp));
}

int Face::advanceUnits(int glyph) const
{
	int advance = 0, lsb = 0;
	stbtt_GetGlyphHMetrics(static_cast<const stbtt_fontinfo *>(info), glyph, &advance, &lsb);
	return advance;
}

bool Face::box(int glyph, double sx, double sy, int &x0, int &y0, int &x1, int &y1) const
{
	x0 = y0 = x1 = y1 = 0;
	stbtt_GetGlyphBitmapBoxSubpixel(static_cast<const stbtt_fontinfo *>(info), glyph, float(sx), float(sy), 0.0f, 0.0f, &x0, &y0, &x1, &y1);
	return x1 > x0 && y1 > y0;
}

void Face::rasterize(int glyph, double sx, double sy, int x0, int y0, int w, int h, uint8_t *out) const
{
	if (w <= 0 || h <= 0)
		return;
	const stbtt_fontinfo *fi = static_cast<const stbtt_fontinfo *>(info);
	stbtt_vertex *vertices = nullptr;
	const int n = stbtt_GetGlyphShape(fi, glyph, &vertices);
	if (n <= 0 || !vertices)
		return;
	stbtt__bitmap bitmap;
	bitmap.w = w;
	bitmap.h = h;
	bitmap.stride = w;
	bitmap.pixels = out;
	// stbtt_MakeGlyphBitmapSubpixel's call, with the window's origin in
	// place of the box's (the rasterizer clips to the window).
	stbtt_Rasterize(&bitmap, 0.35f, vertices, n, float(sx), float(sy), 0.0f, 0.0f, x0, y0, 1, fi->userdata);
	stbtt_FreeShape(fi, vertices);
}

} // namespace ttf
} // namespace d3d8shim
