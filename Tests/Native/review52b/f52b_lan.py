"""Review wrapper of Tests/Native/lan_test.py (batch 52b review): every datagram a lan_wire.Wire heard is written to
$F52_PACKETS (JSON: source, target, port, hex of the unsealed payload) when the run ends, and the review's own
scenarios (f52b_scn.py) are added. Run as lan_test.py is."""
import atexit, json, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))
sys.path.insert(0, HERE)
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

import f52b_scn
f52b_scn.add(L)

if __name__ == '__main__':
    sys.exit(L.main())
