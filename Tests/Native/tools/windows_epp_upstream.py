#!/usr/bin/env python3
"""The Windows text of the port against upstream's, across an upstream merge.

    windows_epp_upstream.py pair PORT_TREE PORT_SRC UP_TREE UP_SRC OUTDIR [JOBS]
    windows_epp_upstream.py compare BEFORE_OUTDIR AFTER_OUTDIR

windows_epp_hash.py shows that a commit leaves the Windows text alone; a merge
changes all of it. What must stay is the set of differences between the port
and upstream (docs/handoff.md, batch 51). So:

 1. `git archive` four snapshots: the port before the merge, upstream's old
    merge base, the merged tree, upstream's merged commit.
 2. Configure a MinGW i686 tree for each (the same options; debug, and again
    release) with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON.
 3. `pair` the port with the base, and the merged tree with upstream. It runs
    each unit of either tree with -E -P (the date and time fixed, paths replaced) and
    writes the diff of the two texts, upstream's as the old side: OUTDIR has
    one file for each different diff and units.tsv, "<object>\\t<diff, SAME or
    why none>\\t<lines>".
 4. `compare` the two: each unit's added and removed lines as a set, with the
    line numbers of assertions and the folders of moved files taken out. It
    prints the units whose set changed, grouped by how. Each group needs an
    explanation.
"""
import collections
import concurrent.futures as cf
import hashlib
import json
import multiprocessing
import os
import re
import shlex
import subprocess
import sys
import tempfile


def units(tree):
    found = {}
    for u in json.load(open(tree + '/compile_commands.json')):
        a = shlex.split(u['command'])
        if '-o' in a:  # not a resource script
            found[a[a.index('-o') + 1].replace(tree + '/', '')] = u
    return found


def text(unit, tree, source):
    a = shlex.split(unit['command'])
    b, i = [], 0
    while i < len(a):
        if a[i] == '-o':
            i += 2
            continue
        if a[i] != '-c':
            b.append(a[i])
        i += 1
    p = subprocess.run(b[:-1] + ['-D__TIME__="T"', '-D__DATE__="D"', '-Wno-builtin-macro-redefined', '-E', '-P', b[-1]],
                       cwd=unit['directory'], capture_output=True)
    return p.stdout.decode('latin1').replace(tree, '@B@').replace(source, '@S@') if p.returncode == 0 else None


def pair_one(name):
    port_tree, port_src, up_tree, up_src, out = PAIR
    if name not in PORT:
        return name, 'UPONLY', 0
    if name not in UP:
        return name, 'PORTONLY', 0
    old, new = text(UP[name], up_tree, up_src), text(PORT[name], port_tree, port_src)
    if old is None or new is None:
        return name, 'FAIL' + ('-UP' if old is None else '') + ('-PORT' if new is None else ''), 0
    if old == new:
        return name, 'SAME', 0
    with tempfile.TemporaryDirectory() as d:
        for side, t in (('a', old), ('b', new)):
            with open(os.path.join(d, side), 'w', encoding='latin1') as f:
                f.write(t)
        diff = subprocess.run(['diff', '-U0', d + '/a', d + '/b'], capture_output=True).stdout.decode('latin1')
    lines = [l for l in diff.split('\n')[2:] if not l.startswith('@@')]
    diff = '\n'.join(lines)
    h = hashlib.sha256(diff.encode()).hexdigest()[:16]
    path = '%s/%s.diff' % (out, h)
    if not os.path.exists(path):
        with open(path, 'w', encoding='latin1') as f:
            f.write(diff)
    return name, h, len(lines)


def pair(args):
    global PAIR, PORT, UP
    PAIR = [os.path.abspath(a) for a in args[:5]]
    PORT, UP = units(PAIR[0]), units(PAIR[2])
    os.makedirs(PAIR[4], exist_ok=True)
    jobs = int(args[5]) if len(args) > 5 else 8
    with cf.ProcessPoolExecutor(jobs, mp_context=multiprocessing.get_context('fork')) as ex:
        result = list(ex.map(pair_one, sorted(set(PORT) | set(UP))))
    with open(PAIR[4] + '/units.tsv', 'w') as f:
        for r in result:
            f.write('%s\t%s\t%d\n' % r)
    print(dict(collections.Counter(r[1] if r[1].isupper() else 'DIFF' for r in result)))


def normal(line):
    body = ' '.join(line[1:].split())
    body = re.sub(r'(\.(?:h|cpp|inl)"), ?\d+', r'\1,N', body)
    return line[:1] + re.sub(r'@S@/(?:GeneralsMD|Generals|Core)/(?:\w+/)*', '@S@/', body)


def lines_of(out, h, cache={}):
    if (out, h) not in cache:
        c = collections.Counter()
        if h != 'SAME':
            with open('%s/%s.diff' % (out, h), encoding='latin1') as f:
                c.update(normal(l) for l in f.read().split('\n') if l[1:].strip())
        for l in [l for l in c if l[0] == '+']:  # differed by what normal() takes out
            n = min(c[l], c['-' + l[1:]])
            c[l] -= n
            c['-' + l[1:]] -= n
        cache[out, h] = +c
    return cache[out, h]


def compare(args):
    before_dir, after_dir = args
    before, after = ({l.split('\t')[0]: l.split('\t')[1] for l in open(d + '/units.tsv')} for d in args)

    def target(o):
        m = re.search(r'CMakeFiles/([^/]+)\.dir/', o)
        return (m[1] if m else '') + '/' + os.path.basename(o)
    new = collections.defaultdict(list)
    for o in after:
        if o not in before:
            new[target(o)].append(o)
    for o in [o for o in before if o not in after]:  # moved within its target
        if len(new.get(target(o), [])) == 1:
            before[new[target(o)].pop()] = before.pop(o)
    same, groups = collections.Counter(), collections.defaultdict(list)
    for o in sorted(set(before) | set(after)):
        b, a = before.get(o, '(none)'), after.get(o, '(none)')
        kinds = [k if k.isupper() or k == '(none)' else 'DIFF' for k in (b, a)]
        if all(k in ('SAME', 'DIFF') for k in kinds):
            x, y = lines_of(before_dir, b), lines_of(after_dir, a)
            if x == y:
                same['no difference' if not y else 'the same differences'] += 1
            else:
                groups[tuple(sorted(x - y)), tuple(sorted(y - x))].append(o)
        elif b == a:
            same[a] += 1
        else:
            groups[' -> '.join(kinds)].append(o)
    print('unchanged:', dict(same))
    for how, objects in sorted(groups.items(), key=lambda g: -len(g[1])):
        names = ' '.join(os.path.basename(o).rsplit('.', 1)[0] for o in objects[:20])
        print('== %d unit(s)%s: %s%s' % (len(objects), ' ' + how if isinstance(how, str) else '', names, ' ...' if len(objects) > 20 else ''))
        if not isinstance(how, str):
            for label, ls in zip(('gone', 'new'), how):
                for l in ls[:6]:
                    print('   %s %s' % (label, l[:160]))
                if len(ls) > 6:
                    print('   %s ... (%d lines)' % (label, len(ls)))


if __name__ == '__main__':
    commands = {'pair': (pair, (6, 5)), 'compare': (compare, (2,))}
    if len(sys.argv) < 2 or sys.argv[1] not in commands or len(sys.argv) - 2 not in commands[sys.argv[1]][1]:
        sys.exit(__doc__)
    commands[sys.argv[1]][0](sys.argv[2:])
