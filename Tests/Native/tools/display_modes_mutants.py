#!/usr/bin/env python3
"""Mutation check of the native client's display modes and full screen (docs/headless-milestone.md, batch 43).

Each mutant is one small change to a copy of one unit (the source tree is
never written): the mode rules and the presenter (D3D8Shim/Source/
DisplayModes.cpp), the shim's current mode and hook (Direct3D8.cpp,
Device8.cpp, WinUser.cpp), the SDL side (GLWindow.cpp), the engine's display
(W3DNativeDisplay.cpp) and the client's wiring (W3DNativeGameEngine.cpp).
For each test the mutant must fail, the test's program is relinked with the
mutated unit compiled by the tree's own command (`ninja -t commands`; in a
copy of the archive when the unit is in one) and the test runs with ctest's
own command and environment (`ctest --show-only=json-v1`), its run
directory the mutant's. A mutant is killed when any of its tests fails (its
failure pattern, a nonzero exit, a crash or a timeout); the run fails when a
mutant expected to be killed survives, when one marked 'none' (equivalent
here: the table says why) is killed, or when an unmutated copy fails.

    python3 -I Tests/Native/tools/display_modes_mutants.py --tree build/TREE [--out DIR] [-j N]
        [--only NAME[,NAME...]] [--no-engine] [--list] [--check]

--tree: a configured native tree with the GL backend, the SDL3 devices and
the foundation tests (its test programs are built first). --no-engine
leaves out the mutants that need the W3D engine's retail tests (minutes
each, the retail installs). --check only verifies the patterns (no build).
HOME, TMPDIR and XDG_RUNTIME_DIR are the caller's: scratch directories.
"""

import argparse
import concurrent.futures
import importlib.util
import os
import re
import shlex
import shutil
import subprocess
import sys

_here = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location('ww3d2_native_mutants', os.path.join(_here, 'ww3d2_native_mutants.py'))
wnm = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(wnm)

REPO = wnm.REPO
SHIM = 'Core/Libraries/Source/RenderBackend/D3D8Shim/Source/'
DEV = 'Core/GameEngineDevice/Source/W3DNativeDevice/'
DM, D3D, DEV8, WU, GLW = SHIM + 'DisplayModes.cpp', SHIM + 'Direct3D8.cpp', SHIM + 'Device8.cpp', SHIM + 'WinUser.cpp', SHIM + 'GLWindow.cpp'
NDISP, NENG = DEV + 'W3DNativeDisplay.cpp', DEV + 'W3DNativeGameEngine.cpp'

UNIT = ['native_display_modes']
WIN = ['native_display_window_offscreen', 'native_display_window_dummy']
WOFF = ['native_display_window_offscreen']
E_WIN = ['native_retail_zh_w3d_display_windowed']
E_FULL = ['native_retail_zh_w3d_display_fullscreen']
E_REF = ['native_retail_zh_w3d_display_refused']
E_ZERO = ['native_retail_zh_w3d_display_stored_zero']
E_NEG = ['native_retail_zh_w3d_display_stored_negative']

