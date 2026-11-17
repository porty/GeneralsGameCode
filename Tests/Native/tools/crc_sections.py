"""Compares two CRC word dumps (Common/CRCWordDump.h) section by section:
each object block (by ID and template), the random seed, the partition
manager, the player list and the AI, printing which differ and at which word
offsets (docs/headless-milestone.md, batch 23). Typical uses: the same replay's
frame 0 against frame 100 (what changed in between), or two builds' dumps of
the same frame (where they first differ).

    python3 -I crc_sections.py A_PREFIX B_PREFIX

A_PREFIX/B_PREFIX name the dumps without ".words"/".ctx", e.g. dir/366648.f100.
"""
import struct
import sys


def load(prefix):
    raw = open(prefix + ".words", "rb").read()
    words = struct.unpack("<%dI" % (len(raw) // 4), raw)
    marks = []
    for line in open(prefix + ".ctx"):
        index, rest = line.rstrip("\n").split(" ", 1)
        if rest.startswith(("object ", "MARKER:", "seed ", "end crc")):
            marks.append((int(index), rest))
    sections = {}
    order = []
    for (start, label), (end, _) in zip(marks, marks[1:]):
        key = " ".join(label.split()[:3]) if label.startswith("object ") else label.split()[0]
        while key in sections:
            key += "'"
        sections[key] = words[start:end]
        order.append(key)
    return sections, order


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    a, order_a = load(sys.argv[1])
    b, order_b = load(sys.argv[2])
    same = 0
    for key in order_b:
        if key not in a:
            print("only in B: %s (%d words)" % (key, len(b[key])))
        elif a[key] != b[key]:
            offsets = [i for i in range(min(len(a[key]), len(b[key]))) if a[key][i] != b[key][i]]
            print("differs: %s (%d/%d words, %d differ): offsets %s%s" % (
                key, len(a[key]), len(b[key]), len(offsets), offsets[:16], " ..." if len(offsets) > 16 else ""))
        else:
            same += 1
    for key in order_a:
        if key not in b:
            print("only in A: %s (%d words)" % (key, len(a[key])))
    print("%d section(s) identical" % same)
    return 0


if __name__ == "__main__":
    sys.exit(main())
