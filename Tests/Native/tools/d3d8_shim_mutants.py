#!/usr/bin/env python3
"""Mutation check of the D3D8 shim's tests (docs/headless-milestone.md, batches 34 and 34b).

Each mutant is one small change to a copy of Core/Libraries/Source/RenderBackend/
D3D8Shim (the source tree is never written). What the table covers, and what it
does not: it is a fixed list, not a generated sample, so passing says that
these mutants are killed, not that the tests kill every change. It holds
(1) the kinds of mutant the batch 33 review found surviving ('review'),
(2) each batch 34 fix reverted alone ('batch 34 ...'), (3) Fable 5.2's 70
independent mutants of batch 34 (the review's mymut.py and mymut2.py, once in /var/tmp/rv34f/mm;
'fable34': deleted checks, swapped conditions, dropped state resets and
references), with their patterns brought up to the current source,
(4) each batch 34b fix reverted alone ('batch 34b ...'), and (5) the batch 35
Win32 additions (window, GDI, bitmap font, AVIFile: 'batch 35 ...' and
'batch 35b ...'), and (6) batch 41's TrueType text (TrueTypeFont.cpp and
WinGdi.cpp's TrueType paths: 'batch 41', killed by the 'ttf' mode, the
program of d3d8_shim_truetype.cpp over the Liberation fonts), and (7) batch
41b's checks of damaged fonts, the rasterizer's tiles and the failures of
stb_truetype's allocations ('batch 41b'; the 'ttf' and 'inject' modes, the
latter over the Liberation fonts too), and (8) batch 41c's composite budget,
table directory checks and columns ('batch 41c'; the 'ttf' mode). Not covered:
generated operator mutants (every comparison, every constant), the backend
(render_backend_mutants.py), D3DX's filters' arithmetic beyond the
hand-worked values. The render backend is built once, unmutated; for every
mutant the shim's units and native_d3d8_shim_test (d3d8_shim.cpp,
d3d8_shim_inject.cpp, alloc_inject.cpp) are built in a scratch directory and
the test runs in its four modes (--unit, --composite, --wrapper, --inject),
and native_d3d8_shim_win32's program (d3d8_shim_win32.cpp, batch 35: the
'win32' mode) and native_d3d8_shim_truetype's (d3d8_shim_truetype.cpp,
batch 41: the 'ttf' mode; it needs stb_truetype.h, from a build tree's
_deps/stb-src or --stb, and the Liberation fonts, --fonts or the usual
directories) run too; a mutant is killed when a mode fails (a FAIL line, a
sanitizer report, a nonzero exit, a crash or a timeout).
The table names the modes expected to kill each one; the run fails when a
mutant survives, when an expected mode does not kill it, or when the unmutated
copy does not pass. Mutants marked 'none' are equivalent (no test can tell
them apart: the table says why) and are expected to survive.

    python3 -I Tests/Native/tools/d3d8_shim_mutants.py [--config asan|clang|o2] [--out DIR] [-j N]
        [--only NAME[,NAME...]] [--list] [--check] [--test FILE] [--stb DIR] [--fonts DIR]

--check only verifies that every mutant's pattern occurs as often as the
table says in the current source (no build).

--config and the scratch rules are render_backend_mutants.py's (whose build
and run helpers this reuses): asan (GCC ASan+UBSan -O1, the default), clang,
or o2 (mutants marked asan are then not applicable). --out defaults to
build/d3d8-shim-mutants-CONFIG under the repository. HOME and TMPDIR are the
caller's: set them to scratch directories before running.
"""

import argparse
import concurrent.futures
import glob
import importlib.util
import os
import shutil
import subprocess
import sys
import time

_here = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location('render_backend_mutants', os.path.join(_here, 'render_backend_mutants.py'))
rbm = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(rbm)

REPO = rbm.REPO
SHIM = os.path.join(rbm.LIB, 'D3D8Shim')
TEST = os.path.join(rbm.TESTS, 'd3d8_shim.cpp')
TEST_EXTRA = [os.path.join(rbm.TESTS, 'd3d8_shim_inject.cpp'), os.path.join(rbm.TESTS, 'alloc_inject.cpp')]
GOLDEN = rbm.GOLDEN
UNITS = ['Direct3D8', 'Device8', 'Resources8', 'Formats', 'D3DX8', 'D3DXAssemble', 'Win32', 'WinUser', 'WinGdi', 'BitmapFont', 'TrueTypeFont',
         'Vfw']
WIN32_TEST = os.path.join(rbm.TESTS, 'd3d8_shim_win32.cpp')
TTF_TEST = os.path.join(rbm.TESTS, 'd3d8_shim_truetype.cpp')
FONT_DIRS = ['/usr/share/fonts/liberation', '/usr/share/fonts/liberation2', '/usr/share/fonts/truetype/liberation2',
             '/usr/share/fonts/truetype/liberation', '/usr/share/fonts/liberation-sans', '/usr/share/fonts/TTF']
BUDGET = '12884901888ull'	# RTS_D3D8_SHIM_DEFAULT_BUDGET (Tests/Native/render_backend.cmake)

DV = 'Source/Device8.cpp'
RS = 'Source/Resources8.cpp'
DX = 'Source/D3DX8.cpp'
AS = 'Source/D3DXAssemble.cpp'
D3 = 'Source/Direct3D8.cpp'
FM = 'Source/Formats.cpp'
WB = 'Include/D3D8Shim/WinBase.h'
SH = 'Include/D3D8Shim/Shim.h'
BG = 'Include/D3D8Shim/Budget.h'
OB = 'Source/Objects.h'
WU = 'Source/WinUser.cpp'
WG = 'Source/WinGdi.cpp'
BF = 'Source/BitmapFont.cpp'
TT = 'Source/TrueTypeFont.cpp'
VF = 'Source/Vfw.cpp'
W32 = 'Source/Win32.cpp'

U, C, R, I, W, T = 'unit', 'composite', 'wrapper', 'inject', 'win32', 'ttf'
MODES = (U, C, R, I, W, T)

