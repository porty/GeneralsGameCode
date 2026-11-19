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

// The native W3D client's mouse (W3DNativeMouse.h): W3DMouse's RM_WINDOWS
// path and Win32Mouse's cursors, over SDL3Mouse's events. Compiled like the
// W3D device library (the D3D8 shim's headers first).

#include <windows.h>

#include "W3DNativeDevice/W3DNativeMouse.h"

#include "Common/file.h"
#include "Common/GlobalData.h"
#include "Common/LocalFileSystem.h"
#include "GameClient/Display.h"
#include "GameClient/Image.h"
#include "GameClient/InGameUI.h"
#include "WW3D2/surfaceclass.h"
#include "WW3D2/texture.h"
#include "WWMath/wwmath.h"

#include <SDL3/SDL.h>

// SDL_CreateAnimatedCursor (the OS display's animated cursors) is SDL 3.4's;
// PlatformDevices.cmake requires 3.4 (no fallback for older SDL is kept).
#if !SDL_VERSION_ATLEAST(3, 4, 0)
#error "the native W3D client needs SDL 3.4 or later (SDL_CreateAnimatedCursor)"
#endif

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

W3DNativeMouse::W3DNativeMouse() :
	m_display(DISPLAY_OS), m_directionFrame(0), m_drawing(FALSE), m_shownCursor(NONE), m_shownDirection(0), m_cursorShown(FALSE),
	m_drawnFrame(-1), m_animationStart(0), m_filesLoaded(0), m_filesFailed(0), m_injected(INJECT_NONE), m_osAttempts(0),
	m_shownDrawn(FALSE)
{
	m_drawnAt.x = m_drawnAt.y = 0;
	// The environment chooses; else DRAWN where SDL has no OS cursor to show
	// (its offscreen and dummy video drivers: the tests), OS otherwise.
	const char *choice = std::getenv("RTS_NATIVE_CURSOR");
	const char *driver = SDL_GetCurrentVideoDriver();
	if (choice && std::strcmp(choice, "drawn") == 0)
		m_display = DISPLAY_DRAWN;
	else if (choice && std::strcmp(choice, "os") == 0)
		m_display = DISPLAY_OS;
	else if (driver && (std::strcmp(driver, "offscreen") == 0 || std::strcmp(driver, "dummy") == 0))
		m_display = DISPLAY_DRAWN;
}

W3DNativeMouse::~W3DNativeMouse()
{
	// W3DMouse's destructor: the default cursor again.
	if (SDL_WasInit(SDL_INIT_VIDEO))
		SDL_SetCursor(SDL_GetDefaultCursor());
	for (Int c = 0; c < NUM_MOUSE_CURSORS; ++c)
		for (Int d = 0; d < MAX_2D_CURSOR_DIRECTIONS; ++d)
			freeSlot(m_slots[c][d]);
}

void W3DNativeMouse::freeSlot(Slot &s)
{
	if (s.os)
		SDL_DestroyCursor(s.os);
	s.os = nullptr;
	if (s.textures)
	{
		for (size_t i = 0; i < s.file.frames.size(); ++i)
		{
			REF_PTR_RELEASE(s.textures[i]);
			if (s.images[i])
				deleteInstance(s.images[i]);
		}
		delete[] s.textures;
		delete[] s.images;
	}
	s.textures = nullptr;
	s.images = nullptr;
}

void W3DNativeMouse::forgetOSCursors()
{
	if (SDL_WasInit(SDL_INIT_VIDEO))
		SDL_SetCursor(SDL_GetDefaultCursor());
	for (Int c = 0; c < NUM_MOUSE_CURSORS; ++c)
		for (Int d = 0; d < MAX_2D_CURSOR_DIRECTIONS; ++d)
		{
			Slot &s = m_slots[c][d];
			if (s.os)
				SDL_DestroyCursor(s.os);
			s.os = nullptr;
			s.osTried = FALSE;
			s.osFailed = FALSE;
		}
}

