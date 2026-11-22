#!/usr/bin/env python3
"""Mutation check of the tests of the renderer's native units
(Core/Libraries/Source/RenderBackend/WW3D2Native; docs/headless-milestone.md,
batch 35b): Registry.cpp against native_ww3d2_registry (ww3d2_registry.cpp,
its phases run as processes of their own) and WWMathD3D.cpp against
native_ww3d2_link_zh (ww3d2_link.cpp, the renderer linked whole). Batch 41b:
the engine's native shadows of the W3D device (the tree's generated
native_shadow files: W3DShaderManager.cpp's detail level, W3DVolumetricShadow
.cpp's downcasts) against the retail ctests that hold them (the W3D engine
linked with the mutant, run with the ctest's own command and environment;
--engine to include them: each is minutes, and needs the retail installs).

Each mutant is one small change to a copy of the unit (the source tree is
never written): the batch 35 review's surviving kinds and each batch 35b fix
reverted alone. The unit is compiled with the configured tree's own command
for it (`ninja -t commands`), into the test program's link in place of the
tree's object (in a copy of the archive when the unit is in one), and the
test runs; a mutant is killed when it fails (a FAIL line, a sanitizer
report, a nonzero exit, a crash or a timeout). The run fails when a mutant
expected to be killed survives, or when the unmutated copy does not pass.
Mutants marked 'none' are equivalent (the table says why).

    python3 -I Tests/Native/tools/ww3d2_native_mutants.py [--tree build/b31-asan] [--out DIR] [-j N]
        [--only NAME[,NAME...]] [--list] [--check]

--check only verifies that every mutant's pattern occurs as often as the
table says in the current source, and that the names are unique (no build).
--tree is a configured native tree with RTS_BUILD_RENDER_BACKEND on (its
test programs are built first); --out defaults to build/ww3d2-native-mutants
under the repository. HOME and TMPDIR are the caller's: set them to scratch
directories before running.
"""

import argparse
import concurrent.futures
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
NATIVE = os.path.join(REPO, 'Core', 'Libraries', 'Source', 'RenderBackend', 'WW3D2Native')
SUPP = os.path.join(REPO, 'Tests', 'Native', 'Data', 'ubsan_ww3d2.supp')
FAILED = re.compile(r'FAIL|ASSERTION FAILURE|runtime error|AddressSanitizer|LeakSanitizer')

REG = 'Registry.cpp'
MATH = 'WWMathD3D.cpp'
TESTS = {REG: 'native_ww3d2_registry_test', MATH: 'native_ww3d2_link_zh_test'}

# The engine's shadow units (batch 41b): unit key -> (the shadow file below the
# tree, the engine target, the ctest run).
LOD_ZH, LOD_G = 'zh:W3DShaderManager.cpp', 'generals:W3DShaderManager.cpp'
VOL_ZH, VOL_G = 'zh:W3DVolumetricShadow.cpp', 'generals:W3DVolumetricShadow.cpp'
SWEEP_LOD, SWEEP_CPU = 'zh-sweep:W3DShaderManager.cpp', 'zh-sweep:cpudetect.cpp'
ENGINE = {
    LOD_ZH: ('native_shadow/core/device/W3DDevice/GameClient/W3DShaderManager.cpp', 'native_w3d_engine', 'native_retail_zh_w3d_menu_gpu'),
    LOD_G: ('native_shadow/core/device/W3DDevice/GameClient/W3DShaderManager.cpp', 'native_w3d_engine_generals', 'native_retail_generals_w3d_menu_gpu'),
    VOL_ZH: ('native_shadow/zh/devicesrc/W3DDevice/GameClient/Shadow/W3DVolumetricShadow.cpp', 'native_w3d_engine', 'native_retail_zh_w3d_match_high'),
    VOL_G: ('native_shadow/generals/devicesrc/W3DDevice/GameClient/Shadow/W3DVolumetricShadow.cpp', 'native_w3d_engine_generals',
            'native_retail_generals_w3d_match_high'),
    # (batch 41c) The detail level and cpudetect's test signature against the sweep over CPUs.
    SWEEP_LOD: ('native_shadow/core/device/W3DDevice/GameClient/W3DShaderManager.cpp', 'native_w3d_engine', 'native_retail_zh_w3d_detail_cpus'),
    SWEEP_CPU: ('native_shadow/core/WWLib/cpudetect.cpp', 'native_w3d_engine', 'native_retail_zh_w3d_detail_cpus'),
}
SHADOW_PATCHES = os.path.join(REPO, 'Core', 'Libraries', 'Source', 'NativeShadow', 'patches')