# name: (origin, [(file, old, new, count)], killers, needs, why)
#   as render_backend_mutants.py: count is how often OLD occurs (all are
#   replaced); killers the modes expected to fail; needs 'asan' when only a
#   sanitizer sees it, 'none' for an equivalent mutant expected to survive.
MUTANTS = [
    # --- The batch 33 review's surviving kinds (Fable) ------------------------------
    ('r01-reset-keeps-lights', 'review', [(DV, '\tstd::memset(m_lightSet, 0, sizeof(m_lightSet));\n', '', 1)], {U}, '',
     'Reset keeps the lights set'),
    ('r02-reset-keeps-material', 'review', [(DV, '\tstd::memset(&m_material, 0, sizeof(m_material));\n', '', 1)], {U}, '',
     'Reset keeps the material'),
    ('r03-reset-keeps-clip-planes', 'review', [(DV, '\tstd::memset(m_clipPlanes, 0, sizeof(m_clipPlanes));\n', '', 1)], {U}, '',
     'Reset keeps the clip planes'),
    ('r04-reset-keeps-vs-constants', 'review', [(DV, '\tstd::memset(m_vsConstants, 0, sizeof(m_vsConstants));\n', '', 1)], {U}, '',
     'Reset keeps the vertex shader constants'),
    ('r05-reset-keeps-ps-constants', 'review', [(DV, '\tstd::memset(m_psConstants, 0, sizeof(m_psConstants));\n', '', 1)], {U}, '',
     'Reset keeps the pixel shader constants'),
    ('r06-reset-keeps-scene', 'review', [(DV, '\tm_notReset = false;\n\tm_inScene = false;\n', '\tm_notReset = false;\n', 1)], {U}, '',
     'Reset leaves a scene open'),
    ('r07-clip-plane-not-forwarded', 'review', [(DV, '\tm_backend->setClipPlane(index, plane);\n', '', 1)], {U}, '',
     'SetClipPlane not forwarded'),
    ('r08-gamma-not-forwarded', 'review', [(DV, '\tm_backend->setGammaRamp(r);\n', '', 1)], {U}, '',
     'SetGammaRamp not forwarded'),
    ('r09-copyrects-origin', 'review', [(DV, 'POINT{ r.left, r.top }', 'POINT{ 0, 0 }', 1)], {U}, '',
     'CopyRects without destination points copies to (0, 0)'),
    ('r10-copyrects-same-surface', 'review', [(DV, 'surfaceOf(destination);\n\tif (!src || !dst || src == dst)\n',
        'surfaceOf(destination);\n\tif (!src || !dst)\n', 1)], {U}, '',
     'CopyRects of a surface onto itself allowed'),
    ('r11-d3dx-no-mip-clamp', 'review', [(DX, 'std::min(*levels, full)', '*levels', 1)], {U}, '',
     'D3DX\'s mip count not clamped to the chain'),
    ('r12-a4r4g4b4-alpha', 'review', [(DX, 'put16(p, (quantize(a, 4) << 12)', 'put16(p, (15u << 12)', 1)], {U}, '',
     'the A4R4G4B4 encoder drops alpha'),
    ('r13-dxt5-endpoints', 'review', [(DX, '\t\tout[0] = uint8_t(a0);\n\t\tout[1] = uint8_t(a1);\n',
        '\t\tout[0] = uint8_t(a1);\n\t\tout[1] = uint8_t(a0);\n', 1)], {U}, '', 'DXT5 alpha endpoints swapped'),
    ('r14-tga-no-flip', 'review', [(DX, 'raw[size_t(topDown ? y : h - 1 - y) * w * px]', 'raw[size_t(y) * w * px]', 1)], {U}, '',
     'a bottom-up .tga not flipped'),
    ('r15-dds-level-offset', 'review', [(DX, '\t\toffset += size_t(n);\n', '', 1)], {U}, '',
     'every .dds level read from the first level\'s offset'),
    ('r16-asm-sat', 'review', [(AS, '\t\t\t\tdstMod |= D3DSPDM_SATURATE;\n', '', 1)], {U}, '', '_sat not encoded'),
    ('r17-asm-bx2', 'review', [(AS, 'mod = negate ? D3DSPSM_SIGNNEG : D3DSPSM_SIGN;', 'mod = negate ? D3DSPSM_NEG : D3DSPSM_NONE;', 1)],
     {U}, '', '_bx2 not encoded'),
    ('r18-asm-complement', 'review', [(AS, '\t\t\tmod = D3DSPSM_COMP;\n', '', 1)], {U}, '', '1- not encoded'),
    ('r19-caps-zbias', 'review', [(D3, '(c.zBias ? D3DPRASTERCAPS_ZBIAS : 0)', 'D3DPRASTERCAPS_ZBIAS', 1)], {U}, '',
     'D3DPRASTERCAPS_ZBIAS whatever rb::Caps says'),
    ('r20-caps-fog', 'review', [(D3, '(c.fogTable ? D3DPRASTERCAPS_FOGTABLE : 0)', '0', 1)], {U}, '',
     'D3DPRASTERCAPS_FOGTABLE never'),
    ('r21-caps-stencil', 'review', [(D3, 'out.StencilCaps = 0xff;', 'out.StencilCaps = 0x7f;', 1)], {U}, '',
     'a stencil operation missing from StencilCaps'),
    ('r22-adapter-vendor', 'review', [(D3, 'identifier->VendorId = id.vendorId;', 'identifier->VendorId = 0;', 1)], {U}, '',
     'the adapter\'s vendor id not passed'),
    ('r23-adapter-device', 'review', [(D3, 'identifier->DeviceId = id.deviceId;', 'identifier->DeviceId = id.vendorId;', 1)], {U}, '',
     'the adapter\'s device id not passed'),
    ('r24-clear-stencil-no-bits', 'review', [(DV, '\tif ((flags & D3DCLEAR_STENCIL) && !hasStencil(m_depthStencil->storage().format()))\n'
        '\t\treturn D3DERR_INVALIDCALL;\n', '', 1)], {U}, '', 'Clear of stencil on a depth surface without stencil'),
    ('r25-present-rects-discard', 'review', [(DV, '\tif ((sourceRect || destRect || dirtyRegion) && m_params.SwapEffect != D3DSWAPEFFECT_COPY\n'
        '\t\t&& m_params.SwapEffect != D3DSWAPEFFECT_COPY_VSYNC)\n\t\treturn D3DERR_INVALIDCALL;\n', '', 1)], {U}, '',
     'Present\'s rectangles accepted under DISCARD'),
    ('r26-muldiv-truncates', 'review', [(WB, '(p + d / 2) / d : -((-p + d / 2) / d)', 'p / d : p / d', 1)], {U}, '',
     'MulDiv truncates'),
    ('r27-lstrcpyn-overruns', 'review', [(WB, 'for (; i < maxLength - 1 && src[i]; ++i)', 'for (; i < maxLength && src[i]; ++i)', 1)],
     {U}, '', 'lstrcpyn copies n characters'),
    ('r28-lightenable-no-default', 'review', [(DV, '\t\tconst D3DLIGHT8 l = defaultLight();\n\t\tSetLight(index, &l);\n', '', 1)],
     {U}, '', 'LightEnable of an unset light sets no default light'),
    ('r29-up-keeps-stream', 'review', [(DV, '\t\tm_stream = nullptr;\n\t\tvb->unbind();\n\t}\n\treturn D3D_OK;', '\t}\n\treturn D3D_OK;', 1)],
     {U}, '', 'DrawPrimitiveUP leaves stream 0 bound'),
    ('r30-texture-not-held', 'review', [(DV, '\tif (t)\n\t\tt->bind();\n', '', 1)], {U}, '',
     'SetTexture keeps no binding reference (a bound texture released by the application is destroyed while bound)'),
    ('r31-viewport-unchecked', 'review', [(DV, '\tif (uint64_t(viewport->X) + viewport->Width > e.right || uint64_t(viewport->Y) + viewport->Height > e.bottom)\n'
        '\t\treturn D3DERR_INVALIDCALL;\n', '', 1)], {U}, '', 'a viewport outside the render target accepted'),
    # --- Batch 34's fixes reverted one at a time -----------------------------------
    ('b34-a1-first-word', 'batch 34 A1', [(RS, '\t\te.object = static_cast<IUnknown *>(const_cast<void *>(data));\n',
        '\t\tstd::memcpy(&e.object, data, sizeof(IUnknown *));\n', 1)], {U}, '', 'D3DSPD_IUNKNOWN data read as IUnknown **'),
    ('b34-a1-release-first', 'batch 34 A1', [(RS, '\t\te.object->AddRef();\n\t}\n', '\t\tif (IUnknown *o = take(guid))\n\t\t\to->Release();\n\t\te.object->AddRef();\n\t}\n', 1)],
     {U}, '', 'the old object released before the new one is referenced'),
    ('b34-f2-binds-counted', 'batch 34 F2', [(RS, '\t\t\tm_device->defaultPoolResourceCreated();\n\t}\n\treturn external;\n',
        '\t\t\tm_device->defaultPoolResourceCreated();\n\t}\n\treturn external + m_binds;\n', 1)], {U}, '',
     'AddRef counts the bindings'),
    ('b34-f2-destroyed-while-bound', 'batch 34 F2', [(RS, '\tif (external == 0 && m_binds == 0 && !m_implicit)\n',
        '\tif (external == 0 && !m_implicit)\n', 1)], {U}, '', 'a bound resource destroyed by the application\'s last Release'),
    ('b34-a3-foreign-texture', 'batch 34 A3', [(DV, '\treturn t && t->device() == this ? t : nullptr;\n', '\treturn t;\n', 1)], {U}, '',
     'another device\'s texture accepted'),
    ('b34-a3-foreign-buffer', 'batch 34 A3', [(DV, 'VertexBuffer8 *b = static_cast<VertexBuffer8 *>(buffer);\n\treturn b && b->device() == this ? b : nullptr;',
        'VertexBuffer8 *b = static_cast<VertexBuffer8 *>(buffer);\n\treturn b;', 1)], {U}, '', 'another device\'s vertex buffer accepted'),
    ('b34-a3-foreign-surface', 'batch 34 A3', [(DV, 'Surface8 *s = static_cast<Surface8 *>(surface);\n\treturn s && s->device() == this ? s : nullptr;',
        'Surface8 *s = static_cast<Surface8 *>(surface);\n\treturn s;', 1)], {U}, '', 'another device\'s surface accepted'),
    ('b34-a2-implicit-not-checked', 'batch 34 A2', [(DV, '\tif (implicitSurfacesHeld() || m_defaultPoolResources > 0)\n',
        '\tif (m_defaultPoolResources > 0)\n', 1)], {U}, '', 'Reset while the application holds the back buffer'),
    ('b34-a2-invalidcall', 'batch 34 A2', [(DV, '\t\tm_notReset = true;\n\t\treturn D3DERR_DEVICELOST;\n', '\t\tm_notReset = true;\n\t\treturn D3DERR_INVALIDCALL;\n', 1)],
     {U, R}, '', 'Reset with live default-pool resources answers D3DERR_INVALIDCALL'),
    ('b34-f1-stream1-refused', 'batch 34 F1', [(DV, '\t\treturn D3D_OK;\t\t\t\t\t// nothing bound there: nothing to tell the backend',
        '\t\treturn D3DERR_INVALIDCALL;', 1)],
     {U, R}, '', 'a null buffer on stream 1 refused'),
    ('b34-f1-stride-cleared', 'batch 34 F1', [(DV, '\tif (vb)\n\t\tm_strides[streamNumber] = stride;\n', '\tm_strides[streamNumber] = stride;\n', 1)],
     {U}, '', 'unbinding takes the stride GetStreamSource reports'),
    ('b34-a4-levelbytes-32bit', 'batch 34 A4', [(FM, 'units = (uint64_t(width) + 3) / 4, rows = (uint64_t(height) + 3) / 4;',
        'units = (width + 3) / 4, rows = (height + 3) / 4;', 1)], {U}, '', 'DXT block rounding in 32 bits'),
    ('b34-a4-levelbytes-wraps', 'batch 34 A4', [(FM, '\treturn a != 0 && b > UINT64_MAX / a ? UINT64_MAX : a * b;\n', '\treturn a * b;\n', 1)],
     {U}, '', 'level sizes wrap'),
    ('b34-a4-tga-claim-unchecked', 'batch 34 A4', [(DX, '\tif ((type == 2 || type == 3) ? pixels * px > available : pixels > available / (1 + px) * 128)\n'
        '\t\treturn false;\n', '', 1)], {U}, '', 'a .tga\'s claim allocated before it is checked'),
    ('b34-a4-no-caps-extent', 'batch 34 A4', [(DX, ' || img.width > max.width\n\t\t|| img.height > max.height)', ')', 1)], {U}, '',
     'a .dds larger than the caps decoded'),
    ('b34-a4-exception-escapes', 'batch 34 A4', [(OB, '\tcatch (const std::bad_alloc &)\n\t{\n\t\treturn E_OUTOFMEMORY;\n\t}\n',
        '\tcatch (const std::bad_alloc &)\n\t{\n\t\tthrow;\n\t}\n', 1)], {U}, '', 'std::bad_alloc leaves D3DX'),
    ('b34-a4-locked-on-failure', 'batch 34 A4', [(DX, '\tw = desc.Width, h = desc.Height;\n\tout.resize(size_t(w) * h);\n\tD3DLOCKED_RECT lr;\n'
        '\tif (FAILED(s->LockRect(&lr, nullptr, D3DLOCK_READONLY)))\n\t\treturn D3DERR_INVALIDCALL;\n',
        '\tw = desc.Width, h = desc.Height;\n\tD3DLOCKED_RECT lr;\n\tif (FAILED(s->LockRect(&lr, nullptr, D3DLOCK_READONLY)))\n'
        '\t\treturn D3DERR_INVALIDCALL;\n\tout.resize(size_t(w) * h);\n', 1)], {U}, '', 'a failed allocation leaves the level locked'),
    ('b34-a4-no-length-error', 'batch 34 A4', [(OB, '\tcatch (const std::length_error &)\n\t{\n\t\treturn E_OUTOFMEMORY;\n\t}\n', '', 1)], set(), 'none',
     'std::length_error answered as D3DERR_INVALIDCALL (by the std::exception handler) rather than E_OUTOFMEMORY: '
     'equivalent while every size is checked before a container is sized (no length_error is reachable, and a '
     'replaceable operator new may throw only std::bad_alloc, so no test can inject one)'),
    ('b34-a5-number-wraps', 'batch 34 A5', [(AS, '\t\t\t\tif (v > D3DSP_REGNUM_MASK)\n\t\t\t\t\treturn false;\n', '\t\t\t\tv &= 0xffffffffu;\n', 1)],
     {U}, '', 'register numbers narrowed'),
    ('b34-a5-no-range', 'batch 34 A5', [(AS, '\t\tif (number >= registerCount(type))\n', '\t\tif (false)\n', 1)], {U}, '',
     'register ranges not checked'),
    ('b34-a5-no-class', 'batch 34 A5', [(AS, '\t\t\tif (!destinationClass(found->opcode, destType))\n', '\t\t\tif (false)\n', 1)], {U}, '',
     'destination classes not checked'),
    ('b34-a5-two-shifts', 'batch 34 A5', [(AS, '\t\t\t\tif (shifted)\n', '\t\t\t\tif (false)\n', 1)], {U}, '', 'two shifts accepted'),
    ('b34-a5-def-modifier', 'batch 34 A5', [(AS, '\t\t\tif (dstMod)\n\t\t\t\treturn fail(line, "def takes no modifier', '\t\t\tif (false)\n\t\t\t\treturn fail(line, "def takes no modifier', 1)],
     {U}, '', 'def_sat accepted'),
    ('b34-f4-e-outofmemory', 'batch 34 F4', [(DV, 'HRESULT Device8::outOfMemory()\n{\n\treturn D3DERR_OUTOFVIDEOMEMORY;',
        'HRESULT Device8::outOfMemory()\n{\n\treturn E_OUTOFMEMORY;', 1)], {U}, '', 'budget refusals answer E_OUTOFMEMORY'),
    ('b34-f4-small-budget', 'batch 34 F4', [(BG, 'DEFAULT_BUDGET_CEILING = uint64_t(12) << 30;', 'DEFAULT_BUDGET_CEILING = uint64_t(1) << 30;', 1)],
     {U}, '', 'the 1 GiB default budget'),
    ('b34-f8-2d-validated', 'batch 34 F8', [(RS, '\tsetValidatesRects(desc.type != rb::TextureType::Texture2D);\n', '\tsetValidatesRects(true);\n', 1)],
     {U}, '', '2D texture levels validate rectangles'),
    ('b34-f8-span-unchecked', 'batch 34 F8', [(RS, '\t\t\tif (yEnd > rows || (yEnd - 1) * rowUnits + xEnd > rows * rowUnits)\n', '\t\t\tif (false)\n', 1)],
     {U}, '', 'a 2D rectangle reaching outside the level accepted'),
    ('b34-f8-not-zeroed', 'batch 34 F8', [(RS, '\telse if (m_storage->validatesRects())\n\t{\n\t\tlocked->Pitch = 0;',
        '\telse if (false)\n\t{\n\t\tlocked->Pitch = 0;', 1)], {U}, '', 'a failed surface lock leaves the struct'),
    ('b34-f8-unlock-refused', 'batch 34 F8', [(RS, '\t\treturn m_validateRects ? D3DERR_INVALIDCALL : D3D_OK;', '\t\treturn D3DERR_INVALIDCALL;', 1)],
     {U}, '', 'unlocking an unlocked 2D level refused'),
    ('b34-f8-dynamic-managed-vb', 'batch 34 F8', [(DV, '\tif ((usage & D3DUSAGE_DYNAMIC) && pool == D3DPOOL_MANAGED)\n\t\treturn D3DERR_INVALIDCALL;\n\t// A buffer with an FVF',
        '\t// A buffer with an FVF', 1)], {U}, '', 'dynamic managed vertex buffers accepted'),
    ('b34-f7-pointsize-max', 'batch 34 F7', [(DV, '\telse if (state == D3DRS_POINTSIZE_MAX && !m_pointSizeMaxSet)\n\t\tstd::memcpy(value, &caps().maxPointSize, sizeof(DWORD));\n', '', 1)],
     {U}, '', 'D3DRS_POINTSIZE_MAX answers the backend\'s 64'),
    # Batch 35: the shim's Win32 window, GDI, font, AVIFile and WinBase additions
    # (native_d3d8_shim_win32, Tests/Native/d3d8_shim_win32.cpp).
    ('w01-adjust-adds-frame', 'batch 35', [(WU, '\treturn rect ? TRUE : FALSE;\n}', '\tif (rect)\n\t\trect->top -= 20;\n\treturn rect ? TRUE : FALSE;\n}', 1)],
     {W}, '', 'AdjustWindowRect adds a caption'),
    ('w02-nomove-ignored', 'batch 35', [(WU, '\tif (!(flags & SWP_NOMOVE))\n', '\tif (true)\n', 1)], {W}, '', 'SWP_NOMOVE ignored'),
    ('w03-negative-size', 'batch 35', [(WU, 's.width = cx > 0 ? cx : 0', 's.width = cx', 1)], {W}, '', 'a negative width kept'),
    ('w04-defaulttonull-ignored', 'batch 35', [(WU, '\tif (known || flags != MONITOR_DEFAULTTONULL)\n', '\tif (true)\n', 1)], {W}, '',
     'an unknown window is on the monitor with MONITOR_DEFAULTTONULL'),
    ('w05-cbsize-unchecked', 'batch 35', [(WU, ' || info->cbSize < sizeof(MONITORINFO)', '', 1)], {W}, '', 'GetMonitorInfo ignores cbSize'),
    ('w06-desktop-ignores-modes', 'batch 35', [(WU, '\tif (!c.modes.empty())\n', '\tif (false)\n', 1)], {W}, '', 'the desktop ignores the display mode'),
    ('w07-iconic', 'batch 35', [(WU, '\treturn d3d8shim::windowState(window, s) && s.minimized ? TRUE : FALSE;',
        '\treturn TRUE;', 1)], {W}, '', 'IsIconic answers TRUE'),
    ('w07b-iconic-never', 'batch 38b', [(WU, '\treturn d3d8shim::windowState(window, s) && s.minimized ? TRUE : FALSE;',
        '\treturn FALSE;', 1)], {W}, '', 'IsIconic ignores the minimised state'),
    ('w07c-minimized-not-stored', 'batch 38b', [(WU, '\tit->second.state.minimized = minimized;\n', '', 1)], {W}, '',
        'setMinimized stores nothing'),
    ('g01-glyph-row-offset', 'batch 39', [(WG, 'const double cy0 = row < font::ASCENT_ROWS ? baseline - (font::ASCENT_ROWS - row) * rowHeight',
        'const double cy0 = row < font::ASCENT_ROWS ? baseline - (font::ASCENT_ROWS + 1 - row) * rowHeight', 1)], {W}, '', 'the glyph one row higher'),
    ('g02-no-opaque-rect', 'batch 35', [(WG, '\tif ((options & ETO_OPAQUE) && rect)\n', '\tif (false)\n', 1)], {W}, '', 'ETO_OPAQUE does not fill'),
    ('g03-transparent-ignored', 'batch 35', [(WG, '\tif (d->bkMode == OPAQUE && count > 0)\n', '\tif (count > 0)\n', 1)], {W}, '',
     'TRANSPARENT fills the cell box'),
    ('g04-clip-ignored', 'batch 35', [(WG, 'const RECT *clip = (options & ETO_CLIPPED) && rect ? rect : nullptr;', 'const RECT *clip = nullptr;', 1)],
     {W}, '', 'ETO_CLIPPED ignored'),
    ('g05-rgb-not-bgr', 'batch 39', [(WG, '\tp[2] = mix(p[2], uint8_t(color), coverage);			// red',
        '\tp[2] = mix(p[2], uint8_t(color >> 16), coverage);			// red', 1)], {W}, '',
     'red written as blue'),
    ('g06-delete-selected', 'batch 35', [(WG, '\tif (selectedAnywhere(o))\n\t\treturn FALSE;\n', '', 1)], {W}, '', 'a selected object is deleted'),
    ('g07-bold-no-column', 'batch 35', [(WG, 'f->bold = f->weight >= FW_SEMIBOLD ? 1 : 0;', 'f->bold = 0;', 1)], {W}, '', 'bold adds no column'),
    ('g08-no-leading', 'batch 39', [(WG, '\t\treturn LONG(std::lround(double(em) * (font::ASCENT_UNITS + font::DESCENT_UNITS) / font::EM_UNITS));',
        '\t\treturn LONG(em);', 1)], {W}, '', 'the cell is the em (no internal leading; batch 41: the bitmap branch of height())'),
    ('g09-gamma-not-kept', 'batch 35', [(WG, '\tstd::memcpy(g_gamma, ramp, sizeof(g_gamma));\n', '', 1)], {W}, '', 'SetDeviceGammaRamp keeps nothing'),
    ('g10-extent-ascent', 'batch 35', [(WG, 'size->cy = d->font->height();', 'size->cy = d->font->ascent();', 1)], {W}, '', 'the extent is the ascent'),
    ('g11-width-ignored', 'batch 39', [(WG, 'f->hem = width > 0 ? double(width) * font::EM_UNITS / averageUnits : double(f->em);',
        'f->hem = double(f->em);', 1)], {W}, '', 'the width asked for ignored'),
    ('f01-glyph-a', 'batch 35', [(BF, '".###. #...# #...# #...# ##### #...# #...# ..... .....",	// A', '".###. #...# #...# #...# #...# #...# #...# ..... .....",	// A', 1)],
     {W}, '', 'A without its bar'),
    ('v01-frames-not-patched', 'batch 35', [(VF, 'patch32(f, s.avihAt + 16, frames)', 'patch32(f, s.avihAt + 16, 0)', 1)], {W}, '', 'avih frame count 0'),
    ('v02-idx1-absolute', 'batch 35', [(VF, 'uint32_t(at - stream->moviAt)', 'uint32_t(at)', 1)], {W}, '', 'idx1 offsets from the file start'),
    ('v03-any-order', 'batch 35', [(VF, '\n\t\t|| start != LONG(stream->index.size()))', ')', 1)], {W}, '', 'frames accepted out of order'),
    ('v04-rate-scale', 'batch 35', [(VF, 'uint64_t(1000000) * i.dwScale / i.dwRate', 'uint64_t(1000000) / i.dwRate', 1)], {W}, '',
     'the frame time ignores the scale'),
    # Batch 35b: the batch 35 review's surviving window / font / GDI kinds, and
    # the AVI writer's fixes reverted alone (native_d3d8_shim_win32's gdiExact
    # and aviLifetimes).
    ('w08-window-rect-at-origin', 'batch 35b', [(WU, 'SetRect(rect, s.x, s.y, s.x + s.width, s.y + s.height);', 'SetRect(rect, 0, 0, s.width, s.height);', 1)],
     {W}, '', 'GetWindowRect ignores the position'),
    ('w09-notopmost-ignored', 'batch 35b', [(WU, 'insertAfter == HWND_NOTOPMOST ? false : s.topmost', 's.topmost', 1)], {W}, '',
     'HWND_NOTOPMOST keeps the window topmost'),
    ('f02-glyph-b-pixel', 'batch 35b', [(BF, '"####. #...# #...# ####. #...# #...# ####. ..... .....",	// B', '"####. #...# #...# ###.. #...# #...# ####. ..... .....",	// B', 1)],
     {W}, '', 'one pixel of B'),
    ('g12-bold-not-drawn', 'batch 39', [(WG, 'const double boldWidth = f.bold ? std::max(1.0, f.em / 16.0) : 0.0;', 'const double boldWidth = 0.0;', 1)],
     {W}, '', 'bold measures but draws no heavier'),
    ('g13-bottom-up-as-top-down', 'batch 35b', [(WG, 'const int row = b.topDown ? y : b.height - 1 - y;', 'const int row = y;', 1)], {W}, '',
     'a bottom-up section written top-down'),
    ('g14-alpha-untouched', 'batch 35b', [(WG, '\tif (b.bitCount == 32)\n\t\tp[3] = 0;\n', '', 1)], {W}, '', "a 32-bit section's fourth byte left as it was"),
    ('g15-positive-height-as-character', 'batch 39', [(WG, ': height > 0 ? std::lround(double(height) * font::EM_UNITS / (font::ASCENT_UNITS + font::DESCENT_UNITS)) : 16;',
        ': height > 0 ? long(height) : 16;', 1)], {W}, '', "a positive height taken as the em"),
    ('g16-opaque-box-taller', 'batch 35b', [(WG, 'clampInt(int64_t(y) + f.height()) };', 'clampInt(int64_t(y) + f.height() + 2) };', 1)], {W}, '', 'the OPAQUE box two rows taller'),
    # Batch 39: Arial's metrics and the area-sampled glyphs.
    ('g17-monospace', 'batch 39', [(WG, 'fixedPitch ? FIXED_ADVANCE : font::advanceUnits(ch, bold != 0); }', 'fixedPitch ? FIXED_ADVANCE : 556; }', 1)], {W}, '', "every advance a digit's (monospace)"),
    ('g18-bold-regular-widths', 'batch 39', [(WG, 'font::advanceUnits(ch, bold != 0)', 'font::advanceUnits(ch, false)', 1)], {W}, '',
     "bold measured with the regular widths"),
    ('g19-binary-coverage', 'batch 39', [(WG, 'const double c = std::min(1.0, coverage[size_t(py) * size_t(w) + size_t(px)]);',
        'const double c = coverage[size_t(py) * size_t(w) + size_t(px)] > 0.0 ? 1.0 : 0.0;', 1)], {W}, '', 'no grey edges'),
    ('g20-ink-right', 'batch 39', [(WG, 'const double left = x + std::floor((advance - ink) / 2.0 + 0.5);', 'const double left = x + (advance - ink);', 1)],
     {W}, '', 'the ink at the right of its advance'),
    ('g21-extent-monospace', 'batch 39', [(WG, '\t\twidth += d->font->advance(codePoint(string[i]));', '\t\twidth += d->font->advance(0x30);', 1)], {W}, '',
     "the extent counts every character as a digit"),
    # Batch 39b: fixed-pitch faces, extents beyond 32 bits (native_d3d8_shim_win32's gdiLimits).
    ('g22-fixed-pitch-ignored', 'batch 39b', [(WG, 'f->fixedPitch = fixedPitchFace(faceName);', 'f->fixedPitch = false;', 1)], {W}, '',
     "Courier and FixedSys with Arial's proportional widths"),
    ('g23-fixed-pitch-family', 'batch 39b', [(WG, 'tm->tmPitchAndFamily = f.fixedPitch ? 0x30 : 0x01 | 0x20;', 'tm->tmPitchAndFamily = 0x01 | 0x20;', 1)],
     {W}, '', 'a fixed-pitch face reported variable, FF_SWISS'),
    ('g24-extent-unbounded', 'batch 39b', [(WG, '\tif (width > INT32_MAX)\n\t\treturn FALSE;\n', '', 1)], {W}, '',
     'an extent beyond a LONG truncated, not refused'),
    ('g25-extent-int', 'batch 39b', [(WG, '\tint64_t width = 0;\n\tfor (int i = 0; i < count; ++i)', '\tint width = 0;\n\tfor (int i = 0; i < count; ++i)', 1)],
     {W}, '', "GetTextExtentPoint32W's sum in an int (overflows)"),
    ('g26-pen-int', 'batch 39b', [(WG, '\tint64_t pen = x;', '\tint pen = x;', 1)], {W}, '', "ExtTextOutW's pen in an int (overflows)"),
    ('f03-advance-table', 'batch 39', [(BF, '1015, 667, 667, 722, 722', '1015, 667, 667, 722, 667', 1)], {W}, '', "D as narrow as E"),
    ('v05-file-release-destroys', 'batch 35b', [(VF, '\treturn file ? releaseFile(file) : 0;', '\tif (file)\n\t{\n\t\tfile->refs = 1;\n\t\treleaseFile(file);\n\t}\n\treturn 0;', 1)],
     {W}, '', "AVIFileRelease destroys the file and its stream (the stream's reference ignored)"),
    ('v06-follows-links', 'batch 35b', [(VF, 'O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC', 'O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC', 1)], {W}, '',
     'AVIFileOpen opens through a link and truncates'),
    ('v07-no-size-limit', 'batch 35b', [(VF, 'if (at < 0 || uint64_t(at) + chunk + 8 + 16 * (uint64_t(stream->index.size()) + 1) > g_sizeLimit)', 'if (at < 0)', 1)],
     {W}, '', 'no 4 GiB limit'),
    ('b01-heap-not-zeroed', 'batch 35', [(WB, '(flags & HEAP_ZERO_MEMORY) ? std::calloc(1, bytes ? bytes : 1) : ', '', 1)], {W}, 'asan',
     'HEAP_ZERO_MEMORY ignored (fresh pages may be zero: a sanitizer fills allocations)'),
    ('b02-cmpxchg-always', 'batch 35', [(WB, '\t__atomic_compare_exchange_n(destination, &comparand, exchange, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);\n\treturn comparand;',
        '\tPVOID old = *destination;\n\t*destination = exchange;\n\treturn old;', 1)], {W}, '', 'InterlockedCompareExchangePointer always exchanges'),
    ('b03-module-name-length', 'batch 35', [(W32, '\t\treturn size;\n', '\t\treturn DWORD(length);\n', 1)], {W}, '',
     'GetModuleFileName returns the full length when truncated'),
]