Bool W3DNativeMouse::replaceCursorFile(MouseCursor cursor, Int direction, const w3dnative::AniCursor &file, w3dnative::AniCursor *previous)
{
	if (cursor < FIRST_CURSOR || cursor >= NUM_MOUSE_CURSORS || direction < 0 || direction >= MAX_2D_CURSOR_DIRECTIONS || file.frames.empty()
		|| file.sequence.empty())
		return FALSE;
	Slot &s = slot(cursor, direction);
	if (s.os && SDL_WasInit(SDL_INIT_VIDEO) && SDL_GetCursor() == s.os)
		SDL_SetCursor(SDL_GetDefaultCursor());
	freeSlot(s);	// (the textures of the old file's frames)
	if (previous)
		*previous = s.file;
	s.file = file;
	s.loaded = TRUE;
	s.osTried = FALSE;
	s.osFailed = FALSE;
	return TRUE;
}

// W3DMouse::init: Win32Mouse's (absolute positions), then the arrow.
void W3DNativeMouse::init()
{
	SDL3Mouse::init();
	setCursor(ARROW);
}

void W3DNativeMouse::reset()
{
	SDL3Mouse::reset();
}

// Win32Mouse::initCursorResources: every cursor's file, a mod's first.
void W3DNativeMouse::initCursorResources()
{
	for (Int cursor = FIRST_CURSOR; cursor < NUM_MOUSE_CURSORS; ++cursor)
	{
		const CursorInfo &info = m_cursorInfo[cursor];
		const Int directions = info.numDirections < 1 ? 1 : (info.numDirections > MAX_2D_CURSOR_DIRECTIONS ? MAX_2D_CURSOR_DIRECTIONS : info.numDirections);
		for (Int direction = 0; direction < directions; ++direction)
		{
			Slot &s = slot(MouseCursor(cursor), direction);
			if (s.loaded || info.textureName.isEmpty())
				continue;
			AsciiString path;
			if (info.numDirections > 1)
				path.format("data\\cursors\\%s%d.ANI", info.textureName.str(), direction);
			else
				path.format("data\\cursors\\%s.ANI", info.textureName.str());
			if (TheGlobalData->m_modDir.isNotEmpty())
			{
				AsciiString mod;
				mod.format("%s%s", TheGlobalData->m_modDir.str(), path.str());
				if (TheLocalFileSystem->doesFileExist(mod.str()))
					path = mod;
			}
			std::vector<uint8_t> bytes;
			if (File *file = TheLocalFileSystem->openFile(path.str(), File::READ | File::BINARY))
			{
				const Int size = file->size();
				if (size > 0)
				{
					bytes.resize(size_t(size));
					if (file->read(bytes.data(), size) != size)
						bytes.clear();
				}
				file->close();
			}
			std::string why = bytes.empty() ? "missing or empty" : "";
			s.loaded = !bytes.empty() && w3dnative::decodeAniCursor(bytes.data(), bytes.size(), s.file, &why);
			if (s.loaded)
				++m_filesLoaded;
			else
			{
				++m_filesFailed;
				DEBUG_LOG(("W3DNativeMouse: cursor file %s: %s", path.str(), why.c_str()));
			}
			DEBUG_ASSERTCRASH(s.loaded, ("MissingCursor %s", path.str()));
		}
	}
}

const W3DNativeMouse::Slot *W3DNativeMouse::findSlot(MouseCursor cursor, Int direction) const
{
	if (cursor < FIRST_CURSOR || cursor >= NUM_MOUSE_CURSORS || direction < 0 || direction >= MAX_2D_CURSOR_DIRECTIONS)
		return nullptr;
	const Slot &s = m_slots[cursor][direction];
	return s.loaded ? &s : nullptr;
}

const w3dnative::AniCursor *W3DNativeMouse::getCursorFile(MouseCursor cursor, Int direction) const
{
	const Slot *s = findSlot(cursor, direction);
	return s ? &s->file : nullptr;
}

SDL_Cursor *W3DNativeMouse::getOSCursor(MouseCursor cursor, Int direction) const
{
	const Slot *s = findSlot(cursor, direction);
	return s ? s->os : nullptr;
}

