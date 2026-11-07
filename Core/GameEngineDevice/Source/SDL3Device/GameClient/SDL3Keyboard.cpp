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

// The SDL3 platform layer's keyboard (SDL3Keyboard.h).
#include "Precompiled/PreRTSPortable.h"

#include "SDL3Device/GameClient/SDL3Keyboard.h"

#include <SDL3/SDL.h>

namespace {

// SDL scan code (USB HID usage) -> DirectInput scan code (KeyDefs.h).
struct ScancodeMap
{
	SDL_Scancode sdl;
	UnsignedByte key;
};

const ScancodeMap kScancodes[] =
{
	{ SDL_SCANCODE_ESCAPE, KEY_ESC }, { SDL_SCANCODE_BACKSPACE, KEY_BACKSPACE }, { SDL_SCANCODE_RETURN, KEY_ENTER },
	{ SDL_SCANCODE_SPACE, KEY_SPACE }, { SDL_SCANCODE_TAB, KEY_TAB },
	{ SDL_SCANCODE_F1, KEY_F1 }, { SDL_SCANCODE_F2, KEY_F2 }, { SDL_SCANCODE_F3, KEY_F3 }, { SDL_SCANCODE_F4, KEY_F4 },
	{ SDL_SCANCODE_F5, KEY_F5 }, { SDL_SCANCODE_F6, KEY_F6 }, { SDL_SCANCODE_F7, KEY_F7 }, { SDL_SCANCODE_F8, KEY_F8 },
	{ SDL_SCANCODE_F9, KEY_F9 }, { SDL_SCANCODE_F10, KEY_F10 }, { SDL_SCANCODE_F11, KEY_F11 }, { SDL_SCANCODE_F12, KEY_F12 },
	{ SDL_SCANCODE_A, KEY_A }, { SDL_SCANCODE_B, KEY_B }, { SDL_SCANCODE_C, KEY_C }, { SDL_SCANCODE_D, KEY_D },
	{ SDL_SCANCODE_E, KEY_E }, { SDL_SCANCODE_F, KEY_F }, { SDL_SCANCODE_G, KEY_G }, { SDL_SCANCODE_H, KEY_H },
	{ SDL_SCANCODE_I, KEY_I }, { SDL_SCANCODE_J, KEY_J }, { SDL_SCANCODE_K, KEY_K }, { SDL_SCANCODE_L, KEY_L },
	{ SDL_SCANCODE_M, KEY_M }, { SDL_SCANCODE_N, KEY_N }, { SDL_SCANCODE_O, KEY_O }, { SDL_SCANCODE_P, KEY_P },
	{ SDL_SCANCODE_Q, KEY_Q }, { SDL_SCANCODE_R, KEY_R }, { SDL_SCANCODE_S, KEY_S }, { SDL_SCANCODE_T, KEY_T },
	{ SDL_SCANCODE_U, KEY_U }, { SDL_SCANCODE_V, KEY_V }, { SDL_SCANCODE_W, KEY_W }, { SDL_SCANCODE_X, KEY_X },
	{ SDL_SCANCODE_Y, KEY_Y }, { SDL_SCANCODE_Z, KEY_Z },
	{ SDL_SCANCODE_1, KEY_1 }, { SDL_SCANCODE_2, KEY_2 }, { SDL_SCANCODE_3, KEY_3 }, { SDL_SCANCODE_4, KEY_4 },
	{ SDL_SCANCODE_5, KEY_5 }, { SDL_SCANCODE_6, KEY_6 }, { SDL_SCANCODE_7, KEY_7 }, { SDL_SCANCODE_8, KEY_8 },
	{ SDL_SCANCODE_9, KEY_9 }, { SDL_SCANCODE_0, KEY_0 },
	{ SDL_SCANCODE_MINUS, KEY_MINUS }, { SDL_SCANCODE_EQUALS, KEY_EQUAL }, { SDL_SCANCODE_LEFTBRACKET, KEY_LBRACKET },
	{ SDL_SCANCODE_RIGHTBRACKET, KEY_RBRACKET }, { SDL_SCANCODE_SEMICOLON, KEY_SEMICOLON },
	{ SDL_SCANCODE_APOSTROPHE, KEY_APOSTROPHE }, { SDL_SCANCODE_GRAVE, KEY_TICK }, { SDL_SCANCODE_BACKSLASH, KEY_BACKSLASH },
	{ SDL_SCANCODE_COMMA, KEY_COMMA }, { SDL_SCANCODE_PERIOD, KEY_PERIOD }, { SDL_SCANCODE_SLASH, KEY_SLASH },
	{ SDL_SCANCODE_PRINTSCREEN, KEY_SYSREQ }, { SDL_SCANCODE_CAPSLOCK, KEY_CAPS }, { SDL_SCANCODE_NUMLOCKCLEAR, KEY_NUM },
	{ SDL_SCANCODE_SCROLLLOCK, KEY_SCROLL },
	{ SDL_SCANCODE_LCTRL, KEY_LCTRL }, { SDL_SCANCODE_LALT, KEY_LALT }, { SDL_SCANCODE_LSHIFT, KEY_LSHIFT },
	{ SDL_SCANCODE_RSHIFT, KEY_RSHIFT }, { SDL_SCANCODE_RALT, KEY_RALT }, { SDL_SCANCODE_RCTRL, KEY_RCTRL },
	{ SDL_SCANCODE_UP, KEY_UP }, { SDL_SCANCODE_DOWN, KEY_DOWN }, { SDL_SCANCODE_LEFT, KEY_LEFT }, { SDL_SCANCODE_RIGHT, KEY_RIGHT },
	{ SDL_SCANCODE_HOME, KEY_HOME }, { SDL_SCANCODE_END, KEY_END }, { SDL_SCANCODE_PAGEUP, KEY_PGUP },
	{ SDL_SCANCODE_PAGEDOWN, KEY_PGDN }, { SDL_SCANCODE_INSERT, KEY_INS }, { SDL_SCANCODE_DELETE, KEY_DEL },
	{ SDL_SCANCODE_KP_ENTER, KEY_KPENTER }, { SDL_SCANCODE_KP_DIVIDE, KEY_KPSLASH },
	{ SDL_SCANCODE_NONUSBACKSLASH, KEY_102 },
	// The keypad's other keys (DIK_NUMPAD*, DIK_MULTIPLY, DIK_SUBTRACT, DIK_ADD, DIK_DECIMAL).
	{ SDL_SCANCODE_KP_7, 0x47 }, { SDL_SCANCODE_KP_8, 0x48 }, { SDL_SCANCODE_KP_9, 0x49 }, { SDL_SCANCODE_KP_MINUS, 0x4A },
	{ SDL_SCANCODE_KP_4, 0x4B }, { SDL_SCANCODE_KP_5, 0x4C }, { SDL_SCANCODE_KP_6, 0x4D }, { SDL_SCANCODE_KP_PLUS, 0x4E },
	{ SDL_SCANCODE_KP_1, 0x4F }, { SDL_SCANCODE_KP_2, 0x50 }, { SDL_SCANCODE_KP_3, 0x51 }, { SDL_SCANCODE_KP_0, 0x52 },
	{ SDL_SCANCODE_KP_PERIOD, 0x53 }, { SDL_SCANCODE_KP_MULTIPLY, 0x37 },
	// DIK_PAUSE, DIK_LWIN, DIK_RWIN, DIK_APPS.
	{ SDL_SCANCODE_PAUSE, 0xC5 }, { SDL_SCANCODE_LGUI, 0xDB }, { SDL_SCANCODE_RGUI, 0xDC }, { SDL_SCANCODE_APPLICATION, 0xDD },
};

} // namespace

