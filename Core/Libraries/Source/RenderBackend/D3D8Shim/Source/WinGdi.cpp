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

// The GDI calls of D3D8Shim/WinGdi.h natively: what FontCharsClass
// (render2dsentence.cpp) does to rasterize glyphs (a memory DC, a font, a
// top-down 24-bit DIB section, ExtTextOutW / GetTextExtentPoint32W /
// GetTextMetrics) and the gamma code's SetDeviceGammaRamp on the desktop's
// DC. Text is drawn with the built-in bitmap font (BitmapFont.h) laid out
// with Arial's metrics (batch 39; before, every character advanced by six
// whole-pixel-scaled columns, wider than Arial's text and, for the engine's
// narrow "Generals" fonts, touching): the em from the height asked for
// (negative: the em; positive: the cell, ascent plus descent), GDI's
// ascent, descent and internal leading from Arial's Windows metrics, each
// character's advance Arial's (Helvetica's widths, regular or bold), the
// horizontal em from the average width asked for. A glyph's set pixels are
// area-sampled into its advance (each column 82 % of a fifth of it, at
// least a pixel, the ink centred; the cap height Arial's, the descender
// rows within the descent): grey coverage at the edges, as GDI's ANTIALIASED_QUALITY gives
// (FontCharsClass keeps the coverage as the glyph's alpha); bold widens each
// pixel to the right (GDI's simulated bold). Deterministic: no font file, no
// platform font engine. Windows' rules where the documentation states them: invalid
// handles fail, an object selected into a DC is not deleted, SelectObject
// returns the object of the same kind it replaces, OPAQUE background mode
// fills the text's cell box, ETO_OPAQUE the rectangle, ETO_CLIPPED clips to
// it; everything is clipped to the selected bitmap.
//
// Batch 39b (the review of 39): the fixed-pitch faces the engine names
// (Courier for InGameUI's military captions and GraphDraw's text, FixedSys
// for W3DDisplay's debug and benchmark text; Courier New, Lucida Console,
// Consolas, Terminal) advance every
// character by 600 thousandths of the em (Courier New's 1229 of 2048) and
// report a fixed pitch, FF_MODERN; extents are summed in 64 bits
// (GetTextExtentPoint32W fails for one a LONG cannot hold, ExtTextOutW draws
// nothing out of the int range); a character is the unsigned value of its
// wchar_t (signed natively: a negative one is above U+FFFF, the box, as the
// native shadow of render2dsentence.cpp draws it U+FFFD).
//
// Batch 41: TrueType. CreateFontA maps the face to a font file
// (TrueTypeFont.h: Windows' own Arial, Times New Roman and Courier New where
// they are installed, else the metric-compatible Liberation fonts, found at
// run time) and takes every metric from it as GDI does: the scales from
// the height (negative: the em; positive: usWinAscent + usWinDescent) and
// the width (the average character width; Arial's xAvgCharWidth for its
// substitutes), the cell from the Windows metrics, each advance the file's
// hmtx advance scaled and rounded to the nearest pixel (no kerning: GDI's
// ExtTextOut does not kern), tmExternalLeading from hhea's line gap; bold
// takes the bold file (simulated, a pixel wider, without one); a character
// the font lacks is its .notdef box. Glyphs are stb_truetype's coverage,
// unhinted and antialiased (FontCharsClass asks for ANTIALIASED_QUALITY and
// keeps the coverage as the glyph's alpha). Without a file (or with
// RTS_NATIVE_FONT=bitmap) the bitmap font and Arial's metrics above.

#include "D3D8Shim/Window.h"

#include "BitmapFont.h"
#include "TrueTypeFont.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <mutex>
#include <new>
#include <set>
#include <string>
#include <strings.h>
#include <vector>

bool d3d8shimIsDcWindow(HWND window);	// WinUser.cpp

namespace font = d3d8shim::font;
namespace ttf = d3d8shim::ttf;

