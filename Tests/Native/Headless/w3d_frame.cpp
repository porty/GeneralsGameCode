// The native W3D client's driver: the window and the frame (w3d_frame.h).
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "w3d_frame.h"
#include "W3DNativeDevice/W3DNativeClient.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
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

} // namespace

bool createWindow(std::string &why)
{
	if (!std::getenv("RTS_W3D_ANY_DRIVER"))
	{
		setenv("SDL_VIDEO_DRIVER", "offscreen", 0);
		setenv("LIBGL_ALWAYS_SOFTWARE", "1", 0);
		setenv("GALLIUM_DRIVER", "llvmpipe", 0);
		for (const char *vendor : { "/usr/share/glvnd/egl_vendor.d/50_mesa.json", "/etc/glvnd/egl_vendor.d/50_mesa.json" })
			if (access(vendor, R_OK) == 0)
			{
				setenv("__EGL_VENDOR_LIBRARY_FILENAMES", vendor, 0);
				break;
			}
	}
	// SDL's video subsystem and GL library held to the process's end (the
	// window and its device go with the engine): Mesa stays loaded, so
	// LeakSanitizer's suppressions for its allocations (by library,
	// Data/render_backend_gl.lsan.supp) can name it.
	SDL_InitSubSystem(SDL_INIT_VIDEO);
	SDL_GL_LoadLibrary(nullptr);
	return w3dnative::createAppWindow(800, 600, true, true, &why);
}

void destroyWindow()
{
	w3dnative::destroyAppWindow();
}

int checkFrame()
{
	s_failures = 0;
	const w3dnative::DeviceReport r = w3dnative::deviceReport();
	std::printf("frame: GL %s: %u frame(s) presented, %u draw(s), %u issued, %u invalid, %u unsupported, %u with unsupported "
		"states; %u program(s), %u failed; %u texture upload(s), %.1f MiB charged; GL errors %u, debug messages %u, shader logs %u, "
		"transfer failures %u\n",
		r.renderer.c_str(), r.frames, r.draws, r.drawsIssued, r.invalidDraws, r.unsupportedDraws, r.unsupportedStates, r.programs,
		r.programFailures, r.textures, double(r.memoryUsed) / 1048576.0, r.glErrors, r.debugMessages, r.shaderLogs, r.transferFailures);
	check(r.haveDevice, "W3DDisplay made a GL device (CreateDevice for the application window)");
	check(r.frames > 0 && r.draws > 0, "frames were drawn and presented");
	check(r.glErrors == 0 && r.debugMessages == 0 && r.shaderLogs == 0 && r.programFailures == 0 && r.transferFailures == 0,
		"no GL error, debug message, shader log, failed program or refused transfer");
	check(r.invalidDraws == 0, "no draw refused as invalid");
	std::printf("frame: %u draw(s) dropped on a lost device, %u draw(s) or clear(s) refused into a locked target\n", r.lostDraws,
		r.lockedTargetDraws);
	check(r.lostDraws == 0 && r.lockedTargetDraws == 0,
		"no draw dropped on a lost device or refused into a locked render target (GL.h, Device.h: the engine's frame drawn whole)");
	std::vector<uint8_t> rgba;
	int w = 0, h = 0;
	const bool read = w3dnative::readBackBuffer(rgba, w, h);
	check(read && w > 0 && h > 0, "the back buffer reads back");
	if (!read || w <= 0 || h <= 0)
		return s_failures;
	const char *runDir = std::getenv("RTS_HEADLESS_RUN_DIR");
	const std::string png = std::string(runDir ? runDir : ".") + "/w3d_frame.png";
	check(writePng(png, rgba, w, h), "the frame is written: " + png);
	// Structure: colours, darkness, detail in a grid of 8 x 6 cells.
	std::set<uint32_t> colours;
	size_t dark = 0;
	double sum[3] = {};
	for (size_t i = 0; i < size_t(w) * h; ++i)
	{
		const uint8_t *p = &rgba[i * 4];
		colours.insert(uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2]);
		dark += p[0] < 8 && p[1] < 8 && p[2] < 8;
		for (int c = 0; c < 3; ++c)
			sum[c] += p[c];
	}
	int detailed = 0, bottom = 0;
	const int cw = w / 8, ch = h / 6;
	for (int cy = 0; cy < 6; ++cy)
		for (int cx = 0; cx < 8; ++cx)
		{
			std::set<uint32_t> cell;
			for (int y = cy * ch; y < (cy + 1) * ch; ++y)
				for (int x = cx * cw; x < (cx + 1) * cw; ++x)
				{
					const uint8_t *p = &rgba[(size_t(y) * w + x) * 4];
					cell.insert(uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2]);
				}
			detailed += cell.size() >= 16;
			bottom += cy == 5 && cell.size() >= 16;
		}
	const double n = double(w) * h;
	std::printf("frame: %dx%d, %zu distinct colours, %.1f%% near black, mean (%.1f %.1f %.1f), %d of 48 cells with detail (%d of the bottom 8)\n",
		w, h, colours.size(), 100.0 * double(dark) / n, sum[0] / n, sum[1] / n, sum[2] / n, detailed, bottom);
	check(colours.size() >= 1000, "a scene: at least 1000 distinct colours");
	check(double(dark) < 0.5 * n, "not mostly black (under half the pixels)");
	check(detailed >= 36, "detail across the screen: at least 36 of 48 cells with 16 or more colours");
	// The control bar (the bottom fifth at 800 x 600) slides in on a timer of
	// real time after the game starts (measured: absent after 300 frames, 4 s
	// at -O2; drawn after 1500, 15 s): the test runs 1500 frames.
	check(bottom >= 6, "the control bar's band is drawn: at least 6 of the 8 bottom cells with detail");
	return s_failures;
}

} // namespace w3dframe