# Batch 41: the TrueType text (TrueTypeFont.cpp; WinGdi.cpp's TrueType paths),
# killed by the 'ttf' mode.
B41 = 'batch 41'
MUTANTS += [
    ('t01-advance-truncated', B41, [(WG, 'return LONG(std::lround(double(tt->advanceUnits(tt->glyph(ch))) * sx)) + (simBold ? 1 : 0);',
        'return LONG(double(tt->advanceUnits(tt->glyph(ch))) * sx) + (simBold ? 1 : 0);', 1)], {T}, '',
     'advances truncated, not rounded to the nearest pixel'),
    ('t02-simbold-no-pixel', B41, [(WG, 'return LONG(std::lround(double(tt->advanceUnits(tt->glyph(ch))) * sx)) + (simBold ? 1 : 0);',
        'return LONG(std::lround(double(tt->advanceUnits(tt->glyph(ch))) * sx));', 1)], {T}, '', 'a simulated bold advances no wider'),
    ('t03-positive-height-as-em', B41, [(WG, 'f->sy = height > 0 ? double(height) / double(tt->winAscent + tt->winDescent)',
        'f->sy = height > 0 ? double(height) / units', 1)], {T}, '', 'a positive height taken as the em, not the cell'),
    ('t04-width-ignored', B41, [(WG, 'f->sx = width > 0 ? double(width) / double(tt->averageUnits) : f->sy;', 'f->sx = f->sy;', 1)], {T}, '',
     'the width asked for (the "Generals" fonts) ignored'),
    ('t05-liberation-average', B41, [(TT, "if ((family == Family::Sans || family == Family::Tahoma) && !arialFile(name) && std::strncmp(name, \"tahoma\", 6) != 0)",
        'if (false)', 1)], {T}, '', "Liberation Sans' own xAvgCharWidth (1187), not Arial's 904: the \"Generals\" text a quarter narrower"),
    ('t06-liberation-before-arial', B41, [(TT, '{ "arial.ttf", "liberationsans-regular.ttf", "arimo-regular.ttf", nullptr }',
        '{ "liberationsans-regular.ttf", "arial.ttf", "arimo-regular.ttf", nullptr }', 1)], {T}, '', "Windows' Arial no longer the first choice"),
    ('t07-last-directory-wins', B41, [(TT, 'if (s.found[i].empty() && strcasecmp(e->d_name, s.names[i]) == 0)', 'if (strcasecmp(e->d_name, s.names[i]) == 0)', 1)],
     {T}, '', 'a name found again in a later directory replaces the first'),
    ('t08-no-subdirectories', B41, [(TT, '\t\t\t\tif (depth > 0)\n\t\t\t\t\tsubdirs.push_back(path);\n', '', 1)], {T}, '', 'subdirectories not searched'),
    ('t09-override-ignored', B41, [(TT, 'if (const char *env = std::getenv("RTS_NATIVE_FONT_DIR"))', 'if (const char *env = nullptr)', 1)], {T}, '',
     'RTS_NATIVE_FONT_DIR ignored'),
    ('t10-bitmap-mode-ignored', B41, [(TT, 's.bitmapOnly = mode && strcasecmp(mode, "bitmap") == 0;', 's.bitmapOnly = mode && false;', 1)], {T}, '',
     'RTS_NATIVE_FONT=bitmap ignored'),
    ('t11-bold-file-unused', B41, [(TT, 'const Face *face = s.bitmapOnly ? nullptr : pick(s, family, bold, transient);',
        'const Face *face = s.bitmapOnly ? nullptr : pick(s, family, false, transient);', 1)],
     {T}, '', 'bold never takes the bold file (always simulated)'),
    ('t12-table-bounds-unchecked', B41, [(TT, '\t\treturn offset >= 12 + 16 * uint64_t(n) && uint64_t(offset) + length <= size;', '\t\treturn true;', 1)], {T}, '',
     'a table past the end of the file accepted'),
    ('t13-loca-unchecked', B41, [(TT, '\t\t\tok = at <= glyfLen && next >= at;', '\t\t\tok = true;', 1)], {T}, '',
     'glyph locations outside glyf (or out of order) accepted'),
    ('t14-hmtx-unchecked', B41, [(TT, ' && numMetrics <= numGlyphs && unitsPerEm >= 16', ' && unitsPerEm >= 16', 1),
        (TT, '\t\t\t&& uint64_t(numMetrics) * 4 + uint64_t(numGlyphs - numMetrics) * 2 <= hmtxLen && (locaFormat == 0 || locaFormat == 1)',
         '\t\t\t&& (locaFormat == 0 || locaFormat == 1)', 1)], {T}, '', 'more horizontal metrics than glyphs (or than hmtx holds) accepted'),
    ('t15-codepoint-unbounded', B41, [(TT, '\tif (cp > 0x10FFFF)\n\t\treturn 0;\n', '', 1)], set(), 'none',
     'values above U+10FFFF passed to stb_truetype: equivalent for these fonts (cmap formats 4 and 12 find no glyph for them: '
     '.notdef either way); kept so that a font with a format stb_truetype reads differently is thought about'),
    ('t16-cell-floored', B41, [(WG, '\t\t\treturn LONG(std::lround(double(tt->winAscent + tt->winDescent) * sy));',
        '\t\t\treturn LONG(std::floor(double(tt->winAscent + tt->winDescent) * sy));', 1)], {T}, '', "the cell floored (17, not GDI's 18, at 16 pixels)"),
    ('t17-no-external-leading', B41, [(WG, '\t\treturn std::max<LONG>(0, LONG(std::lround(double(gap) * sy)));', '\t\treturn 0;', 1)], {T}, '',
     "tmExternalLeading 0 (hhea's line gap ignored)"),
    ('t18-window-origin-x', B41, [(WG, '\tconst int wx = int(left - x), wy = int(top - baseline), cw = w + extra;',
        '\tconst int wx = 0, wy = int(top - baseline), cw = w + extra;', 1)], {T}, '',
     "the glyph's left side bearing ignored (drawn from the pen)"),
    ('t19-window-origin-y', B41, [(WG, '\tconst int wx = int(left - x), wy = int(top - baseline), cw = w + extra;',
        '\tconst int wx = int(left - x), wy = int(top - y), cw = w + extra;', 1)], {T}, '',
     'the glyph placed from the cell\'s top, not the baseline'),
    ('t20-simbold-not-drawn', B41, [(WG, 'const uint8_t c = extra ? std::max(row[px + 1], row[px]) : row[px];', 'const uint8_t c = extra ? row[px + 1] : row[px];', 1)], {T}, '',
     'a simulated bold drawn as the regular glyph'),
    ('t21-tahoma-no-fallback', B41, [(TT, 'if (!face && !transient && family == Family::Tahoma && !s.bitmapOnly)', 'if (false)', 1)], {T}, '',
     'Tahoma without its own file gets the bitmap font, not Sans'),
    ('t22-family-not-truetype', B41, [(WG, " : 0x21) | 0x02 | 0x04);", ' : 0x21));', 1)], {T}, '', 'TrueType faces report neither TMPF_VECTOR nor TMPF_TRUETYPE'),
    ('t23-coverage-binary', B41, [(WG, 'blend(b, int(left) + px, int(top) + py, color, c / 255.0, clip);', 'blend(b, int(left) + px, int(top) + py, color, c >= 128 ? 1.0 : 0.0, clip);', 1)],
     {T}, '', 'coverage thresholded (no antialiasing)'),
    ('t24-average-vertical', B41, [(WG, '\t\t\treturn LONG(std::lround(double(tt->averageUnits) * sx));', '\t\t\treturn LONG(std::lround(double(tt->averageUnits) * sy));', 1)],
     {T}, '', 'tmAveCharWidth from the vertical scale (a width asked for not reported back)'),
    ('t25-widest-halved', B41, [(WG, 'std::lround(double(tt->advanceWidthMax) * sx)', 'std::lround(double(tt->advanceWidthMax) * sx / 2)', 1)], {T}, '',
     "tmMaxCharWidth half hhea's advanceWidthMax"),
    ('t26-reset-ignored', B41, [(TT, '\tstd::lock_guard<std::mutex> lock(g_mutex);\n\tsearch() = Search();\n', '\tstd::lock_guard<std::mutex> lock(g_mutex);\n', 1)],
     {T}, '', 'resetSearch keeps the old lookups (the environment read once)'),
    ('t27-notdef-dropped', B41, [(WG, '\tif (!f.tt->box(g, f.sx, f.sy, gx0, gy0, gx1, gy1))\n\t\treturn true;',
        '\tif (g == 0 || !f.tt->box(g, f.sx, f.sy, gx0, gy0, gx1, gy1))\n\t\treturn true;', 1)], {T}, '',
     'a character the font lacks draws nothing (not the .notdef box)'),
    ('t29-llvmpipe-as-hardware', B41, [(D3, '{ "llvmpipe", "softpipe", "swrast",', '{ "softpipe", "swrast",', 1)], {U}, '',
     "llvmpipe's renderer taken for a GPU (the detail level's chipset class)"),
    ('t30-any-driver-hardware', B41, [(D3, 'if (!driver || !description || std::strcmp(driver, "rb_gl") != 0 || ', 'if (!driver || !description || ', 1)],
     {U}, '', 'any driver (the software device too) taken for the GL device'),
    ('t31-search-bad-alloc-escapes', B41, [(TT, '\t\ts = Search();\n\t\treturn nullptr;\n', '\t\tthrow;\n', 1)], {I}, '',
     "an allocation failure in the font search leaves CreateFontA (std::bad_alloc out of a GDI call)"),
    ('t28-fixed-pitch-from-name', B41, [(WG, '\t\tf->fixedPitch = tt->fixedPitch;\n', '', 1)], set(), 'none',
     "the fixed pitch from the face's name, not the file's post table: equivalent with the Liberation files (Liberation Mono is "
     'fixed-pitch, the others are not, as their names say); kept for a substitute that is not'),
]