namespace
{

enum class Kind { Font, Bitmap, Dc };

/// The character a wchar_t holds, as GDI's 16-bit WCHAR would never be
/// negative: unsigned (natively wchar_t is a signed 32-bit type).
uint32_t codePoint(wchar_t c)
{
	return uint32_t(static_cast<std::make_unsigned<wchar_t>::type>(c));
}

/// Courier New's advance (1229 of its 2048 units), in thousandths of the em,
/// for every character of a fixed-pitch face; its xAvgCharWidth in 2048ths.
constexpr int FIXED_ADVANCE = 600;
constexpr int FIXED_AVERAGE_UNITS = 1229;

/// Whether FACE is one of the fixed-pitch faces (case as GDI: ignored; no
/// allocation: a GDI call lets no exception out).
bool fixedPitchFace(const char *face)
{
	return face && (strncasecmp(face, "courier", 7) == 0 || strcasecmp(face, "fixedsys") == 0 || strcasecmp(face, "lucida console") == 0
		|| strcasecmp(face, "consolas") == 0 || strcasecmp(face, "terminal") == 0);
}

struct Object
{
	explicit Object(Kind k) : kind(k) {}
	virtual ~Object() = default;
	Kind kind;
};

struct Font : Object
{
	Font() : Object(Kind::Font) {}
	int em = 16;				///< the em in pixels (the character height)
	double hem = 16.0;			///< the horizontal em: em, or from the average width asked for
	int bold = 0;				///< 1: bold metrics and the simulated bold
	bool fixedPitch = false;	///< Courier, FixedSys, ...: FIXED_ADVANCE for every character
	LONG weight = FW_NORMAL;
	BYTE italic = 0, charSet = DEFAULT_CHARSET;
	std::string face;
	/// The TrueType face (batch 41; null: the bitmap font) and its scales,
	/// pixels per font unit; simBold: bold asked for, only a regular file.
	const ttf::Face *tt = nullptr;
	double sx = 0.0, sy = 0.0;
	bool simBold = false;

	/// GDI's cell: the ascent and descent of the em (the Windows metrics:
	/// usWinAscent and usWinDescent), rounded as a whole and the descent apart.
	LONG height() const
	{
		if (tt)
			return LONG(std::lround(double(tt->winAscent + tt->winDescent) * sy));
		return LONG(std::lround(double(em) * (font::ASCENT_UNITS + font::DESCENT_UNITS) / font::EM_UNITS));
	}
	LONG descent() const
	{
		if (tt)
			return LONG(std::lround(double(tt->winDescent) * sy));
		return LONG(std::lround(double(em) * font::DESCENT_UNITS / font::EM_UNITS));
	}
	LONG ascent() const { return height() - descent(); }
	int advanceUnits(uint32_t ch) const { return fixedPitch ? FIXED_ADVANCE : font::advanceUnits(ch, bold != 0); }
	/// A character's advance: TrueType's hmtx advance scaled and rounded to
	/// the nearest pixel (GDI's advances are whole pixels; without hinting
	/// the nearest one is what Windows' hinted Arial gives at the engine's
	/// sizes, within a pixel), one more for a simulated bold.
	LONG advance(uint32_t ch) const
	{
		if (tt)
			return LONG(std::lround(double(tt->advanceUnits(tt->glyph(ch))) * sx)) + (simBold ? 1 : 0);
		return std::max<LONG>(1, LONG(std::lround(advanceUnits(ch) * hem / 1000.0)));
	}
	LONG averageWidth() const
	{
		if (tt)
			return LONG(std::lround(double(tt->averageUnits) * sx));
		if (fixedPitch)
			return advance(' ');
		return LONG(std::lround(hem * (bold ? font::AVERAGE_BOLD_UNITS : font::AVERAGE_UNITS) / font::EM_UNITS));
	}
	LONG maxWidth() const
	{
		if (tt)
			return std::max<LONG>(1, LONG(std::lround(double(tt->advanceWidthMax) * sx)) + (simBold ? 1 : 0));
		if (fixedPitch)
			return advance(' ');
		return std::max<LONG>(1, LONG(std::lround(font::maxAdvanceUnits(bold != 0) * hem / 1000.0)));
	}
	/// GDI's tmExternalLeading: the line gap hhea adds beyond the Windows
	/// metrics (the OS/2 specification's usWinAscent notes); 0 for the bitmap.
	LONG externalLeading() const
	{
		if (!tt)
			return 0;
		const int gap = tt->hheaLineGap - ((tt->winAscent + tt->winDescent) - (tt->hheaAscent - tt->hheaDescent));
		return std::max<LONG>(0, LONG(std::lround(double(gap) * sy)));
	}
};

struct Bitmap : Object
{
	Bitmap() : Object(Kind::Bitmap) {}
	int width = 1, height = 1, bitCount = 1;
	bool topDown = false;
	std::vector<uint8_t> bits;	///< empty for the stock 1 x 1 bitmap

