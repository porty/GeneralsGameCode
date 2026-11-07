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

// The keyboard of the SDL3 platform layer (native builds, RTS_BUILD_SDL3_DEVICE):
// SDL key events, fed by SDL3Window's event pump, become the engine's key
// stream. Keys are reported as the DirectInput scan codes KeyDefs.h uses
// (the engine's key names, hot keys and options are written in them), so an
// SDL scan code is translated through a table.
#pragma once

#include "GameClient/Keyboard.h"

union SDL_Event;

class SDL3Keyboard : public Keyboard
{
public:
	SDL3Keyboard();
	virtual ~SDL3Keyboard() override;

	virtual Bool getCapsState() override;

	// An SDL key event (SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_UP); others are ignored.
	// Returns whether it was queued. When the queue is full the event is dropped
	// and the next getKey reports KEY_LOST, so Keyboard resets its key states
	// (as after a lost DirectInput device) instead of keeping a key down whose
	// key-up was lost.
	Bool addEvent(const SDL_Event &event);
	// The KeyDefs.h code of an SDL scan code (SDL_Scancode), KEY_NONE if none.
	static UnsignedByte translateScancode(Int sdlScancode);

protected:
	virtual void getKey(KeyboardIO *key) override;

private:
	enum { QUEUE_SIZE = 256 };
	struct QueuedKey
	{
		UnsignedByte key;
		Bool down;
	};
	QueuedKey m_queue[QUEUE_SIZE];
	Int m_head;		///< next to read
	Int m_count;	///< queued
	Bool m_overflowed;	///< a key event was dropped: report KEY_LOST, as a lost DirectInput device
};
