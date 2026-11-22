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

// The shim's TrueType text (batch 41: D3D8Shim/Source/TrueTypeFont.cpp
// behind WinGdi.cpp's CreateFontA / GetTextMetricsA / GetTextExtentPoint32W /
// ExtTextOutW), over the Liberation fonts of FONTDIR, which this test links
// into directories of its own under SCRATCH (so that no other font of the
// machine is found): which file each face gets, the metrics and advances
// against numbers worked out from the files' tables apart from the shim
// (Tests/Native/tools/ttf_metrics.py computed them; they are Arial's, which
// Liberation Sans copies), the options menu's two labels that ran into each
// other, the glyphs (drawn, antialiased, deterministic, inside the columns
// FontCharsClass copies), characters the font lacks, bold and its
// simulation, the search's order, its override and its fallback to the
// bitmap font, damaged files, limits and threads.
//
//   native_d3d8_shim_truetype_test FONTDIR SCRATCH
//
// FONTDIR holds LiberationSans-{Regular,Bold}.ttf, LiberationSerif-Regular.ttf
// and LiberationMono-Regular.ttf (Liberation 2.x; configure finds it; another
// version: exit 77, skipped, with a message). Batch 41b (the review): the
// character maps and glyphs of damaged files, a seeded fuzz of a real
// font's tables, descriptors running out, any part of a glyph. Batch 41c
// (the review of 41b): composites deep or wide (empty components counted),
// the table directory (glyf at offset 0, CFF tables), the directory in the
// fuzz, every glyph against stb_truetype's own single pass.

#include <windows.h>

#include "D3D8Shim/Shim.h"
#include "D3D8Shim/Window.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

// stb_truetype's own single pass, the reference test's (a copy of this
// test's, its functions local to this unit: the shim has its own).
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

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

std::string s_fonts, s_scratch;

/// A new directory below the scratch one, holding links named NAMES[i] to
/// the font files FILES[i] of FONTDIR (a file named "" is left out).
std::string fontDir(const std::string &name, const std::vector<std::pair<std::string, std::string>> &links)
{
	const std::string dir = s_scratch + "/" + name;
	::mkdir(dir.c_str(), 0700);
	for (const auto &l : links)
	{
		const std::string to = dir + "/" + l.first;
		::unlink(to.c_str());
		if (::symlink((s_fonts + "/" + l.second).c_str(), to.c_str()) != 0)
			std::printf("FAIL cannot link %s\n", to.c_str());
	}
	return dir;
}

/// The search over DIRS (RTS_NATIVE_FONT_DIR), the bitmap font unless asked.
void searchIn(const std::string &dirs)
{
	setenv("RTS_NATIVE_FONT_DIR", dirs.c_str(), 1);
	unsetenv("RTS_NATIVE_FONT");
	d3d8shim::gdiFontSearchReset();
}

HFONT font(int height, int width, int weight, const char *face)
{
	return CreateFontA(height, width, 0, 0, weight, 0, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		ANTIALIASED_QUALITY, VARIABLE_PITCH, face);
}

std::string fileOf(HFONT f)
{
	const char *p = d3d8shim::gdiFontFile(f);
	if (!p)
		return "(bitmap)";
	const char *slash = std::strrchr(p, '/');
	return slash ? slash + 1 : p;
}

bool endsWith(const std::string &s, const std::string &tail)
{
	return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

/// A memory DC with FONT selected and a top-down 24-bit section of W x H,
/// white text on black (FontCharsClass's).
struct Canvas
{
	HDC dc = nullptr;
	HBITMAP bitmap = nullptr;
	HGDIOBJ oldFont = nullptr, oldBitmap = nullptr;
	uint8_t *bits = nullptr;
	int w = 0, h = 0, stride = 0;

	Canvas(HFONT f, int width, int height) : w(width), h(height)
	{
		dc = CreateCompatibleDC(nullptr);
		BITMAPINFOHEADER bi = {};
		bi.biSize = sizeof(bi);
		bi.biWidth = w;
		bi.biHeight = -h;
		bi.biPlanes = 1;
		bi.biBitCount = 24;
		bi.biCompression = BI_RGB;
		bitmap = CreateDIBSection(dc, reinterpret_cast<const BITMAPINFO *>(&bi), DIB_RGB_COLORS, reinterpret_cast<void **>(&bits), nullptr, 0);
		stride = (w * 3 + 3) & ~3;
		oldFont = SelectObject(dc, f);
		oldBitmap = SelectObject(dc, bitmap);
		SetBkColor(dc, RGB(0, 0, 0));
		SetTextColor(dc, RGB(255, 255, 255));
	}
	~Canvas()
	{
		SelectObject(dc, oldBitmap);
		SelectObject(dc, oldFont);
		DeleteObject(bitmap);
		DeleteDC(dc);
	}
	/// Store_GDI_Char's call: the whole section opaque black, TEXT at (X, 0).
	void draw(const wchar_t *text, int count, int x = 0)
	{
		const RECT all = { 0, 0, w, h };
		ExtTextOutW(dc, x, 0, ETO_OPAQUE, &all, text, UINT(count), nullptr);
	}
	uint8_t at(int x, int y) const { return bits[size_t(y) * size_t(stride) + size_t(x) * 3]; }
	std::vector<uint8_t> blue() const
	{
		std::vector<uint8_t> v;
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x)
				v.push_back(at(x, y));
		return v;
	}
};

/// DC's metrics, read before a check's message is built from them (the
/// message's arguments are evaluated before the call that fills them would be).
TEXTMETRICA metricsOf(HDC dc)
{
	TEXTMETRICA tm = {};
	if (!GetTextMetricsA(dc, &tm))
		tm.tmHeight = -1;
	return tm;
}

int extent(HDC dc, const wchar_t *text)
{
	SIZE s = { -1, -1 };
	if (!GetTextExtentPoint32W(dc, text, int(std::wcslen(text)), &s))
		return -1;
	return int(s.cx);
}

/// The face each family and weight gets, and the order of the search.
void faces()
{
	const std::string lib = fontDir("lib", { { "LiberationSans-Regular.ttf", "LiberationSans-Regular.ttf" },
		{ "LiberationSans-Bold.ttf", "LiberationSans-Bold.ttf" }, { "LiberationSerif-Regular.ttf", "LiberationSerif-Regular.ttf" },
		{ "LiberationMono-Regular.ttf", "LiberationMono-Regular.ttf" } });
	searchIn(lib);
	struct Case
	{
		const char *face;
		int weight;
		const char *file;
	};
	// FontCharsClass turns "Generals" into Arial before CreateFont; an
	// unknown face is Arial's too (GDI's substitute); Tahoma has no file
	// here: Sans's; Times New Roman's bold has none here: the regular one,
	// simulated.
	const Case cases[] = { { "Arial", FW_NORMAL, "LiberationSans-Regular.ttf" }, { "arial", FW_BOLD, "LiberationSans-Bold.ttf" },
		{ "Arial", FW_SEMIBOLD, "LiberationSans-Bold.ttf" }, { "Arial", FW_MEDIUM, "LiberationSans-Regular.ttf" },
		{ "Generals", FW_NORMAL, "LiberationSans-Regular.ttf" }, { "Placard MT Condensed", FW_NORMAL, "LiberationSans-Regular.ttf" },
		{ "Arial Unicode MS", FW_NORMAL, "LiberationSans-Regular.ttf" }, { "No Such Face", FW_NORMAL, "LiberationSans-Regular.ttf" },
		{ "Tahoma", FW_NORMAL, "LiberationSans-Regular.ttf" }, { "Times New Roman", FW_NORMAL, "LiberationSerif-Regular.ttf" },
		{ "Times New Roman", FW_BOLD, "LiberationSerif-Regular.ttf" }, { "Courier New", FW_NORMAL, "LiberationMono-Regular.ttf" },
		{ "Courier", FW_NORMAL, "LiberationMono-Regular.ttf" }, { "FixedSys", FW_NORMAL, "LiberationMono-Regular.ttf" } };
	for (const Case &c : cases)
	{
		const HFONT f = font(-16, 0, c.weight, c.face);
		const std::string got = fileOf(f);
		check(got == c.file, std::string(c.face) + " weight " + std::to_string(c.weight) + ": " + c.file + " (" + got + ")");
		DeleteObject(f);
	}
	// Windows' own file first, wherever it is (macOS: Arial.ttf): a copy
	// named arial.ttf in a later directory beats the Liberation file in an
	// earlier one; its own OS/2 average width (Liberation's 1187, as the
	// copy is Liberation's) where Liberation under its own name reports
	// Arial's 904.
	const std::string windows = fontDir("windows", { { "Arial.ttf", "LiberationSans-Regular.ttf" }, { "Arial_Bold.ttf", "LiberationSans-Bold.ttf" } });
	searchIn(lib + ":" + windows);
	{
		const HFONT f = font(-16, 0, FW_NORMAL, "Arial");
		const HDC dc = CreateCompatibleDC(nullptr);
		const HGDIOBJ old = SelectObject(dc, f);
		TEXTMETRICA tm = {};
		GetTextMetricsA(dc, &tm);
		check(endsWith(d3d8shim::gdiFontFile(f) ? d3d8shim::gdiFontFile(f) : "", "/windows/Arial.ttf") && tm.tmAveCharWidth == 9,
			"Windows' Arial.ttf (any case) is chosen before Liberation Sans of an earlier directory, its own xAvgCharWidth (1187: 9 at 16 "
			"pixels) used: " + fileOf(f) + ", " + std::to_string(tm.tmAveCharWidth));
		SelectObject(dc, old);
		DeleteObject(f);
		DeleteDC(dc);
	}
	// Debian's ttf-mscorefonts-installer names: Arial_Bold.ttf for bold.
	{
		const HFONT f = font(-16, 0, FW_BOLD, "Arial");
		const std::string p = d3d8shim::gdiFontFile(f) ? d3d8shim::gdiFontFile(f) : "";
		check(endsWith(p, "/windows/Arial_Bold.ttf"), "bold Arial: Debian's Arial_Bold.ttf before Liberation Sans Bold (" + p + ")");
		DeleteObject(f);
	}
	// The same name in two directories: the earlier directory's.
	const std::string second = fontDir("second", { { "LiberationSans-Regular.ttf", "LiberationSerif-Regular.ttf" } });
	searchIn(second + ":" + lib);
	{
		const HFONT f = font(-16, 0, FW_NORMAL, "Arial");
		const std::string p = d3d8shim::gdiFontFile(f) ? d3d8shim::gdiFontFile(f) : "";
		check(endsWith(p, "/second/LiberationSans-Regular.ttf"), "a name in two directories: the first directory's (" + p + ")");
		DeleteObject(f);
	}
	// Subdirectories are searched (/usr/share/fonts/liberation, truetype/...).
	const std::string nested = s_scratch + "/nested";
	::mkdir(nested.c_str(), 0700);
	fontDir("nested/a", {});
	fontDir("nested/a/b", { { "LiberationSans-Regular.ttf", "LiberationSans-Regular.ttf" } });
	searchIn(nested);
	{
		const HFONT f = font(-16, 0, FW_NORMAL, "Arial");
		check(fileOf(f) == "LiberationSans-Regular.ttf", "a file two directories deep is found (" + fileOf(f) + ")");
		DeleteObject(f);
	}
	// The fallback: no file anywhere, or RTS_NATIVE_FONT=bitmap: the bitmap
	// font (batch 39's Arial metrics: "Hello" 38 at 16 pixels, FF_SWISS
	// without TMPF_TRUETYPE); fonts made before keep their face.
	searchIn(lib);
	const HFONT before = font(-16, 0, FW_NORMAL, "Arial");
	const std::string empty = fontDir("empty", {});
	searchIn(empty);
	const HFONT none = font(-16, 0, FW_NORMAL, "Arial");
	setenv("RTS_NATIVE_FONT_DIR", lib.c_str(), 1);
	setenv("RTS_NATIVE_FONT", "bitmap", 1);
	d3d8shim::gdiFontSearchReset();
	const HFONT forced = font(-16, 0, FW_NORMAL, "Arial");
	{
		const HDC dc = CreateCompatibleDC(nullptr);
		const HGDIOBJ old = SelectObject(dc, none);
		TEXTMETRICA tm = {};
		GetTextMetricsA(dc, &tm);
		const int hello = extent(dc, L"Hello");
		SelectObject(dc, forced);
		const int forcedHello = extent(dc, L"Hello");
		check(fileOf(none) == "(bitmap)" && fileOf(forced) == "(bitmap)" && hello == 38 && forcedHello == 38 && tm.tmPitchAndFamily == 0x21,
			"no font file found (an empty RTS_NATIVE_FONT_DIR), or RTS_NATIVE_FONT=bitmap: the bitmap font, Arial's metrics (\"Hello\" "
			+ std::to_string(hello) + " and " + std::to_string(forcedHello) + ", family " + std::to_string(tm.tmPitchAndFamily) + ")");
		check(fileOf(before) == "LiberationSans-Regular.ttf", "a font made before the search changed keeps its file (" + fileOf(before) + ")");
		SelectObject(dc, old);
		DeleteDC(dc);
	}
	DeleteObject(before);
	DeleteObject(none);
	DeleteObject(forced);
#if !defined(__APPLE__)
	// Without RTS_NATIVE_FONT_DIR: the built-in directories, here those of a
	// scratch HOME and XDG_DATA_DIRS (nothing of the machine's; on macOS the
	// system's directories come first: not checked there).
	unsetenv("RTS_NATIVE_FONT_DIR");
	unsetenv("RTS_NATIVE_FONT");
	const std::string home = s_scratch + "/home";
	::mkdir(home.c_str(), 0700);
	fontDir("home/.fonts", { { "LiberationSans-Bold.ttf", "LiberationSans-Bold.ttf" } });
	const std::string data = s_scratch + "/data";
	::mkdir(data.c_str(), 0700);
	fontDir("data/fonts", { { "LiberationSans-Regular.ttf", "LiberationSans-Regular.ttf" } });
	const std::string oldHome = std::getenv("HOME") ? std::getenv("HOME") : "";
	setenv("HOME", home.c_str(), 1);
	setenv("XDG_DATA_HOME", (s_scratch + "/nowhere").c_str(), 1);
	setenv("XDG_DATA_DIRS", (s_scratch + "/nowhere:" + data).c_str(), 1);
	d3d8shim::gdiFontSearchReset();
	{
		const HFONT r = font(-16, 0, FW_NORMAL, "Arial"), b = font(-16, 0, FW_BOLD, "Arial");
		const std::string rp = d3d8shim::gdiFontFile(r) ? d3d8shim::gdiFontFile(r) : "", bp = d3d8shim::gdiFontFile(b) ? d3d8shim::gdiFontFile(b) : "";
		check(endsWith(rp, "/data/fonts/LiberationSans-Regular.ttf") && endsWith(bp, "/home/.fonts/LiberationSans-Bold.ttf"),
			"the built-in search: ~/.fonts and each XDG_DATA_DIRS entry's fonts (" + rp + ", " + bp + ")");
		DeleteObject(r);
		DeleteObject(b);
	}
	setenv("HOME", oldHome.c_str(), 1);
	unsetenv("XDG_DATA_HOME");
	unsetenv("XDG_DATA_DIRS");
#endif
	searchIn(lib);
}

