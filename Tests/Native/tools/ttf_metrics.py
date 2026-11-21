#!/usr/bin/env python3
#
#	Command & Conquer Generals Zero Hour(tm)
#	Copyright 2026 TheSuperHackers
#
#	This program is free software: you can redistribute it and/or modify
#	it under the terms of the GNU General Public License as published by
#	the Free Software Foundation, either version 3 of the License, or
#	(at your option) any later version.
#
#	This program is distributed in the hope that it will be useful,
#	but WITHOUT ANY WARRANTY; without even the implied warranty of
#	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#	GNU General Public License for more details.
#
#	You should have received a copy of the GNU General Public License
#	along with this program.  If not, see <http://www.gnu.org/licenses/>.

"""The numbers native_d3d8_shim_truetype checks, worked out from the font
files' own tables apart from the shim (batch 41, committed in batch 41b).

    ttf_metrics.py FONTDIR            the test's numbers, as the test pins them
    ttf_metrics.py --dump FILE...     each file's tables (and its composites)

FONTDIR holds LiberationSans-{Regular,Bold}.ttf, LiberationSerif-Regular.ttf
and LiberationMono-Regular.ttf, as the test's (d3d8_shim.cmake finds it).

What it computes, the way GDI does for a TrueType face (and the shim's
WinGdi.cpp / TrueTypeFont.cpp after it; docs/renderer-backend-design.md,
section 14), with only the standard library:

- the tables read: head (unitsPerEm, fontRevision), hhea (ascender,
  descender, lineGap, advanceWidthMax, numberOfHMetrics), maxp (numGlyphs),
  OS/2 (version, xAvgCharWidth, usWinAscent, usWinDescent), post
  (isFixedPitch), hmtx (advances), cmap (the subtable stb_truetype picks:
  the last Microsoft Unicode BMP / full or Unicode-platform record; formats
  4 and 12 read here) and name (ID 5, the version string);
- for a CreateFont height of -EM pixels: the scale EM / unitsPerEm; the
  cell (tmHeight) round((usWinAscent + usWinDescent) x scale), the descent
  round(usWinDescent x scale), the ascent the difference, the internal
  leading cell - EM, the external leading round(max(0, lineGap - ((winAscent
  + winDescent) - (ascender - descender))) x scale), the widest
  round(advanceWidthMax x scale), the average round(xAvgCharWidth x scale)
  with Arial's xAvgCharWidth (904 regular, 983 bold) for Liberation Sans,
  whose OS/2 version 3 averages every glyph (1187);
- each advance round(hmtx advance x scale) (GDI's whole-pixel advances, no
  kerning), an extent the sum of its characters' advances; a CreateFont
  width W scales horizontally by W / the average character width;
- .notdef's advance (glyph 0) for a character the cmap does not map.

Every number native_d3d8_shim_truetype.cpp pins was printed by this script
over /usr/share/fonts/liberation (Arch's ttf-liberation, Liberation 2.1.5):
the cell, ascent, descent, leadings, average and widest at 16 pixels, the
advances of "Hello", i, m, W, the 19-pixel options-menu labels, bold's,
"Generals" at 0.4 em, Courier's 13 pixels, Times New Roman's 19-pixel cell
and descent, .notdef's 12 pixels, and the two tables of every advance from
' ' to '~' (regular and bold, the advances at a 2048-pixel em: the hmtx
values themselves). The test runs only over Liberation 2.x (head's
fontRevision 2.0 or later; 1.x is metric-compatible with Arial too, but its
other tables were not checked: the test skips it, with a message). Run it
again over another font directory to see what would change.
"""

import os
import struct
import sys


