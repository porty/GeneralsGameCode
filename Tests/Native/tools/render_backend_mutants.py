#!/usr/bin/env python3
"""Mutation check of the render backend's tests (docs/headless-milestone.md, batch 32).

Each mutant is one small change to a copy of Core/Libraries/Source/RenderBackend
(the source tree is never written): the batch 31 review's mutants, each batch
31 and batch 32 fix reverted alone. For every mutant the library and both tests
(render_backend.cpp, render_backend_fuzz.cpp at its default seed count) are
built in a scratch directory and run; a mutant is killed when a test fails (a
FAIL line, a sanitizer report, a nonzero exit, a crash or a timeout). The table
below names the tests expected to kill each one; the run fails when a mutant
survives, when an expected test does not kill it, or when the unmutated copy
does not pass.

    python3 -I Tests/Native/tools/render_backend_mutants.py [--config asan|clang|o2] [--out DIR] [-j N]
        [--only NAME[,NAME...]] [--list] [--check]

--check verifies every mutant's pattern against the source (no build).
--config asan (GCC ASan+UBSan -O1, the default), clang (the same with Clang)
or o2 (GCC -O2: mutants marked asan are then reported as not applicable, since
only a sanitizer sees their reads past an array). --out defaults to
build/render-backend-mutants-CONFIG under the repository; scratch only. HOME
and TMPDIR are the caller's: set them to scratch directories before running.
"""

import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import time

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
LIB = os.path.join(REPO, 'Core', 'Libraries', 'Source', 'RenderBackend')
TESTS = os.path.join(REPO, 'Tests', 'Native')
GOLDEN = os.path.join(TESTS, 'Data', 'render_backend_golden.txt')

SD = 'Source/SoftwareDevice.cpp'
RC = 'Source/Recorder.cpp'
VH = 'Source/Validation.h'