	size_t stride() const { return ((size_t(width) * size_t(bitCount) / 8) + 3) & ~size_t(3); }
};

struct Dc : Object
{
	Dc() : Object(Kind::Dc) {}
	bool windowDc = false;	///< GetDC's (ReleaseDC), else CreateCompatibleDC's (DeleteDC)
	HWND window = nullptr;
	Font *font = nullptr;
	Bitmap *bitmap = nullptr;	///< memory DCs only
	COLORREF textColor = RGB(0, 0, 0), bkColor = RGB(255, 255, 255);
	int bkMode = OPAQUE;
};

std::mutex g_gdiMutex;
std::set<Object *> g_objects;	// live objects made here (not the stock ones)

// The stock objects a new DC starts with (never deleted: DeleteObject of one
// succeeds and does nothing, as Windows').
Font &stockFont()
{
	static Font f;
	return f;
}
Bitmap &stockBitmap()
{
	static Bitmap b;
	return b;
}
bool isStock(const Object *o) { return o == &stockFont() || o == &stockBitmap(); }

uint16_t g_gamma[3][256];
uint32_t g_gammaSets = 0;
bool g_gammaInit = false;

void initGamma()
{
	if (g_gammaInit)
		return;
	for (int c = 0; c < 3; ++c)
		for (int i = 0; i < 256; ++i)
			g_gamma[c][i] = uint16_t(i * 257);
	g_gammaInit = true;
}

template <typename T> T *find(void *handle, Kind kind)
{
	Object *o = static_cast<Object *>(handle);
	if (!o)
		return nullptr;
	if (isStock(o))
		return o->kind == kind ? static_cast<T *>(o) : nullptr;
	if (g_objects.count(o) == 0 || o->kind != kind)
		return nullptr;
	return static_cast<T *>(o);
}

Object *findAny(void *handle)
{
	Object *o = static_cast<Object *>(handle);
	if (!o)
		return nullptr;
	if (isStock(o) || g_objects.count(o) == 1)
		return o;
	return nullptr;
}

/// Registers O, a new object, or destroys it and answers null when the set
/// cannot grow: no exception leaves a GDI call (batch 34b's rule for the
/// shim's API), and a failed creation leaves no object behind.
template <typename T> T *add(T *o)
{
	try
	{
		g_objects.insert(o);
	}
	catch (const std::bad_alloc &)
	{
		delete o;
		return nullptr;
	}
	return o;
}

bool selectedAnywhere(const Object *o)
{
	for (Object *x : g_objects)
		if (x->kind == Kind::Dc)
		{
			const Dc *dc = static_cast<const Dc *>(x);
			if (dc->font == o || dc->bitmap == o)
				return true;
		}
	return false;
}

uint8_t mix(uint8_t from, uint8_t to, double coverage)
{
	return uint8_t(std::lround(from + (to - from) * coverage));
}

/// COLOR over (X, Y) of B with COVERAGE (0-1) of it, clipped to B and to
/// CLIP when given (1: COLOR written).
void blend(Bitmap &b, int x, int y, COLORREF color, double coverage, const RECT *clip)
{
	if (b.bits.empty() || x < 0 || y < 0 || x >= b.width || y >= b.height)
		return;
	if (clip && (x < clip->left || x >= clip->right || y < clip->top || y >= clip->bottom))
		return;
	const int row = b.topDown ? y : b.height - 1 - y;
	uint8_t *p = b.bits.data() + size_t(row) * b.stride() + size_t(x) * size_t(b.bitCount / 8);
	p[0] = mix(p[0], uint8_t(color >> 16), coverage);	// blue
	p[1] = mix(p[1], uint8_t(color >> 8), coverage);	// green
	p[2] = mix(p[2], uint8_t(color), coverage);			// red
	if (b.bitCount == 32)
		p[3] = 0;
}

/// Writes COLOR at (X, Y) of B (clipped as blend).
void plot(Bitmap &b, int x, int y, COLORREF color, const RECT *clip)
{
	blend(b, x, y, color, 1.0, clip);
}

void fill(Bitmap &b, const RECT &r, COLORREF color, const RECT *clip)
{
	const int left = std::max<int>(r.left, 0), top = std::max<int>(r.top, 0);
	const int right = std::min<int>(r.right, b.width), bottom = std::min<int>(r.bottom, b.height);
	for (int y = top; y < bottom; ++y)
		for (int x = left; x < right; ++x)
			plot(b, x, y, color, clip);
}

/// CH's glyph in its advance from (X, Y), the top of the cell: each set
/// pixel of the 5 x 9 glyph is a rectangle (the ink's columns spread over
/// 82 % of the advance, centred; seven rows over Arial's cap height above the
/// baseline, two below), and each target pixel takes the area of them it
/// covers (at most whole). False when its coverage could not be allocated.
bool drawGlyph(Bitmap &b, const Font &f, uint32_t ch, int x, int y, COLORREF color, const RECT *clip)
{
	int first = 0, last = 0;
	if (!font::inkColumns(ch, first, last))
		return true;
	const uint8_t *g = font::glyph(ch);
	const double advance = double(f.advance(ch));
	const int columns = last - first + 1;
	// A column 82 % of a fifth of the advance (at least a pixel), the ink
	// centred on a whole pixel; seven rows over the cap height, the two
	// descender rows within the descent.
	double columnWidth = std::max(1.0, advance * 0.82 / font::GLYPH_WIDTH);
	const double ink = std::min(advance, columnWidth * columns);
	columnWidth = ink / columns;
	const double left = x + std::floor((advance - ink) / 2.0 + 0.5);
	const double rowHeight = double(f.em) * font::CAP_UNITS / font::EM_UNITS / (font::ASCENT_ROWS);
	const double descentRow = std::min(rowHeight, double(f.descent()) / (font::GLYPH_ROWS - font::ASCENT_ROWS));
	const double baseline = double(y + f.ascent());
	const double boldWidth = f.bold ? std::max(1.0, f.em / 16.0) : 0.0;
	// The coverage of the box the glyph can touch.
	const int x0 = int(std::floor(left)), y0 = int(std::floor(baseline - font::ASCENT_ROWS * rowHeight));
	const int x1 = int(std::ceil(left + ink + boldWidth)), y1 = int(std::ceil(baseline + (font::GLYPH_ROWS - font::ASCENT_ROWS) * descentRow));
	const int w = std::max(0, x1 - x0), h = std::max(0, y1 - y0);
	std::vector<double> coverage;
	try
	{
		coverage.assign(size_t(w) * size_t(h), 0.0);
	}
	catch (const std::bad_alloc &)
	{
		return false;
	}
	for (int row = 0; row < font::GLYPH_ROWS; ++row)
		for (int col = first; col <= last; ++col)
		{
			if (!(g[row] & (0x10 >> col)))
				continue;
			const double cx0 = left + (col - first) * columnWidth, cx1 = cx0 + columnWidth + boldWidth;
			const double cy0 = row < font::ASCENT_ROWS ? baseline - (font::ASCENT_ROWS - row) * rowHeight
				: baseline + (row - font::ASCENT_ROWS) * descentRow;
			const double cy1 = cy0 + (row < font::ASCENT_ROWS ? rowHeight : descentRow);
			for (int py = int(std::floor(cy0)); py < int(std::ceil(cy1)); ++py)
				for (int px = int(std::floor(cx0)); px < int(std::ceil(cx1)); ++px)
				{
					const double ox = std::min(cx1, px + 1.0) - std::max(cx0, double(px));
					const double oy = std::min(cy1, py + 1.0) - std::max(cy0, double(py));
					if (ox > 0 && oy > 0 && px >= x0 && px < x1 && py >= y0 && py < y1)
						coverage[size_t(py - y0) * size_t(w) + size_t(px - x0)] += ox * oy;
				}
		}
	for (int py = 0; py < h; ++py)
		for (int px = 0; px < w; ++px)
		{
			const double c = std::min(1.0, coverage[size_t(py) * size_t(w) + size_t(px)]);
			if (c > 0.0)
				blend(b, x0 + px, y0 + py, color, c, clip);
		}
	return true;
}

/// CH's TrueType glyph with its pen at X and the cell's top at Y: the
/// coverage stb_truetype computes (unhinted, antialiased: grey edges, as
/// ANTIALIASED_QUALITY gives) blended in, the part inside B and CLIP only;
/// a simulated bold draws it again a pixel to the right (the larger
/// coverage of the two). False when its coverage could not be allocated,
/// here or in stb_truetype (batch 41b: then ExtTextOutW answers FALSE, not
/// TRUE with the glyph left blank).
bool drawTrueTypeGlyph(Bitmap &b, const Font &f, uint32_t ch, int x, int y, COLORREF color, const RECT *clip)
{
	const int g = f.tt->glyph(ch);
	int gx0 = 0, gy0 = 0, gx1 = 0, gy1 = 0;
	if (!f.tt->box(g, f.sx, f.sy, gx0, gy0, gx1, gy1))
		return true;
	const int64_t baseline = int64_t(y) + f.ascent();
	const int extra = f.simBold ? 1 : 0;
	// The glyph's box in the bitmap, cut to it and to CLIP.
	int64_t left = int64_t(x) + gx0, top = baseline + gy0, right = int64_t(x) + gx1 + extra, bottom = baseline + gy1;
	left = std::max<int64_t>(left, 0);
	top = std::max<int64_t>(top, 0);
	right = std::min<int64_t>(right, b.width);
	bottom = std::min<int64_t>(bottom, b.height);
	if (clip)
	{
		left = std::max<int64_t>(left, clip->left);
		top = std::max<int64_t>(top, clip->top);
		right = std::min<int64_t>(right, clip->right);
		bottom = std::min<int64_t>(bottom, clip->bottom);
	}
	if (left >= right || top >= bottom)
		return true;
	const int w = int(right - left), h = int(bottom - top);
	// The window in the glyph's own coordinates (the pen at 0, the baseline
	// at 0); a simulated bold's a column wider to the left (the glyph a
	// pixel to the right: column px takes the larger of px and px - 1).
	const int wx = int(left - x), wy = int(top - baseline), cw = w + extra;
	std::vector<uint8_t> coverage;
	try
	{
		coverage.assign(size_t(cw) * size_t(h), 0);
	}
	catch (const std::bad_alloc &)
	{
		return false;
	}
	if (!f.tt->rasterize(g, f.sx, f.sy, wx - extra, wy, cw, h, coverage.data()))
		return false;
	for (int py = 0; py < h; ++py)
		for (int px = 0; px < w; ++px)
		{
			const uint8_t *row = coverage.data() + size_t(py) * size_t(cw);
			const uint8_t c = extra ? std::max(row[px + 1], row[px]) : row[px];
			if (c)
				blend(b, int(left) + px, int(top) + py, color, c / 255.0, clip);
		}
	return true;
}

} // namespace

