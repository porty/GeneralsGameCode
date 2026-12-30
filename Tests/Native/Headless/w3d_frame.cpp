// The native W3D client's driver: the window and the frame (w3d_frame.h).
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "w3d_frame.h"
#include "W3DNativeDevice/W3DNativeClient.h"
#include "SDL3Device/GameClient/SDL3Window.h"

#include "Common/GameEngine.h"
#include "Common/MessageStream.h"
#include "Common/NameKeyGenerator.h"
#include "GameClient/AnimateWindowManager.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameLogic/GameLogic.h"

#include "../macos_test_windows.h"
#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace w3dframe
{

namespace
{

uint32_t crc32(const uint8_t *data, size_t size, uint32_t crc = 0)
{
	crc = ~crc;
	for (size_t i = 0; i < size; ++i)
	{
		crc ^= data[i];
		for (int k = 0; k < 8; ++k)
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
	}
	return ~crc;
}

void put32(std::vector<uint8_t> &out, uint32_t v)
{
	for (int s = 24; s >= 0; s -= 8)
		out.push_back(uint8_t(v >> s));
}

void chunk(std::vector<uint8_t> &out, const char *type, const std::vector<uint8_t> &data)
{
	put32(out, uint32_t(data.size()));
	const size_t at = out.size();
	out.insert(out.end(), type, type + 4);
	out.insert(out.end(), data.begin(), data.end());
	put32(out, crc32(&out[at], out.size() - at));
}

/// An RGB PNG of RGBA rows (zlib stream of stored deflate blocks: no
/// compression library needed).
bool writePng(const std::string &path, const std::vector<uint8_t> &rgba, int w, int h)
{
	std::vector<uint8_t> raw;
	raw.reserve(size_t(h) * (size_t(w) * 3 + 1));
	for (int y = 0; y < h; ++y)
	{
		raw.push_back(0);
		for (int x = 0; x < w; ++x)
			raw.insert(raw.end(), &rgba[(size_t(y) * w + x) * 4], &rgba[(size_t(y) * w + x) * 4] + 3);
	}
	std::vector<uint8_t> z = { 0x78, 0x01 };
	for (size_t at = 0; at < raw.size() || at == 0;)
	{
		const size_t n = std::min<size_t>(65535, raw.size() - at);
		const bool last = at + n == raw.size();
		z.push_back(last ? 1 : 0);
		z.push_back(uint8_t(n));
		z.push_back(uint8_t(n >> 8));
		z.push_back(uint8_t(~n));
		z.push_back(uint8_t(~n >> 8));
		z.insert(z.end(), raw.begin() + ptrdiff_t(at), raw.begin() + ptrdiff_t(at + n));
		at += n;
		if (last)
			break;
	}
	uint32_t a = 1, b = 0;
	for (uint8_t c : raw)
		a = (a + c) % 65521, b = (b + a) % 65521;
	put32(z, (b << 16) | a);
	std::vector<uint8_t> png = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	std::vector<uint8_t> ihdr;
	put32(ihdr, uint32_t(w));
	put32(ihdr, uint32_t(h));
	ihdr.insert(ihdr.end(), { 8, 2, 0, 0, 0 });
	chunk(png, "IHDR", ihdr);
	chunk(png, "IDAT", z);
	chunk(png, "IEND", {});
	FILE *f = std::fopen(path.c_str(), "wbx");
	if (!f)
		return false;
	const bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
	return std::fclose(f) == 0 && ok;
}

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("frame: %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

std::string fmt(const char *format, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *format, ...)
{
	char buf[1024];
	va_list args;
	va_start(args, format);
	std::vsnprintf(buf, sizeof(buf), format, args);
	va_end(args);
	return buf;
}

// --- The loading screen's frame (a negative fixture) ---------------------------

std::vector<uint8_t> s_loadingFrame;
int s_loadingWidth = 0, s_loadingHeight = 0;
uint32_t s_loadingSteps = 0;

/// The engine's window service (each frame; each loading-screen step):
/// keeps the back buffer once the map's loading screen has drawn 20 times
/// (its progress bar and text well under way).
// The minimised window (armMinimize): service passes seen while it is
// minimised, the logic frames they saw, the restore pushed after kMinimizedPasses.
const int kMinimizedPasses = 30;
bool s_minimizeArmed = false;
bool s_restorePushed = false;
int s_minimizedPasses = 0;
UnsignedInt s_minimizedFirst = 0, s_minimizedLast = 0, s_minimizeLogicBefore = 0, s_minimizeLogicAfter = 0;
long s_minimizeUpdates = 0;

void pushOwnWindowEvent(SDL_EventType type)
{
	SDL3Window *w = w3dnative::inputWindow();
	SDL_Event e = {};
	e.type = type;
	e.window.windowID = w && w->getWindow() ? SDL_GetWindowID(w->getWindow()) : 0;
	SDL_PushEvent(&e);
}

void serviceHook()
{
	SDL3Window *input = w3dnative::inputWindow();
	if (s_minimizeArmed && !s_restorePushed && input && input->isMinimized())
	{
		const UnsignedInt logic = TheGameLogic ? TheGameLogic->getFrame() : 0;
		if (s_minimizedPasses++ == 0)
			s_minimizedFirst = logic;
		s_minimizedLast = logic;
		if (s_minimizedPasses == kMinimizedPasses)
		{
			pushOwnWindowEvent(SDL_EVENT_WINDOW_RESTORED);
			s_restorePushed = true;
		}
	}
	if (!s_loadingFrame.empty() || !TheGameLogic || !TheGameLogic->isLoadingMap())
		return;
	if (++s_loadingSteps == 20)
		w3dnative::readBackBuffer(s_loadingFrame, s_loadingWidth, s_loadingHeight);
}

// --- The device report's verdict ------------------------------------------------

/// What is wrong with a device report of a frame drawn whole (empty: nothing).
std::vector<std::string> reportProblems(const w3dnative::DeviceReport &r)
{
	std::vector<std::string> p;
	if (!r.haveDevice)
		p.push_back("no GL device (W3DDisplay made none for the application window)");
	if (r.frames == 0 || r.draws == 0)
		p.push_back("nothing drawn or presented");
	if (r.drawsIssued != r.draws)
		p.push_back(fmt("%u of %u draws issued to GL", r.drawsIssued, r.draws));
	if (r.invalidDraws != 0)
		p.push_back(fmt("%u draws refused as invalid", r.invalidDraws));
	if (r.unsupportedDraws != 0 || r.unsupportedStates != 0)
		p.push_back(fmt("%u draws, %u with states outside the emulated set", r.unsupportedDraws, r.unsupportedStates));
	if (r.lostDraws != 0 || r.lockedTargetDraws != 0)
		p.push_back(fmt("%u draws dropped on a lost device, %u refused into a locked target", r.lostDraws, r.lockedTargetDraws));
	if (r.budgetRefusals != 0 || r.allocationFailures != 0)
		p.push_back(fmt("%u creations refused for the budget, %u allocations failed", r.budgetRefusals, r.allocationFailures));
	if (r.glErrors != 0 || r.debugMessages != 0 || r.shaderLogs != 0 || r.programFailures != 0 || r.transferFailures != 0)
		p.push_back(fmt("GL errors %u, debug messages %u, shader logs %u, failed programs %u, refused transfers %u", r.glErrors,
			r.debugMessages, r.shaderLogs, r.programFailures, r.transferFailures));
	if (r.windowDevices != 1)
		p.push_back(fmt("%u GL devices made for the application window (1 expected)", r.windowDevices));
	if (r.otherDevices > 1 || (r.otherDevices == 1 && (r.otherWidth != 16 || r.otherHeight != 16)))
		p.push_back(fmt("%u other GL devices, the last %ux%u (Direct3DCreate8's adapter device: one, 16 x 16)", r.otherDevices, r.otherWidth,
			r.otherHeight));
	return p;
}

/// The verdict rejects a fixture per counter (each alone), and a whole bad
/// report (500 draws attempted, none issued, all unsupported).
void selfTestReport()
{
	w3dnative::DeviceReport good;
	good.haveDevice = true;
	good.frames = 10;
	good.draws = good.drawsIssued = 500;
	good.windowDevices = 1;
	good.otherDevices = 1;
	good.otherWidth = good.otherHeight = 16;
	check(reportProblems(good).empty(), "self-test: a good device report passes the verdict");
	struct Fixture
	{
		const char *what;
		void (*spoil)(w3dnative::DeviceReport &);
	};
	const Fixture fixtures[] = {
		{ "500 attempted, 0 issued, 500 unsupported", [](w3dnative::DeviceReport &r) { r.drawsIssued = 0, r.unsupportedDraws = 500; } },
		{ "one draw not issued", [](w3dnative::DeviceReport &r) { r.drawsIssued = r.draws - 1; } },
		{ "an unsupported draw", [](w3dnative::DeviceReport &r) { r.unsupportedDraws = 1; } },
		{ "an unsupported state", [](w3dnative::DeviceReport &r) { r.unsupportedStates = 1; } },
		{ "an invalid draw", [](w3dnative::DeviceReport &r) { r.invalidDraws = 1; } },
		{ "a budget refusal", [](w3dnative::DeviceReport &r) { r.budgetRefusals = 1; } },
		{ "an allocation failure", [](w3dnative::DeviceReport &r) { r.allocationFailures = 1; } },
		{ "a draw lost", [](w3dnative::DeviceReport &r) { r.lostDraws = 1; } },
		{ "a draw into a locked target", [](w3dnative::DeviceReport &r) { r.lockedTargetDraws = 1; } },
		{ "a GL error", [](w3dnative::DeviceReport &r) { r.glErrors = 1; } },
		{ "a refused transfer", [](w3dnative::DeviceReport &r) { r.transferFailures = 1; } },
		{ "no device", [](w3dnative::DeviceReport &r) { r.haveDevice = false; } },
		{ "nothing presented", [](w3dnative::DeviceReport &r) { r.frames = 0; } },
		{ "a desktop-sized adapter device", [](w3dnative::DeviceReport &r) { r.otherWidth = 1920, r.otherHeight = 1080; } },
		{ "two devices for the window", [](w3dnative::DeviceReport &r) { r.windowDevices = 2; } },
	};
	int rejected = 0;
	std::string missed;
	for (const Fixture &f : fixtures)
	{
		w3dnative::DeviceReport r = good;
		f.spoil(r);
		if (!reportProblems(r).empty())
			++rejected;
		else
			missed += std::string(missed.empty() ? "" : ", ") + f.what;
	}
	const int n = int(sizeof(fixtures) / sizeof(fixtures[0]));
	check(rejected == n, fmt("self-test: the verdict rejects each of %d spoiled reports (%d)%s%s", n, rejected, missed.empty() ? "" : ": missed ",
		missed.c_str()));
}

// --- The image against the reference grid -----------------------------------------

struct Rect
{
	int x0, y0, x1, y1;	///< pixels [x0, x1) x [y0, y1)
};

struct Reference
{
	int width = 0, height = 0, cols = 0, rows = 0;
	double tolLlvmpipe = 0, tolOther = 0;
	std::vector<Rect> mask;
	std::vector<double> mean;	///< cols * rows * 3; negative: the cell is masked
	bool loaded = false;
	std::string why;
};

Reference loadReference(const char *path)
{
	Reference ref;
	if (!path)
	{
		ref.why = "RTS_W3D_FRAME_REFERENCE is not set";
		return ref;
	}
	std::ifstream in(path);
	if (!in)
	{
		ref.why = std::string("cannot read ") + path;
		return ref;
	}
	std::string line;
	int cells = 0;
	while (std::getline(in, line))
	{
		if (line.empty() || line[0] == '#')
			continue;
		std::istringstream ls(line);
		std::string key;
		ls >> key;
		if (key == "size")
			ls >> ref.width >> ref.height;
		else if (key == "grid")
		{
			ls >> ref.cols >> ref.rows;
			ref.mean.assign(size_t(ref.cols) * ref.rows * 3, -1.0);
		}
		else if (key == "tolerance")
		{
			std::string which;
			double t = 0;
			ls >> which >> t;
			(which == "llvmpipe" ? ref.tolLlvmpipe : ref.tolOther) = t;
		}
		else if (key == "mask")
		{
			Rect r = {};
			ls >> r.x0 >> r.y0 >> r.x1 >> r.y1;
			ref.mask.push_back(r);
		}
		else if (key == "cell")
		{
			int cx = -1, cy = -1;
			std::string first;
			ls >> cx >> cy >> first;
			if (cx < 0 || cy < 0 || cx >= ref.cols || cy >= ref.rows)
			{
				ref.why = "a cell outside the grid: " + line;
				return ref;
			}
			++cells;
			if (first == "masked")
				continue;
			double *m = &ref.mean[(size_t(cy) * ref.cols + cx) * 3];
			m[0] = std::atof(first.c_str());
			ls >> m[1] >> m[2];
		}
	}
	if (ref.width <= 0 || ref.height <= 0 || ref.cols <= 0 || ref.rows <= 0 || cells != ref.cols * ref.rows || ref.tolLlvmpipe <= 0
		|| ref.tolOther <= 0)
	{
		ref.why = fmt("incomplete (size %dx%d, grid %dx%d, %d cells, tolerances %g / %g)", ref.width, ref.height, ref.cols, ref.rows, cells,
			ref.tolLlvmpipe, ref.tolOther);
		return ref;
	}
	ref.loaded = true;
	return ref;
}

bool masked(const std::vector<Rect> &mask, int x, int y)
{
	for (const Rect &r : mask)
		if (x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1)
			return true;
	return false;
}

/// Per-cell means of RGBA (W x H) over a COLS x ROWS grid, MASK's pixels
/// left out; a cell more than half masked is masked whole (-1).
std::vector<double> cellMeans(const std::vector<uint8_t> &rgba, int w, int h, int cols, int rows, const std::vector<Rect> &mask)
{
	std::vector<double> mean(size_t(cols) * rows * 3, -1.0);
	for (int cy = 0; cy < rows; ++cy)
		for (int cx = 0; cx < cols; ++cx)
		{
			const int x0 = cx * w / cols, x1 = (cx + 1) * w / cols, y0 = cy * h / rows, y1 = (cy + 1) * h / rows;
			double sum[3] = {};
			long n = 0;
			for (int y = y0; y < y1; ++y)
				for (int x = x0; x < x1; ++x)
				{
					if (masked(mask, x, y))
						continue;
					const uint8_t *p = &rgba[(size_t(y) * w + x) * 4];
					for (int c = 0; c < 3; ++c)
						sum[c] += p[c];
					++n;
				}
			if (n * 2 < long(x1 - x0) * (y1 - y0))
				continue;
			for (int c = 0; c < 3; ++c)
				mean[(size_t(cy) * cols + cx) * 3 + c] = sum[c] / double(n);
		}
	return mean;
}

struct GridComparison
{
	int compared = 0, outside = 0;	///< cells compared, cells beyond the tolerance
	double maxDiff = 0;
	std::string worst;
};

GridComparison compareGrid(const std::vector<uint8_t> &rgba, int w, int h, const Reference &ref, double tolerance)
{
	GridComparison g;
	if (w != ref.width || h != ref.height || rgba.size() != size_t(w) * h * 4)
	{
		g.outside = 1;
		g.worst = fmt("the frame is %dx%d, the reference %dx%d", w, h, ref.width, ref.height);
		return g;
	}
	const std::vector<double> got = cellMeans(rgba, w, h, ref.cols, ref.rows, ref.mask);
	for (int i = 0; i < ref.cols * ref.rows; ++i)
	{
		const double *want = &ref.mean[size_t(i) * 3], *have = &got[size_t(i) * 3];
		if (want[0] < 0 || have[0] < 0)
			continue;
		++g.compared;
		double d = 0;
		for (int c = 0; c < 3; ++c)
			d = std::max(d, std::fabs(want[c] - have[c]));
		if (d > tolerance)
			++g.outside;
		if (d > g.maxDiff)
		{
			g.maxDiff = d;
			g.worst = fmt("cell (%d, %d): (%.1f %.1f %.1f), the reference (%.1f %.1f %.1f)", i % ref.cols, i / ref.cols, have[0], have[1],
				have[2], want[0], want[1], want[2]);
		}
	}
	return g;
}

/// The observed grid in the reference's format (RUN_DIR/w3d_frame_grid.txt):
/// recording a new reference is copying it over the committed one.
bool writeGrid(const std::string &path, const std::vector<uint8_t> &rgba, int w, int h, const Reference &ref, const std::string &renderer)
{
	FILE *f = std::fopen(path.c_str(), "wx");
	if (!f)
		return false;
	std::fprintf(f, "# The W3D client's frame as per-cell means (Headless/w3d_frame.cpp), recorded on %s.\n", renderer.c_str());
	std::fprintf(f, "size %d %d\ngrid %d %d\ntolerance llvmpipe %g\ntolerance other %g\n", w, h, ref.cols, ref.rows, ref.tolLlvmpipe,
		ref.tolOther);
	for (const Rect &r : ref.mask)
		std::fprintf(f, "mask %d %d %d %d\n", r.x0, r.y0, r.x1, r.y1);
	const std::vector<double> m = cellMeans(rgba, w, h, ref.cols, ref.rows, ref.mask);
	for (int i = 0; i < ref.cols * ref.rows; ++i)
		if (m[size_t(i) * 3] < 0)
			std::fprintf(f, "cell %d %d masked\n", i % ref.cols, i / ref.cols);
		else
			std::fprintf(f, "cell %d %d %.1f %.1f %.1f\n", i % ref.cols, i / ref.cols, m[size_t(i) * 3], m[size_t(i) * 3 + 1], m[size_t(i) * 3 + 2]);
	return std::fclose(f) == 0;
}

/// The control bar's band: from its top at rest (ControlBarParent at y 416
/// of 600, scaled with the height) to the bottom.
int barTop(int h)
{
	return h * 416 / 600;
}

/// Transformed frames the check must reject (permanent self-test).
void selfTestImage(const std::vector<uint8_t> &rgba, int w, int h, const Reference &ref, double tolerance)
{
	struct Fixture
	{
		std::string what;
		std::vector<uint8_t> image;
		int w, h;
	};
	std::vector<Fixture> fixtures;
	auto add = [&](const std::string &what, std::vector<uint8_t> image) { fixtures.push_back({ what, std::move(image), w, h }); };
	std::vector<uint8_t> f(rgba.size());
	for (int y = 0; y < h; ++y)
		for (int x = 0; x < w; ++x)
		{
			uint8_t *p = &f[(size_t(y) * w + x) * 4];
			p[0] = uint8_t(x % 256), p[1] = uint8_t(y % 256), p[2] = 128, p[3] = 255;
		}
	add("a gradient (x % 256, y % 256, 128): 65,536 colours, no black, detail everywhere", f);
	f = rgba;
	for (size_t i = 0; i < f.size(); i += 4)
		std::swap(f[i], f[i + 2]);
	add("red and blue swapped", f);
	f = rgba;
	for (size_t i = 0; i < f.size(); i += 4)
		f[i] = uint8_t(255 - f[i]), f[i + 1] = uint8_t(255 - f[i + 1]), f[i + 2] = uint8_t(255 - f[i + 2]);
	add("inverted", f);
	for (int y = 0; y < h; ++y)
		for (int x = 0; x < w; ++x)
			std::memcpy(&f[(size_t(y) * w + x) * 4], &rgba[(size_t(y) * w + (w - 1 - x)) * 4], 4);
	add("mirrored (left to right)", f);
	for (int y = 0; y < h; ++y)
		std::memcpy(&f[size_t(y) * w * 4], &rgba[size_t(h - 1 - y) * w * 4], size_t(w) * 4);
	add("upside down", f);
	uint32_t seed = 12345;
	for (size_t i = 0; i < f.size(); ++i)
	{
		seed = seed * 1664525u + 1013904223u;
		f[i] = (i % 4 == 3) ? 255 : uint8_t(seed >> 24);
	}
	add("noise", f);
	// The control bar's band replaced by the terrain rows above it (the bar
	// not slid in yet).
	const int top = barTop(h), band = h - top;
	f = rgba;
	for (int y = top; y < h; ++y)
		std::memcpy(&f[size_t(y) * w * 4], &rgba[size_t(y - band) * w * 4], size_t(w) * 4);
	add("the control bar replaced by the terrain rows above it", f);
	// The UI missing: the band the 3D view does not draw (the viewport ends
	// above the bar) left at the clear colour.
	f = rgba;
	for (int y = top; y < h; ++y)
		for (int x = 0; x < w; ++x)
		{
			uint8_t *p = &f[(size_t(y) * w + x) * 4];
			p[0] = p[1] = p[2] = 0, p[3] = 255;
		}
	add("the UI missing (the control bar's band at the clear colour)", f);
	if (!s_loadingFrame.empty())
		fixtures.push_back({ "the map's loading screen (a stale frame: the 20th loading step)", s_loadingFrame, s_loadingWidth, s_loadingHeight });
	check(!s_loadingFrame.empty(), fmt("a frame of the map's loading screen was kept as a fixture (%u loading steps seen)", s_loadingSteps));
	int rejected = 0;
	for (const Fixture &x : fixtures)
	{
		const GridComparison g = compareGrid(x.image, x.w, x.h, ref, tolerance);
		const bool out = g.outside > 0;
		rejected += out;
		std::printf("frame:      %s: %d of %d cells beyond %.0f (max %.1f)\n", x.what.c_str(), g.outside, g.compared, tolerance, g.maxDiff);
		if (!out)
			check(false, "self-test: rejected: " + x.what);
	}
	check(rejected == int(fixtures.size()) && fixtures.size() == 9,
		fmt("self-test: the image check rejects each of %zu transformed or stale frames (%d)", fixtures.size(), rejected));
}

// --- The control bar ------------------------------------------------------------

bool controlBarReady(std::string &state)
{
	if (!TheGameLogic || !TheGameLogic->isInGame() || !TheControlBar || !TheWindowManager || !TheNameKeyGenerator)
	{
		state = "not in a game";
		return false;
	}
	GameWindow *window = TheWindowManager->winGetWindowFromId(nullptr, (Int)TheNameKeyGenerator->nameToKey("ControlBar.wnd:ControlBarParent"));
	if (!window)
	{
		state = "no ControlBarParent window";
		return false;
	}
	if (window->winIsHidden())
	{
		state = "hidden";
		return false;
	}
	AnimateWindowManager *slide = TheControlBar->m_animateWindowManager;
	if (slide && (!slide->isFinished() || slide->isReversed()))
	{
		state = slide->isReversed() ? "sliding out" : "sliding in";
		return false;
	}
	Int x = 0, y = 0;
	window->winGetPosition(&x, &y);
	state = fmt("shown at (%d, %d)", x, y);
	return true;
}

bool s_paused = false;

double envNumber(const char *name, double fallback)
{
	const char *v = std::getenv(name);
	return v && *v ? std::atof(v) : fallback;
}

} // namespace

double testTimeScale()
{
	const double scale = envNumber("RTS_W3D_TEST_TIME_SCALE", 1.0);
	return scale > 1.0 ? scale : 1.0;
}

bool createWindow(std::string &why)
{
	// Unless RTS_W3D_ANY_DRIVER: SDL's offscreen driver and Mesa's llvmpipe,
	// whatever the environment says (batch 39c, the review of 39b: an
	// exported SDL_VIDEO_DRIVER or GALLIUM_DRIVER chose a real display or the
	// GPU; the tests pin RTS_W3D_ANY_DRIVER, w3d_display.cmake).
	const bool anyDriver = std::getenv("RTS_W3D_ANY_DRIVER") != nullptr;
	if (!anyDriver && macosTestWindows(true))
	{
		// (The cursor drawn into the frame, as on the offscreen driver.)
		setenv("RTS_NATIVE_CURSOR", "drawn", 1);
		std::printf("frame: hidden windows of the Cocoa driver\n");
	}
	else if (!anyDriver)
	{
		setenv("SDL_VIDEO_DRIVER", "offscreen", 1);
		setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
		setenv("GALLIUM_DRIVER", "llvmpipe", 1);
		for (const char *vendor : { "/usr/share/glvnd/egl_vendor.d/50_mesa.json", "/etc/glvnd/egl_vendor.d/50_mesa.json" })
			if (access(vendor, R_OK) == 0)
			{
				setenv("__EGL_VENDOR_LIBRARY_FILENAMES", vendor, 1);
				break;
			}
	}
	else
		std::printf("frame: RTS_W3D_ANY_DRIVER set: the environment's video and GL drivers\n");
	// SDL's video subsystem and GL library held to the process's end (the
	// window and its device go with the engine): Mesa stays loaded, so
	// LeakSanitizer's suppressions for its allocations (by library,
	// Data/render_backend_gl.lsan.supp) can name it.
	SDL_InitSubSystem(SDL_INIT_VIDEO);
	SDL_GL_LoadLibrary(nullptr);
	// RTS_W3D_SHOWN_WINDOW=1: the window shown (on SDL's offscreen driver
	// nothing appears on a display; the window has the focus from its
	// creation, as the client's: checkInput's focused path).
	bool shown = std::getenv("RTS_W3D_SHOWN_WINDOW") != nullptr;
#if defined(__APPLE__)
	// (Batch 53) No offscreen driver there: a shown window would be on the
	// user's screen, full screen over it. It stays hidden (checkInput's
	// unfocused path), and the display tests, which need a shown one, skip.
	if (!anyDriver && (std::getenv("RTS_W3D_DISPLAY") || std::getenv("RTS_W3D_MATCH_DISPLAY_CHANGES")))
	{
		why = "the display tests need SDL's offscreen driver, which has no OpenGL on macOS (they would use the user's screen)";
		return false;
	}
	if (!anyDriver)
		shown = false;
#endif
	// Batch 43: full screen's kind as the client reads it
	// (RTS_NATIVE_FULLSCREEN), and the test hooks (the driver's only): the
	// display's full-screen modes in place of SDL's (its offscreen driver
	// has none), a platform refusing full screen.
	w3dnative::AppWindowOptions o;
	o.width = 800;
	o.height = 600;
	o.hidden = !shown;
	o.debugDevice = true;
	o.fullscreen = std::getenv("RTS_NATIVE_FULLSCREEN");
	o.fullscreenScale = std::getenv("RTS_NATIVE_FULLSCREEN_SCALE");
	if (const char *modes = std::getenv("RTS_W3D_TEST_DISPLAY_MODES"))
		o.testModes = modes;
	// (Batch 43b) The desktop's mode in place of the offscreen driver's 1024
	// x 768; the refusals: 1 every full-screen request, once, leave.
	if (const char *desktop = std::getenv("RTS_W3D_TEST_DESKTOP_MODE"))
		o.testDesktop = desktop;
	if (const char *refuse = std::getenv("RTS_W3D_TEST_REFUSE_FULLSCREEN"))
		o.testRefuseFullscreen = *refuse ? refuse : "1";
	if (!w3dnative::createAppWindow(o, &why))
		return false;
	std::printf("frame: video driver %s\n", w3dnative::videoDriver());
	w3dnative::setServiceHook(serviceHook);
	return true;
}

void destroyWindow()
{
	w3dnative::setServiceHook(std::function<void()>());
	w3dnative::destroyAppWindow();
}

void armMinimize()
{
	s_minimizeArmed = true;
	s_minimizeLogicBefore = TheGameLogic ? TheGameLogic->getFrame() : 0;
	pushOwnWindowEvent(SDL_EVENT_WINDOW_MINIMIZED);
	// Pumped now (as if it had come in the last frame's pump); the update's
	// GameEngine::update runs logic once, then (Win32GameEngine's rule) the
	// engine waits while the window is minimised: one update, as any frame.
	w3dnative::pumpEvents();
	TheGameEngine->update();
	s_minimizeLogicAfter = TheGameLogic ? TheGameLogic->getFrame() : 0;
	s_minimizeUpdates = 1;
}

int checkMinimize()
{
	s_failures = 0;
	if (!s_minimizeArmed)
		return 0;
	SDL3Window *input = w3dnative::inputWindow();
	std::printf("frame: minimised at logic frame %u: %d service pass(es) while minimised (logic frames %u to %u), logic frame %u after "
		"%ld update(s)\n", s_minimizeLogicBefore, s_minimizedPasses, s_minimizedFirst, s_minimizedLast, s_minimizeLogicAfter,
		s_minimizeUpdates);
	check(s_restorePushed && s_minimizedPasses == kMinimizedPasses && input && !input->isMinimized(),
		fmt("SDL_EVENT_WINDOW_MINIMIZED, then RESTORED after %d service passes: seen (%d) and restored", kMinimizedPasses, s_minimizedPasses));
	// Win32GameEngine::update: a single player game waits while minimised
	// (IsIconic: the SDL window's state), servicing the window until it is
	// restored; the logic frame does not move meanwhile.
	check(s_minimizedFirst == s_minimizedLast && s_minimizeLogicAfter <= s_minimizeLogicBefore + 1,
		fmt("a single player game pauses while minimised: logic frames %u to %u over %d service passes (before %u, after the update %u)",
			s_minimizedFirst, s_minimizedLast, s_minimizedPasses, s_minimizeLogicBefore, s_minimizeLogicAfter));
	return s_failures;
}

int settleUi()
{
	s_failures = 0;
	if (std::getenv("RTS_W3D_FRAME_HIDE_CONTROL_BAR"))
	{
		HideControlBar(TRUE);
		std::printf("frame: RTS_W3D_FRAME_HIDE_CONTROL_BAR: the control bar hidden (a negative run)\n");
	}
	// The logic frame stays the one the frames reached (the CRCs, the units):
	// only the client runs while the bar slides in (on a timer of real time
	// and per client frame).
	if (TheGameLogic && TheGameLogic->isInGame() && !TheGameLogic->isGamePaused())
	{
		TheGameLogic->setGamePaused(TRUE, FALSE, FALSE);
		s_paused = true;
	}
	const UnsignedInt logicFrame = TheGameLogic ? TheGameLogic->getFrame() : 0;
	const double limitSeconds = envNumber("RTS_W3D_UI_WAIT_SECONDS", 120.0) * testTimeScale();
	const int limitFrames = int(envNumber("RTS_W3D_UI_WAIT_FRAMES", 20000.0));
	const auto start = std::chrono::steady_clock::now();
	std::string state;
	int frames = 0;
	double seconds = 0;
	bool ready = controlBarReady(state);
	const std::string first = state;
	while (!ready && frames < limitFrames && seconds < limitSeconds)
	{
		TheGameEngine->update();
		++frames;
		seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		ready = controlBarReady(state);
	}
	std::printf("frame: the control bar after the game's frames: %s; %d client frame(s) (%.2f s) until it reported %s\n", first.c_str(),
		frames, seconds, state.c_str());
	check(ready, fmt("the control bar has slid in and stopped (AnimateWindowManager finished) within %.0f s and %d frames", limitSeconds,
		limitFrames));
	// One more frame: drawn with the bar at rest.
	TheGameEngine->update();
	check(!TheGameLogic || TheGameLogic->getFrame() == logicFrame,
		fmt("logic stayed at frame %u while the client waited (now %u)", logicFrame, TheGameLogic ? TheGameLogic->getFrame() : 0));
	return s_failures;
}

void resumeLogic()
{
	if (s_paused && TheGameLogic)
		TheGameLogic->setGamePaused(FALSE, FALSE, FALSE);
	s_paused = false;
}

std::vector<std::string> deviceProblems(const w3dnative::DeviceReport &r)
{
	return reportProblems(r);
}

int checkFrame()
{
	s_failures = 0;
	const w3dnative::DeviceReport r = w3dnative::deviceReport();
	std::printf("frame: GL %s: %u frame(s) presented, %u draw(s), %u issued, %u invalid, %u unsupported, %u with unsupported "
		"states; %u program(s), %u failed; %u texture upload(s), %.1f MiB charged; GL errors %u, debug messages %u, shader logs %u, "
		"transfer failures %u, budget refusals %u, allocation failures %u\n",
		r.renderer.c_str(), r.frames, r.draws, r.drawsIssued, r.invalidDraws, r.unsupportedDraws, r.unsupportedStates, r.programs,
		r.programFailures, r.textures, double(r.memoryUsed) / 1048576.0, r.glErrors, r.debugMessages, r.shaderLogs, r.transferFailures,
		r.budgetRefusals, r.allocationFailures);
	std::printf("frame: %u draw(s) dropped on a lost device, %u draw(s) or clear(s) refused into a locked target; GL devices: %u for the "
		"window, %u other (the last %ux%u)\n", r.lostDraws, r.lockedTargetDraws, r.windowDevices, r.otherDevices, r.otherWidth, r.otherHeight);
	const std::vector<std::string> problems = reportProblems(r);
	std::string text;
	for (const std::string &p : problems)
		text += "; " + p;
	check(problems.empty(), "the GL device drew the frames whole: every draw issued, none invalid, unsupported, lost or refused, no "
		"budget refusal or allocation failure, no GL error; one device for the window, Direct3DCreate8's 16 x 16" + text);
	selfTestReport();

	std::vector<uint8_t> rgba;
	int w = 0, h = 0;
	const bool read = w3dnative::readBackBuffer(rgba, w, h);
	check(read && w > 0 && h > 0, "the back buffer reads back");
	if (!read || w <= 0 || h <= 0)
		return s_failures;
	const char *runDir = std::getenv("RTS_HEADLESS_RUN_DIR");
	const std::string dir = runDir ? runDir : ".";
	check(writePng(dir + "/w3d_frame.png", rgba, w, h), "the frame is written: " + dir + "/w3d_frame.png");
	if (!s_loadingFrame.empty())
		writePng(dir + "/w3d_frame_loading.png", s_loadingFrame, s_loadingWidth, s_loadingHeight);

	const Reference ref = loadReference(std::getenv("RTS_W3D_FRAME_REFERENCE"));
	check(ref.loaded, "the reference grid is read: " + (ref.loaded ? std::string(std::getenv("RTS_W3D_FRAME_REFERENCE")) : ref.why));
	if (!ref.loaded)
	{
		// The observed grid all the same (16 x 12, nothing masked): a start
		// for a new reference.
		Reference blank;
		blank.cols = 16, blank.rows = 12, blank.tolLlvmpipe = 12, blank.tolOther = 24;
		writeGrid(dir + "/w3d_frame_grid.txt", rgba, w, h, blank, r.renderer);
		return s_failures;
	}
	const bool llvmpipe = r.renderer.find("llvmpipe") != std::string::npos;
	const double tolerance = llvmpipe ? ref.tolLlvmpipe : ref.tolOther;
	writeGrid(dir + "/w3d_frame_grid.txt", rgba, w, h, ref, r.renderer);
	const GridComparison g = compareGrid(rgba, w, h, ref, tolerance);
	std::printf("frame: %dx%d against the reference grid (%dx%d cells, %zu masked rectangle(s)): %d of %d cells compared beyond %.0f per "
		"channel; the largest difference %.1f, %s\n", w, h, ref.cols, ref.rows, ref.mask.size(), g.outside, g.compared, tolerance, g.maxDiff,
		g.worst.c_str());
	check(g.compared >= ref.cols * ref.rows * 9 / 10 && g.outside == 0,
		fmt("the frame matches the reference: every cell's mean within %.0f per channel (%s's tolerance; %d cells out)", tolerance,
			llvmpipe ? "llvmpipe" : "another driver", g.outside));
	selfTestImage(rgba, w, h, ref, tolerance);
	return s_failures;
}

int checkAgainstGrid(const char *referencePath, const std::string &name, const std::vector<uint8_t> &rgba, int w, int h)
{
	s_failures = 0;
	const Reference ref = loadReference(referencePath);
	const w3dnative::DeviceReport report = w3dnative::deviceReport();
	const bool llvmpipe = report.renderer.find("llvmpipe") != std::string::npos;
	if (!ref.loaded)
	{
		check(false, fmt("%s: the reference grid %s: %s", name.c_str(), referencePath ? referencePath : "(none)", ref.why.c_str()));
		return s_failures;
	}
	const double tolerance = llvmpipe ? ref.tolLlvmpipe : ref.tolOther;
	const GridComparison g = compareGrid(rgba, w, h, ref, tolerance);
	const char *runDir = std::getenv("RTS_HEADLESS_RUN_DIR");
	if (runDir)
		writeGrid(std::string(runDir) + "/" + name + "_grid.txt", rgba, w, h, ref, report.renderer);
	check(g.compared > 0 && g.outside == 0,
		fmt("%s: %d cell(s) compared with %s, %d beyond %g (%s); the largest difference %.1f%s%s", name.c_str(), g.compared, referencePath,
			g.outside, tolerance, llvmpipe ? "llvmpipe" : "another driver", g.maxDiff, g.worst.empty() ? "" : " at ", g.worst.c_str()));
	return s_failures;
}

bool savePng(const std::string &name, const std::vector<uint8_t> &rgba, int w, int h)
{
	const char *runDir = std::getenv("RTS_HEADLESS_RUN_DIR");
	return writePng(std::string(runDir ? runDir : ".") + "/" + name, rgba, w, h);
}

int checkQuit()
{
	s_failures = 0;
	check(w3dnative::quitRequests() == 0 && TheGameEngine && !TheGameEngine->getQuitting(),
		"no quit request during the run (the engine not quitting)");
	SDL_Event quit = {};
	quit.type = SDL_EVENT_QUIT;
	check(SDL_PushEvent(&quit), "an SDL_EVENT_QUIT pushed");
	TheGameEngine->serviceWindowsOS();
	const bool asked = TheGameEngine->getQuitting()
		|| (TheMessageStream && TheMessageStream->containsMessageOfType(GameMessage::MSG_META_DEMO_INSTANT_QUIT));
	check(w3dnative::quitRequests() == 1 && asked,
		fmt("the engine's serviceWindowsOS takes it as WM_CLOSE: %s", TheGameEngine->getQuitting() ? "the engine quits"
			: asked ? "MSG_META_DEMO_INSTANT_QUIT (the quit menu)" : "nothing"));
	return s_failures;
}

int startScreenshot()
{
	s_failures = 0;
	const uint32_t before = w3dnative::platformThreads();
	TheDisplay->takeScreenShot(SCREENSHOT_PNG);
	check(w3dnative::platformThreads() == before + 1, fmt("a screenshot started its saving thread (%u thread(s) not joined)",
		w3dnative::platformThreads()));
	return s_failures;
}

int checkScreenshotJoined()
{
	s_failures = 0;
	// The user data directory is the run directory's (the driver's HOME).
	// The file in the user data's Screenshots folder (W3DScreenshot.cpp's
	// "Screenshots\\" is a path separator: the native shadow's '/'), and
	// nothing named with a backslash.
	size_t found = 0, backslashed = 0;
	std::error_code ec;
	const char *runDir = std::getenv("RTS_HEADLESS_RUN_DIR");
	for (std::filesystem::recursive_directory_iterator it(runDir ? runDir : ".", ec), end; !ec && it != end; it.increment(ec))
	{
		const std::string name = it->path().filename().string();
		backslashed += name.find('\\') != std::string::npos ? 1 : 0;
		if (name.rfind("sshot_", 0) == 0 && it->path().parent_path().filename() == "Screenshots" && it->is_regular_file(ec)
			&& it->file_size(ec) > 0)
			++found;
	}
	check(w3dnative::platformThreads() == 0 && found == 1 && backslashed == 0,
		fmt("after the window's teardown the screenshot thread is joined (%u left) and its file written in the Screenshots folder (%zu found; "
			"%zu name(s) with a backslash)", w3dnative::platformThreads(), found, backslashed));
	return s_failures;
}

} // namespace w3dframe
