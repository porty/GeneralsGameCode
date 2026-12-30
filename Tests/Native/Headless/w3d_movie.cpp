// The native W3D client's movies (batch 42; w3d_frame.h's checkIntro and
// checkMovies): the engine's own intro sequence (Intro.cpp: the EA logo
// movie, The Super Hackers' screen, the sizzle movie, then the shell), a
// movie in a window through the engine's WindowVideoManager (the frame's
// pixels against a reference grid ffmpeg made), and movies that are missing
// or damaged, all through the native video player (NativeVideoPlayer.h)
// over the GL window (hidden, SDL's offscreen driver). Compiled like the
// game engine, into native_w3d_engine (engine_main.cpp's init mode).

#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "w3d_frame.h"

#include "W3DNativeDevice/W3DNativeClient.h"
#include "SDL3Device/GameClient/SDL3Window.h"
#if defined(RTS_HAVE_FFMPEG_VIDEO)
#include "NativeVideoDevice/NativeVideoPlayer.h"
#endif
#if defined(RTS_HAVE_OPENAL_AUDIO)
#include "OpenALDevice/OpenALAudioManager.h"
#endif

#include "Common/GameAudio.h"
#include "Common/GameEngine.h"
#include "Common/GameLOD.h"
#include "Common/GlobalData.h"
#include "Common/Registry.h"
#include "GameClient/Display.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/Shell.h"
#include "GameClient/VideoPlayer.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/WindowVideoManager.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace w3dframe
{

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("movie: %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

std::string fmt(const char *format, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *format, ...)
{
	char buf[2048];
	va_list args;
	va_start(args, format);
	std::vsnprintf(buf, sizeof(buf), format, args);
	va_end(args);
	return buf;
}

SDL_WindowID windowId()
{
	SDL3Window *w = w3dnative::inputWindow();
	return w && w->getWindow() ? SDL_GetWindowID(w->getWindow()) : 0;
}

void pushKey(SDL_Scancode scancode, bool down)
{
	SDL_Event e = {};
	e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	e.key.windowID = windowId();
	e.key.scancode = scancode;
	e.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
	e.key.down = down;
	SDL_PushEvent(&e);
}

void pushClick(float x, float y)
{
	SDL_Event m = {};
	m.type = SDL_EVENT_MOUSE_MOTION;
	m.motion.windowID = windowId();
	m.motion.x = w3dframe::windowUnits(x);
	m.motion.y = w3dframe::windowUnits(y);
	SDL_PushEvent(&m);
	for (int down = 1; down >= 0; --down)
	{
		SDL_Event e = {};
		e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
		e.button.windowID = windowId();
		e.button.button = SDL_BUTTON_LEFT;
		e.button.down = down != 0;
		e.button.clicks = 1;
		e.button.x = w3dframe::windowUnits(x);
		e.button.y = w3dframe::windowUnits(y);
		SDL_PushEvent(&e);
	}
}

void frames(int n)
{
	for (int i = 0; i < n; ++i)
		TheGameEngine->update();
}

double secondsSince(std::chrono::steady_clock::time_point t)
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}

/// Engine frames until COND holds, at most SECONDS of real time (movies run
/// on real time); whether it did.
template <typename Cond> bool framesUntilSeconds(Cond cond, double seconds, int *taken = nullptr)
{
	const auto start = std::chrono::steady_clock::now();
	int n = 0;
	while (!cond() && secondsSince(start) < seconds)
		frames(1), ++n;
	if (taken)
		*taken = n;
	return cond();
}

std::vector<uint8_t> grab(int &w, int &h)
{
	std::vector<uint8_t> rgba;
	w3dnative::readBackBuffer(rgba, w, h);
	return rgba;
}

bool menuUp()
{
	WindowLayout *top = TheShell ? TheShell->top() : nullptr;
	if (!top || !TheShell->isShellActive())
		return false;
	std::string name = top->getFilename().str();
	for (char &c : name)
		c = char(std::tolower((unsigned char)c));
	return name.find("mainmenu.wnd") != std::string::npos;
}

#if defined(RTS_HAVE_FFMPEG_VIDEO)

const NativeVideoRecord *lastRecord(const char *title, bool closed)
{
	const std::vector<NativeVideoRecord> &h = NativeVideoPlayer::history();
	for (auto it = h.rbegin(); it != h.rend(); ++it)
		if (it->title == title && it->closed == closed)
			return &*it;
	return nullptr;
}

NativeVideoStream *displayStream()
{
	// The display's stream: the only one the player has open during the intro.
	return TheVideoPlayer ? dynamic_cast<NativeVideoStream *>(TheVideoPlayer->firstStream()) : nullptr;
}

unsigned movieChannels()
{
#if defined(RTS_HAVE_OPENAL_AUDIO)
	if (OpenALAudioManager *al = dynamic_cast<OpenALAudioManager *>(TheAudio))
		return al->getMovieChannelCount();
#endif
	return 0;
}

/// A file of the engine's working directory (the install's overlay) by a
/// path whose case may differ (Generals' "english", Zero Hour's "English").
std::filesystem::path findNoCase(const std::filesystem::path &root, const std::string &rel)
{
	std::filesystem::path at = root;
	std::stringstream ss(rel);
	std::string part;
	while (std::getline(ss, part, '/'))
	{
		std::error_code ec;
		std::filesystem::path found;
		for (const auto &entry : std::filesystem::directory_iterator(at, ec))
			if (strcasecmp(entry.path().filename().string().c_str(), part.c_str()) == 0)
				found = entry.path();
		if (found.empty())
			return std::filesystem::path();
		at = found;
	}
	return at;
}

bool readAll(const std::filesystem::path &p, std::vector<uint8_t> &out)
{
	std::ifstream f(p, std::ios::binary);
	if (!f)
		return false;
	out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
	return true;
}

/// BYTES as a new file of the overlay (an existing name unlinked first: the
/// overlay's movies are links to the install, which must not be written).
bool replaceInOverlay(const std::filesystem::path &p, const std::vector<uint8_t> &bytes)
{
	std::error_code ec;
	std::filesystem::remove(p, ec);
	std::ofstream f(p, std::ios::binary | std::ios::trunc);
	f.write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
	return bool(f);
}

std::filesystem::path overlayRoot()
{
	const char *cwd = std::getenv("RTS_HEADLESS_CWD");
	return cwd ? std::filesystem::path(cwd) : std::filesystem::current_path();
}

#endif

} // namespace