def _patch(name, ext):
    with open(os.path.join(SHADOW_PATCHES, name + ext)) as f:
        return f.read()

# name: (file, [(old, new, count)], expected 'killed' or 'none', why)
MUTANTS = [
    # --- The batch 35 review's surviving Registry mutants (Fable 5.2) --------
    ('r01-never-written', REG, [('\twriteFile(g_backingPath, text);\n}', '\t(void)text;\n}', 1)], 'killed', 'the backing file is never written'),
    ('r02-never-loaded', REG, [('const char *file = std::getenv("RTS_REGISTRY_FILE");\n\tif (!file || !*file)',
                                'const char *file = nullptr;\n\tif (!file || !*file)', 1)], 'killed', 'the backing file is never loaded'),
    ('r03-tree-prefix-siblings', REG, [('const std::string prefix = id + "\\\\";', 'const std::string prefix = id;', 1)], 'killed',
     'Delete_Registry_Tree (and Save_Registry) take keys whose names start with the path'),
    ('r04-get-string-off-by-one', REG, [('.size() + 1 <= size_t(value_size)', '.size() + 1 < size_t(value_size)', 1)], 'killed',
     'Get_String refuses a buffer of exactly the string and its terminator'),
    ('r05-set-bin-ignores-read-only', REG, [('if (IsLocked || !buffer || buffer_size <= 0', 'if (!buffer || buffer_size <= 0', 1)], 'killed',
     'Set_Bin writes while read-only'),
    ('r06-load-ignores-read-only', REG, [('if (IsLocked || !filename || !old_path || !new_path)', 'if (!filename || !old_path || !new_path)', 1)],
     'killed', 'Load_Registry loads while read-only'),
    ('r07-tree-ignores-read-only', REG, [('\tLock lock;\n\tif (IsLocked)\n\t\treturn;\n\tconst std::string id = lower(normalize(path));\n\tstd::vector',
                                          '\tLock lock;\n\tconst std::string id = lower(normalize(path));\n\tstd::vector', 1)], 'killed',
     'Delete_Registry_Tree deletes while read-only'),
    ('r08-get-int-any-type', REG, [('\tif (!v || v->type != Type::Dword)\n\t\treturn def_value;\n\tint x', '\tif (!v)\n\t\treturn def_value;\n\tint x', 1)],
     'killed', 'Get_Int reads a value of another type'),
    ('r09-get-float-any-type', REG, [('\tif (!v || v->type != Type::Dword)\n\t\treturn def_value;\n\tfloat x', '\tif (!v)\n\t\treturn def_value;\n\tfloat x', 1)],
     'killed', 'Get_Float reads a value of another type'),
    # --- The batch 35b fixes reverted alone -----------------------------------
    ('b01-no-parents', REG, [('\t\tif (!part.empty())\n', '\t\tif (part == path)\n', 1)], 'killed', 'creating a key makes no parents'),
    ('b02-space-unescaped', REG, [('if (c > 0x20 && c < 0x7f && c != \'%\')', 'if (c >= 0x20 && c < 0x7f && c != \'%\')', 1)], 'killed',
     'a space written as itself (a field separator)'),
    ('b03-refused-file-written', REG, [('\tif (g_backing != Backing::File)\n\t\treturn;\n\tconst std::string text = serialize();',
                                        '\tif (g_backing == Backing::None)\n\t\treturn;\n\tconst std::string text = serialize();', 1)], 'killed',
     'a backing file this build cannot read is written over'),
    ('b04-link-followed', REG, [('(nofollow ? O_NOFOLLOW : 0)', '0', 1)], 'killed', 'a link at RTS_REGISTRY_FILE is followed'),
    ('b05-handle-generation', REG, [(' || k->second.generation != h->second.generation', '', 1)], 'killed',
     'a handle on a deleted key reaches a key made again'),
    ('b06-save-ini-semicolon', REG, [("c < 0x20 || c == 0x7f || c == ';')\n\t\t\t\treturn false;", 'c < 0x20 || c == 0x7f)\n\t\t\t\treturn false;', 1)],
     'killed', "Save_Registry writes a string with ';' (cut on load)"),
    ('b07-empty-ini', REG, [('section != nullptr && section->Is_Valid();', 'section != nullptr;', 1)], 'killed',
     'an INI with no section walks its end sentinel (the batch 35 crash)'),
    ('b08-no-value-limit', REG, [(' || size_t(buffer_size) > kMaxValueBytes)', ')', 1)], 'killed', 'a value over 1 MiB accepted'),
    ('b09-duplicate-keys', REG, [('if (key && id <= last)', 'if (key && id < last)', 1)], 'killed', 'a file listing a key twice accepted'),
    ('b10-in-place', REG, [('\tif (!ok || ::rename(tmp.c_str(), path.c_str()) != 0)\n\t{',
                            '\tif (ok)\n\t{\n\t\tFILE *same = std::fopen(path.c_str(), "wb");\n\t\tok = same && std::fwrite(text.data(), 1, text.size(), same) == text.size();\n\t\tif (same)\n\t\t\tstd::fclose(same);\n\t}\n\tif (true)\n\t{', 1)],
     'killed', 'the file rewritten in place (truncated, then written)'),
    ('b11-delete-value-not-saved', REG, [('\t\treindex(*k);\n\t\tsaveBackingFile();\n', '\t\treindex(*k);\n', 1)], 'killed',
     'Delete_Value not written to the file'),
    # --- WWMathD3D.cpp (batch 35, unchecked by mutation until now) ------------
    ('m01-not-transposed', MATH, [('\tdxm.m[0][1] = m[1][0];\n\tdxm.m[0][2] = m[2][0];\n\tdxm.m[0][3] = m[3][0];',
                                   '\tdxm.m[0][1] = m[0][1];\n\tdxm.m[0][2] = m[0][2];\n\tdxm.m[0][3] = m[0][3];', 1)], 'killed',
     "To_D3DMATRIX(Matrix4x4)'s first row not transposed"),
    ('m02-back-not-transposed', MATH, [('\tm[0][1] = dxm.m[1][0];', '\tm[0][1] = dxm.m[0][1];', 1)], 'killed', 'To_Matrix4x4 one element untransposed'),
    ('m03-affine-w', MATH, [('\tdxm.m[3][3] = 1.0f;', '\tdxm.m[3][3] = 0.0f;', 1)], 'killed', "To_D3DMATRIX(Matrix3D)'s w not 1"),
    ('m04-translation-column', MATH, [('\tdxm.m[3][0] = m[0][3];\n\tdxm.m[3][1] = m[1][3];\n\tdxm.m[3][2] = m[2][3];\n\tdxm.m[3][3] = 1.0f;',
                                       '\tdxm.m[3][0] = 0.0f;\n\tdxm.m[3][1] = m[1][3];\n\tdxm.m[3][2] = m[2][3];\n\tdxm.m[3][3] = 1.0f;', 1)],
     'killed', "To_D3DMATRIX(Matrix3D) drops the x translation"),
]