# Batch 41b (the review of batch 41): damaged fonts, the rasterizer's tiles,
# stb_truetype's allocations, transient failures; killed by the 'ttf' mode
# (d3d8_shim_truetype.cpp's damaged files, fuzz, windows and descriptors) and
# the 'inject' one (the fresh-process search, ExtTextOutW).
B41B = 'batch 41b'
MUTANTS += [
    ('u01-cmap-records-unchecked', B41B, [(TT, '\tif (4 + 8 * uint64_t(records) > cmapLen)\n\t\treturn false;\n', '', 1)], {T}, '',
     'encoding records past the cmap table read'),
    ('u02-cmap-subtable-unchecked', B41B, [(TT, '\tif (at == 0 || at + 4 > size)\n', '\tif (at == 0)\n', 1)], {T}, '',
     'a cmap subtable offset past the file accepted'),
    ('u03-format4-header-unchecked', B41B, [(TT, "\t\tif (segments == 0 || (u16(data + at + 8) >> 1) != range || u16(data + at + 10) != selector || (u16(data + at + 12) >> 1) != segments - range\n",
        '\t\tif (segments == 0\n', 1)], {T}, '', "format 4's searchRange / entrySelector / rangeShift not checked"),
    ('u04-format4-glyph-array-unchecked', B41B, [(TT, '\t\t\tif (offset != 0 && start <= last && rangeAt + offset + 2 * uint64_t(last - start) + 2 > size)\n',
        '\t\t\tif (false)\n', 1)], {T}, '', "format 4's glyph-index arrays past the file accepted"),
    ('u05-format12-unchecked', B41B, [(TT, '\t\treturn at + 16 <= size && at + 16 + 12 * uint64_t(u32(data + at + 12)) <= size;', '\t\treturn at + 16 <= size;', 1)],
     {T}, '', "format 12's groups past the file accepted"),
    ('u06-unknown-format-accepted', B41B, [(TT, '\tdefault:\n\t\treturn false;\n\t}\n}', '\tdefault:\n\t\treturn true;\n\t}\n}', 1)], {T}, '',
     'a cmap format stb_truetype cannot read accepted (format 2: it asserts)'),
    ('u08-depth-unbounded', B41B, [(TT, 'constexpr int MAX_COMPONENT_DEPTH = 8;', 'constexpr int MAX_COMPONENT_DEPTH = 64;', 1)], {T}, '',
     'composites eleven levels deep accepted'),
    ('u09-point-matching-accepted', B41B, [(TT, '\t\tif (!(flags & 2))\n\t\t\treturn false;', '\t\tif (false)\n\t\t\treturn false;', 1)], {T}, '',
     'a component placed by matching points handed to stb_truetype (it asserts; misreads without asserts)'),
    ('u10-placement-unbounded', B41B, [(TT, '\t\t\t\tif (!(std::fabs(px) <= MAX_COORDINATE && std::fabs(py) <= MAX_COORDINATE))\n\t\t\t\t\treturn false;\n', '', 1)],
     {T}, '', "a component placed past stb_truetype's 16-bit vertices accepted"),
    ('u11-lookahead-unchecked', B41B, [(TT, '\t\t\t\tif (i + 1 >= points)\n\t\t\t\t\treturn false;\n', '', 1)], {T}, '',
     "a contour of one off-curve point last accepted (stb_truetype reads past its vertices)"),
    ('u12-simple-unchecked', B41B, [(TT, '\t\t\tf.state = simple(f, start, end) ? Good : Bad;', '\t\t\tf.state = (simple(f, start, end), Good);', 1)], {T}, '',
     "a simple glyph's outline not checked"),
    ('u13-bad-glyph-kept', B41B, [(TT, '\treturn g > 0 && g < numGlyphs && usable[g] ? g : 0;', '\treturn g > 0 && g < numGlyphs ? g : 0;', 1)], {T}, '',
     'a damaged glyph kept (not replaced by .notdef)'),
    ('u14-glyph-past-maxp', B41B, [(TT, '\treturn g > 0 && g < numGlyphs && usable[g] ? g : 0;', '\treturn g > 0 && (g >= numGlyphs || usable[g]) ? g : 0;', 1)],
     {T}, '', "a glyph the cmap names past maxp's count kept"),
    ('u15-box-unchecked', B41B, [(TT, '\tif (glyph < 0 || glyph >= numGlyphs || !usable[glyph])\n\t\treturn false;\n', '', 1)], {T}, '',
     ".notdef drawn although its own outline is damaged"),
    ('u18-tiles-wider', B41B, [(TT, 'constexpr int TILE = 64;', 'constexpr int TILE = 128;', 1)], {I}, '',
     "columns wider than stb_truetype's stack scanline (its malloc'd one unchecked)"),
    ('u19-stb-shape-failure-ignored', B41B, [(TT, '\t\treturn !stbmem::t_failed;\n', '\t\treturn true;\n', 1)], {I}, '',
     "stb_truetype's failure to build an outline taken for an empty glyph (ExtTextOutW TRUE, the glyph blank)"),
    ('u20-stb-raster-failure-ignored', B41B, [(TT, '\t\t\tif (stbmem::t_failed)\n\t\t\t{\n\t\t\t\tok = false;', '\t\t\tif (false)\n\t\t\t{\n\t\t\t\tok = false;', 1)],
     {I}, '', "stb_truetype's failure to rasterize a column ignored"),
    ('u21-stb-malloc-unrouted', B41B, [(TT, '#define STBTT_malloc(x, u) ((void)(u), d3d8shim::ttf::stbmem::allocate(x))', '#define STBTT_malloc(x, u) ((void)(u), std::malloc(x))', 1),
        (TT, '#define STBTT_free(x, u) ((void)(u), d3d8shim::ttf::stbmem::release(x))', '#define STBTT_free(x, u) ((void)(u), std::free(x))', 1)], {I}, '',
     "stb_truetype's allocations through malloc (their failures unseen: not counted, not noted)"),
    ('u22-rasterize-failure-ignored', B41B, [(WG, '\tif (!f.tt->rasterize(g, f.sx, f.sy, wx - extra, wy, cw, h, coverage.data()))\n\t\treturn false;\n',
        '\tf.tt->rasterize(g, f.sx, f.sy, wx - extra, wy, cw, h, coverage.data());\n', 1)], {I}, '', "ExtTextOutW TRUE although a glyph's coverage failed"),
    ('u23-transient-kept', B41B, [(TT, '\t\t\tif (transient)\n\t\t\t\treturn nullptr;\n\t\t\ts.picked[f][b] = face;', '\t\t\ts.picked[f][b] = face;', 1)], {T, I}, '',
     "a file that could not be read for now kept as the family's answer"),
    ('u24-open-errors-refuse', B41B, [(TT, '\tif (fd < 0)\n\t\treturn transientErrno(errno) ? LoadResult::Transient : LoadResult::Refused;', '\tif (fd < 0)\n\t\treturn LoadResult::Refused;', 1)],
     {T}, '', 'descriptors running out refuse the file (the next name, or none, kept)'),
    ('u25-scan-errors-ignored', B41B, [(TT, '\t\tif (transientErrno(errno))\n\t\t\ts.transient = true;\n', '', 1)], {T}, '',
     'a directory that cannot be listed for now taken as empty (the search kept)'),
    ('u26-search-on-heap', B41B, [(TT, '\tstatic Search *s = new (storage) Search;', '\tstatic Search *s = new Search;', 1)], {I}, '',
     "the search's state allocated by the first search (std::bad_alloc out of CreateFontA)"),
    ('u27-load-alloc-refuses', B41B, [(TT, '\t\tcatch (const std::bad_alloc &)\n\t\t{\n\t\t\ttransient = true;\n\t\t}', '\t\tcatch (const std::bad_alloc &)\n\t\t{\n\t\t\tok = false;\n\t\t}', 1)],
     {I}, '', 'an allocation failure while checking a file refuses it (the next name, or the bitmap font, kept)'),
]


