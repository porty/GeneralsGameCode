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

// native_d3d8_shim_inject (native_d3d8_shim_test --inject): every path of the
// shim that creates something, or may allocate, run with each of its
// allocations failing in turn (alloc_inject.h). After every run:
// - the call answered D3D_OK or an out-of-memory code (E_OUTOFMEMORY,
//   D3DERR_OUTOFVIDEOMEMORY; a few paths name another code they may answer),
//   with its out pointer null when it failed, and no exception left it;
// - what it created (when it succeeded) releases to 0;
// - the device's reference count is what it was, the backend holds no
//   resource more (its memoryUsed, but for the 8 bytes per handle number the
//   software device charges for ever), Reset succeeds (no default-pool
//   resource still counted), and the device and its IDirect3D8 release to 0;
// - the whole run left no allocation live (the harness's count of operator
//   new minus delete: leaks are seen at -O2 too, not only by LeakSanitizer).
// The shim's Win32 calls (batch 35: windows, GDI objects, the AVI writer)
// keep the same rule since the merge after batch 34b: a failed allocation is
// a null handle or AVIERR_MEMORY, never an exception, and leaves no window,
// GDI object or file handle behind.

#include "alloc_inject.h"

#include "D3D8Shim/Shim.h"
#include "D3D8Shim/Window.h"
#include "d3d8.h"
#include "d3dx8.h"
#include "windows.h"
#include "vfw.h"

#include "RenderBackend/Software.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#include <fstream>
#include <functional>
#include <string>
#include <vector>

int runInjection();
int runFreshFontInjection(size_t n);
int runFreshFontScenario();
void setInjectionSelf(const char *argv0);
bool injectionSkipped();

extern char **environ;

namespace
{

using alloc_inject::Injector;

// What Injector::call returns when an exception left the call (the harness
// reports it).
const HRESULT kEscaped = HRESULT(0x8badf00dL);

int s_failed = 0;
std::string s_argv0;			///< main's argv[0] (setInjectionSelf)
bool s_freshSkipped = false;	///< freshFontScenario could not run the test again

/// This program's file, to run it again: /proc/self/exe (Linux), the
/// executable's path (macOS: _NSGetExecutablePath), else argv[0] when it
/// names a path (made absolute at start); empty when none is known.
/// RTS_INJECT_TEST_NO_PROC_EXE (tests of this function only) passes over
/// /proc/self/exe (and macOS' own way to the path) as if it did not exist.
std::string selfExecutable()
{
	if (!std::getenv("RTS_INJECT_TEST_NO_PROC_EXE") && std::filesystem::exists("/proc/self/exe"))
		return "/proc/self/exe";
#if defined(__APPLE__)
	if (!std::getenv("RTS_INJECT_TEST_NO_PROC_EXE"))
	{
		uint32_t size = 0;
		_NSGetExecutablePath(nullptr, &size);
		std::string path(size, '\0');
		if (size > 0 && _NSGetExecutablePath(path.data(), &size) == 0)
		{
			path.resize(std::strlen(path.c_str()));
			if (!path.empty())
				return path;
		}
	}
#endif
	if (s_argv0.find('/') != std::string::npos && ::access(s_argv0.c_str(), X_OK) == 0)
		return s_argv0;
	return std::string();
}


template <typename F> HRESULT api(Injector &inj, F &&f)
{
	return inj.call(std::forward<F>(f), kEscaped);
}

std::string hex(uint64_t v)
{
	char b[24];
	std::snprintf(b, sizeof(b), "0x%llx", static_cast<unsigned long long>(v));
	return b;
}

bool memoryCode(HRESULT hr)
{
	return hr == E_OUTOFMEMORY || hr == D3DERR_OUTOFVIDEOMEMORY;
}

HWND window()
{
	static int w;
	return reinterpret_cast<HWND>(&w);
}

D3DPRESENT_PARAMETERS windowed(UINT w, UINT h, D3DFORMAT depth)
{
	D3DPRESENT_PARAMETERS p;
	std::memset(&p, 0, sizeof(p));
	p.BackBufferWidth = w;
	p.BackBufferHeight = h;
	p.BackBufferFormat = D3DFMT_A8R8G8B8;
	p.BackBufferCount = 1;
	p.SwapEffect = D3DSWAPEFFECT_DISCARD;
	p.hDeviceWindow = window();
	p.Windowed = TRUE;
	p.EnableAutoDepthStencil = depth != D3DFMT_UNKNOWN;
	p.AutoDepthStencilFormat = depth;
	return p;
}

ULONG refCount(IUnknown *u)
{
	u->AddRef();
	return u->Release();
}

// The run in progress (its injected failure happened, or not yet).
Injector *s_inj = nullptr;

/// Whether HR is what a call may answer: D3D_OK, an out-of-memory code once
/// an allocation failed, or one of ALSO once an allocation failed (a code
/// the path documents for a failure it cannot tell from another). With no
/// allocation failed, only D3D_OK.
std::string expected(HRESULT hr, std::initializer_list<HRESULT> also)
{
	if (hr == kEscaped || hr == D3D_OK)
		return "";
	if (!s_inj->fired())
		return "answered " + hex(uint32_t(hr)) + " with no allocation failing";
	if (memoryCode(hr))
		return "";
	for (HRESULT a : also)
		if (hr == a)
			return "";
	return "answered " + hex(uint32_t(hr)) + ", not an out-of-memory code";
}

/// HR's outcome for an object OBJ a call created: D3D_OK with the object
/// (released here, to 0), or a failure (expected()) with OBJ null.
template <typename T> std::string created(HRESULT hr, T *&obj, std::initializer_list<HRESULT> also = {})
{
	const std::string why = expected(hr, also);
	if (!why.empty() || hr == kEscaped)
		return why;
	if (SUCCEEDED(hr))
	{
		if (!obj)
			return "D3D_OK without an object";
		const ULONG left = obj->Release();
		obj = nullptr;
		return left == 0 ? "" : "the object created releases to " + std::to_string(left) + ", not 0";
	}
	return obj ? "a failed call left its out pointer set" : "";
}

std::string answered(HRESULT hr, std::initializer_list<HRESULT> also = {})
{
	return expected(hr, also);
}

/// A device for one run (made before the call under test, unarmed) and the
/// checks of what the run left on it.
struct DeviceRun
{
	IDirect3D8 *d3d = nullptr;
	IDirect3DDevice8 *dev = nullptr;
	D3DFORMAT depth = D3DFMT_D24S8;
	ULONG refs = 0;
	uint64_t memory = 0;