int checkIntro(const char *mode)
{
	s_failures = 0;
#if !defined(RTS_HAVE_FFMPEG_VIDEO)
	(void)mode;
	check(false, "this build has no movie player (RTS_BUILD_FFMPEG_VIDEO)");
	return s_failures;
#else
	const std::string m = mode ? mode : "";
	const bool skip = m == "skip";
	const bool damaged = m == "damaged";
	const bool openal = w3dnative::usingOpenAL();
	std::printf("movie: intro (%s), audio %s, the player %s\n", m.c_str(), openal ? "OpenAL" : "device-free",
		dynamic_cast<NativeVideoPlayer *>(TheVideoPlayer) ? "native" : "not the native one");
	check(dynamic_cast<NativeVideoPlayer *>(TheVideoPlayer) != nullptr, "the client's video player is the native one");
	check(TheGlobalData->m_playIntro && TheGlobalData->m_playSizzle, "the intro is on (no -nologo)");
	// The movies the intro asks for, by GameLOD's memory check (both games pass it natively).
	const bool mem = TheGameLODManager && TheGameLODManager->didMemPass();
	const char *logo = mem ? "EALogoMovie" : "EALogoMovie640";
	const char *sizzle = mem ? "Sizzle" : "Sizzle640";
	int logoFrames = 0, sizzleFrames = 0;
	if (damaged)
	{
		// The logo cut in half, the sizzle movie not a Bink file: the intro
		// must play what there is and go on to the menu.
		const std::filesystem::path root = overlayRoot();
		const std::filesystem::path logoFile = findNoCase(root, std::string("Data/") + GetRegistryLanguage().str() + "/Movies/" +
			(mem ? "EA_LOGO.BIK" : "EA_LOGO640.BIK"));
		const std::filesystem::path sizzleFile = findNoCase(root, std::string("Data/") + GetRegistryLanguage().str() + "/Movies/" +
			(mem ? "sizzle_review.bik" : "sizzle_review640.bik"));
		std::vector<uint8_t> bytes;
		const bool read = !logoFile.empty() && readAll(logoFile, bytes);
		bytes.resize(bytes.size() / 2);
		const bool cut = read && replaceInOverlay(logoFile, bytes);
		const bool garbage = !sizzleFile.empty() && replaceInOverlay(sizzleFile, std::vector<uint8_t>(4096, 0x5A));
		check(cut && garbage, fmt("the overlay's logo cut to %zu bytes (%s), its sizzle movie replaced by 4096 bytes that are not Bink (%s)",
			bytes.size(), logoFile.string().c_str(), sizzleFile.string().c_str()));
	}
	const auto begin = std::chrono::steady_clock::now();
	// The EA logo: opens at the intro's first state.
	const bool logoOpen = framesUntilSeconds([] { return TheDisplay->isMoviePlaying(); }, 30.0);
	const NativeVideoRecord *open = lastRecord(logo, false);
	check(logoOpen && open && open->opened && open->width == 720 && open->height == 486 && open->frameCount == 96,
		fmt("the intro opens %s (EA_LOGO.BIK): 720 x 486, 96 frames (%s)", logo, open ? open->path.c_str() : "not opened"));
	if (openal)
		check(open && open->audio && movieChannels() == 1, fmt("its sound goes to an OpenAL movie channel (%u open)", movieChannels()));
	const auto logoStart = std::chrono::steady_clock::now();
	// Mid-logo: the frame drawn full screen (the display's aspect rule).
	int w = 0, h = 0;
	NativeVideoStream *stream = displayStream();
	framesUntilSeconds([&] { NativeVideoStream *s = displayStream(); return !s || s->frameIndex() >= 40; }, 10.0);
	frames(1);
	stream = displayStream();
	const int shownAt = stream ? stream->frameIndex() : -1;
	std::vector<uint8_t> mid = grab(w, h);
	savePng("w3d_intro_logo.png", mid, w, h);
	{
		// 720 x 486 in 800 x 600: the width filled, 540 rows from row 30 (W3DDisplay::drawScaledVideoBuffer).
		double inside = 0, bars = 0;
		long ni = 0, nb = 0;
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x)
			{
				const uint8_t *p = &mid[(size_t(y) * w + x) * 4];
				const double l = (p[0] + p[1] + p[2]) / 3.0;
				if (y >= 34 && y < h - 34)
					inside += l, ++ni;
				else if (y < 26 || y >= h - 26)
					bars += l, ++nb;
			}
		inside /= std::max(1L, ni);
		bars /= std::max(1L, nb);
		std::printf("movie: logo frame %d drawn: mean brightness %.1f inside the movie's rows, %.1f in the bars above and below\n", shownAt,
			inside, bars);
		if (!damaged)
			check(shownAt >= 40 && inside > 20.0 && bars < 8.0, "the logo's frame fills the width, 540 rows high, black bars above and below");
	}
	if (skip)
	{
		// A click does not skip (the engine skips movies by ESC only:
		// WindowXlat, the loading screens' isMovieAbortRequested).
		const int before = stream ? stream->frameIndex() : -1;
		pushClick(400.0f, 300.0f);
		// (Engine frames for 0.4 s of real time, at least 2: the driver's
		// frames are not paced, and the movie runs on real time; 6 frames at
		// -O2 took less than one of its frames. The 2 count within the 0.4 s,
		// batch 45b: under an emulator each took a third of a second.)
		const auto clickAt = std::chrono::steady_clock::now();
		frames(2);
		int clickFrames = 2;
		while (secondsSince(clickAt) < 0.4)
			frames(1), ++clickFrames;
		NativeVideoStream *after = displayStream();
		const int afterIndex = after ? after->frameIndex() : -1;
		check(TheDisplay->isMoviePlaying() && after == stream && after && afterIndex > before,
			fmt("a left click during the logo does not skip it (frame %d, then %d)", before, afterIndex));
		pushKey(SDL_SCANCODE_ESCAPE, true);
		pushKey(SDL_SCANCODE_ESCAPE, false);
		int taken = 0;
		const bool gone = framesUntilSeconds([] { return !TheDisplay->isMoviePlaying(); }, 5.0, &taken);
		const NativeVideoRecord *closed = lastRecord(logo, true);
		// Under an emulator (batch 45b) an engine frame can take a tenth of
		// the logo: when the logo would reach its end within the 4 frames the
		// key is allowed, its end does not tell a skip from the last frame,
		// and its sound has run out (the clock the wall's) either way. Not
		// judged then, and said so.
		const double logoPerFrame = clickFrames > 0 && afterIndex > before ? double(afterIndex - before) / clickFrames : 0.0;
		const std::string emulator = userModeEmulator();
		const bool judged = emulator.empty() || afterIndex + 4 * logoPerFrame < 90;
		if (!judged)
			std::printf("movie: under %s ESC's skip is not judged: the logo was at frame %d of 96 at the key, %.1f of its frames "
				"per engine frame (closed at frame %d, %d frame(s) after the key)\n", emulator.c_str(), afterIndex, logoPerFrame,
				closed ? closed->lastIndex : -1, taken);
		if (judged)
			check(gone && taken <= 4 && closed && closed->lastIndex < 95,
				fmt("ESC skips the logo (%d frame(s) after the key; stopped at frame %d of 96)", taken, closed ? closed->lastIndex : -1));
		else
			check(gone, "the logo is gone after ESC");
		if (openal && judged)
			check(closed && closed->stats.audioFrames > 0 && closed->stats.audioDropped == 0 && closed->stats.audioClock,
				fmt("its sound went to the channel whole and was its clock (%lld sample frames, %lld dropped, clock %s)",
					closed ? (long long)closed->stats.audioFrames : -1LL, closed ? (long long)closed->stats.audioDropped : -1LL,
					closed && closed->stats.audioClock ? "the sound's" : "the wall's"));
	}
	else
	{
		const bool gone = framesUntilSeconds([] { return !TheDisplay->isMoviePlaying(); }, 30.0);
		const double took = secondsSince(logoStart);
		const NativeVideoRecord *closed = lastRecord(logo, true);
		if (closed)
			logoFrames = closed->renders;
		if (damaged)
			check(gone && closed && closed->stats.endedEarly && closed->lastIndex == 95,
				fmt("the cut logo plays what it holds and ends (%d frames decoded, the last index %d)", closed ? closed->stats.decoded : -1,
					closed ? closed->lastIndex : -1));
		else
		{
			// Under an emulator (batch 45: arm64 through qemu-user on x86-64,
			// where the first frames' shaders take seconds to compile and the
			// sizzle draws 8 of its 30 frames a second) the logo's drawn
			// frames and real time are not checked; the x86-64 build under
			// qemu-x86_64 draws them all.
			const std::string emulator = userModeEmulator();
			if (!emulator.empty())
				std::printf("movie: under %s the logo's drawn frames (20) and real time (10 s) are not checked\n", emulator.c_str());
			const bool fast = !emulator.empty() || (closed && closed->renders >= 20 && took < 10.0);
			check(gone && closed && closed->lastIndex == 95 && !closed->stats.endedEarly && closed->renderFailures == 0 && fast &&
					closed->clockMicros >= 3150000,
				fmt("the logo plays to its last frame by itself, its clock at %.2f s (3.2 s long; %.2f s of real time seen; %d drawn, %d skipped, "
					"%d conversion failures)", closed ? closed->clockMicros / 1e6 : 0.0, took, closed ? closed->renders : -1,
					closed ? closed->stats.skipped : -1, closed ? closed->renderFailures : -1));
		}
		if (openal && closed)
			check(closed->stats.audioFrames > 100000, fmt("its sound was decoded for the channel (%lld sample frames; clock %s, %d fallback(s))",
				(long long)closed->stats.audioFrames, closed->stats.audioClock ? "the sound's" : "the wall's", closed->stats.fallbacks));
	}
	// The Super Hackers' screen, then the sizzle movie.
	const auto afterLogo = std::chrono::steady_clock::now();
	const bool sizzleOpen = framesUntilSeconds([] { return TheDisplay->isMoviePlaying(); }, 20.0);
	const double gap = secondsSince(afterLogo);
	if (damaged)
	{
		const NativeVideoRecord *refused = lastRecord(sizzle, false);
		check(!sizzleOpen && refused && !refused->opened && refused->why.find("signature") != std::string::npos,
			fmt("the sizzle movie that is not Bink is refused (%s), and the intro goes on", refused ? refused->why.c_str() : "not asked for"));
	}
	else
	{
		const NativeVideoRecord *s = lastRecord(sizzle, false);
		const NativeVideoRecord *ref = s;
		// (The intro's waits: 0.8 s, The Super Hackers' 3 s, 1 s; a skipped
		// logo leaves the state at the first wait without starting it:
		// Intro::skipCurrentIntroStage, so 4 s.)
		const double waits = skip ? 3.95 : 4.75;
		check(sizzleOpen && ref && ref->opened && ref->width == 800 && ref->height == 600 && gap >= waits,
			fmt("%.2f s later (the intro's waits: %.1f s) %s opens: %d x %d, %d frames", gap, skip ? 4.0 : 4.8, sizzle, ref ? ref->width : 0,
				ref ? ref->height : 0, ref ? ref->frameCount : 0));
		if (skip)
		{
			framesUntilSeconds([] { return false; }, 1.5);
			pushKey(SDL_SCANCODE_ESCAPE, true);
			pushKey(SDL_SCANCODE_ESCAPE, false);
			int taken = 0;
			const bool gone = framesUntilSeconds([] { return !TheDisplay->isMoviePlaying(); }, 5.0, &taken);
			const NativeVideoRecord *closed = lastRecord(sizzle, true);
			check(gone && taken <= 4 && closed && closed->lastIndex < closed->frameCount - 1,
				fmt("ESC skips the sizzle movie (%d frame(s); at frame %d of %d)", taken, closed ? closed->lastIndex : -1, closed ? closed->frameCount : -1));
		}
		else
		{
			const auto sizzleStart = std::chrono::steady_clock::now();
			const bool gone = framesUntilSeconds([] { return !TheDisplay->isMoviePlaying(); }, 180.0);
			const double took = secondsSince(sizzleStart);
			const NativeVideoRecord *closed = lastRecord(sizzle, true);
			if (closed)
				sizzleFrames = closed->renders;
			const double length = ref ? double(ref->frameCount) / 30.0 : 0;
			check(gone && closed && closed->lastIndex == closed->frameCount - 1 && closed->renderFailures == 0 &&
					closed->clockMicros >= int64_t((length - 0.05) * 1e6) && took < length + 30.0,
				fmt("%s plays to its last frame by itself, its clock at %.2f s (%.1f s long; %.1f s of real time seen; %d drawn, %d skipped)",
					sizzle, closed ? closed->clockMicros / 1e6 : 0.0, length, took, closed ? closed->renders : -1, closed ? closed->stats.skipped : -1));
		}
	}
	// The intro done: the shell and its main menu.
	const bool menu = framesUntilSeconds([] { return menuUp(); }, 60.0);
	check(menu && !TheDisplay->isMoviePlaying(), fmt("then the main menu (the shell active, MainMenu.wnd on top) after %.1f s in all",
		secondsSince(begin)));
	frames(3);
	if (openal)
		check(movieChannels() == 0, fmt("the movies' OpenAL channels are gone (%u)", movieChannels()));
	std::vector<uint8_t> menuFrame = grab(w, h);
	savePng("w3d_intro_menu.png", menuFrame, w, h);
	std::printf("movie: intro: logo %d and sizzle %d frames drawn\n", logoFrames, sizzleFrames);
	return s_failures;