# Batch 41c (the review of batch 41b): composites counted whatever their
# components hold, the expansion budget, the table directory, the columns
# against stb_truetype's single pass; the 'ttf' mode (d3d8_shim_truetype.cpp's
# composites, tables and reference sections). (41b's u07, a cycle not seen as
# one, is gone: the walk would now grow without end; u16 and u17, the tiles'
# rows, are x08-x10: the rows are no longer tiled.)
B41C = 'batch 41c'
MUTANTS += [
    ('x01-empty-components-uncounted', B41C, [(TT, '\t\tf.height = uint8_t(std::max<int>(f.height, int(c.height) + 1));\n\t\tf.expansions += c.expansions;',
        '\t\tif (c.vertices == 0)\n\t\t\treturn true;\n\t\tf.height = uint8_t(std::max<int>(f.height, int(c.height) + 1));\n\t\tf.expansions += c.expansions;', 1)],
     {T}, '', "41b's rule: a component without vertices adds no level (a chain of composites ending in an empty glyph passes at any depth)"),
    ('x02-expansions-unbounded', B41C, [(TT, 'constexpr uint32_t MAX_GLYPH_EXPANSIONS = 4096;', 'constexpr uint32_t MAX_GLYPH_EXPANSIONS = 1u << 30;', 1)], {T}, '',
     'no budget of outlines expanded (3 levels of 16 empty components each accepted)'),
    ('x03-repeats-uncounted', B41C, [(TT, '\t\tf.expansions += c.expansions;\t// (both', '\t\tf.expansions += 1;\t// (both', 1)], {T}, '',
     "a component's own expansions not counted (repeated references to one glyph cost nothing)"),
    ('x04-cff-accepted', B41C, [(TT, ' && !hasTable(data, "CFF ")\n\t\t&& !hasTable(data, "CFF2"))', ')', 1)], {T}, '',
     'a file with a CFF table besides glyf accepted'),
    ('x05-table-in-directory', B41C, [(TT, '\t\treturn offset >= 12 + 16 * uint64_t(n) && uint64_t(offset) + length <= size;', '\t\treturn uint64_t(offset) + length <= size;', 1)],
     {T}, '', "a table at offset 0 or inside the directory accepted (glyf at 0: stb_truetype's unchecked CFF code)"),
    ('x06-glyf-empty-accepted', B41C, [(TT, ' && glyfLen > 0;', ';', 1)], {T}, '', 'an empty glyf accepted'),
    ('x07-columns-shifted', B41C, [(TT, 'int(tx), int(cutTop), 1, fi->userdata);', 'int(tx > bx0 ? tx + 3 : tx), int(cutTop), 1, fi->userdata);', 1)], {T}, '',
     "every column but the first rasterized 3 pixels off (the review's seam mutant)"),
    ('x08-rows-tiled', B41C, [(TT, 'constexpr int64_t TILE_ROWS = 4096;', 'constexpr int64_t TILE_ROWS = 64;', 1)], {T}, '',
     "the rows cut every 64 again (41b's tiles: pixels below a cut one level off stb_truetype's single pass)"),
    ('x09-rows-from-part', B41C, [(TT, '\tfor (int64_t cut = by0 + floorDiv(top - by0, TILE_ROWS) * TILE_ROWS; ok && cut < bottom; cut += TILE_ROWS)',
        '\tfor (int64_t cut = top; ok && cut < bottom; cut += TILE_ROWS)', 1)], {T}, '',
     "the rows rasterized from the part asked for (41b's first windows: the same pixel differs with the part)"),
    ('x10-cut-at-row-zero', B41C, [(TT, 'const int64_t cutTop = cut == 0 ? -1 : cut,', 'const int64_t cutTop = cut,', 1)], set(), 'none',
     "a box starting at the baseline row rasterized from row 0: equivalent for the Liberation files (no glyph whose box starts there has an "
     "edge above it; stb_truetype asserts only for such an edge, which rounding can make); kept as the guard's reason"),
]


def _src(rel):
    with open(os.path.join(SHIM, rel)) as f:
        return f.read()


def _two_lines_before(rel, key):
    """The line before the one holding KEY, and that line (an if and its
    return): deleting both removes one check."""
    lines = _src(rel).split('\n')
    idx = [i for i, l in enumerate(lines) if key in l]
    if len(idx) != 1:
        return '<pattern for %r: %d lines hold the key>' % (key, len(idx))
    return lines[idx[0] - 1] + '\n' + lines[idx[0]] + '\n'