namespace d3d8shim
{

void deviceGammaRamp(uint16_t out[3][256], uint32_t *setCount)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	initGamma();
	std::memcpy(out, g_gamma, sizeof(g_gamma));
	if (setCount)
		*setCount = g_gammaSets;
}

bool glyphPixel(uint32_t ch, int col, int row)
{
	return col >= 0 && col < font::GLYPH_WIDTH && row >= 0 && row < font::GLYPH_ROWS && (font::glyph(ch)[row] & (0x10 >> col)) != 0;
}

uint32_t gdiObjectCount()
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	return uint32_t(g_objects.size());
}

const char *gdiFontFile(void *font)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	const Font *f = find<Font>(font, Kind::Font);
	return f && f->tt ? f->tt->path : nullptr;
}

bool gdiFontScale(void *font, double *sx, double *sy, bool *simBold)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	const Font *f = find<Font>(font, Kind::Font);
	if (!f || !f->tt)
		return false;
	*sx = f->sx;
	*sy = f->sy;
	*simBold = f->simBold;
	return true;
}

void gdiFontSearchReset()
{
	ttf::resetSearch();
}

} // namespace d3d8shim

HFONT CreateFontA(int height, int width, int, int, int weight, DWORD italic, DWORD, DWORD, DWORD charSet, DWORD, DWORD, DWORD,
	DWORD, LPCSTR faceName)
{
	Font *f = new (std::nothrow) Font;
	if (!f)
		return nullptr;
	// Negative: the character (em) height; positive: the cell height (the
	// em's ascent and descent); 0: the default (16 pixels, 12 points). A
	// width is the average character width (tmAveCharWidth): the horizontal
	// em from it.
	f->weight = weight > 0 ? weight : FW_NORMAL;
	f->bold = f->weight >= FW_SEMIBOLD ? 1 : 0;
	const long em = height < 0 ? -long(height)
		: height > 0 ? std::lround(double(height) * font::EM_UNITS / (font::ASCENT_UNITS + font::DESCENT_UNITS)) : 16;
	f->em = int(std::min(2048L, std::max(1L, em)));
	f->fixedPitch = fixedPitchFace(faceName);
	const int averageUnits = f->fixedPitch ? FIXED_AVERAGE_UNITS : f->bold ? font::AVERAGE_BOLD_UNITS : font::AVERAGE_UNITS;
	f->hem = width > 0 ? double(width) * font::EM_UNITS / averageUnits : double(f->em);
	f->hem = std::min(4096.0, std::max(1.0, f->hem));
	// The TrueType face (batch 41): the scales from its own metrics, as GDI
	// takes them (a negative height the em, a positive one the Windows
	// ascent plus descent, a width the average character width); the
	// bitmap font when no file was found.
	if (const ttf::Face *tt = ttf::find(ttf::familyOf(faceName), f->bold != 0))
	{
		f->tt = tt;
		f->simBold = f->bold && !tt->boldFile;
		const double units = double(tt->unitsPerEm);
		f->sy = height > 0 ? double(height) / double(tt->winAscent + tt->winDescent) : double(height < 0 ? -long(height) : 16) / units;
		f->sy = std::min(2048.0 / units, std::max(1.0 / units, f->sy));
		f->em = int(std::lround(f->sy * units));
		f->sx = width > 0 ? double(width) / double(tt->averageUnits) : f->sy;
		f->sx = std::min(4096.0 / units, std::max(1.0 / units, f->sx));
		f->hem = f->sx * units;
		f->fixedPitch = tt->fixedPitch;
	}
	f->italic = italic ? 1 : 0;
	f->charSet = BYTE(charSet);
	try
	{
		f->face = faceName ? faceName : "";
	}
	catch (const std::bad_alloc &)
	{
		delete f;
		return nullptr;
	}
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	return reinterpret_cast<HFONT>(add(f));
}

