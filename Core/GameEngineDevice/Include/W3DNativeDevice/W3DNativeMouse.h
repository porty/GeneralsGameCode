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

// The native W3D client's mouse (native builds; W3DGameClient.h's native
// shadow creates it): what W3DMouse is on Windows. Its events are SDL3Mouse's
// (fed by the client's event loop, SDL3Window); its cursors are the game's.
//
// On Windows the retail game always runs W3DMouse in RM_WINDOWS
// (GlobalData's m_winCursors is TRUE by default and nothing sets another
// redraw mode): Win32Mouse loads each cursor's .ANI file from
// Data\Cursors (a mod's first; directional cursors one file per direction)
// and the OS draws it (SetCursor), animated by the OS at its own rate;
// W3DMouse only picks the cursor and its direction, once per drawn frame
// (setCursor outside draw() only records it), and draws the cursor text and
// the tooltip. This class does the same with the .ANI files decoded natively
// (AniCursor.h) and two ways to show them:
//
// - OS (the default): each cursor (and direction) an SDL animated colour
//   cursor (SDL_CreateAnimatedCursor, SDL 3.4: the frames and their ANI
//   timing; one step: a colour cursor of the frame it names), set with
//   SDL_SetCursor: the OS draws it at the display's rate, as on Windows.
//   Where SDL cannot make or set a cursor (or a file's frames have
//   different hot spots, which one SDL cursor cannot have), that cursor is
//   drawn as in DRAWN instead, the failure recorded once (not retried).
// - DRAWN: the OS cursor hidden (SDL_HideCursor) and the cursor's current
//   frame drawn by the engine as a 2-D image over the frame at the mouse
//   position minus the hot spot (TheDisplay->drawImage), the animation by
//   real time (timeGetTime). Tied to the frame rate (30 frames a second in
//   the retail game: the cursor lags up to a frame), but it appears in the
//   frame, so the tests (SDL's offscreen driver, no OS cursor) can see it;
//   also a fallback where an OS can show no custom cursor.
//
// RTS_NATIVE_CURSOR=drawn (or =os) in the environment chooses; setDisplay
// switches at run time. W3DMouse's other redraw modes (RM_W3D model
// cursors, RM_POLYGON, RM_DX8 hardware cursors) are unreachable in the retail
// game and not ported. docs/renderer-backend-design.md, section 13.
#pragma once

#include "SDL3Device/GameClient/SDL3Mouse.h"
#include "W3DNativeDevice/AniCursor.h"

#include <cstdint>
#include <string>
#include <vector>

class Image;
class TextureClass;
struct SDL_Cursor;

class W3DNativeMouse : public SDL3Mouse
{
public:
	enum CursorDisplay
	{
		DISPLAY_OS,		///< SDL animated colour cursors, drawn by the OS
		DISPLAY_DRAWN,	///< drawn into the frame by the engine
	};

	W3DNativeMouse();
	virtual ~W3DNativeMouse() override;

	virtual void init() override;
	virtual void reset() override;
	virtual void initCursorResources() override;
	virtual void setCursor(MouseCursor cursor) override;
	virtual void setVisibility(Bool visible) override;
	virtual void draw() override;

	CursorDisplay getDisplay() const { return m_display; }
	void setDisplay(CursorDisplay display);

	// What the tests read.
	/// The decoded cursor of an engine cursor and direction (null when its
	/// file is missing or did not decode).
	const w3dnative::AniCursor *getCursorFile(MouseCursor cursor, Int direction) const;
	/// Cursor files decoded and failed by initCursorResources (each failure
	/// is logged with its reason).
	Int getFilesLoaded() const { return m_filesLoaded; }
	Int getFilesFailed() const { return m_filesFailed; }
	/// The cursor shown now (by the OS, or drawn in the last frame), its
	/// direction, and for DRAWN the frame drawn last and where.
	MouseCursor getShownCursor() const { return m_shownCursor; }
	Int getShownDirection() const { return m_shownDirection; }
	Bool isCursorShown() const { return m_cursorShown; }
	Int getDrawnFrame() const { return m_drawnFrame; }
	ICoord2D getDrawnAt() const { return m_drawnAt; }
	/// The SDL cursor of an engine cursor and direction in OS display (null if none).
	SDL_Cursor *getOSCursor(MouseCursor cursor, Int direction) const;
	/// The OS display's failure paths (tests): SDL's cursor creation or
	/// SDL_SetCursor made to fail, and the SDL cursors made so far forgotten
	/// (made again on next use).
	enum InjectedFailure
	{
		INJECT_NONE,
		INJECT_CREATE,	///< SDL_Create*Cursor fails
		INJECT_SET,		///< SDL_SetCursor fails
	};
	void injectOSFailure(InjectedFailure failure) { m_injected = failure; }
	void forgetOSCursors();
	/// SDL cursor creations attempted (each cursor and direction once).
	Int getOSCursorAttempts() const { return m_osAttempts; }
	/// The shown cursor is drawn by the engine (DRAWN, or the OS display's
	/// fallback when SDL could not show it).
	Bool isShownDrawn() const { return m_shownDrawn; }
	/// Tests: the file of an engine cursor and direction replaced (its
	/// textures and SDL cursor made again on next use); PREVIOUS gets the
	/// old one. False when out of range or FILE has no frames.
	Bool replaceCursorFile(MouseCursor cursor, Int direction, const w3dnative::AniCursor &file, w3dnative::AniCursor *previous = nullptr);
	/// DRAWN's texture of a frame (made if needed), read back as RGBA rows:
	/// what the engine draws. False when there is none.
	Bool readFrameTexture(MouseCursor cursor, Int direction, Int frame, std::vector<uint8_t> &rgba, Int &width, Int &height);

private:
	struct Slot
	{
		w3dnative::AniCursor file;
		Bool loaded = FALSE;
		SDL_Cursor *os = nullptr;
		Bool osTried = FALSE;	///< creation attempted (made or failed): not again
		Bool osFailed = FALSE;	///< SDL could not make or set it: drawn instead
		// DRAWN: one texture and image per frame, made on first use.
		TextureClass **textures = nullptr;
		Image **images = nullptr;
	};

	Slot &slot(MouseCursor cursor, Int direction) { return m_slots[cursor][direction]; }
	const Slot *findSlot(MouseCursor cursor, Int direction) const;
	void applyCursor(MouseCursor cursor);	///< Win32Mouse::setCursor
	void updateDirection(MouseCursor cursor);	///< W3DMouse::setCursorDirection
	SDL_Cursor *osCursor(Slot &s);
	Image *frameImage(Slot &s, Int frame);
	void freeSlot(Slot &s);
	void drawCursor();

	Slot m_slots[NUM_MOUSE_CURSORS][MAX_2D_CURSOR_DIRECTIONS];
	CursorDisplay m_display;
	Int m_directionFrame;
	Bool m_drawing;			///< inside draw(): the cursor may change (W3DMouse's flicker rule)
	MouseCursor m_shownCursor;
	Int m_shownDirection;
	Bool m_cursorShown;
	Int m_drawnFrame;
	ICoord2D m_drawnAt;
	UnsignedInt m_animationStart;	///< timeGetTime when the shown cursor was set (DRAWN animation)
	Int m_filesLoaded;
	Int m_filesFailed;
	InjectedFailure m_injected;
	Int m_osAttempts;
	Bool m_shownDrawn;
};
