#!/usr/bin/env python3
"""Runs the VC6 build's own machine code at the sites of
native_shadow_vc6_sites and compares its results with the pins, bit for bit.

    vc6_exec.py VC6_BUILD_DIR [WORK_DIR] [--site NAME] [--random FILE]

The pins (Tests/Native/Data/shadow_vc6_sites.json) are the native shadow's own
output, and the shadow was written from a reading of VC6's asm. This checks the
reading by evidence: for each site the function is cut out of the VC6 object
file (its relocations applied, the constants and the functions it calls from
the same or another object with it), and slice.c runs the instructions between
two offsets on this CPU's x87 at the game's precision, with the pinned inputs
put where the function has them by then. The offsets belong to one build of the
code: a hash of each function's bytes (the relocated fields zeroed) must be the
one in HASHES, so that a changed source or another compiler says so instead of
running something else.

--random FILE takes the inputs and the shadow's results from FILE instead of
the pins, the output of shadow_vc6_sites.py BUILD_DIR WORK_DIR --random N with
a native BUILD_DIR.

VC6_BUILD_DIR: a build of preset vc6 (Release, RTS_BUILD_GENERALS=ON); needs
gcc -m32 on x86 Linux. Not part of the test suite: the VC6 objects are not in
the tree. docs/handoff.md (batch 47b) has the results.
"""
import argparse
import glob
import hashlib
import json
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PINS = os.path.join(HERE, '..', '..', 'Data', 'shadow_vc6_sites.json')
CODE, ARENA = 0x10000000, 0x20000000
# Where the runs keep things in the arena.
THIS, OBJ, P1, P2, P3, SP, BP = (ARENA + n for n in (0x1000, 0x2000, 0x3000, 0x4000, 0x5000, 0x80000, 0x80400))
REGS = ('eax', 'ecx', 'edx', 'ebx', 'esp', 'ebp', 'esi', 'edi')


def bits(f):
    return struct.unpack('<I', struct.pack('<f', f))[0]


def flt(b):
    return struct.unpack('<f', struct.pack('<I', b))[0]


def mul(a, b):  # two floats' product as a 24-bit fmul
    return bits(struct.unpack('<f', struct.pack('<f', flt(a) * flt(b)))[0])


def sub(a, b):
    return bits(struct.unpack('<f', struct.pack('<f', flt(a) - flt(b)))[0])


class Obj:
    """A COFF object's sections and symbols."""
    def __init__(self, data, path):
        self.path = path
        self.data = data
        _, nsec, _, symptr, nsym, opt, _ = struct.unpack_from('<HHIIIHH', data, 0)
        strings = symptr + 18 * nsym
        self.sections = []
        for i in range(nsec):
            o = 20 + opt + 40 * i
            vsize, va, size, raw, rel, _, nrel, _, flags = struct.unpack_from('<IIIIIIHHI', data, o + 8)
            body = data[raw:raw + size] if raw else bytes(size)
            if flags & 0x01000000:  # more relocations than 16 bits count
                nrel = struct.unpack_from('<I', data, rel)[0] - 1
                rel += 10
            relocs = [struct.unpack_from('<IIH', data, rel + 10 * k) for k in range(nrel)]
            self.sections.append((body, relocs, flags))
        self.symbols = {}
        i = 0
        while i < nsym:
            o = symptr + 18 * i
            raw = data[o:o + 8]
            if raw[:4] == b'\0\0\0\0':
                at = strings + struct.unpack('<I', raw[4:])[0]
                name = data[at:data.index(b'\0', at)].decode('latin-1')
            else:
                name = raw.rstrip(b'\0').decode('latin-1')
            value, sec, typ, cls, aux = struct.unpack_from('<IhHBB', data, o + 8)
            self.symbols[i] = (name, value, sec, typ, cls)
            i += 1 + aux

    def find(self, name, exact=True):
        """The defined symbols of that name (or, exact=False, containing it)."""
        return [(n, v, s) for n, v, s, t, c in self.symbols.values()
                if s > 0 and (n == name if exact else (name in n and t == 0x20))]


def members(path):
    """A .obj's one object, or a .lib's members."""
    data = open(path, 'rb').read()
    if data[:8] != b'!<arch>\n':
        return [Obj(data, path)]
    out, o = [], 8
    while o + 60 <= len(data):
        size = int(data[o + 48:o + 58])
        body = data[o + 60:o + 60 + size]
        if body[:2] == b'\x4c\x01':
            out.append(Obj(body, path))
        o += 60 + size + (size & 1)
    return out


class Image:
    """One function with everything it refers to, at CODE."""
    def __init__(self, objs, name, exact):
        self.objs, self.at, self.mem, self.missing = objs, {}, bytearray(b'\xcc' * 4096), {}
        found = [(o, f) for o in objs for f in o.find(name, exact)]
        names = {f[0] for _, f in found}
        if len(names) != 1:
            raise LookupError('%s: %d functions match' % (name, len(names)))
        obj, (self.name, value, sec) = found[0]
        body, relocs, _ = obj.sections[sec - 1]
        bare = bytearray(body)
        for va, _, _ in relocs:
            bare[va:va + 4] = b'\0\0\0\0'
        self.hash = hashlib.sha256(bytes(bare)).hexdigest()[:16]
        self.start = self.place(obj, sec) + value

    def place(self, obj, sec):
        key = (id(obj), sec)
        if key in self.at:
            return self.at[key]
        body, relocs, _ = obj.sections[sec - 1]
        while len(self.mem) % 16:
            self.mem.append(0xcc)
        base = self.at[key] = len(self.mem) + CODE
        self.mem += body
        for va, index, typ in relocs:
            if typ not in (6, 0x14):  # DIR32, REL32; the others are debug information's
                continue
            target = self.resolve(obj, index)
            at = base - CODE + va
            addend = struct.unpack_from('<I', self.mem, at)[0]
            value = target + addend - (base + va + 4 if typ == 0x14 else 0)
            struct.pack_into('<I', self.mem, at, value & 0xffffffff)
        return base

    def resolve(self, obj, index):
        name, value, sec, _, _ = obj.symbols[index]
        if sec > 0:
            return self.place(obj, sec) + value
        for o in self.objs:
            for _, v, s in o.find(name):
                return self.place(o, s) + v
        # Not here: an int3 of its own, so that a run getting there says where.
        if name not in self.missing:
            self.missing[name] = CODE + 16 + len(self.missing)
            if len(self.missing) > 4000:
                raise LookupError('too many unresolved symbols')
        return self.missing[name]

    def preload(self, count, start):
        """Code that loads `count` floats from P3 on the x87 stack (the last ends on top) and goes to start."""
        while len(self.mem) % 16:
            self.mem.append(0xcc)
        at = len(self.mem)
        for k in range(count):
            self.mem += b'\xd9\x05' + struct.pack('<I', P3 + 4 * k)
        self.mem += b'\xe9' + struct.pack('<I', (start - (CODE + at + 6 * count + 5)) & 0xffffffff)
        return CODE + at


class Run:
    """What one run starts with and gives back."""
    def __init__(self, start=0, end=None, regs=(), mem=(), st=(), out=()):
        self.start, self.end, self.regs, self.mem, self.st, self.out = start, end, dict(regs), list(mem), list(st), list(out)


def at(base, *values):
    """Consecutive floats (bits) from base on."""
    return [(base + 4 * k, v) for k, v in enumerate(values)]


def words(base, n):
    return [base + 4 * k for k in range(n)]


ONE = bits(1.0)
SITES = {}


def site(name, file, func, games=('zh', 'generals'), exact=False, also=()):
    def add(f):
        SITES[name] = dict(name=name, file=file, func=func, games=games, exact=exact, run=f, also=also)
        return f
    return add


# Each site: the inputs as bits (native_shadow_vc6_sites' order) to runs. A
# run's results are the words at `out`, 'st0', 'st1'... and 'eax'; None is a
# result the VC6 code does not compute (it dropped it as unused). A function in
# the list takes the run before's results to (function name, the next run), or
# to the final results.

