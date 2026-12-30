#!/usr/bin/env python3
"""Review of batch 53: libm_probe's output against exact arithmetic.

    python3 -I cr_check.py sample SAMPLE.txt > MISROUNDED.txt
        every "S fn x double" / "SA dist y x double" line of `libm_probe sample`:
        the correctly rounded double, and the libm's error in units of the
        last place. Prints the lines where the libm's double is not the
        correctly rounded one ("M ..."), and a summary per function.
    python3 -I cr_check.py hard EXHAUSTIVE.txt
        every "H fn x double k" / "HA dist y x double k" line: where the exact
        value lies relative to the float rounding boundary, and which float a
        correctly rounded double, and a single rounding of the exact value, give.

The reference is integer fixed-point arithmetic of this file alone (no
library): pi by Machin's formula, sin and cos by their Taylor series after
reduction by pi/2, atan by halving the angle three times and its series, with
300 fractional bits (and 200 more for pi, for arguments up to 2^127). A
result closer than 2^-200 to a rounding boundary would be reported as
AMBIGUOUS; none is.
"""
import struct
import sys
from math import isqrt

P = 300
EXTRA = 200
ONE = 1 << P


def atan_inv_fixed(n, bits):
    # atan(1/n) scaled by 2^bits
    total = 0
    power = (1 << bits) // n
    n2 = n * n
    k = 0
    while power:
        term = power // (2 * k + 1)
        total += -term if k & 1 else term
        power //= n2
        k += 1
    return total


PI_HI = 4 * (4 * atan_inv_fixed(5, P + EXTRA + 32) - atan_inv_fixed(239, P + EXTRA + 32)) >> 32  # scaled 2^(P+EXTRA)
HALFPI_HI = PI_HI >> 1
PI = PI_HI >> EXTRA
HALFPI = PI >> 1


def fixed_of_double(d):
    num, den = d.as_integer_ratio()
    return (num << P) // den  # exact for the values here (den a power of two below 2^P)


def sincos_fixed(xfix):
    """sin and cos of x (fixed point, exact input), as fixed-point integers."""
    xhi = xfix << EXTRA
    q = (2 * xhi + HALFPI_HI) // (2 * HALFPI_HI)
    r = (xhi - q * HALFPI_HI) >> EXTRA
    r2 = (r * r) >> P
    s = term = r
    k = 1
    while term:
        term = -((term * r2) >> P) // ((2 * k) * (2 * k + 1))
        s += term
        k += 1
    c = term = ONE
    k = 1
    while term:
        term = -((term * r2) >> P) // ((2 * k - 1) * (2 * k))
        c += term
        k += 1
    return ((s, c), (c, -s), (-s, -c), (-c, s))[q & 3]