/// Damaged files are refused, the next name of the chain taken.
void damaged()
{
	const std::string dir = s_scratch + "/damaged";
	::mkdir(dir.c_str(), 0700);
	const std::string lib = fontDir("lib", {});
	std::vector<uint8_t> file;
	{
		FILE *in = std::fopen((s_fonts + "/LiberationSans-Regular.ttf").c_str(), "rb");
		if (in)
		{
			uint8_t buf[65536];
			size_t n;
			while ((n = std::fread(buf, 1, sizeof(buf), in)) > 0)
				file.insert(file.end(), buf, buf + n);
			std::fclose(in);
		}
	}
	check(file.size() > 100000, "the Liberation Sans file read (" + std::to_string(file.size()) + " bytes)");
	if (file.size() <= 100000)
		return;
	const auto u16 = [&](size_t at) { return unsigned(file[at] << 8 | file[at + 1]); };
	const auto u32 = [&](size_t at) { return uint32_t(file[at]) << 24 | uint32_t(file[at + 1]) << 16 | uint32_t(file[at + 2]) << 8 | file[at + 3]; };
	const auto put32 = [](std::vector<uint8_t> &f, size_t at, uint32_t v) {
		f[at] = uint8_t(v >> 24), f[at + 1] = uint8_t(v >> 16), f[at + 2] = uint8_t(v >> 8), f[at + 3] = uint8_t(v);
	};
	const auto tableEntry = [&](const char *tag) -> size_t {
		for (unsigned i = 0; i < u16(4); ++i)
			if (std::memcmp(&file[12 + 16 * i], tag, 4) == 0)
				return 12 + 16 * i;
		return 0;
	};
	struct Damage
	{
		const char *what;
		std::vector<uint8_t> bytes;
	};
	std::vector<Damage> cases;
	cases.push_back({ "truncated to 1000 bytes", std::vector<uint8_t>(file.begin(), file.begin() + 1000) });
	cases.push_back({ "empty", {} });
	{
		std::vector<uint8_t> f = file;
		put32(f, tableEntry("glyf") + 12, uint32_t(file.size()));	// the length past the end
		cases.push_back({ "glyf's length past the file's end", f });
	}
	{
		std::vector<uint8_t> f = file;
		const size_t loca = u32(tableEntry("loca") + 8);
		const size_t head = u32(tableEntry("head") + 8);
		const bool longLoca = u16(head + 50) != 0;
		// The second glyph's location far beyond glyf.
		if (longLoca)
			put32(f, loca + 8, 0x7FFFFFF0u);
		else
			f[loca + 4] = 0xFF, f[loca + 5] = 0xF0;
		cases.push_back({ "a glyph location beyond glyf", f });
	}
	{
		std::vector<uint8_t> f = file;
		f[4] = 0x7F, f[5] = 0xFF;	// 32767 tables: the directory past the end
		cases.push_back({ "a table directory past the end", f });
	}
	{
		std::vector<uint8_t> f = file;
		f[0] = 'O', f[1] = 'T', f[2] = 'T', f[3] = 'O';
		cases.push_back({ "not TrueType outlines (OTTO)", f });
	}
	{
		std::vector<uint8_t> f = file;
		const size_t hhea = u32(tableEntry("hhea") + 8);
		f[hhea + 34] = 0xFF, f[hhea + 35] = 0xFF;	// more metrics than glyphs
		cases.push_back({ "more horizontal metrics than glyphs", f });
	}
	// The character map (batch 41b, the review: a subtable offset past the
	// end crashed inside CreateFontA). Liberation Sans 2.1.5's cmap: three
	// encoding records, (0, 3) and (3, 1) naming one format 4 subtable at
	// cmap + 28 (the one stb_truetype reads: the last Unicode record).
	const size_t cmap = u32(tableEntry("cmap") + 8);
	const auto put16 = [](std::vector<uint8_t> &f, size_t at, unsigned v) { f[at] = uint8_t(v >> 8), f[at + 1] = uint8_t(v); };
	{
		std::vector<uint8_t> f = file;
		for (unsigned i = 0; i < u16(cmap + 2); ++i)
			put32(f, cmap + 4 + 8 * i + 4, 0x7FFFFFF0u);
		cases.push_back({ "every cmap subtable offset past the file's end", f });
	}
	{
		std::vector<uint8_t> f = file;
		put16(f, cmap + 2, 0xFFFF);	// 65535 encoding records: 512 KiB past the cmap table (and the file)
		cases.push_back({ "cmap encoding records past the table", f });
	}
	{
		// The table's length cut to its header and two records: the third
		// ((3, 1), the one stb_truetype would use) lies past the table, in
		// the file (refused without reading anything outside the file).
		std::vector<uint8_t> f = file;
		put32(f, tableEntry("cmap") + 12, 4 + 8 * 2);
		cases.push_back({ "a cmap encoding record past the table's length", f });
	}
	const size_t sub = cmap + u32(cmap + 4 + 8 * 2 + 4);	// the (3, 1) record's format 4 subtable
	{
		std::vector<uint8_t> f = file;
		put16(f, sub + 10, 15);	// entrySelector: stb_truetype's binary search steps 15 times from it
		cases.push_back({ "format 4's search header not the specification's (entrySelector 15)", f });
	}
	{
		std::vector<uint8_t> f = file;
		put16(f, sub, 2);	// format 2 (stb_truetype asserts: high-byte mapping unsupported)
		cases.push_back({ "a cmap format stb_truetype cannot read (2)", f });
	}
	// The format 4 subtable copied to the file's end (the records pointed at
	// the copy), its first segment's glyph-index array beyond the end.
	const size_t subLength = u16(sub + 2), segments = u16(sub + 6) / 2;
	const auto moved = [&](std::vector<uint8_t> &f) {
		const size_t at = f.size();
		f.insert(f.end(), file.begin() + long(sub), file.begin() + long(sub + subLength));
		for (unsigned i = 0; i < u16(cmap + 2); ++i)
			put32(f, cmap + 4 + 8 * i + 4, uint32_t(at - cmap));
		return at;
	};
	{
		// The segment of U+20AC (not that of 'a', which a file must map).
		std::vector<uint8_t> f = file;
		const size_t at = moved(f);
		size_t euro = segments;
		for (size_t i = 0; i < segments; ++i)
			if (u16(sub + 16 + 2 * segments + 2 * i) <= 0x20AC && 0x20AC <= u16(sub + 14 + 2 * i))
				euro = i;
		check(euro < segments && !(u16(sub + 16 + 2 * segments + 2 * euro) <= 'a' && 'a' <= u16(sub + 14 + 2 * euro)),
			"format 4 has a segment for U+20AC, not 'a''s");
		put16(f, at + 16 + 6 * segments + 2 * (euro < segments ? euro : 0), 0xFFF0);	// its idRangeOffset: the array past the end
		cases.push_back({ "a format 4 glyph-index array past the file's end", f });
	}
	// A format 12 subtable at the file's end for the (3, 1) record (renamed
	// (3, 10)): GROUPS (first, last, first glyph), by default ' ' to '~' as
	// glyphs 3 to 97 (Liberation's order); COUNT the group count it states.
	struct Group
	{
		uint32_t first, last, glyph;
	};
	const auto format12 = [&](uint32_t count, std::vector<Group> groups = { { 0x20, 0x7E, 3 } }) {
		std::vector<uint8_t> f = file;
		const size_t at = f.size();
		f.resize(at + 16 + 12 * groups.size(), 0);
		put16(f, at, 12);
		put32(f, at + 4, uint32_t(16 + 12 * groups.size()));
		put32(f, at + 12, count);
		for (size_t i = 0; i < groups.size(); ++i)
		{
			put32(f, at + 16 + 12 * i, groups[i].first);
			put32(f, at + 20 + 12 * i, groups[i].last);
			put32(f, at + 24 + 12 * i, groups[i].glyph);
		}
		put16(f, cmap + 4 + 8 * 2 + 2, 10);
		put32(f, cmap + 4 + 8 * 2 + 4, uint32_t(at - cmap));
		return f;
	};
	cases.push_back({ "a format 12 subtable's groups past the file's end", format12(0x10000000u) });
	int index = 0;
	for (const Damage &c : cases)
	{
		const std::string sub = dir + "/" + std::to_string(index++);
		::mkdir(sub.c_str(), 0700);
		const std::string path = sub + "/arial.ttf";
		FILE *out = std::fopen(path.c_str(), "wb");
		if (out)
		{
			if (!c.bytes.empty())
				std::fwrite(c.bytes.data(), 1, c.bytes.size(), out);
			std::fclose(out);
		}
		searchIn(sub + ":" + lib);
		const HFONT f = font(-16, 0, FW_NORMAL, "Arial");
		check(fileOf(f) == "LiberationSans-Regular.ttf", std::string("a damaged arial.ttf (") + c.what + ") is refused, Liberation Sans taken ("
			+ fileOf(f) + ")");
		DeleteObject(f);
	}
	// The same damage with no other file: the bitmap font, nothing crashes.
	searchIn(dir + "/0");
	const HFONT f = font(-16, 0, FW_NORMAL, "Arial");
	check(fileOf(f) == "(bitmap)", "only a damaged file: the bitmap font (" + fileOf(f) + ")");
	DeleteObject(f);

	// What a file's glyphs draw (16 pixels, a 40 x 20 bitmap at pen 4): the
	// pixels and ExtTextOutW's answer.
	const auto pixels = [](HFONT font_, wchar_t ch, bool *answered = nullptr) {
		Canvas c(font_, 40, 20);
		const RECT all = { 0, 0, c.w, c.h };
		const BOOL ok = ExtTextOutW(c.dc, 4, 0, ETO_OPAQUE, &all, &ch, 1, nullptr);
		if (answered)
			*answered = ok != FALSE;
		return c.blue();
	};
	const auto install = [&](const std::string &name, const std::vector<uint8_t> &bytes) {
		const std::string d = dir + "/" + name;
		::mkdir(d.c_str(), 0700);
		FILE *out = std::fopen((d + "/arial.ttf").c_str(), "wb");
		if (out)
		{
			std::fwrite(bytes.data(), 1, bytes.size(), out);
			std::fclose(out);
		}
		searchIn(d + ":" + lib);
	};
	// A format 12 character map read as format 4's ('A' the same pixels).
	searchIn(lib);
	const HFONT reference = font(-16, 0, FW_NORMAL, "Arial");
	const std::vector<uint8_t> refA = pixels(reference, L'A'), refNotdef = pixels(reference, wchar_t(0x4E00));
	{
		install("format12", format12(1));
		const HFONT f12 = font(-16, 0, FW_NORMAL, "Arial");
		check(fileOf(f12) == "arial.ttf" && pixels(f12, L'A') == refA && pixels(f12, L'Á') == refNotdef,
			"a format 12 character map is read: 'A' as format 4 gives it, U+00C1 (not in it) .notdef (" + fileOf(f12) + ")");
		DeleteObject(f12);
		// A character mapped to a glyph the font does not have ('A' to
		// 0xF000, past maxp's 2620): .notdef.
		install("format12-past", format12(3, { { 0x20, 0x40, 3 }, { 0x41, 0x41, 0xF000 }, { 0x42, 0x7E, 37 } }));
		const HFONT past = font(-16, 0, FW_NORMAL, "Arial");
		check(fileOf(past) == "arial.ttf" && pixels(past, L'A') == refNotdef,
			"a character mapped past the font's glyphs is drawn as .notdef (" + fileOf(past) + ")");
		DeleteObject(past);
	}
	// .notdef's own outline damaged (glyph 0 made a composite of itself):
	// a character the font lacks draws nothing, the others as before.
	{
		std::vector<uint8_t> f = file;
		const size_t loca = u32(tableEntry("loca") + 8), glyf = u32(tableEntry("glyf") + 8);
		const size_t notdef = glyf + (u16(u32(tableEntry("head") + 8) + 50) ? u32(loca) : 2 * size_t(u16(loca)));
		const unsigned contours = u16(notdef);
		put16(f, notdef, 0xFFFF);			// numberOfContours -1: a composite
		put16(f, notdef + 10, 0x0002);		// ARGS_ARE_XY_VALUES, byte offsets, no more components
		put16(f, notdef + 12, 0);			// of glyph 0
		put16(f, notdef + 14, 0);
		install("notdef", f);
		const HFONT n = font(-16, 0, FW_NORMAL, "Arial");
		const std::vector<uint8_t> missing = pixels(n, wchar_t(0x4E00));
		long ink = 0;
		for (uint8_t v : missing)
			ink += v;
		check(contours > 0 && contours < 100 && fileOf(n) == "arial.ttf" && ink == 0 && pixels(n, L'A') == refA,
			".notdef's outline damaged: the file used, a missing character draws nothing, 'A' as before (" + fileOf(n) + ", ink " + std::to_string(ink) + ")");
		DeleteObject(n);
	}
	// Damaged glyphs of a file that is otherwise fine (batch 41b, the review:
	// a composite of itself recursed without end in stb_truetype): the file
	// is used, each such glyph drawn as .notdef (its box, its advance), the
	// others as before. Liberation Sans 2.1.5: U+00C1 (glyph 131) is 'A'
	// (36) and an acute (2335), records at the glyph's start + 10 and + 16;
	// U+00C2 (132) likewise; 'b' (glyph 69) a simple glyph of 204 bytes.
	const auto glyphAt = [&](unsigned g) {
		const size_t loca = u32(tableEntry("loca") + 8), glyf = u32(tableEntry("glyf") + 8);
		return glyf + (u16(u32(tableEntry("head") + 8) + 50) ? u32(loca + 4 * g) : 2 * size_t(u16(loca + 2 * g)));
	};
	struct GlyphDamage
	{
		const char *what;
		std::vector<uint8_t> bytes;
		wchar_t ch;
	};
	std::vector<GlyphDamage> glyphCases;
	const size_t aacute = glyphAt(131), acirc = glyphAt(132), b = glyphAt(69);
	const bool layout = u16(aacute + 10 + 2) == 36 && u16(aacute + 16 + 2) == 2335 && u16(acirc + 10 + 2) == 36 && int16_t(u16(b)) == 2;
	check(layout, "Liberation Sans 2.1.5's glyphs where this test expects them (U+00C1, U+00C2 composites of 'A'; 'b' simple)");
	if (layout)
	{
		{
			std::vector<uint8_t> f = file;
			put16(f, aacute + 10 + 2, 131);
			glyphCases.push_back({ "U+00C1 a composite of itself", f, L'Á' });
		}
		{
			std::vector<uint8_t> f = file;
			put16(f, aacute + 10 + 2, 132);
			put16(f, acirc + 10 + 2, 131);
			glyphCases.push_back({ "U+00C1 and U+00C2 composites of each other", f, L'Â' });
		}
		{
			// Eleven composites (U+00C1-U+00C5, U+00C7-U+00CC) in a chain,
			// each the next's first component.
			std::vector<uint8_t> f = file;
			const unsigned chain[] = { 131, 132, 133, 134, 135, 137, 138, 139, 140, 141, 142 };
			for (size_t i = 0; i + 1 < sizeof(chain) / sizeof(chain[0]); ++i)
				put16(f, glyphAt(chain[i]) + 10 + 2, chain[i + 1]);
			glyphCases.push_back({ "U+00C1 at the head of a chain of eleven composites", f, L'Á' });
		}
		{
			std::vector<uint8_t> f = file;
			put16(f, aacute + 16, u16(aacute + 16) & ~2u);	// the acute placed by matching points (stb_truetype asserts)
			glyphCases.push_back({ "U+00C1's acute placed by matching points", f, L'Á' });
		}
		{
			std::vector<uint8_t> f = file;
			put16(f, aacute + 16 + 4, 0x7FFF);	// the acute 32767 units right: past stb_truetype's 16-bit vertices
			glyphCases.push_back({ "U+00C1's acute moved past the 16-bit coordinates", f, L'Á' });
		}
		{
			// 'b' one contour of one off-curve point (stb_truetype reads the
			// point after it, past its array).
			std::vector<uint8_t> f = file;
			const uint8_t one[] = { 0, 1, 0, 0, 0, 0, 0, 100, 0, 100, 0, 0, 0, 0, 0x00, 0, 50, 0, 50 };
			std::memcpy(&f[b], one, sizeof(one));
			glyphCases.push_back({ "'b' a single off-curve point", f, L'b' });
		}
		{
			std::vector<uint8_t> f = file;
			put16(f, b + 10 + 2 * 2, 0xFFFF);	// instructionLength: the points past the glyph's 204 bytes
			glyphCases.push_back({ "'b''s outline past the glyph's end", f, L'b' });
		}
	}
	for (const GlyphDamage &c : glyphCases)
	{
		install(std::to_string(index++), c.bytes);
		const HFONT g = font(-16, 0, FW_NORMAL, "Arial");
		bool answered = false;
		const std::vector<uint8_t> drawn = pixels(g, c.ch, &answered);
		const wchar_t one[2] = { c.ch, 0 };
		HDC dc = CreateCompatibleDC(nullptr);
		const HGDIOBJ old = SelectObject(dc, g);
		const int advance = extent(dc, one);
		SelectObject(dc, old);
		DeleteDC(dc);
		check(fileOf(g) == "arial.ttf" && answered && drawn == refNotdef && advance == 12 && pixels(g, L'A') == refA,
			std::string("a damaged glyph (") + c.what + "): the file used, the character drawn as .notdef (advance " + std::to_string(advance)
				+ "), 'A' as before (" + fileOf(g) + ")");
		DeleteObject(g);
	}
	DeleteObject(reference);
	searchIn(lib);
}

