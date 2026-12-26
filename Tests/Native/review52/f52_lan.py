"""Review wrapper of Tests/Native/lan_test.py (batch 52 review): every datagram a lan_wire.Wire heard is written to
$F52_PACKETS (JSON: source, target, port, hex of the unsealed payload) when the run ends, and the review's own
scenarios are added. Run as lan_test.py is."""
import atexit, json, os, sys
TESTS = '/home/shorty/.t3/worktrees/GeneralsGameCode/t3-81dcb0e9-5da98558cf23f6dc/Tests/Native'
sys.path.insert(0, TESTS)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lan_wire
import lan_test as L

wires = []
_init = lan_wire.Wire.__init__
def init(self, *a, **k):
    _init(self, *a, **k)
    wires.append(self)
lan_wire.Wire.__init__ = init

def dump():
    path = os.environ.get('F52_PACKETS')
    if not path or not wires:
        return
    out = []
    for w in wires:
        with w.lock:
            heard = list(w.heard)
        for s, t, sp, dp, data in heard:
            u = lan_wire.unseal(data)
            out.append((s, t, dp, u.hex() if u is not None else None))
    with open(path, 'w') as f:
        json.dump(out, f)
atexit.register(dump)

try:
    import f52_scn
    f52_scn.add(L)
except ImportError:
    pass

if __name__ == '__main__':
    sys.exit(L.main())
