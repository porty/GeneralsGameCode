"""Count the unresolved symbols of a native_engine_link_diagnostic link.

usage: link_diagnostic_count.py LOG [--list FILE]
  ninja -k 0 native_engine_link_diagnostic > LOG 2>&1   (build/linux-amd64-check)
Prints the unique unresolved symbols. Since batch 11 the diagnostic links every
z_gameengine object without the headless device layer, so every unresolved
symbol is one the device layer or WinMain supplies; the per-probe counts below
(batches 8-10, when it linked the GameEngine.cpp/GameLogic.cpp probe objects)
are 0. They were counted two ways:
- "batch 8 method": a reference counts only when its own line names a probe
  object, which misses every reference ld reports with a source line (the
  counts docs/headless-milestone.md gives for batches 8 and 9);
- "by function": a reference belongs to the object of the preceding
  "in function" line (the count to use from batch 9 on).
--list writes the symbols (FILE), the direct ones (FILE.direct) and the direct
ones by function (FILE.byfunction) for diffing two runs."""
import re
import sys

log = open(sys.argv[1], errors='replace').read().splitlines()
allsyms, direct, byfunction = set(), set(), set()
current = None


def is_probe(name):
    return 'native_probe_GameEngine' in name or 'native_probe_GameLogic' in name


for line in log:
    m = re.match(r'.*?([^\s:]+\.o(?:bj)?)(?:\)|):? in function', line)
    if m:
        current = m.group(1)
    m = re.search(r"undefined reference to [`'](.*)'", line)
    if m:
        sym = m.group(1)
        allsyms.add(sym)
        head = line.split(':(')[0] if ':(' in line else ''
        src = head if ':(' in line else (current or '')
        if is_probe(src) or 'GameEngine.cpp.o' in src or 'GameLogic.cpp.o' in src:
            direct.add(sym)
        if is_probe(head if re.search(r'\.o(bj)?\b', head) else (current or '')):
            byfunction.add(sym)
print('unique unresolved', len(allsyms))
print('direct GameEngine/GameLogic imports (batch 8 method)', len(direct))
print('direct GameEngine/GameLogic imports (by function)', len(byfunction))
if len(sys.argv) > 3 and sys.argv[2] == '--list':
    open(sys.argv[3], 'w').write('\n'.join(sorted(allsyms)) + '\n')
    open(sys.argv[3] + '.direct', 'w').write('\n'.join(sorted(direct)) + '\n')
    open(sys.argv[3] + '.byfunction', 'w').write('\n'.join(sorted(byfunction)) + '\n')
