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

// TrueType glyphs for the shim's GDI text (batch 41; WinGdi.cpp draws with
// them, the bitmap font of BitmapFont.h is the fallback), rasterized by
// stb_truetype (the repository's stb dependency, cmake/stb.cmake). The face
// a CreateFont names is mapped to a font file found at run time (no font is
// shipped in the repository; docs/renderer-backend-design.md, section 14):
//
// - the file names tried, per family and weight, in this order: Windows' own
//   file (arial.ttf or macOS's Arial.ttf, arialbd.ttf or "Arial Bold.ttf",
//   ...: on every Mac, and wherever Microsoft's core fonts are installed),
//   then the metric-compatible Liberation file (LiberationSans-Regular.ttf,
//   ...: SIL OFL 1.1, packaged by the Linux distributions), then Chrome OS's
//   Arimo / Tinos / Cousine (the same designs under their first names); file
//   names compare without case;
// - the directories searched: RTS_NATIVE_FONT_DIR (a ':'-separated list)
//   when it is set, instead of the built-in list, which is, in order,
//   /System/Library/Fonts/Supplemental, /System/Library/Fonts, /Library/Fonts
//   and ~/Library/Fonts (macOS), $XDG_DATA_HOME/fonts (or
//   ~/.local/share/fonts), ~/.fonts, and the fonts directory of every
//   $XDG_DATA_DIRS entry (default /usr/local/share:/usr/share), each searched
//   six directories deep (no fontconfig); a name found in an earlier
//   directory wins;
// - RTS_NATIVE_FONT=bitmap: the bitmap font for every face.
//
// A family none of whose files is found falls back to the bitmap font (the
// client always starts). Faces map to four families: Sans (Arial;
// "Generals", which FontCharsClass turns into Arial itself; Helvetica,
// Verdana, Placard MT Condensed, MS Sans Serif, Arial Unicode MS and every
// face not listed: GDI's own substitute is Arial), Serif (Times New Roman,
// Times), Mono (Courier, Courier New, FixedSys, Lucida Console, Consolas,
// Terminal) and Tahoma (its own file first, then Sans's).
//
// Font files are mapped read-only once and stay mapped for the process's
// lifetime; faces are immutable once loaded. Lookups take a mutex of their
// own: safe from any thread (the engine builds glyphs on its main thread).
// stb_truetype checks no offsets itself, so everything the shim has it read
// (stbtt_InitFont, FindGlyphIndex, GetGlyphHMetrics, GetGlyphBitmapBox,
// GetGlyphShape, Rasterize; never its kerning, CFF or SVG code) is checked
// against the file's size before it is handed the file: the table directory
// (each table it uses inside the file and after the directory, glyf not
// empty, no CFF or CFF2 table: batch 41c, a glyf at offset 0 had sent
// stb_truetype to an unchecked CFF table), the metrics tables, the glyph
// locations, the character map it picks (batch 41b: its subtable and the
// structures stbtt_FindGlyphIndex walks, formats 0, 4, 6, 12 and 13, format
// 4's search header as the specification derives it; another format
// refuses the file) and every glyph's outline (batch 41b: a simple glyph's
// points and contours as stb_truetype walks them, a composite's records, at
// most 8 levels of components counted whatever each holds and without a
// cycle, at most 4096 outlines expanded with repeats, their vertices inside
// stb_truetype's 16 bits, at most 2^20 vertices; batch 41c). A refused file is passed over for the chain's next
// name; a damaged glyph of a file otherwise fine is drawn as .notdef. Only
// files in the directories above are read (fonts the system or the user
// installed; one bad file in ~/.fonts must not stop the client: it is
// refused or its bad glyphs replaced, never trusted).
//
// A file that cannot be read for now (memory, descriptors or a mapping
// running out: EMFILE, ENFILE, ENOMEM, EINTR, EAGAIN, ENOBUFS), like a
// directory that cannot be listed for now, is no answer: that font gets the
// bitmap font and nothing is kept, the next font asks again (batch 41b,
// the review). Other open errors (no such file, no permission) refuse the
// file. The search's own state is in static storage (made without
// allocating), so an allocation failure never escapes CreateFontA.

#pragma once

#include <cstdint>

namespace d3d8shim
{
namespace ttf
{

enum class Family { Sans, Serif, Mono, Tahoma };
constexpr int FAMILY_COUNT = 4;

/// The family FACE (a CreateFont face name, any case; null: Sans) maps to.
Family familyOf(const char *face);

/// One loaded font file (immutable).
struct Face
{
	const char *path = nullptr;			///< the file (for reports and tests)
	int unitsPerEm = 2048;
	int winAscent = 0, winDescent = 0;	///< OS/2 usWinAscent, usWinDescent (hhea's without OS/2)
	int hheaAscent = 0, hheaDescent = 0, hheaLineGap = 0;
	int advanceWidthMax = 0;			///< hhea
	int averageUnits = 0;				///< xAvgCharWidth as Windows' face has it (TrueTypeFont.cpp)
	bool boldFile = false;				///< a bold file (find() may answer the regular one for bold)
	bool fixedPitch = false;			///< post.isFixedPitch
	Family family = Family::Sans;
	const void *info = nullptr;			///< stb_truetype's stbtt_fontinfo
	int numGlyphs = 0;					///< maxp
	const uint8_t *usable = nullptr;	///< per glyph: 1 when its outline passed the checks above

	/// CP's glyph: 0 (the font's .notdef, a box in these fonts) for a
	/// character the font lacks, a value above U+10FFFF, a glyph the font
	/// does not have or one whose outline failed the checks.
	int glyph(uint32_t cp) const;
	/// GLYPH's advance in font units.
	int advanceUnits(int glyph) const;
	/// GLYPH's ink box at the scales (pixels per font unit), in pixels from
	/// the pen on the baseline, y down; false for an empty glyph.
	bool box(int glyph, double sx, double sy, int &x0, int &y0, int &x1, int &y1) const;
	/// The part of GLYPH's coverage (8 bits a pixel) from (X0, Y0) to
	/// (X0 + W, Y0 + H), in the box's coordinates, into OUT (W x H, zeroed by
	/// the caller): stb_truetype's antialiased rasterizer, unhinted, in
	/// columns of 64 pixels on a grid fixed by the glyph's box (batch 41b,
	/// 41c), so the same pixels whatever part is asked for: a glyph at most
	/// 64 pixels wide (and 4096 tall, its box not starting at the baseline
	/// row) exactly stbtt_MakeGlyphBitmapSubpixel's, a wider one within one
	/// coverage level of it. False when memory could not be had (OUT then
	/// incomplete).
	bool rasterize(int glyph, double sx, double sy, int x0, int y0, int w, int h, uint8_t *out) const;
};

/// The face for FAMILY, regular or bold; null when none was found (the
/// bitmap font) or when memory or a descriptor for the search could not be
/// had (nothing kept: asked again next time). BOLD with only a regular file answers the regular face
/// (Face::boldFile false: the caller simulates the weight).
const Face *find(Family family, bool bold);

/// Forgets every lookup: RTS_NATIVE_FONT_DIR and RTS_NATIVE_FONT are read
/// again at the next find. Files loaded stay mapped and their faces valid
/// (fonts made before keep them). For tests.
void resetSearch();

} // namespace ttf
} // namespace d3d8shim