@site('partition-center3d-zyx', 'PartitionManager.cpp', 'distCalcProc_CenterAndCenter_3D')
def _(v, g):  # (posA, objA, posB, objB, abDistSqr&, abVec&, maxDistSqr), up to the sum's store
    return [Run(0, 0x4d, dict(esp=SP), at(SP, 0, P1, 0, P2, 0, OBJ, OBJ + 16, 0) + at(P2, *v), out=[OBJ])]


@site('partition-boundary3d-zyx', 'PartitionManager.cpp', 'distCalcProc_BoundaryAndBoundary_3D')
def _(v, g):  # no objects: no radii, no shrinking; the whole function
    return [Run(0, 0x163, dict(esp=SP), at(SP, 0, P1, 0, P2, 0, OBJ, OBJ + 16, bits(1e30)) + at(P2, *v), out=[OBJ])]


@site('partition-sqrdist3d-zyx', 'PartitionManager.cpp', 'collideTest_Sphere_Sphere')
def _(v, g):  # the two CollideInfos' positions
    return [Run(0, 0x4a, dict(esp=SP), at(SP, 0, P1, P2) + at(P2, *v), out=['st0'])]


@site('physics-forward3d-zyx', 'PhysicsUpdate.cpp', 'getForwardSpeed3D@PhysicsBehavior')
def _(v, g):  # the object's x axis (1, 1, 1): the products are m_vel's
    return [Run(0, 0x5c, dict(ecx=THIS, esp=SP), [(THIS + 0xc, OBJ), (OBJ + 8, ONE), (OBJ + 0x18, ONE), (OBJ + 0x28, ONE)] + at(THIS + 0x4c, *v),
                out=['st0', 'st1'])]


@site('physics-velmag-zyx', 'PhysicsUpdate.cpp', '?getVelocityMagnitude@PhysicsBehavior')
def _(v, g):
    return [Run(0x13, 0x40, dict(ecx=THIS, esp=SP), at(THIS + 0x4c, *v), out=[THIS + 0x84])]


@site('physics-collide-dist-zyx', 'PhysicsUpdate.cpp', '?onCollide@PhysicsBehavior')
def _(v, g):
    return [Run(0x238, 0x25e, dict(esi=THIS, edi=OBJ, esp=SP), at(SP + 0x14, *v), out=['st0'])]


@site('neutron-blast-dist-yzx', 'NeutronMissileSlowDeathUpdate.cpp', '?doBlast@')
def _(v, g):
    return [Run(0x159, 0x177, dict(esp=SP), at(SP + 0x28, *v), out=['st0'])]


@site('bezier-approx-length-x-last', 'BezierSegment.cpp', '?getApproximateLength@BezierSegment', games=('core',))
def _(v, g):  # the control points whose differences the inputs are (exact: the generator's grid)
    p = [0, 0, 0] + list(v[0:3])
    for k in (3, 6):
        p += [bits(flt(p[-3 + i]) + flt(v[k + i])) for i in range(3)]
    if [sub(a, b) for a, b in zip(p[3:], p[:9])] != list(v[:9]) or p[9:] != list(v[9:]):
        raise ValueError('the inputs are not the differences of four points')
    return [Run(0, 0xf8, dict(ecx=THIS, esp=SP), at(THIS, *p), out=[SP - 0xa8, 'st0'])]


@site('d3dx-vec4-dot', 'BezierSegment.cpp', '?evaluateBezSegmentAtT@BezierSegment', games=('core',))
def _(v, g):
    return [Run(0x9d, 0xc3, dict(esp=SP), at(SP + 4, *v), out=['st0'])]


# d3dx8.lib's copies for SSE2 and for SSE (its 3DNow one, which it prefers, needs an AMD CPU of that time).
for _name, _func in (('', '?sse2_D3DXVec4Transform@@'), (' sse', '?sse_D3DXVec4Transform@@')):
    @site('d3dx-vec4-transform' + _name, 'd3dx8.lib', _func, games=('core',))
    def _(v, g):  # D3DXVECTOR4 *D3DXVec4Transform(out, v, m), stdcall
        return [Run(0, None, dict(esp=SP), at(SP, 0, OBJ, P1, P2) + at(P1, *v[:4]) + at(P2, *v[4:]), out=words(OBJ, 4))]


@site('dock-approach-dir-zyx', 'DockUpdate.cpp', '?computeApproachPosition@DockUpdate')
def _(v, g):
    return [Run(0x88, 0x140, dict(eax=P1, ebp=BP, esp=SP), at(P1, *v) + [(BP - 0x24, v[0])], out=['st0', BP - 8, BP - 4])]


@site('dozer-repair-dir-zyx', 'DozerAIUpdate.cpp', '?findGoodBuildOrRepairPosition@DozerAIUpdate')
def _(v, g):
    return [Run(0x55, 0x109, dict(eax=P1, edx=P2, ebp=BP, esp=SP), [(BP - 0xc, v[0]), (BP - 8, v[1]), (BP - 0x28, v[2])], out=['st0', BP - 8, BP - 4])]


@site('thing-transform-point', 'Thing.cpp', '?transformPoint@Thing')
def _(v, g):
    return [Run(0, None, dict(ecx=THIS, esp=SP), at(SP, 0, P1, OBJ) + at(THIS + 8, *v[:12]) + at(P1, *v[12:]), out=words(OBJ, 3))]


@site('thing-bone-world-pos', 'Thing.cpp', '?convertBonePosToWorldPos@Thing')
def _(v, g):  # (bonePos, boneTransform, worldPos, worldTransform = null)
    return [Run(0, None, dict(ecx=THIS, esp=SP), at(SP, 0, P1, P2, OBJ, 0) + at(THIS + 8, *v[:12]) + at(P1, *v[12:]), out=words(OBJ, 3))]


@site('matrix3d-mul-vc6 tiny', 'Object.cpp', '?mul@Matrix3D@@QAEXABV1@0@Z', exact=True)
@site('matrix3d-mul-vc6', 'Object.cpp', '?mul@Matrix3D@@QAEXABV1@0@Z', exact=True)
def _(v, g):
    return [Run(0, None, dict(ecx=OBJ, esp=SP), at(SP, 0, P1, P2) + at(P1, *v[:12]) + at(P2, *v[12:]), out=words(OBJ, 12))]


@site('matrix3d-postmul-vc6 tiny', 'Weapon.cpp', '?postMul@Matrix3D@@QAEXABV1@@Z', exact=True)
@site('matrix3d-postmul-vc6', 'Weapon.cpp', '?postMul@Matrix3D@@QAEXABV1@@Z', exact=True)
def _(v, g):
    return [Run(0, None, dict(ecx=OBJ, esp=SP), at(SP, 0, P2) + at(OBJ, *v[:12]) + at(P2, *v[12:]), out=words(OBJ, 12))]


# PhysicsBehavior::update's three rotations, the matrix on its stack.
@site('physics-rotate-unrounded tiniest', 'PhysicsUpdate.cpp', '?update@PhysicsBehavior')
@site('physics-rotate-unrounded tiny', 'PhysicsUpdate.cpp', '?update@PhysicsBehavior')
@site('physics-rotate-unrounded', 'PhysicsUpdate.cpp', '?update@PhysicsBehavior')
def _(v, g):
    if g == 'generals':
        return [Run(0x2dc, 0x45e, dict(esp=SP), at(SP + 0x20, *v[:12]) + [(SP + 0x80, v[12]), (SP + 0x14, v[13]), (SP + 0x1c, v[14])], out=words(SP + 0x20, 12))]
    return [Run(0x340, 0x4c2, dict(esp=SP), at(SP + 0x1c, *v[:12]) + [(SP + 0x90, v[12]), (SP + 0x14, v[13]), (SP + 0x7c, v[14])], out=words(SP + 0x1c, 12))]