class Font:
    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            self.data = f.read()
        d = self.data
        if len(d) < 12:
            raise ValueError("%s: too short" % path)
        n = struct.unpack(">H", d[4:6])[0]
        self.tables = {}
        for i in range(n):
            e = d[12 + 16 * i: 28 + 16 * i]
            tag = e[0:4].decode("latin-1")
            off, length = struct.unpack(">II", e[8:16])
            self.tables.setdefault(tag, (off, length))
        head = self.table("head")
        self.unitsPerEm = self.u16(head + 18)
        self.fontRevision = self.u32(head + 4) / 65536.0
        self.locaFormat = self.s16(head + 50)
        hhea = self.table("hhea")
        self.ascender = self.s16(hhea + 4)
        self.descender = self.s16(hhea + 6)
        self.lineGap = self.s16(hhea + 8)
        self.advanceWidthMax = self.u16(hhea + 10)
        self.numberOfHMetrics = self.u16(hhea + 34)
        self.numGlyphs = self.u16(self.table("maxp") + 4)
        os2 = self.table("OS/2")
        self.os2Version = self.u16(os2)
        self.xAvgCharWidth = self.s16(os2 + 2)
        self.weightClass = self.u16(os2 + 4)
        self.winAscent = self.u16(os2 + 74)
        self.winDescent = self.u16(os2 + 76)
        self.fixedPitch = self.u32(self.table("post") + 12) != 0
        self.cmapRecords, self.indexMap = self.pickCmap()
        self.version = self.name(5)

    def table(self, tag):
        if tag not in self.tables:
            raise ValueError("%s: no %s table" % (self.path, tag))
        return self.tables[tag][0]

    def u16(self, at):
        return struct.unpack(">H", self.data[at:at + 2])[0]

    def s16(self, at):
        return struct.unpack(">h", self.data[at:at + 2])[0]

    def u32(self, at):
        return struct.unpack(">I", self.data[at:at + 4])[0]

    def name(self, ident):
        """The name table's string ID (Windows Unicode first, else Mac Roman)."""
        t = self.tables.get("name")
        if not t:
            return ""
        base = t[0]
        count, strings = self.u16(base + 2), base + self.u16(base + 4)
        found = ""
        for i in range(count):
            r = base + 6 + 12 * i
            platform, encoding, _, nid, length, off = struct.unpack(">HHHHHH", self.data[r:r + 12])
            if nid != ident:
                continue
            raw = self.data[strings + off: strings + off + length]
            if platform == 3:
                return raw.decode("utf-16-be", "replace")
            if platform == 1 and not found:
                found = raw.decode("latin-1")
        return found

    def pickCmap(self):
        """The encoding records and the subtable stb_truetype's stbtt_InitFont
        picks (the last record of Microsoft Unicode BMP / full or of the
        Unicode platform)."""
        cmap = self.table("cmap")
        records = []
        pick = None
        for i in range(self.u16(cmap + 2)):
            r = cmap + 4 + 8 * i
            platform, encoding, off = self.u16(r), self.u16(r + 2), self.u32(r + 4)
            fmt = self.u16(cmap + off)
            records.append((platform, encoding, off, fmt))
            if (platform == 3 and encoding in (1, 10)) or platform == 0:
                pick = cmap + off
        return records, pick

    def glyph(self, cp):
        """CP's glyph through the picked subtable (formats 4 and 12), 0 when unmapped."""
        at = self.indexMap
        fmt = self.u16(at)
        if fmt == 4:
            if cp > 0xFFFF:
                return 0
            seg = self.u16(at + 6) // 2
            for i in range(seg):
                end = self.u16(at + 14 + 2 * i)
                if cp > end:
                    continue
                start = self.u16(at + 16 + 2 * seg + 2 * i)
                if cp < start:
                    return 0
                delta = self.s16(at + 16 + 4 * seg + 2 * i)
                rangeAt = at + 16 + 6 * seg + 2 * i
                ro = self.u16(rangeAt)
                if ro == 0:
                    return (cp + delta) & 0xFFFF
                g = self.u16(rangeAt + ro + 2 * (cp - start))
                return (g + delta) & 0xFFFF if g else 0
            return 0
        if fmt == 12:
            for i in range(self.u32(at + 12)):
                g = at + 16 + 12 * i
                s, e, first = self.u32(g), self.u32(g + 4), self.u32(g + 8)
                if s <= cp <= e:
                    return first + cp - s
            return 0
        raise ValueError("%s: cmap format %d not read here" % (self.path, fmt))

    def advance(self, glyph):
        hmtx = self.table("hmtx")
        i = min(glyph, self.numberOfHMetrics - 1)
        return self.u16(hmtx + 4 * i)

    def glyphRange(self, g):
        loca, glyf = self.table("loca"), self.table("glyf")
        if self.locaFormat:
            a, b = self.u32(loca + 4 * g), self.u32(loca + 4 * g + 4)
        else:
            a, b = 2 * self.u16(loca + 2 * g), 2 * self.u16(loca + 2 * g + 2)
        return glyf + a, glyf + b

    def components(self, g):
        """A composite glyph's components: (record offset in the file, flags,
        glyph index); [] for a simple or empty glyph."""
        a, b = self.glyphRange(g)
        if b - a < 10 or self.s16(a) >= 0:
            return []
        out, p, more = [], a + 10, True
        while more and p + 4 <= b:
            flags, gidx = self.u16(p), self.u16(p + 2)
            out.append((p, flags, gidx))
            p += 4 + (4 if flags & 1 else 2)
            p += 2 if flags & 8 else 4 if flags & 0x40 else 8 if flags & 0x80 else 0
            more = bool(flags & 0x20)
        return out


def rnd(v):
    """Round half away from zero (std::lround)."""
    return int(v + 0.5) if v >= 0 else -int(-v + 0.5)


