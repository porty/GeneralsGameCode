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

// The SDL3 platform layer's mouse (SDL3Mouse.h).
#include "Precompiled/PreRTSPortable.h"

#include "SDL3Device/GameClient/SDL3Mouse.h"

#include <SDL3/SDL.h>

SDL3Mouse::SDL3Mouse() :
	m_head(0), m_count(0), m_window(nullptr), m_arrow(nullptr), m_hand(nullptr), m_crosshair(nullptr), m_wait(nullptr)
{
}

SDL3Mouse::~SDL3Mouse()
{
	for (SDL_Cursor *c : { m_arrow, m_hand, m_crosshair, m_wait })
		if (c)
			SDL_DestroyCursor(c);
}

void SDL3Mouse::init()
{
	Mouse::init();
	initDevice();
}

void SDL3Mouse::initDevice()
{
	// As Win32Mouse::init: the events carry the cursor position, not deltas.
	m_inputMovesAbsolute = TRUE;
}

void SDL3Mouse::initCursorResources()
{
	if (m_arrow == nullptr)
	{
		m_arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
		m_hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
		m_crosshair = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_CROSSHAIR);
		m_wait = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT);
	}
}

void SDL3Mouse::setCursor(MouseCursor cursor)
{
	// The game's animated cursors need the renderer; until then, system cursors.
	Mouse::setCursor(cursor);
	SDL_Cursor *c = m_arrow;
	switch (cursor)
	{
		case NONE: SDL_HideCursor(); return;
		case CROSS: case ATTACK_OBJECT: case FORCE_ATTACK_GROUND: case FORCE_ATTACK_OBJECT: c = m_crosshair; break;
		case SELECTING: case MOVETO: case ATTACKMOVETO: c = m_hand; break;
		default: break;
	}
	if (c)
		SDL_SetCursor(c);
	if (m_visible)
		SDL_ShowCursor();
}

void SDL3Mouse::setVisibility(Bool visible)
{
	Mouse::setVisibility(visible);
	if (visible)
		SDL_ShowCursor();
	else
		SDL_HideCursor();
}

void SDL3Mouse::capture()
{
	if (m_window && SDL_SetWindowMouseGrab(m_window, true))
		onCursorCaptured(TRUE);
}

void SDL3Mouse::releaseCapture()
{
	if (m_window && SDL_SetWindowMouseGrab(m_window, false))
		onCursorCaptured(FALSE);
}

Bool SDL3Mouse::addEvent(const SDL_Event &event)
{
	MouseIO io;
	io.leftState = io.middleState = io.rightState = MBS_None;
	io.leftEvent = io.middleEvent = io.rightEvent = 0;
	io.pos.x = io.pos.y = 0;
	io.deltaPos.x = io.deltaPos.y = 0;
	io.wheelPos = 0;
	switch (event.type)
	{
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
		{
			// As Win32Mouse::translateEvent: down, up, or a double click. Windows
			// sends WM_*BUTTONDBLCLK for the second click of a pair and a plain down
			// for the third, so even click counts are double clicks.
			const Bool down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
			const MouseButtonState state = down ? ((event.button.clicks % 2) == 0 ? MBS_DoubleClick : MBS_Down) : MBS_Up;
			if (event.button.button == SDL_BUTTON_LEFT)
				io.leftState = state;
			else if (event.button.button == SDL_BUTTON_RIGHT)
				io.rightState = state;
			else if (event.button.button == SDL_BUTTON_MIDDLE)
				io.middleState = state;
			else
				return FALSE;
			io.pos.x = (Int)event.button.x;
			io.pos.y = (Int)event.button.y;
			io.time = (UnsignedInt)SDL_NS_TO_MS(event.button.timestamp);
			break;
		}
		case SDL_EVENT_MOUSE_MOTION:
			io.pos.x = (Int)event.motion.x;
			io.pos.y = (Int)event.motion.y;
			io.time = (UnsignedInt)SDL_NS_TO_MS(event.motion.timestamp);
			break;
		case SDL_EVENT_MOUSE_WHEEL:
		{
			// Windows reports WHEEL_DELTA (120) per notch, positive away from the user.
			const Real notches = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
			io.wheelPos = (Int)(notches * 120.0f);
			io.pos.x = (Int)event.wheel.mouse_x;
			io.pos.y = (Int)event.wheel.mouse_y;
			io.time = (UnsignedInt)SDL_NS_TO_MS(event.wheel.timestamp);
			break;
		}
		default:
			return FALSE;
	}
	if (m_count == QUEUE_SIZE)
		return FALSE;
	m_queue[(m_head + m_count) % QUEUE_SIZE] = io;
	++m_count;
	return TRUE;
}

UnsignedByte SDL3Mouse::getMouseEvent(MouseIO *result, Bool flush)
{
	if (m_count == 0)
		return MOUSE_NONE;
	*result = m_queue[m_head];
	if (flush)
	{
		m_head = (m_head + 1) % QUEUE_SIZE;
		--m_count;
	}
	return MOUSE_OK;
}