# --- The engine's shadows (batch 41b; --engine) ---------------------------
# The detail level (w3dshadermanager-lod*: a GPU's renderer and an
# unclassified CPU mapped to GameLOD's presets, its clock at least the
# presets'): against the menu run "on a GPU" (the test driver's hooks), whose
# level must be High. The HLOD downcasts (w3dvolumetricshadow-hlod): against
# the High match, whose UBSan report the cast makes (sanitizer trees).
ENGINE_MUTANTS = [
    ('l01-lod-shadow-deleted', LOD_ZH, [(_patch('w3dshadermanager-lod-chip', '.new'), _patch('w3dshadermanager-lod-chip', '.old'), 1),
                                        (_patch('w3dshadermanager-lod-cpu', '.new'), _patch('w3dshadermanager-lod-cpu', '.old'), 1)], 'killed',
     "the detail level's shadow deleted (W3DShaderManager.cpp's own text): Low on a GPU"),
    ('l02-chipset-unmapped', LOD_ZH, [(_patch('w3dshadermanager-lod-chip', '.new'), _patch('w3dshadermanager-lod-chip', '.old'), 1)], 'killed',
     "a GPU's renderer not mapped to a chipset class"),
    ('l03-cpu-unmapped', LOD_ZH, [('\tif (*cpuType == XX)\n\t\t*cpuType = P4;\n', '', 1)], 'killed',
     'an unclassified CPU left XX (GameLOD benchmarks it as a 1 GHz Pentium III)'),
    ('l04-clock-unfloored', LOD_ZH, [('\treturn measured < RTS_NATIVE_LOD_CLOCK_FLOOR ? RTS_NATIVE_LOD_CLOCK_FLOOR : measured;\n', '\treturn measured;\n', 1)], 'killed',
     'the measured clock as it is (0: Low, and the shell map off)'),
    ('l05-clock-floor-unmeasured-only', LOD_G, [('\treturn measured < RTS_NATIVE_LOD_CLOCK_FLOOR ? RTS_NATIVE_LOD_CLOCK_FLOOR : measured;\n', '\treturn measured <= 0 ? RTS_NATIVE_LOD_CLOCK_FLOOR : measured;\n', 1)], 'killed',
     "a low measured clock (Generals' test: 1200 MHz) kept: Low"),
    # (batch 41c, the review of 41b) The floor for CPUs cpudetect does not
    # class only (41b's rule): the menu test's host CPU decides whether it is
    # seen (an AMD Zen or most Intel models are unclassified: it survives
    # there), the sweep's classified signatures at low clocks kill it.
    ('l06-clock-floor-unclassified-only', SWEEP_LOD, [('\treturn measured < RTS_NATIVE_LOD_CLOCK_FLOOR ? RTS_NATIVE_LOD_CLOCK_FLOOR : measured;\n',
        '\tconst bool classified = (CPUDetectClass::Get_Processor_Manufacturer() == CPUDetectClass::MANUFACTURER_AMD && CPUDetectClass::Get_AMD_Processor() >= '
        'CPUDetectClass::AMD_PROCESSOR_ATHLON_025) || (CPUDetectClass::Get_Processor_Manufacturer() == CPUDetectClass::MANUFACTURER_INTEL && '
        'CPUDetectClass::Get_Intel_Processor() >= CPUDetectClass::INTEL_PROCESSOR_PENTIUM_III_MODEL_7); '
        'return (!classified || measured <= 0) && measured < RTS_NATIVE_LOD_CLOCK_FLOOR ? RTS_NATIVE_LOD_CLOCK_FLOOR : measured;\n', 1)], 'killed',
     "batch 41b's rule: a CPU cpudetect classes (a Sandy Bridge as a Pentium III) keeps a low clock: Low on a GPU"),
    ('l07-clock-floor-unmeasured-only-sweep', SWEEP_LOD, [('\treturn measured < RTS_NATIVE_LOD_CLOCK_FLOOR ? RTS_NATIVE_LOD_CLOCK_FLOOR : measured;\n', '\treturn measured <= 0 ? RTS_NATIVE_LOD_CLOCK_FLOOR : measured;\n', 1)],
     'killed', 'a measured clock under the presets kept (the sweep: 400 to 2400 MHz)'),
    ('c01-test-cpuid-ignored', SWEEP_CPU, [('\tif (!s_rtsTestCpuid || leaf > 1)\n\t\treturn false;\n', '\treturn false;\n', 1)], 'killed',
     "the test signature never answered: the host's own class for every entry"),
    ('c02-not-reclassified', SWEEP_CPU, [('\ts_rtsTestSignature = signature;\n\tCPUDetectInitClass::rtsNativeReclassify();\n', '\ts_rtsTestSignature = signature;\n', 1)],
     'killed', 'the CPU not classed again after a signature is set'),
    ('c03-vendor-registers-swapped', SWEEP_CPU, [('\t\tmemcpy(&regs[3], &s_rtsTestVendor[4], 4);\n\t\tmemcpy(&regs[2], &s_rtsTestVendor[8], 4);\n',
        '\t\tmemcpy(&regs[2], &s_rtsTestVendor[4], 4);\n\t\tmemcpy(&regs[3], &s_rtsTestVendor[8], 4);\n', 1)], 'killed',
     "the vendor's EDX and ECX words swapped: no Intel or AMD class"),
    ('v01-hlod-downcast-zh', VOL_ZH, [(_patch('w3dvolumetricshadow-hlod', '.new'), _patch('w3dvolumetricshadow-hlod', '.old'), 3),
                                      (_patch('w3dvolumetricshadow-hlod-assert', '.new'), _patch('w3dvolumetricshadow-hlod-assert', '.old'), 1)], 'killed',
     'every shadow caster cast to HLodClass (UBSan: a downcast to the wrong type; sanitizer trees only)'),
    ('v02-hlod-downcast-generals', VOL_G, [(_patch('w3dvolumetricshadow-hlod', '.new'), _patch('w3dvolumetricshadow-hlod', '.old'), 3),
                                           (_patch('w3dvolumetricshadow-hlod-assert', '.new'), _patch('w3dvolumetricshadow-hlod-assert', '.old'), 1)],
     'killed', "Generals' casters cast to HLodClass (UBSan; sanitizer trees only)"),
]