HDC CreateCompatibleDC(HDC dc)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	if (dc && !find<Dc>(dc, Kind::Dc))
		return nullptr;
	Dc *d = new (std::nothrow) Dc;
	if (!d)
		return nullptr;
	d->font = &stockFont();
	d->bitmap = &stockBitmap();
	return reinterpret_cast<HDC>(add(d));
}

HDC GetDC(HWND window)
{
	if (!d3d8shimIsDcWindow(window))
		return nullptr;
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	Dc *d = new (std::nothrow) Dc;
	if (!d)
		return nullptr;
	d->windowDc = true;
	d->window = window;
	d->font = &stockFont();
	return reinterpret_cast<HDC>(add(d));
}

int ReleaseDC(HWND window, HDC dc)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	Dc *d = find<Dc>(dc, Kind::Dc);
	if (!d || !d->windowDc || d->window != window)
		return 0;
	g_objects.erase(d);
	delete d;
	return 1;
}

BOOL DeleteDC(HDC dc)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	Dc *d = find<Dc>(dc, Kind::Dc);
	if (!d || d->windowDc)
		return FALSE;
	g_objects.erase(d);
	delete d;
	return TRUE;
}

HGDIOBJ SelectObject(HDC dc, void *object)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	Dc *d = find<Dc>(dc, Kind::Dc);
	Object *o = findAny(object);
	if (!d || !o)
		return nullptr;
	switch (o->kind)
	{
	case Kind::Font:
	{
		Font *old = d->font;
		d->font = static_cast<Font *>(o);
		return reinterpret_cast<HGDIOBJ>(old);
	}
	case Kind::Bitmap:
	{
		// Bitmaps go into memory DCs only.
		if (d->windowDc)
			return nullptr;
		Bitmap *old = d->bitmap;
		d->bitmap = static_cast<Bitmap *>(o);
		return reinterpret_cast<HGDIOBJ>(old);
	}
	default:
		return nullptr;
	}
}

