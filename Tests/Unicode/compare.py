"""Compare captures, retaining the legacy signed-Byte DeepCRC discrepancy."""
import pathlib
import sys
reference, current = [pathlib.Path(p).read_text().splitlines() for p in sys.argv[1:]]
assert len(reference) == len(current) == 32
for i, (old, new) in enumerate(zip(reference, current)):
    if i in (25, 29):
        assert old == ('fe' if i == 25 else 'ff')
        assert new == current[i - 1]
    else:
        assert old == new, (i, old, new)