@site('physics-ypr-damping-round', 'PhysicsUpdate.cpp', '?applyYPRDamping@PhysicsBehavior')
def _(v, g):  # up to the last store
    return [Run(0, 0x27, dict(ecx=THIS, esp=SP), [(SP + 4, v[3]), (THIS + 0x2c, v[0]), (THIS + 0x28, v[1]), (THIS + 0x24, v[2])], out=[THIS + 0x2c, THIS + 0x28, THIS + 0x24])]


@site('pathfind-cell-size-recip', 'AIPathfind.cpp', '?worldToCell@Pathfinder')
def _(v, g):
    return [Run(*((0xb, 0x13) if g == 'zh' else (0xa, 0x12)), dict(edi=P1, ebx=P1, esp=SP), at(P1, *v), out=['st0'])]


@site('dumbprojectile-victim-moved-zyx', 'DumbProjectileBehavior.cpp', '?update@DumbProjectileBehavior')
def _(v, g):
    start, end, delta = (0xdd, 0x106, BP - 0x38) if g == 'zh' else (0xda, 0x103, BP - 0x34)
    return [Run(start, end, dict(esi=OBJ, ebx=THIS, ebp=BP, esp=SP), at(delta, *v), out=['st0'])]


@site('dumbprojectile-victim-normalize-cse', 'DumbProjectileBehavior.cpp', '?update@DumbProjectileBehavior')
def _(v, g):
    start, end, delta, y = (0xdd, 0x155, BP - 0x38, BP - 0x1c) if g == 'zh' else (0xda, 0x152, BP - 0x34, BP - 0x18)
    return [Run(start, end, dict(esi=OBJ, ebx=THIS, ebp=BP, esp=SP), at(delta, *v), out=['st0', y, y + 4])]


# The direction of a flight step: Zero Hour has two copies (the first step's
# and the others'), Generals the one.
@site('dumbprojectile-dir-zyx step 0', 'DumbProjectileBehavior.cpp', '?update@DumbProjectileBehavior', games=('zh',))
def _(v, g):
    return [Run(0x1e3, 0x2a3, dict(ecx=P1 + 12, ebp=BP, esp=SP), at(BP - 0x2c, *v), out=words(BP - 0x20, 3))]


@site('dumbprojectile-dir-zyx', 'DumbProjectileBehavior.cpp', '?update@DumbProjectileBehavior')
def _(v, g):
    if g == 'zh':
        return [Run(0x358, 0x404, dict(ebp=BP, esp=SP), at(BP - 0xc, *v), out=words(BP - 0x20, 3))]
    return [Run(0x1dd, 0x29d, dict(ecx=P1 + 12, ebp=BP, esp=SP), at(BP - 0x28, *v), out=words(BP - 0x1c, 3))]


@site('dumbprojectile-flightpath-yzx', 'DumbProjectileBehavior.cpp', '?calcFlightPath@DumbProjectileBehavior')
def _(v, g):  # z is not normalized there: the flight path takes its own height
    return [Run(0x61, 0x121, dict(ebp=BP, esp=SP), at(BP - 0x30, *v), out=[BP - 0x18, BP - 0x14, BP - 0x10, None])]


@site('slowdeath-random-force-rotate', 'SlowDeathBehavior.cpp', '?Rotate_Z@Matrix3D@@QAEXM@Z', exact=True)
def _(v, g):  # the two calls: Rotate_Z(angle), Rotate_Y(-pitch)
    m = [0] * 12
    m[0] = m[5] = m[10] = v[2]
    return [Run(0, None, dict(ecx=OBJ, esp=SP), at(SP, 0, v[0]) + at(OBJ, *m), out=words(OBJ, 12)),
            lambda prev: ('?Rotate_Y@Matrix3D@@QAEXM@Z', Run(0, None, dict(ecx=OBJ, esp=SP), at(SP, 0, v[1] ^ 0x80000000) + at(OBJ, *prev),
                          out=[OBJ + 16 * i + 4 * j for i in range(3) for j in range(3)]))]


@site('bezfwd-start-vc6', 'BezFwdIterator.cpp', '?start@BezFwdIterator', games=('core',))
def _(v, g):  # one turn of the loop (the last), d, d2 and d3 as it computes them before
    d = bits(1.0 / flt(v[3]))
    d2 = mul(d, d)
    return [Run(0x138, 0x171, dict(edx=OBJ, edi=OBJ + 4, ebx=OBJ + 8, esp=SP), [(SP + 0xc, d), (SP + 0x10, d2), (SP + 0x18, mul(d2, d)), (SP + 0x14, v[1]), (SP + 0x1c, v[2])],
                st=[v[0]], out=words(OBJ, 3))]


@site('bridge-height-plane-x-last', 'TerrainLogic.cpp', '?getBridgeHeight@Bridge', games=('zh', 'generals'))
def _(v, g):  # PlaneClass::Set with its call of Normalize; from the bridge's corners
    return [Run(0, 0x11c, dict(ecx=THIS, esp=SP), at(THIS + 0x28, *v), out=words(SP - 0x34 + 0x18, 3) + ['st0'])]


@site('align-normal-x-zyx', 'TerrainLogic.cpp', 'makeAlignToNormalMatrix')
def _(v, g):
    return [Run(0x69, 0xac, dict(esp=SP), at(SP, v[0], v[1]), st=[v[2]], out=[SP, SP + 4, 'st0'])]


@site('topple-speed-zyx', 'ToppleUpdate.cpp', '?onCollide@ToppleUpdate')
def _(v, g):
    return [Run(0x65, 0xc0, dict(esi=OBJ, esp=SP), at(OBJ + 0x4c, *v), out=[SP - 8])]


@site('missile-fire-dir-zyx', 'MissileAIUpdate.cpp', '?projectileFireAtObjectOrPosition@MissileAIUpdate')
def _(v, g):
    return [Run(0xb5, 0x1fc, dict(eax=OBJ, ebp=BP, esp=SP), [(OBJ, v[0]), (OBJ + 0x10, v[1]), (OBJ + 0x20, v[2]), (BP - 8, v[3])], out=words(BP - 0x18, 3))]


@site('jet-takeoff-dist-zyx', 'JetAIUpdate.cpp', '?update@JetTakeoffOrLandingState', games=('zh',))
def _(v, g):
    return [Run(0x26e, 0x2b7, dict(ebp=OBJ, esp=SP), at(SP + 0x60, *v), out=['st0'])]


@site('locomotor-maintain-wings-atan-unrounded', 'Locomotor.cpp', '?maintainCurrentPositionWings@Locomotor')
def _(v, g):  # the turn radius' sign picks the aim angle
    return [Run(0xb5, 0x134, dict(esi=THIS, ebx=OBJ, esp=SP), at(THIS + 0xc, *v[:2]) + [(SP + 0x24, bits(100.0) | (v[2] & 0x80000000))], out=[SP + 0x20])]


@site('locomotor-maintain-wings-trig-unrounded', 'Locomotor.cpp', '?maintainCurrentPositionWings@Locomotor', also=['Trig.cpp'])
def _(v, g):
    return [Run(0x13a, 0x167, dict(esi=THIS, edi=v[2], esp=SP), at(SP + 0x10, *v[:2]) + [(SP + 0x24, v[3])], out=words(SP + 0x10, 2))]


@site('locomotor-projectile-dist-zxy', 'Locomotor.cpp', '?locoUpdate_moveTowardsPosition@Locomotor')
def _(v, g):  # the squares where the 2D distance leaves them, then the 3D one
    return [Run(0x18b, 0x1a9, dict(esp=SP), at(SP + 0x14, *v), out=words(SP + 0x1c, 3)),
            lambda prev: (None, Run(0x578, 0x58c, dict(esp=SP), at(SP + 0x1c, *prev), out=['st0']))]


@site('aistates-missile-lead-zyx', 'AIStates.cpp', '?update@AIMoveToState')
def _(v, g):
    return [Run(0x16d, 0x1a4, dict(esp=SP), at(SP + 0x14, v[4], v[0], v[1], v[2]), st=[v[3]], out=['st0'])]


