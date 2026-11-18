#!/usr/bin/env python3
"""Mutation check of the D3D8 shim's tests (docs/headless-milestone.md, batch 34).

Each mutant is one small change to a copy of Core/Libraries/Source/RenderBackend/
D3D8Shim (the source tree is never written): the kinds of mutant the batch 33
review found surviving, and each batch 34 fix reverted alone. The render
backend is built once, unmutated; for every mutant the shim's units and
native_d3d8_shim_test are built in a scratch directory and the test runs in
its three modes (--unit, --composite, --wrapper), and native_d3d8_shim_win32's
program (d3d8_shim_win32.cpp, batch 35: the 'win32' mode); a mutant is killed when a mode
fails (a FAIL line, a sanitizer report, a nonzero exit, a crash or a timeout).
The table names the modes expected to kill each one; the run fails when a
mutant survives, when an expected mode does not kill it, or when the unmutated
copy does not pass. Mutants marked 'none' are equivalent (no test can tell
them apart: the table says why) and are expected to survive.

    python3 -I Tests/Native/tools/d3d8_shim_mutants.py [--config asan|clang|o2] [--out DIR] [-j N]
        [--only NAME[,NAME...]] [--list] [--test FILE]

--config and the scratch rules are render_backend_mutants.py's (whose build
and run helpers this reuses): asan (GCC ASan+UBSan -O1, the default), clang,
or o2 (mutants marked asan are then not applicable). --out defaults to
build/d3d8-shim-mutants-CONFIG under the repository. HOME and TMPDIR are the
caller's: set them to scratch directories before running.
"""

import argparse
import concurrent.futures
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
GOLDEN = rbm.GOLDEN
UNITS = ['Direct3D8', 'Device8', 'Resources8', 'Formats', 'D3DX8', 'D3DXAssemble', 'Win32', 'WinUser', 'WinGdi', 'BitmapFont', 'Vfw']
WIN32_TEST = os.path.join(rbm.TESTS, 'd3d8_shim_win32.cpp')
BUDGET = '12884901888ull'	# RTS_D3D8_SHIM_DEFAULT_BUDGET (Tests/Native/render_backend.cmake)

DV = 'Source/Device8.cpp'
RS = 'Source/Resources8.cpp'
DX = 'Source/D3DX8.cpp'
AS = 'Source/D3DXAssemble.cpp'
D3 = 'Source/Direct3D8.cpp'
FM = 'Source/Formats.cpp'
WB = 'Include/D3D8Shim/WinBase.h'
SH = 'Include/D3D8Shim/Shim.h'
WU = 'Source/WinUser.cpp'
WG = 'Source/WinGdi.cpp'
BF = 'Source/BitmapFont.cpp'
VF = 'Source/Vfw.cpp'
W32 = 'Source/Win32.cpp'