// The SDL cursor of a decoded file (AniCursor.h's planOsCursor): one step
// is a colour cursor of the frame it names, at that frame's hot spot; an
// animation SDL's animated cursor of the steps' frames and times (SDL
// repeats it as Windows does), at their shared hot spot. Made once: when
// SDL cannot make it (or the file's frames have different hot spots, which
// one SDL cursor cannot show), the slot is marked failed and the cursor is
// drawn by the engine instead (applyCursor); not tried again every frame.
SDL_Cursor *W3DNativeMouse::osCursor(Slot &s)
{
	if (s.os || s.osTried || !s.loaded)
		return s.os;
	s.osTried = TRUE;
	++m_osAttempts;
	const w3dnative::OsCursorPlan plan = w3dnative::planOsCursor(s.file);
	if (!plan.supported)
	{
		s.osFailed = TRUE;
		DEBUG_LOG(("W3DNativeMouse: no SDL cursor for this file (%s): drawn instead", plan.why.c_str()));
		return nullptr;
	}
	std::vector<SDL_Surface *> surfaces;
	bool ok = true;
	for (int frame : plan.frames)
	{
		const w3dnative::CursorImage &image = s.file.frames[size_t(frame)];
		SDL_Surface *surface = SDL_CreateSurfaceFrom(image.width, image.height, SDL_PIXELFORMAT_RGBA32,
			const_cast<uint8_t *>(image.rgba.data()), image.width * 4);
		ok = ok && surface != nullptr;
		surfaces.push_back(surface);
	}
	if (ok && m_injected == INJECT_CREATE)
	{
		SDL_SetError("W3DNativeMouse: an injected failure (test)");
		ok = false;
	}
	if (ok)
	{
		if (plan.frames.size() > 1)
		{
			std::vector<SDL_CursorFrameInfo> frames;
			for (size_t i = 0; i < plan.frames.size(); ++i)
				frames.push_back(SDL_CursorFrameInfo{ surfaces[i], plan.ms[i] });
			s.os = SDL_CreateAnimatedCursor(frames.data(), int(frames.size()), plan.hotX, plan.hotY);
		}
		else
			s.os = SDL_CreateColorCursor(surfaces[0], plan.hotX, plan.hotY);
	}
	if (!s.os)
	{
		s.osFailed = TRUE;
		DEBUG_LOG(("W3DNativeMouse: SDL cursor not made (%s): drawn instead", SDL_GetError()));
	}
	for (SDL_Surface *surface : surfaces)
		if (surface)
			SDL_DestroySurface(surface);
	return s.os;
}

// A frame as a 2-D image of the engine (an A8R8G8B8 texture, point sampled).
Image *W3DNativeMouse::frameImage(Slot &s, Int frame)
{
	if (!s.loaded || frame < 0 || size_t(frame) >= s.file.frames.size())
		return nullptr;
	if (!s.textures)
	{
		const size_t n = s.file.frames.size();
		s.textures = new TextureClass *[n];
		s.images = new Image *[n];
		for (size_t i = 0; i < n; ++i)
			s.textures[i] = nullptr, s.images[i] = nullptr;
	}
	if (s.images[frame])
		return s.images[frame];
	const w3dnative::CursorImage &f = s.file.frames[size_t(frame)];
	TextureClass *texture = MSGNEW("TextureClass") TextureClass(f.width, f.height, WW3D_FORMAT_A8R8G8B8, MIP_LEVELS_1);
	SurfaceClass *surface = texture->Get_Surface_Level();
	Int pitch = 0;
	uint8_t *bits = surface ? static_cast<uint8_t *>(surface->Lock(&pitch)) : nullptr;
	if (!bits)
	{
		REF_PTR_RELEASE(surface);
		REF_PTR_RELEASE(texture);
		return nullptr;
	}
	for (Int y = 0; y < f.height; ++y)
		for (Int x = 0; x < f.width; ++x)
		{
			const uint8_t *in = &f.rgba[(size_t(y) * f.width + x) * 4];
			uint8_t *out = bits + size_t(y) * pitch + size_t(x) * 4;
			out[0] = in[2], out[1] = in[1], out[2] = in[0], out[3] = in[3];	// B, G, R, A
		}
	surface->Unlock();
	REF_PTR_RELEASE(surface);
	texture->Get_Filter().Set_Min_Filter(TextureFilterClass::FILTER_TYPE_NONE);
	texture->Get_Filter().Set_Mag_Filter(TextureFilterClass::FILTER_TYPE_NONE);
	texture->Get_Filter().Set_Mip_Mapping(TextureFilterClass::FILTER_TYPE_NONE);
	Image *image = newInstance(Image);
	Region2D uv;
	uv.lo.x = 0.0f, uv.lo.y = 0.0f, uv.hi.x = 1.0f, uv.hi.y = 1.0f;
	image->setStatus(IMAGE_STATUS_RAW_TEXTURE);
	image->setRawTextureData(texture);
	image->setUV(&uv);
	image->setTextureWidth(f.width);
	image->setTextureHeight(f.height);
	ICoord2D size;
	size.x = f.width, size.y = f.height;
	image->setImageSize(&size);
	s.textures[frame] = texture;
	s.images[frame] = image;
	return image;
}

