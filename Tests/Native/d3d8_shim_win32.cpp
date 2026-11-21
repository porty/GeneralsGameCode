// The D3D8 shim's native Win32 window, GDI and AVIFile calls (D3D8Shim/Window.h;
// Source/WinUser.cpp, WinGdi.cpp, BitmapFont.cpp, Vfw.cpp), checked against
// hand-worked expectations: the window rules DX8Wrapper::Resize_And_Position_Window
// relies on, glyph pixels and metrics of the built-in font as FontCharsClass
// reads them (a top-down 24-bit DIB section, white on black), object lifetimes,
// the gamma ramp, the AVI file's RIFF layout, and the AVI writer's lifetimes,
// names (links, existing files) and 4 GiB limit (batch 35b). The text is the
// bitmap font's (RTS_NATIVE_FONT=bitmap: the fallback when no TrueType file
// is found; batch 41's TrueType text: d3d8_shim_truetype.cpp).
//
//   native_d3d8_shim_win32_test DIR   (DIR: a new directory for the AVI file)

#include <windows.h>
#include <vfw.h>

#include "D3D8Shim/Shim.h"
#include "D3D8Shim/Window.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <ctime>
#include <sys/time.h>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

void windows(const char *argv0)
{
	const char *self = std::strrchr(argv0, '/') ? std::strrchr(argv0, '/') + 1 : argv0;
	d3d8shim::Config c = d3d8shim::config();
	c.modes.clear();
	c.adapterWidth = 1024;
	c.adapterHeight = 768;
	d3d8shim::setConfig(c);

	check(d3d8shim::createWindow(0, 10) == nullptr && d3d8shim::createWindow(10, -1) == nullptr, "createWindow refuses an empty size");
	const HWND w = d3d8shim::createWindow(640, 480, WS_POPUP | WS_VISIBLE);
	check(w != nullptr, "createWindow");
	RECT r = { 9, 9, 9, 9 };
	check(GetClientRect(w, &r) && r.left == 0 && r.top == 0 && r.right == 640 && r.bottom == 480, "GetClientRect: the client size at the origin");
	check(!GetClientRect(reinterpret_cast<HWND>(uintptr_t(0x7)), &r) && !GetClientRect(w, nullptr), "GetClientRect fails for an unknown window or no rectangle");
	check(GetWindowLongA(w, GWL_STYLE) == LONG(WS_POPUP | WS_VISIBLE) && GetWindowLongA(w, GWL_EXSTYLE) == 0, "GetWindowLong: the style");
	RECT a = { 0, 0, 800, 600 };
	check(AdjustWindowRect(&a, WS_OVERLAPPED | WS_CAPTION, FALSE) && a.left == 0 && a.top == 0 && a.right == 800 && a.bottom == 600,
		"AdjustWindowRect: no non-client area natively");
	// Resize_And_Position_Window's windowed branch: centre in the work area.
	check(SetWindowPos(w, nullptr, 112, 84, 800, 600, SWP_NOZORDER), "SetWindowPos");
	d3d8shim::WindowState s;
	check(d3d8shim::windowState(w, s) && s.x == 112 && s.y == 84 && s.width == 800 && s.height == 600 && !s.topmost && s.setWindowPosCalls == 1,
		"SetWindowPos moves and sizes");
	check(SetWindowPos(w, HWND_TOPMOST, 5, 6, 1, 2, SWP_NOMOVE | SWP_NOSIZE) && d3d8shim::windowState(w, s) && s.x == 112 && s.width == 800
		&& s.topmost, "SWP_NOMOVE / SWP_NOSIZE keep position and size; HWND_TOPMOST is kept");
	check(SetWindowPos(w, nullptr, 0, 0, -5, 10, SWP_NOZORDER) && d3d8shim::windowState(w, s) && s.width == 0 && s.height == 10 && s.topmost,
		"a negative size is 0; SWP_NOZORDER keeps the order");
	check(GetWindowRect(w, &r) && r.left == 0 && r.right == 0 && r.bottom == 10, "GetWindowRect: the window at its position");
	check(SetWindowPos(w, nullptr, 112, 84, 800, 600, SWP_NOZORDER) && GetWindowRect(w, &r) && r.left == 112 && r.top == 84 && r.right == 912
			&& r.bottom == 684,
		"GetWindowRect: position and size (112, 84, 912, 684)");
	check(SetWindowPos(w, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE) && d3d8shim::windowState(w, s) && !s.topmost && s.x == 112,
		"HWND_NOTOPMOST takes the window out of the topmost band");
	const HMONITOR m = MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY);
	MONITORINFO mi = {};
	check(m != nullptr && !GetMonitorInfoA(m, &mi), "GetMonitorInfo needs cbSize");
	mi.cbSize = sizeof(mi);
	check(GetMonitorInfoA(m, &mi) && mi.rcMonitor.right == 1024 && mi.rcMonitor.bottom == 768 && mi.rcWork.right == 1024
		&& mi.dwFlags == MONITORINFOF_PRIMARY, "the monitor is the adapter's mode, its work area the whole of it");
	check(MonitorFromWindow(reinterpret_cast<HWND>(uintptr_t(0x7)), MONITOR_DEFAULTTONULL) == nullptr
		&& MonitorFromWindow(reinterpret_cast<HWND>(uintptr_t(0x7)), MONITOR_DEFAULTTONEAREST) == m, "MONITOR_DEFAULTTONULL for an unknown window");
	check(GetClientRect(GetDesktopWindow(), &r) && r.right == 1024 && r.bottom == 768 && GetSystemMetrics(SM_CXSCREEN) == 1024,
		"the desktop has the adapter's size");
	// The first configured mode wins over the adapter size.
	D3DDISPLAYMODE mode = { 1280, 720, 60, D3DFMT_X8R8G8B8 };
	c.modes.push_back(mode);
	d3d8shim::setConfig(c);
	check(GetSystemMetrics(SM_CYSCREEN) == 720, "the desktop follows the current display mode");
	// IsIconic answers the platform layer's minimised state (batch 38b: the
	// native client's event loop sets it from SDL3Window::isMinimized).
	check(!IsIconic(w) && d3d8shim::setMinimized(w, true) && IsIconic(w) && d3d8shim::setMinimized(w, false) && !IsIconic(w),
		"IsIconic follows setMinimized (false, minimised, restored)");
	check(!d3d8shim::setMinimized(reinterpret_cast<HWND>(uintptr_t(0x7)), true) && !IsIconic(reinterpret_cast<HWND>(uintptr_t(0x7))),
		"setMinimized refuses an unknown window, IsIconic is false for it");
	check(d3d8shim::destroyWindow(w) && !d3d8shim::destroyWindow(w) && !GetClientRect(w, &r), "destroyWindow forgets the window");
	check(!IsIconic(GetDesktopWindow()) && !IsIconic(w), "IsIconic: false for the desktop and a destroyed window");
	char exe[4096];
	const DWORD n = GetModuleFileNameA(nullptr, exe, sizeof(exe));
	check(n > 0 && n < sizeof(exe) && std::strstr(exe, self) != nullptr && exe[n] == 0,
		"GetModuleFileName(null): this executable's path");
	char tiny[5];
	check(GetModuleFileNameA(nullptr, tiny, sizeof(tiny)) == sizeof(tiny) && tiny[4] == 0 && std::strncmp(tiny, exe, 4) == 0,
		"GetModuleFileName into a small buffer: truncated, terminated, returns its size");
	check(GetModuleFileNameA(reinterpret_cast<HMODULE>(uintptr_t(0x10)), exe, sizeof(exe)) == 0, "another module: 0");
	void *heap = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 64);
	bool zero = heap != nullptr;
	for (int i = 0; zero && i < 64; ++i)
		zero = static_cast<char *>(heap)[i] == 0;
	check(zero && HeapFree(GetProcessHeap(), 0, heap) && HeapFree(GetProcessHeap(), 0, nullptr), "HeapAlloc zeroes with HEAP_ZERO_MEMORY; HeapFree");
	void *volatile slot = nullptr;
	int one = 0, two = 0;
	check(InterlockedExchangePointer(&slot, &one) == nullptr && slot == &one, "InterlockedExchangePointer returns the old value");
	check(InterlockedCompareExchangePointer(&slot, &two, nullptr) == &one && slot == &one, "InterlockedCompareExchangePointer: no exchange on a mismatch");
	check(InterlockedCompareExchangePointer(&slot, &two, &one) == &one && slot == &two, "InterlockedCompareExchangePointer: exchange on a match");
	// GetLocalTime against the C library's local time read around it (equal
	// to one of the two readings: a second boundary may pass between them).
	// Read with gettimeofday, as GetLocalTime reads it: glibc's time() is the
	// coarse clock, up to a tick behind (batch 37b: a reading taken just
	// after a second boundary failed this check once).
	auto seconds = [] {
		timeval now = {};
		gettimeofday(&now, nullptr);
		return std::time_t(now.tv_sec);
	};
	SYSTEMTIME st = {};
	const std::time_t before = seconds();
	GetLocalTime(&st);
	const std::time_t after = seconds();
	bool sameTime = false;
	for (std::time_t t : { before, after })
	{
		std::tm tm = {};
		localtime_r(&t, &tm);
		sameTime = sameTime || (st.wYear == tm.tm_year + 1900 && st.wMonth == tm.tm_mon + 1 && st.wDay == tm.tm_mday && st.wDayOfWeek == tm.tm_wday
			&& st.wHour == tm.tm_hour && st.wMinute == tm.tm_min && st.wSecond == tm.tm_sec);
	}
	check(sameTime && st.wMilliseconds < 1000, "GetLocalTime: the local calendar time (year to second, day of the week)");
}