# name: (origin, [(file, old, new, count)], killers, needs, why)
#   count: occurrences OLD must have (all are replaced); killers: the tests
#   expected to fail ('main', 'fuzz'); needs: 'asan' when only a sanitizer
#   can see it, 'none' for an equivalent mutant expected to survive.
MUTANTS = [
    # --- The batch 31 review's mutants (Fable; m12 was not one) ----------------
    ('m01-fan-batch-shift', 'review', [(SD, '? 3 * first : type == PT_TRIANGLESTRIP ? first : first + 1;',
        '? 3 * first : type == PT_TRIANGLESTRIP ? first : (first ? first : first + 1);', 1)], {'main'}, '',
     'fan vertices shifted by one in every batch after the first'),
    ('m02-list-batch-skip', 'review', [(SD, 'const uint64_t base = type == PT_TRIANGLELIST ? 3 * first :',
        'const uint64_t base = type == PT_TRIANGLELIST ? 3 * first + (first ? 3 : 0) :', 1)], {'main'}, '',
     'a list skips one triangle in every batch after the first'),
    ('m03-texture-no-refund', 'review', [(SD, '\t\t\tm_used -= m_textures[h.id]->charge;\n', '', 1)], {'main'}, '',
     'destroyTexture keeps the charge'),
    ('m04-reset-consumes-number', 'review', [(SD, 'discardNewTexture(newColor);', 'destroyTexture(newColor);', 1)], {'main'}, '',
     'a failed reset consumes a handle number'),
    ('m05-recorder-leaves-target-buffer', 'review', [(RC, '\t\tm_target.destroyBuffer(h);\n', '', 1)], {'main', 'fuzz'}, '',
     'the recorder keeps the target\'s buffer beyond its copy budget'),
    ('m06-indexed-digest-no-base', 'review', [(RC, '(uint64_t(st.baseVertex) + validate::readIndex(indices + i * isz, isz)) * st.stride,',
        '(uint64_t(0) + validate::readIndex(indices + i * isz, isz)) * st.stride,', 1)], {'main', 'fuzz'}, '',
     'the indexed digest ignores baseVertex'),
    ('m07-decl-const-skip', 'review', [(VH, 'data = 4 * ((t >> 25) & 0xf);', 'data = ((t >> 25) & 0xf);', 1)], {'main', 'fuzz'}, '',
     'D3DVSD_CONST data skipped short'),
    ('m08-no-version-check', 'review', [(VH, ' || (tokens[0] >> 16) != (pixel ? 0xffffu : 0xfffeu))', ')', 1)], {'main', 'fuzz'}, '',
     'the version token not checked'),
    ('m09-no-cache-charge', 'review', [(SD, '\t\t\t|| !validate::addProduct(total, w * h, d * faces * sizeof(Texel), limit)\t// decoded cache (w * h < 2^64)\n',
        '', 1)], {'main'}, '', 'the texel cache not charged'),
    ('m10-texture-slot-not-charged', 'review', [(SD, '\t\tm_used += charge + kHandleSlot;\n\t\treturn TextureHandle{ uint32_t(m_textures.size() - 1) };',
        '\t\tm_used += charge;\n\t\treturn TextureHandle{ uint32_t(m_textures.size() - 1) };', 1)], {'main'}, '',
     'a texture\'s handle number not charged'),
    ('m11-shader-refund-short', 'review', [(SD, 'm_used -= shaderCharge(m_shaders[h.id]->tokens.size());', 'm_used -= shaderCharge(0);', 1)],
     {'main'}, '', 'destroyShader refunds too little'),
    ('m13-up-digest-short', 'review', [(RC, 'g = vertexDigest(static_cast<const uint8_t *>(vertices), n, stride,',
        'g = vertexDigest(static_cast<const uint8_t *>(vertices), n - 1, stride,', 1)], {'main', 'fuzz'}, '',
     'the UP digest skips the last vertex'),
    ('m14-record-never-truncates', 'review', [(RC, '\tm_truncated = true;\n\treturn false;\n}', '\treturn true;\n}', 1)], {'main'}, '',
     'the record budget never truncates'),
    ('m15-hash-only-kept-lines', 'review', [(RC,
        '\tm_hash = fnv1a64(buf, size_t(n), m_hash);\n\tm_hash = fnv1a64("\\n", 1, m_hash);\n\t++m_lineCount;\n'
        '\tif (!recordRoom(uint64_t(n) + sizeof(std::string)))\n\t\treturn;',
        '\t++m_lineCount;\n\tif (!recordRoom(uint64_t(n) + sizeof(std::string)))\n\t\treturn;\n'
        '\tm_hash = fnv1a64(buf, size_t(n), m_hash);\n\tm_hash = fnv1a64("\\n", 1, m_hash);', 1)], {'main'}, '',
     'hash() covers only the lines kept'),
    ('m16-strip-flat-provider', 'review', [(SD, 'clipAndRasterize(&v[k + 1], &v[k], &v[k + 2], &v[k]);',
        'clipAndRasterize(&v[k + 1], &v[k], &v[k + 2], &v[k + 1]);', 1)], {'main'}, '',
     'odd strip triangles take the wrong flat-shading vertex'),
    ('m17-lock-depth', 'review, batch 31 P3', [(SD, ' || b->locks >= MAX_BUFFER_LOCKS)', ')', 1)], {'main', 'fuzz'}, '',
     'the device\'s buffer lock depth unlimited (the recorder\'s kept)'),
    # --- Batch 31's fixes reverted one at a time ---------------------------------
    ('b31-function-read-past', 'batch 31 P1', [(VH, '\tfor (uint32_t i = 1; i < count;)', '\tfor (uint32_t i = 1; i <= count;)', 1)],
     {'main', 'fuzz'}, 'asan', 'the function parse reads one token past the length'),
    ('b31-declaration-read-past', 'batch 31 P1', [(VH, '\tfor (uint32_t i = 0; i < count;)', '\tfor (uint32_t i = 0; i <= count;)', 1)],
     {'main', 'fuzz'}, 'asan', 'the declaration parse reads one token past the length'),
    ('b31-digest-refused-shader', 'batch 31 P1', [(RC, '\tif (h.valid() && validate::functionTokens(function, functionCount, true, length))',
        '\tif (validate::functionTokens(function, functionCount, true, length))', 1)], {'main'}, '',
     'the recorder digests a refused pixel shader\'s tokens (the fuzz needs a valid array refused for the budget: rare)'),
    ('b31-range-digest', 'batch 31 P2', [(RC, '\t\tg = fnv1a64(indices, size_t(n * isz));\n\t\tfor (uint64_t i = 0; i < n; ++i)',
        '\t\tg = fnv1a64(indices, size_t(n * isz));\n'
        '\t\tg = fnv1a64(vb->bytes.data() + (uint64_t(st.baseVertex) + minIndex) * st.stride, '
        'size_t((uint64_t(vertexCount) - 1) * st.stride + vertexSize), g);\n\t\tfor (uint64_t i = 0; i < 0; ++i)', 1)],
     {'main', 'fuzz'}, '', 'the indexed digest over the minIndex/vertexCount range'),
    ('b31-padding-digest', 'batch 31 P2', [(RC,
        '\t\tg = vertexDigest(vb->bytes.data() + offset, n, st.stride, fvfStride(st.fvf), 0xcbf29ce484222325ull);',
        '\t\tg = fnv1a64(vb->bytes.data() + offset, size_t(size));', 1)], {'main', 'fuzz'}, '',
     'the non-indexed digest includes the padding'),
    ('b31-device-buffer-budget', 'batch 31 P3', [(SD,
        '\t\tif (charge + kHandleSlot > room())\n\t\t{\n\t\t\t++m_stats.budgetRefusals;\n\t\t\treturn BufferHandle{ 0 };',
        '\t\tif (false)\n\t\t{\n\t\t\t++m_stats.budgetRefusals;\n\t\t\treturn BufferHandle{ 0 };', 1)], {'main', 'fuzz'}, '',
     'the device\'s buffer budget'),
    ('b31-recorder-copy-budget', 'batch 31 P3', [(RC,
        '\tconst bool overBudget = valid && (charge > m_limits.copyBudget || m_impl->copyBytes > m_limits.copyBudget - charge);',
        '\tconst bool overBudget = false;', 1)], {'main', 'fuzz'}, '', 'the recorder\'s copy budget before forwarding'),
    ('b31-texture-budget', 'batch 31 P3', [(SD,
        '\t\tif (room() < kHandleSlot || !textureCharge(desc, isDepth, faces, room() - kHandleSlot, charge))',
        '\t\tif (room() < kHandleSlot || (!textureCharge(desc, isDepth, faces, ~0ull, charge) && false))', 1)], {'main', 'fuzz'}, '',
     'the texture budget'),
    ('b31-draw-batches', 'batch 31 P3', [(SD, '\t\tconst uint32_t n = uint32_t(std::min<uint64_t>(kBatchTriangles, count - first));',
        '\t\tconst uint32_t n = uint32_t(count - first);', 1)], {'main', 'fuzz'}, '', 'draws transformed whole (no batches)'),
    # --- Batch 32's fixes reverted one at a time ----------------------------------
    ('b32-def-not-skipped', 'batch 32 (5)', [(VH, '\t\telse if (opcode == SHADER_OPCODE_DEF)\n\t\t\ti += 1 + 5;\n', '', 1)],
     {'main', 'fuzz'}, '', 'a def\'s register and floats parsed as instructions'),
    ('b32-comment-bit31', 'batch 32 (5)', [(VH, 'const uint32_t opcode = t & (SHADER_PARAMETER_BIT | 0xffffu);',
        'const uint32_t opcode = t & 0xffffu;', 1)], {'main', 'fuzz'}, '', 'a parameter token taken for a comment or a def'),
    ('b32-no-array-limit', 'batch 32 (4)', [(SD, '{ return count <= uint64_t(PTRDIFF_MAX) / size; }', '{ return count == count; }', 1)],
     {'main', 'fuzz'}, '', 'arrays beyond PTRDIFF_MAX bytes not refused'),
    ('b32-catch-bad-alloc-only', 'batch 32 (4)', [(SD, 'catch (const std::exception &)', 'catch (const std::bad_alloc &)', 9),
        (RC, 'catch (const std::exception &)', 'catch (const std::bad_alloc &)', 4)], set(), 'none',
     'only std::bad_alloc caught: equivalent while the array limit holds (no other exception is reachable; a '
     'replaceable operator new may throw only std::bad_alloc, so no test can inject another)'),
    ('b32-reset-no-credit', 'batch 32 (3)', [(SD, '\t\tm_used -= credit;\n', '', 1),
        (SD, '\t\tm_used += credit;\t// destroyTexture below takes the old charges off again\n', '', 1)], {'main'}, '',
     'reset charges the new buffers on top of the old'),
    ('b32-reset-destroy-first', 'batch 32 (3)', [(SD, '\t\tm_used -= credit;\n', '\t\tdestroyTexture(m_backBuffer), destroyTexture(m_depthBuffer);\n', 1),
        (SD, '\t\tm_used += credit;\t// destroyTexture below takes the old charges off again\n', '', 1)], {'main'}, '',
     'reset destroys the old buffers first (a failed reset leaves none)'),
    ('b32-recorder-shadow-keeps', 'batch 32 (2)', [(RC,
        '\t\tm_target.destroyBuffer(h);\n\t\tif (m_impl->st.stream == h)\n\t\t\tm_impl->st.stream = BufferHandle{ 0 };\n'
        '\t\tif (m_impl->st.indices == h)\n\t\t\tm_impl->st.indices = BufferHandle{ 0 };\n',
        '\t\tm_target.destroyBuffer(h);\n', 1)], {'main', 'fuzz'}, '', 'the recorder\'s shadow keeps a buffer it destroyed in the target'),
    # --- Batch 36b's reference decisions reverted (pinned by the GL test alone before batch 36c) --
    ('b36b-cube-faces-wrap', 'batch 36b (cube)', [(SD, 't->desc.type == TextureType::Cube ? uint32_t(TADDRESS_CLAMP) : ts[TSS_ADDRESSU]', 'ts[TSS_ADDRESSU]', 1),
        (SD, 't->desc.type == TextureType::Cube ? uint32_t(TADDRESS_CLAMP) : ts[TSS_ADDRESSV]', 'ts[TSS_ADDRESSV]', 1)], {'main'}, '',
     'cube faces wrap by ADDRESSU / ADDRESSV (Wine clamps D3D8 cube maps)'),
    ('b36b-power0-specular-skipped', 'batch 36b (F7)', [(SD, '\t\t\tif (specular && ndotl > 0.0f)\n', '\t\t\tif (specular && ndotl > 0.0f && m_material.power > 0.0f)\n', 1)],
     {'main'}, '', 'no specular at a material power of 0'),
    ('b36b-magnified-at-level-0', 'batch 36b (F1)', [(SD, 'const bool magnify = lod <= float(base);', 'const bool magnify = lod <= 0.0f;', 1)], {'main'}, '',
     'magnification decided at level 0, not at the base'),
    # --- Batch 36c --------------------------------------------------------------
    ('c36-locked-target-drawn', 'batch 36c (E)', [(SD, '\tif (m_rt->level(0, 0).locked)\n', '\tif (false)\n', 1)], {'main'}, '',
     'a draw into a locked render target'),
    ('c36-locked-target-cleared', 'batch 36c (E)', [(SD, '\tif (rt->level(0, 0).locked)\n', '\tif (false)\n', 1)], {'main'}, '',
     'a clear of a locked render target'),
]

