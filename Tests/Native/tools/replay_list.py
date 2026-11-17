"""Lists a Zero Hour / Generals replay (.rep): the header fields and every
recorded command up to a frame, with their arguments.

    python3 -I replay_list.py MessageStream.h FILE.rep [UNTIL_FRAME] [--objects]

The format follows GeneralsMD's Recorder.cpp (readReplayHeader,
appendNextCommand, readArgument); MessageStream.h gives the message names.
--objects prints only "frame player message objectID argIndex objOrdinal
objCount" for each nonzero object-ID argument: its index among all the
command's arguments and among its object-ID arguments, and how many nonzero
object-ID arguments the command has (input for replay_object_check.py). Written by a reviewer (Fable)
for batch 20, kept here so the batch 17-20 findings can be reproduced.
"""
import re
import struct
import sys

def enum_names(header_path):
    text = open(header_path, encoding="latin-1").read()
    start = text.index("enum Type")
    end = text.index("MSG_COUNT", start)
    body = text[start:end]
    names = {}
    value = -1
    for line in body.splitlines():
        line = re.sub(r"//.*", "", line).strip()
        if line.startswith("#") or not line.startswith("MSG_"):
            continue
        m = re.match(r"(MSG_\w+)\s*(?:=\s*(\d+))?", line)
        if not m:
            continue
        value = int(m.group(2)) if m.group(2) else value + 1
        names[value] = m.group(1)
    return names

ARG_SIZE = {0: 4, 1: 4, 2: 1, 3: 4, 4: 4, 5: 4, 6: 12, 7: 8, 8: 16, 9: 4, 10: 2}
ARG_NAME = ["int", "real", "bool", "obj", "drw", "team", "loc", "pix", "pixreg", "time", "wchar"]

def read_utf16z(b, i):
    s = []
    while True:
        u = struct.unpack_from("<H", b, i)[0]
        i += 2
        if u == 0:
            return "".join(s), i
        s.append(chr(u))

def read_asciiz(b, i):
    j = b.index(b"\0", i)
    return b[i:j].decode("latin-1"), j + 1

def main():
    names = enum_names(sys.argv[1])
    b = open(sys.argv[2], "rb").read()
    positional = [a for a in sys.argv[3:] if not a.startswith("--")]
    until = int(positional[0]) if positional else 130
    objects_only = "--objects" in sys.argv
    assert b[:6] == b"GENREP"
    i = 6
    start, end, frames, desync, quit = struct.unpack_from("<iiIBB", b, i)
    i += 14
    discons = b[i:i + 8]
    i += 8
    name, i = read_utf16z(b, i)
    tv = struct.unpack_from("<8H", b, i)
    i += 16
    ver, i = read_utf16z(b, i)
    vertime, i = read_utf16z(b, i)
    vernum, exe, ini = struct.unpack_from("<III", b, i)
    i += 12
    opts, i = read_asciiz(b, i)
    local, i = read_asciiz(b, i)
    # playbackFile: difficulty, originalGameMode, rankPoints, maxFPS (Int each)
    difficulty, mode, rank, maxfps = struct.unpack_from("<iiii", b, i)
    i += 16
    if not objects_only:
        print("difficulty=%d mode=%d rank=%d maxFPS=%d" % (difficulty, mode, rank, maxfps))
        print("frames=%d desync=%d quit=%d discons=%s" % (frames, desync, quit, discons.hex()))
        print("version=%r time=%r num=0x%x exeCRC=0x%08X iniCRC=0x%08X" % (ver, vertime, vernum, exe, ini))
        print("date=%s local=%s" % (tv, local))
        print("options=%s" % opts)
    n = 0
    first_crc = None
    types_seen = {}
    while i < len(b):
        frame, typ, player, ntypes = struct.unpack_from("<IiiB", b, i)
        i += 13
        spec = []
        for _ in range(ntypes):
            t, cnt = struct.unpack_from("<BB", b, i)
            i += 2
            spec.append((t, cnt))
        args = []
        obj_args = []  # (objectID, argument index, object-argument ordinal)
        for t, cnt in spec:
            for _ in range(cnt):
                raw = b[i:i + ARG_SIZE[t]]
                i += ARG_SIZE[t]
                if t == 3:
                    obj_args.append((struct.unpack("<i", raw)[0], len(args), len(obj_args)))
                if t == 0 or t in (3, 4, 5, 9):
                    args.append("%s:%d" % (ARG_NAME[t], struct.unpack("<i", raw)[0]))
                elif t == 1:
                    args.append("real:%g" % struct.unpack("<f", raw)[0])
                elif t == 2:
                    args.append("bool:%d" % raw[0])
                elif t == 6:
                    args.append("loc:(%g,%g,%g)" % struct.unpack("<fff", raw))
                elif t == 7:
                    args.append("pix:(%d,%d)" % struct.unpack("<ii", raw))
                elif t == 8:
                    args.append("pixreg:%s" % (struct.unpack("<iiii", raw),))
                else:
                    args.append("wchar:%d" % struct.unpack("<H", raw)[0])
        tname = names.get(typ, "?%d" % typ)
        if typ == 1000:
            tname = "CRC-marker"
        types_seen[tname] = types_seen.get(tname, 0) + 1
        if tname == "MSG_LOGIC_CRC" and first_crc is None:
            first_crc = (frame, args)
        if frame <= until and objects_only:
            count = sum(1 for oid, _, _ in obj_args if oid != 0)
            for oid, index, ordinal in obj_args:
                if oid != 0:
                    print("%d %d %s %d %d %d %d" % (frame, player, tname, oid, index, ordinal, count))
        elif frame <= until:
            print("f%-5d p%-2d %-32s %s" % (frame, player, tname, " ".join(args)))
        n += 1
    if not objects_only:
        print("total entries: %d; first MSG_LOGIC_CRC: %s" % (n, first_crc))
        print("types:", sorted(types_seen.items(), key=lambda kv: -kv[1])[:25])

if __name__ == "__main__":
    main()
