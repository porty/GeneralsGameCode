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

// The game window of the SDL3 platform layer (native builds,
// RTS_BUILD_SDL3_DEVICE): creates the SDL window (WinMain's
// initializeAppWindows role) and pumps SDL's events into the keyboard and mouse
// (the window procedure's role). Renderer independent: the window has no
// graphics API attached yet. Without a display, SDL's "dummy" video driver
// works (SDL_VIDEO_DRIVER=dummy), which the tests use.
#pragma once

#include "Lib/BaseType.h"

struct SDL_Window;
class SDL3Keyboard;
class SDL3Mouse;

class SDL3Window
{
public:
	SDL3Window();
	~SDL3Window();

	// SDL_Init(VIDEO) and the window; false (and the SDL error) on failure, and
	// false if this object already has a window (destroy() it first).
	Bool create(const char *title, Int width, Int height, Bool windowed);
	void destroy();
	SDL_Window *getWindow() const { return m_window; }
	const char *getVideoDriver() const;
	const char *getLastError() const;

	// Where pumped input goes (either may be null); they must outlive the window
	// or be replaced with null first.
	void setInput(SDL3Keyboard *keyboard, SDL3Mouse *mouse);
	// Drains SDL's event queue; returns the events taken. quitRequested() is set
	// by SDL_EVENT_QUIT or a close request; focus changes go to the mouse.
	Int pumpEvents();
	Bool quitRequested() const { return m_quit; }
	Bool hasFocus() const { return m_focus; }

private:
	SDL_Window *m_window;
	SDL3Keyboard *m_keyboard;
	SDL3Mouse *m_mouse;
	Bool m_initialized;
	Bool m_quit;
	Bool m_focus;
};