	explicit DeviceRun(D3DFORMAT depthFormat = D3DFMT_D24S8) : depth(depthFormat)
	{
		d3d = Direct3DCreate8(D3D_SDK_VERSION);
		D3DPRESENT_PARAMETERS p = windowed(32, 32, depth);
		if (d3d)
			d3d->CreateDevice(0, D3DDEVTYPE_HAL, window(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &dev);
		if (dev)
		{
			refs = refCount(dev);
			memory = software()->memoryUsed();
		}
	}
	rb::SoftwareDevice *software() const { return dynamic_cast<rb::SoftwareDevice *>(d3d8shim::backendOf(dev)); }
	/// Checks and releases; WHY is the run's own verdict so far.
	std::string close(std::string why)
	{
		if (!dev)
		{
			if (d3d)
				d3d->Release();
			return "the device could not be created";
		}
		const ULONG now = refCount(dev);
		if (why.empty() && now != refs)
			why = "the device's reference count is " + std::to_string(now) + ", was " + std::to_string(refs);
		// Reset to the parameters the device was made with: refused while a
		// default-pool resource is still counted; afterwards the backend holds
		// what it held after the creation (a reset that gained a depth buffer
		// drops it again).
		D3DPRESENT_PARAMETERS p = windowed(32, 32, depth);
		const HRESULT reset = dev->Reset(&p);
		if (why.empty() && reset != D3D_OK)
			why = "Reset afterwards answers " + hex(uint32_t(reset)) + " (a resource still counted)";
		// The software device charges 8 bytes per handle number ever issued;
		// a resource left behind charges far more (its storage and records).
		const uint64_t used = software()->memoryUsed();
		if (why.empty() && used > memory + 256)
			why = "the backend holds " + std::to_string(used - memory) + " bytes more (a resource left behind)";
		const ULONG devLeft = dev->Release();
		const ULONG d3dLeft = d3d->Release();
		if (why.empty() && (devLeft != 0 || d3dLeft != 0))
			why = "the device and IDirect3D8 release to " + std::to_string(devLeft) + " and " + std::to_string(d3dLeft);
		return why;
	}
};

using Scenario = std::function<std::string(Injector &)>;

/// MINPOINTS: the fewest allocations the scenario's calls must make (fewer:
/// what it means to fail is not reached).
void run(const std::string &name, const Scenario &scenario, size_t minPoints = 1)
{
	const alloc_inject::Outcome o = alloc_inject::injectEach([&](Injector &inj) {
		s_inj = &inj;
		return scenario(inj);
	});
	const bool ok = o.failedRuns == 0 && o.points >= minPoints;
	std::string line = name + ": " + std::to_string(o.points) + " allocation(s), each failed in turn";
	if (o.points == 0)
		line += ": FAIL: no allocation to fail (the scenario tests nothing)";
	else if (o.points < minPoints)
		line += ": FAIL: fewer than " + std::to_string(minPoints) + " (the allocations meant are not reached)";
	if (o.failedRuns)
		line += ": " + std::to_string(o.failedRuns) + " run(s) broke, first with allocation " + std::to_string(o.first)
			+ " failing: " + o.why;
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", line.c_str());
	if (!ok)
		++s_failed;
}

/// A device scenario: BODY runs the call(s) under test on a fresh device.
void onDevice(const std::string &name, const std::function<std::string(Injector &, IDirect3DDevice8 *)> &body,
	D3DFORMAT depth = D3DFMT_D24S8)
{
	run(name, [&](Injector &inj) {
		DeviceRun d(depth);
		std::string why = d.dev ? body(inj, d.dev) : std::string();
		return d.close(why);
	});
}

std::string writeFile(const std::string &name, const std::vector<uint8_t> &bytes)
{
	std::filesystem::create_directories("d3d8_shim_files");
	const std::string path = "d3d8_shim_files/" + name;
	std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
	return path;
}

void put32(std::vector<uint8_t> &v, size_t at, uint32_t x)
{
	for (int i = 0; i < 4; ++i)
		v[at + size_t(i)] = uint8_t(x >> (8 * i));
}

/// An 8 x 8 DXT1 .dds with its 4 levels.
std::vector<uint8_t> ddsFile()
{
	std::vector<uint8_t> f(128, 0);
	std::memcpy(f.data(), "DDS ", 4);
	put32(f, 4, 124);
	put32(f, 8, 0x21007);
	put32(f, 12, 8);
	put32(f, 16, 8);
	put32(f, 28, 4);
	put32(f, 76, 32);
	put32(f, 80, 0x4);
	put32(f, 84, MAKEFOURCC('D', 'X', 'T', '1'));
	for (int b = 0; b < 7; ++b)
	{
		const uint8_t block[8] = { uint8_t(b * 31), 0xf8, uint8_t(b * 31), 0xf8, 0, 0x55, 0xaa, 0xff };
		f.insert(f.end(), block, block + 8);
	}
	return f;
}

/// A 4 x 4 run-length 32-bit .tga (two packets).
std::vector<uint8_t> tgaFile()
{
	std::vector<uint8_t> f(18, 0);
	f[2] = 10;
	f[12] = 4;
	f[14] = 4;
	f[16] = 32;
	f[17] = 8;
	const uint8_t packets[] = { 0x87, 0x10, 0x20, 0x30, 0xff, 0x87, 0x40, 0x50, 0x60, 0x80 };
	f.insert(f.end(), packets, packets + sizeof(packets));
	return f;
}

const char *kShaders[] = {
	// W3DWater's trapezoid water shader (ps.1.1).
	"ps.1.1\n tex t0\n tex t1\n tex t2\n tex t3\n mul r0,v0,t0\n mad r0.rgb, t1, t2, r0\n mul r0.rgb, r0, t3\n",
	// ps.1.4 phases, constants, a modifier.
	"ps.1.4\n def c0, 1.0, 0.5, 0.25, 0.0\n texld r0, t0\n texcrd r1.rgb, t1\n phase\n texld r2, r1\n"
	" mul_x2 r0, r0, r2\n add_sat r0.rgb, r0, c0\n",
	// A vertex shader.
	"vs.1.1\n dp4 oPos.x, v0, c0\n dp4 oPos.y, v0, c1\n dp4 oPos.z, v0, c2\n dp4 oPos.w, v0, c3\n mov oD0, v5\n",
	// Refused: the error buffer is made.
	"ps.1.1\n mov r9, t0\n",
};

} // namespace

// --- The shim's Win32 calls (batch 35) ------------------------------------------

/// A GDI scenario: no GDI object is left whatever failed.
std::string gdiLeft(uint32_t before, std::string why)
{
	if (why.empty() && d3d8shim::gdiObjectCount() != before)
		why = "GDI objects " + std::to_string(d3d8shim::gdiObjectCount()) + ", not " + std::to_string(before) + " (one left behind)";
	return why;
}

const HRESULT kAviMemory = HRESULT(0x80044067L);	// AVIERR_MEMORY

/// The first search of a fresh process (batch 41b, the review: an
/// allocation failure there escaped CreateFontA, and a failed file load kept
/// the family the bitmap font's; the font scenarios reset a search already
/// made, past its one-time state): the test run again for each allocation N,
/// the Nth inside its first two CreateFontA calls (regular, bold) failing
/// (runFreshFontInjection). Batch 41c (the review of 41b): the program run
/// again as selfExecutable() finds it, not /proc/self/exe alone (none on
/// macOS); a skip when it cannot be found.
void freshFontScenario()
{
	size_t points = 0, broke = 0, firstBroke = 0;
	std::string firstWhy;
	const std::string self = selfExecutable();
	const bool spawnable = !self.empty();
	for (size_t n = 1; spawnable && n <= 4000; ++n)
	{
		const std::string arg = std::to_string(n);
		char *argv[] = { const_cast<char *>("native_d3d8_shim_test"), const_cast<char *>("--inject-fresh-font"), const_cast<char *>(arg.c_str()),
			nullptr };
		pid_t pid = -1;
		int status = -1;
		if (posix_spawn(&pid, self.c_str(), nullptr, nullptr, argv, environ) != 0 || waitpid(pid, &status, 0) != pid)
		{
			firstWhy = "the test could not be run again";
			++broke;
			break;
		}
		if (WIFEXITED(status) && WEXITSTATUS(status) == 3)
		{
			points = n - 1;
			break;
		}
		if (!(WIFEXITED(status) && WEXITSTATUS(status) == 0) && broke++ == 0)
		{
			firstBroke = n;
			firstWhy = WIFSIGNALED(status) ? "killed by signal " + std::to_string(WTERMSIG(status)) : "exit " + std::to_string(WEXITSTATUS(status));
		}
	}
	if (!spawnable)
	{
		// (Counted as a skip of the whole test: exit 77 when nothing failed.)
		std::printf("SKIP CreateFontA's first font search in a fresh process: this test cannot run itself again (no /proc/self/exe%s, "
			"argv[0] \"%s\" names no path)\n",
#if defined(__APPLE__)
			", _NSGetExecutablePath failed",
#else
			"",
#endif
			s_argv0.c_str());
		s_freshSkipped = true;
		return;
	}
	const bool ok = broke == 0 && points > 0;
	std::printf("%s CreateFontA's first font search in a fresh process (%s run again): %zu allocation(s), each failed in turn%s\n",
		ok ? "ok  " : "FAIL", self.c_str(), points, broke ? (": " + std::to_string(broke) + " run(s) broke, first with allocation "
			+ std::to_string(firstBroke) + " failing: " + firstWhy).c_str() : points == 0 ? ": no allocation to fail" : "");
	if (!ok)
		++s_failed;
}

void runWin32()
{
	run("d3d8shim::createWindow", [](Injector &inj) {
		const HWND w = inj.call([] { return d3d8shim::createWindow(64, 32); }, HWND(nullptr));
		return w && !d3d8shim::destroyWindow(w) ? "the window is not one createWindow made" : "";
	});
	run("CreateFontA", [](Injector &inj) {
		const uint32_t before = d3d8shim::gdiObjectCount();
		const HFONT f = inj.call([] {
			return CreateFontA(-12, 0, 0, 0, FW_BOLD, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0,
				"a face name longer than any short-string buffer holds");
		}, HFONT(nullptr));
		return gdiLeft(before, f && !DeleteObject(f) ? "DeleteObject of the font failed" : "");
	});
	// The font search of batch 41 (TrueTypeFont.cpp) under injection: a
	// search started afresh inside the call (the directories listed, the
	// files' names matched, faces picked; the files were mapped by the
	// warm-up and are kept), each allocation failed in turn: no exception,
	// nothing left (a failed search is forgotten, the font falls back to the
	// bitmap font). Over RTS_NATIVE_FONT_DIR (ctest: the Liberation fonts),
	// else an empty directory (the machine's directories would make the
	// search tens of thousands of allocations).
	{
		std::string fonts;
		if (const char *dir = std::getenv("RTS_NATIVE_FONT_DIR"))
			fonts = dir;
		else
		{
			std::error_code ec;
			const std::filesystem::path empty = std::filesystem::temp_directory_path(ec) / "rts-d3d8-shim-inject-fonts";
			std::filesystem::create_directories(empty, ec);
			fonts = empty.string();
		}
		const std::string oldDir = std::getenv("RTS_NATIVE_FONT_DIR") ? std::getenv("RTS_NATIVE_FONT_DIR") : "";
		const bool hadDir = std::getenv("RTS_NATIVE_FONT_DIR") != nullptr;
		setenv("RTS_NATIVE_FONT_DIR", fonts.c_str(), 1);
		// (With fonts: the file a font of that weight gets with nothing failing.)
		const bool haveFonts = std::getenv("RTS_NATIVE_FONT_DIR") && std::filesystem::exists(fonts + "/LiberationSans-Regular.ttf");
		for (const int weight : { FW_NORMAL, FW_BOLD })
			run(weight == FW_BOLD ? "CreateFontA with a new font search, bold" : "CreateFontA with a new font search", [weight, haveFonts](Injector &inj) {
				const uint32_t before = d3d8shim::gdiObjectCount();
				d3d8shim::gdiFontSearchReset();
				const HFONT f = inj.call([weight] {
					return CreateFontA(-16, 0, 0, 0, weight, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
				}, HFONT(nullptr));
				std::string why = f && !DeleteObject(f) ? "DeleteObject of the font failed" : "";
				// The next font (nothing failing) gets the file: a failed
				// search is not kept as "no font" (batch 41b, the review).
				const HFONT again = CreateFontA(-16, 0, 0, 0, weight, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
				if (why.empty() && haveFonts && !d3d8shim::gdiFontFile(again))
					why = "the next CreateFontA gets the bitmap font: the failed search was kept";
				if (again)
					DeleteObject(again);
				// (The search's lists freed again: each run starts and ends without them.)
				d3d8shim::gdiFontSearchReset();
				return gdiLeft(before, why);
			});
		// The first search of a fresh process (batch 41b; freshFontScenario).
		freshFontScenario();
		// ExtTextOutW's TrueType glyphs (batch 41b, the review: a glyph
		// stb_truetype could not build for want of memory was drawn blank and
		// TRUE answered; the scanline of a window wider than 64 pixels was an
		// unchecked malloc): each allocation failed in turn, the answer TRUE
		// only with every pixel the call draws with nothing failing (16 and
		// 100 pixels: glyphs of one tile and of several), FALSE only when an
		// allocation failed.
		d3d8shim::gdiFontSearchReset();
		for (const int px : { 16, 100 })
		{
			const HFONT f = CreateFontA(-px, 0, 0, 0, FW_NORMAL, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Arial");
			const std::string name = "ExtTextOutW of TrueType glyphs, " + std::to_string(px) + " pixels";
			if (!d3d8shim::gdiFontFile(f))
				std::printf("ok   %s: not run (no TrueType file: RTS_NATIVE_FONT_DIR names none)\n", name.c_str());
			else
			{
				const HDC dc = CreateCompatibleDC(nullptr);
				BITMAPINFOHEADER bi = {};
				bi.biSize = sizeof(bi);
				bi.biWidth = 160;
				bi.biHeight = -120;
				bi.biPlanes = 1;
				bi.biBitCount = 24;
				uint8_t *bits = nullptr;
				const HBITMAP bm = CreateDIBSection(dc, reinterpret_cast<const BITMAPINFO *>(&bi), DIB_RGB_COLORS, reinterpret_cast<void **>(&bits), nullptr, 0);
				const HGDIOBJ oldBm = SelectObject(dc, bm), oldFont = SelectObject(dc, f);
				SetTextColor(dc, RGB(255, 255, 255));
				SetBkColor(dc, RGB(0, 0, 0));
				const size_t bytes = size_t(160 * 3) * 120;
				const RECT all = { 0, 0, 160, 120 };
				const wchar_t text[] = L"Wg\u00C5H";	// (W first: at 100 pixels its 93 columns, more than 64, all in the bitmap)
				std::memset(bits, 0, bytes);
				ExtTextOutW(dc, 2, 0, ETO_OPAQUE, &all, text, 4, nullptr);
				const std::vector<uint8_t> reference(bits, bits + bytes);
				run(name, [&](Injector &inj) {
					std::memset(bits, 0, bytes);
					const BOOL drew = inj.call([&] { return ExtTextOutW(dc, 2, 0, ETO_OPAQUE, &all, text, 4, nullptr); }, BOOL(-1));
					if (drew == BOOL(-1))
						return std::string();
					if (!drew && !s_inj->fired())
						return std::string("FALSE with no allocation failing");
					if (drew && std::memcmp(bits, reference.data(), bytes) != 0)
						return std::string("TRUE, but the pixels are not those drawn with nothing failing (a glyph left out)");
					return std::string();
				}, 12);	// stb_truetype's own allocations among them (3 or more a glyph: its outline, its flattened curves, its edges)
				SelectObject(dc, oldFont);
				SelectObject(dc, oldBm);
				DeleteObject(bm);
				DeleteDC(dc);
			}
			DeleteObject(f);
		}
		if (hadDir)
			setenv("RTS_NATIVE_FONT_DIR", oldDir.c_str(), 1);
		else
			unsetenv("RTS_NATIVE_FONT_DIR");
		d3d8shim::gdiFontSearchReset();
	}
	run("CreateCompatibleDC", [](Injector &inj) {
		const uint32_t before = d3d8shim::gdiObjectCount();
		const HDC dc = inj.call([] { return CreateCompatibleDC(nullptr); }, HDC(nullptr));
		return gdiLeft(before, dc && !DeleteDC(dc) ? "DeleteDC failed" : "");
	});
	run("GetDC of a window", [](Injector &inj) {
		const uint32_t before = d3d8shim::gdiObjectCount();
		const HWND w = d3d8shim::createWindow(64, 32);
		if (!w)
			return std::string("createWindow failed unarmed");
		const HDC dc = inj.call([w] { return GetDC(w); }, HDC(nullptr));
		std::string why = dc && ReleaseDC(w, dc) != 1 ? "ReleaseDC failed" : "";
		d3d8shim::destroyWindow(w);
		return gdiLeft(before, why);
	});
	run("CreateDIBSection", [](Injector &inj) {
		const uint32_t before = d3d8shim::gdiObjectCount();
		BITMAPINFOHEADER bi = {};
		bi.biSize = sizeof(bi);
		bi.biWidth = 16;
		bi.biHeight = -16;
		bi.biPlanes = 1;
		bi.biBitCount = 32;
		bi.biCompression = BI_RGB;
		void *bits = nullptr;
		const HBITMAP b = inj.call([&] {
			return CreateDIBSection(nullptr, reinterpret_cast<const BITMAPINFO *>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
		}, HBITMAP(nullptr));
		std::string why = !b && bits ? "a failed CreateDIBSection handed out bits" : "";
		if (b && !DeleteObject(b) && why.empty())
			why = "DeleteObject of the section failed";
		return gdiLeft(before, why);
	});
	// The AVI writer: open, stream, format, frames and the release that
	// finishes the file, each step through call(); a step that fails ends the
	// run (AVIERR_MEMORY is the only failure allowed), and what was made is
	// still released. When nothing failed the file is complete.
	for (int frames : { 1, 3 })
		run("AVIFile, " + std::to_string(frames) + " frame(s) and the finishing release", [frames](Injector &inj) {
			std::filesystem::create_directories("d3d8_shim_files");
			const std::string path = "d3d8_shim_files/inject.avi";
			PAVIFILE file = nullptr;
			PAVISTREAM stream = nullptr;
			std::string why;
			auto step = [&](const char *what, HRESULT hr) {
				if (hr != 0 && hr != kAviMemory && hr != kEscaped && why.empty())
					why = std::string(what) + " answered " + hex(uint32_t(hr)) + ", not AVIERR_MEMORY";
				return hr == 0;
			};
			bool ok = step("AVIFileOpen", api(inj, [&] { return AVIFileOpenA(&file, path.c_str(), OF_WRITE | OF_CREATE, nullptr); }));
			AVISTREAMINFOA info = {};
			info.fccType = streamtypeVIDEO;
			info.dwScale = 1;
			info.dwRate = 30;
			SetRect(&info.rcFrame, 0, 0, 4, 2);
			ok = ok && step("AVIFileCreateStream", api(inj, [&] { return AVIFileCreateStreamA(file, &stream, &info); }));
			BITMAPINFOHEADER bi = {};
			bi.biSize = sizeof(bi);
			bi.biWidth = 4;
			bi.biHeight = 2;
			bi.biPlanes = 1;
			bi.biBitCount = 32;
			ok = ok && step("AVIStreamSetFormat", api(inj, [&] { return AVIStreamSetFormat(stream, 0, &bi, sizeof(bi)); }));
			uint8_t pixels[32] = {};
			LONG written = 0;
			for (int i = 0; ok && i < frames; ++i)
				ok = step("AVIStreamWrite", api(inj, [&] { return AVIStreamWrite(stream, i, 1, pixels, sizeof(pixels), 0, &written, nullptr); }));
			if (stream)
				inj.call([&] { return AVIStreamRelease(stream); }, ULONG(0));
			if (file)
				inj.call([&] { return AVIFileRelease(file); }, ULONG(0));
			if (why.empty() && ok && !inj.fired())
			{
				std::ifstream in(path, std::ios::binary | std::ios::ate);
				const std::streamoff size = in ? std::streamoff(in.tellg()) : -1;
				// RIFF..movi (12 + 12 + 64 + 12 + 64 + 48 + 12), the frames (8 + 32
				// each), idx1 (8 + 16 each).
				const std::streamoff expected = 224 + 40 * frames + 8 + 16 * frames;
				if (size != expected)
					why = "the finished file has " + std::to_string(size) + " bytes, not " + std::to_string(expected);
			}
			return why;
		});
}

/// One run of the fresh-process scenario (runWin32; native_d3d8_shim_test
/// --inject-fresh-font N): this process's first two CreateFontA calls with
/// their Nth allocation failing, then two more with nothing failing, which
/// must get the font files (when RTS_NATIVE_FONT_DIR holds Liberation
/// Sans). Exit 0: held; 3: the calls made fewer than N allocations; 1: broke.
int runFreshFontInjection(size_t n)
{
	// (Unbuffered: LeakSanitizer ends a leaking process without flushing stdio.)
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	const char *dir = std::getenv("RTS_NATIVE_FONT_DIR");
	const bool fonts = dir && std::filesystem::exists(std::string(dir) + "/LiberationSans-Regular.ttf")
		&& std::filesystem::exists(std::string(dir) + "/LiberationSans-Bold.ttf");
	const auto make = [](int weight) {
		return CreateFontA(-16, 0, 0, 0, weight, 0, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
	};
	HFONT regular = nullptr, bold = nullptr;
	bool escaped = false;
	const bool fired = alloc_inject::injectOnce(n, [&](Injector &inj) {
		regular = inj.call([&] { return make(FW_NORMAL); }, HFONT(nullptr));
		bold = inj.call([&] { return make(FW_BOLD); }, HFONT(nullptr));
		escaped = inj.escaped();
	});
	std::string why = escaped ? "an exception left CreateFontA" : "";
	const HFONT regular2 = make(FW_NORMAL), bold2 = make(FW_BOLD);
	const auto file = [](HFONT f) {
		const char *p = d3d8shim::gdiFontFile(f);
		return std::string(p ? std::filesystem::path(p).filename().string() : "(bitmap)");
	};
	if (why.empty() && fonts && (file(regular2) != "LiberationSans-Regular.ttf" || file(bold2) != "LiberationSans-Bold.ttf"))
		why = "the next fonts get " + file(regular2) + " and " + file(bold2) + ": the failure was kept";
	for (HFONT f : { regular, bold, regular2, bold2 })
		if (f)
			DeleteObject(f);
	if (!why.empty())
		std::printf("FAIL the first font search, allocation %zu failing: %s\n", n, why.c_str());
	return !why.empty() ? 1 : fired ? 0 : 3;
}

int runInjection()
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);	// every line out before a sanitizer ends the process
	std::printf("-- every creation path with each allocation failing in turn\n");
	d3d8shim::setConfig(d3d8shim::Config());

	run("Direct3DCreate8", [](Injector &inj) {
		IDirect3D8 *d3d = inj.call([] { return Direct3DCreate8(D3D_SDK_VERSION); }, static_cast<IDirect3D8 *>(nullptr));
		return d3d && d3d->Release() != 0 ? "IDirect3D8 does not release to 0" : "";
	});
	for (D3DFORMAT depth : { D3DFMT_D24S8, D3DFMT_UNKNOWN })
		run(std::string("CreateDevice") + (depth == D3DFMT_UNKNOWN ? " (no depth buffer)" : " (automatic depth buffer)"),
			[depth](Injector &inj) {
				IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
				if (!d3d)
					return std::string("Direct3DCreate8 failed unarmed");
				IDirect3DDevice8 *dev = nullptr;
				D3DPRESENT_PARAMETERS p = windowed(32, 32, depth);
				const HRESULT hr = api(inj, [&] {
					return d3d->CreateDevice(0, D3DDEVTYPE_HAL, window(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &dev);
				});
				std::string why = created(hr, dev);
				const ULONG left = d3d->Release();
				if (why.empty() && left != 0)
					why = "IDirect3D8 releases to " + std::to_string(left) + ", not 0 (the device's reference on it left)";
				return why;
			});

	// Textures: each kind in each pool (and the default pool's dynamic and
	// render target textures).
	struct Pool
	{
		D3DPOOL pool;
		DWORD usage;
		const char *name;
	};
	const Pool pools[] = { { D3DPOOL_DEFAULT, 0, "default pool" }, { D3DPOOL_MANAGED, 0, "managed" },
		{ D3DPOOL_SYSTEMMEM, 0, "system memory" }, { D3DPOOL_DEFAULT, D3DUSAGE_DYNAMIC, "default pool, dynamic" } };
	for (const Pool &p : pools)
	{
		onDevice(std::string("CreateTexture, ") + p.name, [p](Injector &inj, IDirect3DDevice8 *dev) {
			IDirect3DTexture8 *t = nullptr;
			return created(api(inj, [&] { return dev->CreateTexture(16, 16, 0, p.usage, D3DFMT_A8R8G8B8, p.pool, &t); }), t);
		});
		onDevice(std::string("CreateCubeTexture, ") + p.name, [p](Injector &inj, IDirect3DDevice8 *dev) {
			IDirect3DCubeTexture8 *t = nullptr;
			return created(api(inj, [&] { return dev->CreateCubeTexture(8, 0, p.usage, D3DFMT_A8R8G8B8, p.pool, &t); }), t);
		});
		onDevice(std::string("CreateVolumeTexture, ") + p.name, [p](Injector &inj, IDirect3DDevice8 *dev) {
			IDirect3DVolumeTexture8 *t = nullptr;
			return created(api(inj, [&] { return dev->CreateVolumeTexture(8, 8, 4, 0, p.usage, D3DFMT_A8R8G8B8, p.pool, &t); }), t);
		});
	}
	onDevice("CreateTexture, a render target", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DTexture8 *t = nullptr;
		return created(api(inj, [&] { return dev->CreateTexture(16, 16, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t); }), t);
	});
	for (D3DPOOL pool : { D3DPOOL_DEFAULT, D3DPOOL_MANAGED, D3DPOOL_SYSTEMMEM })
	{
		const std::string in = pool == D3DPOOL_DEFAULT ? "default pool" : pool == D3DPOOL_MANAGED ? "managed" : "system memory";
		onDevice("CreateVertexBuffer, " + in, [pool](Injector &inj, IDirect3DDevice8 *dev) {
			IDirect3DVertexBuffer8 *b = nullptr;
			return created(api(inj, [&] { return dev->CreateVertexBuffer(4096, 0, D3DFVF_XYZ, pool, &b); }), b);
		});
		onDevice("CreateIndexBuffer, " + in, [pool](Injector &inj, IDirect3DDevice8 *dev) {
			IDirect3DIndexBuffer8 *b = nullptr;
			return created(api(inj, [&] { return dev->CreateIndexBuffer(4096, 0, D3DFMT_INDEX16, pool, &b); }), b);
		});
	}
	onDevice("CreateRenderTarget", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DSurface8 *s = nullptr;
		return created(api(inj, [&] { return dev->CreateRenderTarget(16, 16, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, TRUE, &s); }), s);
	});
	onDevice("CreateDepthStencilSurface", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DSurface8 *s = nullptr;
		return created(api(inj, [&] { return dev->CreateDepthStencilSurface(16, 16, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, &s); }), s);
	});
	onDevice("CreateImageSurface", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DSurface8 *s = nullptr;
		return created(api(inj, [&] { return dev->CreateImageSurface(16, 16, D3DFMT_A8R8G8B8, &s); }), s);
	});
	onDevice("CreateAdditionalSwapChain", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DSwapChain8 *c = nullptr;
		D3DPRESENT_PARAMETERS p = windowed(16, 16, D3DFMT_UNKNOWN);
		return created(api(inj, [&] { return dev->CreateAdditionalSwapChain(&p, &c); }), c);
	});
	// Reset: to the same parameters, and a device created without an
	// automatic depth surface reset to one with it. A reset the backend
	// refuses is D3DERR_INVALIDCALL (rb::Device::reset says only that it
	// failed); any failure leaves the device needing a reset that succeeds.
	for (D3DFORMAT from : { D3DFMT_D24S8, D3DFMT_UNKNOWN })
		onDevice(std::string("Reset") + (from == D3DFMT_UNKNOWN ? ", gaining an automatic depth surface" : ", the same parameters"),
			[](Injector &inj, IDirect3DDevice8 *dev) {
				D3DPRESENT_PARAMETERS p = windowed(32, 32, D3DFMT_D24S8);
				const HRESULT hr = api(inj, [&] { return dev->Reset(&p); });
				std::string why = answered(hr, { D3DERR_INVALIDCALL });
				if (why.empty() && FAILED(hr) && hr != kEscaped && dev->TestCooperativeLevel() != D3DERR_DEVICENOTRESET)
					why = "a failed Reset does not leave the device needing one";
				return why;
			}, from);
	onDevice("SetTransform, D3DTS_WORLDMATRIX(1)", [](Injector &inj, IDirect3DDevice8 *dev) {
		D3DMATRIX m = {};
		m._11 = m._22 = m._33 = m._44 = 2.0f;
		const HRESULT hr = api(inj, [&] { return dev->SetTransform(D3DTS_WORLDMATRIX(1), &m); });
		D3DMATRIX back;
		std::string why = answered(hr);
		if (why.empty() && hr == D3D_OK && (FAILED(dev->GetTransform(D3DTS_WORLDMATRIX(1), &back)) || back._11 != 2.0f))
			why = "set, but GetTransform does not read it back";
		return why;
	});
	onDevice("MultiplyTransform, D3DTS_WORLDMATRIX(2)", [](Injector &inj, IDirect3DDevice8 *dev) {
		D3DMATRIX m = {};
		m._11 = m._22 = m._33 = m._44 = 3.0f;
		return answered(api(inj, [&] { return dev->MultiplyTransform(D3DTS_WORLDMATRIX(2), &m); }));
	});
	onDevice("CreateVertexShader", [](Injector &inj, IDirect3DDevice8 *dev) {
		const DWORD decl[] = { D3DVSD_STREAM(0), D3DVSD_REG(0, D3DVSDT_FLOAT3), D3DVSD_END() };
		const DWORD fn[] = { D3DVS_VERSION(1, 1), D3DSIO_MOV, 0xc00f0000, 0x90e40000, D3DVS_END() };
		DWORD h = 0;
		const HRESULT hr = api(inj, [&] { return dev->CreateVertexShader(decl, fn, &h, 0); });
		std::string why = answered(hr);
		if (hr == D3D_OK && dev->DeleteVertexShader(h) != D3D_OK)
			why = "created, but its handle is not deletable";
		return why;
	});
	onDevice("CreatePixelShader", [](Injector &inj, IDirect3DDevice8 *dev) {
		const DWORD ps[] = { D3DPS_VERSION(1, 1), D3DSIO_TEX, 0xb00f0000, D3DSIO_MOV, 0x800f0000, 0xb0e40000, D3DPS_END() };
		DWORD h = 0;
		const HRESULT hr = api(inj, [&] { return dev->CreatePixelShader(ps, &h); });
		std::string why = answered(hr);
		if (hr == D3D_OK && dev->DeletePixelShader(h) != D3D_OK)
			why = "created, but its handle is not deletable";
		return why;
	});
	// The first GetSurfaceLevel / GetCubeMapSurface / GetVolumeLevel makes
	// the part's object.
	onDevice("GetSurfaceLevel (first)", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DTexture8 *t = nullptr;
		if (FAILED(dev->CreateTexture(16, 16, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t)))
			return std::string("CreateTexture failed unarmed");
		IDirect3DSurface8 *s = nullptr;
		const HRESULT hr = api(inj, [&] { return t->GetSurfaceLevel(2, &s); });
		std::string why = answered(hr);
		if (s)
			s->Release();
		if (t->Release() != 0 && why.empty())
			why = "the texture does not release to 0";
		return why;
	});
	onDevice("GetCubeMapSurface (first)", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DCubeTexture8 *t = nullptr;
		if (FAILED(dev->CreateCubeTexture(8, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t)))
			return std::string("CreateCubeTexture failed unarmed");
		IDirect3DSurface8 *s = nullptr;
		const HRESULT hr = api(inj, [&] { return t->GetCubeMapSurface(D3DCUBEMAP_FACE_NEGATIVE_Y, 1, &s); });
		std::string why = answered(hr);
		if (s)
			s->Release();
		if (t->Release() != 0 && why.empty())
			why = "the texture does not release to 0";
		return why;
	});
	onDevice("GetVolumeLevel (first)", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DVolumeTexture8 *t = nullptr;
		if (FAILED(dev->CreateVolumeTexture(8, 8, 4, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t)))
			return std::string("CreateVolumeTexture failed unarmed");
		IDirect3DVolume8 *v = nullptr;
		const HRESULT hr = api(inj, [&] { return t->GetVolumeLevel(1, &v); });
		std::string why = answered(hr);
		if (v)
			v->Release();
		if (t->Release() != 0 && why.empty())
			why = "the texture does not release to 0";
		return why;
	});
	onDevice("SetPrivateData (bytes, then an object)", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DTexture8 *t = nullptr, *other = nullptr;
		if (FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t))
			|| FAILED(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &other)))
			return std::string("CreateTexture failed unarmed");
		const GUID g = { 0x1, 0x2, 0x3, { 4, 5, 6, 7, 8, 9, 10, 11 } }, g2 = { 0x2, 0x2, 0x3, { 4, 5, 6, 7, 8, 9, 10, 11 } };
		const char bytes[64] = "private";
		std::string why = answered(api(inj, [&] { return t->SetPrivateData(g, bytes, sizeof(bytes), 0); }));
		if (why.empty())
			why = answered(api(inj, [&] { return t->SetPrivateData(g2, other, sizeof(IUnknown *), D3DSPD_IUNKNOWN); }));
		other->Release();	// T's private data may hold it until T goes
		if (t->Release() != 0 && why.empty())
			why = "the texture does not release to 0";
		return why;
	});
	onDevice("SetPaletteEntries", [](Injector &inj, IDirect3DDevice8 *dev) {
		PALETTEENTRY e[256] = {};
		return answered(api(inj, [&] { return dev->SetPaletteEntries(7, e); }));
	});
	onDevice("Clear with rectangles", [](Injector &inj, IDirect3DDevice8 *dev) {
		const D3DRECT r[2] = { { 0, 0, 4, 4 }, { 8, 8, 12, 12 } };
		return answered(api(inj, [&] { return dev->Clear(2, r, D3DCLEAR_TARGET, 0xff00ff00, 1.0f, 0); }));
	});
	onDevice("GetFrontBuffer", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DSurface8 *s = nullptr;
		if (FAILED(dev->CreateImageSurface(32, 32, D3DFMT_A8R8G8B8, &s)))
			return std::string("CreateImageSurface failed unarmed");
		std::string why = answered(api(inj, [&] { return dev->GetFrontBuffer(s); }), { D3DERR_INVALIDCALL });
		if (s->Release() != 0 && why.empty())
			why = "the surface does not release to 0";
		return why;
	});
	// D3DX.
	for (D3DPOOL pool : { D3DPOOL_DEFAULT, D3DPOOL_MANAGED })
	{
		const std::string in = pool == D3DPOOL_DEFAULT ? "default pool" : "managed";
		onDevice("D3DXCreateTexture, " + in, [pool](Injector &inj, IDirect3DDevice8 *dev) {
			IDirect3DTexture8 *t = nullptr;
			return created(api(inj, [&] { return D3DXCreateTexture(dev, 16, 16, 0, 0, D3DFMT_A8R8G8B8, pool, &t); }), t);
		});
		onDevice("D3DXCreateCubeTexture, " + in, [pool](Injector &inj, IDirect3DDevice8 *dev) {
			IDirect3DCubeTexture8 *t = nullptr;
			return created(api(inj, [&] { return D3DXCreateCubeTexture(dev, 8, 0, 0, D3DFMT_A8R8G8B8, pool, &t); }), t);
		});
		onDevice("D3DXCreateVolumeTexture, " + in, [pool](Injector &inj, IDirect3DDevice8 *dev) {
			IDirect3DVolumeTexture8 *t = nullptr;
			return created(api(inj, [&] { return D3DXCreateVolumeTexture(dev, 8, 8, 4, 0, 0, D3DFMT_A8R8G8B8, pool, &t); }), t);
		});
	}
	const std::string dds = writeFile("inject.dds", ddsFile()), tga = writeFile("inject.tga", tgaFile());
	struct Load
	{
		std::string path;
		UINT size;
		D3DFORMAT format;
		D3DPOOL pool;
		const char *name;
	};
	const Load loads[] = {
		{ dds, D3DX_DEFAULT, D3DFMT_UNKNOWN, D3DPOOL_MANAGED, "a .dds, its own levels, managed" },
		{ dds, 16, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, "a .dds scaled and converted, system memory" },
		{ tga, D3DX_DEFAULT, D3DFMT_UNKNOWN, D3DPOOL_MANAGED, "a run-length .tga, managed" },
		{ tga, 8, D3DFMT_DXT1, D3DPOOL_SYSTEMMEM, "a run-length .tga scaled into DXT1, system memory" },
	};
	for (const Load &l : loads)
		onDevice(std::string("D3DXCreateTextureFromFileExA, ") + l.name, [&l](Injector &inj, IDirect3DDevice8 *dev) {
			IDirect3DTexture8 *t = nullptr;
			const HRESULT hr = api(inj, [&] {
				return D3DXCreateTextureFromFileExA(dev, l.path.c_str(), l.size, l.size, 0, 0, l.format, l.pool, D3DX_FILTER_BOX,
					D3DX_FILTER_BOX, 0, nullptr, nullptr, &t);
			});
			return created(hr, t);
		});
	onDevice("D3DXFilterTexture", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DTexture8 *t = nullptr;
		if (FAILED(dev->CreateTexture(16, 16, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t)))
			return std::string("CreateTexture failed unarmed");
		std::string why = answered(api(inj, [&] { return D3DXFilterTexture(t, nullptr, 0, D3DX_FILTER_BOX); }));
		D3DLOCKED_RECT lr;
		if (why.empty() && (t->LockRect(1, &lr, nullptr, 0) != D3D_OK || t->UnlockRect(1) != D3D_OK))
			why = "a level was left locked";
		if (t->Release() != 0 && why.empty())
			why = "the texture does not release to 0";
		return why;
	});
	onDevice("D3DXLoadSurfaceFromSurface", [](Injector &inj, IDirect3DDevice8 *dev) {
		IDirect3DSurface8 *a = nullptr, *b = nullptr;
		if (FAILED(dev->CreateImageSurface(16, 16, D3DFMT_A8R8G8B8, &a)) || FAILED(dev->CreateImageSurface(8, 8, D3DFMT_R5G6B5, &b)))
			return std::string("CreateImageSurface failed unarmed");
		std::string why = answered(api(inj, [&] {
			return D3DXLoadSurfaceFromSurface(b, nullptr, nullptr, a, nullptr, nullptr, D3DX_FILTER_BOX, 0);
		}));
		D3DLOCKED_RECT lr;
		if (why.empty() && (a->LockRect(&lr, nullptr, 0) != D3D_OK || a->UnlockRect() != D3D_OK
			|| b->LockRect(&lr, nullptr, 0) != D3D_OK || b->UnlockRect() != D3D_OK))
			why = "a surface was left locked";
		if ((a->Release() != 0 || b->Release() != 0) && why.empty())
			why = "the surfaces do not release to 0";
		return why;
	});
	for (size_t i = 0; i < sizeof(kShaders) / sizeof(kShaders[0]); ++i)
		run("D3DXAssembleShader, source " + std::to_string(i + 1), [i](Injector &inj) {
			ID3DXBuffer *out = nullptr, *errors = nullptr;
			const char *src = kShaders[i];
			const HRESULT hr = api(inj, [&] { return D3DXAssembleShader(src, UINT(std::strlen(src)), 0, nullptr, &out, &errors); });
			const bool refused = i == 3;
			std::string why = refused ? (hr == D3D_OK ? "a refused source assembled" : "") : answered(hr);
			if (why.empty() && refused && hr != D3DXERR_INVALIDDATA && hr != kEscaped && !(s_inj->fired() && memoryCode(hr)))
				why = "a refused source answered " + hex(uint32_t(hr));
			if (why.empty() && FAILED(hr) && hr != kEscaped && out)
				why = "a failed call left a shader buffer";
			if (out)
				out->Release();
			if (errors)
				errors->Release();
			return why;
		});

	runWin32();

	std::printf("%s: %d injection scenario(s) failed\n", s_failed ? "FAIL" : "ok", s_failed);
	return s_failed;
}

/// main's argv[0], made absolute when it names a relative path (the working
/// directory may change later).
void setInjectionSelf(const char *argv0)
{
	s_argv0 = argv0 ? argv0 : "";
	if (s_argv0.find('/') != std::string::npos && s_argv0[0] != '/')
	{
		std::error_code ec;
		const std::filesystem::path absolute = std::filesystem::absolute(s_argv0, ec);
		if (!ec)
			s_argv0 = absolute.string();
	}
}

/// Whether a scenario was skipped (the fresh process one; nothing else is).
bool injectionSkipped()
{
	return s_freshSkipped;
}

/// native_d3d8_shim_test --inject-fresh: the fresh-process scenario alone
/// (its runs over RTS_NATIVE_FONT_DIR as the environment gives it).
int runFreshFontScenario()
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	freshFontScenario();
	std::printf("%s: %d injection scenario(s) failed%s\n", s_failed ? "FAIL" : "ok", s_failed, s_freshSkipped ? ", one skipped" : "");
	return s_failed;
}
