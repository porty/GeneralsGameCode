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

// The mouse of the SDL3 platform layer (native builds, RTS_BUILD_SDL3_DEVICE):
// SDL mouse button, motion and wheel events, fed by SDL3Window's event pump,
// become the engine's buffered MouseIO events (as Win32Mouse does with window
// messages). Double clicks come from SDL's click count. Cursors are SDL's
// system cursors until the renderer draws the game's own.
#pragma once

#include "GameClient/Mouse.h"

union SDL_Event;
struct SDL_Window;
struct SDL_Cursor;

class SDL3Mouse : public Mouse
{
public:
	SDL3Mouse();
	virtual ~SDL3Mouse() override;

	virtual void init() override;
	// The device part of init (after Mouse::init): positions are absolute.
	void initDevice();
	virtual void initCursorResources() override;
	virtual void setCursor(MouseCursor cursor) override;
	virtual void setVisibility(Bool visible) override;

	// The window whose capture (grab) capture() sets; may be null.
	void setWindow(SDL_Window *window) { m_window = window; }
	// An SDL mouse event; others are ignored. Returns whether it was queued.
	Bool addEvent(const SDL_Event &event);
	// The next buffered event, as Mouse::updateMouseData asks for it (public for tests).
	UnsignedByte readEvent(MouseIO *result) { return getMouseEvent(result, TRUE); }

protected:
	virtual void capture() override;
	virtual void releaseCapture() override;
	virtual UnsignedByte getMouseEvent(MouseIO *result, Bool flush) override;

private:
	enum { QUEUE_SIZE = Mouse::NUM_MOUSE_EVENTS };
	MouseIO m_queue[QUEUE_SIZE];
	Int m_head;
	Int m_count;
	SDL_Window *m_window;
	SDL_Cursor *m_arrow;
	SDL_Cursor *m_hand;
	SDL_Cursor *m_crosshair;
	SDL_Cursor *m_wait;
};