/// Every glyph of the built-in font, ' ' to '~' (BitmapFont.cpp's table,
/// copied: a change to the font's pixels must change this reference too).
const char *const kFont[95] = {
	"..... ..... ..... ..... ..... ..... ..... ..... .....",
	"..#.. ..#.. ..#.. ..#.. ..#.. ..... ..#.. ..... .....",
	".#.#. .#.#. .#.#. ..... ..... ..... ..... ..... .....",
	".#.#. .#.#. ##### .#.#. ##### .#.#. .#.#. ..... .....",
	"..#.. .#### #.#.. .###. ..#.# ####. ..#.. ..... .....",
	"##... ##..# ...#. ..#.. .#... #..## ...## ..... .....",
	".##.. #..#. #.#.. .#... #.#.# #..#. .##.# ..... .....",
	"..#.. ..#.. .#... ..... ..... ..... ..... ..... .....",
	"...#. ..#.. .#... .#... .#... ..#.. ...#. ..... .....",
	".#... ..#.. ...#. ...#. ...#. ..#.. .#... ..... .....",
	"..... ..#.. #.#.# .###. #.#.# ..#.. ..... ..... .....",
	"..... ..#.. ..#.. ##### ..#.. ..#.. ..... ..... .....",
	"..... ..... ..... ..... ..... .##.. ..#.. .#... .....",
	"..... ..... ..... ##### ..... ..... ..... ..... .....",
	"..... ..... ..... ..... ..... .##.. .##.. ..... .....",
	"..... ....# ...#. ..#.. .#... #.... ..... ..... .....",
	".###. #...# #..## #.#.# ##..# #...# .###. ..... .....",
	"..#.. .##.. ..#.. ..#.. ..#.. ..#.. .###. ..... .....",
	".###. #...# ....# ...#. ..#.. .#... ##### ..... .....",
	"##### ...#. ..#.. ...#. ....# #...# .###. ..... .....",
	"...#. ..##. .#.#. #..#. ##### ...#. ...#. ..... .....",
	"##### #.... ####. ....# ....# #...# .###. ..... .....",
	"..##. .#... #.... ####. #...# #...# .###. ..... .....",
	"##### ....# ...#. ..#.. .#... .#... .#... ..... .....",
	".###. #...# #...# .###. #...# #...# .###. ..... .....",
	".###. #...# #...# .#### ....# ...#. .##.. ..... .....",
	"..... .##.. .##.. ..... .##.. .##.. ..... ..... .....",
	"..... .##.. .##.. ..... .##.. ..#.. .#... ..... .....",
	"...#. ..#.. .#... #.... .#... ..#.. ...#. ..... .....",
	"..... ..... ##### ..... ##### ..... ..... ..... .....",
	".#... ..#.. ...#. ....# ...#. ..#.. .#... ..... .....",
	".###. #...# ....# ...#. ..#.. ..... ..#.. ..... .....",
	".###. #...# ....# .##.# #.#.# #.#.# .###. ..... .....",
	".###. #...# #...# #...# ##### #...# #...# ..... .....",
	"####. #...# #...# ####. #...# #...# ####. ..... .....",
	".###. #...# #.... #.... #.... #...# .###. ..... .....",
	"###.. #..#. #...# #...# #...# #..#. ###.. ..... .....",
	"##### #.... #.... ####. #.... #.... ##### ..... .....",
	"##### #.... #.... ####. #.... #.... #.... ..... .....",
	".###. #...# #.... #.### #...# #...# .#### ..... .....",
	"#...# #...# #...# ##### #...# #...# #...# ..... .....",
	".###. ..#.. ..#.. ..#.. ..#.. ..#.. .###. ..... .....",
	"..### ...#. ...#. ...#. ...#. #..#. .##.. ..... .....",
	"#...# #..#. #.#.. ##... #.#.. #..#. #...# ..... .....",
	"#.... #.... #.... #.... #.... #.... ##### ..... .....",
	"#...# ##.## #.#.# #.#.# #...# #...# #...# ..... .....",
	"#...# #...# ##..# #.#.# #..## #...# #...# ..... .....",
	".###. #...# #...# #...# #...# #...# .###. ..... .....",
	"####. #...# #...# ####. #.... #.... #.... ..... .....",
	".###. #...# #...# #...# #.#.# #..#. .##.# ..... .....",
	"####. #...# #...# ####. #.#.. #..#. #...# ..... .....",
	".#### #.... #.... .###. ....# ....# ####. ..... .....",
	"##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#.. ..... .....",
	"#...# #...# #...# #...# #...# #...# .###. ..... .....",
	"#...# #...# #...# #...# #...# .#.#. ..#.. ..... .....",
	"#...# #...# #...# #.#.# #.#.# #.#.# .#.#. ..... .....",
	"#...# #...# .#.#. ..#.. .#.#. #...# #...# ..... .....",
	"#...# #...# #...# .#.#. ..#.. ..#.. ..#.. ..... .....",
	"##### ....# ...#. ..#.. .#... #.... ##### ..... .....",
	".###. .#... .#... .#... .#... .#... .###. ..... .....",
	"..... #.... .#... ..#.. ...#. ....# ..... ..... .....",
	".###. ...#. ...#. ...#. ...#. ...#. .###. ..... .....",
	"..#.. .#.#. #...# ..... ..... ..... ..... ..... .....",
	"..... ..... ..... ..... ..... ..... ..... ##### .....",
	".#... ..#.. ...#. ..... ..... ..... ..... ..... .....",
	"..... ..... .###. ....# .#### #...# .#### ..... .....",
	"#.... #.... #.##. ##..# #...# #...# ####. ..... .....",
	"..... ..... .###. #.... #.... #...# .###. ..... .....",
	"....# ....# .##.# #..## #...# #...# .#### ..... .....",
	"..... ..... .###. #...# ##### #.... .###. ..... .....",
	"..##. .#..# .#... ###.. .#... .#... .#... ..... .....",
	"..... ..... .#### #...# #...# #...# .#### ....# .###.",
	"#.... #.... #.##. ##..# #...# #...# #...# ..... .....",
	"..#.. ..... .##.. ..#.. ..#.. ..#.. .###. ..... .....",
	"...#. ..... ..##. ...#. ...#. ...#. ...#. #..#. .##..",
	"#.... #.... #..#. #.#.. ##... #.#.. #..#. ..... .....",
	".##.. ..#.. ..#.. ..#.. ..#.. ..#.. .###. ..... .....",
	"..... ..... ##.#. #.#.# #.#.# #...# #...# ..... .....",
	"..... ..... #.##. ##..# #...# #...# #...# ..... .....",
	"..... ..... .###. #...# #...# #...# .###. ..... .....",
	"..... ..... ####. #...# #...# #...# ####. #.... #....",
	"..... ..... .#### #...# #...# #...# .#### ....# ....#",
	"..... ..... #.##. ##..# #.... #.... #.... ..... .....",
	"..... ..... .###. #.... .###. ....# ####. ..... .....",
	".#... .#... ###.. .#... .#... .#..# ..##. ..... .....",
	"..... ..... #...# #...# #...# #..## .##.# ..... .....",
	"..... ..... #...# #...# #...# .#.#. ..#.. ..... .....",
	"..... ..... #...# #...# #.#.# #.#.# .#.#. ..... .....",
	"..... ..... #...# .#.#. ..#.. .#.#. #...# ..... .....",
	"..... ..... #...# #...# #...# #...# .#### ....# .###.",
	"..... ..... ##### ...#. ..#.. .#... ##### ..... .....",
	"...#. ..#.. ..#.. .#... ..#.. ..#.. ...#. ..... .....",
	"..#.. ..#.. ..#.. ..#.. ..#.. ..#.. ..#.. ..... .....",
	".#... ..#.. ..#.. ...#. ..#.. ..#.. .#... ..... .....",
	"..... ..... .#... #.#.# ...#. ..... ..... ..... .....",
};

