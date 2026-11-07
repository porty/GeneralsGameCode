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

// The SDL3 platform layer's game window (SDL3Window.h).
#include "Precompiled/PreRTSPortable.h"

#include "SDL3Device/GameClient/SDL3Window.h"
#include "SDL3Device/GameClient/SDL3Keyboard.h"
#include "SDL3Device/GameClient/SDL3Mouse.h"

#include <SDL3/SDL.h>

SDL3Window::SDL3Window() :
	m_window(nullptr), m_keyboard(nullptr), m_mouse(nullptr), m_initialized(FALSE), m_quit(FALSE), m_focus(TRUE)
{
}

SDL3Window::~SDL3Window()
{
	destroy();
}

Bool SDL3Window::create(const char *title, Int width, Int height, Bool windowed)
{
	// One window per object: a second create would leak the first.
	if (m_window)
		return FALSE;
	if (!m_initialized)
	{
		if (!SDL_Init(SDL_INIT_VIDEO))
			return FALSE;
		m_initialized = TRUE;
	}
	SDL_WindowFlags flags = windowed ? 0 : SDL_WINDOW_FULLSCREEN;
	m_window = SDL_CreateWindow(title, width, height, flags);
	if (m_window && m_mouse)
		m_mouse->setWindow(m_window);
	return m_window != nullptr;
}

void SDL3Window::destroy()
{
	if (m_mouse)
		m_mouse->setWindow(nullptr);
	if (m_window)
	{
		SDL_DestroyWindow(m_window);
		m_window = nullptr;
	}
	if (m_initialized)
	{
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
		m_initialized = FALSE;
	}
}

const char *SDL3Window::getVideoDriver() const
{
	const char *driver = SDL_GetCurrentVideoDriver();
	return driver ? driver : "";
}

const char *SDL3Window::getLastError() const
{
	return SDL_GetError();
}

void SDL3Window::setInput(SDL3Keyboard *keyboard, SDL3Mouse *mouse)
{
	m_keyboard = keyboard;
	m_mouse = mouse;
	if (m_mouse)
		m_mouse->setWindow(m_window);
}

Int SDL3Window::pumpEvents()
{
	Int count = 0;
	SDL_Event event;
	while (SDL_PollEvent(&event))
	{
		++count;
		switch (event.type)
		{
			case SDL_EVENT_QUIT:
			case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
				m_quit = TRUE;
				break;
			case SDL_EVENT_WINDOW_FOCUS_GAINED:
				m_focus = TRUE;
				if (m_mouse)
					m_mouse->regainFocus();
				break;
			case SDL_EVENT_WINDOW_FOCUS_LOST:
				m_focus = FALSE;
				if (m_mouse)
					m_mouse->loseFocus();
				break;
			case SDL_EVENT_KEY_DOWN:
			case SDL_EVENT_KEY_UP:
				if (m_keyboard)
					m_keyboard->addEvent(event);
				break;
			case SDL_EVENT_MOUSE_BUTTON_DOWN:
			case SDL_EVENT_MOUSE_BUTTON_UP:
			case SDL_EVENT_MOUSE_MOTION:
			case SDL_EVENT_MOUSE_WHEEL:
				if (m_mouse)
					m_mouse->addEvent(event);
				break;
			default:
				break;
		}
	}
	return count;
}
