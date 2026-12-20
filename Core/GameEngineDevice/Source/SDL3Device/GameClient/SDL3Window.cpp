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

#include "Common/AudioSettings.h"
#include "Common/GameAudio.h"
#include "Common/GameEngine.h"
#include "Common/MessageStream.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/IMEManager.h"

#include <SDL3/SDL.h>

#include <cstring>

SDL3Window::SDL3Window() :
	m_window(nullptr), m_windowID(0), m_keyboard(nullptr), m_mouse(nullptr), m_forward(nullptr), m_forwardContext(nullptr),
	m_initialized(FALSE), m_owned(FALSE), m_quit(FALSE),
	m_closedThisPump(FALSE), m_focus(FALSE), m_minimized(FALSE), m_textInput(FALSE), m_composing(FALSE), m_charactersSent(0),
	m_width(0), m_height(0), m_resizes(0), m_presentedWidth(0), m_presentedHeight(0)
{
	for (Int &v : m_textArea)
		v = -1;
}

SDL3Window::~SDL3Window()
{
	destroy();
}

Bool SDL3Window::create(const char *title, Int width, Int height, Bool windowed, Bool shown)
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
	if (!shown)
		flags |= SDL_WINDOW_HIDDEN;
	m_window = SDL_CreateWindow(title, width, height, flags);
	if (m_window == nullptr)
		return FALSE;
	m_owned = TRUE;
	start();
	return TRUE;
}

Bool SDL3Window::adopt(SDL_Window *window)
{
	if (m_window || window == nullptr)
		return FALSE;
	if (!m_initialized)
	{
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
			return FALSE;
		m_initialized = TRUE;
	}
	m_window = window;
	m_owned = FALSE;
	start();
	return TRUE;
}

void SDL3Window::start()
{
	m_windowID = SDL_GetWindowID(m_window);
	// WinMain starts inactive and becomes active with the first activation
	// message. The window's focus as SDL has it now is taken as that message
	// (SDL may or may not send a focus event for it): with the focus, the
	// engine becomes active; without it, as on losing it (inactive, audio
	// muted, the mouse without focus) until the focus comes.
	const Bool focused = (SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) != 0;
	m_focus = !focused;
	onFocus(focused);
	// Text input only while a text gadget has the focus (updateTextInput).
	SDL_StopTextInput(m_window);
	m_textInput = FALSE;
	SDL_GetWindowSizeInPixels(m_window, &m_width, &m_height);
	if (m_mouse)
		m_mouse->setWindow(m_window);
}