/// Seeded byte changes over a real font's cmap, glyf, loca and hmtx (batch
/// 41b, the review) and its table directory's offsets, lengths and tags
/// (batch 41c, a quarter of the files): every file is either refused or drawn; nothing crashes
/// (the sanitizer trees: nothing read outside the file, no undefined
/// behaviour), and ExtTextOutW answers TRUE (nothing here fails to allocate).
void fuzz()
{
	std::vector<uint8_t> file;
	{
		FILE *in = std::fopen((s_fonts + "/LiberationSans-Regular.ttf").c_str(), "rb");
		if (in)
		{
			uint8_t buf[65536];
			size_t n;
			while ((n = std::fread(buf, 1, sizeof(buf), in)) > 0)
				file.insert(file.end(), buf, buf + n);
			std::fclose(in);
		}
	}
	if (file.size() < 1000)
	{
		check(false, "the fuzz's font read");
		return;
	}
	const auto u16 = [&](size_t at) { return unsigned(file[at] << 8 | file[at + 1]); };
	const auto u32 = [&](size_t at) { return uint32_t(file[at]) << 24 | uint32_t(file[at + 1]) << 16 | uint32_t(file[at + 2]) << 8 | file[at + 3]; };
	struct Region
	{
		const char *tag;
		size_t at, length;
	};
	std::vector<Region> regions;
	for (const char *tag : { "cmap", "glyf", "loca", "hmtx" })
		for (unsigned i = 0; i < u16(4); ++i)
			if (std::memcmp(&file[12 + 16 * i], tag, 4) == 0)
				regions.push_back({ tag, u32(12 + 16 * i + 8), u32(12 + 16 * i + 12) });
	const std::string lib = fontDir("lib", {});
	const std::string dir = s_scratch + "/fuzz";
	::mkdir(dir.c_str(), 0700);
	// Fixed: the same files every run. (By hand: RTS_TTF_FUZZ_SEED and
	// RTS_TTF_FUZZ_FILES for other and more files.)
	uint64_t state = 0x41b0000000000001ull;
	if (const char *seed = std::getenv("RTS_TTF_FUZZ_SEED"))
		state = std::strtoull(seed, nullptr, 0) * 2 + 1;
	const auto next = [&state]() {
		state = state * 6364136223846793005ull + 1442695040888963407ull;
		return uint32_t(state >> 33);
	};
	const char *files = std::getenv("RTS_TTF_FUZZ_FILES");
	const int kFiles = files ? std::max(1, std::atoi(files)) : 240;
	int accepted = 0, refused = 0, answeredFalse = 0;
	std::wstring text;
	for (wchar_t c = 0x20; c < 0x7F; ++c)
		text += c;
	text += L"ÁÂÅéüŁ€一";
	for (int i = 0; i < kFiles; ++i)
	{
		std::vector<uint8_t> f = file;
		if (next() % 4 == 0)
		{
			// The table directory (batch 41c, the review of 41b: an entry's
			// offset of 0 reached stb_truetype's unchecked CFF code): one to
			// three entries' offsets made 0, another table's, anywhere in the
			// file or past it, their lengths changed, or their tags another
			// table's (CFF and CFF2 among them).
			static const char *const tags[] = { "CFF ", "CFF2", "glyf", "loca", "head", "hhea", "hmtx", "maxp", "cmap", "OS/2", "post", "kern",
				"GPOS", "name" };
			const unsigned entries = u16(4);
			const int changes = 1 + int(next() % 3);
			for (int k = 0; k < changes; ++k)
			{
				const size_t e = 12 + 16 * size_t(next() % entries);
				const auto put32 = [&f](size_t at, uint32_t v) {
					f[at] = uint8_t(v >> 24), f[at + 1] = uint8_t(v >> 16), f[at + 2] = uint8_t(v >> 8), f[at + 3] = uint8_t(v);
				};
				switch (next() % 6)
				{
				case 0: put32(e + 8, 0); break;
				case 1: put32(e + 8, u32(12 + 16 * size_t(next() % entries) + 8)); break;
				case 2: put32(e + 8, next() % uint32_t(file.size())); break;
				case 3: put32(e + 8, uint32_t(file.size()) - next() % 64); break;
				case 4: put32(e + 12, (next() & 1) ? 0 : next() % uint32_t(file.size())); break;
				default: std::memcpy(&f[e], tags[next() % (sizeof(tags) / sizeof(tags[0]))], 4); break;
				}
			}
		}
		else
		{
			const Region &r = regions[next() % regions.size()];
			// Mostly the region's first bytes (headers, the first records), else anywhere in it.
			const size_t span = (next() & 1) ? std::min<size_t>(r.length, 64) : r.length;
			const int flips = 1 + int(next() % 8);
			for (int k = 0; k < flips && span; ++k)
				f[r.at + next() % span] = uint8_t(next());
		}
		const std::string sub = dir + "/" + std::to_string(i);
		::mkdir(sub.c_str(), 0700);
		FILE *out = std::fopen((sub + "/arial.ttf").c_str(), "wb");
		if (!out)
			continue;
		std::fwrite(f.data(), 1, f.size(), out);
		std::fclose(out);
		searchIn(sub);
		for (const int px : { -16, -40, -100 })
		{
			const HFONT h = font(px, 0, FW_NORMAL, "Arial");
			if (px == -16)
				(fileOf(h) == "arial.ttf" ? accepted : refused) += 1;
			{
				// (The canvas, which selects the font, gone before the font.)
				Canvas c(h, 240, 120);
				const RECT all = { 0, 0, c.w, c.h };
				if (!ExtTextOutW(c.dc, 2, 0, ETO_OPAQUE, &all, text.data(), UINT(text.size()), nullptr))
					++answeredFalse;
				// The same at a pen left of the bitmap and above it.
				ExtTextOutW(c.dc, -37, -11, 0, nullptr, text.data(), UINT(text.size()), nullptr);
				SIZE s = {};
				GetTextExtentPoint32W(c.dc, text.data(), int(text.size()), &s);
				TEXTMETRICA tm = {};
				GetTextMetricsA(c.dc, &tm);
			}
			DeleteObject(h);
		}
		::unlink((sub + "/arial.ttf").c_str());
	}
	check(accepted > 0 && refused > 0 && answeredFalse == 0, "fuzz: " + std::to_string(kFiles) + " damaged copies of Liberation Sans (a quarter in "
		"the table directory) drawn at 16, 40 and 100 pixels without a crash: " + std::to_string(accepted) + " used, " + std::to_string(refused) + " refused; ExtTextOutW answered FALSE "
		+ std::to_string(answeredFalse) + " time(s)");
	searchIn(lib);
}

