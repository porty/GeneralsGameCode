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
//   a detached POSIX thread running the routine; the handle is released by
//   CloseHandle and does not keep the thread (as Windows' does not). Only
//   thread handles CreateThread made are accepted. CREATE_SUSPENDED and a
//   thread id are not supported (no caller asks).
//
// - GetCursorPos / ScreenToClient (W3DWaterTracks' debug editing places
//   water at the cursor): SDL's global mouse position, made relative to the
//   window's position as the shim keeps it (D3D8Shim/Window.h).
//
// SetCursor stays declared only: its one caller natively would be W3DMouse,
// which is not built (its base Win32Mouse is the Windows device; SDL3Mouse is
// the mouse).

#include "windows.h"
#include "D3D8Shim/Window.h"

#include <SDL3/SDL.h>

#include <climits>
#include <mutex>
#include <new>
#include <pthread.h>
#include <set>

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
	LPTHREAD_START_ROUTINE start;
	LPVOID parameter;
};

std::mutex g_handleMutex;
std::set<HANDLE> g_threadHandles;
char g_handleTags[1];

void *threadMain(void *argument)
{
	Thread *t = static_cast<Thread *>(argument);
	const LPTHREAD_START_ROUTINE start = t->start;
	const LPVOID parameter = t->parameter;
	delete t;
	start(parameter);
	return nullptr;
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
	Thread *t = new (std::nothrow) Thread{ start, parameter };
	if (!t)
		return nullptr;
	pthread_attr_t attributes;
	pthread_attr_init(&attributes);
	pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
	if (stackSize)
		pthread_attr_setstacksize(&attributes, stackSize < PTHREAD_STACK_MIN ? PTHREAD_STACK_MIN : stackSize);
	pthread_t thread;
	const int error = pthread_create(&thread, &attributes, threadMain, t);
	pthread_attr_destroy(&attributes);
	if (error != 0)
	{
		delete t;
		return nullptr;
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
	point->x -= state.x;
	point->y -= state.y;
	return TRUE;
}