F = 'fable34'
# Fable 5.2's 70 independent mutants of batch 34 (/var/tmp/rv34f/mm/mymut.py,
# mymut2.py), patterns brought up to the current source where batch 34b
# changed it (noted). In the review's run (tests at 2ef93f43c) 25 survived
# under ASan (n01 n03 n05 n07 n12 n18 n19 n23 n24 n25 n26 n27 n33 n35 n46 n50,
# p02 p06 p09 p10 p11 p12 p13 p14 p16) and n06 too at -O2.
MUTANTS += [
    ('n01-over-release-underflows', F, [(RS, '\tif (m_external == 0)\n\t\treturn 0;\t// released more often than referenced: nothing to do (D3D8 answers 0)\n', '', 1)],
     {U}, '', 'a Release past 0 wraps the count'),
    ('n02-regained-holds-no-device', F, [(RS, '\tif (external == 1)\n\t{\n\t\tm_device->addResourceReference();\n', '\tif (external == 1)\n\t{\n', 1)],
     {U}, '', 'a regained resource holds no device reference'),
    ('n03-regained-default-pool-not-counted', F, [(RS, '\t\tm_device->addResourceReference();\n\t\tif (!m_implicit && m_pool == D3DPOOL_DEFAULT)\n\t\t\tm_device->defaultPoolResourceCreated();\n\t}\n\treturn external;',
        '\t\tm_device->addResourceReference();\n\t}\n\treturn external;', 1)], {U}, '', 'a regained default-pool resource not counted (Reset not refused)'),
    ('n04-unbind-never-destroys', F, [(RS, '\tif (m_binds == 0 && m_external == 0 && !m_implicit)\n\t\tdestroy();\n}', '}', 1)], {U}, '', 'unbinding never destroys'),
    ('n05-part-surface-not-bound', F, [(RS, '\tif (m_forward)\n\t\tm_forward->bind();\n\telse if (!implicit())\n\t\tbind();', '\tif (!m_forward && !implicit())\n\t\tbind();', 1)],
     {U}, '', 'a texture level bound as render target does not bind its texture'),
    ('n06-old-depth-not-unbound', F, [(DV, '\tif (oldDs && oldDs != m_depthBuffer.get())\n\t\toldDs->unbindSurface();\n\treturn D3D_OK;', '\treturn D3D_OK;', 1)],
     {U}, '', 'a replaced explicit depth surface not unbound (batch 34b: .get())'),
    ('n07-reset-ignores-backbuffer-lock', F, [(DV, '(s->references() > 0 || s->storage().anyLocked())', '(s->references() > 0)', 1)],
     {U}, '', 'Reset ignores a lock of the back buffer'),
    ('n08-reset-ignores-held-depth', F, [(DV, 'for (const Surface8 *s : { m_backBuffer.get(), m_depthBuffer.get() })', 'for (const Surface8 *s : { m_backBuffer.get() })', 1)],
     {U}, '', 'Reset ignores a held depth surface (batch 34b: .get())'),
    ('n09-invalid-reset-not-notreset', F, [(DV, '\tif (FAILED(hr))\n\t{\n\t\tm_notReset = true;\n\t\treturn hr;\n\t}\n\tif (!p.Windowed && !m_creation.hFocusWindow',
        '\tif (FAILED(hr))\n\t{\n\t\treturn hr;\n\t}\n\tif (!p.Windowed && !m_creation.hFocusWindow', 1)], {U}, '', 'an invalid Reset leaves no DEVICENOTRESET'),
    ('n10-reset-keeps-lockable', F, [(DV, '\tm_backBuffer->storage().setLockable((p.Flags & D3DPRESENTFLAG_LOCKABLE_BACKBUFFER) != 0);\n', '', 1)], {U}, '',
     'Reset keeps the back buffer\'s lockability'),
    ('n11-stream1-buffer-accepted', F, [(DV, '\t\tif (vb)\n\t\t\treturn D3DERR_INVALIDCALL;\t// a stream the backend does not have\n', '', 1)], {U}, '',
     'a buffer on stream 1 accepted'),
    ('n12-getstream-any-returns-0', F, [(DV, 'VertexBuffer8 *vb = streamNumber == 0 ? m_stream : nullptr;', 'VertexBuffer8 *vb = m_stream;', 1)], {U}, '',
     'GetStreamSource of any stream returns stream 0\'s buffer'),
    ('n13-foreign-indices-as-null', F, [(DV, '\tif (indexData && !ib)\n\t\treturn D3DERR_INVALIDCALL;\n', '', 1)], {U}, '', 'another device\'s indices taken as null'),
    ('n14-foreign-texture-as-null', F, [(DV, '\tif (texture && !t)\n\t\treturn D3DERR_INVALIDCALL;\n', '', 1)], {U}, '', 'another device\'s texture taken as null'),
    ('n15-foreign-depth-as-null', F, [(DV, '\tif (!rt || (newZStencil && !ds))', '\tif (!rt)', 1)], {U}, '', 'another device\'s depth surface taken as null'),
    ('n16-foreign-cursor', F, [(DV, '\tif (!surfaceOf(cursorBitmap))', '\tif (!cursorBitmap)', 1)], {U}, '', 'another device\'s cursor surface accepted'),
    ('n17-foreign-frontbuffer-dest', F, [(DV, '\tSurface8 *dst = surfaceOf(destSurface);\n\tif (!dst)', '\tSurface8 *dst = static_cast<Surface8 *>(destSurface);\n\tif (!dst)', 1)],
     {U}, '', 'GetFrontBuffer into another device\'s surface'),
    ('n18-foreign-update-source', F, [(DV, '\tTextureCore *src = textureOf(source), *dst = textureOf(destination);',
        '\tTextureCore *src = source ? dynamic_cast<TextureCore *>(source) : nullptr, *dst = textureOf(destination);', 1)], {U}, '',
     'UpdateTexture from another device\'s source'),
    ('n19-foreign-copyrects-source', F, [(DV, '\tSurface8 *src = surfaceOf(source), *dst = surfaceOf(destination);',
        '\tSurface8 *src = static_cast<Surface8 *>(source), *dst = surfaceOf(destination);', 1)], {U}, '', 'CopyRects from another device\'s source'),
    ('n20-failed-set-frees-old', F, [(RS, '\t\tif (size != sizeof(IUnknown *) || !data)\n\t\t\treturn D3DERR_INVALIDCALL;\n',
        '\t\tif (size != sizeof(IUnknown *) || !data)\n\t\t{\n\t\t\tfree(guid);\n\t\t\treturn D3DERR_INVALIDCALL;\n\t\t}\n', 1)], {U}, '', 'a failed SetPrivateData frees the old data'),
    ('n21-get-object-no-addref', F, [(RS, '\t\t\t\tstd::memcpy(data, &e.object, sizeof(IUnknown *));\n\t\t\t\te.object->AddRef();', '\t\t\t\tstd::memcpy(data, &e.object, sizeof(IUnknown *));', 1)],
     {U}, '', 'GetPrivateData hands out an object without a reference'),
    ('n22-clear-keeps-objects', F, [(RS, '\tfor (Entry &e : entries)\n\t\tif (e.object)\n\t\t\te.object->Release();\n', '', 1)], {U}, '',
     'the store\'s destruction keeps its objects referenced (batch 34b: clear() swaps first)'),
    ('n23-volume-size-no-depth', F, [(RS, 'out->Size = UINT(levelBytes(m_format, e.right, e.bottom, e.back));', 'out->Size = UINT(levelBytes(m_format, e.right, e.bottom));', 1)],
     {U}, '', 'a volume level\'s Size without its depth'),
    ('n24-tga-height-over-caps', F, [(DX, '\tif (w > max.width || h > max.height)\n\t\treturn false;', '\tif (w > max.width)\n\t\treturn false;', 1)], {U}, '',
     'a .tga taller than the caps decoded'),
    ('n25-dds-height-over-caps', F, [(DX, '|| img.width > max.width\n\t\t|| img.height > max.height)', '|| img.width > max.width)', 1)], {U}, '',
     'a .dds taller than the caps decoded'),
    ('n26-file-limit-ignored', F, [(DX, '\t\tok = out.size() + n <= limit;', '\t\tok = true;', 1)], set(), 'none',
     'the read loop\'s limit ignored: equivalent since batch 34b, which refuses a file by its size before reading '
     '(b34b-file-size-unchecked removes that); the loop\'s limit remains for a file that grows while read'),
    ('n27-rle-packet-overruns', F, [(DX, '\t\t\tif (out + count * px > raw.size())\n\t\t\t\treturn false;\n', '', 1)], {U}, '',
     'a run-length packet overruns the image (a heap overflow the review confirmed)'),
    ('n28-tga-raw-claim-unchecked', F, [(DX, 'if ((type == 2 || type == 3) ? pixels * px > available :', 'if ((type == 2 || type == 3) ? false :', 1)], {U}, '',
     'an uncompressed .tga\'s claim not checked against its bytes'),
    ('n29-unvalidated-pointer-not-moved', F, [(RS, '\tif (rect && !regionPtr)\n\t\tlocked.data', '\tif (false)\n\t\tlocked.data', 1)], {U}, '',
     'an unvalidated 2D lock not moved to its rectangle'),
    ('n30-2d-part-failed-lock-zeroed', F, [(RS, '\telse if (m_storage->validatesRects())\n\t{\n\t\tlocked->Pitch = 0;', '\telse\n\t{\n\t\tlocked->Pitch = 0;', 1)],
     {U}, '', 'a 2D level\'s failed lock zeroes the struct'),
    ('n31-cube-failed-lock-not-zeroed', F, [(RS, '\tlocked->Pitch = SUCCEEDED(hr) ? INT(box.pitch) : 0;\t// a failed lock zeroes it (Wine\'s test_lockrect_invalid)\n\tlocked->pBits = SUCCEEDED(hr) ? box.data : nullptr;',
        '\tif (SUCCEEDED(hr))\n\t{\n\t\tlocked->Pitch = INT(box.pitch);\n\t\tlocked->pBits = box.data;\n\t}', 1)], {U}, '', 'a cube face\'s failed lock leaves the struct'),
    ('n32-pointsize-max-set-ignored', F, [(DV, '\telse if (state == D3DRS_POINTSIZE_MAX)\n\t\tm_pointSizeMaxSet = true;\n', '', 1)], {U}, '', 'POINTSIZE_MAX set but the default answered'),
    ('n33-reset-keeps-pointsize-max-flag', F, [(DV, 'm_positionOrderSet = m_normalOrderSet = m_pointSizeMaxSet = false;', 'm_positionOrderSet = m_normalOrderSet = false;', 1)],
     {U}, '', 'Reset keeps POINTSIZE_MAX as set'),
    ('n34-up-keeps-stride', F, [(DV, '\tm_strides[0] = 0;\n\tif (VertexBuffer8 *vb = m_stream)', '\tif (VertexBuffer8 *vb = m_stream)', 1)], {U}, '', 'DrawPrimitiveUP keeps stream 0\'s stride'),
    ('n35-reset-keeps-strides', F, [(DV, '\tstd::fill(std::begin(m_strides), std::end(m_strides), 0u);\n', '', 1)], {U}, '', 'Reset keeps the strides'),
    ('n36-dynamic-managed-ib', F, [(DV, ' || ((usage & D3DUSAGE_DYNAMIC) && pool == D3DPOOL_MANAGED))\n\t\treturn D3DERR_INVALIDCALL;\n\tif (exceedsResourceCap(length))',
        ')\n\t\treturn D3DERR_INVALIDCALL;\n\tif (exceedsResourceCap(length))', 1)], {U}, '', 'dynamic managed index buffers accepted (batch 34b: the cap follows)'),
    ('n37-vb-refusal-e-outofmemory', F, [(DV, '\t\treturn outOfMemory();\n\tconst HRESULT hr = guarded([&]() -> HRESULT {\n\t\t*vertexBuffer = new',
        '\t\treturn E_OUTOFMEMORY;\n\tconst HRESULT hr = guarded([&]() -> HRESULT {\n\t\t*vertexBuffer = new', 1)], {U}, '', 'a refused vertex buffer answers E_OUTOFMEMORY'),
    ('n38-ib-refusal-e-outofmemory', F, [(DV, '\t\treturn outOfMemory();\n\tconst HRESULT hr = guarded([&]() -> HRESULT {\n\t\t*indexBuffer = new',
        '\t\treturn E_OUTOFMEMORY;\n\tconst HRESULT hr = guarded([&]() -> HRESULT {\n\t\t*indexBuffer = new', 1)], {U}, '', 'a refused index buffer answers E_OUTOFMEMORY'),
    ('n39-surface-refusal-e-outofmemory', F, [(DV, '\t\treturn outOfMemory();\n\tconst HRESULT hr = guarded([&]() -> HRESULT {\n\t\tout.reset(',
        '\t\treturn E_OUTOFMEMORY;\n\tconst HRESULT hr = guarded([&]() -> HRESULT {\n\t\tout.reset(', 1)], {U}, '', 'a refused surface answers E_OUTOFMEMORY'),
    ('n40-implicit-holds-no-device', F, [(RS, '\tif (external == 1)\n\t{\n\t\tm_device->addResourceReference();\n', '\tif (external == 1)\n\t{\n\t\tif (!m_implicit)\n\t\t\tm_device->addResourceReference();\n', 1)],
     {U}, '', 'a held implicit surface holds no device reference'),
    ('n41-device-keeps-bindings', F, [(DV, '\tm_destroying = true;\n\treleaseBindings();\n', '\tm_destroying = true;\n', 1)], {U}, '', 'the device\'s destruction keeps its bindings'),
    ('n42-held-never-releases', F, [(DX, '\t\tif (p)\n\t\t\tp->Release();\n', '', 1)], {U}, '', 'D3DX\'s Held never releases'),
    ('n43-asm-ps11-six-temps', F, [(AS, 'case D3DSPR_TEMP: return minor == 4 ? 6 : 2;', 'case D3DSPR_TEMP: return 6;', 1)], {U}, '', 'ps.1.1 has six temporaries'),
    ('n44-asm-vs-c96', F, [(AS, 'case D3DSPR_CONST: return 96;', 'case D3DSPR_CONST: return 97;', 1)], {U}, '', 'vs.1.1 has c96'),
    ('n45-asm-output-as-source', F, [(AS, _two_lines_before(AS, 'cannot be a source"'), '', 1)], {U}, '', 'an output register as a source'),
    ('n46-asm-dz-before-14', F, [(AS, _two_lines_before(AS, '"_dz / _dw before ps.1.4"'), '', 1)], {U}, '', '_dz / _dw before ps.1.4'),
    ('n47-asm-sat-twice', F, [(AS, _two_lines_before(AS, '"_sat given twice"'), '', 1)], {U}, '', '_sat twice'),
    ('n48-asm-vs-dest-modifier', F, [(AS, _two_lines_before(AS, 'vertex shaders have no destination modifiers'), '', 1)], {U}, '', 'a vertex shader destination modifier'),
    ('n49-asm-x8-before-14', F, [(AS, _two_lines_before(AS, "' before ps.1.4\")"), '', 1)], {U}, '', '_x8 / _d4 / _d8 before ps.1.4'),
    ('n50-levelbytes-depth-wraps', F, [(FM, 'return mulSaturated(mulSaturated(mulSaturated(units, rows), unitBytes), depth);',
        'return mulSaturated(mulSaturated(units, rows), unitBytes) * depth;', 1)], {U}, '', 'levelBytes wraps through the depth'),
    ('n53-unlock-unlocked-surface-ok', F, [(RS, 'return m_validateRects ? D3DERR_INVALIDCALL : D3D_OK;', 'return D3D_OK;', 1)], {U}, '', 'an unlocked surface\'s unlock accepted'),
    ('n54-cube-unvalidated', F, [(RS, '\tsetValidatesRects(desc.type != rb::TextureType::Texture2D);', '\tsetValidatesRects(false);', 1)], {U}, '', 'cube faces do not validate rectangles'),
    ('p01-refused-reset-not-notreset', F, [(DV, '\tif (implicitSurfacesHeld() || m_defaultPoolResources > 0)\n\t{\n\t\tm_notReset = true;\n', '\tif (implicitSurfacesHeld() || m_defaultPoolResources > 0)\n\t{\n', 1)],
     {U, R}, '', 'a refused Reset leaves no DEVICENOTRESET'),
    ('p02-reset-keeps-render-target-binding', F, [(DV, '\tif (rt && rt != m_backBuffer.get())\n\t\trt->unbindSurface();\n\tif (ds && ds != m_depthBuffer.get())\n\t\tds->unbindSurface();\n}',
        '\tif (ds && ds != m_depthBuffer.get())\n\t\tds->unbindSurface();\n}', 1)], {U}, '', 'Reset keeps the render target\'s binding (batch 34b: .get())'),
    ('p03-moredata-size-not-updated', F, [(RS, '\t\t\tif (*size < needed)\n\t\t\t{\n\t\t\t\t*size = needed;\n', '\t\t\tif (*size < needed)\n\t\t\t{\n', 1)], {U}, '', 'MOREDATA without the size'),
    ('p04-backbuffer-index-unchecked', F, [(DV, '\tif (backBuffer >= m_params.BackBufferCount || type != D3DBACKBUFFER_TYPE_MONO)', '\tif (type != D3DBACKBUFFER_TYPE_MONO)', 1)],
     {U}, '', 'GetBackBuffer past BackBufferCount'),
    ('p05-buffer-lock-at-end-accepted', F, [(RS, ' || (size == 0 && offset == m_desc.size))', ')', 1)], {U}, '', 'an empty buffer lock at the end accepted'),
    ('p06-cube-requirements-not-square', F, [(DX, '\tif (type == rb::TextureType::Cube)\n\t\tw = h = std::min(w, h);', '\tif (false)\n\t\tw = h = std::min(w, h);', 1)],
     {U}, '', 'D3DX\'s cube requirements not square (batch 34b: min)'),
    ('p07-load-surface-no-colorkey', F, [(DX, '\t\tapplyColorKey(scaled, colorKey);\n\t\t// The destination\'s whole level', '\t\t// The destination\'s whole level', 1)], {U}, '',
     'D3DXLoadSurfaceFromSurface ignores the color key'),
    ('p08-swapchain-not-default-pool', F, [(RS, ': ResourceCore(device, D3DPOOL_DEFAULT, D3DUSAGE_RENDERTARGET, false),\n\t  m_backBuffer(', ': ResourceCore(device, D3DPOOL_MANAGED, D3DUSAGE_RENDERTARGET, false),\n\t  m_backBuffer(', 1)],
     {U}, '', 'a swap chain not a default-pool resource'),
    ('p09-setlod-not-clamped', F, [(RS, 'm_lod = levelCount() ? std::min<DWORD>(lod, levelCount() - 1) : 0;', 'm_lod = lod;', 1)], {U}, '', 'SetLOD not clamped'),
    ('p10-rt-depth-smaller-accepted', F, [(DV, 'if (!ds->isDepth() || de.right < re.right || de.bottom < re.bottom)', 'if (!ds->isDepth())', 1)], {U}, '',
     'a depth surface smaller than the render target accepted'),
    ('p11-private-get-null-size', F, [(RS, '\t\t\tif (!size)\n\t\t\t\treturn D3DERR_INVALIDCALL;\t// Windows faults here; Wine\'s tests skip it\n', '', 1)], {U}, '',
     'GetPrivateData with a null size'),
    ('p12-asm-empty-statement-number', F, [(AS, '\t\t\t\tif (c < 0 || c <= last)', '\t\t\t\tif (c < 0)', 1)], {U}, '', 'write masks out of order or repeated'),
    ('p13-dds-claims-more-levels', F, [(DX, '\t\tif (n == 0 || n > file.size() - offset)\n\t\t\tbreak;', '\t\tif (n == 0)\n\t\t\tbreak;', 1)], {U}, '',
     'a .dds claiming more levels than it holds read past the file (a heap overflow the review confirmed)'),
    ('p14-tga-idlength-ignored', F, [(DX, '\tsize_t in = 18 + idLength;', '\tsize_t in = 18;', 1)], {U}, '', 'a .tga\'s image id read as pixels'),
    ('p15-getfrontbuffer-smaller-dest', F, [(DV, ' || de.right < be.right\n\t\t|| de.bottom < be.bottom)', ')', 1)], {U}, '', 'GetFrontBuffer into a smaller surface'),
    ('p16-updatetexture-fewer-source-levels', F, [(DV, ' || src->levelCount() < dst->levelCount())', ')', 1)], set(), 'none',
     'UpdateTexture from fewer levels: equivalent with the extents check after it (the level skip then wraps, and '
     'level 0 is compared with a source level past the chain, 0 x 0 in rb::Device: refused); kept for the record'),
    ('p17-createdevice-two-vp-modes', F, [(D3, '\tif (vp != D3DCREATE_SOFTWARE_VERTEXPROCESSING && vp != D3DCREATE_HARDWARE_VERTEXPROCESSING\n\t\t&& vp != D3DCREATE_MIXED_VERTEXPROCESSING)\n\t\treturn D3DERR_INVALIDCALL;\n', '', 1)],
     {U}, '', 'two vertex processing flags accepted'),
    ('p18-implicit-release-destroys', F, [(RS, '\tif (external == 0 && m_binds == 0 && !m_implicit)\n\t\tdestroy();\t// deletes this', '\tif (external == 0 && m_binds == 0)\n\t\tdestroy();\t// deletes this', 1)],
     {U}, '', 'the last Release of an implicit surface destroys it'),
]

