#!/usr/bin/env python3
"""Re-derives ChinaTankBattleMaster's launch bone from the retail data.

    retail_battlemaster_bone.py [ZH_INSTALL]

Finds NVBtMstr.w3d in the install's BIG archives (only reads them), evaluates
its hierarchy's base pose in double precision (each pivot's rotation and
translation applied to its parent's, as HTreeClass::Base_Update does) and
checks MUZZLE01 against the offset the headless W3DModelDraw gives
(docs/headless-milestone.md, batch 14): (24.685175, -0.000000, 9.035413).
Exits 77 (skipped) without the install, 1 on a difference or a missing file.
The install: the argument, else $RTS_RETAIL_ZH_DIR, else Steam's default.
"""
import glob
import os
import struct
import sys

EXPECTED = (24.685175, -0.000000, 9.035413)
MODEL = "art\\w3d\\nvbtmstr.w3d"
BONE = "muzzle01"


def install_dir():
    if len(sys.argv) > 1:
        return sys.argv[1]
    if os.environ.get("RTS_RETAIL_ZH_DIR"):
        return os.environ["RTS_RETAIL_ZH_DIR"]
    return os.path.join(os.path.expanduser("~"), ".local/share/Steam/steamapps/common",
                        "Command & Conquer Generals - Zero Hour")


def read_from_big(root, wanted):
    """The file from the first archive (sorted by path) that has it."""
    for big in sorted(glob.glob(os.path.join(root, "**", "*.big"), recursive=True)):
        with open(big, "rb") as f:
            head = f.read(16)
            if head[:4] not in (b"BIGF", b"BIG4"):
                continue
            count = struct.unpack(">I", head[8:12])[0]
            for _ in range(count):
                offset, size = struct.unpack(">II", f.read(8))
                name = b""
                while (c := f.read(1)) != b"\0":
                    name += c
                if name.decode("latin-1").lower() == wanted:
                    f.seek(offset)
                    return big, f.read(size)
    return None, None


def chunks(data):
    pos = 0
    while pos + 8 <= len(data):
        cid, length = struct.unpack("<II", data[pos:pos + 8])
        length &= 0x7FFFFFFF
        yield cid, data[pos + 8:pos + 8 + length]
        pos += 8 + length


def quat_matrix(x, y, z, w):
    return [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
            [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
            [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]


def bone_position(data, bone):
    for cid, body in chunks(data):
        if cid != 0x100:  # W3D_CHUNK_HIERARCHY
            continue
        pivots = []
        for sid, sub in chunks(body):
            if sid != 0x102:  # W3D_CHUNK_PIVOTS: name[16], parent, translation, euler, rotation
                continue
            for i in range(len(sub) // 60):
                p = sub[i * 60:(i + 1) * 60]
                name = p[:16].split(b"\0")[0].decode("latin-1").lower()
                parent, = struct.unpack("<i", p[16:20])
                t = struct.unpack("<3f", p[20:32])
                q = struct.unpack("<4f", p[44:60])
                pivots.append((name, parent, t, q))
        world = []
        for name, parent, t, q in pivots:
            r = quat_matrix(*q)
            if parent < 0:
                world.append((r, list(t)))
                continue
            pr, pt = world[parent]
            rw = [[sum(pr[i][k] * r[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
            tw = [pt[i] + sum(pr[i][k] * t[k] for k in range(3)) for i in range(3)]
            world.append((rw, tw))
        for (name, _, _, _), (_, t) in zip(pivots, world):
            if name == bone:
                return t
    return None


root = install_dir()
if not os.path.isdir(root):
    print(f"retail_battlemaster_bone.py: no install at '{root}'; skipped")
    sys.exit(77)
big, data = read_from_big(root, MODEL)
if data is None:
    print(f"retail_battlemaster_bone.py: FAIL: {MODEL} is in none of the BIG archives under '{root}'")
    sys.exit(1)
pos = bone_position(data, BONE)
if pos is None:
    print(f"retail_battlemaster_bone.py: FAIL: no {BONE} pivot in {MODEL} ({os.path.basename(big)})")
    sys.exit(1)
text = "(%.6f, %.6f, %.6f)" % tuple(pos)
ok = all(abs(a - b) < 5e-6 for a, b in zip(pos, EXPECTED))
print(f"retail_battlemaster_bone.py: {BONE} of {MODEL} ({os.path.basename(big)}): {text}, expected "
      "(%.6f, %.6f, %.6f): %s" % (EXPECTED + ("PASS" if ok else "FAIL",)))
sys.exit(0 if ok else 1)
