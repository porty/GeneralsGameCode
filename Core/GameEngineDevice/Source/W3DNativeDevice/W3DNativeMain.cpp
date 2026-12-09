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

// The native W3D client's entry point (native builds; batch 38): what
// WinMain is on Windows (GeneralsMD/Code/Main/WinMain.cpp), in its order:
// the string and memory pool critical sections, the memory manager, the
// startup command line (the process's own: -win, -xres, -mod, -nologo, ...,
// parsed by CommandLine.cpp as on Windows), the application window (the
// shim's SDL3 / OpenGL window, shown), the version, the single-instance
// check, then GameMain() (the engine's: the frame pacer, CreateGameEngine,
// init, the main loop until the engine quits: the window's close request
// outside a match, the menus' Exit), and the teardown.
//
// The engine runs in the working directory (the install's data are read
// relative to it, as on Windows; -setCwd moves it); user data (Options.ini,
// saves, replays, screenshots) go to $XDG_DATA_HOME / $HOME. The launcher
// Tests/Native/tools/native_client.sh runs it from the install with the
// install read-only (bwrap) and HOME / XDG_* in a scratch directory.
//
// Environment (the client's own; the game's options are its command line):
//   RTS_NATIVE_AUDIO=openal   the OpenAL Soft audio manager (when built with
//                             RTS_BUILD_OPENAL_AUDIO), else the device-free one
//   RTS_NATIVE_CURSOR=os|drawn  the cursor display (W3DNativeMouse.h)
//   RTS_NATIVE_HIDDEN_WINDOW=1  the window never shown (tests: SDL's
//                             offscreen driver)
//   RTS_NATIVE_FULLSCREEN=exclusive  full screen (the game's default without
//                             -win; GameData.ini's Windowed) switches the
//                             display to the resolution's mode when it has
//                             one; otherwise (the default, "desktop") a
//                             borderless window over the display at the
//                             desktop's mode, the back buffer shown over it
//                             (batch 43; D3D8Shim/DisplayModes.h; another
//                             value is logged and means "desktop")
//   RTS_NATIVE_FULLSCREEN_SCALE=stretch  full screen stretches the back
//                             buffer over the display; otherwise (the
//                             default, "aspect") its aspect is kept, black
//                             bars around it (batch 43b)
//   RTS_NATIVE_CLIENT_FRAMES=N  after N frames (each engine frame and each
//                             loading screen step), a close request, as the
//                             window's close button (tests, smoke runs)
//   RTS_NATIVE_CLIENT_SCREENSHOT=N  the engine's own screenshot at frame N
//                             (W3DScreenshot: the user data's Screenshots)
//   RTS_NATIVE_CLIENT_RAISE=N:WHAT  at frame N (tests of the fatal-signal
//                             report, FatalSignal.h): a number, that signal
//                             raised; segv, a write through a null pointer;
//                             fpe, an integer division by zero (arm64: no
//                             fault there, so SIGFPE raised after it); ill,
//                             an illegal instruction (arm64: UDF #0); trap,
//                             __builtin_trap (UD2's SIGILL on x86, BRK's
//                             SIGTRAP on arm64); stack-thread, a stack
//                             overflow on a thread of the shim's CreateThread;
//                             exit=S, _Exit(S) (no signal: the launcher must
//                             not call it one)
//   RTS_NATIVE_CLIENT_SIGNAL_FILE=PATH  the fatal-signal report's marker
//                             (the launcher's evidence of a signal)
//
// A fatal signal (SIGSEGV, SIGABRT, ...) is reported on stderr with a
// backtrace before the process ends with it (FatalSignal.h; batch 39: a
// crash used to end the client without a word).

#include "Common/CommandLine.h"
#include "Common/CriticalSection.h"
#include "Common/GameEngine.h"
#include "Common/GameMemory.h"
#include "Common/GlobalData.h"
#include "Common/version.h"
#include "GameClient/ClientInstance.h"
#include "GameClient/Display.h"
#include "GameClient/Shell.h"
#include "GameClient/Water.h"
#include "GameClient/WindowLayout.h"
#include "W3DNativeDevice/FatalSignal.h"
#include "W3DNativeDevice/W3DNativeClient.h"

// The game's version (its build directory's Main: BuildVersion.h, GeneratedVersion.h).
#include "BuildVersion.h"
#include "GeneratedVersion.h"

#include <SDL3/SDL.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <windows.h>

extern Int GameMain();