@site('locomotor-rotate-pivot', 'Locomotor.cpp', '?rotateObjAroundLocoPivot@Locomotor')
def _(v, g):  # the matrix's inlined Rotate_Z, Translates and mul (no native shadow: the orders agree)
    return [Run(0x140, 0x348, dict(esi=OBJ, esp=SP), at(OBJ + 8, *v[:12]) + at(SP + 0x14, *v[12:14]), st=[v[14]], out=words(SP + 0x50, 12))]


# Batch 44's (trig-crt-asin has no VC6 code: it is the C runtime's: tools/vc6_crt_probe.c).

@site('ini-rgb', 'INI.cpp', '?parseRGBColor@INI', games=('core',))
def _(v, g):  # the three integers read
    return [Run(0xa9, 0xd7, dict(esp=SP), at(SP + 0x2c, *[int(flt(x)) for x in v]) + [(SP + 0x44, OBJ)], out=words(OBJ, 3))]


@site('thing-unit-direction-zyx', 'Thing.cpp', '?getUnitDirectionVector3D@Thing')
def _(v, g):
    return [Run(0, None, dict(ecx=THIS, esp=SP), at(SP, 0, OBJ) + [(THIS + 8 + 16 * k, v[k]) for k in range(3)], out=words(OBJ, 3))]


for _file in ('DefaultProductionExitUpdate', 'QueueProductionExitUpdate', 'SupplyCenterProductionExitUpdate'):
    @site('productionexit-offset-zyx %s.cpp' % _file, _file + '.cpp', '?getNaturalRallyPoint@' + _file)
    def _(v, g):
        return [Run(0x26, 0xc7, dict(ebp=BP, esp=SP, edx=v[1]), at(BP - 0x10, *v), out=['st0', BP - 0x18, BP - 0x14])]


@site('locomotor-angle-minspeed', 'Locomotor.cpp', '?locoUpdate_moveTowardsAngle@Locomotor', also=['Trig.cpp'])
def _(v, g):
    return [Run(0x8a, 0xe5, dict(ecx=P1, edi=v[2], esp=SP), at(P1, *v[:2]) + [(SP + 0x20, v[3])], out=words(SP + 0x10, 2))]


@site('locomotor-recip-treads-slowdown', 'Locomotor.cpp', '?moveTowardsPositionTreads@Locomotor')
def _(v, g):
    return [Run(0x182, 0x192, dict(esp=SP), [(SP + 0x44, v[0])], st=[0, v[1]], out=[SP + 0x34])]


@site('locomotor-recip-wheels-slowdown', 'Locomotor.cpp', '?moveTowardsPositionWheels@Locomotor')
def _(v, g):
    return [Run(0x328, 0x33c, dict(esp=SP), [(SP + 0x14, v[0])], st=[0, v[1]], out=[SP + 0x20])]


@site('locomotor-recip-fix-position', 'Locomotor.cpp', '?fixInvalidPosition@Locomotor', also=['PhysicsUpdate.cpp'])
def _(v, g):  # dx and dy, integers; the object's mass, no contained one's
    return [Run(0xfe, 0x144, dict(esp=SP), [(SP + 0x44, THIS), (THIS + 0xc, OBJ), (THIS + 0x64, v[2]), (SP + 0x40, int(flt(v[0])) & 0xffffffff),
                (SP + 8, int(flt(v[1])) & 0xffffffff)], out=words(SP + 0x24, 2))]


@site('locomotor-cross-zyx', 'Locomotor.cpp', '?tryToRotateVector3D@@')
def _(v, g):  # the two directions, normalized
    return [Run(0x255, 0x319, dict(ebp=BP, esp=SP), at(BP - 0x14, *v[:3]) + at(BP - 0x2c, *v[3:]), out=words(BP - 0x20, 3))]


# dealDamageInternal's damage cone: the source's axis from its matrix, the two
# Normalizes, the dot and its comparison with Cos (inside when Cos <= dot).
for _name in ('weapon-damage-cone-zyx', 'weapon-damage-cone-zyx edge'):
    @site(_name, 'Weapon.cpp', '?dealDamageInternal@WeaponTemplate', games=('zh',), also=['Trig.cpp'])
    def _(v, g):
        return [Run(0x458, 0x5dc, dict(edi=OBJ, ebp=BP, esp=SP), [(OBJ + 8 + 16 * k, v[k]) for k in range(3)] + at(BP - 0x20, *v[3:6]) + [(BP - 0x6c, v[6])],
                    out=words(BP - 0x2c, 3) + ['eax']),
                lambda prev: prev[:3] + [ONE if prev[3] & 0x4100 else 0]]


# Batch 49's trains and falling buildings, and 49b's missile. (Generals' offsets, where
# its function is other code, follow Zero Hour's.)
RGA, STU, NMU = 'RailroadGuideAIUpdate.cpp', 'StructureToppleUpdate.cpp', 'NeutronMissileUpdate.cpp'
COLLIDE, TRACK = '?onCollide@RailroadBehavior', '?loadTrackData@RailroadBehavior'


@site('railroad-collide-dist-zyx', RGA, COLLIDE)
def _(v, g):
    if g == 'generals':
        return [Run(0x285, 0x2ab, dict(esp=SP), at(SP + 0x2c, *v), out=['st0'])]
    return [Run(0x2a9, 0x2cd, dict(esp=SP), at(SP + 0x24, *v), out=['st0'])]


@site('railroad-collide-push-zyx', RGA, COLLIDE)
def _(v, g):  # with the length it starts from (ebx, esi: the two objects)
    if g == 'generals':  # the results stay on the x87 stack
        return [Run(0x285, 0x2fc, dict(esi=OBJ, esp=SP), at(SP + 0x2c, *v) + [(SP + 0x24, OBJ)], out=['st3', 'st0', 'st2'])]
    return [Run(0x2a9, 0x318, dict(esi=OBJ, esp=SP), at(SP + 0x24, *v) + [(SP + 0x20, OBJ)], out=words(SP + 0x24, 3))]


@site('railroad-normalize-zyx slam', RGA, COLLIDE)
def _(v, g):
    return [Run(*((0x3de, 0x423) if g == 'zh' else (0x485, 0x4ca)), dict(esp=SP), at(SP + 0x10, *v), st=[v[2]], out=words(SP + 0x10, 3))]


@site('railroad-normalize-zyx spin', RGA, COLLIDE)
def _(v, g):
    return [Run(*((0x772, 0x7bb) if g == 'zh' else (0x834, 0x87d)), dict(esp=SP), at(SP + 0x10, *v), out=words(SP + 0x10, 3))]


@site('railroad-collide-dot-zyx', RGA, COLLIDE)
def _(v, g):  # delta, the train's direction
    return [Run(*((0x429, 0x448) if g == 'zh' else (0x4d0, 0x4ef)), dict(eax=P1, esi=OBJ, esp=SP), at(SP + 0x10, *v[:3]) + at(P1, *v[3:]), out=['st0'])]


@site('railroad-collide-heft-recip', RGA, COLLIDE)
def _(v, g):
    if g == 'generals':
        return [Run(0x79e, 0x7aa, dict(ebp=OBJ, esp=SP), [(OBJ + 0x98, v[0])], out=['st0'])]
    return [Run(0x6e0, 0x6ec, dict(edi=OBJ, esp=SP), [(OBJ + 0x9c, v[0])], out=['st0'])]


@site('railroad-collide-spin-zyx', RGA, COLLIDE)
def _(v, g):  # the cross product (its z is VC6's constant 0, loaded here), delta; a speed of 1
    if g == 'generals':
        return [Run(0x890, 0x8af, dict(ebp=OBJ, esi=P1, esp=SP), [(SP + 0x2c, v[0]), (OBJ + 0x98, ONE)] + at(SP + 0x10, *v[3:]), st=[v[1], v[2]], out=['st0'])]
    return [Run(0x7ce, 0x7ed, dict(edi=OBJ, ebx=P1, esp=SP), [(SP + 0x4c, v[0]), (OBJ + 0x9c, ONE)] + at(SP + 0x10, *v[3:]), st=[v[1], v[2]], out=['st0'])]


