#!/usr/bin/env python3
"""slink.py TREE TARGET OUT_EXE ORIG_OBJ=NEW_SRC [...]: compiles NEW_SRC with ORIG_OBJ's command into OUT_EXE.d/,
and links TARGET's objects with those in place of the originals into OUT_EXE (the tree is not changed)."""
import os, shlex, subprocess, sys
tree, target, out = sys.argv[1:4]
subs = dict(a.split('=', 1) for a in sys.argv[4:])
cmds = subprocess.run(['ninja', '-C', tree, '-t', 'commands', target], capture_output=True, text=True, check=True).stdout.splitlines()
link = cmds[-1]
work = os.path.abspath(out) + '.d'
os.makedirs(work, exist_ok=True)
for i, (obj, src) in enumerate(subs.items()):
    comp = [c for c in cmds if (' -o ' + obj + ' ') in c]
    assert len(comp) == 1, (obj, len(comp))
    words = shlex.split(comp[0])
    new_obj = os.path.join(work, '%d.o' % i)
    words[words.index('-o') + 1] = new_obj
    words[words.index('-c') + 1] = os.path.abspath(src)
    words = [w for j, w in enumerate(words) if w not in ('-MD',) and not (w in ('-MT', '-MF') or (j and words[j - 1] in ('-MT', '-MF')))]
    subprocess.run(words, cwd=tree, check=True)
    assert (' ' + obj + ' ') in link, obj
    link = link.replace(' ' + obj + ' ', ' ' + new_obj + ' ')
words = shlex.split(link.split('&&')[1])
words[words.index('-o') + 1] = os.path.abspath(out)
words = [w for w in words if not w.startswith('-Wl,--dependency-file')] + ['-Wl,-S']
subprocess.run(words, cwd=tree, check=True)
print('linked', out)
