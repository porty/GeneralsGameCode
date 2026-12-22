#!/usr/bin/env python3
"""Version 4 trigger areas in Generals (batch 51b; upstream's #3634).

Writes maps for native_retail_generals_v4_maps into OUT_DIR (a Maps folder):
Zero Hour's Twilight Flame from the Zero Hour install's MapsZH.big, which
names each trigger area's layer (PolygonTriggers version 4). A retail
compatible Generals reads such areas as version 3, from the wrong bytes, and
reads past the end of the file (the shadow of PolygonTrigger.cpp,
polygontrigger-v4-*). As Zero Hour ships it the misread goes through the
chunks after the areas, the first area ("CombatZone") gets hundreds of points
from them, and nothing in a game between computer players depends on it:
none of the reader's three special cases changes a CRC there (nor on
Whiteout, the other such map tried; 30 checks each). So besides the
map as shipped, two maps with the area chunk moved to the end of the file and
written as a version 3 reader takes it:

  NativeV4 Water: one water area (a version 3 reader takes it so) whose points
    run out at the end of the file: three of the file's, north of the map, and
    then the point read where there is no byte left, which the VC6 game takes
    from its stack (the shadow's misreadEnd; 0x0026F8C0 in the VC6 build
    under Wine, 65533 times). At any stack address no place on the map is in
    the area; at 0 both players' bases are under water.
  NativeV4 Head: an area with its three points, then a second area whose
    number the file cuts: its ID is the file's one byte over the stack's word.
  NativeV4 SameID, SameID3 (batch 51e): an area with its three points, then
    "Second" with the same ID, eight points of which the file holds two (and
    in SameID3 a third area past the end): a save loads the second area into
    the first (upstream's lookup by ID).
In each the VC6 game goes on past the end of the file to make every area the
count says, each further one with the stack's word for its ID, river start
and number of points, every point that word, and no name (batch 51c: the
shadow makes the same list; Data/generals_v4_areas.txt). A count it cannot
hold ends the VC6 game while it loads (under Wine 59 such areas of the
replay's 0x0026F8C0 points, 1.81 GB of arrays, where 58 play; the shadow
refuses a map whose arrays of points, as VC6 allocates them, pass 1.792 GB,
batch 51e). Natively each area past the end is one point and how often it
repeats (batch 51d), in memory and in a native save.
Each map is written uncompressed (the game reads both). The replays of
Tests/Native/Data/generals_v4_*.rep were recorded on these maps by a native
Generals, computer players only, and their CRC messages are what the VC6
build of this source computes playing them under Wine.

  retail_v4_maps.py ZH_INSTALL OUT_DIR
Exit 77 when the Zero Hour install has no MapsZH.big.
"""
import os
import struct
import sys

SOURCE = "maps\\twilight flame\\twilight flame.map"


def read_from_big(path, wanted):
    with open(path, "rb") as f:
        head = f.read(16)
        if head[:4] not in (b"BIGF", b"BIG4"):
            return None
        count = struct.unpack(">I", head[8:12])[0]
        for _ in range(count):
            offset, size = struct.unpack(">II", f.read(8))
            name = b""
            while (c := f.read(1)) != b"\0":
                name += c
            if name.decode("latin-1").lower() == wanted:
                f.seek(offset)
                return f.read(size)
    return None


def refpack(data):
    """An EA RefPack file ("EAR\\0", its size, then the 10FB stream)."""
    size = struct.unpack("<I", data[4:8])[0]
    s = data[8:]
    i = 2 + (4 if s[0] & 0x80 else 3)  # flags, 0xFB, the size in 3 bytes (4 with flag 0x80)
    out = bytearray()
    while i < len(s):
        b0 = s[i]
        if b0 < 0x80:
            b1 = s[i + 1]
            i += 2
            lit = b0 & 3
            n, off = ((b0 & 0x1C) >> 2) + 3, ((b0 & 0x60) << 3) + b1 + 1
        elif b0 < 0xC0:
            b1, b2 = s[i + 1], s[i + 2]
            i += 3
            lit = b1 >> 6
            n, off = (b0 & 0x3F) + 4, ((b1 & 0x3F) << 8) + b2 + 1
        elif b0 < 0xE0:
            b1, b2, b3 = s[i + 1], s[i + 2], s[i + 3]
            i += 4
            lit = b0 & 3
            n, off = ((b0 & 0x0C) << 6) + b3 + 5, ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1
        elif b0 < 0xFC:
            i += 1
            lit = ((b0 & 0x1F) << 2) + 4
            out += s[i:i + lit]
            i += lit
            continue
        else:
            i += 1
            lit = b0 & 3
            out += s[i:i + lit]
            break
        out += s[i:i + lit]
        i += lit
        for _ in range(n):
            out.append(out[-off])
    if len(out) != size:
        raise ValueError("RefPack: %d bytes, the header says %d" % (len(out), size))
    return bytes(out)