@site('railroad-collide-spin-rate', RGA, COLLIDE)
def _(v, g):
    if g == 'generals':
        return [Run(0x8a9, 0x8b5, dict(ebp=OBJ, esp=SP), [(OBJ + 0x98, v[1])], st=[v[0]], out=['st0'])]
    return [Run(0x7e7, 0x7f3, dict(edi=OBJ, esp=SP), [(OBJ + 0x9c, v[1])], st=[v[0]], out=['st0'])]


@site('railroad-anchor-dist-zyx', RGA, TRACK)
def _(v, g):  # the object's place, a waypoint at 0
    return [Run(0x65, 0x8f, dict(edi=OBJ, ecx=P1, esp=SP), at(OBJ + 0x38, *v) + at(P1 + 0xc, 0, 0, 0), out=['st0'])]


@site('railroad-track-dist-zyx', RGA, TRACK)
def _(v, g):  # the z difference is on the x87 stack by then, below the others
    return [Run(0x2eb, 0x2fd, dict(esp=SP), st=list(v), out=['st0'])]


@site('railroad-turn-unrounded', RGA, '?updatePositionTrackDistance@RailroadBehavior', also=['matrix3d.cpp'])
def _(v, g):  # up to normalizeAngle's call, its argument (the pins' normalizeAngle does nothing)
    return [Run(0x114, 0x125, dict(ecx=OBJ, esp=SP), [(OBJ, v[0]), (OBJ + 0x10, v[1]), (SP + 0x10, v[2])], out=[SP - 4])]


@site('railroad-turn-zeros', RGA, '?updatePositionTrackDistance@RailroadBehavior')
def _(v, g):  # the matrix is written while its first factor is made: its zeros and row 2 are there
    return [Run(0x199, 0x20e, dict(esp=SP), at(SP + 0x24, ONE, 0, 0, v[0], 0, ONE, 0, v[1], 0, 0, ONE, 0) + [(SP + 0x10, v[2])], out=words(SP + 0x24, 12))]


@site('structurecollapse-fall-rate', 'StructureCollapseUpdate.cpp', '?update@StructureCollapseUpdate')
def _(v, g):  # gravity, damping, speed; TheWritableGlobalData is loaded at 0x15d, so it starts behind that
    return [Run(0x163, 0x175, dict(edx=P1, edi=P2, esi=THIS, esp=SP), [(P1 + 0x1b8, v[0])], st=[v[2], v[1]], out=['st0'])]


@site('structuretopple-acceleration', STU, '?update@StructureToppleUpdate', also=['Trig.cpp'])
def _(v, g):
    return [Run(0x94, 0xb8, dict(esi=THIS, ecx=P1, esp=SP), [(THIS + 0x24, v[0]), (THIS + 0x28, v[1])], out=['st0'])]


@site('structuretopple-rotate', STU, '?update@StructureToppleUpdate')
def _(v, g):  # the object's matrix, the speed, the direction
    return [Run(0x290, 0x408, dict(esi=THIS, esp=SP), at(OBJ + 8, *v[:12]) + [(THIS + 0x20, v[12]), (THIS + 0x14, v[13]), (THIS + 0x18, v[14]), (THIS - 8, OBJ)],
                out=words(SP + 0x30, 12))]


@site('structuretopple-burst-trig', STU, '?beginStructureTopple@StructureToppleUpdate', also=['Trig.cpp'])
def _(v, g):  # the building's place, the radius, the angle (the first push is the Cos's)
    return [Run(*((0x1df, 0x1fe) if g == 'zh' else (0x1e8, 0x207)), dict(esi=THIS, edi=OBJ, ebp=OBJ + 0x38, ebx=v[3], esp=SP), at(OBJ + 0x38, *v[:2]) + [(SP, v[3]), (SP + 0x30, v[2])], out=[THIS + 0x48, 'st0'])]


@site('structuretopple-component-trig', STU, '?applyCrushingDamage@StructureToppleUpdate', also=['Trig.cpp'])
def _(v, g):
    return [Run(*((0xef, 0x111) if g == 'zh' else (0xf8, 0x11a)), dict(esi=v[1], ebx=OBJ, esp=SP), [(SP + 0x18, v[0]), (OBJ + 0x98, v[0])], out=[SP + 0x18, 'st0'])]


@site('structuretopple-max-distance', STU, '?applyCrushingDamage@StructureToppleUpdate', also=['Trig.cpp'])
def _(v, g):
    return [Run(*((0x14b, 0x15a) if g == 'zh' else (0x154, 0x163)), dict(eax=v[1], edx=v[1], edi=THIS, esp=SP), [(THIS + 0x54, v[0])], out=['st0'])]


@site('structuretopple-crush-trig', STU, '?applyCrushingDamage@StructureToppleUpdate', also=['Trig.cpp'])
def _(v, g):
    return [Run(*((0x177, 0x18f) if g == 'zh' else (0x180, 0x198)), dict(esi=v[1], esp=SP), [(SP + (0x24 if g == 'zh' else 0x28), v[0])], out=[SP + 0x18, 'st0'])]


@site('structuretopple-crush-last-trig', STU, '?applyCrushingDamage@StructureToppleUpdate', also=['Trig.cpp'])
def _(v, g):
    return [Run(*((0x1c8, 0x1e0) if g == 'zh' else (0x1d1, 0x1e9)), dict(esi=v[1], esp=SP), [(SP + (0x14 if g == 'zh' else 0x10), v[0])], out=[SP + 0x18, 'st0'])]


@site('structuretopple-line-trig', STU, '?doDamageLine@StructureToppleUpdate', also=['Trig.cpp'])
def _(v, g):  # the building's place, jcos, jsin, i, the angle
    return [Run(0x41, 0x72, dict(edi=v[5], esi=OBJ, esp=SP), at(OBJ + 0x38, *v[:2]) + [(SP + 0x38, v[2]), (SP + 0x3c, v[3]), (SP + 0x10, v[4])], out=[SP + 0x20, 'st0'])]


@site('structuretopple-line-end-trig', STU, '?doDamageLine@StructureToppleUpdate', also=['Trig.cpp'])
def _(v, g):
    return [Run(0x115, 0x14e, dict(esi=OBJ, esp=SP), at(OBJ + 0x38, *v[:2]) + [(SP + 0x38, v[2]), (SP + 0x3c, v[3]), (SP + 0x40, v[4]), (SP + 0x44, v[5])],
                out=[SP + 0x20, 'st0'])]


@site('neutron-truedir-zyx', NMU, '?doAttack@NeutronMissileUpdate')
def _(v, g):  # the matrix's x axis
    return [Run(0x325, 0x3d1, dict(ebp=BP, esp=SP), [(BP - 0xd0 + 16 * k, v[k]) for k in range(3)], out=[BP - 0x10, BP - 0xc, 'st0'])]


@site('neutron-turn-dot', NMU, '?doAttack@NeutronMissileUpdate')
def _(v, g):
    return [Run(0x14d, 0x166, dict(ebp=BP, esp=SP), at(BP - 0x24, *v[:3]) + at(BP - 0x4c, *v[3:]), out=[BP - 0x14])]


@site('neutron-turn-axis', NMU, '?doAttack@NeutronMissileUpdate')
def _(v, g):
    return [Run(0x20f, 0x2f8, dict(ebp=BP, esp=SP), at(BP - 0x10, *v), out=[BP - 0x94 + 16 * i + 4 * j for i in range(3) for j in range(3)])]


@site('neutron-launch-rotate', NMU, '?doLaunch@NeutronMissileUpdate')
def _(v, g):
    return [Run(0x168, 0x1f8, dict(esp=SP), at(SP + 0x18, *v), out=words(SP + 0x18, 12))]