BOOL DeleteObject(void *object)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	Object *o = findAny(object);
	if (!o || o->kind == Kind::Dc)
		return FALSE;
	if (isStock(o))
		return TRUE;
	if (selectedAnywhere(o))
		return FALSE;
	g_objects.erase(o);
	delete o;
	return TRUE;
}

BOOL GetTextMetricsA(HDC dc, LPTEXTMETRICA tm)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	const Dc *d = find<Dc>(dc, Kind::Dc);
	if (!d || !tm)
		return FALSE;
	const Font &f = *d->font;
	std::memset(tm, 0, sizeof(*tm));
	tm->tmHeight = f.height();
	tm->tmAscent = f.ascent();
	tm->tmDescent = f.descent();
	tm->tmInternalLeading = std::max<LONG>(0, f.height() - f.em);
	tm->tmExternalLeading = f.externalLeading();
	tm->tmAveCharWidth = f.averageWidth();
	tm->tmMaxCharWidth = f.maxWidth();
	tm->tmWeight = f.weight;
	tm->tmOverhang = 0;
	tm->tmDigitizedAspectX = 96;
	tm->tmDigitizedAspectY = 96;
	tm->tmFirstChar = 0x20;
	tm->tmLastChar = 0x7e;
	tm->tmDefaultChar = 0x7f;	// the box
	tm->tmBreakChar = 0x20;
	tm->tmItalic = f.italic;
	// Variable pitch (TMPF_FIXED_PITCH set: GDI's inverted sense), FF_SWISS;
	// a fixed-pitch face: the bit clear, FF_MODERN.
	tm->tmPitchAndFamily = f.fixedPitch ? 0x30 : 0x01 | 0x20;
	// TrueType: TMPF_VECTOR | TMPF_TRUETYPE, the family's bits (FF_ROMAN for
	// the serif faces).
	if (f.tt)
		tm->tmPitchAndFamily = BYTE((f.fixedPitch ? 0x30 : f.tt->family == ttf::Family::Serif ? 0x11 : 0x21) | 0x02 | 0x04);
	tm->tmCharSet = f.charSet;
	return TRUE;
}