# name: (file, [(old, new, count)], tests, expected 'killed' or 'none', why)
MUTANTS = [
    # --- The mode list and a stored resolution (DisplayModes.cpp) -----------
    ('m01-density-ignored', DM, [('std::floor(double(mode.width) * double(mode.density) + 0.5)', 'std::floor(double(mode.width) + 0.5)', 1),
                                ('std::floor(double(mode.height) * double(mode.density) + 0.5)', 'std::floor(double(mode.height) + 0.5)', 1)],
     UNIT, 'killed', "a mode's density ignored (Wayland's scaled desktop listed in its units, not pixels)"),
    ('m02-bits-unfiltered', DM, [('if (m.bitsPerPixel < 24)', 'if (false)', 1)], UNIT, 'killed', 'modes of fewer than 24 bits listed'),
    ('m03-lowest-refresh', DM, [('else if (r > it->second)', 'else if (r < it->second)', 1)], UNIT, 'killed',
     'a size listed at several rates keeps the lowest'),
    ('m04-desktop-unlisted', DM, [('if (take(desktop, "the desktop\'s mode") && modePixels(desktop, dw, dh))', 'if (modePixels(desktop, dw, dh))', 1)],
     UNIT + E_WIN, 'killed', "the desktop's mode not in the list"),
    ('m05-windowed-needs-mode', DM, [('if (sides && (windowed || listed(list, width, height)))', 'if (sides && listed(list, width, height))', 1)],
     UNIT, 'killed', 'a windowed size that is no display mode replaced'),
    ('m06-no-minimum', DM, [('withinSides(width, height, MIN_RESOLUTION, MAX_RESOLUTION)', 'withinSides(width, height, 1, MAX_RESOLUTION)', 1)],
     UNIT, 'killed', 'sides below 320 accepted'),
    ('m07-fallback-desktop', DM, [('if ((long long)m.Width * m.Height >= (long long)ENGINE_MIN_WIDTH * ENGINE_MIN_HEIGHT)', 'if (false)', 1)],
     UNIT + E_ZERO, 'killed', "an unusable resolution replaced by the desktop's, not the first mode of 800 x 600 or more"),
    ('m08-any-bit-depth', DM, [('if (bits == 16 || bits == 24 || bits == 32)', 'if (true)', 1)], UNIT + E_WIN, 'killed', 'a bit depth of 7 kept'),
    ('m09-parse-trailing-comma', DM, [("if (*p == ',' && p[1])", "if (*p == ',')", 1)], UNIT, 'killed', 'a mode list ending in a comma accepted'),
    ('m10-exclusive-prefix', DM, [('return !kExclusive[i] && !text[i] ? FullscreenKind::Exclusive', 'return !kExclusive[i] ? FullscreenKind::Exclusive', 1)],
     UNIT, 'killed', "RTS_NATIVE_FULLSCREEN=exclusive2 taken for exclusive"),
    # --- The presenter (DisplayModes.cpp) -----------------------------------
    ('p01-refused-not-sized', DM, [('\tm_refused = true;\n\tm_backend.setClientPixels(width, height, true);', '\tm_refused = true;', 1)],
     UNIT + WIN, 'killed', 'a refused full screen leaves the window at its old size'),
    ('p02-refused-unflagged', DM, [('\tm_refused = true;\n', '\tm_refused = false;\n', 1)], UNIT + WIN + E_REF, 'killed',
     "a refused full screen not reported (the engine's display not told)"),
    ('p03-exclusive-untried', DM, [('if (m_backend.findMode(width, height, mode))', 'if (false && m_backend.findMode(width, height, mode))', 1)],
     UNIT, 'killed', 'exclusive full screen never asked for'),
    ('p04-never-leaves', DM, [('\t\tif (m_state != ScreenState::Windowed)\n\t\t{\n\t\t\tif (m_backend.setFullscreen(false, nullptr, why))',
                               '\t\tif (false)\n\t\t{\n\t\t\tif (m_backend.setFullscreen(false, nullptr, why))', 1)],
     UNIT + WIN + E_WIN, 'killed', 'windowed asked: the window stays full screen'),
    ('p05-refused-stays-fullscreen', DM, [('\tstd::string ignored;\n\tm_backend.setFullscreen(false, nullptr, ignored);\n', '', 1)],
     UNIT, 'killed', "a refused full screen not undone (a platform that half did it)"),
    # --- The shim (Direct3D8.cpp, Device8.cpp, WinUser.cpp) -----------------
    ('s01-current-mode-ignored', D3D, [('if (m_config.currentMode.Width > 0 && m_config.currentMode.Height > 0)', 'if (false)', 1)], UNIT, 'killed',
     "GetAdapterDisplayMode answers the list's first, not the desktop's"),
    ('s02-create-untold', D3D, [('\tnotifyPresented(rp);\n\treturn D3D_OK;', '\treturn D3D_OK;', 1)], UNIT + E_FULL, 'killed',
     'CreateDevice does not tell the hook (the window never goes full screen at the start)'),
    ('s03-hook-throw-escapes', D3D, [('\tcatch (const std::exception &)\n\t{\n\t\t// (The device is made', '\tcatch (const std::bad_alloc &)\n\t{\n\t\t// (The device is made', 1)],
     UNIT, 'killed', "a hook's exception escapes CreateDevice"),
    ('s04-reset-untold', DEV8, [('\tm_parent->notifyPresented(rp);\n', '', 1)], UNIT + WOFF + E_WIN, 'killed',
     'Reset does not tell the hook (a run-time change leaves the window as it was)'),
    ('s05-desktop-from-list', WU, [('\tif (c.currentMode.Width > 0 && c.currentMode.Height > 0)\n\t\twidth = int(c.currentMode.Width), height = int(c.currentMode.Height);\n\telse if',
                                    '\tif', 1)], UNIT + E_WIN, 'killed', "the desktop's (the monitor's) size the list's first mode"),
    # --- The SDL side (GLWindow.cpp) ----------------------------------------
    ('g01-low-density', GLW, [('\t\tflags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;\n', '', 1)], WOFF, 'killed', 'the window made without high pixel density'),
    ('g02-follow-while-fullscreen', GLW, [('\tif (sdlFullscreen())\n\t{\n\t\tint pw = 0, ph = 0;', '\tif (false)\n\t{\n\t\tint pw = 0, ph = 0;', 1)],
     WOFF, 'killed', "SetWindowPos while full screen sizes the window's state (the HWND no longer the window's)"),
    ('g03-client-unsynced', GLW, [('\tif (pw > 0 && ph > 0 && windowState(m_hwnd, s) && (s.width != pw || s.height != ph))\n\t{\n\t\tsetClientSize(m_hwnd, pw, ph);\n\t\t++m_hwndResizes;\n\t}\n\tsyncPosition();',
                                   '\tsyncPosition();', 1)], WOFF + E_FULL, 'killed', "after a present the HWND's client size is not the window's"),
    ('g04-refusal-ignored', GLW, [('\t\tif (on && refuse)\n', '\t\tif (false)\n', 1)], WIN + E_REF, 'killed', "the test's refusing platform accepts"),
    ('g05-exclusive-mode-dropped', GLW, [('SDL_SetWindowFullscreenMode(window, mode ? &m_found : nullptr)', 'SDL_SetWindowFullscreenMode(window, nullptr)', 1)],
     WIN, 'none', "equivalent here: SDL's offscreen and dummy drivers list no full-screen mode, so no exclusive mode is ever found (not verified)"),
    ('g06-windowed-density-ignored', GLW, [('const int sw = density > 0.0f ? int(float(width) / density + 0.5f) : width;', 'const int sw = width;', 2)],
     WIN, 'none', 'equivalent here: the drivers report a density of 1 (a scaled display is not tested)'),
    ('g07-flag-unchecked', GLW, [('\t\tif (now != on)\n', '\t\tif (false)\n', 1)], WIN, 'none',
     "equivalent here: SDL's offscreen and dummy drivers always reach the state asked"),
    # --- The engine's display (W3DNativeDisplay.cpp) ------------------------
    ('d01-stored-unchecked', NDISP, [('\t\tif (w3dnative::replaceResolution(TheGlobalData->m_xResolution,', '\t\tif (false && w3dnative::replaceResolution(TheGlobalData->m_xResolution,', 1)],
     E_ZERO + E_NEG, 'killed', 'an unusable stored resolution reaches W3DDisplay::init (0 x 0: the engine falls back silently; -5 x -5)'),
    ('d02-toggle-not-reset', NDISP, [('\tif ((windowed != FALSE) == (getWindowed() != FALSE))', '\tif (true)', 1)], E_WIN, 'killed',
     "a change of the windowed state does not reset the device (Set_Device_Resolution keeps the state)"),
    ('d03-toggle-flag-kept', NDISP, [('\t\t\tsetWindowed(windowed);\n', '', 1)], E_WIN, 'killed',
     "after a windowed change the engine's display keeps the old state (the capture rules follow it)"),
    ('d04-refusal-untold', NDISP, [('\tif (d.haveWindow && d.refused && !getWindowed())', '\tif (false)', 1)], E_REF, 'killed',
     "a refused full screen not told to the engine's display (capture as full screen in a window)"),
    ('d05-size-unchecked', NDISP, [('\tif (w3dnative::replaceResolution((long long)(Int)xres, (long long)(Int)yres, windowed != FALSE, w, h, &why))',
                                    '\tif (false)', 1)], E_WIN, 'killed', 'setDisplayMode(0, 0) not refused'),
    ('d06-bits-unchosen', NDISP, [('ok = W3DDisplay::setDisplayMode(xres, yres, UnsignedInt(bits), windowed);', 'ok = W3DDisplay::setDisplayMode(xres, yres, bitdepth, windowed);', 1)],
     E_WIN, 'none', "equivalent: DX8Wrapper's Set_Device_Resolution ignores the bit depth (its TODO); the substitution is for the windowed change's reset only"),
    # --- The client's wiring (W3DNativeGameEngine.cpp) ----------------------
    ('e01-desktop-only', NENG, [('\tconfig.modes = g_modeList.modes;\n', '\tconfig.modes = { g_modeList.desktop };\n', 1)], E_WIN, 'killed',
     "the shim lists the desktop's mode only (batch 38's list)"),
    ('e02-window-unfollowed', NENG, [('\t\tg_window->present(params);\n', '', 1)], E_WIN + E_FULL, 'killed',
     'the window does not follow the device (no full screen, no windowed size)'),
    ('e03-current-unset', NENG, [('\tconfig.currentMode = g_modeList.desktop;\n', '', 1)], E_WIN, 'killed',
     "the desktop is the list's first mode (800 x 600) for the engine's Win32 calls"),
]


