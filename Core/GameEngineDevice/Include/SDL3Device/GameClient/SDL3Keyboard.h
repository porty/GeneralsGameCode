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
// stream, as DirectInputKeyboard's buffered DirectInput data does on Windows.
//
// Keys are reported as the DirectInput scan codes KeyDefs.h uses (the engine's
// key names, hot keys and options are written in them). Like DirectInput's, they
// are key positions: an SDL scan code (a USB HID usage, also a position) is
// translated through a table. An event without a known scan code falls back to
// its key code: a printable key code by the US layout position of that
// character, a non-printable one (SDLK_ with SDLK_SCANCODE_MASK) by its scan code.
//
// Modifiers and repeats are the engine's (Keyboard::updateKeys tracks shift,
// control, alt and caps lock from the key events, Keyboard::checkKeyRepeat
// repeats held keys), so SDL's repeat events are dropped. Caps lock's state for
// getCapsState comes from the key events' modifier state (SDL's own state only
// before the first event). Text is the engine's too: without an input method
// (the native IME manager is a null one) text entry gadgets turn key events into
// characters through Keyboard::getPrintableKey; SDL's text input is not started.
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
	// The KeyDefs.h code of an SDL key code (SDL_Keycode), KEY_NONE if none.
	static UnsignedByte translateKeycode(UnsignedInt sdlKeycode);
	// What addEvent queues for a key event: the scan code's key, else the key code's.
	static UnsignedByte translateEvent(const SDL_Event &event);

	// Events queued and not read yet.
	Int getQueuedCount() const { return m_count; }
	// On a focus change (SDL3Window, before Keyboard::resetKeys): the queued
	// key events are dropped, as DirectInput's buffer is with its device on
	// Windows (unacquired on focus loss, KEY_LOST once acquired again), and the
	// lock keys' state is SDL's again until the next key event (it may have
	// changed while another window had the focus).
	void clearPending();
	// On losing the focus (SDL3Window, before Keyboard::resetKeys): a key-up
	// message for every key the engine holds down but the modifiers (which
	// resetKeys releases itself), as if released: their releases go to the
	// window that has the focus now, and translators keeping their own key
	// state (LookAtTranslator's arrow keys: scrolling) would otherwise keep
	// them down. Windows: DirectInput's keyboard is unacquired with the focus
	// and its keys read as up once acquired again.
	void releaseHeldKeys();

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
	Bool m_haveModState;	///< a key event has given the lock keys' state
	UnsignedShort m_modState;	///< SDL_Keymod of the last key event
};