U, C, R, W = 'unit', 'composite', 'wrapper', 'win32'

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
    ('b34-a1-release-first', 'batch 34 A1', [(RS, '\t\te.object->AddRef();\n\t}\n\tfree(guid);\n', '\t\tfree(guid);\n\t\te.object->AddRef();\n\t}\n', 1)],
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
    ('b34-a4-exception-escapes', 'batch 34 A4', [(DX, '\tcatch (const std::bad_alloc &)\n\t{\n\t\treturn E_OUTOFMEMORY;\n\t}\n',
        '\tcatch (const std::bad_alloc &)\n\t{\n\t\tthrow;\n\t}\n', 1)], {U}, '', 'std::bad_alloc leaves D3DX'),
    ('b34-a4-locked-on-failure', 'batch 34 A4', [(DX, '\tw = desc.Width, h = desc.Height;\n\tout.resize(size_t(w) * h);\n\tD3DLOCKED_RECT lr;\n'
        '\tif (FAILED(s->LockRect(&lr, nullptr, D3DLOCK_READONLY)))\n\t\treturn D3DERR_INVALIDCALL;\n',
        '\tw = desc.Width, h = desc.Height;\n\tD3DLOCKED_RECT lr;\n\tif (FAILED(s->LockRect(&lr, nullptr, D3DLOCK_READONLY)))\n'
        '\t\treturn D3DERR_INVALIDCALL;\n\tout.resize(size_t(w) * h);\n', 1)], {U}, '', 'a failed allocation leaves the level locked'),
    ('b34-a4-no-length-error', 'batch 34 A4', [(DX, '\tcatch (const std::length_error &)\n\t{\n\t\treturn E_OUTOFMEMORY;\n\t}\n', '', 1)], set(), 'none',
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
    ('b34-f4-small-budget', 'batch 34 F4', [(SH, 'uint64_t softwareBudget = uint64_t(12) << 30;', 'uint64_t softwareBudget = uint64_t(1) << 30;', 1)],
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
    ('w07-iconic', 'batch 35', [(WU, '\t// No native window here is minimized (the platform layer\'s would say).\n\treturn FALSE;',
        '\treturn TRUE;', 1)], {W}, '', 'IsIconic answers TRUE'),
    ('g01-glyph-row-offset', 'batch 35', [(WG, 'y + (1 + row) * f.scaleY + dy', 'y + row * f.scaleY + dy', 1)], {W}, '', 'no leading row above the glyph'),
    ('g02-no-opaque-rect', 'batch 35', [(WG, '\tif ((options & ETO_OPAQUE) && rect)\n', '\tif (false)\n', 1)], {W}, '', 'ETO_OPAQUE does not fill'),
    ('g03-transparent-ignored', 'batch 35', [(WG, '\tif (d->bkMode == OPAQUE && count > 0)\n', '\tif (count > 0)\n', 1)], {W}, '',
     'TRANSPARENT fills the cell box'),
    ('g04-clip-ignored', 'batch 35', [(WG, 'const RECT *clip = (options & ETO_CLIPPED) && rect ? rect : nullptr;', 'const RECT *clip = nullptr;', 1)],
     {W}, '', 'ETO_CLIPPED ignored'),
    ('g05-rgb-not-bgr', 'batch 35', [(WG, '\tp[2] = uint8_t(color);			// red', '\tp[2] = uint8_t(color >> 16);			// red', 1)], {W}, '',
     'red written as blue'),
    ('g06-delete-selected', 'batch 35', [(WG, '\tif (selectedAnywhere(o))\n\t\treturn FALSE;\n', '', 1)], {W}, '', 'a selected object is deleted'),
    ('g07-bold-no-column', 'batch 35', [(WG, 'f->bold = f->weight >= FW_SEMIBOLD ? 1 : 0;', 'f->bold = 0;', 1)], {W}, '', 'bold adds no column'),
    ('g08-no-leading', 'batch 35', [(WG, 'LONG height() const { return 10 * scaleY; }', 'LONG height() const { return 9 * scaleY; }', 1)], {W}, '',
     'the cell has no leading row'),
    ('g09-gamma-not-kept', 'batch 35', [(WG, '\tstd::memcpy(g_gamma, ramp, sizeof(g_gamma));\n', '', 1)], {W}, '', 'SetDeviceGammaRamp keeps nothing'),
    ('g10-extent-ascent', 'batch 35', [(WG, 'size->cy = d->font->height();', 'size->cy = d->font->ascent();', 1)], {W}, '', 'the extent is the ascent'),
    ('g11-width-ignored', 'batch 35', [(WG, 'f->scaleX = width > 0 ? roundedScale(width, 6) : f->scaleY;', 'f->scaleX = f->scaleY;', 1)], {W}, '',
     'the width asked for ignored'),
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
    ('g12-bold-not-drawn', 'batch 35b', [(WG, 'dx < f.scaleX + f.bold;', 'dx < f.scaleX;', 1)], {W}, '', 'bold advances but draws no extra column'),
    ('g13-bottom-up-as-top-down', 'batch 35b', [(WG, 'const int row = b.topDown ? y : b.height - 1 - y;', 'const int row = y;', 1)], {W}, '',
     'a bottom-up section written top-down'),
    ('g14-alpha-untouched', 'batch 35b', [(WG, '\tif (b.bitCount == 32)\n\t\tp[3] = 0;\n', '', 1)], {W}, '', "a 32-bit section's fourth byte left as it was"),
    ('g15-positive-height-as-character', 'batch 35b', [(WG, 'roundedScale(height, 10)', 'roundedScale(height, 9)', 1)], {W}, '',
     "a positive height taken as the character's (9 rows)"),
    ('g16-opaque-box-taller', 'batch 35b', [(WG, 'y + f.height() };', 'y + f.height() + f.scaleY };', 1)], {W}, '', 'the OPAQUE box one row taller'),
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


def shim_flags(config, d):
    return rbm.CONFIGS[config] + ['-std=c++20', '-ffp-contract=off', '-D_UNIX', '-DRTS_D3D8_SHIM_DEFAULT_BUDGET=' + BUDGET,
                                   '-I' + os.path.join(d, 'Include'), '-I' + os.path.join(rbm.LIB, 'Source'),
                                   '-I' + os.path.join(rbm.LIB, 'Include'), '-I' + os.path.join(REPO, 'Dependencies', 'Utility')]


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
    if rbm.run(cc + [test] + objs + [backend, '-ldl', '-o', exe], os.path.join(d, 'build-test.log'), 900) != 0:
        return {'error': 'the test does not build (see %s)' % d}
    win32 = os.path.join(d, 't_win32')
    if rbm.run(cc + [WIN32_TEST] + objs + [backend, '-ldl', '-o', win32], os.path.join(d, 'build-win32.log'), 900) != 0:
        return {'error': 'the Win32 test does not build (see %s)' % d}
    avi = os.path.join(d, 'win32-files')
    os.makedirs(avi, exist_ok=True)
    result = {}
    log = os.path.join(d, W + '.log')
    start = time.time()
    rc = rbm.run([win32, avi], log, 600, cwd=d)
    why = rbm.first_failure(log)
    result[W] = {'killed': rc != 0 or bool(why), 'rc': rc, 'why': why or ('exit %s' % rc), 'seconds': time.time() - start}
    for mode, args in ((U, ['--unit']), (C, ['--composite', '--golden', GOLDEN]), (R, ['--wrapper'])):
        log = os.path.join(d, mode + '.log')
        start = time.time()
        rc = rbm.run([exe] + args, log, 600, cwd=d)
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
    ap.add_argument('--test', default=TEST, help='the test source to build (default: Tests/Native/d3d8_shim.cpp)')
    a = ap.parse_args()
    if a.list:
        for name, origin, _, killers, needs, why in MUTANTS:
            print('%-34s %-14s expected: %-24s %s%s' % (name, origin, '+'.join(sorted(killers)) or 'survives', why,
                                                       ' [needs a sanitizer]' if needs == 'asan' else ''))
        return 0
    out = os.path.abspath(a.out or os.path.join(REPO, 'build', 'd3d8-shim-mutants-' + a.config))
    if not out.startswith(os.path.join(REPO, 'build') + os.sep) and not out.startswith('/var/tmp/'):
        print('d3d8_shim_mutants: --out must lie under build/ or /var/tmp (scratch)')
        return 2
    os.makedirs(out, exist_ok=True)
    backend, err = build_backend(a.config, out)
    if err:
        print('d3d8_shim_mutants: FAIL: ' + err)
        return 1
    chosen = [m for m in MUTANTS if not a.only or m[0] in a.only.split(',')]
    jobs = [('base', [], set(), '', 'the unmutated shim')] + [(m[0], m[2], m[3], m[4], m[5]) for m in chosen]
    with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        results = dict(zip([j[0] for j in jobs], pool.map(lambda j: build_and_run(j[0], j[1], a.config, out, backend, os.path.abspath(a.test)), jobs)))
    modes = (U, C, R, W)
    status = 0
    print('| Mutant | Expected | unit | composite | wrapper | win32 | Verdict |')
    print('| --- | --- | --- | --- | --- | --- | --- |')
    for name, _, killers, needs, why in jobs:
        r = results[name]
        if 'error' in r:
            print('| %s | | | | | | ERROR: %s |' % (name, r['error']))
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
        print('| %s | %s | %s | %s | %s | %s | %s |' % (name, '+'.join(sorted(killers)) or ('survives' if name != 'base' else 'passes'),
                                                       cell(U), cell(C), cell(R), cell(W), verdict))
    print('d3d8_shim_mutants: %s (%s, %d mutants, logs in %s)' % ('PASS' if status == 0 else 'FAIL', a.config, len(chosen), out))
    return status


if __name__ == '__main__':
    sys.exit(main())
