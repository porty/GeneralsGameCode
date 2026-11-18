#!/usr/bin/env python3
"""Mutation check of the tests of the renderer's native units
(Core/Libraries/Source/RenderBackend/WW3D2Native; docs/headless-milestone.md,
batch 35b): Registry.cpp against native_ww3d2_registry (ww3d2_registry.cpp,
its phases run as processes of their own) and WWMathD3D.cpp against
native_ww3d2_link_zh (ww3d2_link.cpp, the renderer linked whole).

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


def prepare(tree):
    """Per test program: its units' compile commands and its link command."""
    info = {}
    for unit, target in TESTS.items():
        compiles, link = commands(tree, target)
        if unit not in compiles:
            sys.exit('%s: no compile command for %s in %s' % (target, unit, tree))
        info[unit] = (compiles[unit], link)
    return info


def build_and_run(name, unit, edits, tree, info, out):
    d = os.path.join(out, name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    text = open(os.path.join(NATIVE, unit)).read()
    for old, new, count in edits:
        n = text.count(old)
        if n != count:
            return 'error: %r occurs %d times, not %d' % (old[:60], n, count), ''
        text = text.replace(old, new)
    src = os.path.join(d, unit)
    with open(src, 'w') as f:
        f.write(text)
    compile_cmd, link_cmd = info[unit]
    args = shlex.split(compile_cmd)
    obj_index = args.index('-o') + 1
    tree_obj = args[obj_index]
    obj = os.path.join(d, unit + '.o')
    args[obj_index] = obj
    args = [src if a.endswith('/' + unit) and not a.startswith('-') else a for a in args]
    if run(args, os.path.join(d, 'compile.log'), 900, cwd=tree) != 0:
        return 'build failed', 'compile.log'
    # The link command is a shell line (": && c++ ... && :"): edited as text.
    exe = os.path.join(d, 't_' + TESTS[unit])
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
    a = ap.parse_args()
    if a.check:
        bad = 0
        for name, unit, edits, _, _ in MUTANTS:
            with open(os.path.join(NATIVE, unit)) as f:
                text = f.read()
            for old, _, count in edits:
                n = text.count(old)
                if n != count:
                    print('%s: %s: the pattern occurs %d times, not %d' % (name, unit, n, count))
                    bad += 1
        names = [m[0] for m in MUTANTS]
        dup = sorted({n for n in names if names.count(n) > 1})
        if dup:
            print('duplicate names: ' + ' '.join(dup))
        print('ww3d2_native_mutants: %d mutants, %d pattern(s) wrong' % (len(MUTANTS), bad + len(dup)))
        return 1 if bad or dup else 0
    if a.list:
        for name, unit, _, expect, why in MUTANTS:
            print('%-30s %-14s %-7s %s' % (name, unit, expect, why))
        return 0
    tree = os.path.abspath(a.tree)
    subprocess.run(['ninja', '-C', tree, '-j8'] + list(TESTS.values()), check=True, capture_output=True)
    info = prepare(tree)
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    only = set(x for x in a.only.split(',') if x)
    chosen = [m for m in MUTANTS if not only or m[0] in only]
    jobs = [('unmutated-' + unit.split('.')[0], unit, [], 'pass', 'the copy as it is') for unit in TESTS] + chosen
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