SDL3Keyboard::SDL3Keyboard() : m_head(0), m_count(0), m_overflowed(FALSE)
{
}

SDL3Keyboard::~SDL3Keyboard()
{
}

UnsignedByte SDL3Keyboard::translateScancode(Int sdlScancode)
{
	for (const ScancodeMap &m : kScancodes)
		if (m.sdl == sdlScancode)
			return m.key;
	return KEY_NONE;
}

Bool SDL3Keyboard::addEvent(const SDL_Event &event)
{
	if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP)
		return FALSE;
	// The engine makes its own repeats (Keyboard::checkKeyRepeat).
	if (event.key.repeat)
		return FALSE;
	const UnsignedByte key = translateScancode(event.key.scancode);
	if (key == KEY_NONE)
		return FALSE;
	if (m_count == QUEUE_SIZE)
	{
		m_overflowed = TRUE;
		return FALSE;
	}
	QueuedKey &q = m_queue[(m_head + m_count) % QUEUE_SIZE];
	q.key = key;
	q.down = event.type == SDL_EVENT_KEY_DOWN;
	++m_count;
	return TRUE;
}

void SDL3Keyboard::getKey(KeyboardIO *key)
{
	// As DirectInputKeyboard::getKey: one key, KEY_NONE when none is left.
	key->key = KEY_NONE;
	if (m_overflowed)
	{
		// Some events were dropped: the queued ones are stale too.
		m_overflowed = FALSE;
		m_head = 0;
		m_count = 0;
		key->key = KEY_LOST;
		return;
	}
	if (m_count == 0)
		return;
	const QueuedKey &q = m_queue[m_head];
	m_head = (m_head + 1) % QUEUE_SIZE;
	--m_count;
	key->key = q.key;
	key->state = q.down ? KEY_STATE_DOWN : KEY_STATE_UP;
	key->status = KeyboardIO::STATUS_UNUSED;
}

Bool SDL3Keyboard::getCapsState()
{
	return (SDL_GetModState() & SDL_KMOD_CAPS) != 0;
}