# Batch 51b: compares that meet a NaN (VC6 tests C0 or C3 alone). The six force
# clamps (mass 1, so the force needed is the speed delta; "other" keeps the
# force in st0 and stores the force needed over the mass), the lift's brake
# distance (maxAccel 1 on the stack: the result is 1 when VC6 takes the full
# acceleration; with no climb speed 0 and a speed limit of -1 the other branch
# gives -1) and one point of a rectangle (cos 1, sin 0, the rectangle at 0: the
# point's coordinates are the distances; the count of points inside).
for _which, _func, _start, _end, _mass, _delta, _force in (
        ('treads', '?moveTowardsPositionTreads@', 0x364, 0x38b, 0x44, 0x34, 0x40),
        ('wheels', '?moveTowardsPositionWheels@', 0x7cc, 0x7f3, 0x78, 0x74, 0x68),
        ('legs', '?moveTowardsPositionLegs@', 0x32d, 0x354, 0x2c, 0x30, 0x38),
        ('climb', '?moveTowardsPositionClimb@', 0x45f, 0x486, 0x40, 0x44, 0x4c),
        ('hover', '?maintainCurrentPositionHover@', 0x12b, 0x152, 0xc, 0x24, 0x28)):
    @site('locomotor-force-clamp-nan ' + _which, 'Locomotor.cpp', _func)
    def _(v, g, start=_start, end=_end, mass=_mass, delta=_delta, force=_force):
        return [Run(start, end, dict(esp=SP), [(SP + mass, ONE), (SP + delta, v[1]), (SP + force, v[0])], out=[SP + force])]


@site('locomotor-force-clamp-nan other', 'Locomotor.cpp', '?moveTowardsPositionOther@')
def _(v, g):
    return [Run(0x30c, 0x335, dict(esp=SP), [(SP + 0x44, ONE), (SP + 0x34, v[1])], st=[v[0]], out=['st0'])]


@site('locomotor-lift-brake-nan', 'Locomotor.cpp', '?calcLiftToUseAtPt@')
def _(v, g):  # from the brake distance's fabs: (brakeDist, deltaZ)
    return [Run(0xf2, 0x165, dict(esi=P1, esp=SP), [(SP + 0x1c, v[1]), (SP + 0x10, 0), (P1, P2), (P2 + 4, 0), (P2 + 0x4c, bits(-1.0))],
                st=[ONE, v[0]], out=['st0'])]


@site('partition-rect-points-nan', 'PartitionManager.cpp', '?testRotatedPointsAgainstRect@')
def _(v, g):  # one turn of the loop: (ptx_new, pty_new, major, minor), as the point (ptx, pty) before
    # its rotation by cos 1, sin 0: ptx_new = |ptx - pty * 0|, pty_new = |ptx * 0 + pty|, so a NaN in
    # either makes both NaN, the only NaN states the code reaches (shadow_vc6_sites.py --random makes
    # no other; batch 51c)
    return [Run(0x57, 0xaa, dict(ecx=P1, esi=P2, edx=OBJ + 16, edi=OBJ, ebx=4, esp=SP),
                at(P1, v[0], v[1]) + at(P2, 0, 0) + [(SP + 0x1c, ONE), (SP + 0xc, v[2]), (SP + 0x10, v[3]), (OBJ, 0)] + at(OBJ + 16, 0, 0),
                st=[0], out=[OBJ])]

# Batch 51c: the tracked and wheeled locomotors' braking compares and every
# locomotor's "speedDelta != 0". Each run ends at the compare's jump, and its
# eax (fnstsw ax) gives VC6's branch: 1 when it enters the statement, -1 when
# not. The jump tests C0 (ah & 1, je past the statement) for the braking
# compares and C3 (ah & 0x40, jne past it) for the speed delta. The treads keep
# onPathDistToGoal at esp+0x40 and slowDownDist at esp+0x34; the wheels at
# esp+0x74 and esp+0x20 (effectiveSlowDownDist there too); the speed delta is
# st0 at its fcomp.
MINUS_ONE = bits(-1.0)


def branch(start, end, mask, enters_when_set, mem=(), st=()):
    return [Run(start, end, dict(esp=SP), list(mem), st=list(st), out=['eax']),
            lambda prev: [ONE if (((prev[0] >> 8) & mask) != 0) == enters_when_set else MINUS_ONE]]


for _name, _func, _start, _end, _on, _slow in (
        ('locomotor-brake-start-nan', 'Treads', 0x1d0, 0x1e5, 0x40, 0x34),  # fcomp; mov ecx,1; fnstsw ax; test cl,ah
        ('locomotor-brake-stop-nan treads', 'Treads', 0x215, 0x226, 0x40, 0x34),
        ('locomotor-brake-stop-nan wheels', 'Wheels', 0x520, 0x531, 0x74, 0x20),
        ('locomotor-brake-half-nan treads', 'Treads', 0x2ad, 0x2c0, 0x40, 0x34),
        ('locomotor-brake-half-nan wheels', 'Wheels', 0x61a, 0x62d, 0x74, 0x20)):
    @site(_name, 'Locomotor.cpp', '?moveTowardsPosition%s@' % _func)
    def _(v, g, start=_start, end=_end, on=_on, slow=_slow):  # (onPathDistToGoal, slowDownDist)
        return branch(start, end, 1, True, [(SP + on, v[0]), (SP + slow, v[1])])


@site('locomotor-wheels-slowdown-floor-nan', 'Locomotor.cpp', '?moveTowardsPositionWheels@')
def _(v, g):  # fld; fcomp 10; mov [esp+0x34],eax; fnstsw ax; test ah,1
    return branch(0x342, 0x355, 1, True, [(SP + 0x20, v[0])])


for _which, _func, _at in (('treads', 'Treads', 0x2fb), ('wheels', 'Wheels', 0x72e), ('legs', 'Legs', 0x2c8),
                           ('climb', 'Climb', 0x3c7), ('other', 'Other', 0x2ad)):
    @site('locomotor-speed-delta-nan ' + _which, 'Locomotor.cpp', '?moveTowardsPosition%s@' % _func)
    def _(v, g, at=_at):  # fcomp 0; fnstsw ax; test ah,0x40; jne past the statement
        return branch(at, at + 0xb, 0x40, False, st=[v[0]])

GAME_DIRS = {'zh': 'GeneralsMD/Code/GameEngine', 'generals': 'Generals/Code/GameEngine', 'core': 'GeneralsMD/Code/GameEngine'}