void SDL3Window::destroy()
{
	if (m_mouse)
		m_mouse->setWindow(nullptr);
	if (m_window)
	{
		if (m_owned)
			SDL_DestroyWindow(m_window);
		m_window = nullptr;
		m_windowID = 0;
		m_owned = FALSE;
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

void SDL3Window::setPresentedSize(Int width, Int height)
{
	setPresentedArea(width, height, 0, 0, 0, 0);
}

void SDL3Window::setPresentedArea(Int width, Int height, Int areaX, Int areaY, Int areaW, Int areaH)
{
	m_presentedWidth = width > 0 && height > 0 ? width : 0;
	m_presentedHeight = width > 0 && height > 0 ? height : 0;
	const Bool area = m_presentedWidth > 0 && areaW > 0 && areaH > 0;
	m_areaX = area ? areaX : 0;
	m_areaY = area ? areaY : 0;
	m_areaW = area ? areaW : 0;
	m_areaH = area ? areaH : 0;
	if (m_mouse)
		m_mouse->setPresentedArea(m_presentedWidth, m_presentedHeight, m_areaX, m_areaY, m_areaW, m_areaH);
}

void SDL3Window::setInput(SDL3Keyboard *keyboard, SDL3Mouse *mouse)
{
	m_keyboard = keyboard;
	m_mouse = mouse;
	if (m_mouse)
	{
		m_mouse->setWindow(m_window);
		m_mouse->setPresentedSize(m_presentedWidth, m_presentedHeight);
		// A window without the focus: so is the mouse.
		if (m_window && !m_focus && !m_mouse->hasLostFocus())
			m_mouse->loseFocus();
	}
}

// Text input on while a shown text gadget holds the IME manager's attachment
// (GadgetTextEntry attaches it when it takes the focus), off otherwise; while
// on, SDL's text input area is that gadget's rectangle, so an input method
// puts its candidate window by it (the caret's offset in it is not known: 0).
// Shown: the gadget and every parent not hidden. The engine can leave the
// attachment on a hidden gadget (the in-game chat's entry after
// HideInGameChat); with text input on there, an input method would compose
// the player's hot keys. (Characters committed meanwhile still go to the
// attached gadget, as WM_CHAR's do on Windows.)
static Bool isShown(GameWindow *window)
{
	for (; window != nullptr; window = window->winGetParent())
		if (window->winIsHidden())
			return FALSE;
	return TRUE;
}

void SDL3Window::updateTextInput()
{
	GameWindow *gadget = (m_window && TheIMEManager) ? TheIMEManager->getWindow() : nullptr;
	const Bool want = gadget != nullptr && isShown(gadget);
	if (want != m_textInput && (want ? SDL_StartTextInput(m_window) : SDL_StopTextInput(m_window)))
	{
		m_textInput = want;
		m_composing = FALSE;
		for (Int &v : m_textArea)
			v = -1;
	}
	if (!m_textInput || gadget == nullptr)
		return;
	Int x = 0, y = 0, w = 0, h = 0;
	gadget->winGetScreenPosition(&x, &y);
	gadget->winGetSize(&w, &h);
	// The engine's pixels to SDL's window coordinates (through the window's
	// pixels when the presented image is stretched over them).
	const Real density = SDL_GetWindowPixelDensity(m_window);
	Real scaleX = density > 0.0f ? 1.0f / density : 1.0f, scaleY = scaleX;
	Int pixelsW = 0, pixelsH = 0;
	if (m_presentedWidth > 0 && SDL_GetWindowSizeInPixels(m_window, &pixelsW, &pixelsH) && pixelsW > 0 && pixelsH > 0)
	{
		scaleX *= Real(pixelsW) / Real(m_presentedWidth);
		scaleY *= Real(pixelsH) / Real(m_presentedHeight);
	}
	Int area[4] = { Int(x * scaleX), Int(y * scaleY), Int(w * scaleX), Int(h * scaleY) };
	if (m_areaW > 0 && m_areaH > 0 && m_presentedWidth > 0 && m_presentedHeight > 0)
	{
		// The image on a part of the window (setPresentedArea).
		const Real inv = density > 0.0f ? 1.0f / density : 1.0f;
		const Real sx = Real(m_areaW) / Real(m_presentedWidth), sy = Real(m_areaH) / Real(m_presentedHeight);
		area[0] = Int((Real(m_areaX) + x * sx) * inv);
		area[1] = Int((Real(m_areaY) + y * sy) * inv);
		area[2] = Int(w * sx * inv);
		area[3] = Int(h * sy * inv);
	}
	if (memcmp(area, m_textArea, sizeof(area)) == 0)
		return;
	const SDL_Rect rect = { area[0], area[1], area[2], area[3] };
	if (SDL_SetTextInputArea(m_window, &rect, 0))
		memcpy(m_textArea, area, sizeof(area));
}

// IMEManager::serviceIMEMessage's WM_CHAR: to the attached window as GWM_IME_CHAR.
void SDL3Window::sendCharacter(UnsignedInt character)
{
	GameWindow *window = TheIMEManager ? TheIMEManager->getWindow() : nullptr;
	if (window == nullptr || TheWindowManager == nullptr)
		return;
	TheWindowManager->winSendInputMsg(window, GWM_IME_CHAR, WindowMsgData(character), 0);
	++m_charactersSent;
}

Int SDL3Window::pumpEvents()
{
	m_closedThisPump = FALSE;
	updateTextInput();
	Int count = 0;
	SDL_Event event;
	while (SDL_PollEvent(&event))
	{
		++count;
		if (m_forward)
			m_forward(event, m_forwardContext);
		handleEvent(event);
	}
	return count;
}

void SDL3Window::refreshCapture()
{
	if (m_mouse)
		m_mouse->refreshCursorCapture();
}

// WndProc's WM_SETFOCUS / WM_KILLFOCUS, WM_ACTIVATEAPP and WM_ACTIVATE (SDL has
// one focus event for the three).
void SDL3Window::onFocus(Bool gained)
{
	if (gained == m_focus)
		return;
	m_focus = gained;
	// The keys changed while nobody listened: what is still queued is dropped
	// (it would be replayed after the reset), the lock keys read again, the
	// engine's key states reset. On losing the focus every key still held is
	// released first (its release goes to another window): a translator's own
	// key state (LookAtTranslator's arrows) would keep it down otherwise.
	if (m_keyboard)
	{
		m_keyboard->clearPending();
		if (!gained)
			m_keyboard->releaseHeldKeys();
		m_keyboard->resetKeys();
	}
	if (m_mouse)
	{
		if (gained)
			m_mouse->regainFocus();
		else
		{
			m_mouse->loseFocus();
			if (m_mouse->isCursorInside())
				m_mouse->onCursorMovedOutside();
		}
	}
	if (TheGameEngine)
		TheGameEngine->setIsActive(gained);
	if (TheAudio)
	{
		if (gained)
			TheAudio->unmuteAudio(AudioManager::MuteAudioReason_WindowFocus);
		else if (!TheAudio->getAudioSettings()->m_playAudioInBackground)
			TheAudio->muteAudio(AudioManager::MuteAudioReason_WindowFocus);
	}
	if (gained && m_mouse)
	{
		// The game's cursor again, and its capture (only possible once active).
		m_mouse->setCursor(m_mouse->getMouseCursor());
		m_mouse->refreshCursorCapture();
	}
}

// WndProc's WM_CLOSE: in a match the quit menu (MSG_META_DEMO_INSTANT_QUIT),
// otherwise the engine quits.
void SDL3Window::onClose()
{
	m_quit = TRUE;
	if (TheGameEngine && !TheGameEngine->getQuitting())
	{
		if (TheMessageStream && TheMessageStream->isReadyForMessages())
			TheMessageStream->appendMessage(GameMessage::MSG_META_DEMO_INSTANT_QUIT);
		else
			TheGameEngine->setQuitting(TRUE);
	}
}

void SDL3Window::handleEvent(const SDL_Event &event)
{
	switch (event.type)
	{
		case SDL_EVENT_QUIT:
			// SDL follows the last window's close request with a quit: one
			// close (WM_CLOSE) for both. A quit on its own (a signal, the
			// desktop's quit) closes too.
			if (!m_closedThisPump)
				onClose();
			break;
		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
			if (isOurs(event.window.windowID))
			{
				onClose();
				m_closedThisPump = TRUE;
			}
			break;
		case SDL_EVENT_WINDOW_FOCUS_GAINED:
		case SDL_EVENT_WINDOW_FOCUS_LOST:
			if (isOurs(event.window.windowID))
				onFocus(event.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
			break;
		case SDL_EVENT_WINDOW_MOVED:
			if (isOurs(event.window.windowID))
				refreshCapture();
			break;
		case SDL_EVENT_WINDOW_RESIZED:
		case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
			if (isOurs(event.window.windowID))
			{
				if (m_window)
					SDL_GetWindowSizeInPixels(m_window, &m_width, &m_height);
				else
					m_width = event.window.data1, m_height = event.window.data2;
				if (event.type == SDL_EVENT_WINDOW_RESIZED)
					++m_resizes;
				refreshCapture();
			}
			break;
		case SDL_EVENT_WINDOW_MINIMIZED:
		case SDL_EVENT_WINDOW_RESTORED:
		case SDL_EVENT_WINDOW_MAXIMIZED:
			if (isOurs(event.window.windowID))
				m_minimized = event.type == SDL_EVENT_WINDOW_MINIMIZED;
			break;
		case SDL_EVENT_WINDOW_MOUSE_ENTER:
			if (isOurs(event.window.windowID) && m_mouse && !m_mouse->isCursorInside())
				m_mouse->onCursorMovedInside();
			break;
		case SDL_EVENT_WINDOW_MOUSE_LEAVE:
			if (isOurs(event.window.windowID) && m_mouse && m_mouse->isCursorInside())
				m_mouse->onCursorMovedOutside();
			break;
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:
			if (!isOurs(event.key.windowID))
				break;
			if (m_keyboard)
				m_keyboard->addEvent(event);
			// Enter is a character too (WM_CHAR's VK_RETURN ends a text entry);
			// repeats included, as WM_CHAR's. Not while a composition is in
			// progress: there it commits the composition (the input method's).
			if (event.type == SDL_EVENT_KEY_DOWN && m_textInput && !m_composing
				&& (event.key.scancode == SDL_SCANCODE_RETURN || event.key.scancode == SDL_SCANCODE_KP_ENTER))
				sendCharacter(0x0D);
			break;
		case SDL_EVENT_TEXT_EDITING:
			// A composition in progress (shown by the input method), or none.
			if (isOurs(event.edit.windowID))
				m_composing = event.edit.text != nullptr && event.edit.text[0] != 0;
			break;
		case SDL_EVENT_TEXT_INPUT:
		{
			if (!isOurs(event.text.windowID) || event.text.text == nullptr)
				break;
			m_composing = FALSE;	// committed
			// UTF-8 to code points; as WM_CHAR, control characters are not text.
			const unsigned char *p = reinterpret_cast<const unsigned char *>(event.text.text);
			while (*p)
			{
				UnsignedInt c = *p++;
				Int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
				if (more)
					c &= 0x3F >> more;
				for (; more > 0 && (*p & 0xC0) == 0x80; --more)
					c = (c << 6) | (*p++ & 0x3F);
				if (more != 0 || c < 32 || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
					continue;
				// One character per code point, above U+FFFF too (batch 39b):
				// the engine's WideChar is 32-bit natively, and text read from
				// a file or the network decodes a surrogate pair into one
				// character (LegacyUnicode::decode), so a typed name equals the
				// same name read back; written out it is Windows' UTF-16 pair
				// again (LegacyUnicode::encode). (Windows' WM_CHAR delivers the
				// pair as two 16-bit characters; batch 39 sent those.) The font
				// draws such a character as U+FFFD (render2dsentence.cpp's
				// native shadow).
				if (sizeof(WideChar) < 4 && c > 0xFFFF)
				{
					sendCharacter(0xD800 + ((c - 0x10000) >> 10));
					sendCharacter(0xDC00 + ((c - 0x10000) & 0x3FF));
				}
				else
					sendCharacter(c);
			}
			break;
		}
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
			if (m_mouse && isOurs(event.button.windowID))
				m_mouse->addEvent(event);
			break;
		case SDL_EVENT_MOUSE_MOTION:
		{
			// WM_MOUSEMOVE: nothing while inactive; outside the window only the news that the cursor left.
			if (m_mouse == nullptr || !isOurs(event.motion.windowID) || !m_focus)
				break;
			Int w = m_width, h = m_height;
			if (m_window)
				SDL_GetWindowSize(m_window, &w, &h);
			const Bool inside = event.motion.x >= 0.0f && event.motion.y >= 0.0f && event.motion.x <= Real(w)
				&& event.motion.y <= Real(h);
			if (!inside)
			{
				if (m_mouse->isCursorInside())
					m_mouse->onCursorMovedOutside();
				break;
			}
			if (!m_mouse->isCursorInside())
				m_mouse->onCursorMovedInside();
			m_mouse->addEvent(event);
			break;
		}
		case SDL_EVENT_MOUSE_WHEEL:
		{
			// WM_MOUSEWHEEL: ignored outside the window.
			if (m_mouse == nullptr || !isOurs(event.wheel.windowID))
				break;
			Int w = m_width, h = m_height;
			if (m_window)
				SDL_GetWindowSize(m_window, &w, &h);
			if (event.wheel.mouse_x < 0.0f || event.wheel.mouse_y < 0.0f || event.wheel.mouse_x > Real(w)
				|| event.wheel.mouse_y > Real(h))
				break;
			m_mouse->addEvent(event);
			break;
		}
		default:
			break;
	}
}