class Gdi:
    """A CreateFont of FONT at a -EM height (WIDTH: the average character
    width asked for, 0 for the face's own), as GDI reports it."""

    def __init__(self, font, em, width=0, arialAverage=None):
        self.font = font
        self.sy = em / font.unitsPerEm
        self.average = arialAverage if arialAverage else font.xAvgCharWidth
        self.sx = width / self.average if width else self.sy
        self.em = em

    def metrics(self):
        f, sy = self.font, self.sy
        cell = rnd((f.winAscent + f.winDescent) * sy)
        descent = rnd(f.winDescent * sy)
        gap = f.lineGap - ((f.winAscent + f.winDescent) - (f.ascender - f.descender))
        return {
            "height": cell, "ascent": cell - descent, "descent": descent, "internal": cell - self.em,
            "external": max(0, rnd(gap * sy)), "average": rnd(self.average * self.sx),
            "widest": max(1, rnd(f.advanceWidthMax * self.sx)),
        }

    def advance(self, ch):
        return rnd(self.font.advance(self.font.glyph(ord(ch))) * self.sx)

    def extent(self, text):
        return sum(self.advance(c) for c in text)


def report(fontdir):
    sans = Font(os.path.join(fontdir, "LiberationSans-Regular.ttf"))
    bold = Font(os.path.join(fontdir, "LiberationSans-Bold.ttf"))
    serif = Font(os.path.join(fontdir, "LiberationSerif-Regular.ttf"))
    mono = Font(os.path.join(fontdir, "LiberationMono-Regular.ttf"))
    for f in (sans, bold, serif, mono):
        print("%s: %s (fontRevision %.3f), unitsPerEm %d, usWin %d / %d, hhea %d / %d / gap %d, advanceWidthMax %d, "
              "OS/2 v%d xAvgCharWidth %d, fixed pitch %d, numGlyphs %d, cmap %s, picked format %d"
              % (os.path.basename(f.path), f.version, f.fontRevision, f.unitsPerEm, f.winAscent, f.winDescent,
                 f.ascender, f.descender, f.lineGap, f.advanceWidthMax, f.os2Version, f.xAvgCharWidth, f.fixedPitch,
                 f.numGlyphs, f.cmapRecords, f.u16(f.indexMap)))
    if any(f.fontRevision < 2.0 for f in (sans, bold, serif, mono)):
        print("note: not Liberation 2.x; the test's numbers were made from 2.1.5 (the test skips other versions)")
    g16 = Gdi(sans, 16, arialAverage=904)
    m = g16.metrics()
    print("Arial 16 px: cell %(height)d ascent %(ascent)d descent %(descent)d internal %(internal)d external %(external)d "
          "average %(average)d widest %(widest)d" % m)
    print("Arial 16 px: Hello %d, i %d, m %d, W %d" % (g16.extent("Hello"), g16.advance("i"), g16.advance("m"), g16.advance("W")))
    g = Gdi(sans, 16, width=6, arialAverage=904)
    print("Generals 16 px, width 6: average %d, H %d" % (g.metrics()["average"], g.advance("H")))
    b16 = Gdi(bold, 16, arialAverage=983)
    print("Arial bold 16 px: average %d, Hello %d, m %d" % (b16.metrics()["average"], b16.extent("Hello"), b16.advance("m")))
    g19 = Gdi(sans, 19, arialAverage=904)
    print("Arial 19 px: \"Alternate Mouse Setup\" %d, \"Double Click Guard\" %d"
          % (g19.extent("Alternate Mouse Setup"), g19.extent("Double Click Guard")))
    c13 = Gdi(mono, 13)
    print("Courier 13 px: iWm %d, average %d" % (c13.extent("iWm"), c13.metrics()["average"]))
    t19 = Gdi(serif, 19).metrics()
    print("Times New Roman 19 px: cell %d, descent %d" % (t19["height"], t19["descent"]))
    print("notdef at 16 px: %d (glyph 0, %d units)" % (rnd(sans.advance(0) * 16 / sans.unitsPerEm), sans.advance(0)))
    for f, label in ((sans, "regular"), (bold, "bold")):
        units = [f.advance(f.glyph(c)) for c in range(0x20, 0x7F)]
        print("advances ' '..'~' %s (units): %s" % (label, ", ".join(str(u) for u in units)))


def dump(path):
    f = Font(path)
    print("%s: %s, fontRevision %.3f, numGlyphs %d, loca format %d" % (path, f.version, f.fontRevision, f.numGlyphs, f.locaFormat))
    for tag, (off, length) in sorted(f.tables.items()):
        print("  table %s at %d, %d bytes" % (tag, off, length))
    for platform, encoding, off, fmt in f.cmapRecords:
        print("  cmap record platform %d encoding %d: subtable at cmap + %d, format %d" % (platform, encoding, off, fmt))
    print("  picked subtable at %d" % f.indexMap)
    shown = 0
    for cp in list(range(0x20, 0x7F)) + list(range(0xA0, 0x180)):
        g = f.glyph(cp)
        comps = f.components(g) if g else []
        if comps and shown < 12:
            shown += 1
            print("  U+%04X glyph %d composite: %s" % (cp, g, ", ".join("record at %d flags 0x%x glyph %d" % c for c in comps)))


def main(argv):
    if len(argv) >= 2 and argv[0] == "--dump":
        for p in argv[1:]:
            dump(p)
        return 0
    if len(argv) != 1:
        print(__doc__.split("\n\n")[1])
        return 2
    report(argv[0])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