def atan_fixed(tfix):
    """atan of t >= 0 (fixed point)."""
    if tfix > ONE:
        return HALFPI - atan_fixed((ONE << P) // tfix)
    t = tfix
    for _ in range(3):  # atan(t) = 2 atan(t / (1 + sqrt(1 + t^2)))
        root = isqrt((ONE << P) + t * t)
        t = (t << P) // (ONE + root)
    t2 = (t * t) >> P
    total = term = t
    k = 1
    while term:
        term = -((term * t2) >> P)
        total += term // (2 * k + 1)
        k += 1
    return total << 3


def atan2_fixed(yfix, xfix):
    if xfix == 0 and yfix == 0:
        return None
    ay, ax = abs(yfix), abs(xfix)
    a = atan_fixed((ay << P) // ax) if ay <= ax else HALFPI - atan_fixed((ax << P) // ay)
    if xfix < 0:
        a = PI - a
    return -a if yfix < 0 else a


def exact(fn, args):
    if fn == 'sin':
        return sincos_fixed(args[0])[0]
    if fn == 'cos':
        return sincos_fixed(args[0])[1]
    if fn == 'tan':
        s, c = sincos_fixed(args[0])
        return (s << P) // c
    if fn == 'atan':
        return atan_fixed(args[0]) if args[0] >= 0 else -atan_fixed(-args[0])
    return atan2_fixed(args[0], args[1])


ERR = 1 << (P - 200)


def round_to(v, bits):
    """v (fixed point) rounded to nearest-even with `bits` significant bits: (value as a
    fixed-point integer, the unit in the last place as one, whether the rounding was ambiguous)."""
    a = abs(v)
    shift = a.bit_length() - bits
    if shift <= 0:
        return v, 1, False
    m, rem = a >> shift, a & ((1 << shift) - 1)
    half = 1 << (shift - 1)
    ambiguous = abs(rem - half) < ERR
    if rem > half or (rem == half and (m & 1)):
        m += 1
    r = m << shift
    return (-r if v < 0 else r), 1 << shift, ambiguous


def double_of_fixed(v):
    num = v
    # v / 2^P as a double: exact, v has at most 53 significant bits here
    return float(abs(num) >> (max(abs(num).bit_length() - 53, 0))) * 2.0 ** (max(abs(num).bit_length() - 53, 0) - P) * (-1 if v < 0 else 1)


def bits_of_double(d):
    return struct.unpack('<Q', struct.pack('<d', d))[0]


def double_of_bits(b):
    return struct.unpack('<d', struct.pack('<Q', b))[0]


def float_of_bits(b):
    return struct.unpack('<f', struct.pack('<I', b))[0]


def bits_of_float(f):
    return struct.unpack('<I', struct.pack('<f', f))[0]


def parse(line):
    w = line.split()
    if w[0] in ('S', 'H'):
        fn = w[1]
        xs = [int(w[2], 16)]
        d = int(w[3], 16)
        rest = w[4:]
        key = '%s %s' % (fn, w[2])
        group = fn
    else:
        fn = 'atan2'
        xs = [int(w[2], 16), int(w[3], 16)]
        d = int(w[4], 16)
        rest = w[5:]
        key = 'atan2 %s %s %s' % (w[1], w[2], w[3])
        group = 'atan2/' + w[1]
    args = [fixed_of_double(float_of_bits(x)) for x in xs]
    return fn, group, key, args, d, rest


def sample(path):
    stats = {}
    for line in open(path):
        if not line.startswith(('S ', 'SA ')):
            continue
        fn, group, key, args, got, _ = parse(line)
        v = exact(fn, args)
        st = stats.setdefault(group, [0, 0, 0.0, 0])
        if v is None or v == 0:
            continue
        r, ulp, ambiguous = round_to(v, 53)
        cr = bits_of_double(double_of_fixed(r))
        err = (fixed_of_double(double_of_bits(got)) - v) / ulp
        st[0] += 1
        st[2] = max(st[2], abs(err))
        if ambiguous:
            st[3] += 1
            print('AMBIGUOUS %s' % key)
        if cr != got:
            st[1] += 1
            print('M %s got %016x correct %016x error %+.4f ulp' % (key, got, cr, err))
    for group in sorted(stats):
        n, bad, worst, amb = stats[group]
        print('# %s: %d inputs, %d not correctly rounded (%.3f%%), largest error %.4f ulp, %d ambiguous' % (group, n, bad, 100.0 * bad / max(n, 1), worst, amb))


def hard(path):
    for line in open(path):
        if not line.startswith(('H ', 'HA ')):
            continue
        fn, group, key, args, got, rest = parse(line)
        v = exact(fn, args)
        if v is None or v == 0:
            continue
        r, ulp, amb = round_to(v, 53)
        crd = double_of_fixed(r)
        f_single, fulp, amb2 = round_to(v, 24)
        f_single = double_of_fixed(f_single)
        f_double = float_of_bits(bits_of_float(crd))  # the correctly rounded double, rounded to float
        f_got = float_of_bits(bits_of_float(double_of_bits(got)))
        # the nearest float rounding boundary (a midpoint of two floats) and the exact value's distance from it
        a = abs(v)
        fshift = a.bit_length() - 24
        lower = (a >> fshift) << fshift
        mid = lower + (1 << (fshift - 1))
        dist = (a - mid) / ulp
        err = (fixed_of_double(double_of_bits(got)) - v) / ulp
        notes = []
        if bits_of_double(crd) != got:
            notes.append('libm double not correctly rounded (%+.3f ulp)' % err)
        if f_got != f_double:
            notes.append('FLOAT DIFFERS from the correctly rounded double\'s')
        if f_double != f_single:
            notes.append('double rounding: exact->float gives %08x' % bits_of_float(f_single))
        print('%s k=%s exact is %+.3f double-ulp from the float boundary; libm float %08x, via correct double %08x%s%s' % (
            key, rest[0] if rest else '?', dist, bits_of_float(f_got), bits_of_float(f_double),
            ' AMBIGUOUS' if amb or amb2 else '', ('; ' + '; '.join(notes)) if notes else ''))


if __name__ == '__main__':
    if len(sys.argv) != 3 or sys.argv[1] not in ('sample', 'hard'):
        sys.exit(__doc__)
    (sample if sys.argv[1] == 'sample' else hard)(sys.argv[2])
