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
// initializeAppWindows role) and pumps SDL's events (the window procedure's
// role, WinMain.cpp's WndProc, case by case):
//
// - keys to the keyboard, mouse buttons, motion and wheel to the mouse; motion
//   is dropped while the window is inactive, and motion or wheel outside the
//   window is dropped too (motion then tells the mouse the cursor left);
// - focus gained / lost: the keyboard's keys reset, the mouse regains / loses
//   focus (releasing or re-taking its capture), the engine becomes active or
//   inactive, the audio is muted or unmuted (MuteAudioReason_WindowFocus) and
//   the cursor restored;
// - the cursor entering / leaving the window, the window moving or resizing:
//   the mouse's capture rules are re-evaluated;
// - a close request or SDL_EVENT_QUIT: quitRequested(), and as WM_CLOSE the
//   engine's quit (MSG_META_DEMO_INSTANT_QUIT when the message stream takes
//   messages, else GameEngine::setQuitting); SDL follows the last window's
//   close request with SDL_EVENT_QUIT, which then does nothing more (one click,
//   one quit message: a second one in a match would self-destruct).
//
// - text: what WM_CHAR does through the IME manager on Windows. While a shown
//   text gadget holds the (native, null) IME manager's attachment, SDL's text input
//   is on, its area is that gadget's rectangle (the input method's candidate
//   window goes by it), and each committed character of 32 or more, and Enter
//   (WM_CHAR's VK_RETURN), goes to that window as GWM_IME_CHAR; otherwise text
//   input is off. Compositions in progress (SDL_EVENT_TEXT_EDITING) are not
//   drawn by the game (the input method's own window shows them); Enter during
//   one commits it and is not the gadget's Enter.
//
// The engine singletons (TheGameEngine, TheMessageStream, TheAudio,
// TheIMEManager, TheWindowManager) are used when they exist. Renderer
// independent: the window has no graphics API attached yet. Without a display,
// SDL's "dummy" video driver works (SDL_VIDEO_DRIVER=dummy), which the tests use.
#pragma once

#include "Lib/BaseType.h"

union SDL_Event;
struct SDL_Window;
class SDL3Keyboard;
class SDL3Mouse;

class SDL3Window
{
public:
	SDL3Window();
	~SDL3Window();

	// SDL_Init(VIDEO) and the window (hidden unless SHOWN); false (and the SDL
	// error) on failure, and false if this object already has a window
	// (destroy() it first). The window's focus at creation is applied as a focus
	// event: without it the engine is inactive and the audio muted until the
	// focus comes (WinMain starts inactive).
	Bool create(const char *title, Int width, Int height, Bool windowed, Bool shown = TRUE);
	// A window made elsewhere (the native W3D client's: the D3D8 shim's GL
	// window) as this object's, without owning it: destroy() forgets it and
	// leaves it to its maker. SDL's video subsystem is held until then. The
	// window's focus is applied as create() applies it. False (nothing
	// changed) when WINDOW is null or this object has a window already.
	Bool adopt(SDL_Window *window);
	void destroy();
	SDL_Window *getWindow() const { return m_window; }
	UnsignedInt getWindowID() const { return m_windowID; }
	const char *getVideoDriver() const;
	const char *getLastError() const;

	// Where pumped input goes (either may be null); they must outlive the window
	// or be replaced with null first.
	void setInput(SDL3Keyboard *keyboard, SDL3Mouse *mouse);
	// The size of the image presented over the window's pixels, stretched to
	// them (the native W3D client's back buffer; 0 x 0: none, the window's
	// pixels are the engine's): the mouse's positions are scaled to it, the
	// text input area from it.
	void setPresentedSize(Int width, Int height);
	// The same with where the image lies on the window's pixels
	// (SDL3Mouse::setPresentedArea; AREA_W or AREA_H 0: the whole window).
	void setPresentedArea(Int width, Int height, Int areaX, Int areaY, Int areaW, Int areaH);
	// Drains SDL's event queue through handleEvent (text input on or off first,
	// as the IME manager's attachment says); returns the events taken. A pump
	// is one batch of events: SDL_EVENT_QUIT after our close request in the
	// same pump is that close's.
	Int pumpEvents();
	Bool isTextInputOn() const { return m_textInput; }
	// Characters sent as GWM_IME_CHAR.
	Int getCharactersSent() const { return m_charactersSent; }
	// One event, as the pump handles it (events of other windows are ignored).
	void handleEvent(const SDL_Event &event);
	// Called by pumpEvents with every event before handleEvent (the GL
	// window's own handling of its sizes and moves); null: none.
	typedef void (*EventForward)(const SDL_Event &event, void *context);
	void setEventForward(EventForward forward, void *context) { m_forward = forward; m_forwardContext = context; }

	Bool quitRequested() const { return m_quit; }
	Bool hasFocus() const { return m_focus; }
	Bool isMinimized() const { return m_minimized; }
	// The window's size in pixels, as the last resize event (or create) gave it.
	Int getWidth() const { return m_width; }
	Int getHeight() const { return m_height; }
	// Resize events seen.
	Int getResizeCount() const { return m_resizes; }

private:
	Bool isOurs(UnsignedInt windowID) const { return windowID == 0 || windowID == m_windowID; }
	void start();	///< create / adopt: the new window's state
	void onFocus(Bool gained);
	void onClose();
	void refreshCapture();
	void updateTextInput();
	void sendCharacter(UnsignedInt character);

	SDL_Window *m_window;
	UnsignedInt m_windowID;
	SDL3Keyboard *m_keyboard;
	SDL3Mouse *m_mouse;
	EventForward m_forward;
	void *m_forwardContext;
	Bool m_initialized;
	Bool m_owned;	///< m_window was made by create (not adopted)
	Bool m_quit;
	Bool m_closedThisPump;	///< a close request was handled in this pump
	Bool m_focus;
	Bool m_minimized;
	Bool m_textInput;
	Bool m_composing;	///< an input method's composition is in progress
	Int m_textArea[4];	///< the text input area set (x, y, w, h), -1 if none
	Int m_charactersSent;
	Int m_width;
	Int m_height;
	Int m_resizes;
	Int m_presentedWidth;
	Int m_presentedHeight;
	Int m_areaX = 0, m_areaY = 0, m_areaW = 0, m_areaH = 0;	///< setPresentedArea's (0 x 0: the whole window)
};