HBITMAP CreateDIBSection(HDC dc, CONST BITMAPINFO *info, UINT usage, void **bits, HANDLE section, DWORD)
{
	if (bits)
		*bits = nullptr;
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	if (dc && !find<Dc>(dc, Kind::Dc))
		return nullptr;
	if (!info || usage != DIB_RGB_COLORS || section != nullptr)
		return nullptr;
	const BITMAPINFOHEADER &h = info->bmiHeader;
	if (h.biSize < sizeof(BITMAPINFOHEADER) || h.biPlanes != 1 || (h.biBitCount != 24 && h.biBitCount != 32)
		|| h.biCompression != BI_RGB || h.biWidth <= 0 || h.biHeight == 0 || h.biHeight == INT32_MIN)
		return nullptr;
	const int64_t height = h.biHeight < 0 ? -int64_t(h.biHeight) : int64_t(h.biHeight);
	const int64_t stride = ((int64_t(h.biWidth) * h.biBitCount / 8) + 3) & ~int64_t(3);
	// 256 MiB at most: a DIB this code is asked for is a glyph's scratch.
	if (stride * height > (int64_t(1) << 28))
		return nullptr;
	Bitmap *b = new (std::nothrow) Bitmap;
	if (!b)
		return nullptr;
	b->width = h.biWidth;
	b->height = int(height);
	b->bitCount = h.biBitCount;
	b->topDown = h.biHeight < 0;
	try
	{
		b->bits.assign(size_t(stride * height), 0);
	}
	catch (const std::bad_alloc &)
	{
		delete b;
		return nullptr;
	}
	uint8_t *data = b->bits.data();
	if (!add(b))
		return nullptr;
	if (bits)
		*bits = data;
	return reinterpret_cast<HBITMAP>(b);
}

COLORREF SetBkColor(HDC dc, COLORREF color)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	Dc *d = find<Dc>(dc, Kind::Dc);
	if (!d)
		return 0xFFFFFFFF;	// CLR_INVALID
	const COLORREF old = d->bkColor;
	d->bkColor = color & 0x00FFFFFF;
	return old;
}

