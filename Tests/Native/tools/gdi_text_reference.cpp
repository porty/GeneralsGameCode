// gdi_text_reference: GDI's text metrics for the fonts the engine asks for
// (batch 39b; Fable's review of batch 39: the shim's Arial cell heights are
// computed from Arial's usWinAscent/usWinDescent, where Windows' GDI may
// round otherwise (Arial's VDMX table: Fable recalls 14 / 16 / 22 pixels at
// 8 / 10 / 14 points where the shim gives 12 / 15 / 21). No Arial is on the
// development machine, so nothing is guessed: this program captures the
// numbers on Windows, and native_gdi_windows_reference compares the shim
// with them.
//
// Build and run it on a Windows machine with the fonts installed (Arial,
// Times New Roman, Courier New, Tahoma; Placard MT Condensed if the game
// installed it):
//
//   i686-w64-mingw32-g++ -O2 -o gdi_text_reference.exe gdi_text_reference.cpp -lgdi32
//   (or: cl /O2 gdi_text_reference.cpp gdi32.lib)
//   gdi_text_reference.exe > gdi_text_windows.txt
//
// and commit the output as Tests/Native/Reference/gdi_text_windows.txt
// (the test is registered when that file exists). The same source builds
// natively against the D3D8 shim's GDI (Tests/Native/d3d8_shim.cmake): its
// output is then the shim's, the comparer's self-test.
//
// What it does is what FontCharsClass::Create_GDI_Font does
// (render2dsentence.cpp): CreateFont(-MulDiv(points, 96, 72), width, 0, 0,
// FW_BOLD or FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET,
// OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
// VARIABLE_PITCH, face), the width 0 or, for the face "Generals" (Arial
// asked for 0.4 of the em wide), -height * 0.40; selected into a memory DC;
// then GetTextMetrics and GetTextExtentPoint32W of every printable ASCII
// character and of a few strings. Output, one line each:
//
//   font FACE|POINTS|BOLD|GENERALS height H width W
//   tm FACE|POINTS|BOLD|GENERALS HEIGHT ASCENT DESCENT INTLEAD EXTLEAD AVE MAX WEIGHT OVERHANG PITCHFAMILY
//   adv FACE|POINTS|BOLD|GENERALS A32 A33 ... A126
//   text FACE|POINTS|BOLD|GENERALS HEX-UTF16 CX CY

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace
{

const char *const kFaces[] = { "Arial", "Generals", "Times New Roman", "Courier", "Courier New", "Tahoma", "FixedSys",
	"Placard MT Condensed" };
const wchar_t *const kTexts[] = { L"Hello", L"Alternate Mouse Setup", L"Double Click Guard", L"SOLO PLAY", L"iiii", L"WWWW", L"0123456789" };

void hexOf(const wchar_t *s, char *out, size_t size)
{
	size_t n = 0;
	for (; *s && n + 5 < size; ++s)
		n += size_t(std::snprintf(out + n, size - n, "%04X", unsigned(*s) & 0xFFFFu));
	out[n] = '\0';
}

} // namespace

int main()
{
	std::printf("# gdi_text_reference: GetTextMetrics and GetTextExtentPoint32W (render2dsentence.cpp's CreateFont)\n");
	HDC dc = CreateCompatibleDC(nullptr);
	if (!dc)
	{
		std::fprintf(stderr, "gdi_text_reference: no memory DC\n");
		return 1;
	}
	for (const char *faceName : kFaces)
	{
		const bool generals = std::strcmp(faceName, "Generals") == 0;
		const char *face = generals ? "Arial" : faceName;
		for (int points = 6; points <= 40; ++points)
			for (int bold = 0; bold <= 1; ++bold)
			{
				const int height = -MulDiv(points, 96, 72);
				const int width = generals ? int(-height * 0.40f) : 0;
				HFONT font = CreateFontA(height, width, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
					CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, VARIABLE_PITCH, face);
				if (!font)
					continue;
				HGDIOBJ old = SelectObject(dc, font);
				char key[128];
				std::snprintf(key, sizeof(key), "%s|%d|%d|%d", faceName, points, bold, generals ? 1 : 0);
				std::printf("font %s height %d width %d\n", key, height, width);
				TEXTMETRICA tm;
				std::memset(&tm, 0, sizeof(tm));
				if (GetTextMetricsA(dc, &tm))
					std::printf("tm %s %ld %ld %ld %ld %ld %ld %ld %ld %ld %u\n", key, long(tm.tmHeight), long(tm.tmAscent), long(tm.tmDescent),
						long(tm.tmInternalLeading), long(tm.tmExternalLeading), long(tm.tmAveCharWidth), long(tm.tmMaxCharWidth),
						long(tm.tmWeight), long(tm.tmOverhang), unsigned(tm.tmPitchAndFamily));
				std::printf("adv %s", key);
				for (int ch = 0x20; ch < 0x7F; ++ch)
				{
					const wchar_t one = wchar_t(ch);
					SIZE size;
					std::memset(&size, 0, sizeof(size));
					std::printf(" %ld", GetTextExtentPoint32W(dc, &one, 1, &size) ? long(size.cx) : -1L);
				}
				std::printf("\n");
				for (const wchar_t *text : kTexts)
				{
					SIZE size;
					std::memset(&size, 0, sizeof(size));
					char hex[256];
					hexOf(text, hex, sizeof(hex));
					if (GetTextExtentPoint32W(dc, text, int(wcslen(text)), &size))
						std::printf("text %s %s %ld %ld\n", key, hex, long(size.cx), long(size.cy));
				}
				SelectObject(dc, old);
				DeleteObject(font);
			}
	}
	DeleteDC(dc);
	return 0;
}