/// Descriptors running out is no answer about a font (batch 41b, the
/// review: a failure to open, like one to allocate, was kept as 'no font'
/// for the rest of the process): the bitmap font meanwhile, the files once
/// descriptors are back.
void transient()
{
	const std::string lib = fontDir("lib", {});
	// Links of their own (files are loaded once per path: the "lib" ones are already).
	const std::string own = fontDir("transient", { { "LiberationSans-Regular.ttf", "LiberationSans-Regular.ttf" },
		{ "LiberationSans-Bold.ttf", "LiberationSans-Bold.ttf" } });
	struct rlimit old = {};
	if (::getrlimit(RLIMIT_NOFILE, &old) != 0)
	{
		check(false, "getrlimit");
		return;
	}
	std::vector<int> held;
	const auto exhaust = [&]() {
		struct rlimit low = old;
		low.rlim_cur = std::min<rlim_t>(old.rlim_cur, 256);
		::setrlimit(RLIMIT_NOFILE, &low);
		for (int fd; held.size() < 4096 && (fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC)) >= 0;)
			held.push_back(fd);
	};
	const auto release = [&]() {
		for (int fd : held)
			::close(fd);
		held.clear();
		::setrlimit(RLIMIT_NOFILE, &old);
	};
	// The directories cannot be listed: no answer yet.
	searchIn(own);
	exhaust();
	const HFONT during = font(-16, 0, FW_NORMAL, "Arial");
	const std::string duringFile = fileOf(during);
	release();
	const HFONT after = font(-16, 0, FW_NORMAL, "Arial");
	check(duringFile == "(bitmap)" && fileOf(after) == "LiberationSans-Regular.ttf",
		"no descriptor for the search: the bitmap font meanwhile, Liberation Sans once descriptors are back (" + duringFile + ", " + fileOf(after) + ")");
	// The directories listed, the bold file not yet opened: the same.
	exhaust();
	const HFONT boldDuring = font(-16, 0, FW_BOLD, "Arial");
	const std::string boldDuringFile = fileOf(boldDuring);
	release();
	const HFONT boldAfter = font(-16, 0, FW_BOLD, "Arial");
	check(boldDuringFile == "(bitmap)" && fileOf(boldAfter) == "LiberationSans-Bold.ttf",
		"no descriptor for the bold file: the bitmap font meanwhile (not the regular file simulated), Liberation Sans Bold afterwards ("
			+ boldDuringFile + ", " + fileOf(boldAfter) + ")");
	for (HFONT h : { during, after, boldDuring, boldAfter })
		DeleteObject(h);
	searchIn(lib);
}

/// Any part of a glyph is the same pixels as the whole glyph's (batch 41b,
/// the review: a glyph window starting at the baseline row gave stb_truetype
/// a window origin of 0, where it does not clamp edges above the window: an
/// assertion in builds with asserts, 8 pixels wrong without), for every face
/// and the simulated bold: each glyph drawn with its cell's top at every row
/// from one below the bitmap's top to a whole cell above it, and with its
/// pen at every column from a little right of the bitmap's left edge to its
/// whole width left of it, against the glyph drawn whole.
void windows()
{
	const std::string regularOnly = fontDir("regular-only", { { "LiberationSans-Regular.ttf", "LiberationSans-Regular.ttf" } });
	struct Face
	{
		const char *label, *dir, *face;
		int weight;
	};
	const Face faces[] = { { "Arial", "lib", "Arial", FW_NORMAL }, { "Arial bold", "lib", "Arial", FW_BOLD },
		{ "Times New Roman", "lib", "Times New Roman", FW_NORMAL }, { "Courier New", "lib", "Courier New", FW_NORMAL },
		{ "Arial bold simulated", "regular-only", "Arial", FW_BOLD } };
	const wchar_t chars[] = L"gjpqyQ_W@|HfÅ";
	for (const Face &face : faces)
	{
		searchIn(s_scratch + "/" + face.dir);
		long wrong = 0, compared = 0;
		std::string first;
		// (88 and 91 pixels: Liberation Sans' 'j' and 'Q' have their box tops
		// at row -64 there, a multiple of the rasterizer's tiles, and rows
		// below the baseline: the grid's rows must not start at the baseline,
		// where stb_truetype would not clamp the edges above.)
		for (const int px : { 16, 19, 40, 88, 91 })
		{
			const HFONT f = font(-px, 0, face.weight, face.face);
			const HDC probe = CreateCompatibleDC(nullptr);
			const HGDIOBJ old = SelectObject(probe, f);
			const TEXTMETRICA tm = metricsOf(probe);
			SelectObject(probe, old);
			DeleteDC(probe);
			const int pad = 12, w = int(tm.tmMaxCharWidth) + 2 * pad, h = int(tm.tmHeight);
			for (const wchar_t *p = px == 88 ? L"j" : px == 91 ? L"Q" : chars; *p; ++p)
			{
				Canvas whole(f, w, h + 2 * pad);
				const RECT all = { 0, 0, whole.w, whole.h };
				ExtTextOutW(whole.dc, pad, pad, ETO_OPAQUE, &all, p, 1, nullptr);
				Canvas part(f, w, h);
				const auto compare = [&](int x, int y) {
					const RECT r = { 0, 0, part.w, part.h };
					ExtTextOutW(part.dc, x, y, ETO_OPAQUE, &r, p, 1, nullptr);
					for (int py = 0; py < part.h; ++py)
						for (int px2 = 0; px2 < part.w; ++px2)
						{
							const int wx = px2 - x + pad, wy = py - y + pad;
							const uint8_t expect = wx >= 0 && wx < whole.w && wy >= 0 && wy < whole.h ? whole.at(wx, wy) : 0;
							++compared;
							if (part.at(px2, py) != expect && !wrong++)
								first = face.label + std::string(" ") + std::to_string(px) + " px U+" + std::to_string(unsigned(*p)) + " at (" + std::to_string(x)
									+ ", " + std::to_string(y) + ")";
						}
				};
				for (int y = 1; y >= -h; --y)
					compare(pad / 2, y);
				for (int x = pad; x >= -w; --x)
					compare(x, 0);
				compare(-3, -int(tm.tmAscent));
			}
			DeleteObject(f);
		}
		check(wrong == 0 && compared > 0, std::string(face.label) + ": every part of a glyph (cell tops at and above the bitmap's, the baseline at its "
			"top row included; pens left of it) is the whole glyph's pixels (" + std::to_string(wrong) + " of " + std::to_string(compared) + " differ"
			+ (wrong ? "; first: " + first : "") + ")");
	}
	searchIn(s_scratch + "/lib");
}