COLORREF SetTextColor(HDC dc, COLORREF color)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	Dc *d = find<Dc>(dc, Kind::Dc);
	if (!d)
		return 0xFFFFFFFF;	// CLR_INVALID
	const COLORREF old = d->textColor;
	d->textColor = color & 0x00FFFFFF;
	return old;
}

int SetBkMode(HDC dc, int mode)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	Dc *d = find<Dc>(dc, Kind::Dc);
	if (!d || (mode != TRANSPARENT && mode != OPAQUE))
		return 0;
	const int old = d->bkMode;
	d->bkMode = mode;
	return old;
}

BOOL ExtTextOutW(HDC dc, int x, int y, UINT options, CONST RECT *rect, const wchar_t *string, UINT count, CONST INT *dx)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	Dc *d = find<Dc>(dc, Kind::Dc);
	if (!d || (count > 0 && !string))
		return FALSE;
	if (!d->bitmap || d->bitmap->bits.empty())
		return TRUE;	// a window DC or the stock bitmap: nothing to draw into
	Bitmap &b = *d->bitmap;
	const Font &f = *d->font;
	const RECT *clip = (options & ETO_CLIPPED) && rect ? rect : nullptr;
	if ((options & ETO_OPAQUE) && rect)
		fill(b, *rect, d->bkColor, nullptr);
	// In 64 bits: a long string (or large dx values) can pass the int range;
	// nothing beyond the bitmap is drawn, and nothing out of the int range
	// is computed.
	const auto clampInt = [](int64_t v) { return int(std::max<int64_t>(INT_MIN, std::min<int64_t>(INT_MAX, v))); };
	int64_t width = 0;
	for (UINT i = 0; i < count; ++i)
		width += dx ? int64_t(dx[i]) : int64_t(f.advance(codePoint(string[i])));
	if (d->bkMode == OPAQUE && count > 0)
	{
		const RECT box = { x, y, clampInt(int64_t(x) + width), clampInt(int64_t(y) + f.height()) };
		fill(b, box, d->bkColor, clip);
	}
	int64_t pen = x;
	// A glyph reaches at most its advance and a bold pixel past its pen.
	const int64_t reach = int64_t(f.maxWidth()) + f.em;
	for (UINT i = 0; i < count; ++i)
	{
		const uint32_t ch = codePoint(string[i]);
		if (pen > -reach && pen < int64_t(b.width) + reach
			&& !(f.tt ? drawTrueTypeGlyph(b, f, ch, int(pen), y, d->textColor, clip) : drawGlyph(b, f, ch, int(pen), y, d->textColor, clip)))
			return FALSE;
		pen += dx ? int64_t(dx[i]) : int64_t(f.advance(ch));
	}
	return TRUE;
}

BOOL GetTextExtentPoint32W(HDC dc, const wchar_t *string, int count, LPSIZE size)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	const Dc *d = find<Dc>(dc, Kind::Dc);
	if (!d || !size || count < 0 || (count > 0 && !string))
		return FALSE;
	// In 64 bits; an extent a LONG cannot hold fails the call.
	int64_t width = 0;
	for (int i = 0; i < count; ++i)
		width += d->font->advance(codePoint(string[i]));
	if (width > INT32_MAX)
		return FALSE;
	size->cx = LONG(width);
	size->cy = d->font->height();
	return TRUE;
}

int GetDeviceCaps(HDC dc, int index)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	if (!find<Dc>(dc, Kind::Dc))
		return 0;
	return index == LOGPIXELSX || index == LOGPIXELSY ? 96 : 0;
}

BOOL SetDeviceGammaRamp(HDC dc, void *ramp)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	const Dc *d = find<Dc>(dc, Kind::Dc);
	if (!d || !d->windowDc || !ramp)
		return FALSE;
	initGamma();
	std::memcpy(g_gamma, ramp, sizeof(g_gamma));
	++g_gammaSets;
	return TRUE;
}

BOOL GetDeviceGammaRamp(HDC dc, void *ramp)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	const Dc *d = find<Dc>(dc, Kind::Dc);
	if (!d || !d->windowDc || !ramp)
		return FALSE;
	initGamma();
	std::memcpy(ramp, g_gamma, sizeof(g_gamma));
	return TRUE;
}