/// Glyph CH's pixel at (COL, ROW) in the reference table.
bool fontPixel(int ch, int col, int row)
{
	return col >= 0 && col < 5 && row >= 0 && row < 9 && kFont[ch - 0x20][row * 6 + col] == '#';
}

struct Dib
{
	HBITMAP bitmap = nullptr;
	uint8_t *bits = nullptr;
	int stride = 0;
};

Dib makeDib(int width, int height, int bitCount)
{
	BITMAPINFOHEADER bi = {};
	bi.biSize = sizeof(bi);
	bi.biWidth = width;
	bi.biHeight = height;	// negative: top-down
	bi.biPlanes = 1;
	bi.biBitCount = WORD(bitCount);
	bi.biCompression = BI_RGB;
	Dib d;
	d.bitmap = CreateDIBSection(nullptr, reinterpret_cast<const BITMAPINFO *>(&bi), DIB_RGB_COLORS, reinterpret_cast<void **>(&d.bits), nullptr, 0);
	d.stride = (width * bitCount / 8 + 3) & ~3;
	return d;
}

/// The text the shim draws (batch 39: Arial's metrics; before, a fixed
/// six-column advance scaled by whole pixels): GDI's metrics and extents
/// pinned to Arial's numbers, each glyph inside its advance and cell, its
/// shape where its rows fall, grey coverage at the edges, bold heavier,
/// bottom-up sections, the 32-bit alpha byte, positive heights, the OPAQUE
/// box (the batch 35 review's GDI mutants' checks, on the new layout).
void gdiExact()
{
	const uint32_t objectsBefore = d3d8shim::gdiObjectCount();
	const HDC dc = CreateCompatibleDC(nullptr);
	// The engine's 12-point Arial at 96 dpi: a 16-pixel em.
	const HFONT font = CreateFontA(-16, 0, 0, 0, FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
	const HFONT bold = CreateFontA(-16, 0, 0, 0, FW_BOLD, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
	const HFONT cell = CreateFontA(18, 0, 0, 0, FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
	// FontCharsClass's "Generals" font: Arial, the average width 0.4 em.
	const HFONT narrow = CreateFontA(-16, 6, 0, 0, FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Generals");
	TEXTMETRICA tm = {};
	const HGDIOBJ oldFont = SelectObject(dc, font);
	check(GetTextMetricsA(dc, &tm) && tm.tmHeight == 18 && tm.tmAscent == 15 && tm.tmDescent == 3 && tm.tmInternalLeading == 2
		&& tm.tmAveCharWidth == 7 && tm.tmMaxCharWidth == 16 && (tm.tmPitchAndFamily & 1) != 0,
		"Arial at a 16-pixel em: cell 18 (ascent 15, descent 3, leading 2), average width 7, widest 16 ('@'), variable pitch");
	SIZE ext = {};
	const auto extent = [&](const wchar_t *text) {
		ext.cx = ext.cy = -1;
		GetTextExtentPoint32W(dc, text, int(std::wcslen(text)), &ext);
		return int(ext.cx);
	};
	// Arial's advances (thousandths of the em) times 16, each rounded:
	// H 722 -> 12, e 556 -> 9, l 222 -> 4, o 556 -> 9; i 222 -> 4, m 833 -> 13, W 944 -> 15.
	check(extent(L"Hello") == 38 && ext.cy == 18 && extent(L"i") == 4 && extent(L"m") == 13 && extent(L"W") == 15,
		"advances are Arial's: \"Hello\" 38 pixels, i 4, m 13, W 15 (were 60, 12, 12, 12)");
	// The options menu's label that ran into the next column (batch 38).
	check(extent(L"Alternate Mouse Setup") == 162, "\"Alternate Mouse Setup\" 162 pixels at 12 points (was 252: 12 for each character)");
	// Every advance at a 1000-pixel em is the table's: Helvetica's widths
	// (Adobe's Core 14 AFM files, Arial's widths), written out here apart
	// from the shim's table.
	{
		static const char *const kWidths[2] = {
			"278 278 355 556 556 889 667 191 333 333 389 584 278 333 278 278 556 556 556 556 556 556 556 556 556 556 278 278 584 584 584 556 "
			"1015 667 667 722 722 667 611 778 722 278 500 667 556 833 722 778 667 778 722 667 611 722 667 944 667 667 611 278 278 278 469 556 "
			"333 556 556 500 556 556 278 556 556 222 222 500 222 833 556 556 556 556 333 500 278 556 500 722 500 500 500 334 260 334 584",
			"278 333 474 556 556 889 722 238 333 333 389 584 278 333 278 278 556 556 556 556 556 556 556 556 556 556 333 333 584 584 584 611 "
			"975 722 722 722 722 667 611 778 722 278 556 722 611 833 722 778 667 778 722 667 611 722 667 944 667 667 611 333 278 333 584 556 "
			"333 556 611 556 611 556 333 611 611 278 278 556 278 889 611 611 611 611 389 556 333 611 556 778 556 556 500 389 280 389 584",
		};
		int wrongWidths = 0;
		std::string firstWrong;
		for (int b = 0; b < 2; ++b)
		{
			const HFONT big = CreateFontA(-1000, 0, 0, 0, b ? FW_BOLD : FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
			SelectObject(dc, big);
			const char *w = kWidths[b];
			for (int ch = 0x20; ch < 0x7f; ++ch)
			{
				char *end = nullptr;
				const long want = std::strtol(w, &end, 10);
				w = end;
				const wchar_t one[2] = { wchar_t(ch), 0 };
				if (extent(one) != want && !wrongWidths++)
					firstWrong = std::string(b ? "bold " : "") + "'" + char(ch) + "' " + std::to_string(ext.cx) + " not " + std::to_string(want);
			}
			SelectObject(dc, font);
			DeleteObject(big);
		}
		check(wrongWidths == 0, "every advance ' ' to '~', regular and bold, is Arial's (Helvetica's AFM widths) at a 1000-pixel em" +
			(wrongWidths ? ": first wrong " + firstWrong : std::string()));
	}
	SelectObject(dc, bold);
	check(GetTextMetricsA(dc, &tm) && tm.tmHeight == 18 && tm.tmAveCharWidth == 8 && tm.tmMaxCharWidth == 16 && tm.tmWeight == FW_BOLD,
		"bold: the same cell, average width 8");
	// Bold: H 722 -> 12, e 556 -> 9, l 278 -> 4, o 611 -> 10.
	check(extent(L"Hello") == 39, "bold advances are Arial Bold's: \"Hello\" 39");
	SelectObject(dc, cell);
	check(GetTextMetricsA(dc, &tm) && tm.tmHeight == 18 && tm.tmAscent == 15, "a positive height is the cell's: 18 is the 16-pixel em's");
	SelectObject(dc, narrow);
	// The horizontal em 6 x 2048 / 904 = 13.6: H 722 -> 10.
	check(GetTextMetricsA(dc, &tm) && tm.tmHeight == 18 && tm.tmAveCharWidth == 6 && extent(L"H") == 10,
		"a width asked for is the average character width: 6, H 10 at the same height");

	// Drawing: each character white on black into a sentinel-filled 32-bit
	// top-down section, OPAQUE: inside its box (the advance by the cell)
	// only; its rows where the glyph's fall.
	SelectObject(dc, font);
	Dib d = makeDib(24, -22, 32);
	const HGDIOBJ oldBitmap = SelectObject(dc, d.bitmap);
	SetBkColor(dc, RGB(0, 0, 0));
	SetTextColor(dc, RGB(255, 255, 255));
	const auto pixel = [&](const Dib &dib, int x, int y) { return dib.bits + y * dib.stride + x * 4; };
	int outside = 0, alpha = 0, empty = 0, faint = 0, grey = 0;
	std::string first;
	for (int ch = 0x20; ch < 0x7f; ++ch)
	{
		std::memset(d.bits, 0x55, size_t(d.stride) * 22);
		const wchar_t c = wchar_t(ch);
		ExtTextOutW(dc, 0, 0, 0, nullptr, &c, 1, nullptr);
		const wchar_t one[2] = { c, 0 };
		const int advance = extent(one);
		int full = 0, inked = 0;
		for (int y = 0; y < 22; ++y)
			for (int x = 0; x < 24; ++x)
			{
				const uint8_t *p = pixel(d, x, y);
				if (x >= advance || y >= 18)
				{
					if (p[0] != 0x55 || p[1] != 0x55 || p[2] != 0x55 || p[3] != 0x55)
						if (!outside++)
							first = std::string("'") + char(ch) + "' at (" + std::to_string(x) + ", " + std::to_string(y) + ")";
					continue;
				}
				alpha += p[3] != 0;
				full += p[0] >= 192;
				inked += p[0] != 0;
				grey += p[0] > 0 && p[0] < 255 && p[0] == p[1] && p[1] == p[2];
			}
		if (ch != ' ')
		{
			empty += inked == 0;
			faint += full == 0;
		}
	}
	int tableWrong = 0;
	for (int ch = 0x20; ch < 0x7f; ++ch)
		for (int row = 0; row < 9; ++row)
			for (int col = 0; col < 5; ++col)
				tableWrong += d3d8shim::glyphPixel(uint32_t(ch), col, row) != fontPixel(ch, col, row);
	check(tableWrong == 0, "every glyph ' ' to '~' pixel for pixel against the reference table (" + std::to_string(tableWrong) + " wrong)");
	check(outside == 0, "every glyph ' ' to '~' stays in its box, the advance by the cell (OPAQUE fills just that)" +
		(outside ? ": first outside " + first : std::string()));
	check(alpha == 0, "a 32-bit section's fourth byte is 0 where text or background is drawn");
	check(empty == 0 && faint == 0, "every glyph but the space is drawn, each with pixels at three quarters' coverage or more");
	check(grey > 0, "edges are grey (area coverage, as ANTIALIASED_QUALITY): white text's partial pixels are equal in B, G and R");
	// 'A' (".###. #...# #...# #...# ##### #...# #...#"): the baseline at 15,
	// rows of 16 x 1467 / 2048 / 7 = 1.64 pixels from 15 - 7 x 1.64 = 3.5;
	// its five columns over 0.82 x 11 = 9 pixels from 1. The bar (glyph row 4,
	// pixels 10.1-11.7, most of 10) crosses the middle (x 5), the row above
	// (8.4-10.1) does not; the top (row 0, 3.5-5.1) has the middle, not the
	// sides.
	const wchar_t A = L'A';
	std::memset(d.bits, 0x55, size_t(d.stride) * 22);
	ExtTextOutW(dc, 0, 0, 0, nullptr, &A, 1, nullptr);
	std::string rows;
	for (int y = 0; y < 18; ++y)
	{
		for (int x = 0; x < 11; ++x)
			rows += pixel(d, x, y)[0] >= 192 ? '#' : pixel(d, x, y)[0] > 0 ? '+' : '.';
		rows += ' ';
	}
	const bool shape = pixel(d, 5, 10)[0] >= 192 && pixel(d, 5, 9)[0] == 0 && pixel(d, 5, 4)[0] >= 192 && pixel(d, 1, 4)[0] < 64
		&& pixel(d, 1, 12)[0] >= 192 && pixel(d, 9, 12)[0] >= 128 && pixel(d, 5, 2)[0] == 0 && pixel(d, 5, 16)[0] == 0;
	check(shape, "'A' where its rows fall: the bar across the middle, the gap above it, the apex, the legs, nothing above or below: " + rows);
	// Bold covers more than regular ('B', the same advance in both).
	const wchar_t B = L'B';
	const auto ink = [&](HFONT f) {
		SelectObject(dc, f);
		std::memset(d.bits, 0x55, size_t(d.stride) * 22);
		ExtTextOutW(dc, 0, 0, 0, nullptr, &B, 1, nullptr);
		long sum = 0;
		for (int y = 0; y < 18; ++y)
			for (int x = 0; x < 24; ++x)
				sum += pixel(d, x, y)[0] == 0x55 ? 0 : pixel(d, x, y)[0];
		return sum;
	};
	const long regularInk = ink(font), boldInk = ink(bold);
	check(boldInk > regularInk * 5 / 4, "bold 'B' is heavier (simulated bold): " + std::to_string(boldInk) + " vs " + std::to_string(regularInk));
	// A bottom-up 24-bit section holds the same rows, the first in memory the bottom one.
	SelectObject(dc, font);
	std::memset(d.bits, 0x55, size_t(d.stride) * 22);
	ExtTextOutW(dc, 0, 0, 0, nullptr, &B, 1, nullptr);
	Dib up = makeDib(24, 22, 24);
	SelectObject(dc, up.bitmap);
	std::memset(up.bits, 0x55, size_t(up.stride) * 22);
	ExtTextOutW(dc, 0, 0, 0, nullptr, &B, 1, nullptr);
	bool upOk = true;
	for (int y = 0; y < 22; ++y)
		for (int x = 0; x < 24; ++x)
		{
			const uint8_t *q = up.bits + (21 - y) * up.stride + x * 3;
			upOk = upOk && q[0] == pixel(d, x, y)[0] && q[1] == pixel(d, x, y)[1] && q[2] == pixel(d, x, y)[2];
		}
	check(upOk, "a bottom-up section: row y at memory row height - 1 - y, the same pixels as top-down");
	SelectObject(dc, oldBitmap);
	SelectObject(dc, oldFont);
	DeleteObject(d.bitmap);
	DeleteObject(up.bitmap);
	DeleteObject(font);
	DeleteObject(bold);
	DeleteObject(cell);
	DeleteObject(narrow);
	DeleteDC(dc);
	check(d3d8shim::gdiObjectCount() == objectsBefore, "gdiExact frees what it made");
}


void gdi()
{
	const uint32_t objectsBefore = d3d8shim::gdiObjectCount();
	const HDC screen = GetDC(nullptr);
	check(screen != nullptr, "GetDC(null): the screen");
	check(GetDC(reinterpret_cast<HWND>(uintptr_t(0x7))) == nullptr, "GetDC of an unknown window fails");
	// FontCharsClass::Create_GDI_Font's sequence, at a 9-pixel character height.
	const HFONT font = CreateFontA(-9, 0, 0, 0, FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		ANTIALIASED_QUALITY, VARIABLE_PITCH, "Arial");
	const HDC dc = CreateCompatibleDC(screen);
	check(font && dc, "CreateFont, CreateCompatibleDC");
	const HGDIOBJ oldFont = SelectObject(dc, font);
	check(oldFont != nullptr, "SelectObject returns the DC's stock font");
	TEXTMETRICA tm = {};
	check(GetTextMetricsA(dc, &tm) && tm.tmHeight == 10 && tm.tmAscent == 8 && tm.tmDescent == 2 && tm.tmInternalLeading == 1
		&& tm.tmMaxCharWidth == 9 && tm.tmAveCharWidth == 4 && tm.tmOverhang == 0 && tm.tmWeight == FW_NORMAL,
		"Arial's metrics at a 9-pixel em: cell 10 (ascent 8, descent 2, leading 1), average width 4, widest 9");
	BITMAPINFOHEADER bi = {};
	bi.biSize = sizeof(bi);
	bi.biWidth = 13;	// a 39-byte row padded to 40
	bi.biHeight = -10;	// top-down
	bi.biPlanes = 1;
	bi.biBitCount = 24;
	bi.biCompression = BI_RGB;
	uint8_t *bits = nullptr;
	const HBITMAP bmp = CreateDIBSection(screen, reinterpret_cast<const BITMAPINFO *>(&bi), DIB_RGB_COLORS, reinterpret_cast<void **>(&bits), nullptr, 0);
	check(bmp && bits, "CreateDIBSection: a top-down 24-bit section");
	check(ReleaseDC(nullptr, screen) == 1, "ReleaseDC");
	const HGDIOBJ oldBitmap = SelectObject(dc, bmp);
	check(oldBitmap != nullptr, "SelectObject returns the DC's stock bitmap");
	check(SetBkColor(dc, RGB(0, 0, 0)) == RGB(255, 255, 255) && SetTextColor(dc, RGB(255, 255, 255)) == RGB(0, 0, 0),
		"SetBkColor / SetTextColor return the previous colours (white, black)");
	// Store_GDI_Char: ExtTextOutW with ETO_OPAQUE over the whole bitmap, then
	// the extent; 'W' is drawn one column to the right.
	std::memset(bits, 0x77, 40 * 10);
	const RECT all = { 0, 0, 13, 10 };
	const wchar_t A = L'A';
	check(ExtTextOutW(dc, 1, 0, ETO_OPAQUE, &all, &A, 1, nullptr), "ExtTextOutW");
	// 'A' advances 667 / 1000 x 9 = 6 pixels: drawn in columns 1-6 only.
	int inside = 0, outsideAdvance = 0;
	for (int y = 0; y < 10; ++y)
		for (int x = 0; x < 13; ++x)
		{
			const uint8_t *p = bits + y * 40 + x * 3;
			if (x >= 1 && x < 7)
				inside += p[0] >= 192 && p[0] == p[1] && p[1] == p[2];
			else
				outsideAdvance += p[0] != 0 || p[1] != 0 || p[2] != 0;
		}
	std::string drawn;
	for (int y = 0; y < 10; ++y)
	{
		for (int x = 0; x < 13; ++x)
			drawn += bits[y * 40 + x * 3] >= 192 ? '#' : bits[y * 40 + x * 3] > 0 ? '+' : '.';
		drawn += ' ';
	}
	check(inside >= 8 && outsideAdvance == 0, "'A' is drawn white in its advance (columns 1-6) on the opaque black background, nothing beside it: "
		+ drawn);
	check(bits[39] == 0x77, "the row's padding byte is not written");
	SIZE ext = {};
	check(GetTextExtentPoint32W(dc, &A, 1, &ext) && ext.cx == 6 && ext.cy == 10, "GetTextExtentPoint32W: one advance, the cell height");
	const wchar_t two[2] = { L'i', 0x263a };
	check(GetTextExtentPoint32W(dc, two, 2, &ext) && ext.cx == 7, "i advances 2, a character outside the font a digit's 5 (the box)");
	// Colours: text red on blue, transparent background, clipped to a rectangle.
	std::memset(bits, 0, 40 * 10);
	SetTextColor(dc, RGB(255, 0, 0));
	SetBkColor(dc, RGB(0, 0, 255));
	check(SetBkMode(dc, TRANSPARENT) == OPAQUE, "SetBkMode returns OPAQUE, the default");
	const RECT clip = { 0, 0, 3, 10 };
	check(ExtTextOutW(dc, 0, 0, ETO_CLIPPED, &clip, &A, 1, nullptr), "ExtTextOutW, clipped and transparent");
	bool clipped = true;
	int red = 0;
	for (int y = 0; y < 10; ++y)
		for (int x = 0; x < 13; ++x)
		{
			const uint8_t *p = bits + y * 40 + x * 3;
			// BGR: red is the third byte; the background (0) stays where no text is.
			clipped = clipped && p[0] == 0 && p[1] == 0 && (x < 3 || p[2] == 0);
			red += p[2] != 0;
		}
	clipped = clipped && red > 0;
	check(clipped, "TRANSPARENT leaves the background, ETO_CLIPPED clips, colours land as BGR");
	// Scale and bold: a 20-pixel cell (scale 2) at bold weight.
	const HFONT bold = CreateFontA(20, 0, 0, 0, FW_BOLD, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
	SelectObject(dc, bold);
	check(GetTextMetricsA(dc, &tm) && tm.tmHeight == 20 && tm.tmAscent == 16 && tm.tmMaxCharWidth == 18 && tm.tmWeight == FW_BOLD,
		"a 20-pixel bold cell: the 18-pixel em (ascent 16), Arial Bold's widest 975 / 1000 x 18");
	const HFONT narrow = CreateFontA(-18, 6, 0, 0, FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Generals");
	SelectObject(dc, narrow);
	check(GetTextMetricsA(dc, &tm) && tm.tmHeight == 20 && tm.tmAveCharWidth == 6, "a width asked for is the average width, the height apart");
	// Lifetimes.
	check(!DeleteObject(narrow), "a font selected into a DC is not deleted");
	check(SelectObject(dc, oldFont) == reinterpret_cast<HGDIOBJ>(narrow) && DeleteObject(narrow) && DeleteObject(bold), "deleted once deselected");
	check(!DeleteObject(bmp) && SelectObject(dc, oldBitmap) == reinterpret_cast<HGDIOBJ>(bmp) && DeleteObject(bmp), "the same for the bitmap");
	check(DeleteObject(font) && !DeleteObject(font), "a deleted object is no longer a handle");
	check(DeleteObject(oldFont), "deleting a stock object succeeds and does nothing");
	check(DeleteDC(dc) && !DeleteDC(dc), "DeleteDC");
	check(ExtTextOutW(dc, 0, 0, 0, nullptr, &A, 1, nullptr) == FALSE && SetBkColor(dc, 0) == 0xFFFFFFFF, "a deleted DC fails");
	BITMAPINFOHEADER bad = bi;
	bad.biBitCount = 8;
	void *none = reinterpret_cast<void *>(1);
	check(!CreateDIBSection(nullptr, reinterpret_cast<const BITMAPINFO *>(&bad), DIB_RGB_COLORS, &none, nullptr, 0) && none == nullptr,
		"an 8-bit DIB section is refused and its bits pointer nulled");
	check(d3d8shim::gdiObjectCount() == objectsBefore, "every GDI object made here is gone");

	// The gamma ramp (DX8Wrapper::Set_Gamma without device gamma).
	uint16_t ramp[3][256];
	uint32_t sets = 0;
	d3d8shim::deviceGammaRamp(ramp, &sets);
	check(sets == 0 && ramp[0][0] == 0 && ramp[1][128] == 128 * 257 && ramp[2][255] == 65535, "the gamma ramp starts as the identity");
	for (int c = 0; c < 3; ++c)
		for (int i = 0; i < 256; ++i)
			ramp[c][i] = uint16_t(i * 100 + c);
	const HWND desktop = GetDesktopWindow();
	const HDC ddc = GetDC(desktop);
	check(!SetDeviceGammaRamp(ddc, nullptr), "SetDeviceGammaRamp needs a ramp");
	check(SetDeviceGammaRamp(ddc, ramp), "SetDeviceGammaRamp on the desktop's DC");
	check(ReleaseDC(desktop, ddc) == 1, "ReleaseDC of the desktop's DC");
	uint16_t back[3][256];
	d3d8shim::deviceGammaRamp(back, &sets);
	check(sets == 1 && back[2][255] == uint16_t(255 * 100 + 2) && back[0][1] == 100, "the ramp is kept as set");
}

uint32_t u32(const std::vector<uint8_t> &f, size_t at)
{
	return at + 4 <= f.size() ? uint32_t(f[at]) | uint32_t(f[at + 1]) << 8 | uint32_t(f[at + 2]) << 16 | uint32_t(f[at + 3]) << 24 : 0;
}

void avi(const std::string &dir)
{
	const std::string path = dir + "/capture0.AVI";
	PAVIFILE file = nullptr;
	AVIFileInit();
	check(AVIFileOpenA(&file, path.c_str(), OF_READ, nullptr) != 0 && file == nullptr, "AVIFileOpen for reading is unsupported");
	check(AVIFileOpenA(&file, path.c_str(), OF_WRITE | OF_CREATE, nullptr) == 0 && file, "AVIFileOpen creates");
	AVISTREAMINFOA info = {};
	info.fccType = streamtypeVIDEO;
	info.fccHandler = mmioFOURCC('M', 'S', 'V', 'C');
	info.dwScale = 2;	// 25 frames a second as 50 / 2: the frame time uses both
	info.dwRate = 50;
	SetRect(&info.rcFrame, 0, 0, 3, 2);
	PAVISTREAM stream = nullptr;
	check(AVIFileCreateStreamA(file, &stream, &info) == 0 && stream, "AVIFileCreateStream");
	PAVISTREAM second = nullptr;
	check(AVIFileCreateStreamA(file, &second, &info) != 0 && !second, "one stream a file");
	BITMAPINFOHEADER bi = {};
	bi.biSize = sizeof(bi);
	bi.biWidth = 3;
	bi.biHeight = 2;
	bi.biPlanes = 1;
	bi.biBitCount = 24;
	bi.biSizeImage = 12 * 2;	// rows padded to 4 bytes
	check(AVIStreamWrite(stream, 0, 1, &bi, 4, AVIIF_KEYFRAME, nullptr, nullptr) != 0, "no frame before the format");
	check(AVIStreamSetFormat(stream, 0, &bi, sizeof(bi)) == 0, "AVIStreamSetFormat");
	uint8_t frame[24];
	LONG samples = -1, bytes = -1;
	for (int i = 0; i < 2; ++i)
	{
		std::memset(frame, 0x10 + i, sizeof(frame));
		check(AVIStreamWrite(stream, i, 1, frame, sizeof(frame), AVIIF_KEYFRAME, &samples, &bytes) == 0 && samples == 1 && bytes == 24,
			"AVIStreamWrite of frame " + std::to_string(i));
	}
	check(AVIStreamWrite(stream, 5, 1, frame, sizeof(frame), 0, nullptr, nullptr) != 0, "frames are written in order");
	AVIStreamRelease(stream);
	AVIFileRelease(file);
	AVIFileExit();

	std::vector<uint8_t> f;
	if (FILE *in = std::fopen(path.c_str(), "rb"))
	{
		uint8_t b[4096];
		size_t n;
		while ((n = std::fread(b, 1, sizeof(b), in)) > 0)
			f.insert(f.end(), b, b + n);
		std::fclose(in);
	}
	// RIFF(4+4+4) LIST hdrl(12) avih(8+56) LIST strl(12) strh(8+56) strf(8+40)
	// LIST movi(12) 2 x 00db(8+24) idx1(8+32): 12 + 12 + 64 + 12 + 64 + 48 + 12 + 64 + 40.
	const size_t moviList = 12 + 12 + 64 + 12 + 64 + 48;
	check(f.size() == moviList + 12 + 64 + 40, "the file's size: " + std::to_string(f.size()));
	check(std::memcmp(f.data(), "RIFF", 4) == 0 && u32(f, 4) == f.size() - 8 && std::memcmp(&f[8], "AVI ", 4) == 0, "RIFF 'AVI ' and its size");
	check(std::memcmp(&f[24], "avih", 4) == 0 && u32(f, 32) == 40000 && u32(f, 48) == 2 && u32(f, 56) == 1 && u32(f, 60) == 24
		&& u32(f, 64) == 3 && u32(f, 68) == 2, "avih: 40000 us a frame, 2 frames, 1 stream, the largest frame, 3x2");
	const size_t strh = 12 + 12 + 64 + 12;
	check(std::memcmp(&f[strh], "strh", 4) == 0 && std::memcmp(&f[strh + 8], "vids", 4) == 0 && u32(f, strh + 8 + 20) == 2 && u32(f, strh + 8 + 24) == 50
		&& u32(f, strh + 8 + 32) == 2, "strh: vids, scale 2 and rate 50, length 2");
	check(std::memcmp(&f[strh + 64], "strf", 4) == 0 && u32(f, strh + 64 + 4) == 40 && u32(f, strh + 64 + 8 + 4) == 3, "strf: the BITMAPINFOHEADER");
	check(std::memcmp(&f[moviList], "LIST", 4) == 0 && u32(f, moviList + 4) == 4 + 64 && std::memcmp(&f[moviList + 8], "movi", 4) == 0
		&& std::memcmp(&f[moviList + 12], "00db", 4) == 0 && u32(f, moviList + 16) == 24 && f[moviList + 20] == 0x10
		&& f[moviList + 12 + 32 + 8] == 0x11, "movi: two '00db' chunks with the frames' bytes");
	const size_t idx = moviList + 12 + 64;
	check(std::memcmp(&f[idx], "idx1", 4) == 0 && u32(f, idx + 4) == 32 && u32(f, idx + 8 + 8) == 4 && u32(f, idx + 8 + 12) == 24
		&& u32(f, idx + 8 + 16 + 8) == 4 + 32 && u32(f, idx + 8 + 4) == AVIIF_KEYFRAME, "idx1: offsets from 'movi', sizes, key frames");
}

std::vector<uint8_t> readFile(const std::string &path)
{
	std::vector<uint8_t> f;
	if (FILE *in = std::fopen(path.c_str(), "rb"))
	{
		uint8_t b[4096];
		size_t n;
		while ((n = std::fread(b, 1, sizeof(b), in)) > 0)
			f.insert(f.end(), b, b + n);
		std::fclose(in);
	}
	return f;
}

/// Opens PATH and its video stream (3 x 2, 24-bit) the way FrameGrabClass does.
bool openCapture(const std::string &path, PAVIFILE &file, PAVISTREAM &stream)
{
	file = nullptr;
	stream = nullptr;
	if (AVIFileOpenA(&file, path.c_str(), OF_WRITE | OF_CREATE, nullptr) != 0 || !file)
		return false;
	AVISTREAMINFOA info = {};
	info.fccType = streamtypeVIDEO;
	info.dwScale = 1;
	info.dwRate = 30;
	SetRect(&info.rcFrame, 0, 0, 3, 2);
	BITMAPINFOHEADER bi = {};
	bi.biSize = sizeof(bi);
	bi.biWidth = 3;
	bi.biHeight = 2;
	bi.biPlanes = 1;
	bi.biBitCount = 24;
	bi.biSizeImage = 24;
	return AVIFileCreateStreamA(file, &stream, &info) == 0 && AVIStreamSetFormat(stream, 0, &bi, sizeof(bi)) == 0;
}

/// The batch 35 review's findings on the AVI writer: release order, links
/// and existing files at the name, the 4 GiB limit.
void aviLifetimes(const std::string &dir)
{
	AVIFileInit();
	uint8_t frame[24] = {};
	PAVIFILE file = nullptr;
	PAVISTREAM stream = nullptr;
	std::vector<uint8_t> f;
	// A link at the name: replaced by a new file; its target untouched.
	const std::string target = dir + "/target.txt";
	const std::string link = dir + "/link0.AVI";
	if (FILE *t = std::fopen(target.c_str(), "wb"))
	{
		std::fputs("untouched\n", t);
		std::fclose(t);
	}
	::symlink(target.c_str(), link.c_str());
	check(openCapture(link, file, stream), "AVIFileOpen over a link");
	AVIStreamRelease(stream);
	AVIFileRelease(file);
	struct stat st;
	f = readFile(target);
	check(std::string(f.begin(), f.end()) == "untouched\n", "the link's target is not written");
	check(::lstat(link.c_str(), &st) == 0 && S_ISREG(st.st_mode) && readFile(link).size() > 64 && std::memcmp(readFile(link).data(), "RIFF", 4) == 0,
		"the link is replaced by a new file");
	// An existing file: replaced; a directory: refused.
	const std::string existing = dir + "/existing.AVI";
	if (FILE *t = std::fopen(existing.c_str(), "wb"))
	{
		std::fputs(std::string(4096, 'x').c_str(), t);
		std::fclose(t);
	}
	check(openCapture(existing, file, stream), "AVIFileOpen over an existing file");
	AVIStreamRelease(stream);
	AVIFileRelease(file);
	f = readFile(existing);
	check(f.size() > 64 && f.size() < 4096 && std::memcmp(f.data(), "RIFF", 4) == 0 && u32(f, 48) == 0, "the existing file is replaced");
	const std::string directory = dir + "/directory.AVI";
	::mkdir(directory.c_str(), 0700);
	file = nullptr;
	check(AVIFileOpenA(&file, directory.c_str(), OF_WRITE | OF_CREATE, nullptr) != 0 && !file && ::stat(directory.c_str(), &st) == 0 && S_ISDIR(st.st_mode),
		"a directory at the name is refused");
	// 32-bit sizes: a frame past the limit is refused, the file stays valid.
	// (The limit lowered to two frames' worth: header 224, 2 chunks of 32, index 8 + 32.)
	const uint64_t old = d3d8shim::setAviSizeLimit(224 + 64 + 8 + 32);
	const std::string big = dir + "/limit.AVI";
	check(openCapture(big, file, stream), "open a capture under a lowered size limit");
	check(AVIStreamWrite(stream, 0, 1, frame, 24, AVIIF_KEYFRAME, nullptr, nullptr) == 0
			&& AVIStreamWrite(stream, 1, 1, frame, 24, AVIIF_KEYFRAME, nullptr, nullptr) == 0,
		"two frames within the limit");
	check(AVIStreamWrite(stream, 2, 1, frame, 24, AVIIF_KEYFRAME, nullptr, nullptr) != 0, "the third would pass it: refused");
	AVIStreamRelease(stream);
	AVIFileRelease(file);
	d3d8shim::setAviSizeLimit(old);
	f = readFile(big);
	check(f.size() == 224 + 64 + 8 + 32 && u32(f, 4) == f.size() - 8 && u32(f, 48) == 2, "the file is valid at the limit, with its two frames");
	check(d3d8shim::setAviSizeLimit(uint64_t(1) << 40) == 0xffffffffu && d3d8shim::setAviSizeLimit(0xffffffffu) == 0xffffffffu,
		"the limit is 4 GiB - 1 and never more");
	// The file released before its stream (FrameGrabClass releases the stream
	// first; AVIFile allows either): the stream holds the file.
	const std::string order = dir + "/order.AVI";
	check(openCapture(order, file, stream), "open a capture");
	check(AVIStreamWrite(stream, 0, 1, frame, 24, AVIIF_KEYFRAME, nullptr, nullptr) == 0, "a frame");
	check(AVIFileRelease(file) == 1, "AVIFileRelease with the stream alive: one reference left (the stream's)");
	f = readFile(order);
	check(f.size() < 8 || u32(f, 4) == 0, "the file is not finished while its stream lives");
	check(AVIStreamWrite(stream, 1, 1, frame, 24, AVIIF_KEYFRAME, nullptr, nullptr) == 0, "the stream still writes");
	check(AVIStreamRelease(stream) == 0, "AVIStreamRelease: the last reference");
	f = readFile(order);
	check(f.size() > 64 && u32(f, 4) == f.size() - 8 && u32(f, 48) == 2, "then it is finished: RIFF size, 2 frames");
	AVIFileExit();
}

} // namespace

/// The review of batch 39 (39b): fixed-pitch faces, extents a 32-bit LONG
/// cannot hold, characters of a signed 32-bit wchar_t.
void gdiLimits()
{
	const uint32_t objectsBefore = d3d8shim::gdiObjectCount();
	const HDC dc = CreateCompatibleDC(nullptr);
	SIZE ext = {};
	const auto extent = [&](const wchar_t *text, int count) {
		ext.cx = ext.cy = -1;
		return GetTextExtentPoint32W(dc, text, count, &ext);
	};
	// Courier and FixedSys (Courier: InGameUI.cpp's military captions and
	// GraphDraw.cpp's graph text; FixedSys: W3DDisplay.cpp's debug and
	// benchmark text) are fixed-pitch faces: every character
	// advances 600 thousandths of the em (Courier New's 1229 of 2048), not
	// Arial's proportional widths; GDI reports a fixed pitch (TMPF_FIXED_PITCH
	// clear: its inverted sense) and the family FF_MODERN.
	for (const char *face : { "Courier", "Courier New", "FixedSys", "courier new" })
	{
		const HFONT mono = CreateFontA(-1000, 0, 0, 0, FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, face);
		const HGDIOBJ old = SelectObject(dc, mono);
		int wrong = 0;
		for (int ch = 0x20; ch < 0x7f; ++ch)
		{
			const wchar_t one = wchar_t(ch);
			wrong += !(extent(&one, 1) && ext.cx == 600);
		}
		TEXTMETRICA tm = {};
		check(wrong == 0 && GetTextMetricsA(dc, &tm) && tm.tmAveCharWidth == 600 && tm.tmMaxCharWidth == 600
				&& (tm.tmPitchAndFamily & 1) == 0 && (tm.tmPitchAndFamily & 0xF0) == 0x30,
			std::string(face) + ": every character advances 600 of a 1000-pixel em (" + std::to_string(wrong)
				+ " wrong), average and widest 600, a fixed pitch, FF_MODERN");
		SelectObject(dc, old);
		DeleteObject(mono);
	}
	{
		// The engine's Courier 10 point (a 13-pixel em): 8 pixels a character.
		const HFONT mono = CreateFontA(-13, 0, 0, 0, FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Courier");
		const HGDIOBJ old = SelectObject(dc, mono);
		const BOOL got = extent(L"iWm", 3);
		check(got && ext.cx == 24, "Courier at a 13-pixel em: \"iWm\" 24 pixels, 8 each (" + std::to_string(ext.cx) + ")");
		SelectObject(dc, old);
		DeleteObject(mono);
	}
	// An extent a LONG cannot hold (Astra's probe: the largest font, a
	// 4096-pixel average width, 600000 'W' of 3867 pixels): the call fails
	// (before 39b the sum overflowed an int: undefined, -2147483648 + ...).
	const HFONT huge = CreateFontA(-2048, 4096, 0, 0, FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
	const HGDIOBJ oldFont = SelectObject(dc, huge);
	std::wstring many(600000, L'W');
	check(!extent(many.data(), int(many.size())), "GetTextExtentPoint32W fails for an extent above 2^31 - 1 pixels (600000 'W')");
	many.resize(500000);	// 1933500000 pixels: representable, exact
	const BOOL summed = extent(many.data(), int(many.size()));
	check(summed && ext.cx == 1933500000,
		"GetTextExtentPoint32W sums 500000 'W' of 3867 pixels exactly (" + std::to_string(ext.cx) + ")");
	// Drawing the same into a small bitmap: nothing beyond it is touched or
	// computed out of range; the first glyph lands.
	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	info.bmiHeader.biWidth = 64;
	info.bmiHeader.biHeight = -32;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 24;
	info.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
	const HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
	SetBkMode(dc, OPAQUE);
	SetBkColor(dc, RGB(0, 0, 0));
	SetTextColor(dc, RGB(255, 255, 255));
	many.resize(600000);
	const BOOL drew = ExtTextOutW(dc, 0, 0, 0, nullptr, many.data(), UINT(many.size()), nullptr);
	// Pens beyond the int range (a pen summed in an int wraps around onto
	// the bitmap): nothing drawn.
	std::memset(bits, 0, size_t(64 * 3 + 0) * 32);
	SetBkMode(dc, TRANSPARENT);
	// (A 16-pixel em: a glyph a wrapped pen put at the left edge would show.)
	const HFONT small = CreateFontA(-16, 0, 0, 0, FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
	SelectObject(dc, small);
	std::vector<INT> dx(3, INT_MAX);
	const BOOL drewDx = ExtTextOutW(dc, INT_MAX - 10, 0, 0, nullptr, L"WWW", 3, dx.data());
	const BOOL drewNegative = ExtTextOutW(dc, INT_MIN + 10, 0, 0, nullptr, L"WWW", 3, nullptr);
	int touched = 0;
	for (size_t i = 0; i < size_t(64 * 3) * 32; ++i)
		touched += static_cast<const uint8_t *>(bits)[i] != 0;
	check(drew && drewDx && drewNegative && touched == 0,
		"ExtTextOutW draws text far longer than the bitmap without failing, and nothing from pens beyond the int range (" + std::to_string(touched)
			+ " bytes touched)");
	SelectObject(dc, huge);
	DeleteObject(small);
	SelectObject(dc, oldBitmap);
	DeleteObject(bitmap);
	// A signed 32-bit wchar_t's negative values (0xFFFFFFE9 is -23) are
	// characters above U+FFFF, not glyphs: the box's advance, as U+FFFD
	// (render2dsentence.cpp's shadow takes the same unsigned view).
	const HFONT plain = CreateFontA(-1000, 0, 0, 0, FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
	SelectObject(dc, plain);
	const wchar_t box = wchar_t(0xFFFD);
	const LONG boxAdvance = extent(&box, 1) ? ext.cx : -1;
	int wrongWide = 0;
	for (const uint32_t v : { 0xFFFFFFE9u, 0x80000041u, 0xFFFFFFFFu, 0x1F600u })
	{
		const wchar_t c = wchar_t(v);
		wrongWide += !(extent(&c, 1) && ext.cx == boxAdvance);
	}
	check(boxAdvance == 556 && wrongWide == 0, "0xFFFFFFE9, 0x80000041, 0xFFFFFFFF and U+1F600 advance as U+FFFD, the box (556)");
	SelectObject(dc, oldFont);
	DeleteObject(huge);
	DeleteObject(plain);
	DeleteDC(dc);
	check(d3d8shim::gdiObjectCount() == objectsBefore, "gdiLimits leaves no GDI object behind");
}

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	if (argc != 2)
	{
		std::printf("usage: native_d3d8_shim_win32_test DIR\n");
		return 2;
	}
	windows(argv[0]);
	// The GDI checks here are the bitmap font's (the fallback, and what
	// every font was before batch 41); TrueType text has its own test
	// (d3d8_shim_truetype.cpp).
	setenv("RTS_NATIVE_FONT", "bitmap", 1);
	d3d8shim::gdiFontSearchReset();
	gdi();
	gdiExact();
	gdiLimits();
	avi(argv[1]);
	aviLifetimes(argv[1]);
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