namespace
{

CriticalSection critSec1, critSec2, critSec3, critSec4;

void crashHandler(const char *message)
{
	std::fprintf(stderr, "client: crash: %s\n", message ? message : "(no message)");
	std::fflush(stderr);
}

// The fault triggers of RTS_NATIVE_CLIENT_RAISE (tests of FatalSignal.h):
// real faults the kernel raises, not raise().
volatile int s_zero = 0, s_seven = 7;	// (not 1 / x: GCC turns that into a comparison)
int *volatile s_null = nullptr;

__attribute__((noinline)) int overflowStack(int depth)
{
	volatile char frame[4096];
	frame[0] = char(depth);
	return overflowStack(depth + 1) + frame[0];
}

DWORD WINAPI overflowThread(LPVOID)
{
	return DWORD(overflowStack(0));
}

void trigger(const std::string &what)
{
	if (what == "segv")
		*s_null = 1;
	else if (what == "fpe")
	{
		std::printf("client: %d\n", s_seven / s_zero);
#if defined(__aarch64__)
		// arm64's SDIV gives 0 for a division by zero, no fault: the report
		// of a raised SIGFPE instead (batch 45).
		raise(SIGFPE);
#endif
	}
	else if (what == "ill")
	{
#if defined(__aarch64__)
		__asm__ volatile(".inst 0x00000000");	// UDF #0 (__builtin_trap is BRK there: "trap")
#else
		__builtin_trap();
#endif
	}
	else if (what == "trap")
		__builtin_trap();
	else if (what == "stack-thread")
	{
		// A thread of the shim's CreateThread (W3DScreenshot's kind): its own
		// alternate signal stack from the thread hooks.
		if (HANDLE thread = CreateThread(nullptr, 0, overflowThread, nullptr, 0, nullptr))
			for (;;)
				SDL_Delay(1000);
	}
	else if (what.compare(0, 5, "exit=") == 0)
	{
		std::fflush(stdout);
		std::_Exit(std::atoi(what.c_str() + 5));	// (exit() would run the static destructors under the live engine)
	}
	else
		std::raise(std::atoi(what.c_str()));
}

long envNumber(const char *name)
{
	const char *v = std::getenv(name);
	return v && *v ? std::strtol(v, nullptr, 10) : 0;
}

/// The memory manager and critical sections go, last (WinMain's order).
void shutdownProcess()
{
	DebugSetCrashHandler(nullptr);
	// WaterSettings[] is a static array whose strings the water INI filled:
	// released while the allocator exists (their destructors run at exit).
	for (Int i = 0; i < TIME_OF_DAY_COUNT; ++i)
		WaterSettings[i] = WaterSetting();
	shutdownMemoryManager();
	TheAsciiStringCriticalSection = nullptr;
	TheUnicodeStringCriticalSection = nullptr;
	TheDmaCriticalSection = nullptr;
	TheMemoryPoolCriticalSection = nullptr;
}

} // namespace