# Batch 34b's fixes reverted one at a time.
MUTANTS += [
    ('b34b-1-registration-kept', 'batch 34b 1', [(RS, '\tif (!m_implicit && m_external > 0)\n\t{\n\t\tif (m_pool == D3DPOOL_DEFAULT)', '\tif (false)\n\t{\n\t\tif (m_pool == D3DPOOL_DEFAULT)', 1)],
     {I}, '', 'a resource whose construction failed keeps its device registration'),
    ('b34b-1-parent-first', 'batch 34b 1', [(DV, '\tm_parent->AddRef();\n}\n\nDevice8::~Device8()', '}\n\nDevice8::~Device8()', 1),
        (DV, '\tfor (int i = 0; i < 256; ++i)\n\t\tm_gamma.red[i]', '\tm_parent->AddRef();\n\tfor (int i = 0; i < 256; ++i)\n\t\tm_gamma.red[i]', 1)], {I}, '',
     'the device references its IDirect3D8 before what may throw'),
    ('b34b-2-vb-handle-leaked', 'batch 34b 2', [(DV, '\t\tm_backend->destroyBuffer(h);\t// the object was not made: nothing else owns the buffer\n', '', 1)], {I}, '',
     'a vertex buffer whose object was not made leaks the backend\'s buffer'),
    ('b34b-2-storage-handle-leaked', 'batch 34b 2', [(DV, '\t\tm_backend->destroyTexture(h);\t// the storage was not made: nothing else owns the texture\n', '', 1)], {I}, '',
     'a surface whose storage was not made leaks the backend\'s texture'),
    ('b34b-2-transform-unguarded', 'batch 34b 2', [(DV, '\t\tconst HRESULT hr = guarded([&]() -> HRESULT {\n\t\t\tm_worldMatrices[state] = *matrix;\n\t\t\treturn D3D_OK;\n\t\t});',
        '\t\tm_worldMatrices[state] = *matrix;\n\t\tconst HRESULT hr = D3D_OK;', 1)], {I}, '', 'SetTransform of a world matrix lets std::bad_alloc out'),
    ('b34b-2-shader-invalidcall', 'batch 34b 2', [(DV, '\t\tif (!v.handle.valid())\n\t\t\treturn outOfMemory();', '\t\tif (!v.handle.valid())\n\t\t\treturn D3DERR_INVALIDCALL;', 1)], {I}, '',
     'a vertex shader the backend refuses answers D3DERR_INVALIDCALL'),
    ('b34b-2-shader-leaked', 'batch 34b 2', [(DV, '\t\tif (FAILED(hr))\n\t\t{\n\t\t\tm_backend->destroyShader(h);\n\t\t\treturn hr;\n\t\t}\n\t\t*handle = code;',
        '\t\tif (FAILED(hr))\n\t\t\treturn hr;\n\t\t*handle = code;', 1)], {I}, '', 'a vertex shader whose table entry failed leaks the backend\'s shader'),
    ('b34b-2-parts-unguarded', 'batch 34b 2', [(RS, '\treturn guarded([&]() -> HRESULT {\n\t\tSurface8 *s = surface(0, level);\n\t\ts->AddRef();\n\t\t*out = s;\n\t\treturn D3D_OK;\n\t});',
        '\tSurface8 *s = surface(0, level);\n\ts->AddRef();\n\t*out = s;\n\treturn D3D_OK;', 1)], {I}, '', 'the first GetSurfaceLevel lets std::bad_alloc out'),
    ('b34b-2-assemble-unguarded', 'batch 34b 2', [(AS, '\treturn d3d8shim::guarded([&]() -> HRESULT {\n\t\tconst std::string text(', '\treturn ([&]() -> HRESULT {\n\t\tconst std::string text(', 1),
        (AS, '\t\treturn D3D_OK;\n\t});\n}', '\t\treturn D3D_OK;\n\t})();\n}', 1)], {I}, '', 'D3DXAssembleShader lets std::bad_alloc out'),
    ('b34b-2-reset-depth-unguarded', 'batch 34b 2', [(DV, '\t\thr = guarded([&]() -> HRESULT {\n\t\t\tnewDepth = implicitSurface(', '\t\thr = ([&]() -> HRESULT {\n\t\t\tnewDepth = implicitSurface(', 1),
        (DV, 'D3DUSAGE_DEPTHSTENCIL, false);\n\t\t\treturn D3D_OK;\n\t\t});', 'D3DUSAGE_DEPTHSTENCIL, false);\n\t\t\treturn D3D_OK;\n\t\t})();', 1)], {I}, '',
     'Reset gaining a depth surface lets std::bad_alloc out'),
    ('b34b-4-release-before-erase', 'batch 34b 4', [(RS, '\t\t\tIUnknown *object = m_entries[i].object;\n\t\t\tm_entries.erase(',
        '\t\t\tIUnknown *object = m_entries[i].object;\n\t\t\tif (object)\n\t\t\t\tobject->Release();\n\t\t\tobject = nullptr;\n\t\t\tm_entries.erase(', 1)], {U}, '',
     'private data releases an object before its entry leaves the store'),
    ('b34b-4-clear-in-place', 'batch 34b 4', [(RS, '\tstd::vector<Entry> entries;\n\tentries.swap(m_entries);\n\tfor (Entry &e : entries)\n\t\tif (e.object)\n\t\t\te.object->Release();\n',
        '\tfor (Entry &e : m_entries)\n\t\tif (e.object)\n\t\t\te.object->Release();\n\tm_entries.clear();\n', 1)], set(), 'none',
     'clear() releases in place: reached only from the store\'s destructor, where an object re-entering the same store '
     'would call a resource under destruction (no API sequence reaches it); kept for the record'),
    ('b34b-5-fourcc-cast', 'batch 34b 5', [(DX, '\t\tif (fourcc <= uint32_t(D3DFMT_FORCE_DWORD))\n\t\t\timg.format = D3DFORMAT(fourcc);', '\t\timg.format = D3DFORMAT(fourcc);', 1)],
     {U}, 'asan', 'a .dds FourCC converted to D3DFORMAT unchecked (UBSan only)'),
    ('b34b-6-texaddress-class', 'batch 34b 6', [(AS, _two_lines_before(AS, '": texture address instructions read t registers"'), '', 1)], {U}, '',
     'ps.1.1 texture address sources of any class'),
    ('b34b-6-texaddress-order', 'batch 34b 6', [(AS, _two_lines_before(AS, 'must be numbered below the destination'), '', 1)], {U}, '',
     'ps.1.1 texture address sources numbered at or above the destination'),
    ('b34b-6-14-arith-t', 'batch 34b 6', [(AS, _two_lines_before(AS, 'ps.1.4 arithmetic does not read t registers'), '', 1)], {U}, '',
     'ps.1.4 arithmetic reading t registers'),
    ('b34b-6-texld-class', 'batch 34b 6', [(AS, '\t\t\t\tif (!tReg && !(rReg && op.opcode == D3DSIO_TEX))', '\t\t\t\tif (false)', 1)], {U}, '', 'ps.1.4 texld / texcrd of any class'),
    ('b34b-6-empty-mask', 'batch 34b 6', [(AS, _two_lines_before(AS, '"empty write mask in'), '', 1)], {U}, '', 'empty write masks'),
    ('b34b-6-phase2', 'batch 34b 6', [(AS, _two_lines_before(AS, '" in phase 1 (before phase)"'), '', 1)], {U}, '', 'phase-2-only operands in phase 1'),
    ('b34b-6-selectors-refused', 'batch 34b 6', [(AS, '\t\t\tif (!sw.empty() && sw.size() <= 4)', '\t\t\tif (sw.size() == 1 || sw.size() == 4)', 1)], {U}, '',
     'swizzles of one or four components only (the ps.1.4 selectors and vs.1.1\'s .xy refused)'),
    ('b34b-6-c-brackets', 'batch 34b 6', [(AS, "\t\tif (n.size() > 3 && n[0] == 'c' && n[1] == '[' && n.back() == ']')", '\t\tif (false)', 1)], {U}, '', 'c[n] refused'),
    ('b34b-7-no-cap', 'batch 34b 7', [(DV, '\treturn bytes > m_parent->config().maxResourceBytes;', '\treturn bytes > UINT64_MAX - 1 && m_parent;', 1)], {U}, '',
     'no per-resource cap'),
    ('b34b-7-no-share', 'batch 34b 7', [(BG, '\tif (percent == 0 || available == 0)\n\t\treturn ceiling;', '\tif (percent == 0 || available != 0)\n\t\treturn ceiling;', 1)], {U}, '',
     'the budget the ceiling whatever the available memory'),
    ('b34b-7-no-override', 'batch 34b 7', [(D3, '\tif (const char *env = std::getenv("RTS_D3D8_SHIM_BUDGET_MIB"))', '\tif (const char *env = nullptr)', 1)], {U}, '',
     'RTS_D3D8_SHIM_BUDGET_MIB ignored'),
    ('b34b-3-cube-max', 'batch 34b 3', [(DX, '\t\tw = h = std::min(w, h);', '\t\tw = h = std::max(w, h);', 1)], {U}, '', 'the cube edge the larger clamped size'),
    ('b34b-3-file-size-unchecked', 'batch 34b 3', [(DX, '\tif (!ec && size > limit)\n\t\treturn false;\n', '', 1)], {U}, '', 'a file over 512 MiB read up to the limit'),
]