/// Metrics and advances against the files' tables (ttf_metrics.py).
void metrics()
{
	const std::string lib = fontDir("lib", {});
	searchIn(lib);
	const HDC dc = CreateCompatibleDC(nullptr);
	TEXTMETRICA tm = {};
	// The engine's 12-point Arial (FontCharsClass: -MulDiv(12, 96, 72), a
	// 16-pixel em). Liberation Sans: unitsPerEm 2048, usWinAscent 1854,
	// usWinDescent 434 (Arial's), hhea 1854 / -434 / lineGap 67,
	// advanceWidthMax 2740. Cell round(2288 x 16 / 2048 = 17.9) = 18, descent
	// round(3.39) = 3, ascent 15, internal leading 18 - 16 = 2, external
	// round(67 x 16 / 2048 = 0.52) = 1, average round(904 x 16 / 2048) = 7,
	// widest round(2740 x 16 / 2048 = 21.4) = 21.
	const HFONT f16 = font(-16, 0, FW_NORMAL, "Arial");
	const HGDIOBJ old = SelectObject(dc, f16);
	tm = metricsOf(dc);
	check(tm.tmHeight > 0 && tm.tmHeight == 18 && tm.tmAscent == 15 && tm.tmDescent == 3 && tm.tmInternalLeading == 2
			&& tm.tmExternalLeading == 1 && tm.tmAveCharWidth == 7 && tm.tmMaxCharWidth == 21 && tm.tmWeight == FW_NORMAL
			&& tm.tmPitchAndFamily == 0x27 && tm.tmOverhang == 0,
		"Arial 12 points (16-pixel em): cell 18, ascent 15, descent 3, leading 2 + 1, average 7, widest 21, variable pitch, TrueType, "
		"FF_SWISS (" + std::to_string(tm.tmHeight) + " " + std::to_string(tm.tmAscent) + " " + std::to_string(tm.tmDescent) + " "
			+ std::to_string(tm.tmInternalLeading) + " " + std::to_string(tm.tmExternalLeading) + " " + std::to_string(tm.tmAveCharWidth)
			+ " " + std::to_string(tm.tmMaxCharWidth) + " family " + std::to_string(tm.tmPitchAndFamily) + ")");
	// Each advance round(units x 16 / 2048): H 1479 -> 12, e 1139 -> 9,
	// l 455 -> 4, o 1139 -> 9; i 455 -> 4, m 1706 -> 13, W 1933 -> 15.
	check(extent(dc, L"Hello") == 38 && extent(dc, L"i") == 4 && extent(dc, L"m") == 13 && extent(dc, L"W") == 15,
		"advances at 16 pixels: \"Hello\" 38, i 4, m 13, W 15");
	// No kerning (GDI's ExtTextOut does not kern; the file has pairs for "AV").
	check(extent(dc, L"AV") == extent(dc, L"A") + extent(dc, L"V") && extent(dc, L"To") == extent(dc, L"T") + extent(dc, L"o"),
		"no kerning: \"AV\" and \"To\" are their letters' advances");
	// A positive height is the cell: 18 is the 16-pixel em's.
	const HFONT cell = font(18, 0, FW_NORMAL, "Arial");
	SelectObject(dc, cell);
	tm = metricsOf(dc);
	check(tm.tmHeight > 0 && tm.tmHeight == 18 && tm.tmAscent == 15 && tm.tmInternalLeading == 2 && extent(dc, L"Hello") == 38,
		"a positive height (18) is the cell's: the 16-pixel em's metrics and advances");
	// "Generals" at 16 pixels: width 0.4 em = 6, the average width; the
	// horizontal scale 6 / 904 (Arial's xAvgCharWidth, not Liberation's
	// 1187): H 1479 x 6 / 904 = 9.8 -> 10.
	const HFONT narrow = font(-16, 6, FW_NORMAL, "Generals");
	SelectObject(dc, narrow);
	tm = metricsOf(dc);
	check(tm.tmHeight > 0 && tm.tmHeight == 18 && tm.tmAveCharWidth == 6 && extent(dc, L"H") == 10,
		"\"Generals\" 0.4 em wide: average width 6 (Arial's 904 units), H 10, the same cell (" + std::to_string(tm.tmAveCharWidth) + ", "
			+ std::to_string(extent(dc, L"H")) + ")");
	// Bold: Liberation Sans Bold (xAvgCharWidth as Arial Bold's 983: 8).
	const HFONT bold = font(-16, 0, FW_BOLD, "Arial");
	SelectObject(dc, bold);
	tm = metricsOf(dc);
	check(tm.tmHeight > 0 && tm.tmHeight == 18 && tm.tmAveCharWidth == 8 && tm.tmWeight == FW_BOLD && extent(dc, L"Hello") == 39
			&& extent(dc, L"m") == 14,
		"bold at 16 pixels: average 8, \"Hello\" 39 (H 1479, e 1139, l 569, o 1251), m 14");
	// The options menu (WindowZH.big's Window\Menus\OptionsMenu.wnd): the
	// checkboxes CheckAlternateMouse (160, 302)-(352, 326) and
	// CheckDoubleClickAttackMove (387, 302)-(633, 326) at 800 x 600, header
	// template MinorTitle: Arial 14 points, -MulDiv(14, 96, 72) = -19. A
	// checkbox's text starts its height (24) right of its left edge
	// (W3DCheckBox.cpp's drawCheckBoxText): 184 and 411. At 19 pixels
	// "Alternate Mouse Setup" is 197 (ttf_metrics.py; 252 at 12 points
	// with the bitmap font's old advances), ending at 381: left of the next
	// box (387). "Double Click Guard" is 168, ending at 579 < 633.
	const HFONT f19 = font(-19, 0, FW_NORMAL, "Arial");
	SelectObject(dc, f19);
	const int alternate = extent(dc, L"Alternate Mouse Setup"), guard = extent(dc, L"Double Click Guard");
	check(alternate == 197 && guard == 168 && 160 + 24 + alternate < 387 && 387 + 24 + guard <= 633,
		"Arial 14 points (19 pixels): \"Alternate Mouse Setup\" 197, \"Double Click Guard\" 168: the first ends at x " + std::to_string(184 + alternate)
			+ ", left of the second checkbox (387); " + std::to_string(alternate) + ", " + std::to_string(guard));
	// Every ASCII advance at 2048 pixels is the file's hmtx value (an
	// independent copy, from ttf_metrics.py).
	{
		static const short kUnits[2][95] = {
			{ 569, 569, 727, 1139, 1139, 1821, 1366, 391, 682, 682, 797, 1196, 569, 682, 569, 569, 1139, 1139, 1139, 1139, 1139, 1139, 1139, 1139,
				1139, 1139, 569, 569, 1196, 1196, 1196, 1139, 2079, 1366, 1366, 1479, 1479, 1366, 1251, 1593, 1479, 569, 1024, 1366, 1139, 1706,
				1479, 1593, 1366, 1593, 1479, 1366, 1251, 1479, 1366, 1933, 1366, 1366, 1251, 569, 569, 569, 961, 1139, 682, 1139, 1139, 1024,
				1139, 1139, 569, 1139, 1139, 455, 455, 1024, 455, 1706, 1139, 1139, 1139, 1139, 682, 1024, 569, 1139, 1024, 1479, 1024, 1024,
				1024, 684, 532, 684, 1196 },
			{ 569, 682, 971, 1139, 1139, 1821, 1479, 487, 682, 682, 797, 1196, 569, 682, 569, 569, 1139, 1139, 1139, 1139, 1139, 1139, 1139, 1139,
				1139, 1139, 682, 682, 1196, 1196, 1196, 1251, 1997, 1479, 1479, 1479, 1479, 1366, 1251, 1593, 1479, 569, 1139, 1479, 1251, 1706,
				1479, 1593, 1366, 1593, 1479, 1366, 1251, 1479, 1366, 1933, 1366, 1366, 1251, 682, 569, 682, 1196, 1139, 682, 1139, 1251, 1139,
				1251, 1139, 682, 1251, 1251, 569, 569, 1139, 569, 1821, 1251, 1251, 1251, 1251, 797, 1139, 682, 1251, 1139, 1593, 1139, 1139,
				1024, 797, 573, 797, 1196 },
		};
		int wrong = 0;
		std::string first;
		for (int b = 0; b < 2; ++b)
		{
			const HFONT big = font(-2048, 0, b ? FW_BOLD : FW_NORMAL, "Arial");
			SelectObject(dc, big);
			for (int ch = 0x20; ch < 0x7f; ++ch)
			{
				const wchar_t one[2] = { wchar_t(ch), 0 };
				if (extent(dc, one) != kUnits[b][ch - 0x20] && !wrong++)
					first = std::string(b ? "bold " : "") + char(ch) + " " + std::to_string(extent(dc, one));
			}
			SelectObject(dc, f16);
			DeleteObject(big);
		}
		check(wrong == 0, "every advance ' ' to '~' at a 2048-pixel em is the file's (regular and bold)" + (wrong ? ": first wrong " + first : ""));
	}
	// Courier New's substitute: fixed pitch (post.isFixedPitch), 1229 units
	// a character: 13 pixels (Courier 10 points) -> round(7.8) = 8, FF_MODERN.
	const HFONT mono = font(-13, 0, FW_NORMAL, "Courier");
	SelectObject(dc, mono);
	tm = metricsOf(dc);
	check(tm.tmHeight > 0 && extent(dc, L"iWm") == 24 && tm.tmAveCharWidth == 8 && (tm.tmPitchAndFamily & 1) == 0
			&& (tm.tmPitchAndFamily & 0xF0) == 0x30,
		"Courier 10 points: \"iWm\" 24 (8 each), average 8, a fixed pitch, FF_MODERN (" + std::to_string(extent(dc, L"iWm")) + ")");
	// Times New Roman's substitute: Liberation Serif's Windows metrics (1825 /
	// 443): a 19-pixel em's cell round(2268 x 19 / 2048 = 21.04) = 21,
	// descent round(4.11) = 4; FF_ROMAN.
	const HFONT serif = font(-19, 0, FW_NORMAL, "Times New Roman");
	SelectObject(dc, serif);
	tm = metricsOf(dc);
	check(tm.tmHeight > 0 && tm.tmHeight == 21 && tm.tmDescent == 4 && (tm.tmPitchAndFamily & 0xF0) == 0x10,
		"Times New Roman 14 points: Liberation Serif's cell 21, descent 4, FF_ROMAN (" + std::to_string(tm.tmHeight) + ", "
			+ std::to_string(tm.tmDescent) + ")");
	// A character the font lacks (U+4E00), a lone surrogate (U+D800), a
	// value above U+10FFFF (0xFFFFFFE9: negative as wchar_t): the .notdef
	// glyph, 1536 units (12 pixels at 16).
	SelectObject(dc, f16);
	int notdef = 0;
	for (const uint32_t v : { 0x4E00u, 0xD800u, 0xFFFFFFE9u, 0x110000u })
	{
		const wchar_t c[2] = { wchar_t(v), 0 };
		notdef += extent(dc, c) == 12;
	}
	check(notdef == 4, "U+4E00, U+D800, 0xFFFFFFE9 and 0x110000 advance as .notdef (12 pixels at 16): " + std::to_string(notdef) + " of 4");
	SelectObject(dc, old);
	for (HFONT f : { f16, cell, narrow, bold, f19, mono, serif })
		DeleteObject(f);
	DeleteDC(dc);
	// Bold with only a regular file: simulated, a pixel wider each.
	const std::string regularOnly = fontDir("regular-only", { { "LiberationSans-Regular.ttf", "LiberationSans-Regular.ttf" } });
	searchIn(regularOnly);
	{
		const HFONT r = font(-16, 0, FW_NORMAL, "Arial"), b = font(-16, 0, FW_BOLD, "Arial");
		const HDC d = CreateCompatibleDC(nullptr);
		const HGDIOBJ o = SelectObject(d, r);
		const int regular = extent(d, L"Hello");
		SelectObject(d, b);
		const int simulated = extent(d, L"Hello");
		check(fileOf(b) == "LiberationSans-Regular.ttf" && regular == 38 && simulated == 43,
			"bold without a bold file: the regular file, each advance a pixel wider (\"Hello\" 38 -> " + std::to_string(simulated) + ")");
		// Drawn heavier: the glyph again a pixel to the right.
		const auto ink = [](HFONT font_) {
			long sum = 0;
			{
				Canvas c(font_, 24, 18);
				const wchar_t B = L'B';
				c.draw(&B, 1);
				for (uint8_t v : c.blue())
					sum += v;
			}
			return sum;
		};
		const long plain = ink(r), heavy = ink(b);
		check(heavy > plain * 6 / 5, "the simulated bold 'B' is heavier: " + std::to_string(heavy) + " vs " + std::to_string(plain));
		SelectObject(d, o);
		DeleteObject(r);
		DeleteObject(b);
		DeleteDC(d);
	}
	searchIn(lib);
}

