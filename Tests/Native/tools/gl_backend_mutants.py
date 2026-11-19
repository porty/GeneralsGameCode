#!/usr/bin/env python3
"""Mutation check of the OpenGL backend's tests (docs/headless-milestone.md, batch 36b).

Each mutant is one small change to a copy of Core/Libraries/Source/RenderBackend/
GL/Source (the source tree is never written): the device (GLDevice.cpp) and the
program generator (GLShaderGen.cpp). What the table covers, and what it does
not: it is a fixed list, not a generated sample, so passing says that these
mutants are killed, not that the tests kill every change. It holds (1) the
kinds of mutant Fable 5.2's review of batch 36 found surviving ('fable36': its
96 generator/device mutants left 21 alive, 3 of them equivalent; the 18 real
ones are here by kind, with the patterns of the current source), (2) each
batch 36b fix reverted alone ('36b ...'), and (3) mutants of the generator's
and the device's other decisions ('gl': operations and arguments, blending,
depth, stencil, culling, lighting, fog, coordinates, sampling, transfers,
attributes). Not covered: generated operator mutants (every comparison, every
constant), the entry point table (GLApi.cpp), the software device
(render_backend_mutants.py), the shim (d3d8_shim_mutants.py).

The render backend (the software device: the reference) is built once,
unmutated; for every mutant the GL units and native_render_backend_gl_test
(render_backend_gl.cpp) are built in a scratch directory and the test runs
with its default arguments (every scene against the software device, the
GL-only checks, 12 lockstep seeds, the transfers, the program names, the
context loss, the cross-thread lock, the window) on llvmpipe through SDL's
offscreen driver; a mutant is killed when the test fails (a FAIL line, a
sanitizer report, a nonzero exit, a crash or a timeout). The run fails when a
mutant survives, when the unmutated copy does not pass, or when a mutant
documented as equivalent ('none') is killed (update the table). Mutants
marked 'none' are equivalent on llvmpipe (no test there can tell them apart:
the table says why) and are expected to survive.

    python3 -I Tests/Native/tools/gl_backend_mutants.py [--config asan|clang|o2] [--out DIR] [-j N]
        [--only NAME[,NAME...]] [--list] [--check]

--check only verifies that every mutant's pattern occurs as often as the
table says in the current source (no build). --config and the scratch rules
are render_backend_mutants.py's (whose build and run helpers this reuses).
--out defaults to build/gl-backend-mutants-CONFIG under the repository. HOME,
TMPDIR and XDG_RUNTIME_DIR are the caller's: set them to scratch directories
before running. -j defaults to 4 (each test also runs llvmpipe's threads).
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
GLDIR = os.path.join(rbm.LIB, 'GL')
TEST = os.path.join(rbm.TESTS, 'render_backend_gl.cpp')
LSAN = os.path.join(rbm.TESTS, 'Data', 'render_backend_gl.lsan.supp')
UNITS = ['GLApi', 'GLDevice', 'GLShaderGen']

GD = 'Source/GLDevice.cpp'
SG = 'Source/GLShaderGen.cpp'

# name: (origin, [(file, old, new, count)], needs, why)
#   count: occurrences OLD must have (all are replaced); needs: '' (the test
#   must kill it), 'asan' (only a sanitizer sees it), 'none' (equivalent on
#   llvmpipe: expected to survive).
MUTANTS = [
    # --- The kinds Fable 5.2 found surviving (batch 36 review) ----------------
    ('f01-depth-range-ignored', 'fable36', [(GD, 'm_gl.DepthRange(m_viewport.minZ, m_viewport.maxZ);', 'm_gl.DepthRange(0.0, 1.0);', 1)], '',
     'a viewport\'s own depth range ignored'),
    ('f02-depth-range-collapsed', 'fable36', [(GD, 'm_gl.DepthRange(m_viewport.minZ, m_viewport.maxZ);', 'm_gl.DepthRange(m_viewport.minZ, m_viewport.minZ);', 1)], '',
     'a viewport\'s depth range collapsed to its minimum'),
    ('f03-stencil-fail-zfail-swapped', 'fable36', [(GD, 'm_gl.StencilOp(glStencilOp(m_rs[RS_STENCILFAIL]), glStencilOp(m_rs[RS_STENCILZFAIL]),',
        'm_gl.StencilOp(glStencilOp(m_rs[RS_STENCILZFAIL]), glStencilOp(m_rs[RS_STENCILFAIL]),', 1)], '', 'STENCILFAIL and STENCILZFAIL swapped'),
    ('f04-stencil-mask-ignored', 'fable36', [(GD, 'GLint(m_rs[RS_STENCILREF] & 0xff), m_rs[RS_STENCILMASK] & 0xff);',
        'GLint(m_rs[RS_STENCILREF] & 0xff), 0xffu);', 1)], '', 'STENCILMASK ignored'),
    ('f05-stencil-clear-write-mask', 'fable36', [(GD, '\tm_gl.StencilMask(0xff);\n\tm_gl.ClearColor(', '\tm_gl.StencilMask(m_rs[RS_STENCILWRITEMASK] & 0xff);\n\tm_gl.ClearColor(', 1)], '',
     'a stencil clear masked by STENCILWRITEMASK (D3D8 and Wine clear every bit)'),
    ('f06-clip-planes-eye-space', 'fable36', [(SG, 'o.line(" vec3 world = (u_world * pos).xyz;");', 'o.line(" vec3 world = eye;");', 1)], '',
     'clip planes in eye space, not world space'),
    ('f07-border-red-blue-swapped', 'fable36', [(GD, '\t\t\tcolorFromArgb(ts[TSS_BORDERCOLOR], border);\n',
        '\t\t\tcolorFromArgb(ts[TSS_BORDERCOLOR], border);\n\t\t\tstd::swap(border[0], border[2]);\n', 1)], '', 'the border colour\'s red and blue swapped'),
    ('f08-alpha-test-truncates', 'fable36', [(SG, 'floor(clamp(color.a, 0.0, 1.0) * 255.0 + 0.5)', 'floor(clamp(color.a, 0.0, 1.0) * 255.0)', 1)], '',
     'the alpha test on the truncated 8-bit alpha'),
    ('f09-zbias-scale-small', 'fable36', [(GD, 'double(m_rs[RS_ZBIAS]) * 256.0 / 16777215.0', 'double(m_rs[RS_ZBIAS]) * 16.0 / 16777215.0', 1)], '',
     'ZBIAS 16 times too small'),
    ('f10-zbias-scale-large', 'fable36', [(GD, 'double(m_rs[RS_ZBIAS]) * 256.0 / 16777215.0', 'double(m_rs[RS_ZBIAS]) * 4096.0 / 16777215.0', 1)], '',
     'ZBIAS 16 times too large'),
    ('f11-pointscale-ignored', 'fable36', [(SG, 'if (k.pointScale && !k.pretransformed)', 'if (false && k.pointScale && !k.pretransformed)', 1)], '',
     'POINTSCALEENABLE ignored'),
    ('f12-pointsize-min-ignored', 'fable36', [(SG, 'gl_PointSize = clamp(size, u_point.y, u_point.z);', 'gl_PointSize = min(size, u_point.z);', 1)], '',
     'POINTSIZE_MIN ignored'),
    ('f13-fvf-psize-ignored', 'fable36', [(SG, 'hasPsize ? "a_psize" : "u_point.x"', 'false ? "a_psize" : "u_point.x"', 1)], '',
     'the FVF\'s per-vertex point size ignored'),
    ('f14-blendcurrentalpha-diffuse', 'fable36', [(SG, 'case TOP_BLENDCURRENTALPHA: return blend("current.a");', 'case TOP_BLENDCURRENTALPHA: return blend("diffuse.a");', 1)], '',
     'BLENDCURRENTALPHA weighting by the diffuse alpha'),
    ('f15-dot3-alpha-not-replicated', 'fable36', [(SG, 'if (st.colorOp == TOP_DOTPRODUCT3)\n\t\t\to.line("  result.a = result.r;");',
        'if (false)\n\t\t\to.line("  result.a = result.r;");', 1)], '', 'DOTPRODUCT3 not replicated into the alpha'),
    ('f16-alpha-disable-diffuse', 'fable36', [(SG, 'o.line("  result.a = current.a;");', 'o.line("  result.a = diffuse.a;");', 1)], '',
     'an alpha DISABLE stage passing the diffuse alpha instead of CURRENT\'s'),
    ('f17-scissor-origin', 'fable36', [(GD, 'm_gl.Scissor(vr[0], vr[1], std::max(0, vr[2] - vr[0]), std::max(0, vr[3] - vr[1]));',
        'm_gl.Scissor(0, 0, std::max(0, vr[2] - vr[0]), std::max(0, vr[3] - vr[1]));', 1)], '', 'the viewport\'s scissor at the target\'s origin'),
    ('f18-pretransformed-depth-clipped', 'fable36', [(GD, 'm_gl.Enable(GL_DEPTH_CLAMP);', 'm_gl.Disable(GL_DEPTH_CLAMP);', 1)], '',
     'pretransformed depth clipped, not clamped'),
    ('f19-upload-while-locked', 'fable36', [(GD, 'if (lv.cpuDirty && !lv.locked)', 'if (lv.cpuDirty)', 1)], '',
     'a locked level uploaded while another thread may write it'),
    ('f20-specular-power0-skipped', 'fable36', [(SG, 'o.line("   if (ndotl > 0.0) {");', 'o.line("   if (ndotl > 0.0 && u_power > 0.0) {");', 1)], '',
     'no specular at a material power of 0'),
    # --- The batch 36b fixes, each reverted alone ------------------------------
    ('b36b-f1-level-additive', '36b F1', [(SG, '", max(lod, u_base[" + ss + "]))"', '", lod + u_base[" + ss + "])"', 1)], '',
     'MAXMIPLEVEL / SetLOD added to the level'),
    ('b36b-f1-magnified-at-zero', '36b F1', [(SG, '"  vec4 texel = lod <= u_base[%u] ?', '"  vec4 texel = lod <= 0.0 * u_base[%u] ?', 1)], '',
     'magnification decided against level 0, not the base'),
    ('b36b-f1-no-mag-split', '36b F1', [(GD, 'st.filter |= glsl::FILTER_MAG_SPLIT;', '(void)0;', 1)], '',
     'magnified pixels through the minification kernel'),
    ('b36b-f1-nomip-takes-maxmip', '36b F1', [(GD, 'return m_tss[s][TSS_MIPFILTER] == TEXF_NONE ? std::min(last, t.lod) :',
        'return false ? std::min(last, t.lod) :', 1)], '', 'MAXMIPLEVEL applied without a mip filter (Wine ignores it)'),
    ('b36b-f1-nomip-unclamped', '36b F1', [(GD, 'minLod = maxLod = float(base);', 'minLod = -1000.0f, maxLod = 1000.0f;', 1)], '',
     'without a mip filter at a base above 0, the computed level taken'),
    ('b36b-f1-cube-scale', '36b F1', [(SG, 'float fs = ma > 0.0 ? 0.5 / ma : 0.0;', 'float fs = 0.5;', 1)], '',
     'a cube map\'s derivatives not scaled by the major axis'),
    ('b36b-f1-volume-flat', '36b F1', [(SG, 'vec2 rxy = vec2(length(dcx.xyz * u_texSize[%u]), length(dcy.xyz * u_texSize[%u]));',
        'vec2 rxy = vec2(length(dcx.xy * u_texSize[%u].xy), length(dcy.xy * u_texSize[%u].xy));', 1)], '', 'a volume\'s level without its depth'),
    ('b36b-f2-normalize-lit-only', '36b F2', [(GD, 'k.normalize = !pre && m_rs[RS_NORMALIZENORMALS] != 0;', 'k.normalize = k.lighting && m_rs[RS_NORMALIZENORMALS] != 0;', 1)], '',
     'NORMALIZENORMALS only with lighting'),
    ('b36b-f4-discard-region-unread', '36b F4', [(GD, 'if ((flags & LOCK_DISCARD) && whole)', 'if (flags & LOCK_DISCARD)', 1)], '',
     'a DISCARD lock of a region skips the read-back'),
    ('b36b-f5-locked-ranges-not-drawn', '36b F5', [(GD, 'if (!flushBuffer(*vb, true) || !flushBuffer(*ib, true))', 'if (!flushBuffer(*vb, false) || !flushBuffer(*ib, false))', 1)], '',
     'an indexed draw with locks outstanding draws GL\'s stale copy'),
    ('b36b-f5-snapshot-not-drawn', '36b F5', [(GD, '\t\tif (!snapshot.empty())\n\t\t{\n\t\t\t// GL draws', '\t\tif (false)\n\t\t{\n\t\t\t// GL draws', 1)], '',
     'the checked copy of the indices not given to GL: GL then draws the locked range uploaded from the same bytes a moment later '
     '(timing-dependent: only a writer between the two reads tells them apart; batch 36b listed it as equivalent; killed since 36c by '
     'the test-only betweenIndexReadsForTest hook, which rewrites the locked indices there)'),
    ('b36b-a1-upload-under-lock', '36b A1', [(GD, '\tif (b->locks == 0)\n\t\tflushBuffer(*b, false);', '\tflushBuffer(*b, false);', 1)], '',
     'an unlock uploads while another lock is outstanding'),
    ('b36b-a4-upload-failure-forgotten', '36b A4', [(GD, '\tif (!transferDone(mark, "texture upload"))\n\t\treturn false;', '\ttransferDone(mark, "texture upload");', 1)], '',
     'a refused texture upload counted as done'),
    ('b36b-a4-readback-failure-forgotten', '36b A4', [(GD, '\tif (!transferDone(mark, "read-back"))\n\t\treturn false;', '\ttransferDone(mark, "read-back");', 1)], '',
     'a refused read-back counted as done'),
    ('b36b-a4-buffer-failure-forgotten', '36b A4', [(GD, '\tif (!transferDone(mark, "buffer upload"))\n\t\treturn false;', '\ttransferDone(mark, "buffer upload");', 1)], '',
     'a refused buffer upload counted as done'),
    ('b36b-f6-point-nudge', '36b F6', [(SG, 'return k.points ? " - 0.03125" : "";', 'return k.points ? "" : "";', 1)], 'none',
     'points not moved 1/32 up-left: llvmpipe and NVIDIA place even-sized points the same either way (radeonsi does not: '
     'testGLOnly fails there with --any-driver)'),
    ('b36b-f8-shaders-attached', '36b F8', [(GD, '\t\t\t\t\tif (prog)\n\t\t\t\t\t\tgl.DetachShader(prog, *s);\n', '', 1)], '',
     'shaders deleted while attached (alive with their program)'),
    ('b36b-f8-program-leaked', '36b F8', [(GD, '\t\t\tif (prog)\n\t\t\t\tgl.DeleteProgram(prog);\n\t\t}\n\t} names{ m_gl };', '\t\t}\n\t} names{ m_gl };', 1)], '',
     'a program whose cache entry failed left alive'),
    ('b36b-f8-failed-draws-uncounted', '36b F8', [(GD, '\t\t++m_stats.failedProgramDraws;\n', '', 1)], '', 'a failed program\'s draws not counted'),
    ('b36b-cube-wraps', '36b cube', [(GD, 'cube ? GL_CLAMP_TO_EDGE :', 'false ? GL_CLAMP_TO_EDGE :', 3)], 'none',
     'cube faces wrapped by ADDRESSU / ADDRESSV (Wine clamps D3D8 cube maps): llvmpipe clamps a non-seamless cube face whatever the '
     'wrap modes (the software device\'s WRAP was the difference the clamp check found)'),
    ('b36b-recover-no-rebuild', '36b F9', [(GD, '\t\t\tif (!allocateGL(*t))\n\t\t\t\treturn fail("a texture");\n\t\t\tfor (Level &lv : t->levels)', '\t\t\tfor (Level &lv : t->levels)', 1)], '',
     'a recovered context without the textures\' GL objects'),
    ('b36b-status-ok-when-lost', '36b F9', [(GD, 'return m_lost ? STATUS_NOT_RESET : STATUS_OK;', 'return STATUS_OK;', 1)], '', 'status() OK on a lost context'),
    # --- The review of batch 36b (Fable 5.2, Astra): its surviving mutants ----
    ('r36b-x01-aniso-minlod-base', 'review 36b', [(GD, 'minLod = std::max(minLod, float(base));', '(void)0;', 1)], '',
     'an anisotropic stage\'s textureGrad level not clamped to MAXMIPLEVEL / SetLOD'),
    ('r36b-x02-aniso-bias-zero', 'review 36b', [(GD, 'aniso ? asFloat(ts[TSS_MIPMAPLODBIAS]) : 0.0f', '0.0f', 1)], '',
     'MIPMAPLODBIAS ignored on an anisotropic stage'),
    ('r36b-x03-recover-gpudirty-kept', 'review 36b', [(GD, 'lv.gpuDirty = false, lv.cpuDirty = true;', 'lv.cpuDirty = true;', 1)], '',
     'a recovery keeps a render target\'s GL-newer flag (reads back the new, empty GL texture)'),
    ('r36b-x08-index-upload-failure-forgotten', 'review 36b', [(GD, '\t\t\tif (!transferDone(mark, "index upload"))\n\t\t\t\treturn;',
        '\t\t\ttransferDone(mark, "index upload");', 1)], '', 'a refused upload of the indices\' checked copy drawn anyway'),
    ('r36b-x13-base-not-clamped-to-last', 'review 36b', [(GD, ': std::min(last, std::max(t.lod, m_tss[s][TSS_MAXMIPLEVEL]));',
        ': std::max(t.lod, m_tss[s][TSS_MAXMIPLEVEL]);', 1)], '', 'MAXMIPLEVEL beyond the last level not clamped'),
    ('r36b-x22-unsynced-clear', 'review 36b', [(GD, '\t\tif (!syncToGpu(*rt))\n\t\t\treturn;', '\t\tsyncToGpu(*rt);', 1)], '',
     'a clear done after its target\'s upload was refused'),
    # --- The batch 36c fixes, each reverted alone --------------------------------
    ('c36-a-setup-objects-unchecked', '36c A', [(GD, '\tif (m_gl.errors != errorsKnown || !named)\n\t{\n\t\twhy = std::string("device objects: ")',
        '\tif (false)\n\t{\n\t\twhy = std::string("device objects: ")', 1)], '',
     'a context whose own objects GL refused taken as recovered (Astra P1: a draw then used buffer 0)'),
    ('c36-a-recovery-before-parameters', '36c A', [(GD,
        '\t\tif (params.backBufferWidth == 0 || params.backBufferHeight == 0 || !canEncode(params.backBufferFormat)\n'
        '\t\t\t|| (params.depthFormat != ZFMT_UNKNOWN && !supportsDepthFormat(params.depthFormat)))\n\t\t\treturn false;\n'
        '\t\tif (m_glLost && !recover())\n\t\t\treturn false;\n',
        '\t\tif (m_glLost && !recover())\n\t\t\treturn false;\n\t\tm_lost = false;\n'
        '\t\tif (params.backBufferWidth == 0 || params.backBufferHeight == 0 || !canEncode(params.backBufferFormat)\n'
        '\t\t\t|| (params.depthFormat != ZFMT_UNKNOWN && !supportsDepthFormat(params.depthFormat)))\n\t\t\treturn false;\n', 1)], '',
     'a lost device recovered before the parameters are checked: a refused reset leaves it OK (Fable 3a)'),
    ('c36-a-lost-draws-issued', '36c A', [(GD, '\tif (m_lost)\n\t{\n\t\t// D3D8 drops draws', '\tif (false)\n\t{\n\t\t// D3D8 drops draws', 1)], '',
     'draws issued on a lost device (Fable 3b: against objects a failed recovery did not make)'),
    ('c36-a-failed-recovery-not-lost', '36c A', [(GD, '\t\tcontextDown();\n\t\tm_glLost = true;\n\t\treturn false;', '\t\tcontextDown();\n\t\treturn false;', 1)], '',
     'a recovery that failed after the context was made leaves the device taken as having GL objects'),
    ('c36-b-up-upload-unchecked', '36c B', [(GD, '\t\tif (!transferDone(mark, "vertex upload"))\n\t\t\treturn;', '\t\ttransferDone(mark, "vertex upload");', 1)], '',
     'a refused user-pointer upload drawn anyway (the previous draw\'s vertices: Astra P2)'),
    ('c36-c-recovery-buffer-bytes', '36c C', [(GD, 'GLsizeiptr(b->desc.size), nullptr, GL_DYNAMIC_DRAW);', 'GLsizeiptr(b->desc.size), b->bytes.data(), GL_DYNAMIC_DRAW);', 1)], '',
     'a recovery hands GL a buffer\'s bytes, an outstanding lock\'s too (Fable 2)'),
    ('c36-c-recovery-dxt-bytes', '36c C', [(GD, 'GLsizei(lv.slicePitch), nullptr);', 'GLsizei(lv.slicePitch), lv.bytes.data());', 1)], '',
     'an S3TC level allocated with its bytes (at a recovery, a locked one\'s: Fable 2)'),
    ('c36-d-aniso-magnified-through-minification', '36c D', [(GD, 'st.filter |= glsl::FILTER_ANISOTROPIC | glsl::FILTER_MAG_SPLIT;', 'st.filter |= glsl::FILTER_ANISOTROPIC;', 1),
        (SG, 'if (st.filter & FILTER_MAG_SPLIT)\t// (set for every anisotropic stage: the minification sampler carries the bias)\n'
             '\t\t\t\to.line("  vec4 texel = lod <= u_base[%u] ? textureLod(u_texM%u, %s, u_base[%u]) : %s;", s, s, c.c_str(), s,',
         'if (st.filter & (FILTER_MAG_SPLIT | FILTER_ANISOTROPIC))\n'
             '\t\t\t\to.line("  vec4 texel = lod <= u_base[%u] ? textureLod(%s%u, %s, u_base[%u]) : %s;", s, '
             '(st.filter & FILTER_MAG_SPLIT) ? "u_texM" : "u_tex", s, c.c_str(), s,', 1)], '',
     'magnified pixels of an anisotropic stage through the minification sampler, which carries MIPMAPLODBIAS (Fable 1: batch 36b\'s code)'),
    ('c36-e-locked-target-drawn', '36c E', [(GD, '\tif (m_rt->level(0, 0).locked)\n', '\tif (false)\n', 1)], '',
     'a draw into a locked render target (lost at the unlock on GL: Fable 4)'),
    ('c36-e-locked-target-cleared', '36c E', [(GD, '\tif (rt->level(0, 0).locked)\n', '\tif (false)\n', 1)], '',
     'a clear of a locked render target'),
    ('c36-h-reset-status-unchecked', '36c H', [(GD, 'return m_resetNotification && m_gl.GetGraphicsResetStatus.loaded();', 'return m_resetNotification;', 1)], '',
     'reset notification claimed without glGetGraphicsResetStatus (Fable 7)'),
    # --- The generator's and the device's other decisions -----------------------
    ('g-blend-srcalpha', 'gl', [(GD, 'case BLEND_SRCALPHA: return GL_SRC_ALPHA;', 'case BLEND_SRCALPHA: return GL_DST_ALPHA;', 1)], '', 'SRCALPHA as DESTALPHA'),
    ('g-blend-both-swapped', 'gl', [(GD, 'case BLEND_BOTHSRCALPHA: return source ? GL_SRC_ALPHA : GL_ONE_MINUS_SRC_ALPHA;',
        'case BLEND_BOTHSRCALPHA: return source ? GL_ONE_MINUS_SRC_ALPHA : GL_SRC_ALPHA;', 1)], '', 'BOTHSRCALPHA as BOTHINVSRCALPHA'),
    ('g-blend-destcolor', 'gl', [(GD, 'case BLEND_DESTCOLOR: return GL_DST_COLOR;', 'case BLEND_DESTCOLOR: return GL_SRC_COLOR;', 1)], '', 'DESTCOLOR as SRCCOLOR'),
    ('g-blend-both-dest', 'gl', [(GD, 'const uint32_t dstBlend = both ? srcBlend : m_rs[RS_DESTBLEND];', 'const uint32_t dstBlend = m_rs[RS_DESTBLEND];', 1)], '',
     'BOTH* not overriding the destination factor'),
    ('g-blendop-subtract', 'gl', [(GD, 'case BLENDOP_SUBTRACT: m_gl.BlendEquation(GL_FUNC_SUBTRACT); break;', 'case BLENDOP_SUBTRACT: m_gl.BlendEquation(GL_FUNC_REVERSE_SUBTRACT); break;', 1)], '',
     'SUBTRACT as REVSUBTRACT'),
    ('g-blendop-min', 'gl', [(GD, 'case BLENDOP_MIN: m_gl.BlendEquation(GL_MIN); break;', 'case BLENDOP_MIN: m_gl.BlendEquation(GL_MAX); break;', 1)], '', 'MIN as MAX'),
    ('g-cmp-less', 'gl', [(GD, 'case CMP_LESS: return GL_LESS;', 'case CMP_LESS: return GL_LEQUAL;', 1)], '', 'LESS as LESSEQUAL'),
    ('g-cmp-greater', 'gl', [(GD, 'case CMP_GREATER: return GL_GREATER;', 'case CMP_GREATER: return GL_GEQUAL;', 1)], '', 'GREATER as GREATEREQUAL'),
    ('g-cmp-unknown', 'gl', [(GD, 'default: return GL_ALWAYS;\t// SoftwareDevice.cpp\'s compare: unknown passes', 'default: return GL_NEVER;', 1)], '',
     'an unknown compare function fails'),
    ('g-stencil-incrsat-wraps', 'gl', [(GD, 'case STENCILOP_INCRSAT: return GL_INCR;', 'case STENCILOP_INCRSAT: return GL_INCR_WRAP;', 1)], '', 'INCRSAT wraps'),
    ('g-stencil-decr-saturates', 'gl', [(GD, 'case STENCILOP_DECR: return GL_DECR_WRAP;', 'case STENCILOP_DECR: return GL_DECR;', 1)], '', 'DECR saturates'),
    ('g-stencil-invert', 'gl', [(GD, 'case STENCILOP_INVERT: return GL_INVERT;', 'case STENCILOP_INVERT: return GL_ZERO;', 1)], '', 'INVERT as ZERO'),
    ('g-stencil-writemask-ignored', 'gl', [(GD, 'm_gl.StencilMask(m_rs[RS_STENCILWRITEMASK] & 0xff);', 'm_gl.StencilMask(0xff);', 1)], '', 'STENCILWRITEMASK ignored'),
    ('g-stencil-ref-7bit', 'gl', [(GD, 'GLint(m_rs[RS_STENCILREF] & 0xff)', 'GLint(m_rs[RS_STENCILREF] & 0x7f)', 1)], '', 'STENCILREF\'s top bit lost'),
    ('g-cull-swapped', 'gl', [(GD, 'm_gl.CullFace(cull == CULL_CW ? GL_FRONT : GL_BACK);', 'm_gl.CullFace(cull == CULL_CW ? GL_BACK : GL_FRONT);', 1)], '', 'CW and CCW culling swapped'),
    ('g-colorwrite-red-green', 'gl', [(GD, 'm_gl.ColorMask(mask & COLORWRITE_RED ? 1 : 0, mask & COLORWRITE_GREEN ? 1 : 0,',
        'm_gl.ColorMask(mask & COLORWRITE_GREEN ? 1 : 0, mask & COLORWRITE_RED ? 1 : 0,', 1)], '', 'red and green write masks swapped'),
    ('g-zwrite-ignored', 'gl', [(GD, 'm_gl.DepthMask(depth && m_rs[RS_ZWRITEENABLE] ? 1 : 0);', 'm_gl.DepthMask(depth ? 1 : 0);', 1)], '', 'ZWRITEENABLE ignored'),
    ('g-depth-without-surface', 'gl', [(GD, 'const bool depth = m_ds && m_rs[RS_ZENABLE];', 'const bool depth = m_rs[RS_ZENABLE] != 0;', 1)], 'none',
     'the depth test enabled without a depth surface: GL passes every fragment without a depth attachment, as no test at all'),
    ('g-address-mirror', 'gl', [(GD, 'case TADDRESS_MIRROR: return GL_MIRRORED_REPEAT;', 'case TADDRESS_MIRROR: return GL_REPEAT;', 1)], '', 'MIRROR as WRAP'),
    ('g-address-clamp-border', 'gl', [(GD, 'case TADDRESS_CLAMP: return GL_CLAMP_TO_EDGE;', 'case TADDRESS_CLAMP: return GL_CLAMP_TO_BORDER;', 1)], '', 'CLAMP as BORDER'),
    ('g-address-mirroronce', 'gl', [(GD, 'return mirrorOnce ? GL_MIRROR_CLAMP_TO_EDGE : GL_MIRRORED_REPEAT;', 'return GL_MIRRORED_REPEAT;', 1)], '',
     'MIRRORONCE as MIRROR'),
    ('g-mip-point-as-linear', 'gl', [(GD, '\t\tif (mip == TEXF_POINT)\n\t\t\tminFilter = minLinear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;',
        '\t\tif (mip == TEXF_POINT)\n\t\t\tminFilter = minLinear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR;', 1)], '', 'point mips blended'),
    ('g-lod-bias-ignored', 'gl', [(SG, 'o.line("  float lod = (rho > 0.0 ? log2(rho) : -1000.0) + u_lodBias[%u];", s);',
        'o.line("  float lod = (rho > 0.0 ? log2(rho) : -1000.0) + 0.0 * u_lodBias[%u];", s);', 1)], '', 'MIPMAPLODBIAS ignored'),
    ('g-texsize-width-twice', 'gl', [(GD, 'texSize[s][1] = float(t->desc.height);', 'texSize[s][1] = float(t->desc.width);', 1)], '',
     'the level of detail with the width for the height'),
    ('g-op-modulate2x', 'gl', [(SG, 'case TOP_MODULATE2X: return A1 + " * " + A2 + " * 2.0";', 'case TOP_MODULATE2X: return A1 + " * " + A2 + " * 4.0";', 1)], '', 'MODULATE2X as 4X'),
    ('g-op-addsigned', 'gl', [(SG, 'case TOP_ADDSIGNED: return A1 + " + " + A2 + " - 0.5";', 'case TOP_ADDSIGNED: return A1 + " + " + A2 + " - 0.25";', 1)], '', 'ADDSIGNED off by a quarter'),
    ('g-op-subtract-swapped', 'gl', [(SG, 'case TOP_SUBTRACT: return A1 + " - " + A2;', 'case TOP_SUBTRACT: return A2 + " - " + A1;', 1)], '', 'SUBTRACT\'s arguments swapped'),
    ('g-op-addsmooth', 'gl', [(SG, 'case TOP_ADDSMOOTH: return A1 + " + " + A2 + " - " + A1 + " * " + A2;', 'case TOP_ADDSMOOTH: return A1 + " + " + A2;', 1)], '', 'ADDSMOOTH as ADD'),
    ('g-op-blendtexturealphapm', 'gl', [(SG, 'case TOP_BLENDTEXTUREALPHAPM: return A1 + " + " + A2 + " * (1.0 - texel.a)";',
        'case TOP_BLENDTEXTUREALPHAPM: return A1 + " + " + A2 + " * (1.0 - diffuse.a)";', 1)], '', 'BLENDTEXTUREALPHAPM by the diffuse alpha'),
    ('g-op-blendfactoralpha', 'gl', [(SG, 'case TOP_BLENDFACTORALPHA: return blend("u_tfactor.a");', 'case TOP_BLENDFACTORALPHA: return blend("texel.a");', 1)], '',
     'BLENDFACTORALPHA by the texture alpha'),
    ('g-op-modulatealpha-addcolor', 'gl', [(SG, '"(" + a1 + ").rgb + (" + a1 + ").a * (" + a2 + ").rgb"', '"(" + a1 + ").rgb + (" + a2 + ").a * (" + a2 + ").rgb"', 1)], '',
     'MODULATEALPHA_ADDCOLOR with ARG2\'s alpha'),
    ('g-op-lerp-swapped', 'gl', [(SG, 'case TOP_LERP: return A0 + " * " + A1 + " + (" + one + " - " + A0 + ") * " + A2;',
        'case TOP_LERP: return A0 + " * " + A2 + " + (" + one + " - " + A0 + ") * " + A1;', 1)], '', 'LERP\'s ARG1 and ARG2 swapped'),
    ('g-op-multiplyadd', 'gl', [(SG, 'case TOP_MULTIPLYADD: return A0 + " + " + A1 + " * " + A2;', 'case TOP_MULTIPLYADD: return A1 + " + " + A0 + " * " + A2;', 1)], '',
     'MULTIPLYADD adding ARG1'),
    ('g-op-dot3-scale', 'gl', [(SG, '"(4.0 * dot((" + a1', '"(2.0 * dot((" + a1', 1)], '', 'DOTPRODUCT3 at half the scale'),
    ('g-arg-complement', 'gl', [(SG, 'base = "(vec4(1.0) - " + base + ")";', 'base = "(vec4(0.0) + " + base + ")";', 1)], '', 'COMPLEMENT ignored'),
    ('g-arg-alphareplicate', 'gl', [(SG, 'base = "vec4(" + base + ".a)";', 'base = "vec4(" + base + ".r)";', 1)], '', 'ALPHAREPLICATE replicating red'),
    ('g-arg-tfactor', 'gl', [(SG, 'case TA_TFACTOR: base = "u_tfactor"; break;', 'case TA_TFACTOR: base = "diffuse"; break;', 1)], '', 'TFACTOR as DIFFUSE'),
    ('g-arg-specular', 'gl', [(SG, 'case TA_SPECULAR: base = "specular"; break;', 'case TA_SPECULAR: base = "diffuse"; break;', 1)], '', 'SPECULAR as DIFFUSE'),
    ('g-resultarg-temp-ignored', 'gl', [(SG, 'o.line("  %s = result;", st.resultTemp ? "temp" : "current");', 'o.line("  %s = result;", "current");', 1)], '',
     'RESULTARG TEMP written to CURRENT'),
    ('g-bump-matrix-transposed', 'gl', [(SG, 'texel.r * u_bump[%u].x + texel.g * u_bump[%u].z, texel.r * u_bump[%u].y + texel.g * u_bump[%u].w',
        'texel.r * u_bump[%u].x + texel.g * u_bump[%u].y, texel.r * u_bump[%u].z + texel.g * u_bump[%u].w', 1)], '', 'the bump matrix transposed'),
    ('g-bump-luminance-ignored', 'gl', [(SG, 'o.line("  texel.rgb = clamp(texel.rgb * bumpLum, 0.0, 1.0);");', 'o.line("  texel.rgb = clamp(texel.rgb, 0.0, 1.0);");', 1)], '',
     'BUMPENVMAPLUMINANCE\'s scale ignored'),
    ('g-specular-not-added', 'gl', [(SG, 'o.line(" color.rgb = clamp(color.rgb + specular.rgb, 0.0, 1.0);");', 'o.line(" color.rgb = clamp(color.rgb, 0.0, 1.0);");', 1)], '',
     'SPECULARENABLE not adding the specular colour'),
    ('g-fog-linear-reversed', 'gl', [(SG, '(u_fogParams.y - dist) / (u_fogParams.y - u_fogParams.x)', '(dist - u_fogParams.x) / (u_fogParams.y - u_fogParams.x)', 2)], '',
     'linear fog reversed'),
    ('g-fog-exp2-as-exp', 'gl', [(SG, 'exp(-(u_fogParams.z * dist) * (u_fogParams.z * dist))', 'exp(-(u_fogParams.z * dist))', 2)], '', 'EXP2 fog as EXP'),
    ('g-fog-range-ignored', 'gl', [(SG, 'k.rangeFog ? "length(eye)" : "abs(eye.z)"', 'false ? "length(eye)" : "abs(eye.z)"', 1)], '', 'RANGEFOGENABLE ignored'),
    ('g-fog-table-affine', 'gl', [(SG, 'k.affine ? "gl_FragCoord.z" : "1.0 / gl_FragCoord.w"', 'false ? "gl_FragCoord.z" : "1.0 / gl_FragCoord.w"', 1)], '',
     'table fog on w under an affine projection'),
    ('g-fog-colour-weight', 'gl', [(SG, 'o.line(" color.rgb = color.rgb * f + u_fogColor.rgb * (1.0 - f);");', 'o.line(" color.rgb = color.rgb * f + u_fogColor.rgb * f;");', 1)], '',
     'the fog colour weighted by the fog factor'),
    ('g-light-attenuation-linear', 'gl', [(SG, 'u_lightAtt[%u].z * dist +', 'u_lightAtt[%u].z +', 1)], '', 'ATTENUATION1 not times the distance'),
    ('g-light-range-ignored', 'gl', [(SG, 'o.line("  if (dist > u_lightAtt[%u].x) lit = false;", i);', 'o.line("  if (dist > 1e30 + 0.0 * u_lightAtt[%u].x) lit = false;", i);', 1)], '',
     'a light\'s range ignored'),
    ('g-spot-falloff-ignored', 'gl', [(SG, 'spot = pow(spot, u_lightSpot[%u].z);', 'spot = spot * (u_lightSpot[%u].z * 0.0 + 1.0);', 1)], '', 'a spot\'s falloff ignored'),
    ('g-spot-angle-full', 'gl', [(GD, 'spot[n][0] = detmath::cos(l.theta * 0.5f);', 'spot[n][0] = detmath::cos(l.theta);', 1)], '', 'the spot\'s inner cone at the full angle'),
    ('g-light-ambient-ignored', 'gl', [(SG, '"   d += atten * (ma.rgb * u_lightAmbient[%u].rgb + ', '"   d += atten * (0.0 * u_lightAmbient[%u].rgb + ', 1)], '', 'a light\'s ambient ignored'),
    ('g-global-ambient-ignored', 'gl', [(SG, 'o.line(" vec3 d = me.rgb + ma.rgb * u_ambient.rgb;");', 'o.line(" vec3 d = me.rgb;");', 1)], '', 'RS_AMBIENT ignored'),
    ('g-local-viewer-ignored', 'gl', [(GD, 'k.localViewer = m_rs[RS_LOCALVIEWER] != 0;', 'k.localViewer = false;', 1)], '', 'LOCALVIEWER ignored'),
    ('g-material-source-diffuse', 'gl', [(GD, 'colorVertex && sources[i] == MCS_COLOR1 && (fvf & FVF_DIFFUSE) ? glsl::SRC_DIFFUSE',
        'colorVertex && sources[i] == MCS_COLOR1 && (fvf & FVF_DIFFUSE) ? glsl::SRC_MATERIAL', 1)], '', 'COLOR1 material sources from the material'),
    ('g-colorvertex-ignored', 'gl', [(GD, 'const bool colorVertex = m_rs[RS_COLORVERTEX] != 0;', 'const bool colorVertex = true;', 1)], '', 'COLORVERTEX ignored'),
    ('g-normal-matrix-transposed', 'gl', [(GD, 'm_gl.UniformMatrix3fv(p.loc[Program::U_NORMALMAT], 1, 0, n);', 'm_gl.UniformMatrix3fv(p.loc[Program::U_NORMALMAT], 1, 1, n);', 1)], '',
     'the normal matrix transposed'),
    ('g-light-direction-unnormalized', 'gl', [(GD, '\t\t\t\t\tdir[n][c] /= len;', '\t\t\t\t\tdir[n][c] /= 1.0f;', 1)], '', 'a light\'s direction not normalized'),
    ('g-light-position-untranslated', 'gl', [(GD, 'l.position.z * v[2][c] + v[3][c];', 'l.position.z * v[2][c];', 1)], '', 'a light\'s position without the view\'s translation'),
    ('g-flat-shading-ignored', 'gl', [(GD, 'k.flat = m_rs[RS_SHADEMODE] == SHADE_FLAT;', 'k.flat = false;', 1)], '', 'SHADE_FLAT ignored'),
    ('g-tci-position-as-normal', 'gl', [(SG, 'case TCI_CAMERASPACEPOSITION >> 16: in = "vec4(eye, 1.0)"; break;', 'case TCI_CAMERASPACEPOSITION >> 16: in = "vec4(n, 1.0)"; break;', 1)], '',
     'CAMERASPACEPOSITION generating the normal'),
    ('g-reflection-sign', 'gl', [(SG, 'vec4(2.0 * dot(n, e%u) * n - e%u, 1.0)', 'vec4(2.0 * dot(n, e%u) * n + e%u, 1.0)', 1)], '', 'the reflection vector\'s sign'),
    ('g-texture-matrix-pretransformed', 'gl', [(SG, 'if (st.ttffCount && !k.pretransformed)', 'if (st.ttffCount)', 1)], '',
     'the texture matrix applied to pretransformed vertices'),
    ('g-projected-ignored', 'gl', [(GD, 'st.projected = (flags & TTFF_PROJECTED) != 0;', 'st.projected = false;', 1)], '', 'PROJECTED ignored'),
    ('g-texset-padding', 'gl', [(SG, 'n == 2 ? "vec4(a_tex%u.xy, 1.0, 0.0)"', 'n == 2 ? "vec4(a_tex%u.xy, 0.0, 1.0)"', 1)], '', 'a 2-float set padded as (u, v, 0, 1)'),
    ('g-snap-removed', 'gl', [(SG, '"  p = ((floor(sxy * 16.0 + 0.5) * 0.0625%s + 0.5)', '"  p = ((sxy%s + 0.5)', 1)], '', 'positions not snapped to 1/16 pixel'),
    ('g-pretransformed-half-pixel', 'gl', [(SG, '" vec2 p = (floor(a_position.xy * 16.0 + 0.5) * 0.0625%s + 0.5) * u_target - 1.0;"',
        '" vec2 p = (floor(a_position.xy * 16.0 + 0.5) * 0.0625%s + 0.0) * u_target - 1.0;"', 1)], '', 'pretransformed positions without the half pixel'),
    ('g-rhw-ignored', 'gl', [(SG, 'o.line(" gl_Position = vec4(p * w, %s * w, w);",', 'o.line(" gl_Position = vec4(p, %s, 1.0 + 0.0 * w);",', 1)], '',
     'RHW ignored (no perspective correction of pretransformed vertices)'),
    ('g-viewport-offset-ignored', 'gl', [(GD, 'const float vp[4] = { float(m_viewport.x), float(m_viewport.y),', 'const float vp[4] = { 0.0f, 0.0f,', 1)], '',
     'the viewport\'s origin ignored'),
    ('g-alpharef-7bit', 'gl', [(GD, 'float(m_rs[RS_ALPHAREF] & 0xff)', 'float(m_rs[RS_ALPHAREF] & 0x7f)', 1)], '', 'ALPHAREF\'s top bit lost'),
    ('g-alphafunc-always-included', 'gl', [(GD, 'k.alphaFunc = f >= CMP_NEVER && f < CMP_ALWAYS ? uint8_t(f) : 0;', 'k.alphaFunc = f >= CMP_NEVER && f <= CMP_ALWAYS ? uint8_t(f) : 0;', 1)], 'none',
     'ALWAYS given to the generator: compareOp has no operator for it, so the program has no test either way'),
    ('g-clear-depth-unclamped', 'gl', [(GD, 'm_gl.ClearDepth(double(z > 0.0f ? (z < 1.0f ? z : 1.0f) : 0.0f));', 'm_gl.ClearDepth(double(z));', 1)], 'none',
     'the clear depth not clamped: GL clamps glClearDepth to [0, 1] itself'),
    ('g-clear-rect-unclipped', 'gl', [(GD, 'const int x0 = std::max(r.left, vr[0]), y0 = std::max(r.top, vr[1]);', 'const int x0 = r.left, y0 = r.top;', 1)], '',
     'a clear rectangle not clipped to the viewport'),
    ('g-clear-alpha-written', 'gl', [(GD, 'm_gl.ColorMask(1, 1, 1, rt->storage.alphaOne ? 0 : 1);', 'm_gl.ColorMask(1, 1, 1, 1);', 1)], '',
     'a clear writing the alpha of a target without one'),
    ('g-x8-alpha-not-swizzled', 'gl', [(GD, '\t\t\tm_gl.TexParameteri(t.target, GL_TEXTURE_SWIZZLE_A, GL_ONE);\n', '', 1)], '', 'X8R8G8B8 sampled with its stored alpha'),
    ('g-zbias-sign', 'gl', [(SG, 'gl_FragDepth = max(0.0, gl_FragCoord.z - u_zbias);', 'gl_FragDepth = max(0.0, gl_FragCoord.z + u_zbias);', 1)], '', 'ZBIAS pushing away'),
    ('g-zbias-off', 'gl', [(GD, 'k.zbias = m_rs[RS_ZBIAS] != 0 && m_rs[RS_ZENABLE] && m_ds;', 'k.zbias = false;', 1)], '', 'ZBIAS ignored'),
    ('g-buffer-subdata-at-zero', 'gl', [(GD, 'm_gl.BufferSubData(GL_ARRAY_BUFFER, GLintptr(begin), GLsizeiptr(end - begin), b.bytes.data() + begin);',
        'm_gl.BufferSubData(GL_ARRAY_BUFFER, GLintptr(0), GLsizeiptr(end - begin), b.bytes.data());', 1)], '', 'a buffer range uploaded to the start'),
    ('g-dirty-range-last-only', 'gl', [(GD, 'dirtyBegin = std::min(dirtyBegin, offset), dirtyEnd = std::max(dirtyEnd, offset + size);', 'dirtyBegin = offset, dirtyEnd = offset + size;', 1)], '',
     'a buffer\'s dirty range only the last lock\'s'),
    ('g-copy-not-dirty', 'gl', [(GD, '\tdl.cpuDirty = true;\n\treturn true;', '\treturn true;', 1)], '', 'a copy\'s destination not uploaded'),
    ('g-unlock-not-dirty', 'gl', [(GD, '\t\t\tif (lv.locked)\n\t\t\t\tlv.cpuDirty = true;\n', '', 1)], '', 'an unlocked level not uploaded'),
    ('g-clear-not-gpu-dirty', 'gl', [(GD, '\tif (flags & CLEAR_TARGET)\n\t\trt->level(0, 0).gpuDirty = true;\n', '', 1)], '', 'a cleared target not read back'),
    ('g-draw-not-gpu-dirty', 'gl', [(GD, '\tm_rt->level(0, 0).gpuDirty = true;\n\t++m_stats.drawsIssued;', '\t++m_stats.drawsIssued;', 1)], '', 'a drawn target not read back'),
    ('g-target-not-synced', 'gl', [(GD, 'bool synced = syncToGpu(*m_rt);', 'bool synced = true;', 1)], '', 'a draw into a target the CPU wrote without uploading it'),
    ('g-texture-lod-unclamped', 'gl', [(GD, 't->lod = std::min(lod, t->desc.levels - 1);\n\t}\n\n\t// --- Buffers', 't->lod = lod;\n\t}\n\n\t// --- Buffers', 1)], 'none',
     'SetLOD stored unclamped: stageBase clamps it to the last level, as it is used'),
    ('g-index-size', 'gl', [(GD, 'isz == 4 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT', 'GL_UNSIGNED_SHORT', 1)], '', '32-bit indices read as 16-bit'),
    ('g-base-vertex-ignored', 'gl', [(GD, 'reinterpret_cast<const void *>(uintptr_t(startIndex) * isz), GLint(m_baseVertex));',
        'reinterpret_cast<const void *>(uintptr_t(startIndex) * isz), GLint(0));', 1)], '', 'the base vertex ignored'),
    ('g-start-index-ignored', 'gl', [(GD, 'reinterpret_cast<const void *>(uintptr_t(startIndex) * isz), GLint(m_baseVertex));',
        'reinterpret_cast<const void *>(uintptr_t(0) * isz), GLint(m_baseVertex));', 1)], '', 'the start index ignored'),
    ('g-diffuse-rgba', 'gl', [(GD, 'attrib(3, GL_BGRA, GL_UNSIGNED_BYTE, true, off), off += 4;', 'attrib(3, 4, GL_UNSIGNED_BYTE, true, off), off += 4;', 1)], '',
     'D3DCOLOR read as RGBA'),
    ('g-psize-offset', 'gl', [(GD, 'attrib(2, 1, GL_FLOAT, false, off), off += 4;', 'attrib(2, 1, GL_FLOAT, false, off), off += 0;', 1)], '',
     'the point size taking no room in the vertex'),
    ('g-xyzb2-offset', 'gl', [(GD, 'case FVF_XYZB2: attrib(0, 3, GL_FLOAT, false, 0); off = 20; break;', 'case FVF_XYZB2: attrib(0, 3, GL_FLOAT, false, 0); off = 16; break;', 1)], '',
     'XYZB2 vertices one weight short'),
    ('g-decode-truncates', 'gl', [(GD, 'rgba[base + i * 4 + c] = quantize8(texels[i].c[c]);', 'rgba[base + i * 4 + c] = uint8_t(texels[i].c[c] * 255.0f);', 1)], 'none',
     'decoded texels truncated, not rounded: every decoded value is k / 255 (bit replication, the SDK\'s integer DXT palettes), '
     'and float(k / 255) * 255 truncates to k for every k (checked for 0..255)'),
    ('g-x8-target-alpha-written', 'gl', [(GD, '\t\tcase FMT_X8R8G8B8: native(GL_RGBA8, GL_BGRA, GL_UNSIGNED_BYTE, true); return s;\n\t\tdefault: break;\n\t\t}\n\t\tif (m_packedTargets)',
        '\t\tcase FMT_X8R8G8B8: native(GL_RGBA8, GL_BGRA, GL_UNSIGNED_BYTE, false); return s;\n\t\tdefault: break;\n\t\t}\n\t\tif (m_packedTargets)', 1)], '',
     'an X8R8G8B8 target\'s alpha written by draws'),
    ('g-mag-filter-from-min', 'gl', [(GD, 'm_gl.SamplerParameteri(mag, GL_TEXTURE_MAG_FILTER, magLinear ? GL_LINEAR : GL_NEAREST);',
        'm_gl.SamplerParameteri(mag, GL_TEXTURE_MAG_FILTER, minLinear ? GL_LINEAR : GL_NEAREST);', 1)], '',
     'the magnification sampler\'s own filter from the minification kernel (level 0 magnified)'),
    ('g-split-sampler-mag', 'gl', [(GD, '(split ? minLinear : magLinear) ? GL_LINEAR : GL_NEAREST', 'magLinear ? GL_LINEAR : GL_NEAREST', 1)], 'none',
     'a split stage\'s minification sampler magnifying with the magnification filter: the program sends it only levels above its '
     'base, never magnified (but for GL\'s c = 0.5 switch-over, which llvmpipe does not apply)'),
]


def _src(rel):
    with open(os.path.join(GLDIR, rel)) as f:
        return f.read()


def sdl_flags():
    try:
        return subprocess.run(['pkg-config', '--cflags', '--libs', 'sdl3'], capture_output=True, text=True, check=True).stdout.split()
    except (OSError, subprocess.CalledProcessError):
        return ['-lSDL3']


def build_backend(config, out):
    """The unmutated render backend (the software device), once."""
    d = os.path.join(out, 'backend')
    lib = os.path.join(d, 'backend.a')
    if os.path.exists(lib):
        return lib, None
    os.makedirs(d, exist_ok=True)
    cc = rbm.CONFIGS[config] + ['-ffp-contract=off', '-I' + os.path.join(rbm.LIB, 'Include'), '-I' + os.path.join(rbm.LIB, 'Source')]
    objs = []
    for u in rbm.UNITS:
        o = os.path.join(d, u + '.o')
        if rbm.run(cc + ['-c', os.path.join(rbm.LIB, 'Source', u + '.cpp'), '-o', o], os.path.join(d, 'build-%s.log' % u), 900) != 0:
            return None, 'the backend does not build (%s, see %s)' % (u, d)
        objs.append(o)
    subprocess.run(['ar', 'rcs', lib] + objs, check=True)
    return lib, None


def build_and_run(name, edits, config, out, backend):
    d = os.path.join(out, name)
    shutil.rmtree(d, ignore_errors=True)
    shutil.copytree(os.path.join(GLDIR, 'Source'), os.path.join(d, 'Source'))
    for rel, old, new, count in edits:
        p = os.path.join(d, rel)
        with open(p) as f:
            s = f.read()
        if s.count(old) != count:
            return {'error': '%s: the pattern occurs %d times, not %d (the source changed: update the mutant)' % (rel, s.count(old), count)}
        with open(p, 'w') as f:
            f.write(s.replace(old, new))
    sdl = sdl_flags()
    cc = rbm.CONFIGS[config] + ['-ffp-contract=off', '-I' + os.path.join(rbm.LIB, 'Include'), '-I' + os.path.join(rbm.LIB, 'Source')]
    objs = []
    for u in UNITS:
        o = os.path.join(d, u + '.o')
        if rbm.run(cc + [c for c in sdl if c.startswith('-I')] + ['-c', os.path.join(d, 'Source', u + '.cpp'), '-o', o],
                   os.path.join(d, 'build-%s.log' % u), 900) != 0:
            return {'error': 'the GL backend does not build (%s, see %s)' % (u, d)}
        objs.append(o)
    exe = os.path.join(d, 't_gl')
    if rbm.run(cc + ['-I' + rbm.TESTS, TEST] + objs + [backend] + sdl + ['-lpthread', '-o', exe], os.path.join(d, 'build-test.log'), 900) != 0:
        return {'error': 'the test does not build (see %s)' % d}
    env = dict(os.environ)
    env['LSAN_OPTIONS'] = 'suppressions=%s:print_suppressions=0' % LSAN
    log = os.path.join(d, 'gl.log')
    start = time.time()
    with open(log, 'w') as f:
        try:
            rc = subprocess.run([exe], stdout=f, stderr=subprocess.STDOUT, timeout=900, cwd=d, env=env).returncode
        except subprocess.TimeoutExpired:
            f.write('\nTIMEOUT\n')
            rc = 'timeout'
    why = rbm.first_failure(log)
    skipped = rc == 77
    return {'gl': {'killed': (rc != 0 and not skipped) or bool(why), 'skipped': skipped, 'rc': rc, 'why': why or ('exit %s' % rc),
                   'seconds': time.time() - start}}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--config', choices=sorted(rbm.CONFIGS), default='asan')
    ap.add_argument('--out')
    ap.add_argument('-j', type=int, default=4)
    ap.add_argument('--only')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    if a.list:
        for name, origin, _, needs, why in MUTANTS:
            print('%-36s %-10s %-10s %s' % (name, origin, 'survives' if needs == 'none' else 'killed', why))
        return 0
    if a.check:
        bad = 0
        for name, _, edits, _, _ in MUTANTS:
            for rel, old, _, count in edits:
                n = _src(rel).count(old)
                if n != count:
                    print('%s: %s: the pattern occurs %d times, not %d' % (name, rel, n, count))
                    bad += 1
        names = [m[0] for m in MUTANTS]
        dup = sorted({n for n in names if names.count(n) > 1})
        if dup:
            print('duplicate names: ' + ' '.join(dup))
        print('gl_backend_mutants: %d mutants, %d pattern(s) wrong' % (len(MUTANTS), bad + len(dup)))
        return 1 if bad or dup else 0
    out = os.path.abspath(a.out or os.path.join(REPO, 'build', 'gl-backend-mutants-' + a.config))
    if not out.startswith(os.path.join(REPO, 'build') + os.sep) and not out.startswith('/var/tmp/'):
        print('gl_backend_mutants: --out must lie under build/ or /var/tmp (scratch)')
        return 2
    os.makedirs(out, exist_ok=True)
    backend, err = build_backend(a.config, out)
    if err:
        print('gl_backend_mutants: FAIL: ' + err)
        return 1
    chosen = [m for m in MUTANTS if not a.only or m[0] in a.only.split(',')]
    jobs = [('base', [], '', 'the unmutated backend')] + [(m[0], m[2], m[3], m[4]) for m in chosen]
    with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        results = dict(zip([j[0] for j in jobs], pool.map(lambda j: build_and_run(j[0], j[1], a.config, out, backend), jobs)))
    status = 0
    killed = survived = equivalent = 0
    print('| Mutant | Expected | native_render_backend_gl | Verdict |')
    print('| --- | --- | --- | --- |')
    for name, _, needs, why in jobs:
        r = results[name]
        if 'error' in r:
            print('| %s | | | ERROR: %s |' % (name, r['error']))
            status = 1
            continue
        g = r['gl']
        cell = ('killed: %s (%.0f s)' % (g['why'][:70], g['seconds'])) if g['killed'] else ('skipped (no GL context)' if g['skipped'] else 'passed (%.0f s)' % g['seconds'])
        if g['skipped']:
            verdict = 'FAIL: no GL context'
        elif name == 'base':
            verdict = 'ok' if not g['killed'] else 'FAIL: the unmutated backend fails'
        elif needs == 'asan' and a.config == 'o2':
            verdict = 'n/a at -O2 (killed only by a sanitizer)' if not g['killed'] else 'ok'
        elif needs == 'none':
            verdict = 'survives, as documented (equivalent)' if not g['killed'] else 'FAIL: killed although documented as equivalent: update the table'
            equivalent += not g['killed']
        elif not g['killed']:
            verdict = 'FAIL: survived'
            survived += 1
        else:
            verdict = 'ok'
            killed += 1
        if verdict.startswith('FAIL'):
            status = 1
        print('| %s | %s | %s | %s |' % (name, 'survives' if needs == 'none' else ('passes' if name == 'base' else 'killed'), cell, verdict))
    print('gl_backend_mutants: %s (%s, %d mutants: %d killed, %d survived, %d equivalent survived as documented; logs in %s)'
          % ('PASS' if status == 0 else 'FAIL', a.config, len(chosen), killed, survived, equivalent, out))
    return status


if __name__ == '__main__':
    sys.exit(main())
