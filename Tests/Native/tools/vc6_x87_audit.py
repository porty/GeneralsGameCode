#!/usr/bin/env python3
# vc6_x87_audit.py [--func SUBSTR] [--kinds sum3,unrnd,recip,nan] [--all] OBJ...: symbolic linear sweep
# of the x87 code of VC6 objects (batch 47's audit). OBJ are the .obj files of a VC6 build (preset
# vc6, e.g. build/<tree>/GeneralsMD/Code/GameEngine/CMakeFiles/z_gameengine.dir/**/*.cpp.obj); needs
# llvm-objdump. One line per finding: object, function, offset, kind, expression.
# Builds an expression tree for every float value stored to memory or compared, then reports
#  sum3   a sum of three products (or three plain loads) whose association differs from the
#         text's left-to-right order, the terms ordered by the offset of their shared-base
#         operand (Vector3 / Matrix3D rows: X, Y, Z at +0, +4, +8): VC6 reassociates inlined
#         dot products, Length2 and Matrix3D::mul rows.
#  unrnd  an fsin/fcos/fpatan/fptan result (or a float function's st(0) return, e.g. Sin/Cos)
#         used in arithmetic or a comparison before any store rounds it.
#  recip  a multiplication by a constant (the reciprocal of a divisor folded by VC6).
#  nan-c0, nan-c3, nan-c0c3 (batch 51b)  a compare whose status word VC6 tests for C0 alone
#         (test ah,1: "less"), C3 alone (test ah,0x40: "equal") or both (test ah,0x41), never
#         for C2: an unordered compare (a NaN) sets all three, so it reads as "less" and
#         "equal" at once. The line gives ST(0) and the operand it is compared with, the mask
#         and the jump (taken for a NaN when it is jne, not taken when je). Whether that
#         differs from the native code depends on the source's relation: a > b compiled as
#         b < a (C0) is true for a NaN in VC6, false in C++; a >= b compiled as !(a < b) is
#         false in both; a == b (C3) is true in VC6, false in C++; a != b the reverse.
#         Only nan-c0 and nan-c3 are listed by default with --kinds nan; nan-c0c3 with
#         --kinds nan-c0c3 (or --kinds nan --all).
# Linear sweep, approximate: values carried across branches are kept as the sweep sees them, so
# loads through stack copies across a branch merge, sums reusing stored squares of another
# expression (CSE), and offsets after esp changes in other blocks can be missed or misnamed.
# A finding is a lead, not a verdict: check the disassembly, then the native expression.
import re, subprocess, sys, struct, collections

SHOW_OK = False
TRIG_CALLS = ('?Sin@@YAMM@Z', '?Cos@@YAMM@Z', '?Tan@@YAMM@Z', '?ACos@@YAMM@Z', '?ASin@@YAMM@Z',
              '_sin', '_cos', '_atan2', '_atan', '_tan', '__CIsin', '__CIcos', '__CIatan2', '__CIacos', '__CIasin', '__CIpow',
              '__CItan', '__CIatan', '__CIsqrt')

def real_val(name):
    m = re.match(r'__real@(\d)@([0-9a-f]{20})$', name)
    if not m: return None
    h = int(m.group(2), 16); sign = h >> 79; exp = (h >> 64) & 0x7fff; mant = h & ((1 << 64) - 1)
    if exp == 0: return 0.0
    return (-1) ** sign * mant / 2.0 ** 63 * 2.0 ** (exp - 16383)

MEMRE = re.compile(r'(byte|word|dword|qword|tbyte) ptr \[([^\]]*)\]')

def parse_mem(op):
    m = MEMRE.search(op)
    if not m: return None
    size, inner = m.group(1), m.group(2).replace(' ', '')
    mo = re.match(r'^([a-z]+)(?:\+([a-z]+)(?:\*(\d))?)?([+-]0x[0-9a-f]+)?$', inner)
    if mo:
        base = mo.group(1) + (('+' + mo.group(2) + ('*' + mo.group(3) if mo.group(3) else '')) if mo.group(2) else '')
        off = int(mo.group(4), 16) if mo.group(4) else 0
        return size, base, off
    return size, inner, 0

def leaf_key(e):
    return e[1] if e[0] == 'ld' else None

