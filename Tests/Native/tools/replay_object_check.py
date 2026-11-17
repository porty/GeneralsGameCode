"""The frame-0 oracle of batch 20: the object IDs a replay's commands name
before its first CRC check, against the objects a native playback has.

    python3 -I replay_object_check.py MessageStream.h FILE.rep ENGINE_LOG [UNTIL_FRAME]

ENGINE_LOG: the output of native_headless_engine --replay FILE.rep
--dump-objects-at F (F before the first command that names an object, e.g.
0: the objects after logic frame F). For each nonzero object-ID argument up
to UNTIL_FRAME (default 110, before the first checked CRC) it prints the
native object of that ID and flags one that does not exist, or, for an
argument that names an object the commanding player controls (a selection of
more than one object, a special power's source, a rally point's building, an
exiting unit), one that player does not own. Targets (attack, enter, guard,
dock, repair, heal, combat drop, a special power's target or the object in its
way, ...) may be anyone's: GameLogicDispatch.cpp reads them as targets. So
may the one object of a single-object selection (MSG_CREATE_SELECTED_GROUP,
_NO_SOUND, MSG_REMOVE_FROM_SELECTED_GROUP): SelectionXlat.cpp selects a
single enemy, neutral or allied object (selectEnemies, selectCivilians,
selectFriends: one object appended), and GameLogic::onCreateSelectedGroup /
onRemoveFromSelectedGroup check no owner. A selection of several objects is
made of the player's own (SelectionXlat.cpp's selectMine) and must be his. A command or argument
whose role is not in ROLES is reported as unknown and fails the check (add it
from GameLogicDispatch.cpp). What it can show: whether the starting objects
got the same IDs (object count and creation order at map load, as far as
they end), not whether two objects of one template swapped IDs, nor their
positions or health; and from native state only (an object created later
than F does not appear).
"""
import os
import subprocess
import sys

CONTROLLED = "controlled"
TARGET = "target"
SINGLE = "selected alone"   # the only object of a selection: may be anyone's


def selection(index, ordinal, count):
    """A selection message's object: the player's own when it selects several."""
    return CONTROLLED if count > 1 else SINGLE


# The role of each object-ID argument, by command (GameLogicDispatch.cpp's
# handlers): a dict from the argument's index among all the command's
# arguments to its role, or a function (index, ordinal among the object-ID
# arguments, number of nonzero object-ID arguments) -> role. Selection
# messages: every object argument is selected.
ROLES = {
    "MSG_CREATE_SELECTED_GROUP": selection,                                     # arg 0 a bool, then the objects
    "MSG_CREATE_SELECTED_GROUP_NO_SOUND": selection,
    "MSG_REMOVE_FROM_SELECTED_GROUP": selection,
    "MSG_SET_RALLY_POINT": {0: CONTROLLED},                                     # the player's building
    "MSG_EXIT": {0: CONTROLLED},                                                # the unit leaving its container
    "MSG_DO_SPECIAL_POWER": {2: CONTROLLED},                                    # the source
    "MSG_DO_SPECIAL_POWER_OVERRIDE_DESTINATION": {2: CONTROLLED},               # the source
    "MSG_DO_SPECIAL_POWER_AT_OBJECT": {1: TARGET, 3: CONTROLLED},               # target, source
    # power, location, [angle], object in the way, options, source: by ordinal
    "MSG_DO_SPECIAL_POWER_AT_LOCATION": lambda index, ordinal, count: TARGET if ordinal == 0 else CONTROLLED,
    "MSG_DO_WEAPON_AT_OBJECT": {1: TARGET},
    "MSG_COMBATDROP_AT_OBJECT": {0: TARGET},
    "MSG_DO_ATTACK_OBJECT": {0: TARGET},
    "MSG_DO_FORCE_ATTACK_OBJECT": {0: TARGET},
    "MSG_DO_GUARD_OBJECT": {0: TARGET},
    "MSG_ENTER": {1: TARGET},                                                   # arg 0 is INVALID_ID (the selection)
    "MSG_GET_REPAIRED": {0: TARGET},
    "MSG_DOCK": {0: TARGET},
    "MSG_GET_HEALED": {0: TARGET},
    "MSG_DO_REPAIR": {0: TARGET},
    "MSG_RESUME_CONSTRUCTION": {0: TARGET},
    "MSG_DO_SURRENDER": {0: TARGET},
    "MSG_PICK_UP_PRISONER": {0: TARGET},
    "MSG_DEBUG_HURT_OBJECT": {0: TARGET},
    "MSG_DEBUG_KILL_OBJECT": {0: TARGET},
}


def role_of(msg, index, ordinal, count):
    r = ROLES.get(msg)
    if r is None:
        return None
    return r(index, ordinal, count) if callable(r) else r.get(index)


def main():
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
    count = 0
    for line in refs:
        if not line.strip():
            continue
        count += 1
        frame, player, msg, oid, index, ordinal, nobj = line.split()
        role = role_of(msg, int(index), int(ordinal), int(nobj))
        o = objects.get(int(oid))
        if role is None:
            ok, why = False, "argument %s: role unknown (add %s to ROLES)" % (index, msg)
        elif o is None:
            ok, why = False, "argument %s (%s): no such object natively" % (index, role)
        elif role == CONTROLLED and o[1] != int(player):
            ok, why = False, "argument %s (%s): %s owner %d at (%s, %s), not the commanding player's" % (
                (index, role) + o)
        else:
            ok, why = True, "argument %s (%s): %s owner %d at (%s, %s)" % ((index, role) + o)
        bad += 0 if ok else 1
        print("%s frame %s player %s %s object %s: %s" % ("ok  " if ok else "FAIL", frame, player, msg, oid, why))
    print("%d reference(s), %d not matching" % (count, bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
