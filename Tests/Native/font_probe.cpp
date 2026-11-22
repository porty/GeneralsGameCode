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

// native_font_probe (batch 41c, the review of 41b): which TrueType file the
// native client's text would be drawn with, found by the client's own code
// (the D3D8 shim's CreateFontA over TrueTypeFont.cpp's search: the same
// directories, names, depth, hidden directories skipped, links followed,
// damaged files refused), for tools/native_client.sh, whose --font-dir
// warning had used a find of its own that disagreed with the search. One
// line per face and weight the engine asks for:
//
//   font: Arial 400: /usr/share/fonts/liberation/LiberationSans-Regular.ttf
//   font: Arial 700: (bitmap)
//
// "(bitmap)" when no file is found (the client then draws that face with the
// shim's bitmap font). RTS_NATIVE_FONT_DIR and RTS_NATIVE_FONT are read as
// the client reads them. Exit 0.

#include <windows.h>

#include "D3D8Shim/Window.h"

#include <cstdio>

int main()
{
	const struct
	{
		const char *face;
		int weight;
	} faces[] = { { "Arial", FW_NORMAL }, { "Arial", FW_BOLD }, { "Times New Roman", FW_NORMAL }, { "Times New Roman", FW_BOLD },
		{ "Courier New", FW_NORMAL }, { "Courier New", FW_BOLD } };
	for (const auto &f : faces)
	{
		const HFONT font = CreateFontA(-16, 0, 0, 0, f.weight, 0, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
			ANTIALIASED_QUALITY, VARIABLE_PITCH, f.face);
		const char *file = font ? d3d8shim::gdiFontFile(font) : nullptr;
		std::printf("font: %s %d: %s\n", f.face, f.weight, file ? file : "(bitmap)");
		if (font)
			DeleteObject(font);
	}
	return 0;
}