def tests_of(m):
    return m[3]


def needs_engine(m):
    return any(t.startswith('native_retail_') for t in m[3])


def target_of(tree, test):
    """The ninja target (a path below TREE) of the program TEST runs, and the ctest run."""
    cmd, env, fail, cwd, skip = wnm.ctest_run(tree, test)
    for a in cmd:
        if a.startswith(tree + os.sep) and os.path.isfile(a) and os.access(a, os.X_OK) and not a.endswith('.sh'):
            return os.path.relpath(a, tree), (cmd, env, fail, cwd, skip)
    sys.exit('%s: no program of the tree in its command' % test)


def build_program(tree, target, unit_text, base, d):
    """TARGET relinked with BASE compiled from UNIT_TEXT; its path, or None and the log."""
    compiles, link_cmd = wnm.commands(tree, target)
    if base not in compiles:
        return None, 'no compile command for %s in %s' % (base, target)
    src = os.path.join(d, base)
    with open(src, 'w') as f:
        f.write(unit_text)
    args = shlex.split(compiles[base])
    oi = args.index('-o') + 1
    tree_obj = args[oi]
    obj = os.path.join(d, base + '.o')
    args[oi] = obj
    original = None
    for i, a in enumerate(args):
        if not a.startswith('-') and a.endswith('/' + base):
            original = a
            args[i] = src
    if original:
        # (The unit's own directory first for its quoted includes.)
        args = args[:1] + ['-iquote', os.path.dirname(os.path.join(tree, original))] + args[1:]
    if wnm.run(args, os.path.join(d, 'compile.log'), 900, cwd=tree) != 0:
        return None, 'compile.log'
    exe = os.path.join(d, os.path.basename(target))
    words = shlex.split(link_cmd)
    tree_exe = words[words.index('-o') + 1]
    link = link_cmd.replace(' -o ' + tree_exe, ' -o ' + shlex.quote(exe))
    if (' ' + tree_obj + ' ') in link:
        link = link.replace(' ' + tree_obj + ' ', ' ' + shlex.quote(obj) + ' ')
    else:
        member = os.path.basename(tree_obj)
        for a in words:
            path = a.split(',')[-1] if a.startswith('-Wl,') else a
            if path.endswith('.a') and os.path.exists(os.path.join(tree, path)):
                members = subprocess.run(['ar', 't', os.path.join(tree, path)], capture_output=True, text=True).stdout.split()
                if member in members:
                    copy = os.path.join(d, os.path.basename(path))
                    shutil.copy(os.path.join(tree, path), copy)
                    if os.path.join(d, member) != obj:
                        shutil.copy(obj, os.path.join(d, member))
                    subprocess.run(['ar', 'r', copy, os.path.join(d, member)], check=True, capture_output=True)
                    link = link.replace(' ' + path + ' ', ' ' + shlex.quote(copy) + ' ')
                    break
        else:
            return None, 'no archive holds %s' % member
    if wnm.run(['sh', '-c', link], os.path.join(d, 'link.log'), 900, cwd=tree) != 0:
        return None, 'link.log'
    return exe, ''