def run(cmd, log, timeout, cwd=None, env=None):
    with open(log, 'w') as f:
        try:
            return subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, timeout=timeout, cwd=cwd, env=env).returncode
        except subprocess.TimeoutExpired:
            f.write('\nTIMEOUT\n')
            return 'timeout'


def commands(tree, target):
    """The compile command of each unit and the final link command of TARGET."""
    out = subprocess.run(['ninja', '-C', tree, '-t', 'commands', target], capture_output=True, text=True, check=True).stdout
    lines = [l for l in out.splitlines() if l.strip()]
    link = lines[-1]
    compiles = {}
    for l in lines:
        m = re.search(r' -c (\S+)$', l) or re.search(r' -c (\S+) ', l)
        if m and ' -o ' in l:
            compiles[os.path.basename(m.group(1))] = l
    return compiles, link


def prepare(tree, engine_units=()):
    """Per test program: its units' compile commands and its link command."""
    info = {}
    for unit, target in list(TESTS.items()) + [(u, ENGINE[u][1]) for u in engine_units]:
        compiles, link = commands(tree, target)
        base = unit.split(':')[-1]
        if base not in compiles:
            sys.exit('%s: no compile command for %s in %s' % (target, base, tree))
        info[unit] = (compiles[base], link)
    return info