/// The glyphs: drawn, antialiased, deterministic, inside FontCharsClass's columns.
void glyphs()
{
	searchIn(s_scratch + "/lib");
	const HFONT f = font(-16, 0, FW_NORMAL, "Arial");
	const HFONT b = font(-16, 0, FW_BOLD, "Arial");
	// FontCharsClass's scratch bitmap: tmMaxCharWidth + PixelOverlap (16 / 8)
	// + 1 columns, the cell's rows.
	{
		Canvas c(f, 21 + 2 + 1, 18);
		int empty = 0, faint = 0, outside = 0, grey = 0, total = 0;
		std::string emptyOnes, outsideOnes, faintOnes;
		for (int ch = 0x21; ch < 0x7f; ++ch)
		{
			const wchar_t w = wchar_t(ch);
			c.draw(&w, 1);
			const int advance = extent(c.dc, std::wstring(1, w).c_str());
			int inked = 0, strong = 0;
			for (int y = 0; y < c.h; ++y)
				for (int x = 0; x < c.w; ++x)
				{
					const uint8_t v = c.at(x, y);
					inked += v != 0;
					strong += v >= 128;
					grey += v > 0 && v < 255;
					total += v != 0;
					// FontCharsClass copies the advance and 2 columns (PixelOverlap).
					if (v && x >= advance + 2 && !outside++)
						outsideOnes += char(ch);
				}
			if (!inked && emptyOnes.size() < 10)
				emptyOnes += char(ch);
			if (!strong)
				faintOnes += char(ch);
			empty += inked == 0;
			faint += strong == 0;
		}
		check(empty == 0, "every glyph '!' to '~' at 16 pixels draws coverage" + (empty ? ": none for " + emptyOnes : ""));
		check(faint == 0, "each has pixels at half coverage or more (unhinted: a one-pixel stem between two columns is two greys; " + std::to_string(faint) + " without: " + faintOnes + ")");
		check(grey > total / 5, "antialiased: " + std::to_string(grey) + " of " + std::to_string(total) + " inked pixels grey");
		check(outside == 0, "no glyph inks past its advance plus FontCharsClass's 2 overlap columns" + (outside ? ": " + outsideOnes : ""));
		// The cell: nothing above the ascent of 'A' at row 0 or below it;
		// 'A''s apex near the cap height (1409 units: 11 pixels above the
		// baseline at 15), its legs on the baseline (row 14).
		const wchar_t A = L'A';
		c.draw(&A, 1);
		int top = c.h, bottom = -1;
		for (int y = 0; y < c.h; ++y)
			for (int x = 0; x < c.w; ++x)
				if (c.at(x, y) >= 128)
				{
					top = std::min(top, y);
					bottom = std::max(bottom, y);
				}
		check(top >= 3 && top <= 5 && bottom == 14, "'A' from row " + std::to_string(top) + " to " + std::to_string(bottom)
			+ " (the cap height 11 pixels above the baseline at 15)");
		// 'H' where its left stem falls: its left side bearing is 158 units
		// (1.23 pixels at 16), the stem 1.42 pixels wide (182 units): column 0
		// empty, columns 1 and 2 inked, the right stem ending before column 11
		// (its advance, 12).
		const wchar_t H = L'H';
		c.draw(&H, 1);
		int col0 = 0, col1 = 0, col2 = 0, col11 = 0;
		for (int y = 0; y < c.h; ++y)
		{
			col0 += c.at(0, y);
			col1 += c.at(1, y);
			col2 += c.at(2, y);
			col11 += c.at(11, y);
		}
		check(col0 == 0 && col1 > 0 && col2 > col1 && col11 == 0, "'H''s stems where its side bearings put them: column 0 empty, 1 and 2 inked, "
			"11 empty (" + std::to_string(col0) + " " + std::to_string(col1) + " " + std::to_string(col2) + " " + std::to_string(col11) + ")");
		// 'g' descends below the baseline, within the descent (rows 15-17).
		const wchar_t g = L'g';
		c.draw(&g, 1);
		int below = 0;
		for (int y = 15; y < 18; ++y)
			for (int x = 0; x < c.w; ++x)
				below += c.at(x, y) >= 128;
		check(below > 0, "'g' descends into the descent");
		// .notdef: a box, drawn.
		const wchar_t cjk = wchar_t(0x4E00);
		c.draw(&cjk, 1);
		int boxInk = 0;
		for (uint8_t v : c.blue())
			boxInk += v != 0;
		check(boxInk > 10, "a character the font lacks draws the .notdef box (" + std::to_string(boxInk) + " pixels)");
		// 'W' drawn one column right (Store_GDI_Char's origin): the same pixels moved.
		const wchar_t W = L'W';
		c.draw(&W, 1, 0);
		const std::vector<uint8_t> at0 = c.blue();
		c.draw(&W, 1, 1);
		const std::vector<uint8_t> at1 = c.blue();
		bool moved = true;
		for (int y = 0; y < c.h; ++y)
			for (int x = 0; x + 1 < c.w; ++x)
				moved = moved && at1[size_t(y) * c.w + x + 1] == at0[size_t(y) * c.w + x];
		check(moved, "a glyph drawn a pixel further right is the same pixels a pixel further right");
	}
	// Deterministic: the same string at the same size gives the same pixels,
	// and a second font of the same face and size the same again.
	{
		const wchar_t text[] = L"Alternate Mouse Setup";
		Canvas c(f, 220, 18);
		c.draw(text, int(std::wcslen(text)));
		const std::vector<uint8_t> first = c.blue();
		c.draw(text, int(std::wcslen(text)));
		const std::vector<uint8_t> second = c.blue();
		const HFONT again = font(-16, 0, FW_NORMAL, "Arial");
		SelectObject(c.dc, again);
		c.draw(text, int(std::wcslen(text)));
		const std::vector<uint8_t> third = c.blue();
		SelectObject(c.dc, f);
		DeleteObject(again);
		long sum = 0;
		for (uint8_t v : first)
			sum += v;
		check(first == second && first == third && sum > 0, "the same string at the same size draws the same pixels, three times (coverage sum "
			+ std::to_string(sum) + ")");
		// The whole string's pixels are its characters' at their pens (no
		// kerning, whole-pixel pens: each drawn alone and added up).
		std::vector<int> composed(first.size(), 0);
		int pen = 0;
		for (const wchar_t *p = text; *p; ++p)
		{
			c.draw(p, 1, pen);
			const std::vector<uint8_t> one = c.blue();
			for (size_t i = 0; i < one.size(); ++i)
				composed[i] = std::max<int>(composed[i], one[i]);
			pen += extent(c.dc, std::wstring(1, *p).c_str());
		}
		int differ = 0;
		for (size_t i = 0; i < first.size(); ++i)
			differ += composed[i] != first[i] && !(first[i] > 0 && composed[i] > 0);
		check(differ == 0, "a string's pixels are where its characters', each at its whole-pixel pen, fall (" + std::to_string(differ) + " pixels differ)");
	}
	// Bold is heavier ('B': the same advance, 1479 units, in both).
	{
		const auto ink = [](HFONT font_) {
			Canvas c(font_, 24, 18);
			const wchar_t B = L'B';
			c.draw(&B, 1);
			long s = 0;
			for (uint8_t v : c.blue())
				s += v;
			return s;
		};
		const long r = ink(f), bo = ink(b);
		check(bo > r * 6 / 5, "bold 'B' is heavier than regular: " + std::to_string(bo) + " vs " + std::to_string(r));
	}
	// Colours, clipping and transparency as for the bitmap font.
	{
		Canvas c(f, 24, 18);
		std::memset(c.bits, 0, size_t(c.stride) * 18);
		SetTextColor(c.dc, RGB(255, 0, 0));
		SetBkMode(c.dc, TRANSPARENT);
		const RECT clip = { 0, 0, 5, 18 };
		const wchar_t H = L'H';
		ExtTextOutW(c.dc, 0, 0, ETO_CLIPPED, &clip, &H, 1, nullptr);
		bool ok = true;
		int red = 0;
		for (int y = 0; y < 18; ++y)
			for (int x = 0; x < 24; ++x)
			{
				const uint8_t *p = c.bits + size_t(y) * c.stride + size_t(x) * 3;
				ok = ok && p[0] == 0 && p[1] == 0 && (x < 5 || p[2] == 0);
				red += p[2] != 0;
			}
		check(ok && red > 0, "red text, transparent, clipped to five columns: BGR order, nothing outside the clip");
	}
	DeleteObject(f);
	DeleteObject(b);
}

/// Long strings, huge fonts and pens far away: bounded work.
void limits()
{
	searchIn(s_scratch + "/lib");
	const HFONT huge = font(-2048, 4096, FW_NORMAL, "Arial");
	{
	Canvas c(huge, 64, 32);
	std::wstring many(600000, L'W');
	SIZE ext = {};
	check(!GetTextExtentPoint32W(c.dc, many.data(), int(many.size()), &ext),
		"GetTextExtentPoint32W fails for an extent above 2^31 - 1 pixels (600000 'W' at the largest font)");
	const auto start = std::chrono::steady_clock::now();
	// (The cell's top 440 pixels above the bitmap: 'W' reaches 1409 of its
	// 1854 ascent units up, so its top lands in the bitmap.)
	const BOOL drew = ExtTextOutW(c.dc, 0, -440, 0, nullptr, many.data(), UINT(many.size()), nullptr);
	const BOOL far = ExtTextOutW(c.dc, INT_MIN + 10, 0, 0, nullptr, L"WWW", 3, nullptr);
	const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	check(drew && far && seconds < 20.0, "ExtTextOutW of 600000 huge glyphs into a 64 x 32 bitmap draws only what lands in it (" + std::to_string(seconds) + " s)");
	// A huge glyph into the small bitmap: its visible part only (some ink).
	long sum = 0;
	for (uint8_t v : c.blue())
		sum += v;
	check(sum > 0, "the first huge 'W''s visible part is drawn");
	}
	DeleteObject(huge);
}

/// Two threads making fonts and drawing at once: the same pixels as alone.
void threads()
{
	searchIn(s_scratch + "/lib");
	const wchar_t text[] = L"Double Click Guard";
	std::vector<uint8_t> alone;
	{
		const HFONT f = font(-19, 0, FW_NORMAL, "Arial");
		{
			Canvas c(f, 200, 22);
			c.draw(text, int(std::wcslen(text)));
			alone = c.blue();
		}
		DeleteObject(f);
	}
	std::atomic<int> differ{ 0 };
	// A search reset in between: the threads' first fonts search again.
	d3d8shim::gdiFontSearchReset();
	const auto work = [&]() {
		for (int i = 0; i < 20; ++i)
		{
			const HFONT f = font(-19, 0, FW_NORMAL, "Arial");
			{
				Canvas c(f, 200, 22);
				c.draw(text, int(std::wcslen(text)));
				if (c.blue() != alone)
					++differ;
			}
			DeleteObject(f);
		}
	};
	std::thread a(work), b(work);
	a.join();
	b.join();
	check(differ == 0, "two threads making fonts and drawing (from a fresh search): the same pixels as alone (" + std::to_string(differ.load())
		+ " of 40 differ)");
}

} // namespace

/// FONTDIR's NAME read whole (empty when it cannot be).
std::vector<uint8_t> readFont(const std::string &name)
{
	std::vector<uint8_t> file;
	if (FILE *in = std::fopen((s_fonts + "/" + name).c_str(), "rb"))
	{
		uint8_t buf[65536];
		size_t n;
		while ((n = std::fread(buf, 1, sizeof(buf), in)) > 0)
			file.insert(file.end(), buf, buf + n);
		std::fclose(in);
	}
	return file;
}

/// Big-endian fields of a font file in memory.
struct Bytes
{
	std::vector<uint8_t> &f;
	unsigned u16(size_t at) const { return unsigned(f[at] << 8 | f[at + 1]); }
	uint32_t u32(size_t at) const { return uint32_t(f[at]) << 24 | uint32_t(f[at + 1]) << 16 | uint32_t(f[at + 2]) << 8 | f[at + 3]; }
	void put16(size_t at, unsigned v) { f[at] = uint8_t(v >> 8), f[at + 1] = uint8_t(v); }
	void put32(size_t at, uint32_t v) { f[at] = uint8_t(v >> 24), f[at + 1] = uint8_t(v >> 16), f[at + 2] = uint8_t(v >> 8), f[at + 3] = uint8_t(v); }
	/// The directory entry of TAG (0: none).
	size_t entry(const char *tag) const
	{
		for (unsigned i = 0; i < u16(4); ++i)
			if (std::memcmp(&f[12 + 16 * i], tag, 4) == 0)
				return 12 + 16 * i;
		return 0;
	}
	size_t offset(const char *tag) const { return u32(entry(tag) + 8); }
	/// Bytes appended at the end, 4-aligned; their offset.
	size_t append(const std::vector<uint8_t> &more)
	{
		while (f.size() % 4)
			f.push_back(0);
		const size_t at = f.size();
		f.insert(f.end(), more.begin(), more.end());
		return at;
	}
};

/// A copy of FILE (Liberation Sans) with EXTRA glyphs appended as glyphs
/// numGlyphs, numGlyphs + 1, ... (each its glyf bytes; empty: an empty
/// glyph): a new glyf (the old one's bytes, then theirs), a long loca, an
/// hmtx of long metrics only (theirs advance 1229, lsb 0), maxp's and hhea's
/// counts, and a format 12 character map ' ' to '~' as Liberation's glyphs 3
/// to 97 (the (3, 1) record renamed (3, 10) and pointed at it) plus CP as
/// glyph GLYPH.
std::vector<uint8_t> withGlyphs(const std::vector<uint8_t> &file, const std::vector<std::vector<uint8_t>> &extra, uint32_t cp, uint32_t glyph)
{
	std::vector<uint8_t> f = file;
	Bytes b{ f };
	const size_t head = b.offset("head"), maxp = b.offset("maxp"), hhea = b.offset("hhea"), loca = b.offset("loca"), glyf = b.offset("glyf"),
				 hmtx = b.offset("hmtx"), cmap = b.offset("cmap");
	const unsigned glyphs = b.u16(maxp + 4), metrics = b.u16(hhea + 34);
	const bool longLoca = b.u16(head + 50) != 0;
	const auto location = [&](unsigned g) { return longLoca ? b.u32(loca + 4 * g) : 2 * uint32_t(b.u16(loca + 2 * g)); };
	std::vector<uint8_t> newGlyf(file.begin() + long(glyf), file.begin() + long(glyf + location(glyphs)));
	std::vector<uint32_t> at;
	for (unsigned g = 0; g <= glyphs; ++g)
		at.push_back(location(g));
	at.pop_back();
	for (const std::vector<uint8_t> &g : extra)
	{
		while (newGlyf.size() % 4)
			newGlyf.push_back(0);
		at.push_back(uint32_t(newGlyf.size()));
		newGlyf.insert(newGlyf.end(), g.begin(), g.end());
	}
	while (newGlyf.size() % 4)
		newGlyf.push_back(0);
	at.push_back(uint32_t(newGlyf.size()));
	std::vector<uint8_t> newLoca(4 * at.size());
	for (size_t i = 0; i < at.size(); ++i)
		newLoca[4 * i] = uint8_t(at[i] >> 24), newLoca[4 * i + 1] = uint8_t(at[i] >> 16), newLoca[4 * i + 2] = uint8_t(at[i] >> 8), newLoca[4 * i + 3] = uint8_t(at[i]);
	const unsigned total = unsigned(glyphs + extra.size());
	std::vector<uint8_t> newHmtx(4 * size_t(total));
	for (unsigned g = 0; g < total; ++g)
	{
		const unsigned advance = g < glyphs ? b.u16(hmtx + 4 * std::min(g, metrics - 1)) : 1229;
		const unsigned lsb = g < glyphs ? (g < metrics ? b.u16(hmtx + 4 * g + 2) : b.u16(hmtx + 4 * metrics + 2 * (g - metrics))) : 0;
		newHmtx[4 * g] = uint8_t(advance >> 8), newHmtx[4 * g + 1] = uint8_t(advance), newHmtx[4 * g + 2] = uint8_t(lsb >> 8), newHmtx[4 * g + 3] = uint8_t(lsb);
	}
	std::vector<uint8_t> map(16 + 24, 0);
	{
		Bytes m{ map };
		m.put16(0, 12);
		m.put32(4, uint32_t(map.size()));
		m.put32(12, 2);
		m.put32(16, 0x20), m.put32(20, 0x7E), m.put32(24, 3);
		m.put32(28, cp), m.put32(32, cp), m.put32(36, glyph);
	}
	const size_t gAt = b.append(newGlyf), lAt = b.append(newLoca), hAt = b.append(newHmtx), mAt = b.append(map);
	b.put32(b.entry("glyf") + 8, uint32_t(gAt)), b.put32(b.entry("glyf") + 12, uint32_t(newGlyf.size()));
	b.put32(b.entry("loca") + 8, uint32_t(lAt)), b.put32(b.entry("loca") + 12, uint32_t(newLoca.size()));
	b.put32(b.entry("hmtx") + 8, uint32_t(hAt)), b.put32(b.entry("hmtx") + 12, uint32_t(newHmtx.size()));
	b.put16(head + 50, 1);
	b.put16(maxp + 4, total);
	b.put16(hhea + 34, total);
	b.put16(cmap + 4 + 8 * 2 + 2, 10);
	b.put32(cmap + 4 + 8 * 2 + 4, uint32_t(mAt - cmap));
	return f;
}