# The functions' code (Image.hash) the offsets are for.
HASHES = {(name, game): code for name, codes in {
    'locomotor-force-clamp-nan treads': {'6ba224549edbbef3': 'zh', 'a4cab2faa36b1827': 'generals'},
    'locomotor-force-clamp-nan wheels': {'a8085cc964a3d48c': 'zh', '3dfd0e7dcfe52862': 'generals'},
    'locomotor-force-clamp-nan legs': {'8a8bbbccadd2ef75': 'zh', 'bc2b7a77aa71b2cf': 'generals'},
    'locomotor-force-clamp-nan climb': {'5ddbcf6a11483d3f': 'zh', 'ab6bcb1a12e35009': 'generals'},
    'locomotor-force-clamp-nan other': {'b0741adbe86694d9': 'zh', '9d9925bd3160174b': 'generals'},
    'locomotor-force-clamp-nan hover': {'d404a4ef2237e69e': 'zh', 'aedff628c8482d06': 'generals'},
    'locomotor-lift-brake-nan': {'ce2843608ab92860': 'zh', 'e20c94bc8b27a805': 'generals'},
    'locomotor-brake-start-nan': {'6ba224549edbbef3': 'zh', 'a4cab2faa36b1827': 'generals'},
    'locomotor-brake-stop-nan treads': {'6ba224549edbbef3': 'zh', 'a4cab2faa36b1827': 'generals'},
    'locomotor-brake-stop-nan wheels': {'a8085cc964a3d48c': 'zh', '3dfd0e7dcfe52862': 'generals'},
    'locomotor-brake-half-nan treads': {'6ba224549edbbef3': 'zh', 'a4cab2faa36b1827': 'generals'},
    'locomotor-brake-half-nan wheels': {'a8085cc964a3d48c': 'zh', '3dfd0e7dcfe52862': 'generals'},
    'locomotor-wheels-slowdown-floor-nan': {'a8085cc964a3d48c': 'zh', '3dfd0e7dcfe52862': 'generals'},
    'locomotor-speed-delta-nan treads': {'6ba224549edbbef3': 'zh', 'a4cab2faa36b1827': 'generals'},
    'locomotor-speed-delta-nan wheels': {'a8085cc964a3d48c': 'zh', '3dfd0e7dcfe52862': 'generals'},
    'locomotor-speed-delta-nan legs': {'8a8bbbccadd2ef75': 'zh', 'bc2b7a77aa71b2cf': 'generals'},
    'locomotor-speed-delta-nan climb': {'5ddbcf6a11483d3f': 'zh', 'ab6bcb1a12e35009': 'generals'},
    'locomotor-speed-delta-nan other': {'b0741adbe86694d9': 'zh', '9d9925bd3160174b': 'generals'},
    'partition-rect-points-nan': {'323095141b338d15': 'zh generals'},
    'physics-ypr-damping-round': {'927fffc0ea7296c6': 'zh generals'},
    'partition-center3d-zyx': {'01b0fc70c5871200': 'zh generals'},
    'partition-boundary3d-zyx': {'54dfa31c04c31034': 'zh generals'},
    'partition-sqrdist3d-zyx': {'9b2a07147d5c552c': 'zh generals'},
    'physics-forward3d-zyx': {'1eecdaea0ec11fd4': 'zh generals'},
    'physics-velmag-zyx': {'9fb55c647658f302': 'zh generals'},
    'physics-collide-dist-zyx': {'36bb528f49f1298e': 'zh', '6bf0a49eb0002069': 'generals'},
    'neutron-blast-dist-yzx': {'789969fbd286597d': 'zh generals'},
    'bezier-approx-length-x-last': {'f42c69543a1f8a7e': 'core'},
    'd3dx-vec4-dot': {'181358c991b0c337': 'core'},
    'd3dx-vec4-transform': {'b63a615858fc672c': 'core'},
    'd3dx-vec4-transform sse': {'b63a615858fc672c': 'core'},
    'dock-approach-dir-zyx': {'af80fe211caa3951': 'zh generals'},
    'dozer-repair-dir-zyx': {'15f1d909cb8ba746': 'zh generals'},
    'thing-transform-point': {'f85075a21a8aa92a': 'zh generals'},
    'thing-bone-world-pos': {'61e162c875e81f9c': 'zh generals'},
    'matrix3d-mul-vc6': {'2e39fe155f31149d': 'zh generals'},
    'matrix3d-postmul-vc6': {'5ea8a74d89daa341': 'zh generals'},
    'pathfind-cell-size-recip': {'ed581a67a4bbceec': 'zh', '2997b84a3b44fed5': 'generals'},
    'dumbprojectile-victim-moved-zyx': {'d0751537df2a88b3': 'zh', '64cf90623e711d88': 'generals'},
    'dumbprojectile-victim-normalize-cse': {'d0751537df2a88b3': 'zh', '64cf90623e711d88': 'generals'},
    'dumbprojectile-dir-zyx step 0': {'d0751537df2a88b3': 'zh'},
    'dumbprojectile-dir-zyx': {'d0751537df2a88b3': 'zh', '64cf90623e711d88': 'generals'},
    'dumbprojectile-flightpath-yzx': {'2a8aaee5df5a1713': 'zh generals'},
    'slowdeath-random-force-rotate': {'9615c0707aaa19ce': 'zh generals'},
    'bezfwd-start-vc6': {'78fc027b1ae3683f': 'core'},
    'bridge-height-plane-x-last': {'0d5927a880bf59d0': 'zh generals'},
    'align-normal-x-zyx': {'88387afa9c940bd9': 'zh generals'},
    'topple-speed-zyx': {'9f61e3830628051e': 'zh', '9771a5e240927420': 'generals'},
    'missile-fire-dir-zyx': {'365f45e3c09504d9': 'zh', 'eb8caad71a4d22c5': 'generals'},
    'jet-takeoff-dist-zyx': {'26cf1e33fbe29bef': 'zh'},
    'locomotor-maintain-wings-atan-unrounded': {'9dad50bcf4ea1fc1': 'zh', '5a9f6359c0573b8a': 'generals'},
    'locomotor-maintain-wings-trig-unrounded': {'9dad50bcf4ea1fc1': 'zh', '5a9f6359c0573b8a': 'generals'},
    'locomotor-projectile-dist-zxy': {'38e1b027367ea2f9': 'zh', '5392aa32b2120b2d': 'generals'},
    'aistates-missile-lead-zyx': {'f0bd6cba34321955': 'zh', 'f859a35ee90cbbca': 'generals'},
    'ini-rgb': {'d5411a86f5d58036': 'core'},
    'thing-unit-direction-zyx': {'f47a2b6a6ddf2f10': 'zh generals'},
    'productionexit-offset-zyx DefaultProductionExitUpdate.cpp': {'465399a7a340d70c': 'zh generals'},
    'productionexit-offset-zyx QueueProductionExitUpdate.cpp': {'465399a7a340d70c': 'zh generals'},
    'productionexit-offset-zyx SupplyCenterProductionExitUpdate.cpp': {'465399a7a340d70c': 'zh generals'},
    'locomotor-angle-minspeed': {'c1c197e039ca96ab': 'zh', 'bf6ef311c616f734': 'generals'},
    'locomotor-recip-treads-slowdown': {'6ba224549edbbef3': 'zh', 'a4cab2faa36b1827': 'generals'},
    'locomotor-recip-wheels-slowdown': {'a8085cc964a3d48c': 'zh', '3dfd0e7dcfe52862': 'generals'},
    'locomotor-recip-fix-position': {'4833e0c2a29d165d': 'zh', 'feda8f88d94ca0ab': 'generals'},
    'locomotor-cross-zyx': {'78fa39c6c2346a77': 'zh generals'},
    'weapon-damage-cone-zyx': {'114947e1063c7c9a': 'zh'},
    'weapon-damage-cone-zyx edge': {'114947e1063c7c9a': 'zh'},
    'railroad-collide-dist-zyx': {'e217a98256062b78': 'zh', '02e8adfa0d85060b': 'generals'},
    'railroad-collide-push-zyx': {'e217a98256062b78': 'zh', '02e8adfa0d85060b': 'generals'},
    'railroad-normalize-zyx slam': {'e217a98256062b78': 'zh', '02e8adfa0d85060b': 'generals'},
    'railroad-normalize-zyx spin': {'e217a98256062b78': 'zh', '02e8adfa0d85060b': 'generals'},
    'railroad-collide-dot-zyx': {'e217a98256062b78': 'zh', '02e8adfa0d85060b': 'generals'},
    'railroad-collide-heft-recip': {'e217a98256062b78': 'zh', '02e8adfa0d85060b': 'generals'},
    'railroad-collide-spin-zyx': {'e217a98256062b78': 'zh', '02e8adfa0d85060b': 'generals'},
    'railroad-collide-spin-rate': {'e217a98256062b78': 'zh', '02e8adfa0d85060b': 'generals'},
    'railroad-anchor-dist-zyx': {'f8ca625a384bfe60': 'zh', '3a7081a78c315da4': 'generals'},
    'railroad-track-dist-zyx': {'f8ca625a384bfe60': 'zh', '3a7081a78c315da4': 'generals'},
    'railroad-turn-unrounded': {'3550caacce650b10': 'zh', '13088bcf02228f60': 'generals'},
    'railroad-turn-zeros': {'3550caacce650b10': 'zh', '13088bcf02228f60': 'generals'},
    'structurecollapse-fall-rate': {'7a1903ba7ff5660d': 'zh', '92b31f405944fe28': 'generals'},
    'structuretopple-acceleration': {'6b44697a09363f39': 'zh', '501faaccf6ef3f52': 'generals'},
    'structuretopple-rotate': {'6b44697a09363f39': 'zh', '501faaccf6ef3f52': 'generals'},
    'structuretopple-burst-trig': {'7191c45b98a53c86': 'zh', '311d0e56d7a192b3': 'generals'},
    'structuretopple-component-trig': {'53a1f35da1a2cb3b': 'zh', 'e9034192b49666c2': 'generals'},
    'structuretopple-max-distance': {'53a1f35da1a2cb3b': 'zh', 'e9034192b49666c2': 'generals'},
    'structuretopple-crush-trig': {'53a1f35da1a2cb3b': 'zh', 'e9034192b49666c2': 'generals'},
    'structuretopple-crush-last-trig': {'53a1f35da1a2cb3b': 'zh', 'e9034192b49666c2': 'generals'},
    'structuretopple-line-trig': {'3c6435af618c075e': 'zh', '6cef1a12bc81304e': 'generals'},
    'structuretopple-line-end-trig': {'3c6435af618c075e': 'zh', '6cef1a12bc81304e': 'generals'},
    'neutron-truedir-zyx': {'5dd1610036b6ca68': 'zh generals'},
    'neutron-turn-dot': {'5dd1610036b6ca68': 'zh generals'},
    'neutron-turn-axis': {'5dd1610036b6ca68': 'zh generals'},
    'neutron-launch-rotate': {'eef9908988697378': 'zh', '422b0f0d38a8bf81': 'generals'},
    'matrix3d-mul-vc6 tiny': {'2e39fe155f31149d': 'zh generals'},
    'matrix3d-postmul-vc6 tiny': {'5ea8a74d89daa341': 'zh generals'},
    'physics-rotate-unrounded': {'f33aa443539c5757': 'zh', '1cf89714a8678cc3': 'generals'},
    'physics-rotate-unrounded tiny': {'f33aa443539c5757': 'zh', '1cf89714a8678cc3': 'generals'},
    'physics-rotate-unrounded tiniest': {'f33aa443539c5757': 'zh', '1cf89714a8678cc3': 'generals'},
    'locomotor-rotate-pivot': {'b0ce67d9a8521cb7': 'zh generals'},
}.items() for code, games in codes.items() for game in games.split()}