def source_of(tree, unit):
    return os.path.join(tree, ENGINE[unit][0]) if unit in ENGINE else os.path.join(NATIVE, unit)


def ctest_run(tree, test):
    """TEST's command, environment, failure pattern, directory and skip code (ctest's JSON)."""
    out = subprocess.run(['ctest', '--test-dir', tree, '--show-only=json-v1', '-R', '^%s$' % re.escape(test)], capture_output=True, text=True,
                         check=True).stdout
    tests = json.loads(out)['tests']
    if len(tests) != 1:
        sys.exit('ctest: no single test %s in %s' % (test, tree))
    props = {p['name']: p['value'] for p in tests[0].get('properties', [])}
    env = dict(os.environ)
    for kv in props.get('ENVIRONMENT', []):
        k, _, v = kv.partition('=')
        env[k] = v
    for kv in props.get('ENVIRONMENT_MODIFICATION', []):
        k, _, op = kv.partition('=')
        how, _, v = op.partition(':')
        if how == 'set':
            env[k] = v
        elif how == 'unset':
            env.pop(k, None)
    fail = re.compile('|'.join(props.get('FAIL_REGULAR_EXPRESSION', [])) or r'$^')
    return tests[0]['command'], env, fail, props.get('WORKING_DIRECTORY', tree), int(props.get('SKIP_RETURN_CODE', -1))


