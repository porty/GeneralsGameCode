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

// GDI (a wingdi.h subset) for native builds of the renderer: the types,
// constants and functions the 2D text renderer (render2dsentence.cpp:
// FontCharsClass draws glyphs into a DIB section with GDI) and the asset
// manager name. Declared only: there is no native definition yet, so a link
// of those units names them (docs/renderer-backend-design.md, "The D3D8
// compatibility shim": the plan is a glyph rasterizer behind these calls,
// stb_truetype being in the tree already).

#pragma once

#include "D3D8Shim/Win32.h"

typedef struct tagTEXTMETRICA
{
	LONG tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading;
	LONG tmAveCharWidth, tmMaxCharWidth, tmWeight, tmOverhang;
	LONG tmDigitizedAspectX, tmDigitizedAspectY;
	BYTE tmFirstChar, tmLastChar, tmDefaultChar, tmBreakChar;
	BYTE tmItalic, tmUnderlined, tmStruckOut, tmPitchAndFamily, tmCharSet;
} TEXTMETRICA, *LPTEXTMETRICA;
typedef TEXTMETRICA TEXTMETRIC;
typedef LPTEXTMETRICA LPTEXTMETRIC;

typedef struct tagBITMAPINFOHEADER
{
	DWORD biSize;
	LONG biWidth, biHeight;
	WORD biPlanes, biBitCount;
	DWORD biCompression, biSizeImage;
	LONG biXPelsPerMeter, biYPelsPerMeter;
	DWORD biClrUsed, biClrImportant;
} BITMAPINFOHEADER, *LPBITMAPINFOHEADER, *PBITMAPINFOHEADER;

// The .bmp file header: packed to 2 bytes (14 bytes), as in wingdi.h.
#pragma pack(push, 2)
typedef struct tagBITMAPFILEHEADER
{
	WORD bfType;
	DWORD bfSize;
	WORD bfReserved1, bfReserved2;
	DWORD bfOffBits;
} BITMAPFILEHEADER, *LPBITMAPFILEHEADER, *PBITMAPFILEHEADER;
#pragma pack(pop)
static_assert(sizeof(BITMAPFILEHEADER) == 14, "BITMAPFILEHEADER is 14 bytes in a .bmp file");

typedef struct tagRGBQUAD { BYTE rgbBlue, rgbGreen, rgbRed, rgbReserved; } RGBQUAD;
typedef struct tagBITMAPINFO { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[1]; } BITMAPINFO, *LPBITMAPINFO, *PBITMAPINFO;

#define FW_DONTCARE 0
#define FW_THIN 100
#define FW_EXTRALIGHT 200
#define FW_LIGHT 300
#define FW_NORMAL 400
#define FW_MEDIUM 500
#define FW_SEMIBOLD 600
#define FW_BOLD 700
#define FW_EXTRABOLD 800
#define FW_HEAVY 900
#define ANSI_CHARSET 0
#define DEFAULT_CHARSET 1
#define OUT_DEFAULT_PRECIS 0
#define CLIP_DEFAULT_PRECIS 0
#define DEFAULT_QUALITY 0
#define NONANTIALIASED_QUALITY 3
#define ANTIALIASED_QUALITY 4
#define DEFAULT_PITCH 0
#define FIXED_PITCH 1
#define VARIABLE_PITCH 2
#define FF_DONTCARE 0
#define ETO_OPAQUE 0x0002
#define ETO_CLIPPED 0x0004
#define BI_RGB 0L
#define DIB_RGB_COLORS 0
#define LOGPIXELSX 88
#define LOGPIXELSY 90
#define TRANSPARENT 1
#define OPAQUE 2

HFONT CreateFontA(int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
	DWORD strikeOut, DWORD charSet, DWORD outPrecision, DWORD clipPrecision, DWORD quality, DWORD pitchAndFamily,
	LPCSTR faceName);
#define CreateFont CreateFontA
HDC CreateCompatibleDC(HDC dc);
BOOL DeleteDC(HDC dc);
HGDIOBJ SelectObject(HDC dc, void *object);
BOOL DeleteObject(void *object);
BOOL GetTextMetricsA(HDC dc, LPTEXTMETRICA metrics);
#define GetTextMetrics GetTextMetricsA
HBITMAP CreateDIBSection(HDC dc, CONST BITMAPINFO *info, UINT usage, void **bits, HANDLE section, DWORD offset);
COLORREF SetBkColor(HDC dc, COLORREF color);
COLORREF SetTextColor(HDC dc, COLORREF color);
int SetBkMode(HDC dc, int mode);
BOOL ExtTextOutW(HDC dc, int x, int y, UINT options, CONST RECT *rect, const wchar_t *string, UINT count,
	CONST INT *dx);
BOOL GetTextExtentPoint32W(HDC dc, const wchar_t *string, int count, LPSIZE size);
int GetDeviceCaps(HDC dc, int index);
BOOL SetDeviceGammaRamp(HDC dc, void *ramp);
BOOL GetDeviceGammaRamp(HDC dc, void *ramp);
