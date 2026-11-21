"""w3d_env_pinned.py: every environment variable the W3D engine's tests can
read is pinned by each test that runs the W3D engine (batch 39c, the review
of 39b: RTS_W3D_ANY_DRIVER was not, and an exported one gave the tests the
environment's video driver).

    w3d_env_pinned.py SOURCE_DIR BUILD_DIR CTEST

The names: every getenv / SDL_getenv / envString / envNumber of a literal
name in the sources the W3D engine is built from (Tests/Native/Headless, the
device layer but the client's main, the renderer, the engine,
Dependencies/Utility), less the ones listed below with the reason they stay the environment's. The tests: every
test of BUILD_DIR (ctest --show-only=json-v1) whose command runs a W3D
engine (native_w3d_engine, native_w3d_engine_generals); each must name every
remaining variable in ENVIRONMENT_MODIFICATION (set or unset).
"""
import json
import os
import re
import subprocess
import sys

# Read, deliberately not pinned.
ALLOWED = {
    'HOME': 'the driver points it into the run directory',
    'XDG_DATA_HOME': 'the driver points it into the run directory',
    'XDG_RUNTIME_DIR': 'the driver points it into the run directory',
    'TMPDIR': 'the driver points it into the run directory',
    'PATH': 'finds bwrap, as CMake and the retail scripts do',
    'USER': 'a name for the engine\'s user data only',
    'RTS_RETAIL_ZH_DIR': 'names the read-only install',
    'RTS_RETAIL_GENERALS_DIR': 'names the read-only install',
    'RTS_HEADLESS_ISOLATION': 'retail.sh\'s own switch (it sets require; off is the documented opt-out)',
    'RTS_HEADLESS_RUN_DIR': 'set by the driver for its child',
    'RTS_HEADLESS_CWD': 'set by the driver for its child',
    'SDL_VIDEO_DRIVER': 'set by createWindow (offscreen) unless RTS_W3D_ANY_DRIVER',
    '__EGL_VENDOR_LIBRARY_FILENAMES': 'set by createWindow (Mesa) unless RTS_W3D_ANY_DRIVER',
}
# Sources the W3D engine is not built from: the native client's own main.
EXCLUDED = {'Core/GameEngineDevice/Source/W3DNativeDevice/W3DNativeMain.cpp'}
ROOTS = ['Tests/Native/Headless', 'Core/GameEngineDevice', 'Core/Libraries/Source/RenderBackend', 'Core/Libraries/Source/WWVegas',
         'Core/GameEngine', 'Generals/Code/GameEngine', 'GeneralsMD/Code/GameEngine', 'Generals/Code/GameEngineDevice',
         'GeneralsMD/Code/GameEngineDevice', 'Dependencies/Utility']
READ = re.compile(r'\b(?:std::)?(?:getenv|secure_getenv|SDL_getenv|envString|envNumber)\(\s*"([A-Za-z_][A-Za-z_0-9]*)"')
ENGINE = re.compile(r'/native_w3d_engine(?:_generals)?$')

if len(sys.argv) != 4:
    print('usage: w3d_env_pinned.py SOURCE_DIR BUILD_DIR CTEST')
    sys.exit(2)
source, build, ctest = sys.argv[1:]
names = {}
for root in ROOTS:
    for d, _, files in os.walk(os.path.join(source, root)):
        for f in files:
            if not f.endswith(('.cpp', '.h', '.c', '.inl')):
                continue
            path = os.path.join(d, f)
            if os.path.relpath(path, source) in EXCLUDED:
                continue
            with open(path, encoding='utf-8', errors='replace') as fh:
                for m in READ.finditer(fh.read()):
                    names.setdefault(m.group(1), os.path.relpath(path, source))
wanted = sorted(n for n in names if n not in ALLOWED)
print('w3d_env_pinned.py: %d name(s) read, %d to pin: %s' % (len(names), len(wanted), ' '.join(wanted)))
for n in sorted(set(ALLOWED) & set(names)):
    print('w3d_env_pinned.py: not pinned: %s (%s)' % (n, ALLOWED[n]))
for required in ('RTS_W3D_ANY_DRIVER', 'RTS_W3D_MATCH'):
    if required not in wanted:
        print('w3d_env_pinned.py: FAIL %s not found in the sources (the search is broken)' % required)
        sys.exit(1)
out = subprocess.run([ctest, '--show-only=json-v1'], cwd=build, capture_output=True, text=True, check=True).stdout
tests = json.loads(out)['tests']
failures = 0
checked = 0
for t in tests:
    if not any(ENGINE.search(a) for a in t.get('command', [])):
        continue
    checked += 1
    mods = set()
    for p in t.get('properties', []):
        if p['name'] == 'ENVIRONMENT_MODIFICATION':
            for v in p['value']:
                mods.add(v.split('=', 1)[0])
    missing = [n for n in wanted if n not in mods]
    if missing:
        failures += 1
        print('w3d_env_pinned.py: FAIL %s does not pin %s' % (t['name'], ' '.join(missing)))
print('w3d_env_pinned.py: %d test(s) run a W3D engine' % checked)
if checked == 0:
    print('w3d_env_pinned.py: FAIL no test runs a W3D engine')
    sys.exit(1)
if failures:
    sys.exit(1)
print('w3d_env_pinned.py: PASS')