def build_and_run(name, unit, edits, tree, info, out):
    d = os.path.join(out, name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    text = open(source_of(tree, unit)).read()
    for old, new, count in edits:
        n = text.count(old)
        if n != count:
            return 'error: %r occurs %d times, not %d' % (old[:60], n, count), ''
        text = text.replace(old, new)
    base = unit.split(':')[-1]
    src = os.path.join(d, base)
    with open(src, 'w') as f:
        f.write(text)
    compile_cmd, link_cmd = info[unit]
    args = shlex.split(compile_cmd)
    obj_index = args.index('-o') + 1
    tree_obj = args[obj_index]
    obj = os.path.join(d, base + '.o')
    args[obj_index] = obj
    args = [src if a.endswith('/' + base) and not a.startswith('-') else a for a in args]
    if unit in ENGINE:
        # (The shadow's own includes of its directory: the shadow's.)
        args = args[:1] + ['-I' + os.path.dirname(source_of(tree, unit))] + args[1:]
    if run(args, os.path.join(d, 'compile.log'), 900, cwd=tree) != 0:
        return 'build failed', 'compile.log'
    # The link command is a shell line (": && c++ ... && :"): edited as text.
    exe = os.path.join(d, 't_' + (ENGINE[unit][1] if unit in ENGINE else TESTS[unit]))
    words = shlex.split(link_cmd)
    tree_exe = words[words.index('-o') + 1]
    link = link_cmd.replace(' -o ' + tree_exe, ' -o ' + shlex.quote(exe))
    if (' ' + tree_obj + ' ') in link:
        link = link.replace(' ' + tree_obj + ' ', ' ' + shlex.quote(obj) + ' ')
    else:
        # In an archive: a copy with the mutant's object as its member.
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
                    link = link.replace(path, copy)
                    break
        else:
            return 'build failed: no archive holds %s' % member, ''
    if run(['sh', '-c', link], os.path.join(d, 'link.log'), 900, cwd=tree) != 0:
        return 'build failed', 'link.log'
    if unit in ENGINE:
        # The ctest's run, the engine replaced by the mutant, its run directory the mutant's.
        cmd, env, fail, cwd, skip = ctest_run(tree, ENGINE[unit][2])
        tree_engine = os.path.join(tree, 'Tests', 'Native', ENGINE[unit][1])
        runs = os.path.join(tree, 'Tests', 'Native', 'retail_')
        cmd = [exe if a == tree_engine else (os.path.join(d, 'run') if a.startswith(runs) else a) for a in cmd]
        log = os.path.join(d, 'run.log')
        rc = run(cmd, log, 2400, cwd=cwd, env=env)
        with open(log, errors='replace') as f:
            body = f.read()
        if rc == skip:
            return 'error: skipped (exit %s)' % rc, ''
        m = fail.search(body)
        if rc != 0 or m:
            first = body[m.start():].split('\n', 1)[0][:150] if m else ('exit %s' % rc)
            return 'killed', first
        return 'survived', ''
    files = os.path.join(d, 'files')
    os.makedirs(files)
    env = dict(os.environ, UBSAN_OPTIONS='print_stacktrace=1:suppressions=' + SUPP)
    env.pop('RTS_REGISTRY_FILE', None)
    log = os.path.join(d, 'run.log')
    rc = run([exe, files], log, 600, cwd=d, env=env)
    with open(log, errors='replace') as f:
        body = f.read()
    m = FAILED.search(body)
    if rc != 0 or m:
        first = body[m.start():].split('\n', 1)[0][:150] if m else ('exit %s' % rc)
        return 'killed', first
    return 'survived', ''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tree', default=os.path.join(REPO, 'build', 'b31-asan'))
    ap.add_argument('--out', default=os.path.join(REPO, 'build', 'ww3d2-native-mutants'))
    ap.add_argument('-j', type=int, default=4)
    ap.add_argument('--only', default='')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--engine', action='store_true', help="the engine shadows' mutants too (minutes each; the retail installs)")
    a = ap.parse_args()
    tree = os.path.abspath(a.tree)
    if a.check:
        bad = 0
        for name, unit, edits, _, _ in MUTANTS + (ENGINE_MUTANTS if a.engine else []):
            with open(source_of(tree, unit)) as f:
                text = f.read()
            for old, _, count in edits:
                n = text.count(old)
                if n != count:
                    print('%s: %s: the pattern occurs %d times, not %d' % (name, unit, n, count))
                    bad += 1
        names = [m[0] for m in MUTANTS + ENGINE_MUTANTS]
        dup = sorted({n for n in names if names.count(n) > 1})
        if dup:
            print('duplicate names: ' + ' '.join(dup))
        print('ww3d2_native_mutants: %d mutants, %d pattern(s) wrong' % (len(MUTANTS) + (len(ENGINE_MUTANTS) if a.engine else 0), bad + len(dup)))
        return 1 if bad or dup else 0
    if a.list:
        for name, unit, _, expect, why in MUTANTS + ENGINE_MUTANTS:
            print('%-30s %-14s %-7s %s' % (name, unit, expect, why))
        return 0
    engine = ENGINE_MUTANTS if a.engine else []
    engine_units = sorted({m[1] for m in engine})
    subprocess.run(['ninja', '-C', tree, '-j%d' % max(1, a.j)] + list(TESTS.values()) + sorted({ENGINE[u][1] for u in engine_units}), check=True,
                   capture_output=True)
    info = prepare(tree, engine_units)
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    only = set(x for x in a.only.split(',') if x)
    chosen = [m for m in MUTANTS + engine if not only or m[0] in only]
    units = sorted({m[1] for m in chosen})
    jobs = [('unmutated-' + unit.replace(':', '-').split('.')[0], unit, [], 'pass', 'the copy as it is') for unit in units] + chosen
    with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        results = list(pool.map(lambda m: (m, build_and_run(m[0], m[1], m[2], tree, info, a.out)), jobs))
    bad = 0
    print('| Mutant | Unit | Expected | Result | First failure |')
    print('| --- | --- | --- | --- | --- |')
    for (name, unit, _, expect, why), (verdict, first) in results:
        ok = (expect == 'pass' and verdict == 'survived') or (expect == 'killed' and verdict == 'killed') or (expect == 'none' and verdict == 'survived')
        bad += not ok
        shown = 'passes' if expect == 'pass' and verdict == 'survived' else verdict
        print('| %s | %s | %s | %s%s | %s |' % (name, unit, expect, shown, '' if ok else ' **UNEXPECTED**', first.replace('|', '/')))
    print('%d mutant(s), %d unexpected' % (len(chosen), bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