class Expr(tuple):
    pass

def mk(*a):
    return tuple(a)

def has_T(e, depth=0):
    if depth > 40: return False
    if e[0] == 'T': return True
    if e[0] in ('ld', 'c', 'int', 'unk', 'rnd', 'call'): return False
    return any(has_T(x, depth + 1) for x in e[1:] if isinstance(x, tuple))

def terms_of_sum(e):
    # flatten a tree of adds into its association: returns nested structure
    return e

def prod_slot(p):
    # a product's (base, offset) candidates: from its leaves (memory loads, possibly rounded temporaries)
    out = []
    def walk(x, d=0):
        if d > 6: return
        if x[0] == 'ld': out.append((x[2], x[3]))
        elif x[0] == 'rnd': walk(x[1], d + 1)
        elif x[0] in ('*', '+', '-', '/'): walk(x[1], d + 1); walk(x[2], d + 1)
        elif x[0] == 'neg': walk(x[1], d + 1)
    walk(p)
    return out

def is_prod(x):
    while x[0] == 'rnd': x = x[1]
    return x[0] == '*'

def strip(x):
    while x[0] == 'rnd': x = x[1]
    return x

def sum3_order(e):
    """e = (a + b) + c or a + (b + c): returns (first-pair terms, last term) or None."""
    if e[0] != '+': return None
    a, b = strip(e[1]), strip(e[2])
    if a[0] == '+' and b[0] != '+': return (a[1], a[2]), e[2]
    if b[0] == '+' and a[0] != '+': return (b[1], b[2]), e[1]
    return None

def slot_order(terms):
    """terms: 3 exprs. Find a base shared by all three with distinct offsets; return their offsets."""
    cands = [prod_slot(strip(t)) for t in terms]
    bases = set(b for b, _ in cands[0])
    for c in cands[1:]: bases &= set(b for b, _ in c)
    best = None
    for base in sorted(bases):
        offs = []
        for c in cands:
            o = sorted(set(off for b, off in c if b == base))
            offs.append(o)
        # each term should have exactly one offset at this base (a square has the same twice)
        if all(len(o) == 1 for o in offs) and len(set(o[0] for o in offs)) == 3:
            best = (base, [o[0] for o in offs])
            # prefer a base whose offsets are 4 apart (vector members)
            s = sorted(best[1])
            if s[1] - s[0] == 4 and s[2] - s[1] == 4: return best
            if s[1] - s[0] == 0x10 and s[2] - s[1] == 0x10: return best
    return best

def slot_order_n(terms):
    """Order the terms by the offsets of the loads behind them (through stored temporaries) at a
    base all terms share: each term's key is its sorted offsets there (a.x - b.x with a and b in one
    frame gives two offsets, both shifting with the member); the keys must differ."""
    cands = [prod_slot(strip(t)) for t in terms]
    bases = set(b for b, _ in cands[0])
    for c in cands[1:]: bases &= set(b for b, _ in c)
    best = None
    for base in sorted(bases):
        keys = [tuple(sorted(set(off for b, off in c if b == base))) for c in cands]
        if len(set(keys)) != len(terms): continue
        rank = sorted(keys)
        firsts = [k[0] for k in rank]
        steps = set(b - a for a, b in zip(firsts, firsts[1:]))
        cand = (base, [rank.index(k) * 4 for k in keys])
        if all(len(k) == 1 for k in keys) and (steps <= {4} or steps <= {0x10}): return cand
        if steps <= {4} or steps <= {0x10}: best = cand if best is None or len(best[2:]) else cand
        best = best or cand
    return best

def fmt(e, d=0):
    if d > 8: return '…'
    k = e[0]
    if k == 'ld': return '[%s%+#x]' % (e[2], e[3]) if e[3] else '[%s]' % e[2]
    if k == 'c': return '%.9g' % e[1] if isinstance(e[1], float) else str(e[1])
    if k == 'T': return '%s(…)' % e[1]
    if k == 'int': return 'int' + fmt(e[1], d + 1) if isinstance(e[1], tuple) else 'int'
    if k == 'unk': return '?'
    if k == 'call': return 'call:%s' % e[1]
    if k == 'rnd': return 'r(' + fmt(e[1], d + 1) + ')'
    if k in ('neg', 'abs', 'sqrt'): return '%s(%s)' % (k, fmt(e[1], d + 1))
    return '(%s %s %s)' % (fmt(e[1], d + 1), k, fmt(e[2], d + 1))

