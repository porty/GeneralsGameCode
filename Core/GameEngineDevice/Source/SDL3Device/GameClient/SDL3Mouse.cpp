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

#include <cmath>

static_assert(SDL_SYSTEM_CURSOR_COUNT <= 32, "SDL3Mouse::MAX_SYSTEM_CURSORS is too small");

SDL3Mouse::SDL3Mouse() :
	m_head(0), m_count(0), m_window(nullptr), m_presentedWidth(0), m_presentedHeight(0), m_wheelRemainder(0.0), m_lostFocus(FALSE), m_osCursorShown(FALSE),
	m_osCursor(NONE)
{
	for (SDL_Cursor *&c : m_systemCursors)
		c = nullptr;
}

SDL3Mouse::~SDL3Mouse()
{
	for (SDL_Cursor *c : m_systemCursors)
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

Int SDL3Mouse::systemCursorFor(MouseCursor cursor)
{
	switch (cursor)
	{
		case NORMAL:
		case ARROW:
		case BUILD_PLACEMENT:
			return SDL_SYSTEM_CURSOR_DEFAULT;
		case SCROLL:
			return SDL_SYSTEM_CURSOR_MOVE;
		case CROSS:
		case ATTACK_OBJECT:
		case FORCE_ATTACK_OBJECT:
		case FORCE_ATTACK_GROUND:
		case SNIPE_VEHICLE:
		case LASER_GUIDED_MISSILES:
		case FIRE_FLAME:
		case FIRE_BOMB:
		case PARTICLE_UPLINK_CANNON:
			return SDL_SYSTEM_CURSOR_CROSSHAIR;
		case INVALID_BUILD_PLACEMENT:
		case GENERIC_INVALID:
		case STAB_ATTACK_INVALID:
		case PLACE_CHARGE_INVALID:
		case OUTRANGE:
			return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
		default:
			// Orders on a target (move, enter, repair, capture, ...).
			return SDL_SYSTEM_CURSOR_POINTER;
	}
}

SDL_Cursor *SDL3Mouse::cursorFor(MouseCursor cursor)
{
	const Int id = systemCursorFor(cursor);
	if (id < 0 || id >= MAX_SYSTEM_CURSORS)
		return nullptr;
	// Created on first use (SDL's dummy video driver has none: null).
	if (m_systemCursors[id] == nullptr)
		m_systemCursors[id] = SDL_CreateSystemCursor(SDL_SystemCursor(id));
	return m_systemCursors[id];
}

void SDL3Mouse::initCursorResources()
{
	// Win32Mouse loads every .ANI cursor here; the system cursors are made on first use.
}

// Win32Mouse::setCursor.
void SDL3Mouse::setCursor(MouseCursor cursor)
{
	Mouse::setCursor(cursor);
	// The cursor is not the game's while another window has the focus.
	if (m_lostFocus)
		return;
	if (cursor == NONE || !m_visible)
	{
		SDL_HideCursor();
		m_osCursorShown = FALSE;
	}
	else
	{
		if (SDL_Cursor *c = cursorFor(cursor))
			SDL_SetCursor(c);
		SDL_ShowCursor();
		m_osCursorShown = TRUE;
		m_osCursor = cursor;
	}
	m_currentCursor = cursor;
}

// Win32Mouse::setVisibility: the current cursor again, shown or hidden.
void SDL3Mouse::setVisibility(Bool visible)
{
	Mouse::setVisibility(visible);
	SDL3Mouse::setCursor(getMouseCursor());
}

void SDL3Mouse::loseFocus()
{
	Mouse::loseFocus();
	m_lostFocus = TRUE;
}

void SDL3Mouse::regainFocus()
{
	Mouse::regainFocus();
	m_lostFocus = FALSE;
}

// Win32Mouse::capture: confined to the window (ClipCursor to the client area there).
void SDL3Mouse::capture()
{
	if (m_window && SDL_SetWindowMouseGrab(m_window, true))
		onCursorCaptured(TRUE);
}

void SDL3Mouse::releaseCapture()
{
	if (m_window == nullptr || SDL_SetWindowMouseGrab(m_window, false))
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
	io.time = 0;
	// SDL reports window coordinates; the engine works in pixels (they differ
	// on high density displays), and in the presented image's pixels when it
	// is stretched over the window's (setPresentedSize).
	const Real density = m_window ? SDL_GetWindowPixelDensity(m_window) : 1.0f;
	Real scaleX = density > 0.0f ? density : 1.0f, scaleY = scaleX;
	Int pixelsW = 0, pixelsH = 0;
	if (m_window && m_presentedWidth > 0 && m_presentedHeight > 0 && SDL_GetWindowSizeInPixels(m_window, &pixelsW, &pixelsH) && pixelsW > 0
		&& pixelsH > 0)
	{
		scaleX *= Real(m_presentedWidth) / Real(pixelsW);
		scaleY *= Real(m_presentedHeight) / Real(pixelsH);
	}
	Real x = 0.0f, y = 0.0f;
	Uint64 timestamp = 0;
	switch (event.type)
	{
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
		{
			// As Win32Mouse::translateEvent: down, up, or a double click. Windows
			// sends WM_*BUTTONDBLCLK for the second click of a pair and a plain down
			// for the third, so even click counts are double clicks. Other buttons
			// (X1, X2) are not the game's, as on Windows.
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
			x = event.button.x;
			y = event.button.y;
			timestamp = event.button.timestamp;
			break;
		}
		case SDL_EVENT_MOUSE_MOTION:
			x = event.motion.x;
			y = event.motion.y;
			timestamp = event.motion.timestamp;
			break;
		case SDL_EVENT_MOUSE_WHEEL:
		{
			// Windows reports WHEEL_DELTA (120) per notch, positive away from the
			// user, already in the direction the user set (natural scrolling):
			// SDL's value is too (SDL_MOUSEWHEEL_FLIPPED only says it was
			// flipped), so it is taken as it is. High resolution wheels report
			// fractions of a notch: they add up, and whole WHEEL_DELTA units go
			// to the engine (as Windows' drivers send them), the rest is kept.
			m_wheelRemainder += double(event.wheel.y) * 120.0;
			// (A float's 0.005 * 120 is 0.59999999: ten of them are 6 units.)
			const double units = m_wheelRemainder + (m_wheelRemainder < 0.0 ? -1e-4 : 1e-4);
			io.wheelPos = Int(units > 0.0 ? std::floor(units) : std::ceil(units));
			if (io.wheelPos == 0)
				return FALSE;
			m_wheelRemainder -= io.wheelPos;
			x = event.wheel.mouse_x;
			y = event.wheel.mouse_y;
			timestamp = event.wheel.timestamp;
			break;
		}
		default:
			return FALSE;
	}
	if (m_areaW > 0 && m_areaH > 0 && m_presentedWidth > 0 && m_presentedHeight > 0)
	{
		// The image on a part of the window (setPresentedArea): from that
		// part's pixels, within the image.
		const Real px = x * (density > 0.0f ? density : 1.0f) - Real(m_areaX), py = y * (density > 0.0f ? density : 1.0f) - Real(m_areaY);
		const Int ix = Int(std::floor(px * Real(m_presentedWidth) / Real(m_areaW)));
		const Int iy = Int(std::floor(py * Real(m_presentedHeight) / Real(m_areaH)));
		io.pos.x = ix < 0 ? 0 : (ix >= m_presentedWidth ? m_presentedWidth - 1 : ix);
		io.pos.y = iy < 0 ? 0 : (iy >= m_presentedHeight ? m_presentedHeight - 1 : iy);
	}
	else
	{
		io.pos.x = Int(std::floor(x * scaleX));
		io.pos.y = Int(std::floor(y * scaleY));
	}
	io.time = UnsignedInt(SDL_NS_TO_MS(timestamp));
	// Motion is coalesced as Windows coalesces WM_MOUSEMOVE (only the latest
	// position is posted while one is unread): a motion replaces a motion
	// queued last, so a flood of motion between two frames (a high-rate
	// mouse) cannot fill the queue and lose the buttons that follow. Motion
	// does not pass a button or wheel event (their order is kept).
	const Bool motion = event.type == SDL_EVENT_MOUSE_MOTION;
	if (motion && m_count > 0)
	{
		MouseIO &last = m_queue[(m_head + m_count - 1) % QUEUE_SIZE];
		if (last.leftState == MBS_None && last.middleState == MBS_None && last.rightState == MBS_None && last.wheelPos == 0)
		{
			last = io;
			return TRUE;
		}
	}
	if (m_count == QUEUE_SIZE)
		return FALSE;	// as Win32Mouse::addWin32Event: a full buffer loses the event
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
