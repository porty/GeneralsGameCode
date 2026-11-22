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
// what Win32Mouse is on Windows. SDL mouse button, motion and wheel events,
// fed by SDL3Window's event pump (which, as WinMain's window procedure, drops
// motion while the window is inactive or the cursor outside it), become the
// engine's buffered MouseIO events in window pixels; positions are absolute.
// Motion is coalesced (a motion replaces a motion queued last), as Windows
// coalesces WM_MOUSEMOVE: a flood of motion cannot crowd buttons out.
// Double clicks come from SDL's click count (Windows' WM_*BUTTONDBLCLK is the
// second click of a pair, so even counts are double clicks); a wheel notch is
// Windows' WHEEL_DELTA (120), positive away from the user in the direction the
// OS's setting gives (SDL's value as it is, flipped or not); fractions of a
// notch add up to whole WHEEL_DELTA units.
//
// Cursor semantics follow Win32Mouse: the cursor is left alone while the window
// has no focus, hidden for NONE or when invisible, and otherwise shows the
// engine's current cursor. The game's own cursor images (.ANI files) are not
// loaded yet: each engine cursor maps to an SDL system cursor. Capturing (the
// engine's Mouse::capture rules) confines the cursor to the window through
// SDL's mouse grab, as Win32Mouse's ClipCursor to the client area.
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
	virtual void loseFocus() override;
	virtual void regainFocus() override;

	// The window whose capture (grab) capture() sets; may be null.
	void setWindow(SDL_Window *window) { m_window = window; }
	// The size of the image presented over the window's pixels (the native
	// W3D client's back buffer, which its GL device stretches to the window
	// as D3D8 stretches a windowed back buffer to the client area): event
	// positions are scaled from the window's pixels to it. 0 x 0 (the
	// default): positions in the window's pixels.
	void setPresentedSize(Int width, Int height) { setPresentedArea(width, height, 0, 0, 0, 0); }
	// The same with where the image lies on the window (its pixels: AREA_X,
	// AREA_Y, AREA_W x AREA_H; the native client's full screen with the
	// aspect kept, or 1:1 in a window a pixel larger): positions are mapped
	// from that area and kept within the image (a click on a bar is at its
	// edge). AREA_W or AREA_H 0: the whole window (setPresentedSize).
	void setPresentedArea(Int width, Int height, Int areaX, Int areaY, Int areaW, Int areaH)
	{
		m_presentedWidth = width, m_presentedHeight = height;
		m_areaX = areaX, m_areaY = areaY, m_areaW = areaW > 0 && areaH > 0 ? areaW : 0, m_areaH = areaW > 0 && areaH > 0 ? areaH : 0;
	}
	// An SDL mouse event; others are ignored. Returns whether it was queued.
	Bool addEvent(const SDL_Event &event);
	// The next buffered event, as Mouse::updateMouseData asks for it (public for tests).
	UnsignedByte readEvent(MouseIO *result) { return getMouseEvent(result, TRUE); }
	// The SDL system cursor (SDL_SystemCursor) an engine cursor is shown with.
	static Int systemCursorFor(MouseCursor cursor);
	// What the device last did with the OS cursor: shown (and with which engine
	// cursor) or hidden; tests read it, as SDL's dummy driver has no cursors.
	Bool isOSCursorShown() const { return m_osCursorShown; }
	MouseCursor getOSCursor() const { return m_osCursor; }
	Bool hasLostFocus() const { return m_lostFocus; }

	// Whether the engine's rules allow capturing now (for the tests).
	using Mouse::canCapture;

protected:
	virtual void capture() override;
	virtual void releaseCapture() override;
	virtual UnsignedByte getMouseEvent(MouseIO *result, Bool flush) override;

private:
	SDL_Cursor *cursorFor(MouseCursor cursor);

	enum { QUEUE_SIZE = Mouse::NUM_MOUSE_EVENTS };
	MouseIO m_queue[QUEUE_SIZE];
	Int m_head;
	Int m_count;
	SDL_Window *m_window;
	Int m_presentedWidth;
	Int m_presentedHeight;
	Int m_areaX = 0, m_areaY = 0, m_areaW = 0, m_areaH = 0;	///< setPresentedArea's (0 x 0: the whole window)
	double m_wheelRemainder;	///< wheel movement not sent yet, in WHEEL_DELTA units
	enum { MAX_SYSTEM_CURSORS = 32 };	///< at least SDL_SYSTEM_CURSOR_COUNT
	SDL_Cursor *m_systemCursors[MAX_SYSTEM_CURSORS];
	Bool m_lostFocus;
	Bool m_osCursorShown;
	MouseCursor m_osCursor;
};