Bool W3DNativeMouse::readFrameTexture(MouseCursor cursor, Int direction, Int frame, std::vector<uint8_t> &rgba, Int &width, Int &height)
{
	if (cursor < FIRST_CURSOR || cursor >= NUM_MOUSE_CURSORS || direction < 0 || direction >= MAX_2D_CURSOR_DIRECTIONS)
		return FALSE;
	Slot &s = slot(cursor, direction);
	if (!frameImage(s, frame))
		return FALSE;
	SurfaceClass *surface = s.textures[frame]->Get_Surface_Level();
	Int pitch = 0;
	const uint8_t *bits = surface ? static_cast<const uint8_t *>(surface->Lock(&pitch)) : nullptr;
	if (!bits)
	{
		REF_PTR_RELEASE(surface);
		return FALSE;
	}
	width = s.file.frames[size_t(frame)].width;
	height = s.file.frames[size_t(frame)].height;
	rgba.resize(size_t(width) * height * 4);
	for (Int y = 0; y < height; ++y)
		for (Int x = 0; x < width; ++x)
		{
			const uint8_t *in = bits + size_t(y) * pitch + size_t(x) * 4;	// B, G, R, A
			uint8_t *out = &rgba[(size_t(y) * width + x) * 4];
			out[0] = in[2], out[1] = in[1], out[2] = in[0], out[3] = in[3];
		}
	surface->Unlock();
	REF_PTR_RELEASE(surface);
	return TRUE;
}

// W3DMouse::setCursorDirection, as it is (the direction count is the
// current cursor's, the one being replaced).
void W3DNativeMouse::updateDirection(MouseCursor cursor)
{
	Coord2D offset = { 0, 0 };
	if (m_cursorInfo[cursor].numDirections > 1 && TheInGameUI && TheInGameUI->isScrolling())
	{
		offset = TheInGameUI->getScrollAmount();
		if (offset.x || offset.y)
		{
			offset.normalize();
			Real theta = WWMath::Atan2(offset.y, offset.x);
			theta = fmod(theta + WWMATH_TWO_PI, WWMATH_TWO_PI);
			Int numDirections = m_cursorInfo[m_currentCursor].numDirections;
			m_directionFrame = (Int)(theta / (WWMATH_TWO_PI / (Real)numDirections) + 0.5f);
			if (m_directionFrame >= numDirections)
				m_directionFrame = 0;
		}
		else
			m_directionFrame = 0;
	}
	else
		m_directionFrame = 0;
}

// W3DMouse::setCursor in RM_WINDOWS: the direction now, the cursor itself
// only while drawing (once a frame, against flicker).
void W3DNativeMouse::setCursor(MouseCursor cursor)
{
	m_directionFrame = 0;
	updateDirection(cursor);
	if (m_drawing)
		applyCursor(cursor);
	m_currentCursor = cursor;
}