def run_test(tree, test, run_info, exe, target, d):
    cmd, env, fail, cwd, skip = run_info
    tree_exe = os.path.join(tree, target)
    runs = os.path.join(tree, 'Tests', 'Native', 'retail_')
    cmd = [exe if a == tree_exe else (os.path.join(d, 'run-' + test) if a.startswith(runs) else a) for a in cmd]
    log = os.path.join(d, 'run-%s.log' % test)
    rc = wnm.run(cmd, log, 2400, cwd=cwd, env=env)
    with open(log, errors='replace') as f:
        body = f.read()
    if rc == skip:
        return 'error: %s skipped (exit %s)' % (test, rc), ''
    m = fail.search(body)
    if rc != 0 or m:
        first = body[m.start():].split('\n', 1)[0][:150] if m else ('exit %s' % rc)
        return 'killed', '%s: %s' % (test, first)
    return 'survived', ''


def mutate(name, unit, edits, tests, tree, out, runs):
    d = os.path.join(out, name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    with open(os.path.join(REPO, unit)) as f:
        text = f.read()
    for old, new, count in edits:
        n = text.count(old)
        if n != count:
            return 'error: %r occurs %d times, not %d' % (old[:60], n, count), ''
        text = text.replace(old, new)
    base = os.path.basename(unit)
    built = {}
    for test in tests:
        target, run_info = runs[test]
        if target not in built:
            sub = os.path.join(d, os.path.basename(target) + '.build')
            os.makedirs(sub, exist_ok=True)
            built[target] = build_program(tree, target, text, base, sub)
        exe, why = built[target]
        if not exe:
            return 'build failed: ' + why, ''
        verdict, first = run_test(tree, test, run_info, exe, target, d)
        if verdict != 'survived':
            return verdict, first
    return 'survived', ''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tree', required=False, default='')
    ap.add_argument('--out', default=os.path.join(REPO, 'build', 'display-modes-mutants'))
    ap.add_argument('-j', type=int, default=3)
    ap.add_argument('--only', default='')
    ap.add_argument('--no-engine', action='store_true')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    names = [m[0] for m in MUTANTS]
    dup = sorted({n for n in names if names.count(n) > 1})
    if a.check:
        bad = 0
        for name, unit, edits, _, _, _ in MUTANTS:
            with open(os.path.join(REPO, unit)) as f:
                text = f.read()
            for old, _, count in edits:
                n = text.count(old)
                if n != count:
                    print('%s: %s: the pattern occurs %d times, not %d' % (name, unit, n, count))
                    bad += 1
        if dup:
            print('duplicate names: ' + ' '.join(dup))
        print('display_modes_mutants: %d mutants, %d pattern(s) wrong' % (len(MUTANTS), bad + len(dup)))
        return 1 if bad or dup else 0
    if a.list:
        for name, unit, _, tests, expect, why in MUTANTS:
            print('%-30s %-24s %-7s %s [%s]' % (name, os.path.basename(unit), expect, why, ', '.join(tests)))
        return 0
    if not a.tree:
        sys.exit('--tree is needed')
    tree = os.path.abspath(a.tree)
    only = set(x for x in a.only.split(',') if x)
    chosen = [m for m in MUTANTS if (not only or m[0] in only) and not (a.no_engine and needs_engine(m))]
    tests = sorted({t for m in chosen for t in m[3]})
    runs = {t: target_of(tree, t) for t in tests}
    subprocess.run(['ninja', '-C', tree, '-j%d' % max(1, a.j * 2)] + sorted({runs[t][0] for t in tests}), check=True, capture_output=True)
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    # The unmutated copies first: each unit with every test its mutants name.
    units = {}
    for m in chosen:
        units.setdefault(m[1], set()).update(m[3])
    jobs = [('unmutated-' + os.path.basename(u).split('.')[0], u, [], sorted(t), 'pass', 'the copy as it is') for u, t in sorted(units.items())]
    jobs += chosen
    with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        results = list(pool.map(lambda m: (m, mutate(m[0], m[1], m[2], m[3], tree, out, runs)), jobs))
    bad = 0
    print('| Mutant | Unit | Expected | Result | First failure |')
    print('| --- | --- | --- | --- | --- |')
    for (name, unit, _, _, expect, why), (verdict, first) in results:
        ok = (expect == 'pass' and verdict == 'survived') or (expect == 'killed' and verdict == 'killed') or (expect == 'none' and verdict == 'survived')
        bad += not ok
        shown = 'passes' if expect == 'pass' and verdict == 'survived' else verdict
        print('| %s | %s | %s | %s%s | %s |' % (name, os.path.basename(unit), expect, shown, '' if ok else ' **UNEXPECTED**', first.replace('|', '/')))
    print('%d mutant(s), %d unexpected' % (len(chosen), bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
