#!/usr/bin/env python3
"""Mutation check of the native client's display modes and full screen (docs/headless-milestone.md, batches 43 and 43b).

Each mutant is one small change to a copy of one unit (the source tree is
never written): the mode rules and the presenter (D3D8Shim/Source/
DisplayModes.cpp), the shim's current mode and hook (Direct3D8.cpp,
Device8.cpp, WinUser.cpp), the SDL side (GLWindow.cpp), the engine's display
(W3DNativeDisplay.cpp) and the client's wiring (W3DNativeGameEngine.cpp).
For each test the mutant must fail, the test's program is relinked with the
mutated unit compiled by the tree's own command (`ninja -t commands`; in a
copy of the archive when the unit is in one) and the test runs with ctest's
own command and environment (`ctest --show-only=json-v1`), its run
directory the mutant's. Every test of a mutant runs (batch 43b: the table
names each test that killed it). A mutant is killed when any of its tests
fails (its failure pattern, a nonzero exit, a crash or a timeout); the run
fails when a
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
GLD = 'Core/Libraries/Source/RenderBackend/GL/Source/GLDevice.cpp'
MOUSE = 'Core/GameEngineDevice/Source/SDL3Device/GameClient/SDL3Mouse.cpp'

UNIT = ['native_display_modes']
WIN = ['native_display_window_offscreen', 'native_display_window_dummy']
WOFF = ['native_display_window_offscreen']
E_WIN = ['native_retail_zh_w3d_display_windowed']
E_FULL = ['native_retail_zh_w3d_display_fullscreen']
E_STRETCH = ['native_retail_zh_w3d_display_fullscreen_stretch']
E_REF = ['native_retail_zh_w3d_display_refused']
E_TRANS = ['native_retail_zh_w3d_display_transitions']
E_ZERO = ['native_retail_zh_w3d_display_stored_zero']
E_NEG = ['native_retail_zh_w3d_display_stored_negative']
E_4097 = ['native_retail_zh_w3d_display_stored_4097']
E_WIDE = ['native_retail_zh_w3d_display_stored_wide']
E_FWIDE = ['native_retail_zh_w3d_display_fullscreen_wide']

# name: (file, [(old, new, count)], tests, expected 'killed' or 'none', why)
# Batch 43b: every test of a mutant runs (the table reports each mutant's
# killers); the "(43b)" mutants revert a review fix to batch 43's behaviour
# (the fail-first evidence of the fixes).
MUTANTS = [
    # --- The mode list and a stored resolution (DisplayModes.cpp) -----------
    ('m01-density-ignored', DM, [('std::floor(double(mode.width) * double(mode.density) + 0.5)', 'std::floor(double(mode.width) + 0.5)', 1),
                                ('std::floor(double(mode.height) * double(mode.density) + 0.5)', 'std::floor(double(mode.height) + 0.5)', 1)],
     UNIT, 'killed', "a mode's density ignored (Wayland's scaled desktop listed in its units, not pixels)"),
    ('m02-bits-unfiltered', DM, [('if (m.bitsPerPixel < 24)', 'if (false)', 1)], UNIT, 'killed', 'modes of fewer than 24 bits listed'),
    ('m03-lowest-refresh', DM, [('if (r > it->second.rate)', 'if (r < it->second.rate)', 1)], UNIT, 'killed',
     'a size listed at several rates keeps the lowest'),
    ('m04-desktop-unlisted', DM, [('if (take(desktop, "the desktop\'s mode") && modePixels(desktop, dw, dh))', 'if (modePixels(desktop, dw, dh))', 1)],
     UNIT + E_WIN, 'killed', "the desktop's mode not in the list"),
    ('m05-windowed-needs-mode', DM, [('if (sides && (windowed || kind == FullscreenKind::Desktop || mode))', 'if (sides && (kind == FullscreenKind::Desktop || mode))', 1)],
     UNIT, 'killed', 'a windowed size that is no display mode replaced (the exclusive kind)'),
    ('m06-no-minimum', DM, [('withinSides(width, height, MIN_RESOLUTION, list.maxSide)', 'withinSides(width, height, 1, list.maxSide)', 1)],
     UNIT, 'killed', 'sides below 320 accepted'),
    ('m07-fallback-last', DM, [('\t\tif ((long long)m.Width * m.Height >= (long long)ENGINE_MIN_WIDTH * ENGINE_MIN_HEIGHT)\n\t\t\tbreak;', '', 1)],
     UNIT + E_ZERO, 'killed', "an unusable resolution replaced by the engine's last mode, not the first of 800 x 600 or more"),
    ('m08-any-bit-depth', DM, [('if (bits == 16 || bits == 24 || bits == 32)', 'if (true)', 1)], UNIT + E_WIN, 'killed', 'a bit depth of 7 kept'),
    ('m09-parse-trailing-comma', DM, [("if (*p == ',' && p[1])", "if (*p == ',')", 1)], UNIT, 'killed', 'a mode list ending in a comma accepted'),
    ('m10-word-prefix', DM, [('\treturn !word[i] && !text[i];', '\treturn !word[i];', 1)],
     UNIT, 'killed', "RTS_NATIVE_FULLSCREEN=exclusive2 taken for exclusive"),
    ('m11-limit-16384', DM, [('list.maxSide = std::max(MIN_RESOLUTION, std::min(maxSide, MAX_SCREEN_SIDE));', 'list.maxSide = MAX_SCREEN_SIDE;', 1)],
     UNIT + E_4097 + E_WIDE + E_FWIDE, 'killed', "(43b, finding 1) batch 43's limit: sides up to 16384 listed and accepted, the device cannot make them"),
    ('m12-wide-unscaled', DM, [('\t\tif (w > list.maxSide || h > list.maxSide)\n', '\t\tif (false)\n', 1)],
     UNIT + E_WIDE + E_FWIDE, 'killed', '(43b, finding 1) a mode beyond the device listed as it is'),
    ('m13-wide-dropped', DM, [('\t\t\tconst int big = std::max(w, h);\n', '\t\t\treturn false;\n\t\t\tconst int big = std::max(w, h);\n', 1)],
     UNIT + E_FWIDE, 'killed', '(43b, finding 1) a mode beyond the device left out: a display wider than it has no usable mode'),
    ('m14-fallback-area-only', DM, [('\tfor (const D3DDISPLAYMODE &m : engineModes(list))\n\t{\n\t\twidth = int(m.Width);',
                                     '\tfor (const D3DDISPLAYMODE &m : list.modes)\n\t{\n\t\twidth = int(m.Width);', 1)],
     UNIT, 'killed', "(43b, finding 4) the fallback over every listed mode by area alone (720 x 1280 before 800 x 600)"),
    ('m15-desktop-needs-mode', DM, [('(windowed || kind == FullscreenKind::Desktop || mode)', '(windowed || mode)', 1)],
     UNIT + E_FULL, 'killed', '(43b, finding 3) desktop full screen replaces a size that is no display mode (1000 x 700: 800 x 600)'),
    ('m16-scaled-exact', DM, [('\t\t\texact = false;\n', '', 1)], UNIT, 'killed', '(43b) a mode scaled to the limit taken for a display mode'),
    ('m17-desktop-rate-highest', DM, [('rateOf(desktop.refreshRate), D3DFMT_X8R8G8B8 };',
                                        'sizes.count(std::make_pair(dw, dh)) ? sizes.find(std::make_pair(dw, dh))->second.rate : 0u, D3DFMT_X8R8G8B8 };', 1)],
     UNIT, 'killed', "(43b, finding 7) the desktop's rate the highest listed for its size"),
    ('m18-mistype-silent', DM, [('\tif (note && !sameWord(text, "desktop"))', '\tif (false)', 1)], UNIT, 'killed',
     '(43b, finding 7) a mistyped RTS_NATIVE_FULLSCREEN not noted'),
    # --- Where the image is shown (DisplayModes.cpp) ------------------------
    ('a01-aspect-stretched', DM, [('\tif (fit == PresentFit::Aspect)\n', '\tif (false)\n', 1)], UNIT + WOFF + E_FULL, 'killed',
     "(43b, finding 3) batch 43's full screen: stretched whatever the aspects"),
    ('a02-exact-no-slack', DM, [(' && windowWidth - imageWidth <= EXACT_SLACK\n\t\t\t&& windowHeight - imageHeight <= EXACT_SLACK', '', 1)],
     UNIT, 'killed', 'a much larger window shows the image 1:1 in its corner'),
    ('a03-exact-never', DM, [('\tif (fit == PresentFit::Exact)\n\t{\n', '\tif (fit == PresentFit::Exact)\n\t{\n\t\treturn a;\n', 1)],
     UNIT, 'killed', "(43b, finding 5) batch 43's windowed image: resampled a pixel wider at a fractional density"),
    ('a04-not-centred', DM, [('\t\ta.x = (windowWidth - a.width) / 2;\n', '\t\ta.x = 0;\n', 1)], UNIT + WOFF + E_FULL, 'killed',
     'pillarbox bars on one side'),
    # --- The presenter (DisplayModes.cpp) -----------------------------------
    ('p01-refused-not-sized', DM, [('\tm_refused = true;\n\tsizeWindow(width, height, true);', '\tm_refused = true;', 1)],
     UNIT + WIN, 'killed', 'a refused full screen leaves the window at its old size'),
    ('p02-refused-unflagged', DM, [('\tm_refused = true;\n', '\tm_refused = false;\n', 1)], UNIT + WIN + E_REF, 'killed',
     "a refused full screen not reported"),
    ('p03-exclusive-untried', DM, [('if (m_backend.findMode(width, height, mode))', 'if (false && m_backend.findMode(width, height, mode))', 1)],
     UNIT, 'killed', 'exclusive full screen never asked for'),
    ('p04-never-leaves', DM, [('\t\tif (m_state != ScreenState::Windowed)\n\t\t{\n\t\t\tif (m_backend.setFullscreen(false, nullptr, why))',
                               '\t\tif (false)\n\t\t{\n\t\t\tif (m_backend.setFullscreen(false, nullptr, why))', 1)],
     UNIT + WIN + E_WIN, 'killed', 'windowed asked: the window stays full screen'),
    ('p05-refused-stays-fullscreen', DM, [('\tstd::string ignored;\n\tm_backend.setFullscreen(false, nullptr, ignored);\n', '', 1)],
     UNIT, 'killed', "a refused full screen not undone (a platform that half did it)"),
    ('p06-density-ignored', DM, [('int uw = std::max(1, int(std::floor(double(width) / d + 0.5))), uh = std::max(1, int(std::floor(double(height) / d + 0.5)));',
                                  'int uw = std::max(1, width), uh = std::max(1, height);', 1)],
     UNIT, 'killed', "the windowed size not divided by the density (batch 43's g06, equivalent on the drivers: the fake density kills it)"),
    ('p07-nearest-only', DM, [('\t\tif (pw != width || ph != height)\n\t\t{\n\t\t\tconst int uw2', '\t\tif (false)\n\t\t{\n\t\t\tconst int uw2', 1)],
     UNIT, 'killed', "(43b, finding 5) batch 43's sizing: the nearest units only (1280 at 1.75 is 1279 pixels)"),
    ('p08-outside-ignored', DM, [('\tif (fullscreen == (m_state != ScreenState::Windowed))\n\t\treturn false;', '\treturn false;', 1)],
     UNIT + WOFF + E_TRANS, 'killed', "(43b, finding 2) the window's own full-screen changes not followed (batch 43)"),
    ('p09-changes-uncounted', DM, [('\tif (state != m_state)\n\t\t++m_changes;\n', '', 1)], UNIT + E_TRANS, 'killed',
     "(43b, finding 2) state changes not counted: the engine's display not told of a compositor's key"),
    ('p10-outside-keeps-refused', DM, [('\tm_refused = false;\n\t++m_outsideChanges;', '\t++m_outsideChanges;', 1)], UNIT, 'killed',
     'full screen from outside after a refusal still says refused'),
    ('p11-client-window-pixels', DM, [('\tif (a.width == m_imageWidth && a.height == m_imageHeight)\n', '\tif (false)\n', 1)], UNIT, 'killed',
     "(43b, finding 5) the HWND's client the window's 1025 pixels for a 1024 back buffer"),
    # --- The shim (Direct3D8.cpp, Device8.cpp, WinUser.cpp) -----------------
    ('s01-current-mode-ignored', D3D, [('if (m_currentMode.Width > 0 && m_currentMode.Height > 0)', 'if (false)', 1)], UNIT, 'killed',
     "GetAdapterDisplayMode answers the list's first, not the desktop's"),
    ('s02-create-untold', D3D, [('\tnotifyPresented(rp);\n\treturn D3D_OK;', '\treturn D3D_OK;', 1)], UNIT + E_FULL, 'killed',
     'CreateDevice does not tell the hook (the window never goes full screen at the start)'),
    ('s03-hook-throw-escapes', D3D, [('\tcatch (const std::exception &)\n\t{\n\t\t// (The device is made', '\tcatch (const std::bad_alloc &)\n\t{\n\t\t// (The device is made', 1)],
     UNIT, 'killed', "a hook's exception escapes CreateDevice"),
    ('s04-reset-untold', DEV8, [('\tm_parent->notifyPresented(rp);\n', '', 1)], UNIT + WOFF + E_WIN, 'killed',
     'Reset does not tell the hook (a run-time change leaves the window as it was)'),
    ('s05-desktop-from-list', WU, [('\tif (c.currentMode.Width > 0 && c.currentMode.Height > 0)\n\t\twidth = int(c.currentMode.Width), height = int(c.currentMode.Height);\n\telse if',
                                    '\tif', 1)], UNIT + E_WIN, 'killed', "the desktop's (the monitor's) size the list's first mode"),
    ('s06-caps-unfiltered', D3D, [('\t\tif (m.Width <= c.maxTextureWidth && m.Height <= c.maxTextureHeight)\n', '\t\tif (true)\n', 1)], UNIT, 'killed',
     '(43b, finding 1) the shim lists modes its device cannot make'),
    ('s07-modes-frozen', D3D, [('\tif (!m_modesFromConfig)\n\t\treturn;\n\tConfig c;', '\treturn;\n\tConfig c;', 1)], UNIT, 'killed',
     "(43b, finding 7) a live IDirect3D8 keeps the list it was made with"),
    ('s08-focus-ignored', D3D, [('\tif (!rp.window)\n\t\trp.window = focusWindow;\n', '', 1)], UNIT + WOFF, 'killed',
     '(43b, finding 7) without a device window, the focus window is not presented into (batch 43)'),
    # --- The SDL side (GLWindow.cpp) and the GL device's present ------------
    ('g01-low-density', GLW, [('\t\tflags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;\n', '', 1)], WOFF, 'killed', 'the window made without high pixel density'),
    ('g02-follow-while-fullscreen', GLW, [('\tif (sdlFullscreen())\n\t{\n\t\tint pw = 0, ph = 0;', '\tif (false)\n\t{\n\t\tint pw = 0, ph = 0;', 1)],
     WOFF, 'killed', "SetWindowPos while full screen sizes the window's state (the HWND no longer the window's)"),
    ('g03-client-unsynced', GLW, [('\tfollowPixels();\n\tsyncPosition();', '\tsyncPosition();', 1)], WOFF + E_FULL, 'killed',
     "after a present the HWND's client size is not the window's"),
    ('g04-refusal-ignored', GLW, [('\t\tif (on && refuseEnter != 0)\n', '\t\tif (false)\n', 1)], WIN + E_REF, 'killed', "the test's refusing platform accepts"),
    ('g05-exclusive-mode-dropped', GLW, [('SDL_SetWindowFullscreenMode(window, mode ? &m_found : nullptr)', 'SDL_SetWindowFullscreenMode(window, nullptr)', 1)],
     WIN, 'none', "equivalent here: SDL's offscreen and dummy drivers list no full-screen mode, so no exclusive mode is ever found (not verified)"),
    ('g07-flag-unchecked', GLW, [('\t\tif (now != on)\n', '\t\tif (false)\n', 1)], WIN, 'none',
     "equivalent here: SDL's offscreen and dummy drivers always reach the state asked"),
    ('g08-fullscreen-events-ignored', GLW, [('\t\tm_presenter->platformState(sdlFullscreen());\n\t\tfollowPixels();\n\t\treturn true;', '\t\treturn true;', 1),
                                            ('\tm_presenter->platformState(sdlFullscreen());\n\tint cw = 0, ch = 0;', '\tint cw = 0, ch = 0;', 1)],
     WOFF + E_TRANS, 'killed', "(43b, finding 2) SDL's full-screen events not followed: a compositor's key leaves the presenter full screen"),
    ('g09-display-events-uncounted', GLW, [('\t\t++m_displayChanges;\n', '', 2)], WOFF + E_TRANS, 'killed',
     '(43b, finding 7) display events not counted: the mode list never rebuilt'),
    ('g10-area-not-given', GLW, [('\t\tif (o.window)\n\t\t{\n\t\t\tconst HWND hwnd', '\t\tif (false)\n\t\t{\n\t\t\tconst HWND hwnd', 1)], WOFF, 'killed',
     "(43b) the GL device not told where the image goes: stretched (no bars)"),
    ('r01-bars-uncleared', GLD, [('\t\t\tif (synced && !whole)\n', '\t\t\tif (false)\n', 1)], WOFF, 'killed',
     "(43b) the bars not cleared: an earlier frame shows through"),
    # --- The engine's display (W3DNativeDisplay.cpp) ------------------------
    ('d01-stored-unchecked', NDISP, [('\t\tif (w3dnative::replaceResolution(TheGlobalData->m_xResolution,', '\t\tif (false && w3dnative::replaceResolution(TheGlobalData->m_xResolution,', 1)],
     E_ZERO + E_NEG + E_4097, 'killed', 'an unusable stored resolution reaches W3DDisplay::init (the engine falls back silently)'),
    ('d02-toggle-not-reset', NDISP, [('\tif ((windowed != FALSE) == deviceWindowed)', '\tif (true)', 1)], E_WIN + E_TRANS, 'killed',
     "a change of the windowed state does not reset the device (Set_Device_Resolution keeps the state)"),
    ('d03-flag-unfollowed', NDISP, [('\tif (windowedNow == getWindowed())\n\t\treturn;', '\treturn;', 1)], E_WIN + E_REF + E_TRANS, 'killed',
     "(43b, finding 2) the engine's windowed flag never follows the window"),
    ('d04-refusals-only', NDISP, [('\tif (windowedNow == getWindowed())\n\t\treturn;', '\tif (windowedNow == getWindowed() || !windowedNow || !d.refused)\n\t\treturn;', 1)],
     E_WIN + E_TRANS, 'killed', "(43b, finding 2) batch 43's followRefusal: only a refusal sets windowed"),
    ('d05-size-unchecked', NDISP, [('\tif (w3dnative::replaceResolution((long long)(Int)xres, (long long)(Int)yres, windowed != FALSE, w, h, &why))',
                                    '\tif (false)', 1)], E_WIN, 'killed', 'setDisplayMode(0, 0) not refused'),
    ('d06-bits-unchosen', NDISP, [('ok = W3DDisplay::setDisplayMode(xres, yres, UnsignedInt(bits), windowed);', 'ok = W3DDisplay::setDisplayMode(xres, yres, bitdepth, windowed);', 1)],
     E_WIN, 'none', "equivalent: DX8Wrapper's Set_Device_Resolution ignores the bit depth (its TODO); the substitution matters for the windowed change's reset (d07)"),
    ('d07-toggle-bits-unchosen', NDISP, [('WW3D::Set_Render_Device(-1, Int(xres), Int(yres), bits, windowed ? 1 : 0, true, true, true)',
                                          'WW3D::Set_Render_Device(-1, Int(xres), Int(yres), Int(bitdepth), windowed ? 1 : 0, true, true, true)', 1)],
     E_WIN, 'killed', "(43b, finding 6) the windowed change's reset gets a depth of 7 (the device's depth then 7)"),
    ('d08-toggle-by-flag', NDISP, [('\tWW3D::Get_Device_Resolution(dw, dh, db, deviceWindowed);\n', '', 1)], E_REF + E_TRANS, 'killed',
     "(43b, finding 2) a windowed change decided by the display's flag, not the device's state (after a refusal the device stays full screen)"),
    ('d09-size-unlisted', NDISP, [('\t\tif (!windowed)\n\t\t\tw3dnative::allowFullscreenSize(int(TheGlobalData->m_xResolution), int(TheGlobalData->m_yResolution));\n', '', 1)],
     E_FULL, 'killed', "(43b, finding 3) a desktop full-screen size that is no mode not listed for the device (its creation fails: 800 x 600)"),
    ('d10-engine-list-stale', NDISP, [('\treturn w3dnative::engineModeCount();', '\treturn W3DDisplay::getDisplayModeCount();', 1),
                                      ('\tint w = 0, h = 0, bits = 0;\n\tif (!w3dnative::engineMode(int(modeIndex), w, h, bits))',
                                       '\tW3DDisplay::getDisplayModeDescription(modeIndex, xres, yres, bitDepth);\n\treturn;\n\tint w = 0, h = 0, bits = 0;\n\tif (!w3dnative::engineMode(int(modeIndex), w, h, bits))', 1)],
     E_TRANS, 'killed', "(43b, finding 7) the engine's list DX8Wrapper's from init (not rebuilt for a display change)"),
    # --- The client's wiring (W3DNativeGameEngine.cpp) and the mouse --------
    ('e01-desktop-only', NENG, [('\tstd::vector<D3DDISPLAYMODE> modes = g_modeList.modes;\n', '\tstd::vector<D3DDISPLAYMODE> modes = { g_modeList.desktop };\n', 1)],
     E_FULL, 'killed', "the shim lists the desktop's mode only (batch 38's list: full screen 1280 x 1024 refused)"),
    ('e02-window-unfollowed', NENG, [('\t\tg_window->present(params);\n', '', 1)], E_WIN + E_FULL, 'killed',
     'the window does not follow the device (no full screen, no windowed size)'),
    ('e03-current-unset', NENG, [('\td3d8shim::setDisplayModes(modes, g_modeList.desktop);', '\td3d8shim::setDisplayModes(modes, D3DDISPLAYMODE{});', 1)], E_WIN, 'killed',
     "the desktop is the list's first mode (800 x 600) for the engine's Win32 calls"),
    ('e04-limit-unasked', NENG, [('\t\t\tg_maxSide = int(std::min<DWORD>(std::min(caps.MaxTextureWidth, caps.MaxTextureHeight), DWORD(d3d8shim::MAX_SCREEN_SIDE)));\n', '', 1)],
     E_4097, 'none', "equivalent here: llvmpipe's largest texture is 16384, so the GL device's limit is the default 4096 either way"),
    ('e05-display-unrebuilt', NENG, [('\tif (g_window->displayChanges() != g_seenDisplayChanges)\n', '\tif (false)\n', 1)], E_TRANS, 'killed',
     '(43b, finding 7) a display event does not rebuild the mode list'),
    ('e06-listener-untold', NENG, [('\t\tif (g_displayListener)\n\t\t\tg_displayListener();\n', '', 1)], E_TRANS, 'killed',
     "(43b, finding 2) the engine's display not told of the window's own change (a compositor's key)"),
    ('e07-mouse-stretched', NENG, [('\t\tif (g_window->presentArea(desc.width, desc.height, pw, ph, area) && !(', '\t\tif (false && g_window->presentArea(desc.width, desc.height, pw, ph, area) && !(', 1)],
     E_FULL, 'killed', '(43b) the mouse mapped by stretching while the image keeps its aspect'),
    ('u01-area-offset-ignored', MOUSE, [('\t\tconst Real px = x * (density > 0.0f ? density : 1.0f) - Real(m_areaX), py = y * (density > 0.0f ? density : 1.0f) - Real(m_areaY);',
                                         '\t\tconst Real px = x * (density > 0.0f ? density : 1.0f), py = y * (density > 0.0f ? density : 1.0f);', 1)],
     E_FULL, 'killed', "(43b) the mouse's mapping ignores the bars' offset"),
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
    """Every test of the mutant (batch 43b: not only up to the first that
    fails): ('killed', killers) when any fails, ('survived', '') when none."""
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
    killers = []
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
        if verdict.startswith('error'):
            return verdict, first
        if verdict == 'killed':
            killers.append(first)
    if killers:
        return 'killed', '; '.join(killers)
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
    print('| Mutant | Unit | Expected | Result | Killed by (each test that failed: its first failure) |')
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
