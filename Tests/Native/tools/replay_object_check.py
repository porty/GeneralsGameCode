"""The frame-0 oracle of batch 20: the object IDs a replay's commands name
before its first CRC check, against the objects a native playback has.

    python3 -I replay_object_check.py MessageStream.h FILE.rep ENGINE_LOG [UNTIL_FRAME]

ENGINE_LOG: the output of native_headless_engine --replay FILE.rep
--dump-objects-at F (F before the first command that names an object, e.g.
1). For each object-ID argument up to UNTIL_FRAME (default 110, before the
first checked CRC) it prints the native object of that ID and flags one that
does not exist or is not owned by the commanding player. What it can show:
whether the starting objects got the same IDs (object count and creation
order at map load, as far as they end), not whether two objects of one
template swapped IDs, nor their positions or health; and from native state
only (an object created later than F does not appear).
"""
import os
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
header, rep, log = sys.argv[1:4]
until = sys.argv[4] if len(sys.argv) > 4 else "110"
refs = subprocess.run([sys.executable, "-I", os.path.join(here, "replay_list.py"), header, rep, until, "--objects"],
                      check=True, capture_output=True, text=True).stdout.split("\n")
objects = {}
for line in open(log, encoding="latin-1"):
    if line.startswith("object: "):
        f = line.split()
        objects[int(f[1])] = (f[2], int(f[4]), f[6], f[7])
bad = 0
for line in refs:
    if not line.strip():
        continue
    frame, player, msg, oid = line.split()
    o = objects.get(int(oid))
    ok = o is not None and o[1] == int(player)
    bad += 0 if ok else 1
    print("%s frame %s player %s %s object %s: %s" % ("ok  " if ok else "FAIL", frame, player, msg, oid,
          "%s owner %d at (%s, %s)" % o if o else "no such object natively"))
print("%d reference(s), %d not matching" % (sum(1 for l in refs if l.strip()), bad))
sys.exit(1 if bad else 0)
