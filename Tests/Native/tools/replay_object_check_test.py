"""replay_object_check.py on a synthetic replay and engine log: an attack on
another player's object (a target) passes, and so does a single-object
selection (or deselection) of another player's object (SelectionXlat.cpp
selects one enemy, neutral or allied object); a selection naming an object
that does not exist, or a selection of several objects one of which the
commanding player does not own, fails.

    python3 -I replay_object_check_test.py MessageStream.h SCRATCH
"""
import importlib.util
import os
import struct
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
header, scratch = sys.argv[1:3]
spec = importlib.util.spec_from_file_location("replay_list", os.path.join(here, "replay_list.py"))
replay_list = importlib.util.module_from_spec(spec)
spec.loader.exec_module(replay_list)
ids = {name: value for value, name in replay_list.enum_names(header).items()}

ARG_INT, ARG_BOOL, ARG_OBJ = 0, 2, 3


def utf16z(s):
    return s.encode("utf-16-le") + b"\0\0"


def replay(commands):
    """A .rep with an empty header and COMMANDS: (frame, player, message, [(type, value)])."""
    b = b"GENREP" + struct.pack("<iiIBB", 0, 0, 200, 0, 0) + b"\0" * 8 + utf16z("test") + b"\0" * 16
    b += utf16z("v") + utf16z("t") + struct.pack("<III", 0, 0, 0) + b"\0" + b"\0" + struct.pack("<iiii", 0, 0, 0, 0)
    for frame, player, msg, args in commands:
        groups = []
        for t, _ in args:
            if groups and groups[-1][0] == t:
                groups[-1][1] += 1
            else:
                groups.append([t, 1])
        b += struct.pack("<IiiB", frame, ids[msg], player, len(groups))
        for t, n in groups:
            b += struct.pack("<BB", t, n)
        for t, v in args:
            b += struct.pack("<B", v) if t == ARG_BOOL else struct.pack("<i", v)
    return b


LOG = """object: 218 ChinaCommandCenter owner 3 pos 1450.00 450.00
object: 221 Slth_GLAInfantryWorker owner 4 pos 621.12 2313.73
object: 300 AmericaCommandCenter owner 2 pos 100.00 200.00
"""

CASES = [
    # (name, commands, expected exit status)
    ("selection and an attack on player 2's object", [
        (5, 3, "MSG_CREATE_SELECTED_GROUP", [(ARG_BOOL, 1), (ARG_OBJ, 218)]),
        (10, 3, "MSG_DO_ATTACK_OBJECT", [(ARG_OBJ, 300)]),
        (12, 3, "MSG_DO_SPECIAL_POWER_AT_OBJECT", [(ARG_INT, 7), (ARG_OBJ, 300), (ARG_INT, 0), (ARG_OBJ, 218)]),
        (14, 3, "MSG_ENTER", [(ARG_OBJ, 0), (ARG_OBJ, 221)]),
    ], 0),
    ("a selection of an object that does not exist", [
        (10, 3, "MSG_CREATE_SELECTED_GROUP", [(ARG_BOOL, 1), (ARG_OBJ, 999)]),
    ], 1),
    ("a single-object selection and deselection of another player's object", [
        (10, 3, "MSG_CREATE_SELECTED_GROUP", [(ARG_BOOL, 1), (ARG_OBJ, 300)]),
        (11, 3, "MSG_CREATE_SELECTED_GROUP_NO_SOUND", [(ARG_BOOL, 1), (ARG_OBJ, 221)]),
        (12, 3, "MSG_REMOVE_FROM_SELECTED_GROUP", [(ARG_OBJ, 300)]),
    ], 0),
    ("a selection of several objects, one another player's", [
        (10, 3, "MSG_CREATE_SELECTED_GROUP", [(ARG_BOOL, 1), (ARG_OBJ, 218), (ARG_OBJ, 300)]),
    ], 1),
    ("a deselection of several objects, one another player's", [
        (10, 3, "MSG_REMOVE_FROM_SELECTED_GROUP", [(ARG_OBJ, 300), (ARG_OBJ, 218)]),
    ], 1),
    ("a single-object selection of an object that does not exist", [
        (10, 3, "MSG_REMOVE_FROM_SELECTED_GROUP", [(ARG_OBJ, 999)]),
    ], 1),
    ("a special power whose source is another player's object", [
        (12, 3, "MSG_DO_SPECIAL_POWER_AT_OBJECT", [(ARG_INT, 7), (ARG_OBJ, 218), (ARG_INT, 0), (ARG_OBJ, 300)]),
    ], 1),
    ("an attack on an object that does not exist", [
        (10, 3, "MSG_DO_ATTACK_OBJECT", [(ARG_OBJ, 999)]),
    ], 1),
]

os.makedirs(scratch, exist_ok=True)
work = tempfile.mkdtemp(prefix="replay_object_check_test.", dir=scratch)
log = os.path.join(work, "engine.log")
with open(log, "w") as f:
    f.write(LOG)
failures = 0
for i, (name, commands, expected) in enumerate(CASES):
    rep = os.path.join(work, "case%d.rep" % i)
    with open(rep, "wb") as f:
        f.write(replay(commands))
    r = subprocess.run([sys.executable, "-I", os.path.join(here, "replay_object_check.py"), header, rep, log],
                       capture_output=True, text=True)
    ok = r.returncode == expected
    failures += 0 if ok else 1
    print("replay_object_check_test: %s: %s (exit %d, expected %d)" % ("ok" if ok else "FAIL", name, r.returncode, expected))
    if not ok:
        print(r.stdout + r.stderr)
print("replay_object_check_test: %s" % ("PASS" if failures == 0 else "FAIL: %d case(s)" % failures))
sys.exit(1 if failures else 0)