#endif
}

int checkMovies()
{
	s_failures = 0;
#if !defined(RTS_HAVE_FFMPEG_VIDEO)
	check(false, "this build has no movie player (RTS_BUILD_FFMPEG_VIDEO)");
	return s_failures;
#else
	const char *gridFile = std::getenv("RTS_W3D_MOVIE_GRID");
	if (!gridFile)
	{
		check(false, "RTS_W3D_MOVIE_GRID names the window movie's reference grid");
		return s_failures;
	}
	// The grid (tools/movie_reference.py --grid): the movie, the frame, cells.
	std::ifstream g(gridFile);
	std::string title, line;
	int frame = 0, cols = 0, rows = 0, winX = 0, winY = 0, winW = 0, winH = 0, tolerance = 0;
	std::vector<int> cells;
	while (std::getline(g, line))
	{
		if (line.empty() || line[0] == '#')
			continue;
		std::stringstream ss(line);
		std::string key;
		ss >> key;
		if (key == "movie")
			ss >> title >> frame;
		else if (key == "window")
			ss >> winX >> winY >> winW >> winH;
		else if (key == "cells")
			ss >> cols >> rows >> tolerance;
		else if (key == "cell")
		{
			int r = 0, gg = 0, b = 0;
			char c1 = 0, c2 = 0;
			ss >> r >> c1 >> gg >> c2 >> b;
			cells.push_back(r), cells.push_back(gg), cells.push_back(b);
		}
	}
	if (title.empty() || cols <= 0 || rows <= 0 || int(cells.size()) != cols * rows * 3 || winW <= 0 || winH <= 0)
	{
		check(false, fmt("the grid %s is readable", gridFile));
		return s_failures;
	}
	// The menu first, shown and settled (its buttons wait for the mouse with
	// the shell map; its fade and transitions over: they darken the screen).
	{
		SDL_Event m = {};
		m.type = SDL_EVENT_MOUSE_MOTION;
		m.motion.windowID = windowId();
		m.motion.x = w3dframe::windowUnits(300.0f);
		m.motion.y = w3dframe::windowUnits(400.0f);
		SDL_PushEvent(&m);
		frames(2);
		m.motion.x = w3dframe::windowUnits(380.0f);
		m.motion.y = w3dframe::windowUnits(460.0f);
		SDL_PushEvent(&m);
		const bool settled = framesUntilSeconds([] {
			return menuUp() && TheShell->isAnimFinished() && (!TheTransitionHandler || TheTransitionHandler->isFinished());
		}, 120.0 * w3dframe::testTimeScale());
		check(settled, "the main menu is up and settled");
	}
	// A plain window of the menu's size, on top, playing the movie as the
	// loading screens' portraits do (WINDOW_PLAY_MOVIE_SHOW_LAST_FRAME: it
	// stops on its last frame, which the window keeps drawing).
	GameWindow *win = TheWindowManager->winCreate(nullptr, WIN_STATUS_ENABLED, winX, winY, winW, winH, nullptr);
	check(win != nullptr, fmt("a window at %d, %d of %d x %d", winX, winY, winW, winH));
	if (!win)
		return s_failures;
	win->winHide(FALSE);
	WindowVideoManager videos;
	videos.init();
	videos.playMovie(win, AsciiString(title.c_str()), WINDOW_PLAY_MOVIE_SHOW_LAST_FRAME);
	const NativeVideoRecord *open = lastRecord(title.c_str(), false);
	check(open && open->opened, fmt("%s opens for the window (%s)", title.c_str(), open ? open->path.c_str() : "not opened"));
	// (Scaled for an emulated tree: Bink decodes every frame, the late ones
	// skipped too, and Generals' TrainingCampaign has 800; under qemu-aarch64
	// they take longer than 120 s.)
	const auto start = std::chrono::steady_clock::now();
	int taken = 0;
	const bool paused = framesUntilSeconds([&] {
		videos.update();
		return videos.getWinState(win) == WINDOW_VIDEO_STATE_PAUSE;
	}, 120.0 * w3dframe::testTimeScale(), &taken);
	const double took = secondsSince(start);
	check(paused, fmt("it plays to its last frame and pauses there (%d engine frames, %.1f s)", taken, took));
	// The window's pixels steady (no fade of the screen still running): two
	// grabs five frames apart the same there.
	int w = 0, h = 0;
	std::vector<uint8_t> shot;
	double change = -1;
	for (int tries = 0; tries < 40; ++tries)
	{
		frames(5);
		std::vector<uint8_t> next = grab(w, h);
		if (shot.size() == next.size() && !shot.empty())
		{
			double d = 0;
			for (int y = winY; y < winY + winH; ++y)
				for (int x = winX; x < winX + winW; ++x)
					for (int k = 0; k < 3; ++k)
						d += std::abs(int(shot[(size_t(y) * w + x) * 4 + k]) - int(next[(size_t(y) * w + x) * 4 + k]));
			change = d / (double(winW) * winH * 3);
			if (change < 0.25)
			{
				shot.swap(next);
				break;
			}
		}
		shot.swap(next);
	}
	std::printf("movie: the window's mean change between the last two grabs %.3f\n", change);
	savePng("w3d_movie_window.png", shot, w, h);
	// The cells' means (a margin of 2 pixels inside each: the window's border
	// and the filtering at the cells' edges) against the grid.
	auto compare = [&](const std::vector<uint8_t> &img, bool swap, int &worst, int &bad) {
		worst = 0;
		bad = 0;
		for (int r = 0; r < rows; ++r)
			for (int c = 0; c < cols; ++c)
			{
				const int x0 = winX + c * winW / cols + 2, x1 = winX + (c + 1) * winW / cols - 2;
				const int y0 = winY + r * winH / rows + 2, y1 = winY + (r + 1) * winH / rows - 2;
				double sum[3] = { 0, 0, 0 };
				long n = 0;
				for (int y = y0; y < y1; ++y)
					for (int x = x0; x < x1; ++x)
					{
						const uint8_t *p = &img[(size_t(y) * w + x) * 4];
						sum[0] += swap ? p[2] : p[0], sum[1] += p[1], sum[2] += swap ? p[0] : p[2];
						++n;
					}
				for (int k = 0; k < 3; ++k)
				{
					const int d = int(std::lround(std::fabs(sum[k] / std::max(1L, n) - cells[(size_t(r) * cols + c) * 3 + k])));
					worst = std::max(worst, d);
					bad += d > tolerance;
				}
			}
	};
	int worst = 0, bad = 0;
	if (int(shot.size()) == w * h * 4 && winX + winW <= w && winY + winH <= h)
	{
		compare(shot, false, worst, bad);
		check(bad == 0, fmt("the window shows %s's frame %d as ffmpeg decodes it: %d x %d cells within %d per channel (worst %d, %d over)",
			title.c_str(), frame, cols, rows, tolerance, worst, bad));
		// The grid tells a red-blue swap and an empty window apart (self-tests).
		int sw = 0, sb = 0;
		compare(shot, true, sw, sb);
		std::vector<uint8_t> black(shot.size(), 0);
		int bw = 0, bb = 0;
		compare(black, false, bw, bb);
		check(sb > 0 && bb > 0, fmt("the grid rejects the frame with red and blue swapped (%d cells over, worst %d) and a black window (%d over)",
			sb, sw, bb));
	}
	else
		check(false, "the back buffer holds the window");
	videos.stopAndRemoveMovie(win);
	TheWindowManager->winDestroy(win);
	frames(2);
	const NativeVideoRecord *closed = lastRecord(title.c_str(), true);
	check(closed && closed->renderFailures == 0 && closed->renders > 0 && closed->stats.restarts == 1,
		fmt("the window's stream drew %d frames, none failed, and wrapped once (the window manager's end test)", closed ? closed->renders : -1));

	// Missing and damaged movies: the engine goes on.
	check(TheVideoPlayer->open("Batch42NotInVideoIni") == nullptr, "a title Video.ini does not name opens nothing");
	const std::filesystem::path root = overlayRoot();
	const std::filesystem::path source = findNoCase(root, std::string("Data/") + GetRegistryLanguage().str() + "/Movies/EA_LOGO.BIK");
	std::vector<uint8_t> bytes;
	check(!source.empty() && readAll(source, bytes) && bytes.size() > 100000, "the overlay's EA logo read (the damaged copies' source)");
	const std::filesystem::path movies = findNoCase(root, "Data/Movies");
	std::vector<uint8_t> cut(bytes.begin(), bytes.begin() + bytes.size() / 3);
	std::vector<uint8_t> noisy = bytes;
	std::mt19937 rng(42);
	for (int i = 0; i < 200; ++i)
		noisy[4096 + rng() % (noisy.size() - 4096)] = uint8_t(rng());
	check(!movies.empty() && replaceInOverlay(movies / "Batch42Cut.bik", cut) && replaceInOverlay(movies / "Batch42Noisy.bik", noisy) &&
			replaceInOverlay(movies / "Batch42Garbage.bik", std::vector<uint8_t>(2000, 0x33)),
		"three damaged movies written into the overlay's Data/Movies (a third of the logo, the logo with 200 bytes changed, 2000 bytes of garbage)");
	const char *names[] = { "Batch42Missing", "Batch42Cut", "Batch42Noisy", "Batch42Garbage" };
	for (const char *name : names)
	{
		Video v;
		v.m_filename = name;
		v.m_internalName = name;
		TheVideoPlayer->addVideo(&v);
	}
	// Missing: Display::playMovie plays nothing (as binkw32's BinkOpen failing).
	TheDisplay->playMovie("Batch42Missing");
	const NativeVideoRecord *missing = lastRecord("Batch42Missing", false);
	check(!TheDisplay->isMoviePlaying() && missing && !missing->opened && missing->why == "no such file",
		fmt("a movie whose file is missing plays nothing (%s)", missing ? missing->why.c_str() : "?"));
	TheDisplay->playMovie("Batch42Garbage");
	const NativeVideoRecord *garbage = lastRecord("Batch42Garbage", false);
	check(!TheDisplay->isMoviePlaying() && garbage && !garbage->opened, fmt("a file that is not Bink plays nothing (%s)", garbage ? garbage->why.c_str() : "?"));
	// Cut and noisy: Display plays what decodes and stops at the end.
	for (const char *name : { "Batch42Cut", "Batch42Noisy" })
	{
		TheDisplay->playMovie(name);
		const bool playing = TheDisplay->isMoviePlaying();
		const bool ended = framesUntilSeconds([] { return !TheDisplay->isMoviePlaying(); }, 30.0);
		const NativeVideoRecord *r = lastRecord(name, true);
		check(playing && ended && r && r->lastIndex == r->frameCount - 1,
			fmt("%s plays full screen and ends (%d frames decoded, %d decode errors, ended early %d, the last index %d)", name,
				r ? r->stats.decoded : -1, r ? r->stats.decodeErrors : -1, r ? int(r->stats.endedEarly) : -1, r ? r->lastIndex : -1));
	}
	// The loading screens' blocking loop over the cut copy ends too.
	{
		VideoStreamInterface *s = TheVideoPlayer->open("Batch42Cut");
		const auto t0 = std::chrono::steady_clock::now();
		while (s && s->frameIndex() < s->frameCount() - 1 && secondsSince(t0) < 30.0)
		{
			if (!s->isFrameReady())
			{
				SDL_Delay(1);
				continue;
			}
			s->frameDecompress();
			s->frameNext();
		}
		check(s && s->frameIndex() == s->frameCount() - 1, fmt("the loading screens' loop over the cut copy ends (%.1f s)", secondsSince(t0)));
		if (s)
			s->close();
	}
	frames(5);
	check(menuUp(), "the main menu is still up afterwards");
	return s_failures;
#endif
}

} // namespace w3dframe