// Win32Mouse::setCursor: NONE or invisible hides the cursor, else the
// cursor's file (none: hidden too, as SetCursor(nullptr)).
void W3DNativeMouse::applyCursor(MouseCursor cursor)
{
	Mouse::setCursor(cursor);
	if (hasLostFocus())
		return;	// another window's cursor
	const Int direction = m_directionFrame;
	Slot *s = (cursor >= FIRST_CURSOR && cursor < NUM_MOUSE_CURSORS && direction >= 0 && direction < MAX_2D_CURSOR_DIRECTIONS)
		? &slot(cursor, direction) : nullptr;
	const Bool show = cursor != NONE && m_visible && s && s->loaded;
	if (show && (cursor != m_shownCursor || direction != m_shownDirection || !m_cursorShown))
		m_animationStart = timeGetTime();
	// DRAWN, or the OS display's fallback: SDL could not make or set this
	// cursor (recorded in its slot, not tried again), so the engine draws it
	// and the OS cursor is hidden; the OS cursor is shown only once SDL took it.
	Bool drawn = FALSE;
	if (!show)
		SDL_HideCursor();
	else if (m_display == DISPLAY_OS && !s->osFailed)
	{
		SDL_Cursor *c = osCursor(*s);
		Bool ok = c != nullptr;
		if (ok && SDL_GetCursor() != c)
		{
			ok = m_injected != INJECT_SET && SDL_SetCursor(c);
			if (!ok)
			{
				s->osFailed = TRUE;
				DEBUG_LOG(("W3DNativeMouse: SDL_SetCursor failed (%s): drawn instead", m_injected == INJECT_SET ? "injected" : SDL_GetError()));
			}
		}
		if (ok)
			SDL_ShowCursor();
		else
		{
			SDL_HideCursor();
			drawn = TRUE;
		}
	}
	else
	{
		SDL_HideCursor();	// drawn by draw()
		drawn = TRUE;
	}
	m_cursorShown = show;
	m_shownDrawn = show && drawn;
	m_shownCursor = show ? cursor : NONE;
	m_shownDirection = show ? direction : 0;
	m_currentCursor = cursor;
}

// Win32Mouse::setVisibility: the cursor again (now, not at the next draw).
void W3DNativeMouse::setVisibility(Bool visible)
{
	Mouse::setVisibility(visible);
	applyCursor(getMouseCursor());
}

void W3DNativeMouse::setDisplay(CursorDisplay display)
{
	m_display = display;
	applyCursor(getMouseCursor());
}

void W3DNativeMouse::drawCursor()
{
	m_drawnFrame = -1;
	if (!m_cursorShown || !m_shownDrawn || hasLostFocus() || !TheDisplay)
		return;
	Slot &s = slot(m_shownCursor, m_shownDirection);
	const size_t step = s.file.stepAt(uint64_t(timeGetTime() - m_animationStart));
	const Int frame = step < s.file.sequence.size() ? s.file.sequence[step] : 0;
	Image *image = frameImage(s, frame);
	if (!image)
		return;
	const w3dnative::CursorImage &f = s.file.frames[size_t(frame)];
	m_drawnAt.x = m_currMouse.pos.x - f.hotX;
	m_drawnAt.y = m_currMouse.pos.y - f.hotY;
	TheDisplay->drawImage(image, m_drawnAt.x, m_drawnAt.y, m_drawnAt.x + f.width, m_drawnAt.y + f.height);
	m_drawnFrame = frame;
}

// W3DMouse::draw (RM_WINDOWS): the cursor chosen for this frame, the cursor
// text and the tooltip; DRAWN (or the OS display's fallback): the cursor
// image over them.
void W3DNativeMouse::draw()
{
	m_drawing = TRUE;
	setCursor(m_currentCursor);
	drawCursorText();
	if (m_visible)
		drawTooltip();
	if (m_shownDrawn)
		drawCursor();
	else
		m_drawnFrame = -1;
	m_drawing = FALSE;
}