def compile_unit(cc, src, obj, log):
    return rbm.run(cc + ['-c', src, '-o', obj], log, 900)


def build_backend(config, out):
    """The unmutated render backend, once."""
    d = os.path.join(out, 'backend')
    lib = os.path.join(d, 'backend.a')
    if os.path.exists(lib):
        return lib, None
    os.makedirs(d, exist_ok=True)
    cc = rbm.CONFIGS[config] + ['-ffp-contract=off', '-I' + os.path.join(rbm.LIB, 'Include'), '-I' + os.path.join(rbm.LIB, 'Source')]
    objs = []
    for u in rbm.UNITS:
        o = os.path.join(d, u + '.o')
        if compile_unit(cc, os.path.join(rbm.LIB, 'Source', u + '.cpp'), o, os.path.join(d, 'build-%s.log' % u)) != 0:
            return None, 'the backend does not build (%s, see %s)' % (u, d)
        objs.append(o)
    subprocess.run(['ar', 'rcs', lib] + objs, check=True)
    return lib, None


STB = None	# stb_truetype.h's directory (main())
FONTS = None	# the Liberation fonts' directory (main())


def shim_flags(config, d):
    return rbm.CONFIGS[config] + ['-std=c++20', '-ffp-contract=off', '-D_UNIX', '-DRTS_D3D8_SHIM_DEFAULT_BUDGET=' + BUDGET,
                                   '-I' + os.path.join(d, 'Include'), '-I' + os.path.join(rbm.LIB, 'Source'),
                                   '-I' + os.path.join(rbm.LIB, 'Include'), '-I' + os.path.join(REPO, 'Dependencies', 'Utility'),
                                   '-I' + STB]


def find_stb(given):
    if given:
        return given if os.path.exists(os.path.join(given, 'stb_truetype.h')) else None
    found = sorted(glob.glob(os.path.join(REPO, 'build', '*', '_deps', 'stb-src', 'stb_truetype.h')))
    return os.path.dirname(found[0]) if found else None


def find_fonts(given):
    for d in ([given] if given else FONT_DIRS):
        if all(os.path.exists(os.path.join(d, f)) for f in ('LiberationSans-Regular.ttf', 'LiberationSans-Bold.ttf',
                                                            'LiberationSerif-Regular.ttf', 'LiberationMono-Regular.ttf')):
            return d
    return None


def build_and_run(name, edits, config, out, backend, test=TEST):
    d = os.path.join(out, name)
    shutil.rmtree(d, ignore_errors=True)
    shutil.copytree(os.path.join(SHIM, 'Include'), os.path.join(d, 'Include'))
    shutil.copytree(os.path.join(SHIM, 'Source'), os.path.join(d, 'Source'))
    for rel, old, new, count in edits:
        p = os.path.join(d, rel)
        with open(p) as f:
            s = f.read()
        if s.count(old) != count:
            return {'error': '%s: the pattern occurs %d times, not %d (the source changed: update the mutant)' % (rel, s.count(old), count)}
        with open(p, 'w') as f:
            f.write(s.replace(old, new))
    cc = shim_flags(config, d)
    objs = []
    for u in UNITS:
        o = os.path.join(d, u + '.o')
        if compile_unit(cc, os.path.join(d, 'Source', u + '.cpp'), o, os.path.join(d, 'build-%s.log' % u)) != 0:
            return {'error': 'the shim does not build (%s, see %s)' % (u, d)}
        objs.append(o)
    exe = os.path.join(d, 't_shim')
    if rbm.run(cc + [test] + TEST_EXTRA + objs + [backend, '-ldl', '-o', exe], os.path.join(d, 'build-test.log'), 900) != 0:
        return {'error': 'the test does not build (see %s)' % d}
    win32 = os.path.join(d, 't_win32')
    if rbm.run(cc + [WIN32_TEST] + objs + [backend, '-ldl', '-o', win32], os.path.join(d, 'build-win32.log'), 900) != 0:
        return {'error': 'the Win32 test does not build (see %s)' % d}
    ttf = os.path.join(d, 't_ttf')
    if rbm.run(cc + [TTF_TEST] + objs + [backend, '-ldl', '-o', ttf], os.path.join(d, 'build-ttf.log'), 900) != 0:
        return {'error': 'the TrueType test does not build (see %s)' % d}
    avi = os.path.join(d, 'win32-files')
    os.makedirs(avi, exist_ok=True)
    result = {}
    log = os.path.join(d, W + '.log')
    start = time.time()
    rc = rbm.run([win32, avi], log, 600, cwd=d)
    why = rbm.first_failure(log)
    result[W] = {'killed': rc != 0 or bool(why), 'rc': rc, 'why': why or ('exit %s' % rc), 'seconds': time.time() - start}
    scratch = os.path.join(d, 'ttf-files')
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(scratch)
    log = os.path.join(d, T + '.log')
    start = time.time()
    rc = rbm.run([ttf, FONTS, scratch], log, 600, cwd=d)
    why = rbm.first_failure(log)
    result[T] = {'killed': rc != 0 or bool(why), 'rc': rc, 'why': why or ('exit %s' % rc), 'seconds': time.time() - start}
    for mode, args in ((U, ['--unit']), (C, ['--composite', '--golden', GOLDEN]), (R, ['--wrapper']), (I, ['--inject'])):
        log = os.path.join(d, mode + '.log')
        start = time.time()
        # (The injection's font scenarios over the Liberation fonts, as ctest runs them.)
        rc = rbm.run((['env', 'RTS_NATIVE_FONT_DIR=' + FONTS] if mode == I else []) + [exe] + args, log, 600, cwd=d)
        why = rbm.first_failure(log)
        result[mode] = {'killed': rc != 0 or bool(why), 'rc': rc, 'why': why or ('exit %s' % rc), 'seconds': time.time() - start}
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--config', choices=sorted(rbm.CONFIGS), default='asan')
    ap.add_argument('--out')
    ap.add_argument('-j', type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument('--only')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--test', default=TEST, help='the test source to build (default: Tests/Native/d3d8_shim.cpp)')
    ap.add_argument('--stb', help="stb_truetype.h's directory (default: a build tree's _deps/stb-src)")
    ap.add_argument('--fonts', help='the Liberation fonts (default: the usual directories)')
    a = ap.parse_args()
    if a.list:
        for name, origin, _, killers, needs, why in MUTANTS:
            print('%-34s %-14s expected: %-24s %s%s' % (name, origin, '+'.join(sorted(killers)) or 'survives', why,
                                                       ' [needs a sanitizer]' if needs == 'asan' else ''))
        return 0
    if a.check:
        bad = 0
        for name, _, edits, _, _, _ in MUTANTS:
            for rel, old, _, count in edits:
                n = _src(rel).count(old)
                if n != count:
                    print('%s: %s: the pattern occurs %d times, not %d' % (name, rel, n, count))
                    bad += 1
        names = [m[0] for m in MUTANTS]
        dup = sorted({n for n in names if names.count(n) > 1})
        if dup:
            print('duplicate names: ' + ' '.join(dup))
        print('d3d8_shim_mutants: %d mutants, %d pattern(s) wrong' % (len(MUTANTS), bad + len(dup)))
        return 1 if bad or dup else 0
    out = os.path.abspath(a.out or os.path.join(REPO, 'build', 'd3d8-shim-mutants-' + a.config))
    if not out.startswith(os.path.join(REPO, 'build') + os.sep) and not out.startswith('/var/tmp/'):
        print('d3d8_shim_mutants: --out must lie under build/ or /var/tmp (scratch)')
        return 2
    os.makedirs(out, exist_ok=True)
    global STB, FONTS
    STB, FONTS = find_stb(a.stb), find_fonts(a.fonts)
    if not STB or not FONTS:
        print('d3d8_shim_mutants: FAIL: no %s (--stb / --fonts)' % ('stb_truetype.h' if not STB else 'Liberation fonts'))
        return 1
    backend, err = build_backend(a.config, out)
    if err:
        print('d3d8_shim_mutants: FAIL: ' + err)
        return 1
    chosen = [m for m in MUTANTS if not a.only or m[0] in a.only.split(',')]
    jobs = [('base', [], set(), '', 'the unmutated shim')] + [(m[0], m[2], m[3], m[4], m[5]) for m in chosen]
    with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        results = dict(zip([j[0] for j in jobs], pool.map(lambda j: build_and_run(j[0], j[1], a.config, out, backend, os.path.abspath(a.test)), jobs)))
    modes = MODES
    status = 0
    print('| Mutant | Expected | unit | composite | wrapper | inject | win32 | ttf | Verdict |')
    print('| --- | --- | --- | --- | --- | --- | --- | --- | --- |')
    for name, _, killers, needs, why in jobs:
        r = results[name]
        if 'error' in r:
            print('| %s | | | | | | | | ERROR: %s |' % (name, r['error']))
            status = 1
            continue
        cell = lambda t: ('killed: %s' % r[t]['why'][:70]) if r[t]['killed'] else 'passed'
        actual = {t for t in modes if r[t]['killed']}
        if name == 'base':
            verdict = 'ok' if not actual else 'FAIL: the unmutated shim fails'
        elif needs == 'asan' and a.config == 'o2':
            verdict = 'n/a at -O2 (killed only by a sanitizer)' if not actual else 'ok'
        elif needs == 'none':
            verdict = 'survives, as documented' if not actual else 'ok (killed although documented as equivalent: update the table)'
        elif not actual:
            verdict = 'FAIL: survived'
        elif not killers <= actual:
            verdict = 'FAIL: not killed by %s' % '+'.join(sorted(killers - actual))
        else:
            verdict = 'ok'
        if verdict.startswith('FAIL'):
            status = 1
        print('| %s | %s | %s | %s | %s | %s | %s | %s | %s |' % (name, '+'.join(sorted(killers)) or ('survives' if name != 'base' else 'passes'),
                                                                 cell(U), cell(C), cell(R), cell(I), cell(W), cell(T), verdict))
    print('d3d8_shim_mutants: %s (%s, %d mutants, logs in %s)' % ('PASS' if status == 0 else 'FAIL', a.config, len(chosen), out))
    return status


if __name__ == '__main__':
    sys.exit(main())
