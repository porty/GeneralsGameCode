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

// The Win32 calls the shim declares for the W3D device layer and leaves to
// the platform layer (WinUser.h, WinBase.h: "declared only"), answered over
// SDL3 and POSIX threads (library rts_d3d8_shim_gl, batch 37):
//
// - GetAsyncKeyState (W3DWaterTracks' debug keys): SDL's keyboard state for
//   the virtual keys WinUser.h defines, letters and digits; bit 15 set while
//   the key is down. Windows' bit 0 ("pressed since the last call") is not
//   kept (documented as unreliable by Windows itself).
// - CreateThread / CloseHandle (W3DScreenshot saves on a thread of its own):
//   a POSIX thread running the routine; the handle is released by
//   CloseHandle and does not keep the thread (as Windows' does not). Only
//   thread handles CreateThread made are accepted. CREATE_SUSPENDED and a
//   thread id are not supported (no caller asks). The threads are joinable,
//   not detached: one still running when the process ends would run during
//   exit() (static destructors, the engine's allocator gone), so the entry
//   point joins them at its teardown (d3d8shim::joinPlatformThreads, before
//   the memory manager goes: the screenshot thread allocates), and an atexit
//   handler joins any left; finished threads are joined as new ones start.
//
// - GetCursorPos / ScreenToClient (W3DWaterTracks' debug editing places
//   water at the cursor): SDL's global mouse position, made relative to the
//   window's position: SDL's at the call for a GLWindow's HWND, else the
//   shim's (D3D8Shim/Window.h).
//
// SetCursor stays declared only: its one caller natively would be W3DMouse,
// which is not built (its base Win32Mouse is the Windows device; SDL3Mouse is
// the mouse).

#include "windows.h"
#include "D3D8Shim/Window.h"

#include <SDL3/SDL.h>

#include "D3D8Shim/GLWindow.h"
#include "Utility/native_thread_hooks.h"

#include <atomic>
#include <climits>
#include <cstdlib>
#include <mutex>
#include <new>
#include <pthread.h>
#include <set>
#include <vector>

namespace
{

SDL_Scancode scancodeFor(int key)
{
	if (key >= 'A' && key <= 'Z')
		return SDL_Scancode(SDL_SCANCODE_A + (key - 'A'));
	if (key >= '1' && key <= '9')
		return SDL_Scancode(SDL_SCANCODE_1 + (key - '1'));
	if (key == '0')
		return SDL_SCANCODE_0;
	if (key >= VK_F1 && key <= VK_F12)
		return SDL_Scancode(SDL_SCANCODE_F1 + (key - VK_F1));
	switch (key)
	{
	case VK_BACK: return SDL_SCANCODE_BACKSPACE;
	case VK_TAB: return SDL_SCANCODE_TAB;
	case VK_RETURN: return SDL_SCANCODE_RETURN;
	case VK_ESCAPE: return SDL_SCANCODE_ESCAPE;
	case VK_SPACE: return SDL_SCANCODE_SPACE;
	case VK_LEFT: return SDL_SCANCODE_LEFT;
	case VK_UP: return SDL_SCANCODE_UP;
	case VK_RIGHT: return SDL_SCANCODE_RIGHT;
	case VK_DOWN: return SDL_SCANCODE_DOWN;
	case VK_INSERT: return SDL_SCANCODE_INSERT;
	case VK_DELETE: return SDL_SCANCODE_DELETE;
	default: return SDL_SCANCODE_UNKNOWN;
	}
}

struct Thread
{
	LPTHREAD_START_ROUTINE start = nullptr;
	LPVOID parameter = nullptr;
	pthread_t thread = {};
	std::atomic<bool> done{ false };
};

std::mutex g_handleMutex;
std::set<HANDLE> g_threadHandles;
char g_handleTags[1];
// Every thread CreateThread started and nobody joined yet (g_handleMutex).
std::vector<Thread *> g_threads;
bool g_atexitSet = false;

void *threadMain(void *argument)
{
	Thread *t = static_cast<Thread *>(argument);
	// The native thread hooks (batch 39b: the client's alternate signal
	// stack for this thread, FatalSignal.h).
	const rts::NativeThreadScope hooks;
	t->start(t->parameter);
	t->done.store(true);
	return nullptr;
}

/// Joins the threads in THREADS and frees their records.
void joinAll(std::vector<Thread *> &threads)
{
	for (Thread *t : threads)
	{
		pthread_join(t->thread, nullptr);
		delete t;
	}
	threads.clear();
}

/// Takes the finished threads (all with ALL) out of the list.
std::vector<Thread *> takeThreads(bool all)
{
	std::vector<Thread *> taken;
	std::lock_guard<std::mutex> lock(g_handleMutex);
	for (size_t i = 0; i < g_threads.size();)
		if (all || g_threads[i]->done.load())
		{
			try
			{
				taken.push_back(g_threads[i]);
			}
			catch (const std::bad_alloc &)
			{
				break;	// joined later
			}
			g_threads[i] = g_threads.back();
			g_threads.pop_back();
		}
		else
			++i;
	return taken;
}

void joinAtExit()
{
	d3d8shim::joinPlatformThreads();
}

} // namespace