/// A composite glyph's bytes: COMPONENTS (glyph indices), each placed at
/// (0, 0) by byte offsets; its box (0, 0)-(1000, 1000).
std::vector<uint8_t> composite(const std::vector<unsigned> &components)
{
	std::vector<uint8_t> g(10, 0);
	Bytes b{ g };
	b.put16(0, 0xFFFF);
	b.put16(6, 1000), b.put16(8, 1000);
	for (size_t i = 0; i < components.size(); ++i)
	{
		const size_t at = g.size();
		g.resize(at + 6, 0);
		b.put16(at, 0x0002 | (i + 1 < components.size() ? 0x0020 : 0));	// ARGS_ARE_XY_VALUES, MORE_COMPONENTS
		b.put16(at + 2, components[i]);
	}
	return g;
}

/// Composites that stb_truetype would expand without end or for too long
/// (batch 41c, the review of 41b: the depth was counted only for components
/// that had vertices, and a child checked before its parent was not walked
/// again, so chains of composites ending in an empty glyph passed at any
/// depth: 62915 levels overflowed stb_truetype's stack, a 24-level binary
/// chain took over a second for one glyph). Each crafted font maps U+00C1 to
/// its root, appended after its chain (children before parents in glyph
/// order); a refused root draws .notdef, an accepted one (empty) nothing,
/// with its own advance (1229 units: 10 pixels at 16).
void composites()
{
	const std::string dir = s_scratch + "/composites";
	::mkdir(dir.c_str(), 0700);
	const std::string lib = fontDir("lib", {});
	const std::vector<uint8_t> file = readFont("LiberationSans-Regular.ttf");
	if (file.size() < 100000)
	{
		check(false, "the composites' font read");
		return;
	}
	std::vector<uint8_t> copy = file;
	const unsigned base = Bytes{ copy }.u16(Bytes{ copy }.offset("maxp") + 4);
	searchIn(lib);
	const HFONT reference = font(-16, 0, FW_NORMAL, "Arial");
	const auto pixels = [](HFONT f, wchar_t ch) {
		Canvas c(f, 40, 20);
		const RECT all = { 0, 0, c.w, c.h };
		ExtTextOutW(c.dc, 4, 0, ETO_OPAQUE, &all, &ch, 1, nullptr);
		return c.blue();
	};
	const std::vector<uint8_t> refNotdef = pixels(reference, wchar_t(0x4E00)), refA = pixels(reference, L'A');
	DeleteObject(reference);
	struct Case
	{
		std::string what;
		std::vector<std::vector<uint8_t>> glyphs;	// appended from glyph BASE; the last the root
		bool accepted;
	};
	// A chain of LEVELS composites, each FANOUT times the one below, the
	// lowest of the empty glyph BASE.
	const auto chain = [&](int levels, int fanout) {
		std::vector<std::vector<uint8_t>> g(1);	// BASE: empty
		for (int k = 1; k <= levels; ++k)
			g.push_back(composite(std::vector<unsigned>(size_t(fanout), base + unsigned(k) - 1)));
		return g;
	};
	std::vector<Case> cases;
	cases.push_back({ "a chain of 8 composites ending in an empty glyph (the deepest allowed)", chain(8, 1), true });
	cases.push_back({ "a chain of 9 composites ending in an empty glyph", chain(9, 1), false });
	cases.push_back({ "a chain of 100 composites ending in an empty glyph", chain(100, 1), false });
	cases.push_back({ "a chain of 30000 composites ending in an empty glyph", chain(30000, 1), false });
	cases.push_back({ "a chain of " + std::to_string(65535 - base - 1) + " composites ending in an empty glyph (65535 glyphs)",
		chain(int(65535 - base - 1), 1), false });
	cases.push_back({ "a binary chain of 24 levels ending in an empty glyph (2^25 outlines)", chain(24, 2), false });
	cases.push_back({ "3 levels of 15 components each (3616 outlines, the budget 4096)", chain(3, 15), true });
	cases.push_back({ "3 levels of 16 components each (4369 outlines)", chain(3, 16), false });
	{
		// The root first in glyph order, its chain after it (the parent
		// checked before its children).
		std::vector<std::vector<uint8_t>> g;
		for (int k = 0; k < 9; ++k)
			g.push_back(composite({ base + unsigned(k) + 1 }));
		g.push_back({});
		cases.push_back({ "a chain of 9 composites ending in an empty glyph, parents first", g, false });
	}
	int index = 0;
	for (const Case &c : cases)
	{
		// (The last case's root is its first glyph, BASE.)
		const bool parentsFirst = c.what.find("parents first") != std::string::npos;
		const std::vector<uint8_t> bytes = withGlyphs(file, c.glyphs, 0xC1, parentsFirst ? base : base + unsigned(c.glyphs.size()) - 1);
		const std::string d = dir + "/" + std::to_string(index++);
		::mkdir(d.c_str(), 0700);
		if (FILE *out = std::fopen((d + "/arial.ttf").c_str(), "wb"))
		{
			std::fwrite(bytes.data(), 1, bytes.size(), out);
			std::fclose(out);
		}
		searchIn(d + ":" + lib);
		const auto start = std::chrono::steady_clock::now();
		const HFONT f = font(-16, 0, FW_NORMAL, "Arial");
		const std::vector<uint8_t> drawn = pixels(f, L'Á');
		const wchar_t one[2] = { L'Á', 0 };
		HDC dc = CreateCompatibleDC(nullptr);
		const HGDIOBJ old = SelectObject(dc, f);
		const int advance = extent(dc, one);
		SelectObject(dc, old);
		DeleteDC(dc);
		const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		long ink = 0;
		for (uint8_t v : drawn)
			ink += v;
		const bool asExpected = c.accepted ? ink == 0 && advance == 10 : drawn == refNotdef && advance == 12;
		check(fileOf(f) == "arial.ttf" && asExpected && pixels(f, L'A') == refA && seconds < 10.0,
			c.what + (c.accepted ? ": accepted (drawn empty, its own advance)" : ": refused, drawn as .notdef") + " in " + std::to_string(seconds)
				+ " s, 'A' as before (" + fileOf(f) + ", ink " + std::to_string(ink) + ", advance " + std::to_string(advance) + ")");
		DeleteObject(f);
		::unlink((d + "/arial.ttf").c_str());
	}
	searchIn(lib);
}

/// The table directory (batch 41c, the review of 41b: a glyf entry at offset
/// 0 with an all-zero loca passed the checks, and stb_truetype, taking offset
/// 0 for 'no glyf', parsed the 'CFF ' table unchecked: a SIGSEGV inside
/// CreateFontA): such files are refused, Liberation Sans taken.
void tables()
{
	const std::string dir = s_scratch + "/tables";
	::mkdir(dir.c_str(), 0700);
	const std::string lib = fontDir("lib", {});
	const std::vector<uint8_t> file = readFont("LiberationSans-Regular.ttf");
	if (file.size() < 100000)
	{
		check(false, "the tables' font read");
		return;
	}
	struct Damage
	{
		const char *what;
		std::vector<uint8_t> bytes;
	};
	std::vector<Damage> cases;
	const auto zeroLoca = [](Bytes &b) {
		const size_t loca = b.offset("loca"), length = b.u32(b.entry("loca") + 12);
		std::fill(b.f.begin() + long(loca), b.f.begin() + long(loca + length), uint8_t(0));
	};
	{
		std::vector<uint8_t> f = file;
		Bytes b{ f };
		b.put32(b.entry("glyf") + 8, 0);
		zeroLoca(b);
		std::memcpy(&f[b.entry("post")], "CFF ", 4);	// post's bytes as a CFF table
		cases.push_back({ "glyf at offset 0, loca all zero, a 'CFF ' table (post's bytes)", f });
	}
	{
		std::vector<uint8_t> f = file;
		Bytes b{ f };
		b.put32(b.entry("glyf") + 8, 0);
		zeroLoca(b);
		cases.push_back({ "glyf at offset 0, loca all zero", f });
	}
	{
		std::vector<uint8_t> f = file;
		Bytes b{ f };
		std::memcpy(&f[b.entry("post")], "CFF ", 4);
		cases.push_back({ "a 'CFF ' table besides glyf", f });
	}
	{
		std::vector<uint8_t> f = file;
		Bytes b{ f };
		std::memcpy(&f[b.entry("post")], "CFF2", 4);
		cases.push_back({ "a 'CFF2' table besides glyf", f });
	}
	{
		std::vector<uint8_t> f = file;
		Bytes b{ f };
		b.put32(b.entry("glyf") + 12, 0);
		zeroLoca(b);
		cases.push_back({ "glyf empty (length 0), loca all zero", f });
	}
	{
		std::vector<uint8_t> f = file;
		Bytes b{ f };
		b.put32(b.entry("hhea") + 8, 4);	// inside the table directory
		cases.push_back({ "hhea inside the table directory (offset 4)", f });
	}
	{
		// maxp at offset 0: stb_truetype takes it for none (65535 glyphs),
		// while the header's bytes read as maxp give the table count. A
		// directory of 72 entries (the file's, then empty ones; the tables
		// moved after it) and one long horizontal metric make that count a
		// font the other checks pass ('a' is glyph 68): only the offset's own
		// check refuses it.
		const unsigned n = unsigned(file[4] << 8 | file[5]), total = 72;
		const size_t shift = 16 * size_t(total - n);
		std::vector<uint8_t> f(file.begin(), file.begin() + long(12 + 16 * n));
		f.resize(12 + 16 * size_t(total), 0);
		f.insert(f.end(), file.begin() + long(12 + 16 * n), file.end());
		Bytes b{ f };
		b.put16(4, total);
		for (unsigned i = 0; i < total; ++i)
		{
			const size_t e = 12 + 16 * size_t(i);
			if (i < n)
				b.put32(e + 8, b.u32(e + 8) + uint32_t(shift));
			else
			{
				f[e] = 'z', f[e + 1] = 'z', f[e + 2] = uint8_t('0' + i / 10), f[e + 3] = uint8_t('0' + i % 10);
				b.put32(e + 8, uint32_t(f.size()));
			}
		}
		b.put16(b.offset("hhea") + 34, 1);
		std::vector<uint8_t> ok = f;
		cases.push_back({ "", ok });	// (the same file with maxp where it was: accepted, checked below)
		b.put32(b.entry("maxp") + 8, 0);
		cases.push_back({ "maxp at offset 0 (a 72-table directory, one long metric)", f });
	}
	int index = 0;
	for (const Damage &c : cases)
	{
		const std::string d = dir + "/" + std::to_string(index++);
		::mkdir(d.c_str(), 0700);
		if (FILE *out = std::fopen((d + "/arial.ttf").c_str(), "wb"))
		{
			std::fwrite(c.bytes.data(), 1, c.bytes.size(), out);
			std::fclose(out);
		}
		searchIn(d + ":" + lib);
		const HFONT f = font(-16, 0, FW_NORMAL, "Arial");
		{
			Canvas canvas(f, 40, 20);
			canvas.draw(L"Ab", 2);
		}
		// (An unnamed case is the next one's undamaged form: it must be used,
		// so that the damage alone is what the next one refuses.)
		if (!*c.what)
			check(fileOf(f) == "arial.ttf", "the 72-table directory with one long metric, maxp where it was, is used (" + fileOf(f) + ")");
		else
			check(fileOf(f) == "LiberationSans-Regular.ttf", std::string("a damaged arial.ttf (") + c.what + ") is refused, Liberation Sans taken ("
				+ fileOf(f) + ")");
		DeleteObject(f);
	}
	searchIn(lib);
}