def scan(obj, ffilter=None):
    r = subprocess.run(['llvm-objdump', '-d', '-r', '--no-show-raw-insn', '--x86-asm-syntax=intel', obj],
                       capture_output=True, text=True)
    if r.returncode != 0:  # else it would look like an object with no candidates
        sys.exit('%s: llvm-objdump failed: %s' % (obj, r.stderr.strip()))
    out = r.stdout.splitlines()
    func = None
    st = []; mem = {}
    reports = []
    pending_reloc = None
    lines = []
    # attach relocations to the preceding instruction
    for l in out:
        m = re.search(r'IMAGE_REL_I386_(REL32|DIR32)\s+(\S+)', l)
        if m and lines and lines[-1][0] == 'ins':
            lines[-1][3].append(m.group(2)); continue
        m = re.match(r'^[0-9a-f]+ <(.*)>:$', l)
        if m: lines.append(('func', m.group(1), None, [])); continue
        m = re.match(r'^\s+([0-9a-f]+):\s+(\S+)\s*(.*)$', l)
        if m: lines.append(('ins', m.group(1), (m.group(2), m.group(3)), []))
    seen = set()
    def report(kind, off, text):
        key = (func, kind, text, off if kind.startswith('nan') else None)
        if key in seen: return
        seen.add(key); reports.append((func, off, kind, text))
    def get(i):
        while len(st) <= i: st.append(mk('unk'))
        return st[i]
    def setv(i, v):
        while len(st) <= i: st.append(mk('unk'))
        st[i] = v
    def push(v): st.insert(0, v)
    def pop():
        if st: st.pop(0)
    def sti(op):
        m = re.match(r'^st(?:\((\d)\))?$', op.strip())
        return int(m.group(1) or 0) if m else None
    espd = [0]
    def slot(base, off):
        if base == 'esp': return ('esp', off + espd[0])
        if base == 'ebp': return ('ebp', off)
        return None
    regs = {}
    cdecl_fix = [None]
    pushes = [0]
    def load(op, relocs):
        pm = parse_mem(op)
        if relocs:
            for r in relocs:
                v = real_val(r)
                if v is not None: return mk('c', v)
            return mk('ld', relocs[0], 'g:' + relocs[0], 0)
        if pm is None: return mk('unk')
        size, base, off = pm
        k = slot(base, off)
        if k in mem:
            return mem[k]
        if base == 'esp': return mk('ld', size, 'esp@', off + espd[0])
        return mk('ld', size, base, off)
    def check(e, off, ctx):
        # sums of three or more terms (products or plain loads, rounded temporaries end a sum):
        # VC6's association against the text's left-to-right one, the terms ordered by the
        # offset of an operand with a base all terms share
        def leaves(x):
            if x[0] == '+': return leaves(x[1]) + leaves(x[2])
            return [x]
        def shape(x, idx):
            if x[0] == '+': return frozenset([shape(x[1], idx), shape(x[2], idx)])
            return idx[id(x)]
        def walk(x, top, d=0):
            if d > 14 or not isinstance(x, tuple): return
            if x[0] == '+' and top:
                ts = leaves(x)
                if len(ts) >= 3:
                    kinds = set('prod' if strip(t)[0] == '*' else 'plain' if strip(t)[0] == 'ld' else 'other' for t in ts)
                    if 'other' not in kinds:
                        sl = slot_order_n(ts)
                        if sl:
                            base, offs = sl
                            idx = {id(t): o for t, o in zip(ts, offs)}
                            have = shape(x, idx)
                            src = sorted(offs); want = src[0]
                            for o in src[1:]: want = frozenset([want, o])
                            if have != want or SHOW_OK:
                                rank = {o: 'XYZW'[i] if i < 4 else str(i) for i, o in enumerate(src)}
                                def show(y):
                                    if y[0] == '+': return '(' + show(y[1]) + '+' + show(y[2]) + ')'
                                    return rank[idx[id(y)]]
                                report('sum%d-%s%s' % (len(ts), '+'.join(sorted(kinds)), '' if have != want else '-ok'), off, '%s %s %s%+#x: %s' % (ctx, show(x), base, min(offs), fmt(x)))
            for y in x[1:]:
                if isinstance(y, tuple): walk(y, x[0] != '+' , d + 1)
        walk(e, True)
    fcmp = [None]  # the last x87 compare: (offset, text), then its status word's mask
    rconst = {}  # byte registers' constants as the sweep sees them (mov bl, 1 / mov ebx, 0x41; batch 51c)
    BYTE_REGS = {'eax': 'al', 'ebx': 'bl', 'ecx': 'cl', 'edx': 'dl', 'ax': 'al', 'bx': 'bl', 'cx': 'cl', 'dx': 'dl',
                 'al': 'al', 'bl': 'bl', 'cl': 'cl', 'dl': 'dl', 'ah': 'ah', 'bh': 'bh', 'ch': 'ch', 'dh': 'dh'}
    for kind, a, b, relocs in lines:
        if kind == 'func':
            if a.startswith('$'): continue
            func = a; st = []; mem = {}; espd[0] = 0; regs.clear(); pushes[0] = 0; fcmp[0] = None; rconst.clear()
            continue
        if ffilter and (func is None or ffilter not in func): continue
        off = a; ins, args = b
        ops = [x.strip() for x in args.split(',')] if args else []
        if ins == 'call':
            for r in ('al', 'cl', 'dl', 'ah', 'ch', 'dh'): rconst.pop(r, None)
        elif ops and ins not in ('test', 'cmp', 'push') and not ins.startswith('j') and not ins.startswith('f') and ops[0] in BYTE_REGS:
            low = BYTE_REGS[ops[0]]
            kills = (low, low[0] + 'h') if ops[0].startswith('e') or len(ops[0]) == 2 and ops[0][1] == 'x' else (low,)
            for r in kills: rconst.pop(r, None)
            if ins == 'mov' and len(ops) == 2 and re.match(r'^(0x)?[0-9a-f]+$', ops[1]):
                rconst[low] = int(ops[1], 16) & 0xff
        if fcmp[0] is not None:
            # fnstsw ax; test ah, MASK; jcc (an fstp st(0) may come between). Batch 51c: so
            # may other instructions that leave ax and the x87 alone (VC6 schedules a mov, a
            # test of another register and its jcc there), and the mask may be a byte
            # register's constant (mov ecx, 1; ...; test cl, ah).
            c = fcmp[0]
            def byte_const(r):
                return rconst.get(r)
            if ins == 'fnstsw' and ops and ops[0] == 'ax':
                c['sw'] = True
            elif ins == 'test' and c.get('sw') and len(ops) == 2 and 'ah' in ops and 'mask' not in c:
                other = ops[1] if ops[0] == 'ah' else ops[0]
                try: c['mask'] = int(other, 16)
                except ValueError: c['mask'] = byte_const(other)
            elif ins.startswith('j') and 'mask' in c:
                m = c['mask']
                k = {0x1: 'nan-c0', 0x40: 'nan-c3', 0x41: 'nan-c0c3'}.get(m, 'nan-mask%s' % (hex(m) if m is not None else '?'))
                report(k, c['off'], '%s; test ah,%#x; %s (a NaN %s)' % (c['text'], m or 0, ins, 'jumps' if ins == 'jne' else 'falls through' if ins == 'je' else '?'))
                fcmp[0] = None
            elif ins.startswith('j') and 'mask' not in c and ins != 'jmp':
                pass  # a jump on another test's flags (test bl, bl; fnstsw ax; je): the status word waits
            elif (ins == 'fstp' and ops == ['st(0)']) or ins == 'fnstsw':
                pass
            elif not ins.startswith('f') and ins not in ('call', 'jmp', 'ret', 'sahf', 'lahf') and not (ops and re.match(r'^(e?ax|ah|al)$', ops[0])):
                pass  # leaves the status word (and ah) as it is
            else:
                if 'mask' in c:  # the mask used without a jump (a set of flags kept): listed as such
                    m = c['mask']
                    k = {0x1: 'nan-c0', 0x40: 'nan-c3', 0x41: 'nan-c0c3'}.get(m, 'nan-mask%s' % (hex(m) if m is not None else '?'))
                    report(k, c['off'], '%s; test ah,%#x; then %s %s' % (c['text'], m or 0, ins, args))
                elif c.get('sw'):  # the status word kept some other way (sahf, a store of ax): unread
                    report('nan-mask?', c['off'], '%s; fnstsw ax; then %s %s' % (c['text'], ins, args))
                fcmp[0] = None
        if cdecl_fix[0] is not None:
            if ins == 'add' and ops and ops[0] == 'esp':
                ops2 = ops[1]
                try:
                    if int(ops2, 16) <= cdecl_fix[0]: espd[0] -= int(ops2, 16)
                except ValueError: pass
            cdecl_fix[0] = None
        if ins == 'call':
            tgt = relocs[0] if relocs else args
            st = [mk('T', tgt) if tgt in TRIG_CALLS else mk('call', tgt)]
            espd[0] += 4 * pushes[0]; cdecl_fix[0] = 4 * pushes[0]; pushes[0] = 0
            for r in ('eax', 'ecx', 'edx'): regs.pop(r, None)
            continue
        if ins == 'ret': st = []; mem = {}; continue
        if ins == 'push': espd[0] -= 4; pushes[0] += 1; continue
        if ins == 'pop':
            espd[0] += 4; pushes[0] = max(0, pushes[0] - 1)
            if ops: regs.pop(ops[0], None)
            continue
        if ins in ('sub', 'add') and ops and ops[0] == 'esp':
            try:
                v = int(ops[1], 16); espd[0] += -v if ins == 'sub' else v
            except ValueError: pass
            continue
        if not ins.startswith('f'):
            if ins.startswith('j') or ins in ('test', 'cmp', 'nop'): continue
            dst = ops[0] if ops else None
            pm = parse_mem(dst) if dst else None
            if pm:
                k = slot(pm[1], pm[2])
                if ins == 'mov' and len(ops) == 2 and ops[1] in regs and k:
                    mem[k] = regs[ops[1]]
                elif k and k in mem:
                    del mem[k]
            elif dst and re.match(r'^e[a-z]{2}$', dst):
                if ins == 'mov' and len(ops) == 2:
                    src = ops[1]
                    if src in regs: regs[dst] = regs[src]
                    elif parse_mem(src) and 'dword' in src: regs[dst] = load(src, relocs)
                    else: regs.pop(dst, None)
                else:
                    regs.pop(dst, None)
            continue
        if not ins.startswith('f'): continue
        if ins in ('fsin', 'fcos'): setv(0, mk('T', ins)); continue
        if ins == 'fsincos': setv(0, mk('T', 'fsin')); push(mk('T', 'fcos')); continue
        if ins == 'fptan': setv(0, mk('T', 'fptan')); push(mk('c', 1.0)); continue
        if ins == 'fpatan': setv(1, mk('T', 'fpatan')); pop(); continue
        if ins == 'fsqrt': setv(0, mk('sqrt', get(0))); check(get(0), off, 'sqrt'); continue
        if ins == 'fchs': setv(0, mk('neg', get(0))); continue
        if ins == 'fabs': setv(0, mk('abs', get(0))); continue
        if ins in ('frndint', 'fscale', 'fprem', 'f2xm1', 'fyl2x', 'fxtract'): setv(0, mk('unk')); continue
        if ins == 'fld':
            i = sti(ops[0]) if ops else None
            push(get(i) if i is not None else load(ops[0], relocs)); continue
        if ins == 'fld1': push(mk('c', 1.0)); continue
        if ins == 'fldz': push(mk('c', 0.0)); continue
        if ins in ('fldpi', 'fldl2e', 'fldln2', 'fldlg2', 'fldl2t'): push(mk('c', ins)); continue
        if ins == 'fild': push(mk('int', load(ops[0], relocs))); continue
        if ins in ('fst', 'fstp'):
            i = sti(ops[0]) if ops else None
            v = get(0)
            if i is not None:
                setv(i, v)
            else:
                pm = parse_mem(ops[0])
                if has_T(v) and v[0] != 'T': report('unrnd', off, 'store ' + fmt(v))
                check(v, off, 'store')
                if pm:
                    size, base, o = pm
                    k = slot(base, o)
                    # a rounded temporary remembers its slot, so a sum of products of temporaries
                    # (e.g. delta.x * delta.x) still orders its terms by the temporaries' offsets
                    rv = (mk('rnd', v, k[0], k[1]) if k else mk('rnd', v)) if size == 'dword' else v
                    if k: mem[k] = rv
            if ins == 'fstp': pop()
            continue
        if ins in ('fist', 'fistp'):
            v = get(0)
            if has_T(v): report('unrnd', off, 'int ' + fmt(v))
            check(v, off, 'int')
            if ins == 'fistp': pop()
            continue
        if ins == 'fxch':
            i = sti(ops[0]) if ops else 1
            x, y = get(0), get(i); setv(0, y); setv(i, x); continue
        if ins in ('fcom', 'fcomp', 'fucom', 'fucomp', 'fcompp', 'fucompp', 'ftst', 'fcomi', 'fcomip', 'fucomi', 'fucomip'):
            v = get(0)
            other = None
            if ins in ('fcompp', 'fucompp'): other = get(1)
            elif ops and sti(ops[-1]) is not None and ins != 'ftst': other = get(sti(ops[-1]))
            elif ops: other = load(ops[0], relocs)
            for x in (v, other):
                if x is not None:
                    if has_T(x): report('unrnd', off, 'cmp ' + fmt(x) + ' vs ' + (fmt(other) if x is v and other else fmt(v)))
                    check(x, off, 'cmp')
            fcmp[0] = dict(off=off, text='%s %s vs %s' % (ins, fmt(v), fmt(other) if other is not None else '0' if ins == 'ftst' else '?'))
            if ins in ('fcomp', 'fucomp', 'fcomip', 'fucomip'): pop()
            if ins in ('fcompp', 'fucompp'): pop(); pop()
            continue
        m = re.match(r'^f(i?)(add|sub|subr|mul|div|divr)(p?)$', ins)
        if m:
            isint, opn, p = m.group(1) == 'i', m.group(2), m.group(3) == 'p'
            sym = {'add': '+', 'sub': '-', 'subr': '-r', 'mul': '*', 'div': '/', 'divr': '/r'}[opn]
            def comb(dst, src):
                if sym == '-r': r = mk('-', src, dst)
                elif sym == '/r': r = mk('/', src, dst)
                else: r = mk(sym, dst, src)
                if has_T(dst) or has_T(src):
                    if (dst[0] == 'T' or src[0] == 'T'):
                        report('unrnd', off, 'arith ' + fmt(r))
                return r
            if len(ops) == 2 and sti(ops[0]) is not None and sti(ops[1]) is not None:
                d, s = sti(ops[0]), sti(ops[1])
                setv(d, comb(get(d), get(s)))
                if p: pop()
            elif len(ops) == 1 and sti(ops[0]) is not None:
                setv(0, comb(get(0), get(sti(ops[0]))))
            elif not ops and p:
                setv(1, comb(get(1), get(0))); pop()
            else:
                src = load(ops[0], relocs) if ops else mk('unk')
                if isint: src = mk('int', src)
                if sym == '*' and src[0] == 'c' and isinstance(src[1], float) and src[1] not in (0.0, 1.0, -1.0, 2.0, 0.5, -0.5, -2.0):
                    report('recip', off, 'x %.9g (1/%.9g)' % (src[1], 1.0 / src[1]))
                setv(0, comb(get(0), src))
            continue
        # anything else on the x87: unknown
    return reports

if __name__ == '__main__':
    args = sys.argv[1:]
    ff = None; kinds = None
    if args and args[0] == '--func': ff = args[1]; args = args[2:]
    if args and args[0] == '--kinds': kinds = args[1].split(','); args = args[2:]
    if args and args[0] == '--all': SHOW_OK = True; args = args[1:]
    for o in args:
        for f, off, k, t in scan(o, ff):
            if kinds and not any(k.startswith(x) for x in kinds): continue
            if k == 'nan-c0c3' and kinds and 'nan-c0c3' not in kinds and not SHOW_OK: continue
            if k.startswith('nan') and not kinds: continue  # the older kinds only, as before
            print('%s\t%s\t+%s\t%s\t%s' % (o.split('.dir/')[-1], f, off, k, t))