int main(int, char **)
{
	// Line-buffered progress lines, also when the output is a pipe (a crash
	// must not swallow them).
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	w3dnative::installFatalSignalHandlers("client", std::getenv("RTS_NATIVE_CLIENT_SIGNAL_FILE"));
	TheAsciiStringCriticalSection = &critSec1;
	TheUnicodeStringCriticalSection = &critSec2;
	TheDmaCriticalSection = &critSec3;
	TheMemoryPoolCriticalSection = &critSec4;
	initMemoryManager();
	// The process's command line (CommandLine.cpp reads it as WinMain's does).
	CommandLine::parseCommandLineForStartup();
	DebugSetCrashHandler(crashHandler);

	if (TheGlobalData->m_headless)
	{
		std::fprintf(stderr, "client: -headless is the headless driver's (native_headless_engine); this client draws\n");
		shutdownProcess();
		return 1;
	}

	// WinMain's initializeAppWindows: 800 x 600 until W3DDisplay's device
	// sets the resolution (Options.ini's, or -xres / -yres): then the window
	// is windowed at the resolution's pixels or full screen (-win,
	// GameData.ini's Windowed; batch 43).
	std::string why;
	const bool hidden = envNumber("RTS_NATIVE_HIDDEN_WINDOW") != 0;
	// SDL's video subsystem and the GL library held to the process's end
	// (the window and its device go with the engine): the GL driver's own
	// allocations still alive at exit stay attributable to its library
	// (LeakSanitizer's suppressions name the driver by library; unloaded,
	// its frames are unknown), as the test driver does (w3d_frame.cpp).
	SDL_InitSubSystem(SDL_INIT_VIDEO);
	SDL_GL_LoadLibrary(nullptr);
	w3dnative::AppWindowOptions windowOptions;
	windowOptions.width = DEFAULT_DISPLAY_WIDTH;
	windowOptions.height = DEFAULT_DISPLAY_HEIGHT;
	windowOptions.hidden = hidden;
	windowOptions.fullscreen = std::getenv("RTS_NATIVE_FULLSCREEN");
	windowOptions.fullscreenScale = std::getenv("RTS_NATIVE_FULLSCREEN_SCALE");
	if (!w3dnative::createAppWindow(windowOptions, &why))
	{
		std::fprintf(stderr, "client: no OpenGL window: %s\n", why.c_str());
		shutdownProcess();
		return 1;
	}
	std::printf("client: window %s, video driver %s\n", hidden ? "hidden" : "shown", w3dnative::videoDriver());

	// WinMain's version info: the game's (its Main/CMakeLists.txt writes
	// BuildVersion.h and GeneratedVersion.h; Tests/Native/gameengine.cmake,
	// rts_native_game_version): Zero Hour 1.4.601, Generals 1.8.601. The
	// replay header and the executable CRC carry it.
	TheVersion = NEW Version;
	TheVersion->setVersion(VERSION_MAJOR, VERSION_MINOR, VERSION_BUILDNUM, VERSION_LOCALBUILDNUM, AsciiString(VERSION_BUILDUSER),
		AsciiString(VERSION_BUILDLOC), AsciiString(__TIME__), AsciiString(__DATE__));
	std::printf("client: version %s, number 0x%08X\n", TheVersion->getAsciiVersion().str(), TheVersion->getVersionNumber());
	if (!rts::ClientInstance::initialize())
	{
		std::fprintf(stderr, "client: Generals is already running (the client instance lock)\n");
		delete TheVersion;
		TheVersion = nullptr;
		w3dnative::destroyAppWindow();
		shutdownProcess();
		return 1;
	}

	// The test and smoke-run hooks: a close request after N frames, a
	// screenshot at frame N.
	const long closeAt = envNumber("RTS_NATIVE_CLIENT_FRAMES");
	const long shotAt = envNumber("RTS_NATIVE_CLIENT_SCREENSHOT");
	long raiseAt = 0;
	std::string raiseWhat;
	if (const char *r = std::getenv("RTS_NATIVE_CLIENT_RAISE"))
	{
		char *end = nullptr;
		raiseAt = std::strtol(r, &end, 10);
		if (end && *end == ':')
			raiseWhat = end + 1;
	}
	{
		static long s_frames = 0;
		static bool s_reported = false;
		w3dnative::setServiceHook([closeAt, shotAt, raiseAt, raiseWhat]() {
			++s_frames;
			if (s_frames == raiseAt && !raiseWhat.empty())
			{
				std::printf("client: %ld frames: raising %s %s (RTS_NATIVE_CLIENT_RAISE)\n", s_frames,
					raiseWhat.find_first_not_of("0123456789") == std::string::npos ? "signal" : "the fault", raiseWhat.c_str());
				trigger(raiseWhat);
			}
			if (!s_reported)
			{
				const w3dnative::DeviceReport r = w3dnative::deviceReport();
				if (r.haveDevice)
				{
					std::printf("client: GL %s; audio %s\n", r.renderer.c_str(), w3dnative::usingOpenAL() ? "OpenAL Soft" : "none (device-free)");
					s_reported = true;
				}
			}
			if (s_frames == shotAt && TheDisplay)
				TheDisplay->takeScreenShot(SCREENSHOT_PNG);
			if (s_frames == closeAt)
			{
				// Where the client is (batch 42: the launcher's intro test
				// checks the main menu follows the movies).
				WindowLayout *top = TheShell ? TheShell->top() : nullptr;
				std::printf("client: at the close request: shell %s, top screen %s, %s\n", TheShell && TheShell->isShellActive() ? "active" : "inactive",
					top ? top->getFilename().str() : "none", TheDisplay && TheDisplay->isMoviePlaying() ? "a movie playing" : "no movie playing");
				std::printf("client: %ld frames: a close request\n", s_frames);
				w3dnative::requestClose();
			}
		});
	}

	const Int exitcode = GameMain();
	std::printf("client: GameMain returned %d\n", int(exitcode));

	w3dnative::setServiceHook(std::function<void()>());
	delete TheVersion;
	TheVersion = nullptr;
	// After the engine released its device (WinMain's window goes last).
	w3dnative::destroyAppWindow();
	shutdownProcess();
	std::printf("client: shut down\n");
	return exitcode;
}