/// Every glyph of every face at sizes from 16 to 140 pixels (batch 41c, the
/// review of 41b: no test compared the tiles with anything but themselves, so
/// tiles shifted by 3 pixels passed) against stb_truetype's own single pass
/// (stbtt_MakeGlyphBitmapSubpixel over the glyph's box, a copy of
/// stb_truetype of this test's): drawn by ExtTextOutW, every pixel of the
/// box and a pixel around it within one coverage level; exactly equal for a
/// glyph at most 64 pixels wide whose box does not start at the baseline row
/// (TrueTypeFont.cpp, Face::rasterize, says why wider ones may differ by one
/// level). Every glyph the character map reaches in the BMP, once; at 41 and
/// 140 pixels also with its upper half clipped away (a part asked for that
/// starts inside the glyph: the same rows).
void reference()
{
	const std::string lib = fontDir("lib", {});
	searchIn(lib);
	struct Face
	{
		const char *label, *face;
		int weight;
	};
	const Face faces[] = { { "Arial", "Arial", FW_NORMAL }, { "Arial bold", "Arial", FW_BOLD }, { "Times New Roman", "Times New Roman", FW_NORMAL },
		{ "Courier New", "Courier New", FW_NORMAL } };
	long glyphsCompared = 0, pixels = 0, offByOne = 0, worse = 0, exactWrong = 0, wide = 0, wideDiffering = 0, partsCompared = 0, partWrong = 0;
	std::string firstWorse, firstExact, firstPart;
	for (const Face &face : faces)
	{
		const HFONT probe = font(-16, 0, face.weight, face.face);
		const char *path = d3d8shim::gdiFontFile(probe);
		const std::string file = path ? path : "";
		DeleteObject(probe);
		FILE *in = file.empty() ? nullptr : std::fopen(file.c_str(), "rb");
		std::vector<uint8_t> data;
		if (in)
		{
			uint8_t buf[65536];
			size_t n;
			while ((n = std::fread(buf, 1, sizeof(buf), in)) > 0)
				data.insert(data.end(), buf, buf + n);
			std::fclose(in);
		}
		stbtt_fontinfo info;
		if (data.empty() || !stbtt_InitFont(&info, data.data(), 0))
		{
			check(false, std::string(face.label) + ": its file read by the test's stb_truetype (" + file + ")");
			continue;
		}
		for (const int px : { 16, 41, 88, 140 })
		{
			const HFONT f = font(-px, 0, face.weight, face.face);
			double sx = 0, sy = 0;
			bool simBold = true;
			if (!d3d8shim::gdiFontScale(f, &sx, &sy, &simBold) || simBold)
			{
				check(false, std::string(face.label) + ": the font's scales (" + std::to_string(px) + " px)");
				DeleteObject(f);
				continue;
			}
			// A bitmap holding any glyph's box (head's) with a margin.
			Bytes b{ data };
			const size_t head = b.offset("head");
			const int xMin = int16_t(b.u16(head + 36)), yMin = int16_t(b.u16(head + 38)), xMax = int16_t(b.u16(head + 40)), yMax = int16_t(b.u16(head + 42));
			const int pad = 3, penX = pad - int(std::floor(xMin * sx)), baseline = pad + int(std::ceil(yMax * sy));
			{
				Canvas c(f, int(std::ceil((xMax - xMin) * sx)) + 2 * pad + 2, int(std::ceil((yMax - yMin) * sy)) + 2 * pad + 2);
				const TEXTMETRICA tm = metricsOf(c.dc);
				std::vector<uint8_t> seen(size_t(info.numGlyphs), 0);
				std::vector<uint8_t> ref;
				for (uint32_t cp = 0x20; cp <= 0xFFFF; ++cp)
				{
					if (cp >= 0xD800 && cp <= 0xDFFF)
						continue;
					const int g = stbtt_FindGlyphIndex(&info, int(cp));
					if (g <= 0 || g >= info.numGlyphs || seen[size_t(g)])
						continue;
					seen[size_t(g)] = 1;
					int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
					stbtt_GetGlyphBitmapBoxSubpixel(&info, g, float(sx), float(sy), 0.0f, 0.0f, &x0, &y0, &x1, &y1);
					if (x1 <= x0 || y1 <= y0)
						continue;
					const int gw = x1 - x0, gh = y1 - y0;
					ref.assign(size_t(gw) * size_t(gh), 0);
					stbtt_MakeGlyphBitmapSubpixel(&info, ref.data(), gw, gh, gw, float(sx), float(sy), 0.0f, 0.0f, g);
					// The box and a pixel around it, cleared, then the glyph drawn.
					const int bx0 = std::max(0, penX + x0 - 1), bx1 = std::min(c.w, penX + x1 + 1);
					const int by0 = std::max(0, baseline + y0 - 1), by1 = std::min(c.h, baseline + y1 + 1);
					for (int y = by0; y < by1; ++y)
						std::memset(c.bits + size_t(y) * size_t(c.stride) + size_t(bx0) * 3, 0, size_t(bx1 - bx0) * 3);
					const wchar_t ch = wchar_t(cp);
					ExtTextOutW(c.dc, penX, baseline - int(tm.tmAscent), 0, nullptr, &ch, 1, nullptr);
					++glyphsCompared;
					const bool exact = gw <= 64 && y0 != 0;
					bool differs = false;
					for (int y = by0; y < by1; ++y)
						for (int x = bx0; x < bx1; ++x)
						{
							const int u = x - penX - x0, v = y - baseline - y0;
							const int expect = u >= 0 && u < gw && v >= 0 && v < gh ? ref[size_t(v) * size_t(gw) + size_t(u)] : 0;
							const int got = c.at(x, y);
							++pixels;
							if (got == expect)
								continue;
							differs = true;
							const std::string where = std::string(face.label) + " " + std::to_string(px) + " px U+" + std::to_string(cp) + " (glyph "
								+ std::to_string(g) + ", " + std::to_string(gw) + " x " + std::to_string(gh) + ") at (" + std::to_string(u) + ", "
								+ std::to_string(v) + "): " + std::to_string(got) + " for " + std::to_string(expect);
							if (std::abs(got - expect) > 1)
							{
								if (!worse++)
									firstWorse = where;
							}
							else
								++offByOne;
							if (exact && !exactWrong++)
								firstExact = where;
						}
					if (gw > 64)
					{
						++wide;
						wideDiffering += differs ? 1 : 0;
					}
					// At 41 and 140 pixels the glyph again with its upper half
					// above the bitmap's top (the part asked for starts at the
					// box's middle row): the same pixels as the single pass's.
					if ((px == 41 || px == 140) && gh >= 4)
					{
						const int skip = gh / 2, rows = std::min(c.h, gh - skip + 1);
						for (int y = 0; y < rows; ++y)
							std::memset(c.bits + size_t(y) * size_t(c.stride) + size_t(bx0) * 3, 0, size_t(bx1 - bx0) * 3);
						ExtTextOutW(c.dc, penX, -skip - y0 - int(tm.tmAscent), 0, nullptr, &ch, 1, nullptr);
						++partsCompared;
						for (int y = 0; y < rows; ++y)
							for (int x = bx0; x < bx1; ++x)
							{
								const int u = x - penX - x0, v = y + skip;
								const int expect = u >= 0 && u < gw && v < gh ? ref[size_t(v) * size_t(gw) + size_t(u)] : 0;
								const int got = c.at(x, y);
								if (got == expect)
									continue;
								const std::string where = std::string(face.label) + " " + std::to_string(px) + " px U+" + std::to_string(cp)
									+ " clipped at its row " + std::to_string(skip) + ", at (" + std::to_string(u) + ", " + std::to_string(v) + "): "
									+ std::to_string(got) + " for " + std::to_string(expect);
								if (std::abs(got - expect) > 1)
								{
									if (!worse++)
										firstWorse = where;
								}
								if (exact && !partWrong++)
									firstPart = where;
							}
					}
				}
			}
			DeleteObject(f);
		}
	}
	std::printf("reference: %ld glyph(s), %ld pixel(s) compared; %ld pixel(s) one coverage level off, %ld more; %ld glyph(s) wider than 64 "
		"pixels, %ld of them not exact\n", glyphsCompared, pixels, offByOne, worse, wide, wideDiffering);
	check(glyphsCompared > 30000 && worse == 0, "every glyph of four faces at 16, 41, 88 and 140 pixels within one coverage level of "
		"stb_truetype's single pass (" + std::to_string(worse) + " pixel(s) more" + (worse ? "; first: " + firstWorse : "") + ")");
	check(exactWrong == 0, "glyphs at most 64 pixels wide (their box not starting at the baseline row) exactly stb_truetype's single pass ("
		+ std::to_string(exactWrong) + " pixel(s) differ" + (exactWrong ? "; first: " + firstExact : "") + ")");
	check(wide > 1000, "glyphs wider than 64 pixels compared (" + std::to_string(wide) + ")");
	check(partsCompared > 15000 && partWrong == 0, "the same glyphs at 41 and 140 pixels with their upper half above the bitmap (" + std::to_string(partsCompared)
		+ "): the part drawn is the single pass's rows (" + std::to_string(partWrong) + " pixel(s) differ" + (partWrong ? "; first: " + firstPart : "") + ")");
	searchIn(lib);
}

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	if (argc < 3)
	{
		std::printf("usage: native_d3d8_shim_truetype_test FONTDIR SCRATCH [SECTION...]\n");
		return 2;
	}
	s_fonts = argv[1];
	s_scratch = argv[2];
	struct stat st;
	if (::stat((s_fonts + "/LiberationSans-Regular.ttf").c_str(), &st) != 0)
	{
		std::printf("FAIL no LiberationSans-Regular.ttf in %s\n", s_fonts.c_str());
		return 1;
	}
	// The numbers below are Liberation 2.x's (Tests/Native/tools/ttf_metrics.py
	// printed them from 2.1.5): head's fontRevision 2.0 or later. Liberation
	// 1.x (Debian's fonts-liberation, which some systems install where
	// configure looks too) is skipped with this message, not failed.
	{
		FILE *in = std::fopen((s_fonts + "/LiberationSans-Regular.ttf").c_str(), "rb");
		uint8_t head[12 + 16 * 64] = {};
		const size_t got = in ? std::fread(head, 1, sizeof(head), in) : 0;
		uint32_t revision = 0;
		const unsigned tables = got >= 12 ? unsigned(head[4] << 8 | head[5]) : 0;
		for (unsigned i = 0; i < tables && 12 + 16 * (i + 1) <= got; ++i)
			if (std::memcmp(head + 12 + 16 * i, "head", 4) == 0 && in)
			{
				const uint8_t *e = head + 12 + 16 * i;
				uint8_t rev[4] = {};
				if (std::fseek(in, long(uint32_t(e[8]) << 24 | uint32_t(e[9]) << 16 | uint32_t(e[10]) << 8 | e[11]) + 4, SEEK_SET) == 0
					&& std::fread(rev, 1, 4, in) == 4)
					revision = uint32_t(rev[0]) << 24 | uint32_t(rev[1]) << 16 | uint32_t(rev[2]) << 8 | rev[3];
			}
		if (in)
			std::fclose(in);
		if (revision < 0x00020000u)
		{
			std::printf("SKIP %s/LiberationSans-Regular.ttf is not Liberation 2.x (head fontRevision %u.%03u): this test's numbers are "
				"Liberation 2.1.5's (tools/ttf_metrics.py); point RTS_NATIVE_TEST_FONT_DIR at a Liberation 2 directory "
				"(fonts-liberation2, ttf-liberation)\n", s_fonts.c_str(), unsigned(revision >> 16), unsigned((revision & 0xFFFF) * 1000 / 65536));
			return 77;
		}
	}
	const uint32_t objectsBefore = d3d8shim::gdiObjectCount();
	// SECTION...: only those (by hand; ctest runs all). The font directory
	// "lib" every section searches is made by faces().
	const auto wanted = [&](const char *name) {
		if (argc == 3)
			return true;
		for (int i = 3; i < argc; ++i)
			if (std::strcmp(argv[i], name) == 0)
				return true;
		return false;
	};
	faces();
	const struct
	{
		const char *name;
		void (*run)();
	} sections[] = { { "damaged", damaged }, { "composites", composites }, { "tables", tables }, { "fuzz", fuzz }, { "transient", transient },
		{ "metrics", metrics }, { "glyphs", glyphs }, { "windows", windows }, { "reference", reference }, { "limits", limits }, { "threads", threads } };
	for (const auto &section : sections)
		if (wanted(section.name))
			section.run();
	check(d3d8shim::gdiObjectCount() == objectsBefore, "every GDI object made is gone");
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