CONFIGS = {
    'asan': ['g++', '-std=c++17', '-g', '-O1', '-fno-omit-frame-pointer', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined'],
    'clang': ['clang++', '-std=c++17', '-g', '-O1', '-fno-omit-frame-pointer', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined'],
    'o2': ['g++', '-std=c++17', '-g', '-O2'],
}
UNITS = ['Common', 'DetMath', 'Recorder', 'SoftwareDevice', 'Texels']
FAILED = re.compile(r'^FAIL|runtime error|AddressSanitizer|LeakSanitizer|UndefinedBehaviorSanitizer', re.M)


def run(cmd, log, timeout, cwd=None):
    with open(log, 'w') as f:
        try:
            return subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, timeout=timeout, cwd=cwd).returncode
        except subprocess.TimeoutExpired:
            f.write('\nTIMEOUT\n')
            return 'timeout'


def first_failure(log):
    with open(log, errors='replace') as f:
        text = f.read()
    m = FAILED.search(text)
    if m:
        line = text[m.start():].split('\n', 1)[0]
        return line[:150]
    return 'TIMEOUT' if 'TIMEOUT' in text else ''


def build_and_run(name, edits, config, out):
    d = os.path.join(out, name)
    shutil.rmtree(d, ignore_errors=True)
    shutil.copytree(os.path.join(LIB, 'Include'), os.path.join(d, 'Include'))
    shutil.copytree(os.path.join(LIB, 'Source'), os.path.join(d, 'Source'))
    for rel, old, new, count in edits:
        p = os.path.join(d, rel)
        with open(p) as f:
            s = f.read()
        if s.count(old) != count:
            return {'error': '%s: the pattern occurs %d times, not %d (the source changed: update the mutant)' % (rel, s.count(old), count)}
        with open(p, 'w') as f:
            f.write(s.replace(old, new))
    cc = CONFIGS[config] + ['-ffp-contract=off', '-I' + os.path.join(d, 'Include'), '-I' + os.path.join(d, 'Source')]
    objs = []
    for u in UNITS:
        o = os.path.join(d, u + '.o')
        if run(cc + ['-c', os.path.join(d, 'Source', u + '.cpp'), '-o', o], os.path.join(d, 'build-%s.log' % u), 600) != 0:
            return {'error': 'the library does not build (%s, see %s)' % (u, d)}
        objs.append(o)
    lib = os.path.join(d, 'lib.a')
    subprocess.run(['ar', 'rcs', lib] + objs, check=True)
    result = {}
    for test, src, args, timeout in (('main', 'render_backend.cpp', ['--golden', GOLDEN, '--out', os.path.join(d, 'out')], 600),
                                     ('fuzz', 'render_backend_fuzz.cpp', [], 1200)):
        exe = os.path.join(d, 't_' + test)
        if run(cc + [os.path.join(TESTS, src), lib, '-o', exe], os.path.join(d, 'build-%s.log' % test), 600) != 0:
            return {'error': 'the %s test does not build (see %s)' % (test, d)}
        os.makedirs(os.path.join(d, 'out'), exist_ok=True)
        log = os.path.join(d, test + '.log')
        start = time.time()
        rc = run([exe] + args, log, timeout, cwd=d)
        why = first_failure(log)
        result[test] = {'killed': rc != 0 or bool(why), 'rc': rc, 'why': why or ('exit %s' % rc), 'seconds': time.time() - start}
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--config', choices=sorted(CONFIGS), default='asan')
    ap.add_argument('--out')
    ap.add_argument('-j', type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument('--only')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    if a.check:
        wrong = 0
        for name, _, edits, _, _, _ in MUTANTS:
            for rel, old, _, count in edits:
                with open(os.path.join(LIB, rel)) as f:
                    n = f.read().count(old)
                if n != count:
                    print('%s: %s: the pattern occurs %d times, not %d' % (name, rel, n, count))
                    wrong += 1
        print('render_backend_mutants: %d mutants, %d pattern(s) wrong' % (len(MUTANTS), wrong))
        return 1 if wrong else 0
    if a.list:
        for name, origin, _, killers, needs, why in MUTANTS:
            print('%-34s %-20s expected: %-10s %s%s' % (name, origin, '+'.join(sorted(killers)) or 'survives', why,
                                                       ' [needs a sanitizer]' if needs == 'asan' else ''))
        return 0
    out = os.path.abspath(a.out or os.path.join(REPO, 'build', 'render-backend-mutants-' + a.config))
    if not out.startswith(os.path.join(REPO, 'build') + os.sep) and not out.startswith('/var/tmp/'):
        print('render_backend_mutants: --out must lie under build/ or /var/tmp (scratch)')
        return 2
    os.makedirs(out, exist_ok=True)
    chosen = [m for m in MUTANTS if not a.only or m[0] in a.only.split(',')]
    jobs = [('base', [], set(), '', 'the unmutated library')] + [(m[0], m[2], m[3], m[4], m[5]) for m in chosen]
    with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        results = dict(zip([j[0] for j in jobs], pool.map(lambda j: build_and_run(j[0], j[1], a.config, out), jobs)))
    status = 0
    print('| Mutant | Expected | main | fuzz | Verdict |')
    print('| --- | --- | --- | --- | --- |')
    for name, _, killers, needs, why in jobs:
        r = results[name]
        if 'error' in r:
            print('| %s | | | | ERROR: %s |' % (name, r['error']))
            status = 1
            continue
        cell = lambda t: ('killed: %s (%.0f s)' % (r[t]['why'], r[t]['seconds'])) if r[t]['killed'] else 'passed (%.0f s)' % r[t]['seconds']
        actual = {t for t in ('main', 'fuzz') if r[t]['killed']}
        if name == 'base':
            verdict = 'ok' if not actual else 'FAIL: the unmutated library fails'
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
        print('| %s | %s | %s | %s | %s |' % (name, '+'.join(sorted(killers)) or ('survives' if name != 'base' else 'passes'),
                                             cell('main'), cell('fuzz'), verdict))
    print('render_backend_mutants: %s (%s, %d mutants, logs in %s)' % ('PASS' if status == 0 else 'FAIL', a.config, len(chosen), out))
    return status


if __name__ == '__main__':
    sys.exit(main())
