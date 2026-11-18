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
// DC. Text is drawn with the built-in bitmap font (BitmapFont.h): a glyph's
// 5 x 9 cell scaled by whole pixels (vertically from the height asked for,
// horizontally from the width asked for or the same), one row of internal
// leading above it, binary coverage, one more column for bold weights
// (GDI's simulated bold). Deterministic: no font file, no platform font
// engine. Windows' rules where the documentation states them: invalid
// handles fail, an object selected into a DC is not deleted, SelectObject
// returns the object of the same kind it replaces, OPAQUE background mode
// fills the text's cell box, ETO_OPAQUE the rectangle, ETO_CLIPPED clips to
// it; everything is clipped to the selected bitmap.

#include "D3D8Shim/Window.h"

#include "BitmapFont.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <new>
#include <set>
#include <string>
#include <vector>

bool d3d8shimIsDcWindow(HWND window);	// WinUser.cpp

namespace
{

enum class Kind { Font, Bitmap, Dc };

struct Object
{
	explicit Object(Kind k) : kind(k) {}
	virtual ~Object() = default;
	Kind kind;
};

struct Font : Object
{
	Font() : Object(Kind::Font) {}
	int scaleY = 2, scaleX = 2, bold = 0;	///< pixels a font row / column covers, extra bold column
	LONG weight = FW_NORMAL;
	BYTE italic = 0, charSet = DEFAULT_CHARSET;
	std::string face;

	LONG height() const { return 10 * scaleY; }		// 1 row of leading + 9 glyph rows
	LONG ascent() const { return 8 * scaleY; }
	LONG advance() const { return 6 * scaleX + bold; }	// 5 columns and a gap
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

/// Writes COLOR at (X, Y) of B (clipped to it and to CLIP when given).
void plot(Bitmap &b, int x, int y, COLORREF color, const RECT *clip)
{
	if (b.bits.empty() || x < 0 || y < 0 || x >= b.width || y >= b.height)
		return;
	if (clip && (x < clip->left || x >= clip->right || y < clip->top || y >= clip->bottom))
		return;
	const int row = b.topDown ? y : b.height - 1 - y;
	uint8_t *p = b.bits.data() + size_t(row) * b.stride() + size_t(x) * size_t(b.bitCount / 8);
	p[0] = uint8_t(color >> 16);	// blue
	p[1] = uint8_t(color >> 8);	// green
	p[2] = uint8_t(color);			// red
	if (b.bitCount == 32)
		p[3] = 0;
}

void fill(Bitmap &b, const RECT &r, COLORREF color, const RECT *clip)
{
	const int left = std::max<int>(r.left, 0), top = std::max<int>(r.top, 0);
	const int right = std::min<int>(r.right, b.width), bottom = std::min<int>(r.bottom, b.height);
	for (int y = top; y < bottom; ++y)
		for (int x = left; x < right; ++x)
			plot(b, x, y, color, clip);
}

void drawGlyph(Bitmap &b, const Font &f, uint32_t ch, int x, int y, COLORREF color, const RECT *clip)
{
	const uint8_t *g = d3d8shim::font::glyph(ch);
	for (int row = 0; row < d3d8shim::font::GLYPH_ROWS; ++row)
		for (int col = 0; col < d3d8shim::font::GLYPH_WIDTH; ++col)
			if (g[row] & (0x10 >> col))
				for (int dy = 0; dy < f.scaleY; ++dy)
					for (int dx = 0; dx < f.scaleX + f.bold; ++dx)
						plot(b, x + col * f.scaleX + dx, y + (1 + row) * f.scaleY + dy, color, clip);
}

/// Rounds A / B (both positive) to the nearest whole number, at least 1.
int roundedScale(long a, long b)
{
	const long s = (a + b / 2) / b;
	return s < 1 ? 1 : s > 64 ? 64 : int(s);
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

uint32_t gdiObjectCount()
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	return uint32_t(g_objects.size());
}

} // namespace d3d8shim

HFONT CreateFontA(int height, int width, int, int, int weight, DWORD italic, DWORD, DWORD, DWORD charSet, DWORD, DWORD, DWORD,
	DWORD, LPCSTR faceName)
{
	Font *f = new (std::nothrow) Font;
	if (!f)
		return nullptr;
	// Negative: the character (em) height, 9 font rows; positive: the cell
	// height, 10 rows; 0: the default (20 pixels a cell).
	f->scaleY = height < 0 ? roundedScale(-long(height), 9) : height > 0 ? roundedScale(height, 10) : 2;
	f->scaleX = width > 0 ? roundedScale(width, 6) : f->scaleY;
	f->weight = weight > 0 ? weight : FW_NORMAL;
	f->bold = f->weight >= FW_SEMIBOLD ? 1 : 0;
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
	tm->tmDescent = f.height() - f.ascent();
	tm->tmInternalLeading = f.scaleY;
	tm->tmExternalLeading = 0;
	tm->tmAveCharWidth = f.advance();
	tm->tmMaxCharWidth = f.advance();
	tm->tmWeight = f.weight;
	tm->tmOverhang = 0;
	tm->tmDigitizedAspectX = 96;
	tm->tmDigitizedAspectY = 96;
	tm->tmFirstChar = 0x20;
	tm->tmLastChar = 0x7e;
	tm->tmDefaultChar = 0x7f;	// the box
	tm->tmBreakChar = 0x20;
	tm->tmItalic = f.italic;
	tm->tmPitchAndFamily = 0;	// fixed pitch (the TMPF_FIXED_PITCH bit clear)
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
	int width = 0;
	for (UINT i = 0; i < count; ++i)
		width += dx ? dx[i] : f.advance();
	if (d->bkMode == OPAQUE && count > 0)
	{
		const RECT box = { x, y, x + width, y + f.height() };
		fill(b, box, d->bkColor, clip);
	}
	int pen = x;
	for (UINT i = 0; i < count; ++i)
	{
		drawGlyph(b, f, uint32_t(string[i]), pen, y, d->textColor, clip);
		pen += dx ? dx[i] : f.advance();
	}
	return TRUE;
}

BOOL GetTextExtentPoint32W(HDC dc, const wchar_t *string, int count, LPSIZE size)
{
	std::lock_guard<std::mutex> lock(g_gdiMutex);
	const Dc *d = find<Dc>(dc, Kind::Dc);
	if (!d || !size || count < 0 || (count > 0 && !string))
		return FALSE;
	size->cx = LONG(count) * d->font->advance();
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