SHORT GetAsyncKeyState(int key)
{
	const SDL_Scancode code = scancodeFor(key);
	int count = 0;
	const bool *state = SDL_GetKeyboardState(&count);
	bool down = false;
	if (key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU)
	{
		const SDL_Keymod mod = SDL_GetModState();
		down = (key == VK_SHIFT && (mod & SDL_KMOD_SHIFT)) || (key == VK_CONTROL && (mod & SDL_KMOD_CTRL))
			|| (key == VK_MENU && (mod & SDL_KMOD_ALT));
	}
	else if (state && code != SDL_SCANCODE_UNKNOWN && int(code) < count)
		down = state[code];
	return down ? SHORT(0x8000) : SHORT(0);
}

HANDLE CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T stackSize, LPTHREAD_START_ROUTINE start, LPVOID parameter, DWORD flags,
	LPDWORD threadId)
{
	if (!start || flags != 0 || threadId)
		return nullptr;
	{
		std::vector<Thread *> finished = takeThreads(false);
		joinAll(finished);
	}
	Thread *t = new (std::nothrow) Thread;
	if (!t)
		return nullptr;
	t->start = start;
	t->parameter = parameter;
	{
		// Room in the list first: a started thread is always joinable later.
		std::lock_guard<std::mutex> lock(g_handleMutex);
		try
		{
			g_threads.reserve(g_threads.size() + 1);
		}
		catch (const std::bad_alloc &)
		{
			delete t;
			return nullptr;
		}
		if (!g_atexitSet)
			g_atexitSet = std::atexit(joinAtExit) == 0;
	}
	pthread_attr_t attributes;
	pthread_attr_init(&attributes);
	if (stackSize)
		pthread_attr_setstacksize(&attributes, stackSize < PTHREAD_STACK_MIN ? PTHREAD_STACK_MIN : stackSize);
	const int error = pthread_create(&t->thread, &attributes, threadMain, t);
	pthread_attr_destroy(&attributes);
	if (error != 0)
	{
		delete t;
		return nullptr;
	}
	{
		std::lock_guard<std::mutex> lock(g_handleMutex);
		g_threads.push_back(t);	// reserved above
	}
	// A handle is a distinct non-null value per live handle: an allocation
	// of one byte, released by CloseHandle.
	HANDLE handle = new (std::nothrow) char;
	if (!handle)
		return &g_handleTags[0];	// the thread runs; a fixed handle CloseHandle accepts
	std::lock_guard<std::mutex> lock(g_handleMutex);
	try
	{
		g_threadHandles.insert(handle);
	}
	catch (const std::bad_alloc &)
	{
		delete static_cast<char *>(handle);
		return &g_handleTags[0];
	}
	return handle;
}

BOOL CloseHandle(HANDLE handle)
{
	if (handle == &g_handleTags[0])
		return TRUE;
	std::lock_guard<std::mutex> lock(g_handleMutex);
	if (g_threadHandles.erase(handle) != 1)
		return FALSE;
	delete static_cast<char *>(handle);
	return TRUE;
}

BOOL GetCursorPos(LPPOINT point)
{
	if (!point)
		return FALSE;
	float x = 0.0f, y = 0.0f;
	SDL_GetGlobalMouseState(&x, &y);
	point->x = LONG(x);
	point->y = LONG(y);
	return TRUE;
}

BOOL ScreenToClient(HWND window, LPPOINT point)
{
	d3d8shim::WindowState state;
	if (!point || !d3d8shim::windowState(window, state))
		return FALSE;
	// A GLWindow's HWND: where SDL has the window now (moves the shim has
	// not been told of yet included); else the shim's position.
	int x = state.x, y = state.y;
	if (SDL_Window *sdl = d3d8shim::glWindowFor(window))
		if (!SDL_GetWindowPosition(sdl, &x, &y))
			x = state.x, y = state.y;
	point->x -= x;
	point->y -= y;
	return TRUE;
}

namespace d3d8shim
{

void joinPlatformThreads()
{
	std::vector<Thread *> all = takeThreads(true);
	joinAll(all);
}

uint32_t platformThreads()
{
	std::lock_guard<std::mutex> lock(g_handleMutex);
	return uint32_t(g_threads.size());
}

} // namespace d3d8shim