class Vc6:
    def __init__(self, build, work):
        self.build, self.work, self.objs, self.images = build, work, {}, {}
        self.slice = os.path.join(work, 'slice')
        subprocess.run(['gcc', '-m32', '-O1', '-fno-pie', '-no-pie', '-o', self.slice, os.path.join(HERE, 'slice.c')], check=True)

    def objects(self, game, file):
        key = (game, file)
        if key not in self.objs:
            if file.endswith('.lib'):
                found = [p for p in glob.glob(os.path.join(self.build, '**', file), recursive=True)]
            else:
                found = glob.glob(os.path.join(self.build, GAME_DIRS[game], '**', file + '.obj'), recursive=True)
                found = found or glob.glob(os.path.join(self.build, 'Core', '**', file + '.obj'), recursive=True)
            if not found:
                raise LookupError('no %s in %s' % (file, self.build))
            self.objs[key] = members(sorted(found)[0])
        return self.objs[key]

    def image(self, game, s, func=None):
        key = (game, s['name'], func)
        if key not in self.images:
            objs = list(self.objects(game, s['file']))
            for other in s['also']:
                objs += self.objects(game, other)
            self.images[key] = Image(objs, func or s['func'], s['exact'] or func is not None)
        return self.images[key]

    def run(self, image, runs):
        """One process for a batch of runs of one image; a run's results, or the fault's text."""
        if not runs:
            return []
        lines = []
        stubs = {}
        for r in runs:
            start = image.start + r.start
            if r.st:
                key = (len(r.st), start)
                if key not in stubs:
                    stubs[key] = image.preload(len(r.st), start)
                start = stubs[key]
            mem = r.mem + at(P3, *r.st)
            # To the function's return: an int3 at the return address the run is given.
            end = image.start + r.end if r.end is not None else CODE + 8
            if r.end is None:
                mem.append((r.regs['esp'], end))
            regs = [r.regs.get(n, 0) for n in REGS]
            lines.append('%x %x %s | %s | %s' % (start, end, ' '.join('%x' % v for v in regs), ' '.join('%x=%x' % w for w in mem),
                                                  ' '.join('%x' % a for a in r.out if isinstance(a, int))))
        path = os.path.join(self.work, 'image.bin')
        with open(path, 'wb') as f:
            f.write(image.mem)
        p = subprocess.run([self.slice, path], input='\n'.join(lines) + '\n', capture_output=True, text=True, check=True)
        names = {a: n for n, a in image.missing.items()}
        got = []
        for r, line in zip(runs, p.stdout.splitlines()):
            if line.startswith('fault'):
                _, sig, eip = line.split()
                eip = int(eip, 16)
                got.append('signal %s at %+#x %s' % (sig, eip - image.start, names.get(eip - 1, '')))
                continue
            mem, st = line.split('st', 1)
            mem, st = [int(x, 16) for x in mem.split()], [int(x, 16) for x in st.split()]
            eax, mem = mem[-1], iter(mem)
            got.append([None if a is None else eax if a == 'eax' else st[int(a[2:])] if isinstance(a, str) else next(mem) for a in r.out])
        return got

    def results(self, game, s, inputs):
        first = [s['run'](v, game) for v in inputs]
        got = self.run(self.image(game, s), [r[0] for r in first])
        for k in range(1, len(first[0]) if first else 0):
            bad = [g for g in got if isinstance(g, str)]
            if bad:
                return got
            following = [r[k](g) for r, g in zip(first, got)]
            if following and isinstance(following[0], list):  # the results, worked out from the run's
                return following
            got = self.run(self.image(game, s, following[0][0]), [r for _, r in following])
        return got


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('build')
    ap.add_argument('work', nargs='?', default='vc6_exec_work')
    ap.add_argument('--site')
    ap.add_argument('--random')
    args = ap.parse_args()
    os.makedirs(args.work, exist_ok=True)
    with open(PINS) as f:
        pins = json.load(f)
    what = 'pinned'
    if args.random:
        what, pins = 'random', {}
        with open(args.random) as f:
            for line in f:
                label, ins, outs = line.rstrip('\n').split('|')
                pins.setdefault(label.rsplit(' (', 1)[0], []).append((ins.split(','), outs.split(',')))
    vc6 = Vc6(args.build, args.work)
    failures = 0
    for name, s in SITES.items():
        if args.site and args.site != name:
            continue
        key = name if name in pins else name.rsplit(' ', 1)[0]
        mine = [([int(x, 16) for x in i], [int(x, 16) for x in o]) for i, o in pins.get(key, [])]
        for game in s['games']:
            try:
                image = vc6.image(game, s)
                got = vc6.results(game, s, [i for i, _ in mine])
            except (LookupError, ValueError) as e:
                print('FAIL %s (%s): %s' % (name, game, e))
                failures += 1
                continue
            bad = []
            for g, (i, o) in zip(got, mine):
                if isinstance(g, str) or any(a is not None and a != b for a, b in zip(g, o)):
                    bad.append((g, i, o))
            unseen = sum(x is None for x in got[0]) if got and not isinstance(got[0], str) else 0
            known = HASHES.get((name, game)) == image.hash
            ok = mine and not bad and known
            print('%s %s (%s): %d of %d %s inputs give the shadow\'s bits in the VC6 code%s%s' % (
                'ok  ' if ok else 'FAIL', name, game, len(mine) - len(bad), len(mine), what, ' (%d result%s it does not compute)' % (unseen, 's'[unseen == 1:]) if unseen else '',
                '' if known else '; the function is not the one the offsets are for (%s)' % image.hash))
            for g, i, o in bad[:3]:
                print('     in %s\n     vc6 %s\n     pin %s' % (' '.join('%08x' % x for x in i),
                      g if isinstance(g, str) else ' '.join('--------' if x is None else '%08x' % x for x in g), ' '.join('%08x' % x for x in o)))
            failures += not ok
    print('FAILED (%d)' % failures if failures else 'PASSED')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