def parse(data):
    """The name table (as bytes) and the top-level chunks: (id, version, data)."""
    if data[:4] != b"CkMp":
        raise ValueError("not a map file")
    count = struct.unpack("<I", data[4:8])[0]
    p = 8
    names = {}
    for _ in range(count):
        n = data[p]
        names[data[p + 1:p + 1 + n].decode("latin-1")] = struct.unpack("<I", data[p + 1 + n:p + 5 + n])[0]
        p += 5 + n
    table = data[:p]
    chunks = []
    while p + 10 <= len(data):
        cid, version, size = struct.unpack("<IHI", data[p:p + 10])
        chunks.append((cid, version, data[p + 10:p + 10 + size]))
        p += 10 + size
    return table, names, chunks


def chunk(cid, version, body):
    return struct.pack("<IHI", cid, version, len(body)) + body


def name(text):
    raw = text.encode("latin-1")
    return struct.pack("<H", len(raw)) + raw


def ints(*values):
    return b"".join(struct.pack("<i", v) for v in values)


def areas_last(table, names, chunks, body):
    """The map with its PolygonTriggers chunk (version 4) replaced by body, at the end."""
    triggers = names["PolygonTriggers"]
    rest = b"".join(chunk(c, v, d) for c, v, d in chunks if c != triggers)
    return table + rest + chunk(triggers, 4, body)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    big = os.path.join(sys.argv[1], "MapsZH.big")
    data = read_from_big(big, SOURCE) if os.path.isfile(big) else None
    if data is None:
        print("retail_v4_maps.py: no %s in %s; skipped" % (SOURCE, big))
        return 77
    if data[:4] == b"EAR\0":
        data = refpack(data)
    table, names, chunks = parse(data)
    version = {c: v for c, v, _ in chunks}.get(names.get("PolygonTriggers"))
    if version != 4:
        print("retail_v4_maps.py: FAIL: Twilight Flame's trigger areas are version %s, not 4" % version)
        return 1
    # The playable area is 4900 by 4900, the two players start at (537, 3188)
    # and (1733, 4205); water 400 high is over every place. The area's three
    # points are north of the map (y 8000 and 9000): with the point read past
    # the end at a stack address (any from 9000 up) no place on the map is
    # within it; with the point at 0 both bases are under water.
    water = name("NativeWater") + ints(1) + bytes([1, 0]) + ints(0, 1 << 16) \
        + ints(-500, 9000, 400, 4500, 9000, 400, 4500, 8000, 400)
    head = name("NativeArea") + ints(1) + bytes([0, 0]) + ints(0, 3) \
        + ints(2450, 2450, 0, 2750, 2450, 0, 2750, 2750, 0) + name("") + b"\x02"
    # Batch 51e (Fable): an area past the end of the file with the ID of an
    # area before it. A save names areas by ID and the load puts each into the
    # first area with it, so the second's points and repeats go to the first
    # (as VC6 reads the saved count of points into the first's array): the
    # first area's three points, then "Second", whose eight points the file
    # cuts after two; and the same with a third area past the end.
    first = name("NativeArea") + ints(1) + bytes([0, 0]) + ints(0, 3) \
        + ints(2450, 2450, 0, 2750, 2450, 0, 2750, 2750, 0)
    second = name("Second") + ints(1) + bytes([0, 0]) + ints(0, 8) + ints(3000, 3000, 0, 3300, 3000, 0)
    maps = {
        "NativeV4 Shipped": data,
        "NativeV4 Water": areas_last(table, names, chunks, ints(2) + water),
        "NativeV4 Head": areas_last(table, names, chunks, ints(2) + head),
        "NativeV4 SameID": areas_last(table, names, chunks, ints(2) + first + second),
        "NativeV4 SameID3": areas_last(table, names, chunks, ints(3) + first + second),
    }
    for title, content in maps.items():
        folder = os.path.join(sys.argv[2], title)
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, title + ".map"), "wb") as f:
            f.write(content)
    print("retail_v4_maps.py: %d maps in %s" % (len(maps), sys.argv[2]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
