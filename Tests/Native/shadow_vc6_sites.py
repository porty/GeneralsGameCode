"""native_shadow_vc6_sites: the batch 44 native shadows that no Windows replay
holds (batch 44b, from the review of batch 44: reverting any of them left
every replay's pins and first mismatch unchanged), and batch 47's (a replay
holds some of them only through its first mismatch frame), each pinned by its
own statement.

    shadow_vc6_sites.py BUILD_DIR WORK_DIR [--search | --random N]

For each site the statement(s) a patch replaces are taken from the generated
shadow (BUILD_DIR/native_shadow, named by shadows.txt) and from the original,
found by a line next to them that the patch does not change (so a reverted
patch gives the original's text here too). Both are compiled, with the
compiler and flags of the shadowed unit (BUILD_DIR/compile_commands.json),
into one program as functions of the statement's inputs, and run on inputs
where VC6's evaluation (the shadow) and the text's (the original) differ: the
shadow's results must equal the values pinned here, bit for bit (they are what
the VC6 build computes, batch 44's reading of its asm), and the original's must
differ from them on at least one input (else these inputs could not see a
reverted patch). The sites:

  trig-crt-asin             Trig.cpp ASin: _CIasin as Windows' msvcrt (Lib/VC6CrtMath.h)
  ini-rgb                   INI::parseRGBColor: * (1.0f / 255.0f)
  thing-unit-direction-zyx  Thing::getUnitDirectionVector3D: Normalize summed z first
  locomotor-angle-minspeed  locoUpdate_moveTowardsAngle: fcos/fsin unrounded times minSpeed
  locomotor-recip-treads-slowdown, locomotor-recip-wheels-slowdown,
  locomotor-recip-fix-position  divisions by 1.5 and 5 as reciprocal products
  locomotor-cross-zyx       tryToRotateVector3D: Normalized_Cross_Product summed z first
  weapon-damage-cone-zyx    (Zero Hour) the damage cone: Normalize and dot z first, Cos unrounded
  productionexit-offset-zyx the three production exits' offset Normalize, z first

and batch 47's (from per-frame dumps of the Windows replays against the VC6
build's, and the scripted audit of its objects): sums VC6 reassociates or
inlines in another order (Normalize / length / squared distances z first or
x last, Matrix3D::mul and postMul as the build's one compiled copy, the
Bezier iterator's start and approximate length, the bridge plane, the
terrain-aligned x axis, Thing's transforms), reused subexpressions (the
projectile's victim-tracking normalize), unrounded fsin / fcos / fpatan
(SlowDeathBehavior's random-force rotation, maintainCurrentPositionWings),
the pathfinder's reciprocal cell size, and (not shadows) D3DX's
D3DXVec4Transform / D3DXVec4Dot as Utility/d3dx8math_compat.h evaluates them;

and batch 49's (a native client and the VC6 build in one network game): the
trains' distances, directions and turns (RailroadGuideAIUpdate.cpp), a script
timer's seconds as frames, buildings that collapse or topple, the distance to
a vehicle's last crush point, places on a circle, a rectangle's corners;

and batch 49b's, from a sweep of every length() and normalize() of the logic
against the objects and the sites the reviews of 49 and 50b named: the neutron
missile's flight, the wheeled and climbing locomotors, footprints in the
pathfinder, building placement, flattened ground, scaffolds, production exits,
distances and directions site by site; amounts per second or percent whose
constant divisor VC6 multiplies by (healing, draining, speeds, script and AI
percentages: found from the health words of the Windows replays); and products
below 2^-126, of which the x87 keeps 24 bits (tilts that decay: "tiny");

and batch 51b's: compares that meet a NaN in play, which VC6 tests by C0 or
C3 alone (true when unordered): the six locomotors' force clamp, the lift's
brake distance, a rectangle's "point inside" (vc6_exec runs VC6's code on the
same inputs); and batch 51c's of that kind: the tracked and wheeled
locomotors' braking compares and every locomotor's "speedDelta != 0";

and batch 54's: ACos's result used from the register, where Windows' msvcrt
leaves a double (Wine's a 24-bit value, which rounding again does not change,
so these showed only on Windows): the uplink cannon's turn and its rotation,
the neutron missile's turn limit, the heading a toppled building is turned to
and a bridge scaffold's second angle.

each in both games' copies where both have it. --search prints, per site, the
first inputs (from a fixed random sequence) where the two differ, and the
shadow's results: how the pinned values were chosen (also, per result, the
first input where that result differs). Exit 0 when all hold.
"""
import json
import os
import re
import shlex
import subprocess
import sys

build, work = sys.argv[1], sys.argv[2]
search = '--search' in sys.argv[3:]
failures = 0


def check(ok, what):
    global failures
    print('%s %s' % ('ok  ' if ok else 'FAIL', what))
    if not ok:
        failures += 1
    return ok


# The sites: the shadowed file (path suffix), an anchor (a regular expression
# for one line the patch leaves alone), how many lines after it to skip and
# then take, and the C++ function around the taken text. Inputs and outputs
# are floats (an int for INI's colors); the outputs are printed as their bits.
SITES = [
    dict(name='trig-crt-asin', file='/Lib/Trig.cpp', anchor=r'^Real ASin\(Real x\)$', skip=4, take=1, games=['core'],
         ins=1, outs=1,
         body='static Real asinOf(Real x) {\n%s\n}\nstatic void F(const float *in, float *out) { out[0] = asinOf(in[0]); }',
         gen='in[0] = uni(-1.0f, 1.0f);',
         ),
    dict(name='ini-rgb', file='/INI.cpp', anchor=r'^\s*RGBColor \*theColor = \(RGBColor \*\)store;\s*$', skip=0, take=3,
         games=['core'], ins=3, outs=3, intin=True,
         body='static void F(const float *in, float *out) { Int colors[3] = {(Int)in[0], (Int)in[1], (Int)in[2]}; RGBColor c; RGBColor *theColor = &c;\n%s\n out[0] = c.red; out[1] = c.green; out[2] = c.blue; }',
         gen='for (int k = 0; k < 3; ++k) in[k] = (float)(rnd() % 256);'),
    dict(name='thing-unit-direction-zyx', file='/GameEngineThing/Thing.cpp', anchor=r'^\s*Vector3 vdir = m_transform\.Get_X_Vector\(\);\s*$',
         skip=0, take=1, games=['zh', 'generals'], ins=3, outs=3,
         body='static void F(const float *in, float *out) { Vector3 vdir(in[0], in[1], in[2]);\n%s\n out[0] = vdir.X; out[1] = vdir.Y; out[2] = vdir.Z; }',
         gen='in[0] = uni(-1.0f, 1.0f); in[1] = uni(-1.0f, 1.0f); in[2] = uni(-0.3f, 0.3f);'),
    dict(name='locomotor-angle-minspeed', file='/GameLogicObject/Locomotor.cpp',
         anchor=r"^\s*// can't stay in one place; move in the desired direction at min speed\.\s*$", skip=1, take=2,
         games=['zh', 'generals'], ins=4, outs=2,
         body='static void F(const float *in, float *out) { Coord3D desiredPos = {in[0], in[1], 0.0f}; Real goalAngle = in[2]; Real minSpeed = in[3];\n%s\n out[0] = desiredPos.x; out[1] = desiredPos.y; }',
         gen='in[0] = uni(0.0f, 2000.0f); in[1] = uni(0.0f, 2000.0f); in[2] = uni(-3.1415927f, 3.1415927f); in[3] = uni(0.1f, 30.0f);'),
    dict(name='locomotor-recip-treads-slowdown', file='/GameLogicObject/Locomotor.cpp',
         anchor=r'^\s*Real slowDownTime = actualSpeed / getBraking\(\);\s*$', skip=0, take=1,
         games=['zh', 'generals'], ins=2, outs=1,
         body='static void F(const float *in, float *out) { Real actualSpeed = in[0]; Real slowDownTime = in[1];\n%s\n out[0] = slowDownDist; }',
         gen='in[0] = uni(0.0f, 40.0f); in[1] = uni(0.0f, 40.0f);'),
    dict(name='locomotor-recip-wheels-slowdown', file='/GameLogicObject/Locomotor.cpp',
         anchor=r'^\s*Real slowDownTime = actualSpeed / getBraking\(\) \+ 1\.0f;\s*$', skip=0, take=1,
         games=['zh', 'generals'], ins=2, outs=1,
         body='static void F(const float *in, float *out) { Real actualSpeed = in[0]; Real slowDownTime = in[1];\n%s\n out[0] = slowDownDist; }',
         gen='in[0] = uni(-40.0f, 40.0f); in[1] = uni(0.0f, 40.0f);'),
    dict(name='locomotor-recip-fix-position', file='/GameLogicObject/Locomotor.cpp',
         anchor=r'^\s*Coord3D correction;\s*$', skip=0, take=2,
         games=['zh', 'generals'], ins=3, outs=2,
         body='static void F(const float *in, float *out) { Int dx = (Int)in[0], dy = (Int)in[1]; Physics phys = {in[2]}; const Physics *physics = &phys; Coord3D correction = {0.0f, 0.0f, 0.0f};\n%s\n out[0] = correction.x; out[1] = correction.y; }',
         gen='in[0] = (float)((int)(rnd() % 3) - 1); in[1] = (float)((int)(rnd() % 3) - 1); in[2] = uni(1.0f, 200.0f);'),
    dict(name='locomotor-cross-zyx', file='/GameLogicObject/Locomotor.cpp',
         anchor=r'^\s*Vector3 objCrossGoal;\s*$', skip=0, take=1,
         games=['zh', 'generals'], ins=6, outs=3,
         body='static void F(const float *in, float *out) { Vector3 curDir(in[0], in[1], in[2]), goalDir(in[3], in[4], in[5]); Vector3 objCrossGoal;\n%s\n out[0] = objCrossGoal.X; out[1] = objCrossGoal.Y; out[2] = objCrossGoal.Z; }',
         gen='for (int k = 0; k < 6; k += 3) { Vector3 d(uni(-1.0f, 1.0f), uni(-1.0f, 1.0f), uni(-1.0f, 1.0f)); d.Normalize(); in[k] = d.X; in[k + 1] = d.Y; in[k + 2] = d.Z; }'),  # two directions, normalized
    dict(name='weapon-damage-cone-zyx', file='/GameLogicObject/Weapon.cpp',
         anchor=r'^\s*sourceVector\.Normalize\(\);\s*$', skip=-1, take=7,
         games=['zh'], ins=7, outs=4, same_outs=[3], wrongs=slice(0, 2),  # off the edge only the vector differs; the edge site below pins inside
         body='static void F(const float *in, float *out) { Vector3 sourceVector(in[0], in[1], in[2]); Vector3 damageVector(in[3], in[4], in[5]); Real allowedAngle = in[6]; float inside = 0.0f;\n for (int once = 0; once < 1; ++once) {\n%s\n inside = 1.0f; }\n out[0] = damageVector.X; out[1] = damageVector.Y; out[2] = damageVector.Z; out[3] = inside; }',
         gen='for (int k = 0; k < 3; ++k) in[k] = uni(-1.0f, 1.0f); for (int k = 3; k < 6; ++k) in[k] = uni(-300.0f, 300.0f); in[6] = uni(0.1f, 1.5f);'),
]
# The damage cone's edge: a victim at the allowed angle's edge, where the dot
# product meets Cos's result (unrounded in VC6's comparison).
SITES.append(dict(SITES[-1], key='weapon-damage-cone-zyx edge', same_outs=[0, 1, 2], wrongs=slice(2, 4),  # pins inside (the dot); the vector is the site above's
                  gen='Vector3 u(uni(-1.0f, 1.0f), uni(-1.0f, 1.0f), uni(-1.0f, 1.0f)), p, q(uni(-1.0f, 1.0f), uni(-1.0f, 1.0f), uni(-1.0f, 1.0f)); u.Normalize(); Vector3::Cross_Product(u, q, &p); p.Normalize(); '
                      'const float a = uni(0.1f, 1.5f); const double e = a + uni(-2e-7f, 2e-7f), r = uni(5.0f, 300.0f); '
                      'in[0] = u.X; in[1] = u.Y; in[2] = u.Z; in[3] = (float)(r * (cos(e) * u.X + sin(e) * p.X)); in[4] = (float)(r * (cos(e) * u.Y + sin(e) * p.Y)); in[5] = (float)(r * (cos(e) * u.Z + sin(e) * p.Z)); in[6] = a;'))
for f in ('DefaultProductionExitUpdate.cpp', 'QueueProductionExitUpdate.cpp', 'SupplyCenterProductionExitUpdate.cpp'):
    SITES.append(dict(name='productionexit-offset-zyx ' + f, file='/GameLogicProductionExit/' + f,
                      anchor=r'^\s*Vector3 offset = p;\s*$', skip=0, take=1, games=['zh', 'generals'], ins=3, outs=3,
                      body='static void F(const float *in, float *out) { Vector3 offset(in[0], in[1], in[2]);\n%s\n out[0] = offset.X; out[1] = offset.Y; out[2] = offset.Z; }',
                      gen='in[0] = uni(-60.0f, 60.0f); in[1] = uni(-60.0f, 60.0f); in[2] = uni(-5.0f, 5.0f);'))


# Batch 47: the sites found by diffing native per-frame dumps against the VC6
# build's (the Windows replays that mismatched natively before they did on VC6),
# and those of the scripted audit of the VC6 objects (sum order, unrounded
# fsin / fcos / fpatan, reciprocal constants) that the replays reach.
def coord(name, k):
    return 'Coord3D %s = {in[%d], in[%d], in[%d]};' % (name, k, k + 1, k + 2)


def vec(name, k):
    return 'Vector3 %s(in[%d], in[%d], in[%d]);' % (name, k, k + 1, k + 2)


def outs3(a, x='x', y='y', z='z', k=0):
    return ' out[%d] = %s.%s; out[%d] = %s.%s; out[%d] = %s.%s;' % (k, a, x, k + 1, a, y, k + 2, a, z)


def body(pre, post):
    return 'static void F(const float *in, float *out) { ' + pre + '\n%s\n' + post + ' }'


GEN3 = 'in[0] = uni(-400.0f, 400.0f); in[1] = uni(-400.0f, 400.0f); in[2] = uni(-60.0f, 60.0f);'
GEN3U = 'in[0] = uni(-1.0f, 1.0f); in[1] = uni(-1.0f, 1.0f); in[2] = uni(-1.0f, 1.0f);'
GEN_MTX = ('const float a = uni(-3.1415927f, 3.1415927f), b = uni(-0.6f, 0.6f); '
           'in[0] = (float)(cos(a) * cos(b)); in[1] = (float)-sin(a); in[2] = (float)(-cos(a) * sin(b)); in[3] = uni(0.0f, 3000.0f); '
           'in[4] = (float)(sin(a) * cos(b)); in[5] = (float)cos(a); in[6] = (float)(-sin(a) * sin(b)); in[7] = uni(0.0f, 3000.0f); '
           'in[8] = (float)sin(b); in[9] = uni(-0.5f, 0.5f); in[10] = (float)cos(b); in[11] = uni(0.0f, 100.0f); ')  # a skew in row 2, so each row's sum order shows
SET_MTX = ('Matrix3D m_transform(in[0], in[1], in[2], in[3], in[4], in[5], in[6], in[7], in[8], in[9], in[10], in[11]);')
MX = 'struct Mx { Vector4 Row[3]; };\nstatic void load(Vector4 *row, const float *in) { for (int i = 0; i < 3; ++i) row[i] = Vector4(in[4 * i], in[4 * i + 1], in[4 * i + 2], in[4 * i + 3]); }\nstatic void store(const Vector4 *row, float *out) { for (int i = 0; i < 3; ++i) { out[4 * i] = row[i].X; out[4 * i + 1] = row[i].Y; out[4 * i + 2] = row[i].Z; out[4 * i + 3] = row[i].W; } }\n'
GEN_MTX24 = 'for (int k = 0; k < 24; ++k) in[k] = (k % 4 == 3) ? uni(-3000.0f, 3000.0f) : uni(-1.0f, 1.0f);'
SITES += [
    dict(name='aistates-missile-lead-zyx', file='/GameLogicAI/AIStates.cpp',
         anchor=r'^\s*if \(mySpeed<5\.0f\) mySpeed = 5\.0f; // avoid divide by 0\.\s*$', skip=0, take=1,
         games=['zh', 'generals'], ins=5, outs=1,
         body=body(coord('delta', 0) + ' Real goalSpeed = in[3]; Real mySpeed = in[4];', 'out[0] = leadDistance;'),
         gen=GEN3 + ' in[3] = uni(0.0f, 40.0f); in[4] = uni(5.0f, 60.0f);'),
    dict(name='align-normal-x-zyx', file='/GameEngineLogicMap/TerrainLogic.cpp',
         anchor=r'^\s*x\.z = -\(x\.x\*z\.x \+ x\.y\*z\.y\) / z\.z;\s*$', skip=0, take=1, games=['core'], ins=3, outs=3,
         body=body(coord('x', 0), outs3('x')),
         gen='const float a = uni(-3.1415927f, 3.1415927f); in[0] = (float)cos(a); in[1] = (float)sin(a); in[2] = uni(-0.6f, 0.6f);'),
    dict(name='bezfwd-start-vc6', file='/GameEngineCommonBezier/BezFwdIterator.cpp',
         anchor=r'^\s*pDDD = &mDDDq\.x;\s*$', skip=2, take=3, games=['core'], ins=4, outs=3,
         body=body('float a = in[0], b = in[1], c = in[2]; float d = 1.0f / in[3]; float d2 = d * d; float d3 = d * d2; float D, DD, DDD; float *pD = &D, *pDD = &DD, *pDDD = &DDD;',
                   'out[0] = D; out[1] = DD; out[2] = DDD;'),
         gen='in[0] = uni(-3000.0f, 3000.0f); in[1] = uni(-3000.0f, 3000.0f); in[2] = uni(-3000.0f, 3000.0f); in[3] = (float)(2 + rnd() % 40);'),
    dict(name='bezier-approx-length-x-last', file='/GameEngineCommonBezier/BezierSegment.cpp',
         anchor=r'^\s*m_controlPoints\[3\]\.z - m_controlPoints\[0\]\.z \};\s*$', skip=1, take=2, games=['core'], ins=12, outs=2,
         body=body(coord('p0p1', 0) + coord('p1p2', 3) + coord('p2p3', 6) + coord('p0p3', 9), 'out[0] = length0; out[1] = length1;'),
         # the differences of four points (on a 1/512 grid, so that they are exact), as the function forms them
         gen='for (int i = 0; i < 3; ++i) { in[9 + i] = 0.0f; for (int k = i; k < 9; k += 3) { in[k] = (float)((int)(rnd() % 300000u) - 150000) * (i == 2 ? 0.25f : 1.0f) / 512.0f; '
             'in[k] = (float)(int)(in[k] * 512.0f) / 512.0f; in[9 + i] += in[k]; } }'),
    dict(name='bridge-height-plane-x-last', file='/GameEngineLogicMap/TerrainLogic.cpp',
         anchor=r'^Real Bridge::getBridgeHeight\(const Coord3D \*pLoc, Coord3D\* normal\)$', skip=4, take=1, games=['core'],
         ins=9, outs=4, same_outs=[0, 1, 2],  # the normal is Normalize's, as Set computes it
         body=body(vec('left1', 0) + vec('right1', 3) + vec('left2', 6), 'out[0] = plane.N.X; out[1] = plane.N.Y; out[2] = plane.N.Z; out[3] = plane.D;'),
         gen='in[0] = uni(0.0f, 3000.0f); in[1] = uni(0.0f, 3000.0f); in[2] = uni(0.0f, 60.0f); '
             'in[3] = in[0] + uni(-60.0f, 60.0f); in[4] = in[1] + uni(-60.0f, 60.0f); in[5] = in[2] + uni(-3.0f, 3.0f); '
             'in[6] = in[0] + uni(-400.0f, 400.0f); in[7] = in[1] + uni(-400.0f, 400.0f); in[8] = in[2] + uni(-20.0f, 20.0f);'),
    dict(name='dock-approach-dir-zyx', file='/GameLogicDockUpdate/DockUpdate.cpp',
         anchor=r'^\s*Vector3 offset\( theirPosition\.x - ourPosition\.x, theirPosition\.y - ourPosition\.y, theirPosition\.z - ourPosition\.z \);\s*$',
         skip=0, take=1, games=['zh', 'generals'], ins=3, outs=3,
         body=body(vec('offset', 0), outs3('offset', 'X', 'Y', 'Z')), gen=GEN3),
    dict(name='dozer-repair-dir-zyx', file='/GameLogicAIUpdate/DozerAIUpdate.cpp',
         anchor=r'^\s*ourPosition\.z - theirPosition\.z \);\s*$', skip=0, take=1, games=['zh', 'generals'], ins=3, outs=3,
         body=body(vec('offset', 0), outs3('offset', 'X', 'Y', 'Z')), gen=GEN3),
    dict(name='dumbprojectile-dir-zyx', file='/GameLogicObjectBehavior/DumbProjectileBehavior.cpp',
         anchor=r'^\s*Vector3 curDir\(flightStep\.x - prevPos\.x', skip=0, take=1, games=['zh', 'generals'], ins=3, outs=3,
         body=body(vec('curDir', 0), outs3('curDir', 'X', 'Y', 'Z')), gen=GEN3U),
    dict(name='dumbprojectile-dir-zyx', key='dumbprojectile-dir-zyx step 0', file='/GameLogicObjectBehavior/DumbProjectileBehavior.cpp',
         anchor=r'^\s*Vector3 curDir\(curPos\.x - prevPos\.x', skip=0, take=1, games=['zh'], ins=3, outs=3,
         body=body(vec('curDir', 0), outs3('curDir', 'X', 'Y', 'Z')), gen=GEN3U),
    dict(name='dumbprojectile-flightpath-yzx', file='/GameLogicObjectBehavior/DumbProjectileBehavior.cpp',
         anchor=r'^\s*targetVector\.Z = controlPoints\[3\]\.z - controlPoints\[0\]\.z;\s*$', skip=1, take=2,
         games=['zh', 'generals'], ins=3, outs=4,
         body=body(vec('targetVector', 0), 'out[0] = targetDistance;' + outs3('targetVector', 'X', 'Y', 'Z', 1)), gen=GEN3),
    dict(name='dumbprojectile-victim-moved-zyx', file='/GameLogicObjectBehavior/DumbProjectileBehavior.cpp',
         anchor=r'^\s*delta\.z = newVictimPos\.z - m_flightPathEnd\.z;\s*$', skip=0, take=1, games=['zh', 'generals'], ins=3, outs=1,
         body=body(coord('delta', 0), 'out[0] = distVictimMovedSqr;'), gen=GEN3),
    dict(name='dumbprojectile-victim-normalize-cse', file='/GameLogicObjectBehavior/DumbProjectileBehavior.cpp',
         anchor=r'^\s*distVictimMoved = d->m_flightPathAdjustDistPerFrame;\s*$', skip=0, take=1, games=['zh', 'generals'], ins=3, outs=3,
         body=body(coord('delta', 0) + ' Real distVictimMovedSqr = sqr(delta.z) + sqr(delta.y) + sqr(delta.x);', outs3('delta')),
         gen='in[0] = uni(-30.0f, 30.0f); in[1] = uni(-30.0f, 30.0f); in[2] = uni(-10.0f, 10.0f);'),
    dict(name='jet-takeoff-dist-zyx', file='/GameLogicAIUpdate/JetAIUpdate.cpp',
         anchor=r'^\s*vector\.sub\( \*jet->getPosition\(\) \);\s*$', skip=0, take=1, games=['zh'], ins=3, outs=1,
         body=body(coord('vector', 0), 'out[0] = dist;'), gen=GEN3),
    dict(name='locomotor-maintain-wings-atan-unrounded', file='/GameLogicObject/Locomotor.cpp',
         anchor=r'^\s*aimDir = -aimDir;\s*$', skip=1, take=1, games=['zh', 'generals'], ins=3, outs=1,
         body='static Bool isNearlyZero(Real a) { return WWMath::Fabs(a) < 0.001f; }\n'
              + body('Real dx = in[0], dy = in[1]; Real aimDir = in[2]; Real angleTowardMaintainPos = (isNearlyZero(dx) && isNearlyZero(dy)) ? 0.0f : WWMath::Atan2(dy, dx);',
                     'out[0] = angleTowardMaintainPos;'),
         gen='in[0] = uni(-400.0f, 400.0f); in[1] = uni(-400.0f, 400.0f); in[2] = (rnd() & 1) ? (PI - PI/8) : -(PI - PI/8);'),
    dict(name='locomotor-maintain-wings-trig-unrounded', file='/GameLogicObject/Locomotor.cpp',
         anchor=r'^\s*Coord3D desiredPos = m_maintainPos;\s*$', skip=0, take=2, games=['zh', 'generals'], ins=4, outs=2,
         body=body('Coord3D desiredPos = {in[0], in[1], 0.0f}; Real angleTowardMaintainPos = in[2]; Real turnRadius = in[3];', 'out[0] = desiredPos.x; out[1] = desiredPos.y;'),
         gen='in[0] = uni(0.0f, 3000.0f); in[1] = uni(0.0f, 3000.0f); in[2] = uni(-6.0f, 6.0f); in[3] = uni(20.0f, 300.0f);'),
    dict(name='locomotor-projectile-dist-zxy', file='/GameLogicObject/Locomotor.cpp',
         anchor=r'^\s*// Projectiles cheat in 3 dimensions\.\s*$', skip=0, take=1, games=['zh', 'generals'], ins=3, outs=1,
         body=body('Real dx = in[0], dy = in[1], dz = in[2]; Real dist;', 'out[0] = dist;'), gen=GEN3),
    dict(name='missile-fire-dir-zyx', file='/GameLogicAIUpdate/MissileAIUpdate.cpp',
         anchor=r'^\s*Vector3 dir = getObject\(\)->getTransformMatrix\(\)->Get_X_Vector\(\);\s*$', skip=0, take=3,
         games=['zh', 'generals'], ins=4, outs=3,
         body=body(vec('dir', 0) + ' Real zFactor = in[3];', outs3('dir', 'X', 'Y', 'Z')),
         gen=GEN3U + ' in[3] = (rnd() & 1) ? 0.0f : uni(0.0f, 2.0f);'),
    dict(name='neutron-blast-dist-yzx', file='/GameLogicObjectUpdate/NeutronMissileSlowDeathUpdate.cpp',
         anchor=r'^\s*// will always do at least blastInfo->minDamage amount of damage\s*$', skip=1, take=1,
         games=['zh', 'generals'], ins=3, outs=1,
         body=body(coord('forceVector', 0) + ' Real dist;', 'out[0] = dist;'), gen=GEN3),
    dict(name='partition-center3d-zyx', file='/GameLogicObject/PartitionManager.cpp',
         anchor=r'^\s*diff\.z = posB->z - posA->z;\s*$', skip=3, take=1, games=['zh', 'generals'], ins=3, outs=1,
         body=body(coord('diff', 0) + ' Real abDistSqr;', 'out[0] = abDistSqr;'), gen=GEN3),
    dict(name='partition-boundary3d-zyx', file='/GameLogicObject/PartitionManager.cpp',
         anchor=r'^\s*- \(posA->z \+ \(geomA \? geomA->getZDeltaToCenterPosition\(\) : 0\.0f\)\)\);\s*$', skip=1, take=1,
         games=['zh', 'generals'], ins=3, outs=1,
         body=body(coord('diff', 0), 'out[0] = actualDistSqr;'), gen=GEN3),
    dict(name='partition-sqrdist3d-zyx', file='/GameLogicObject/PartitionManager.cpp',
         anchor=r'^inline Real calcSqrDist_3D\(const Coord3D \*dist\)$', skip=1, take=1, games=['zh', 'generals'], ins=3, outs=1,
         body='static Real calcSqrDist_3D(const Coord3D *dist) {\n%s\n}\nstatic void F(const float *in, float *out) { ' + coord('c', 0) + ' out[0] = calcSqrDist_3D(&c); }',
         gen=GEN3),
    dict(name='physics-collide-dist-zyx', file='/GameLogicObjectUpdate/PhysicsUpdate.cpp',
         anchor=r'^\s*themRadius = other->getGeometryInfo\(\)\.getBoundingSphereRadius\(\);\s*$', skip=0, take=1,
         games=['zh', 'generals'], ins=3, outs=1,
         body=body(coord('delta', 0) + ' Real distSqr;', 'out[0] = distSqr;'), gen=GEN3),
    dict(name='physics-forward3d-zyx', file='/GameLogicObjectUpdate/PhysicsUpdate.cpp',
         anchor=r'^\s*Real vz = m_vel\.z \* dir\.Z;\s*$', skip=0, take=5, games=['zh', 'generals'], ins=3, outs=2,
         body='static bool useLegacyForwardSpeed() { return true; }\n'
              + body('Real vx = in[0], vy = in[1], vz = in[2]; Real speedOut = 0.0f;', 'speedOut = speed; }\n out[0] = dot; out[1] = speedOut;'),
         gen='in[0] = uni(-30.0f, 30.0f); in[1] = uni(-30.0f, 30.0f); in[2] = uni(-10.0f, 10.0f);'),
    dict(name='physics-velmag-zyx', file='/GameLogicObjectUpdate/PhysicsUpdate.cpp',
         anchor=r'^\s*if \(m_velMag == INVALID_VEL_MAG\)\s*$', skip=1, take=1, games=['zh', 'generals'], ins=3, outs=1,
         body=body(coord('m_vel', 0) + ' Real m_velMag;', 'out[0] = m_velMag;'),
         gen='in[0] = uni(-30.0f, 30.0f); in[1] = uni(-30.0f, 30.0f); in[2] = uni(-10.0f, 10.0f);'),
    dict(name='slowdeath-random-force-rotate', file='/GameLogicObjectBehavior/SlowDeathBehavior.cpp',
         anchor=r'^\s*mtx\.Scale\(mag\);\s*$', skip=0, take=2, games=['zh', 'generals'], ins=3, outs=9,
         same_outs=[7],  # [2][1]: zero, Rotate_Y leaves column 1
         body=body('Matrix3D mtx(1); mtx.Scale(in[2]); Real angle = in[0], pitch = in[1];',
                   'for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) out[3 * i + j] = mtx[i][j];'),
         gen='in[0] = uni(-3.1415927f, 3.1415927f); in[1] = uni(-1.5f, 1.5f); in[2] = uni(1.0f, 100.0f);'),
    dict(name='thing-bone-world-pos', file='/GameEngineThing/Thing.cpp',
         anchor=r'^\s*vector\.Z = bonePos->z;\s*$', skip=0, take=1, games=['zh', 'generals'], ins=15, outs=3,
         same_outs=[2],  # row 2 is summed in source order here
         body=body(SET_MTX + ' Vector3 vector(in[12], in[13], in[14]);', outs3('vector', 'X', 'Y', 'Z')),
         gen=GEN_MTX + 'in[12] = uni(-30.0f, 30.0f); in[13] = uni(-30.0f, 30.0f); in[14] = uni(-10.0f, 30.0f);'),
    dict(name='thing-transform-point', file='/GameEngineThing/Thing.cpp',
         anchor=r'^\s*// do the transform\s*$', skip=0, take=1, games=['zh', 'generals'], ins=15, outs=3,
         body=body(SET_MTX + ' Vector3 vectorIn(in[12], in[13], in[14]), vectorOut;', outs3('vectorOut', 'X', 'Y', 'Z')),
         gen=GEN_MTX + 'in[12] = uni(-30.0f, 30.0f); in[13] = uni(-30.0f, 30.0f); in[14] = uni(-10.0f, 30.0f);'),
    dict(name='topple-speed-zyx', file='/GameLogicObjectUpdate/ToppleUpdate.cpp',
         anchor=r'^\s*vel\.zero\(\);\s*$', skip=0, take=1, games=['zh', 'generals'], ins=3, outs=1,
         body='enum { TOPPLE_OPTIONS_NONE = 0 };\nstruct Obj { float speed; void topple(const Coord3D *, Real s, int) { speed = s; } };\nstatic Obj obj; static Obj *getObject() { return &obj; }\n'
              + body(coord('vel', 0) + ' Coord3D toppleVector = {1.0f, 0.0f, 0.0f};', 'out[0] = obj.speed;'),
         gen='in[0] = uni(-30.0f, 30.0f); in[1] = uni(-30.0f, 30.0f); in[2] = uni(-10.0f, 10.0f);'),
    dict(name='matrix3d-mul-vc6', file='/WWMath/matrix3d.h',
         anchor=r'^\s*// nope, this is actually ok\. \(srj\)\s*$', skip=8, take=27, games=['core'], ins=24, outs=12,
         body=MX + 'struct MM { Vector4 Row[3]; void mul(const Mx &A, const Mx &B) { float tmp1 = B.Row[0].X, tmp2 = B.Row[1].X, tmp3 = B.Row[2].X;\n%s\n } };\n'
              'static void F(const float *in, float *out) { Mx A, B; MM m; load(A.Row, in); load(B.Row, in + 12); m.mul(A, B); store(m.Row, out); }',
         gen=GEN_MTX24),
    dict(name='matrix3d-postmul-vc6', file='/WWMath/matrix3d.h',
         anchor=r'^\s*float tmpX, tmpY, tmpZ, tmpW;\s*$', skip=0, take=25, games=['core'], ins=24, outs=12,
         same_outs=[0],  # row 0's X is summed in source order
         body=MX + 'struct MM { Vector4 Row[3]; void postMul(const Mx &that) { float tmpX, tmpY, tmpZ, tmpW;\n%s\n this->Row[2].X = tmpX; this->Row[2].Y = tmpY; this->Row[2].Z = tmpZ; this->Row[2].W += tmpW; } };\n'
              'static void F(const float *in, float *out) { Mx that; MM m; load(m.Row, in); load(that.Row, in + 12); m.postMul(that); store(m.Row, out); }',
         gen=GEN_MTX24),
    dict(name='pathfind-cell-size-recip', file='/GameLogic/Pathfinder/PathfindConstants.h',
         anchor=r'^#if RETAIL_COMPATIBLE_CRC$', count=None, skip=0, take=3, games=['core'], ins=1, outs=1,
         body='\n%s\nstatic void F(const float *in, float *out) { out[0] = in[0] / PATHFIND_CELL_SIZE_F; }\n#undef PATHFIND_CELL_SIZE_F\n',
         gen='in[0] = uni(-5000.0f, 5000.0f);'),
]
# Batch 49: the trains (a VC6 build and a native one in the same network game
# differed in them from frame 2 on).
RAIL = dict(file='/GameLogicAIUpdate/RailroadGuideAIUpdate.cpp', games=['zh', 'generals'], skip=0, take=1)
SITES += [
    dict(RAIL, name='railroad-collide-dist-zyx', ins=3, outs=1,
         anchor=r'^\s*m_whistleSound\.setPlayingHandle\(TheAudio->addAudioEvent\( &m_whistleSound \)\);\s*$', count=None, skip=2,
         body=body(coord('dlt', 0), 'out[0] = dist;'), gen=GEN3),
    dict(RAIL, name='railroad-collide-push-zyx', ins=3, outs=3,
         anchor=r'^\s*Real overlap = \(\(usRadius \+ themRadius\) - dist\) \+ 1;',
         body=body(coord('dlt', 0), outs3('dlt')), gen=GEN3),
    dict(RAIL, name='railroad-normalize-zyx', key='railroad-normalize-zyx slam', ins=3, outs=3,
         anchor=r'^\s*delta\.sub\( \*myLoc \);\s*$', body=body(coord('delta', 0), outs3('delta')), gen=GEN3),
    dict(RAIL, name='railroad-normalize-zyx', key='railroad-normalize-zyx spin', ins=3, outs=3,
         anchor=r'^\s*myDir->crossProduct\( \*myDir, up, cross \);\s*$', skip=1, body=body(coord('delta', 0), outs3('delta')),
         gen='in[0] = uni(-1.4f, 1.4f); in[1] = uni(-1.4f, 1.4f); in[2] = uni(-0.6f, 0.6f);'),
    dict(RAIL, name='railroad-normalize-zyx', key='railroad-normalize-zyx track', ins=3, outs=3,
         anchor=r'^\s*delta\.sub\( thisPointPos \);\s*$', body=body(coord('delta', 0), outs3('delta')), gen=GEN3),
    dict(RAIL, name='railroad-collide-dot-zyx', ins=6, outs=1,
         anchor=r'^\s*delta\.sub\( \*myLoc \);\s*$', skip=1,
         body=body(coord('delta', 0) + coord('dir', 3) + ' const Coord3D *myDir = &dir;', 'out[0] = dot;'),
         gen='for (int k = 0; k < 6; ++k) in[k] = uni(-1.0f, 1.0f);'),
    dict(RAIL, name='railroad-collide-heft-recip', ins=1, outs=1,
         anchor=r'^\s*other->setPosition\(&heft\);\s*$', skip=1,
         body='static Real GameLogicRandomValueReal(Real, Real hi) { return hi; }\n' + body('struct { Real speed; } m_pullInfo = {in[0]}; Coord3D delta;', 'out[0] = delta.z;'),
         gen='in[0] = uni(0.0f, 10.0f);'),
    dict(RAIL, name='railroad-collide-spin-zyx', ins=6, outs=1,
         anchor=r'^\s*myDir->crossProduct\( \*myDir, up, cross \);\s*$', skip=2,
         body=body(coord('cross', 0) + coord('delta', 3), 'out[0] = deviationCOG;'), gen='for (int k = 0; k < 6; ++k) in[k] = uni(-1.0f, 1.0f);'),
    dict(RAIL, name='railroad-collide-spin-rate', ins=2, outs=1,
         anchor=r'^\s*if \(dot > 0\)\s*$',
         body='struct Phys { float rate; void setYawRate(float r) { rate = r; } };\n' + body('Phys p; Phys *theirPhys = &p; Real deviationCOG = in[0]; struct { Real speed; } m_pullInfo = {in[1]};', 'out[0] = p.rate;'),
         gen='in[0] = uni(-1.0f, 1.0f); in[1] = uni(0.0f, 10.0f);'),
    dict(RAIL, name='railroad-anchor-dist-zyx', ins=3, outs=1, wrongs=slice(2, 4),  # (the first call only decides)
         anchor=r'^\s*delta\.z = myPos->z - anyWaypoint->getLocation\(\)->z;\s*$', take=3,
         body=body(coord('delta', 0) + ' Real closestDistance = 99999.9f;', '} out[0] = closestDistance;'), gen=GEN3),
    dict(RAIL, name='railroad-track-dist-zyx', ins=3, outs=1,
         anchor=r'^\s*fromToDelta\.z = fromPos\.z - toPos\.z;\s*$',
         body=body(coord('fromToDelta', 0) + ' Real distFromTo;', 'out[0] = distFromTo;'), gen=GEN3),
    dict(RAIL, name='railroad-turn-unrounded', ins=3, outs=1,
         anchor=r'^\s*Real desiredAngle = WWMath::Atan2\(dy, dx\);\s*$', skip=2,
         body='static Real normalizeAngle(Real a) { return a; }\nstatic Real stdAngleDiff(Real a, Real b) { return normalizeAngle(a - b); }\n'
              'struct Rot : Matrix3D { float Get_Z_Rotation() const { return WWMath::Atan2((*this)[1][0], (*this)[0][0]); } };\n'  # as matrix3d.cpp's
              'struct Car { Rot m; const Rot *getTransformMatrix() const { return &m; } };\n'
              + body('Car car; car.m.Make_Identity(); car.m[0][0] = in[0]; car.m[1][0] = in[1]; const Car *obj = &car; Real desiredAngle = in[2];', 'out[0] = relAngle;'),
         gen='const float a = uni(-3.1415927f, 3.1415927f); in[0] = (float)cos(a); in[1] = (float)sin(a); in[2] = a + uni(-0.05f, 0.05f);'),
    dict(RAIL, name='railroad-turn-zeros', ins=3, outs=12,
         same_outs=[0, 1, 3, 4, 5, 7, 8, 9, 10, 11],
         anchor=r'^\s*tmp\.Translate\(trackPosDelta\.x, trackPosDelta\.y, 0\);\s*$',
         body=body('Matrix3D tmp(1); tmp.Translate(in[0], in[1], 0); Real relAngle = in[2];', 'for (int i = 0; i < 12; ++i) out[i] = tmp[i / 4][i %% 4];'),
         gen='in[0] = uni(0.0f, 3000.0f); in[1] = uni(0.0f, 3000.0f); in[2] = uni(-3.1415927f, 3.1415927f);'),
]
# And what the recordings of such games showed next: seconds to frames for a
# script's timer, buildings that collapse or topple, and the distance to a
# vehicle's one crush point left.
BLDG = ('struct Geo { float r; Real getMinorRadius() const { return r; } Real getMajorRadius() const { return r; } };\n'
        'struct Bldg { Coord3D p; Geo g; const Coord3D *getPosition() const { return &p; } const Geo &getGeometryInfo() const { return g; } };\n')
TOPPLE = dict(file='/GameLogicObjectUpdate/StructureToppleUpdate.cpp', games=['zh', 'generals'])
# GameCommon.h's
FRAMES = ('const Real LOGICFRAMES_PER_MSEC_REAL = 30.0f / 1000.0f;\n'
          'static Real ConvertDurationFromMsecsToFrames(Real msec) { return msec * LOGICFRAMES_PER_MSEC_REAL; }\n')
ANGLE = 'uni(-3.1415927f, 3.1415927f)'
SITES += [
    dict(name='scriptengine-timer-frames', key='scriptengine-timer-frames set', file='/GameLogicScriptEngine/ScriptEngine.cpp', games=['zh', 'generals'],
         anchor=r'^void ScriptEngine::setTimer\(', skip=13, take=1, ins=1, outs=1,
         body=FRAMES + body('struct { Int value; } m_counters[1] = {{0}}; const Int counterNdx = 0; Real value = in[0];', 'out[0] = (float)m_counters[0].value;'),
         gen='in[0] = (float)(1 + rnd() % 400) * 0.5f;'),
    dict(name='scriptengine-timer-frames', key='scriptengine-timer-frames adjust', file='/GameLogicScriptEngine/ScriptEngine.cpp', games=['zh', 'generals'],
         anchor=r'^void ScriptEngine::adjustTimer\(', skip=11, take=1, ins=1, outs=1,
         body=FRAMES + body('struct { Int value; } m_counters[1] = {{7}}; const Int counterNdx = 0; Real value = in[0];', 'out[0] = (float)m_counters[0].value;'),
         gen='in[0] = (float)((int)(rnd() % 800) - 400) * 0.5f;'),
    dict(name='structurecollapse-fall-rate', file='/GameLogicObjectUpdate/StructureCollapseUpdate.cpp', games=['zh', 'generals'],
         anchor=r'^\s*m_currentHeight -= m_collapseVelocity;\s*$', skip=0, take=1, ins=3, outs=1,
         body=body('struct { Real m_gravity; } gd = {in[0]}, *TheGlobalData = &gd; struct { Real m_collapseDamping; } md = {in[1]}, *d = &md; Real m_collapseVelocity = in[2];', 'out[0] = m_collapseVelocity;'),
         gen='in[0] = uni(-0.1f, -0.01f); in[1] = uni(0.0f, 1.0f); in[2] = uni(0.0f, 5.0f);'),
    dict(TOPPLE, name='structuretopple-acceleration', ins=2, outs=1,
         anchor=r'^\s*//\s*DEBUG_LOG\(\("toppleAcceleration = %f", toppleAcceleration\)\);\s*$', skip=-2, take=1,
         body=body('const Real TOPPLE_ACCELERATION_FACTOR = 0.02f; Real m_accumulatedAngle = in[0], m_structuralIntegrity = in[1];', 'out[0] = toppleAcceleration;'),
         gen='in[0] = uni(0.0f, 1.5707964f); in[1] = uni(0.0f, 1.0f);'),
    dict(TOPPLE, name='structuretopple-rotate', ins=15, outs=12, same_outs=[3, 7, 11],  # (the place stays)
         anchor=r'^\s*// The building is now flat on the ground and done with all the crushing', skip=-6, take=2,
         body=body('Matrix3D xfrm(in[0], in[1], in[2], in[3], in[4], in[5], in[6], in[7], in[8], in[9], in[10], in[11]); Real m_toppleVelocity = in[12]; struct { Real x, y; } m_toppleDirection = {in[13], in[14]};',
                   'for (int i = 0; i < 12; ++i) out[i] = xfrm[i / 4][i %% 4];'),
         gen=GEN_MTX + 'in[12] = uni(0.0f, 0.2f); const float t = ' + ANGLE + '; in[13] = (float)cos(t); in[14] = (float)sin(t);'),
    dict(TOPPLE, name='structuretopple-burst-trig', ins=4, outs=2,
         anchor=r'^\s*Real explosionRadius = averageRadius \* 0\.90;\s*$', skip=1, take=2,
         body=BLDG + body('const Bldg b = {{in[0], in[1], 0.0f}, {0.0f}}, *building = &b; Real explosionRadius = in[2], toppleAngle = in[3]; Coord3D m_delayBurstLocation;', 'out[0] = m_delayBurstLocation.x; out[1] = m_delayBurstLocation.y;'),
         gen='in[0] = uni(0.0f, 60.0f); in[1] = uni(0.0f, 60.0f); in[2] = uni(5.0f, 100.0f); in[3] = ' + ANGLE + ';'),
    dict(TOPPLE, name='structuretopple-component-trig', ins=2, outs=2,
         anchor=r'^\s*Real angle = orientationAngle - toppleAngle;\s*$', skip=0, take=2,
         body=BLDG + body('const Bldg b = {{0.0f, 0.0f, 0.0f}, {in[0]}}, *building = &b; Real angle = in[1];', 'out[0] = minorComponent; out[1] = majorComponent;'),
         gen='in[0] = uni(5.0f, 100.0f); in[1] = ' + ANGLE + ';'),
    dict(TOPPLE, name='structuretopple-max-distance', ins=2, outs=1,
         anchor=r'^\s*// The furthest away from the base of the building to explode on\.\s*$', skip=0, take=1,
         body=body('Real m_buildingHeight = in[0], theta = in[1];', 'out[0] = maxDistance;'),
         gen='in[0] = uni(10.0f, 200.0f); in[1] = uni(0.0f, 0.5235988f);'),
    dict(TOPPLE, name='structuretopple-crush-trig', ins=2, outs=2,
         anchor=r'^\s*for \(; j < maxDistance; j \+= WEAPON_SPACING_PERPENDICULAR\) \{\s*$', skip=0, take=2,
         body=body('Real j = in[0], toppleAngle = in[1], jcos, jsin;', 'out[0] = jcos; out[1] = jsin;'),
         gen='in[0] = uni(1.0f, 200.0f); in[1] = ' + ANGLE + ';'),
    dict(TOPPLE, name='structuretopple-crush-last-trig', ins=2, outs=2,
         anchor=r'^\s*m_lastCrushedLocation = j;\s*$', skip=-5, take=2,
         body=body('Real maxDistance = in[0], toppleAngle = in[1], jcos, jsin;', 'out[0] = jcos; out[1] = jsin;'),
         gen='in[0] = uni(1.0f, 200.0f); in[1] = ' + ANGLE + ';'),
    dict(TOPPLE, name='structuretopple-line-trig', ins=6, outs=2,
         anchor=r'^\s*for \(Real i = -facingWidth; i < facingWidth; i \+= WEAPON_SPACING_PARALLEL\)\s*$', skip=1, take=2,
         body=BLDG + body('const Bldg b = {{in[0], in[1], 0.0f}, {0.0f}}, *building = &b; Real jcos = in[2], jsin = in[3], i = in[4], toppleAngle = in[5]; Coord3D target;', 'out[0] = target.x; out[1] = target.y;'),
         gen='in[0] = uni(0.0f, 3000.0f); in[1] = uni(0.0f, 3000.0f); in[2] = uni(-200.0f, 200.0f); in[3] = uni(-200.0f, 200.0f); in[4] = uni(-80.0f, 80.0f); in[5] = ' + ANGLE + ';'),
    dict(TOPPLE, name='structuretopple-line-end-trig', ins=6, outs=2,
         anchor=r'^\s*// Make sure there are weapons fired and FX done on the edge of the building\.\s*$', skip=0, take=2,
         body=BLDG + body('const Bldg b = {{in[0], in[1], 0.0f}, {0.0f}}, *building = &b; Real jcos = in[2], jsin = in[3], facingWidth = in[4], toppleAngle = in[5]; Coord3D target;', 'out[0] = target.x; out[1] = target.y;'),
         gen='in[0] = uni(0.0f, 3000.0f); in[1] = uni(0.0f, 3000.0f); in[2] = uni(-200.0f, 200.0f); in[3] = uni(-200.0f, 200.0f); in[4] = uni(5.0f, 80.0f); in[5] = ' + ANGLE + ';'),
    dict(name='physics-crush-too-far', file='/GameLogicObjectUpdate/PhysicsUpdate.cpp', games=['zh', 'generals'], ins=1, outs=1,
         anchor=r'^\s*// And just because there is only one crush point left doesn\'t\s*$', skip=-2, take=1,
         body=body('Real crushPointOffsetDistance = in[0];', 'out[0] = distanceTooFarSquared;'), gen='in[0] = uni(1.0f, 40.0f);'),
]
# Places on a circle: the product made from the unrounded sine or cosine
# (VC6Expr.h's UnroundedTrig); and a rectangle's corners and bounds.
P2 = 'struct P2 { Real x, y; };\n'
GEN_AT = 'in[0] = uni(0.0f, 3000.0f); in[1] = uni(0.0f, 3000.0f); in[2] = uni(1.0f, 200.0f); in[3] = ' + ANGLE + ';'


def circle(name, file, anchor, skip, pre, post, games=('zh', 'generals'), **more):
    return dict(dict(name=name, file=file, games=list(games), anchor=anchor, skip=skip, take=2, ins=4, outs=2, body=P2 + body(pre, post), gen=GEN_AT), **more)


GEOM = ('struct Geom { float r, q; int getGeomType() const { return 0; } Real getMajorRadius() const { return r; } Real getMinorRadius() const { return q; } };\n'
        'struct Info { Coord3D position; Geom geom; float angle; };\n')
GEN_RECT = 'in[0] = uni(0.0f, 60.0f); in[1] = uni(0.0f, 60.0f); in[2] = uni(1.0f, 60.0f); in[3] = uni(1.0f, 60.0f); in[4] = ' + ANGLE + ';'
SITES += [
    circle('partition-findposition-trig', '/GameLogicObject/PartitionManager.cpp', r"^\s*// compute the spot on the terrain we've picked\s*$", 1,
           'P2 c = {in[0], in[1]}, *center = &c, pos; Real dist = in[2], angle = in[3];', 'out[0] = pos.x; out[1] = pos.y;', gen=GEN_AT.replace('3000', '60')),
    circle('contain-scatter-trig', '/GameLogicContain/OpenContain.cpp', r'^\s*pos\.z = TheTerrainLogic->getLayerHeight\( pos\.x, pos\.y, theContainer->getLayer\(\) \);\s*$', -3,
           'P2 c = {in[0], in[1]}, *containerPos = &c, pos; Real dist = in[2], angle = in[3];', 'out[0] = pos.x; out[1] = pos.y;', key='contain-scatter-trig open', gen=GEN_AT.replace('3000', '60')),
    circle('contain-scatter-trig', '/GameLogicContain/TunnelContain.cpp', r'^\s*const Coord3D \*containerPos = theContainer->getPosition\(\);\s*$', 3,
           'P2 c = {in[0], in[1]}, *containerPos = &c, pos; Real dist = in[2], angle = in[3];', 'out[0] = pos.x; out[1] = pos.y;', key='contain-scatter-trig tunnel', gen=GEN_AT.replace('3000', '60')),
    circle('garrison-exit-trig', '/GameLogicContain/GarrisonContain.cpp', r'^\s*// try front & back\.\s*$', 1,
           'P2 startPosition = {in[0], in[1]}; Real offset = in[2], exitAngle = in[3];', 'out[0] = startPosition.x; out[1] = startPosition.y;', gen=GEN_AT.replace('3000', '60')),
    circle('garrison-exit-other-side-trig', '/GameLogicContain/GarrisonContain.cpp', r'^\s*// try front & back\.\s*$', 4,
           'P2 startPosition = {in[0], in[1]}; Real offset = in[2], exitAngle = in[3];', 'out[0] = startPosition.x; out[1] = startPosition.y;', gen=GEN_AT.replace('3000', '60')),
    circle('aistates-rappel-trig', '/GameLogicAI/AIStates.cpp', r'^\s*Real angle = GameLogicRandomValueReal\( PI, 2\*PI \);//Downish\.\s*$', 1,
           'P2 startPosition = {in[0], in[1]}; Real offset = in[2], angle = in[3];', 'out[0] = startPosition.x; out[1] = startPosition.y;', gen=GEN_AT.replace('3000', '60')),
    circle('aigroup-helicopter-trig', '/GameLogicAI/AIGroup.cpp', r'^\s*Coord3D tempCtr = posOut;\s*$', 0,
           'P2 tempCtr = {in[0], in[1]}, posOut; Real radius = in[2], angle = in[3];', 'out[0] = posOut.x; out[1] = posOut.y;', gen=GEN_AT.replace('3000', '60')),
    circle('minefield-circle-trig', '/GameLogicObjectBehavior/GenerateMinefieldBehavior.cpp', r'^\s*for \(Real angle = 0; angle < angleLim; angle \+= angleInc\)\s*$', 2,
           'P2 pos = {in[0], in[1]}, pt; Real radius = in[2], angle = in[3];', 'out[0] = pt.x; out[1] = pt.y;', gen=GEN_AT.replace('3000', '60')),
] + [
    circle(name, '/GameLogicObjectBehavior/' + leaf, r'^\s*if \(parkingOffset != 0\.0f\)\s*$', 1,
           'struct { P2 parkingSpace; } i = {{in[0], in[1]}}, *info = &i; struct { Real m_orientation; } o = {in[3]}, *ppi = &o; Real parkingOffset = in[2];',
           'out[0] = i.parkingSpace.x; out[1] = i.parkingSpace.y;', games=games, gen=GEN_AT.replace('3000', '60'))
    for name, leaf, games in (('parking-offset-trig', 'ParkingPlaceBehavior.cpp', ('zh', 'generals')), ('flightdeck-offset-trig', 'FlightDeckBehavior.cpp', ('zh',)))
] + [
    circle('locomotor-wheels-offset-trig', '/GameLogicObject/Locomotor.cpp', r'^\s*targetAngle \+= turnAmount;\s*$', 2,
           'P2 offset; Real distance = in[2], targetAngle = in[3];', 'out[0] = offset.x; out[1] = offset.y;'),
    circle('ocl-payload-error-trig', '/GameLogicObject/ObjectCreationList.cpp', r'^\s*Real randomAngle = GameLogicRandomValueReal\(0, PI\*2 \);\s*$', 0,
           'P2 targetPos = {in[0], in[1]}; Real randomRadius = in[2], randomAngle = in[3];', 'out[0] = targetPos.x; out[1] = targetPos.y;', gen=GEN_AT.replace('3000', '60')),
    circle('ocl-payload-start-trig', '/GameLogicObject/ObjectCreationList.cpp', r'^\s*const Real SLOP = 1\.5f;\s*$', 0,
           'P2 startPos = {in[0], in[1]}; struct { Real m_distToTarget; } m_data = {in[2]}; const Real SLOP = 1.5f; Real orient = in[3];', 'out[0] = startPos.x; out[1] = startPos.y;', gen=GEN_AT.replace('3000', '60')),
    circle('weapon-scatter-cos', '/GameLogicObject/Weapon.cpp', r'^\s*firingOffset\.zero\(\);\s*$', 0,
           'P2 firingOffset; Real scatterRadius = in[2], scatterAngleRadian = in[3];', 'out[0] = firingOffset.x; out[1] = firingOffset.y;'),
    circle('helicopterdeath-force-trig', '/GameLogicObjectUpdate/HelicopterSlowDeathUpdate.cpp', r'^\s*// is \*NOT\* the angle the object is facing\s*$', 2,
           'P2 force; Real m_forwardSpeed = in[2], m_forwardAngle = in[3];', 'out[0] = force.x; out[1] = force.y;'),
    circle('mobmember-catchup-trig', '/GameLogicObjectUpdate/MobMemberSlavedUpdate.cpp', r'^\s*nuPos\.set\(\*pos\);\s*$', 0,
           'P2 nuPos = {in[0], in[1]}; Real randomRadius = in[2], randomDirection = in[3];', 'out[0] = nuPos.x; out[1] = nuPos.y;', gen=GEN_AT.replace('3000', '60')),
    circle('slaved-guard-offset-cos', '/GameLogicObjectUpdate/SlavedUpdate.cpp', r'^\s*m_guardPointOffset\.set\( \*master->getPosition\(\) \);\s*$', 0,
           'P2 m_guardPointOffset = {in[0], in[1]}; struct { Int m_repairRange; } md = {(Int)in[2]}, *data = &md; Real randomDirection = in[3];',
           'out[0] = m_guardPointOffset.x; out[1] = m_guardPointOffset.y;', gen=GEN_AT.replace('3000', '60')),
    dict(name='jet-taxi-lines-trig', file='/GameLogicAIUpdate/JetAIUpdate.cpp', games=['zh', 'generals'], ins=6, outs=4,
         anchor=r'^static Bool intersectInfiniteLine2D\s*$', skip=6, take=4,
         body=body('Real ax = in[0], ay = in[1], ao = in[2], cx = in[3], cy = in[4], co = in[5];', 'out[0] = bx; out[1] = by; out[2] = dx; out[3] = dy;'),
         gen='for (int k = 0; k < 6; ++k) in[k] = (k % 3 == 2) ? uni(-3.1415927f, 3.1415927f) : uni(0.0f, 2.0f);'),
    dict(name='partition-rect-points-trig', file='/GameLogicObject/PartitionManager.cpp', games=['zh', 'generals'], ins=5, outs=2,
         anchor=r'^\s*Real minor = \(a->geom\.getGeomType\(\) == GEOMETRY_SPHERE\) \? a->geom\.getMajorRadius\(\) : a->geom\.getMinorRadius\(\);\s*$', skip=0, take=13,
         body=P2 + GEOM + body('Info info = {{in[2], in[3], 0.0f}, {1.0f, 1.0f}, in[4]}, *a = &info; P2 at[4] = {{in[0], in[1]}, {in[0], in[1]}, {in[0], in[1]}, {in[0], in[1]}}, *pts = at;',
                               'out[0] = ptx_new; out[1] = pty_new; }'),
         gen=GEN_RECT),
    dict(name='partition-rect-corners-trig', file='/GameLogicObject/PartitionManager.cpp', games=['zh', 'generals'], ins=5, outs=8,
         anchor=r'^\s*Real c = \(Real\)Cos\(a->angle\);\s*$', skip=-1, take=23,
         body=P2 + GEOM + body('Info info = {{in[0], in[1], 0.0f}, {in[2], in[3]}, in[4]}, *a = &info; P2 pts[4];', 'for (int i = 0; i < 4; ++i) { out[2 * i] = pts[i].x; out[2 * i + 1] = pts[i].y; }'),
         gen=GEN_RECT),
    dict(name='geometry-2dbounds-trig', file='/GameEngineSystem/Geometry.cpp', games=['zh', 'generals'], ins=5, outs=4,
         anchor=r'^\s*bounds\.hi\.y = geomCenter\.y \+ m_majorRadius;\s*$', skip=5, take=34,
         body=P2 + body('P2 geomCenter = {in[0], in[1]}; struct { P2 lo, hi; } bounds; Real m_majorRadius = in[2], m_minorRadius = in[3], angle = in[4];',
                        'out[0] = bounds.lo.x; out[1] = bounds.lo.y; out[2] = bounds.hi.x; out[3] = bounds.hi.y;'),
         gen=GEN_RECT),
]
# Not a shadow either: Locomotor::rotateObjAroundLocoPivot's matrices. VC6
# inlines its Matrix3D::mul with rows 0 and 1 summed ((z + y) + x), not as the
# one compiled mul that the shadow follows, and takes row 2 as it is. Its tmp
# is a rotation about z, though, so one of the three products is times zero and
# any order gives the same bits; the unpatched text must give the pins.
SITES += [
    dict(name='locomotor-rotate-pivot', file='/GameLogicObject/Locomotor.cpp', same=True,
         anchor=r'there\'s probably a more efficient & more direct way to do this', skip=0, take=7, games=['zh', 'generals'], ins=15, outs=12,
         body='struct PivotObj { Matrix3D m; const Matrix3D *getTransformMatrix() const { return &m; } };\n'
              + body('PivotObj o = {Matrix3D(in[0], in[1], in[2], in[3], in[4], in[5], in[6], in[7], in[8], in[9], in[10], in[11])}; const PivotObj *obj = &o; '
                     'Coord3D turnPos = {in[12], in[13], 0.0f}; Real amount = in[14];',
                     'for (int i = 0; i < 12; ++i) out[i] = mtx[i / 4][i %% 4];'),
         gen=GEN_MTX + 'in[12] = in[3] + uni(-40.0f, 40.0f); in[13] = in[7] + uni(-40.0f, 40.0f); in[14] = uni(-0.5f, 0.5f);'),
]
# The same matrices with products below 2^-126, where the x87's 24 bits are more than a
# float's (Lib/VC6Expr.h, round24; batch 49b): a vehicle's tilt that decays. One factor is
# tiny, so that every product of it is; (the sums' orders are the sites' above).
TINY = 'ldexpf(uni(-1.0f, 1.0f), -120 - (int)(rnd() >> 9) % 12)'
for n in ('matrix3d-mul-vc6', 'matrix3d-postmul-vc6'):
    SITES.append(dict(next(s for s in SITES if s['name'] == n), key=n + ' tiny', wrongs=slice(0, 0), same_outs=[3, 7, 11],  # (the place is no tiny value)
                      gen='for (int k = 0; k < 24; ++k) in[k] = k == 3 || k == 7 || k == 11 ? uni(-3000.0f, 3000.0f) : k >= 12 ? uni(-1.0f, 1.0f) : ' + TINY + ';'))
PHYSICS = dict(name='physics-rotate-unrounded', file='/GameLogicObjectUpdate/PhysicsUpdate.cpp', games=['zh', 'generals'], ins=15, outs=12, same_outs=[3, 7, 11],
               anchor=r"^\s*// since we want to add our mods to the existing matrix\.\s*$", skip=0, take=3,
               body=body('Matrix3D mtx(in[0], in[1], in[2], in[3], in[4], in[5], in[6], in[7], in[8], in[9], in[10], in[11]); Real rollRateToUse = in[12], pitchRateToUse = in[13], yawRateToUse = in[14];',
                         'for (int i = 0; i < 12; ++i) out[i] = mtx[i / 4][i %% 4];'),
               gen=GEN_MTX + 'in[12] = uni(-0.3f, 0.3f); in[13] = uni(-0.3f, 0.3f); in[14] = uni(-0.3f, 0.3f);')
SITES += [PHYSICS, dict(PHYSICS, key='physics-rotate-unrounded tiny', same_outs=[3, 7, 10, 11],
                        gen='const float a = uni(-3.1415927f, 3.1415927f); for (int k = 0; k < 12; ++k) in[k] = ' + TINY + '; in[0] = (float)cos(a); in[1] = (float)-sin(a); in[4] = (float)sin(a); in[5] = (float)cos(a); in[10] = 1.0f; '
                            'in[12] = ' + TINY + '; in[13] = ' + TINY + '; in[14] = uni(-0.3f, 0.3f);'),
          # (two tiny factors: the x87 keeps a product of 2^-250, whose sign is that of the zero stored)
          dict(PHYSICS, key='physics-rotate-unrounded tiniest', same_outs=[0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11],
               gen='const float a = uni(-3.1415927f, 3.1415927f); for (int k = 0; k < 12; ++k) in[k] = 0.0f; in[0] = (float)cos(a); in[1] = (float)-sin(a); in[4] = (float)sin(a); in[5] = (float)cos(a); in[10] = 1.0f; '
                   'in[12] = ' + TINY + '; in[13] = 0.0f; in[14] = ' + TINY + ';')]
SITES += [
    dict(name='physics-ypr-damping-round', file='/GameLogicObjectUpdate/PhysicsUpdate.cpp', games=['zh', 'generals'], ins=4, outs=3,
         anchor=r'^void PhysicsBehavior::applyYPRDamping\(Real factor\)\s*$', skip=1, take=3,
         body=body('Real m_pitchRate = in[0], m_rollRate = in[1], m_yawRate = in[2], factor = in[3];', 'out[0] = m_pitchRate; out[1] = m_rollRate; out[2] = m_yawRate;'),
         gen='for (int k = 0; k < 3; ++k) in[k] = ' + TINY + '; in[3] = uni(0.5f, 1.0f);'),
]

# Batch 49b: what was left of the logic (the reviews of batches 49 and 50b, and a
# sweep of every length() and normalize() against the objects). Each is found by
# the whole line before it (LINE), not by a pattern.
def near(name, file, line, skip, take, ins, outs, pre, post, gen, games=('zh', 'generals'), key=None, types='', **more):
    return dict(name=name, key=key or name, file=file, anchor=r'^\s*' + re.escape(line) + r'\s*$', skip=skip, take=take, games=list(games),
                ins=ins, outs=outs, body=('\n' if types.startswith('#') else '') + types + body(pre, post), gen=gen, **more)


def dist(name, file, line, skip, var, result, take=1, games=('zh', 'generals'), key=None, gen=GEN3, pre='', **more):
    """One length() of VAR into RESULT."""
    return near(name, file, line, skip, take, 3, 1, coord(var, 0) + ' ' + pre, 'out[0] = %s;' % result, gen, games, key, **more)


def unit(name, file, line, skip, var, games=('zh', 'generals'), key=None, gen=GEN3):
    """One normalize() of VAR."""
    return near(name, file, line, skip, 1, 3, 3, coord(var, 0), outs3(var), gen, games, key)


# A comparison with a limit: the limit is the length, summed in one of the
# orders, so the comparison's result depends on the order.
GEN_LIMIT = GEN3 + (' const float a = in[0] * in[0], b = in[1] * in[1], c = in[2] * in[2]; const int o = (int)(rnd() >> 8) % 3; '
                    'const float q = o == 0 ? (a + b) + c : o == 1 ? (a + c) + b : (c + b) + a; ')


def limit(name, file, line, skip, var, scale, pre, games=('zh', 'generals'), take=1, key=None, post='', outs=1, gen=''):
    """if (VAR.length() > LIMIT) {: in[3] is the limit as the text has it."""
    return near(name, file, line, skip, take, 4, outs, coord(var, 0) + ' float r = 0.0f; ' + pre, (post or 'r = 1.0f; }') + ' out[0] = r;',
                GEN_LIMIT + (gen or 'in[3] = sqrtf(q) * %s;' % scale), games, key)


OU, AU, OB = '/GameLogicObjectUpdate/', '/GameLogicAIUpdate/', '/GameLogicObjectBehavior/'
DU, PX, MAP = '/GameLogicDockUpdate/', '/GameLogicProductionExit/', '/GameEngineLogicMap/TerrainLogic.cpp'
PFC, LOCO, WEAPON = '/GameEngineLogicAI/AIPathfind.cpp', '/GameLogicObject/Locomotor.cpp', '/GameLogicObject/Weapon.cpp'
ZH = ('zh',)
ANGLES = 'static Real normalizeAngle(Real a) { while (a > PI) a -= 2*PI; while (a < -PI) a += 2*PI; return a; } static Real stdAngleDiff(Real a, Real b) { return normalizeAngle(a - b); }\n'
PTS = 'struct Pt { Coord3D p; const Coord3D *getPosition() const { return &p; } };\n'
TWO = 'Coord3D a = {in[0], in[1], in[2]}, b = {in[3], in[4], in[5]}; auto f = [&]() -> Real {'
GEN_TWO = 'for (int k = 0; k < 6; ++k) in[k] = (k % 3 == 2) ? uni(0.0f, 100.0f) : uni(0.0f, 1500.0f);'
CEIL = '#define REAL_TO_INT_CEIL(x) ((x) * 1.0f)\n#define PATHFIND_CELL_SIZE_F (rts_vc6_expr::VC6ConstDivisor{10.0f, 1.0f / 10.0f})\n'
GEN_DIRS = 'for (int k = 0; k < 6; k += 3) { Vector3 d(uni(-1.0f, 1.0f), uni(-1.0f, 1.0f), uni(-1.0f, 1.0f)); d.Normalize(); in[k] = d.X; in[k + 1] = d.Y; in[k + 2] = d.Z; } '


def rows(name, file, line, skip, var='loc', games=('zh', 'generals'), key=None, pre='const Matrix3D *transform = &m_transform;', same=(2,)):
    """One Transform_Vector of VAR (its third row is in the text's order everywhere)."""
    return near(name, file, line, skip, 1, 15, 3, SET_MTX + ' ' + pre + ' Vector3 %s(in[12], in[13], in[14]);' % var,
                outs3(var, 'X', 'Y', 'Z'), GEN_MTX + 'in[12] = uni(-60.0f, 60.0f); in[13] = uni(-60.0f, 60.0f); in[14] = uni(-40.0f, 40.0f);', games, key, same_outs=list(same))


SITES += [
    near('neutron-truedir-zyx', OU + 'NeutronMissileUpdate.cpp', 'Vector3 trueDir = mx.Get_X_Vector();', 0, 1, 3, 3,
         vec('trueDir', 0), outs3('trueDir', 'X', 'Y', 'Z'), GEN3U),
    near('neutron-launch-rotate', OU + 'NeutronMissileUpdate.cpp', 'worldPos.z = tmp.Z;', 7, 1, 12, 12, SET_MTX + ' Matrix3D &worldTransform = m_transform;',
         'for (int i = 0; i < 12; ++i) out[i] = m_transform[i / 4][i %% 4];', GEN_MTX + 'for (int k = 0; k < 3; ++k) in[4 * k + 1 + (rnd() >> 9 & 1)] *= 1e-7f;', same_outs=[0, 3, 4, 7, 8, 11]),
    near('neutron-turn-dot', OU + 'NeutronMissileUpdate.cpp', 'otherDir.Normalize();', 2, 1, 6, 1, vec('objDir', 0) + vec('otherDir', 3), 'out[0] = c;', GEN_DIRS),
    near('neutron-turn-axis', OU + 'NeutronMissileUpdate.cpp', 'Vector3::Normalized_Cross_Product(objDir, otherDir, &objCrossOther);', 2, 1, 4, 9,
         vec('objCrossOther', 0) + ' Real angle = in[3];', 'for (int i = 0; i < 9; ++i) out[i] = rotMtx[i / 3][i %% 3];',
         'Vector3 d(uni(-1.0f, 1.0f), uni(-1.0f, 1.0f), uni(-1.0f, 1.0f)); d.Normalize(); in[0] = d.X; in[1] = d.Y; in[2] = d.Z; in[3] = uni(0.0f, 1.0f);'),
    dist('neutron-intermediate-speed', OU + 'NeutronMissileUpdate.cpp', 'getObject()->setPosition(&m_intermedPos);', 0, 'm_vel', 'vel'),
    near('neutron-noturn-dist-zyx', OU + 'NeutronMissileUpdate.cpp', 'Coord3D newPos = *getObject()->getPosition();', 0, 1, 6, 1,
         coord('newPos', 0) + coord('oldPos', 3), 'out[0] = distThisTurn;', GEN_TWO),
] + [
    near('locomotor-%s-rel-angle' % which, LOCO, line, skip, 1, 5, 1,
         coord('goalPos', 0) + ' Pt pt = {{in[3], in[4], 0.0f}}, *obj = &pt; Real angle = in[2]; Real desiredAngle = WWMath::Atan2(goalPos.y - obj->getPosition()->y, goalPos.x - obj->getPosition()->x); (void)desiredAngle;',
         'out[0] = relAngle;', 'for (int k = 0; k < 5; ++k) in[k] = uni(0.0f, 2000.0f); in[2] = uni(-3.1415927f, 3.1415927f);', types=ANGLES + PTS)
    for which, line, skip in (('wheels', 'Real turnSpeed = getMinTurnSpeed();', 4), ('climb', 'setFlag(MOVING_BACKWARDS, moveBackwards);', 8))
] + [
    # (A Real that is given nothing is what the stack had: here a value that shows.)
    near('locomotor-treads-rel-angle', LOCO, 'PhysicsTurningType rotating = rotateTowardsPosition(obj, goalPos, &relAngle);', -2, 1, 1, 1, '', 'out[0] = relAngle.f;', 'in[0] = 1.0f;',
         types='struct Left { float f; Left() : f(0.06f) {} Left(float v) : f(v) {} };\n#define Real Left\n', tail='#undef Real\n'),
    near('locomotor-wheels-turn-amount', LOCO, 'Real turnFactor = ((goalSpeed+actualSpeed)/2.0f)/turnSpeed;', 2, 1, 2, 1,
         'const Real PROJECT_FRAMES = 15; Real turnFactor = in[0], maxTurnRate = in[1];', 'out[0] = turnAmount;', 'in[0] = uni(0.0f, 1.0f); in[1] = uni(0.0f, 0.3f);'),
    near('locomotor-thrust-near-zyx', LOCO, 'Vector3 vecToGoal = goalPos - objPos;', 0, 1, 3, 1, vec('vecToGoal', 0) + ' float r = 0.0f;', 'r = 1.0f; out[0] = r;',
         'const float n = sqrtf(0.001f); Vector3 d(uni(-1.0f, 1.0f), uni(-1.0f, 1.0f), uni(-1.0f, 1.0f)); d.Normalize(); in[0] = d.X * n; in[1] = d.Y * n; in[2] = d.Z * n;',
         types='static bool isNearlyZero(Real a) { return fabsf(a) < 0.001f; }\n'),
] + [
    near('pathfind-footprint-steps', PFC, line, 5, 7, 3, 6, 'const Real STEP_SIZE = PATHFIND_CELL_SIZE_F * 0.5f; Real angle = in[0], halfsizeX = in[1], halfsizeY = in[2], c = Cos(angle), s = Sin(angle);',
         'out[0] = ydx; out[1] = ydy; out[2] = xdx; out[3] = xdy; out[4] = numStepsX; out[5] = numStepsY;',
         'in[0] = uni(-3.1415927f, 3.1415927f); in[1] = uni(1.0f, 120.0f); in[2] = uni(1.0f, 120.0f);', ('core',), key='pathfind-footprint-steps ' + which,
         types=CEIL + '#define Int float\n', tail='#undef Int\n#undef REAL_TO_INT_CEIL\n#undef PATHFIND_CELL_SIZE_F\n', same_outs=[1, 2])
    for which, line in (('fence', 'Real fenceOffset = obj->getTemplate()->getFenceXOffset();'), ('building', 'Real halfsizeY = obj->getGeometryInfo().getMinorRadius();'))
] + [
    near('pathfindlayer-wall-x', '/GameEngineLogicPathfinder/PathfindLayer.cpp', 'Real pty = pt->y - obj->getPosition()->y;', 2, 2, 3, 2,
         'struct O { Real a; Real getOrientation() const { return a; } } o = {in[2]}, *obj = &o; Real c = (Real)Cos(-in[2]), s = (Real)Sin(-in[2]); Real ptx = in[0], pty = in[1];',
         'out[0] = ptx_new; out[1] = pty_new;', 'in[0] = uni(-60.0f, 60.0f); in[1] = uni(-60.0f, 60.0f); in[2] = uni(-3.1415927f, 3.1415927f);', ('core',)),
    unit('pathfindlayer-bridge-dir-zyx', '/GameEngineLogicPathfinder/PathfindLayer.cpp', 'bridgeDir.z -= info.from.z;', 0, 'bridgeDir', ('core',)),
    near('buildassistant-my-exit-cos', '/GameEngineSystem/BuildAssistant.cpp', 'Real offset = build->getTemplateGeometryInfo().getMajorRadius() + myFactoryExitWidth/2.0f;', 0, 1, 3, 1,
         'P2 myExitPos = {in[0], 0.0f}; Real offset = in[1], angle = in[2], c = (Real)WWMath::Cos(angle); (void)c;', 'out[0] = myExitPos.x;',
         'in[0] = uni(0.0f, 60.0f); in[1] = uni(10.0f, 100.0f); in[2] = uni(-3.1415927f, 3.1415927f);', types=P2),
    near('buildassistant-his-exit-cos', '/GameEngineSystem/BuildAssistant.cpp', 'Real offset = them->getGeometryInfo().getMajorRadius() + themFactoryExitWidth/2.0f;', 0, 1, 3, 1,
         'P2 hisExitPos = {in[0], 0.0f}; struct O { Real a; Real getOrientation() const { return a; } } o = {in[2]}, *them = &o; (void)them; Real offset = in[1], c = (Real)WWMath::Cos(in[2]); (void)c;', 'out[0] = hisExitPos.x;',
         'in[0] = uni(0.0f, 60.0f); in[1] = uni(10.0f, 100.0f); in[2] = uni(-3.1415927f, 3.1415927f);', types=P2),
    near('buildassistant-move-cos', '/GameEngineSystem/BuildAssistant.cpp', 'vec.Rotate_Z(dir);', 1, 1, 3, 1,
         'P2 at = {in[0], 0.0f}, destPos; const P2 *pos = &at; Real variedRadius = in[1], dir = in[2]; Vector3 vec(variedRadius, 0, 0); vec.Rotate_Z(dir);', 'out[0] = destPos.x;',
         'in[0] = uni(0.0f, 60.0f); in[1] = uni(10.0f, 100.0f); in[2] = uni(-3.1415927f, 3.1415927f);', types=P2),
    near('geometry-bounding-sphere-sum', '/GameEngineSystem/Geometry.cpp', 'm_boundingCircleRadius = WWMath::Sqrt(sqr(m_majorRadius) + sqr(m_minorRadius));', 0, 1, 3, 1,
         'Real m_majorRadius = in[0], m_minorRadius = in[1], m_height = in[2], m_boundingSphereRadius;', 'out[0] = m_boundingSphereRadius;',
         'in[0] = uni(1.0f, 100.0f); in[1] = uni(1.0f, 100.0f); in[2] = uni(1.0f, 100.0f);'),
    near('terrainlogic-map-recip', MAP, 'pt->y<=clipRegion->hi.y);', 3, 2, 1, 1, '', 'Real x = in[0]; out[0] = x/MAP_XY_FACTOR;', 'in[0] = uni(0.0f, 5000.0f);', ('core',),
         types='#define MAP_XY_FACTOR (10.0f)\n', tail='#undef MAP_XY_FACTOR\n'),
    near('terrainlogic-height-recip', MAP, 'if (PointInRegion2D(&toRight, cell)) return false; */', 14, 2, 1, 1, '', 'Real x = in[0]; out[0] = x/MAP_HEIGHT_SCALE;', 'in[0] = uni(0.0f, 160.0f);', ('core',),
         types='#define MAP_XY_FACTOR (10.0f)\n#define MAP_HEIGHT_SCALE (MAP_XY_FACTOR/16.0f)\n', tail='#undef MAP_HEIGHT_SCALE\n#undef MAP_XY_FACTOR\n'),
] + [
    unit('bridge-end-vector-zyx', MAP, 'Bool Bridge::%s(const Region2D *cell)' % f, 5, 'endVector', ('core',), key='bridge-end-vector-zyx ' + f)
    for f in ('isCellOnEnd', 'isCellOnSide', 'isCellEntryPoint')
] + [
    unit('bridge-entry-vector-zyx', MAP, 'bridgeVector.z = m_bridgeInfo.to.z - m_bridgeInfo.from.z;', 0, 'bridgeVector', ('core',)),
    unit('bridge-attack-delta-zyx', MAP, 'delta.z = info->to.z - info->from.z;', 0, 'delta', ('core',)),
    dist('bridge-attack-width-zyx', MAP, 'width.z = info->fromRight.z - info->fromLeft.z;', 0, 'width', 'len', games=('core',)),
    near('flatten-sin-unrounded', MAP, 'Real halfsizeY = obj->getGeometryInfo().getMinorRadius();', 5, 4, 5, 8,
         'P2 at = {in[0], in[1]}; const P2 *pos = &at; Real halfsizeX = in[2], halfsizeY = in[3], angle = in[4], c = (Real)Cos(angle), s = (Real)Sin(angle); (void)s;',
         'out[0] = topLeft.X; out[1] = topLeft.Y; out[2] = topRight.X; out[3] = topRight.Y; out[4] = bottomRight.X; out[5] = bottomRight.Y; out[6] = bottomLeft.X; out[7] = bottomLeft.Y;',
         'in[0] = uni(0.0f, 300.0f); in[1] = uni(0.0f, 300.0f); in[2] = uni(10.0f, 100.0f); in[3] = uni(10.0f, 100.0f); in[4] = uni(-3.1415927f, 3.1415927f);', ('core',), types=P2),
    # Generals' order of the third corner (the shadow of this file is compiled as Zero Hour's here).
    dict(name='flatten-corner-generals', direct=('r = rts_vc6_expr::flattenCornerXGenerals(in[0], in[1], in[2]);', 'r = in[0] + in[1] + in[2];'), games=['core'], ins=3, outs=1,
         body=body('float r;', 'out[0] = r;'), gen='in[0] = uni(0.0f, 300.0f); in[1] = uni(-100.0f, 100.0f); in[2] = uni(-100.0f, 100.0f);'),
    unit('railroad-align-x-zyx', AU + 'RailroadGuideAIUpdate.cpp', 'x.z = -(x.x*z.x + x.y*z.y) / z.z;', 0, 'x',
         gen='const float a = uni(-3.1415927f, 3.1415927f); in[0] = (float)cos(a); in[1] = (float)sin(a); in[2] = uni(-0.6f, 0.6f);'),
    dist('turret-pitch-zyx', '/GameLogicAI/TurretAI.cpp', 'Real actualPitch;', 0, 'v', 'actualPitch', take=2, games=ZH, pre='Real actualPitch = 0.0f;', wrongs=slice(2, 4)),
    dist('turret-pitch-zyx-generals', '/GameLogicAI/TurretAI.cpp', 'Real actualPitch;', 0, 'v', 'actualPitch', take=2, games=('generals',), pre='Real actualPitch = 0.0f;', wrongs=slice(2, 4)),
    dist('bridge-scaffold-buildup-zyx', OB + 'BridgeBehavior.cpp', 'riseToPosToBridgeCenter.z = bridgeCenter->z - riseToPos->z;', 0, 'buildUpPosToBridgeCenter', 'distBuildUpPosToBridgeCenter'),
    dist('bridge-scaffold-riseto-zyx', OB + 'BridgeBehavior.cpp', 'riseToPosToBridgeCenter.z = bridgeCenter->z - riseToPos->z;', 1, 'riseToPosToBridgeCenter', 'distRiseToPosToBridgeCenter'),
    dist('bridge-scaffold-tiles-zyx', OB + 'BridgeBehavior.cpp', 'rightVector.z = leftStart.z - rightStart.z;', 5, 'leftVector', 'tileDistance'),
    near('bridge-scaffold-vectors-zyx', OB + 'BridgeBehavior.cpp', 'Int numIterations = REAL_TO_INT_CEIL( INT_TO_REAL( numObjects ) / 2.0f );', 7, 2, 6, 6,
         coord('leftVector', 0) + coord('rightVector', 3), outs3('leftVector') + outs3('rightVector', k=3), GEN3 + ' ' + GEN3.replace('[2]', '[5]').replace('[1]', '[4]').replace('[0]', '[3]')),
    unit('scaffold-move-dir-zyx', OB + 'BridgeScaffoldBehavior.cpp', 'Coord3D v = dirV;', 0, 'v'),
    dist('scaffold-total-dist-zyx', OB + 'BridgeScaffoldBehavior.cpp', 'speedVector.z = end->z - start->z;', 0, 'speedVector', 'totalDistance'),
    dist('scaffold-our-dist-zyx', OB + 'BridgeScaffoldBehavior.cpp', 'speedVector.z = end->z - ourPos->z;', 0, 'speedVector', 'ourDistance'),
] + [
    near(name, file, line, 1, 1, 6, 1, TWO, '}; out[0] = f();', GEN_TWO)
    for name, file, line in (('chinook-dist-zyx', AU + 'ChinookAIUpdate.cpp', 'static Real calcDistSqr(const Coord3D& a, const Coord3D& b)'),
                             ('jet-heli-dist-zyx', AU + 'JetAIUpdate.cpp', 'static Real calcDistSqr(const Coord3D& a, const Coord3D& b)'),
                             ('garrison-point-dist-zyx', '/GameLogicContain/GarrisonContain.cpp', 'inline Real calcDistSqr(const Coord3D& a, const Coord3D& b)'),
                             ('minefield-immune-dist-y-last', OB + 'MinefieldBehavior.cpp', 'static Real calcDistSquared(const Coord3D& a, const Coord3D& b)'))
] + [
    dist(name, OB + leaf, 'vector.sub( info->runwayEnd );', 0, 'vector', 'i.runwayTakeoffDist', games=ZH, pre='struct { Real runwayTakeoffDist; } i, *info = &i;')
    for name, leaf in (('flightdeck-runway-zyx', 'FlightDeckBehavior.cpp'), ('parking-runway-zyx', 'ParkingPlaceBehavior.cpp'))
] + [
    dist('object-shockwave-lift-zyx', '/GameLogicObject/Object.cpp', 'shockWaveForce.scale( damageInfo->in.m_shockWaveAmount * shockTaperMult );', 0, 'shockWaveForce', 'shockWaveForce.z', games=ZH),
    near('partition-reject-behind-zyx', '/GameLogicObject/PartitionManager.cpp', 'Vector3 dir = m_obj->getTransformMatrix()->Get_X_Vector();', 0, 1, 3, 3,
         vec('dir', 0), outs3('dir', 'X', 'Y', 'Z'), GEN3U),
    near('partition-reject-behind-dot', '/GameLogicObject/PartitionManager.cpp', 'ThePartitionManager->getVectorTo( m_obj, other, FROM_CENTER_3D, v );', 1, 1, 6, 1,
         vec('dir', 0) + coord('v', 3), 'out[0] = dot;', GEN_DIRS + 'in[3] *= 200.0f; in[4] *= 200.0f; in[5] *= 200.0f;'),
    limit('missile-miss-dist-yzx', AU + 'MissileAIUpdate.cpp', 'if (delta.z > PATHFIND_CELL_SIZE_F) {', 1, 'delta', '(1.0f / 3)', 'const Real PATHFIND_CELL_SIZE_F = in[3];'),
    dist('railedtransport-waypoint-zyx', AU + 'RailedTransportAIUpdate.cpp', 'v.z = waypoint->getLocation()->z - ourPos->z;', 2, 'v', 'dist'),
    dist('railedtransport-waypoint-zyx', AU + 'RailedTransportAIUpdate.cpp', 'v.z = end->z - start->z;', 0, 'v', 'dist', key='railedtransport-waypoint-zyx path'),
    dist('raileddock-pull-dist-zyx', DU + 'RailedTransportDockUpdate.cpp', 'if( m_dockingObjectID != docker->getID() )', 13, 'v', 'mag', games=ZH),
    dist('raileddock-pull-dist-zyx', DU + 'RailedTransportDockUpdate.cpp', 'docker->setDisabled( DISABLED_HELD );', 13, 'v', 'mag', games=('generals',), key='raileddock-pull-dist-zyx generals'),
    dist('raileddock-pull-dist-zyx', DU + 'RailedTransportDockUpdate.cpp', 'v.z = dockPosition.z - unloaderPos->z;', 0, 'v', 'mag', key='raileddock-pull-dist-zyx unload'),
    unit('raileddock-pull-dir-zyx', DU + 'RailedTransportDockUpdate.cpp', 'if( docker )', 9, 'v'),
    unit('raileddock-pull-dir-zyx', DU + 'RailedTransportDockUpdate.cpp', 'v.z = destPos.z - unloaderPos->z;', 0, 'v', key='raileddock-pull-dir-zyx push'),
] + [
    limit(name, AU + leaf, 'delta.sub( *bestWarehouse->getPosition() );', 0, 'delta', '4.0f', 'const Real d = in[3]; auto getWarehouseScanDistance = [d]() { return d; };', post='r = 1.0f;')
    for name, leaf in (('supplytruck-scan-zyx', 'SupplyTruckAIUpdate.cpp'), ('worker-scan-zyx', 'WorkerAIUpdate.cpp'))
] + [
    near('emp-intended-dist-zyx', OU + 'EMPUpdate.cpp', 'coord.sub( *pos );', 1, 1, 3, 1, coord('coord', 0), 'out[0] = lengthSqr;', GEN3, ZH),
    near('mobmember-origin-zyx', OU + 'MobMemberSlavedUpdate.cpp', 'Coord3D nuPos = *masterAI->getGoalPosition();', 1, 1, 3, 1, coord('nuPos', 0) + ' float r = 0.0f;', 'r = 1.0f; out[0] = r;',
         'Vector3 d(uni(-1.0f, 1.0f), uni(-1.0f, 1.0f), uni(-1.0f, 1.0f)); d.Normalize(); in[0] = d.X; in[1] = d.Y; in[2] = d.Z;'),
    limit('mobmember-goal-y-last', OU + 'MobMemberSlavedUpdate.cpp', 'goalDelta.sub( nuPos );', 1, 'goalDelta', '(1.0f / 5)', 'const Real PATHFIND_CELL_SIZE_F = in[3];', post='r = 1.0f;'),
    unit('slaved-stay-near-zyx', OU + 'SlavedUpdate.cpp', 'vector.set( *targetPos );', 1, 'vector'),
    unit('slaved-stay-near-zyx', OU + 'SlavedUpdate.cpp', 'vector.set( *mastersDestination );', 1, 'vector', key='slaved-stay-near-zyx destination'),
    limit('stealth-vision-zyx', OU + 'StealthUpdate.cpp', 'srcpos.sub(dstpos);', 0, 'srcpos', '1.0f', 'const Real vision = in[3];', post='r = 1.0f;'),
    near('spectre-deploy-dist-zyx', OU + 'SpectreGunshipDeploymentUpdate.cpp', 'deltaToCreationPoint.sub( creationCoord );', 0, 2, 3, 4,
         coord('deltaToCreationPoint', 0), outs3('deltaToCreationPoint') + ' out[3] = distanceFromTarget;', GEN3, ZH),
    near('spectre-constraint-zyx', OU + 'SpectreGunshipUpdate.cpp', 'overrideTargetDelta.sub( m_overrideTargetDestination );', 0, 3, 4, 4,
         coord('overrideTargetDelta', 0) + ' const Real constraintRadius = in[3]; float r = 0.0f;', 'r = 1.0f; }' + outs3('overrideTargetDelta') + ' out[3] = r;',
         GEN_LIMIT + 'in[3] = sqrtf(q);', ZH),
    dist('spectre-gattling-dist-zyx', OU + 'SpectreGunshipUpdate.cpp', 'delta.sub( m_gattlingTargetPosition );', 0, 'delta', 'dist', games=ZH),
    unit('spectre-gattling-dir-zyx', OU + 'SpectreGunshipUpdate.cpp', 'm_okToFireHowitzerCounter = ZERO;', 0, 'delta', ZH),
    dist('tensile-link-dist-zyx', OU + 'TensileFormationUpdate.cpp', 'Coord3D delta = { theirPos->x - myPos->x, theirPos->y - myPos->y, theirPos->z - myPos->z };', 1, 'delta', 'thisDistance', pre='Real thisDistance;'),
    unit('tensile-tensor-zyx', OU + 'TensileFormationUpdate.cpp', 'newPos.z = MIN( m_lowestSlideElevation, TheTerrainLogic->getGroundHeight(newPos.x, newPos.y) );//rest on surface here', 1, 'tensor'),
    unit('tensile-tensor-sum-zyx', OU + 'TensileFormationUpdate.cpp', 'tensorSum.add( tensor );', 5, 'tensorSum'),
    unit('tensile-inertia-zyx', OU + 'TensileFormationUpdate.cpp', 'Coord3D inertiaNormal = m_inertia;', 0, 'inertiaNormal'),
    dist('weapon-approach-dist-zyx', WEAPON, 'approachTargetPos.zero();', 3, 'dir', 'dist'),
    near('weapon-approach-turnaround', WEAPON, 'Real angle = WWMath::Atan2(-dir.y, -dir.x);', 0, 1, 3, 1,
         'P2 dir = {in[0], in[1]}; struct O { Real a; Real getOrientation() const { return a; } } o = {in[2]}, *source = &o; Real angle = WWMath::Atan2(-dir.y, -dir.x); (void)angle;', 'out[0] = relAngle;',
         'in[0] = uni(-1.0f, 1.0f); in[1] = uni(-1.0f, 1.0f); in[2] = uni(-3.1415927f, 3.1415927f);', types=P2),
] + [
    near('weapon-approach-offset', WEAPON, line, skip, 3, 3, 2, 'P2 dir = {in[0], in[1]}; Real angleOffset = in[2];', 'out[0] = dir.x; out[1] = dir.y;',
         'in[0] = uni(-1.0f, 1.0f); in[1] = uni(-1.0f, 1.0f); in[2] = uni(-1.5f, 1.5f);', key=key, types=P2)
    for key, line, skip in (('weapon-approach-offset', 'if (WWMath::Fabs(relAngle)<PI/2) {', 8), ('weapon-approach-offset near', 'dir.z /= dist;', 3))
] + [
    dist('weapon-fire-dist-yzx', WEAPON, 'v.z = victimPos->z - sourcePos->z;', 1, 'v', 'delayInFrames', games=('generals',), pre='auto getWeaponSpeed = []() { return 1.0f; };'),
    near('aiupdate-quickpath-zyx', OU + 'AIUpdate.cpp', 'dzSqr *= dzSqr;', 0, 1, 3, 1, 'Real dxSqr = in[0], dySqr = in[1], dzSqr = in[2]; float r = 0.0f;', 'r = 1.0f; } out[0] = r;',
         'in[0] = uni(0.0f, 0.12f); in[1] = uni(0.0f, 0.12f); in[2] = 0.25f - in[0] - in[1];'),
    limit('aiupdate-attackpath-y-last', OU + 'AIUpdate.cpp', 'goal.sub(objPos);', 0, 'goal', '(1.0f / 3)', 'const Real PATHFIND_CELL_SIZE_F = in[3];', ZH),
    near('deliverpayload-offmap-dot', AU + 'DeliverPayloadAIUpdate.cpp', 'owner->getUnitDirectionVector3D( currentDirection );', 0, 3, 6, 1,
         coord('facingDirectionUponDelivery', 0) + coord('currentDirection', 3), 'out[0] = dot;', GEN_DIRS, ZH),
    near('jet-taxi-orient', AU + 'JetAIUpdate.cpp', 'Real orient = WWMath::Atan2(ppinfo.runwayPrep.y - ppinfo.parkingSpace.y, ppinfo.runwayPrep.x - ppinfo.parkingSpace.x);', 0, 1, 5, 1,
         'struct { P2 runwayPrep, parkingSpace; Real parkingOrientation; } ppinfo = {{in[0], in[1]}, {in[2], in[3]}, in[4]}; Real orient = WWMath::Atan2(ppinfo.runwayPrep.y - ppinfo.parkingSpace.y, ppinfo.runwayPrep.x - ppinfo.parkingSpace.x); (void)orient; float r = 0.0f;',
         'r = 1.0f; out[0] = r;', 'for (int k = 0; k < 4; ++k) in[k] = uni(0.0f, 2000.0f); in[4] = (float)(atan2((double)(in[1] - in[3]), (double)(in[0] - in[2])) + (PI / 128)); if (rnd() & 256) in[4] = (float)(in[4] - 2 * (PI / 128));', types=ANGLES + P2),
] + [
    near('ocl-payload-formation-' + way, '/GameLogicObject/ObjectCreationList.cpp', line, 0, 2, 2, 2,
         'Real dx = in[0], dy = in[1], %sx, %sy; Real radians = 90.0f * PI / 180.0f; Real s = Sin(%sradians), c = Cos(%sradians); (void)c;' % (way.upper(), way.upper(), sign, sign), 'out[0] = %sx; out[1] = %sy;' % (way.upper(), way.upper()),
         'const float a = uni(-3.1415927f, 3.1415927f); in[0] = (float)cos(a); in[1] = (float)sin(a);')
    for way, line, sign in (('ccw', 'Real c = Cos( radians );', ''), ('cw', 'c = Cos( -radians );', '-'))
] + [
    near('uplink-swath-sin', OU + 'ParticleUplinkCannonUpdate.cpp', 'Real height = WWMath::Sin( radians );', 0, 1, 2, 1,
         'struct { Real m_swathOfDeathAmplitude; } d = {in[1]}, *data = &d; Real radians = in[0], height = WWMath::Sin( radians ); (void)height;', 'out[0] = cxHeight;',
         'in[0] = uni(-3.1415927f, 3.1415927f); in[1] = uni(5.0f, 100.0f);'),
    # The shadow sums again after the text's own sum (an #if of the two games).
    near('uplink-target-dist-zyx', OU + 'ParticleUplinkCannonUpdate.cpp', 'Real targetDistance = buildingToInitialTargetVector.length();', 2, 1, 3, 1,
         coord('buildingToInitialTargetVector', 0) + ' Real targetDistance = buildingToInitialTargetVector.length();', '\n out[0] = targetDistance;', GEN3),
    near('uplink-target-rotate', OU + 'ParticleUplinkCannonUpdate.cpp', 'mtx.Rotate_Z( -angle );', 1, 1, 3, 2,
         'Real targetDistance = in[0]; const Real dotProduct = in[1]; const Vector3 buildingToTargetVector(0.0f, in[2], 0.0f); Real angle = (Real)ACos(dotProduct); if (buildingToTargetVector.Y >= 0) angle = -angle; Matrix3D mtx( Vector3( 1.0f, 0.0f, 0.0f ) ); mtx.Scale( targetDistance ); mtx.Rotate_Z( -angle );', 'out[0] = v.X; out[1] = v.Y;',
         'in[0] = uni(100.0f, 3000.0f); in[1] = uni(-0.99999f, 0.99999f); in[2] = uni(-1.0f, 1.0f);'),
    near('neutron-turn-limit', OU + 'NeutronMissileUpdate.cpp', 'Vector3 newDir;', 0, 1, 2, 1,
         'const Real c = in[0], maxTurnRate = in[1]; const Real angle = (Real)ACos(c); (void)angle; float r = 0.0f;', 'r = 1.0f; out[0] = r;',
         'in[0] = uni(0.5f, 1.0f); in[1] = (float)rts_vc6_crt::acos((double)in[0]); if (rnd() & 256) in[1] = nextafterf(in[1], rnd() & 256 ? 0.0f : 4.0f);'),
    near('structuretopple-done-rotate', OU + 'StructureToppleUpdate.cpp', 'building->setOrientation(origAngle);', 1, 4, 12, 9,
         'struct { Matrix3D m; const Matrix3D *getTransformMatrix() const { return &m; } } b = {Matrix3D(in[0], in[1], in[2], 0.0f, in[3], in[4], in[5], 0.0f, in[6], in[7], in[8], 0.0f)}, *building = &b; Coord2D m_toppleDirection; m_toppleDirection.x = in[9]; m_toppleDirection.y = in[10]; const Real origAngle = in[11];',
         'for (int i = 0; i < 9; ++i) out[i] = xfrm[i / 3][i %% 3];',
         'for (int k = 0; k < 9; ++k) in[k] = uni(-1.0f, 1.0f); const float t = ' + ANGLE + '; in[9] = (float)cos(t); in[10] = (float)sin(t); in[11] = ' + ANGLE + ';', same_outs=[6, 7, 8]),
    near('bridge-scaffold-angle', '/GameLogicObjectBehavior/BridgeBehavior.cpp', 'Real leftAngle = angleV.toAngle();', 0, 1, 2, 1,
         'Coord2D angleV; angleV.x = in[0]; angleV.y = in[1]; const Real leftAngle = angleV.toAngle(); (void)leftAngle;', 'out[0] = rightAngle;',
         'in[0] = uni(-300.0f, 300.0f); in[1] = uni(-300.0f, 300.0f);'),
    # Generals' toAngle (the shadows of both games are compiled as Zero Hour's here): by the length's reciprocal.
    dict(name='toangle-generals', direct=('r = (float)rts_vc6_trig::plus({ rts_vc6_crt::toAngleUnroundedOf<true>(v), 0.0 }, 6.2831855f);',
         'r = (float)rts_vc6_trig::plus({ rts_vc6_crt::toAngleUnroundedOf<false>(v), 0.0 }, 6.2831855f);'), games=['core'], ins=2, outs=1,
         body=body('Coord2D v; v.x = in[0]; v.y = in[1]; float r;', 'out[0] = r;'), gen='in[0] = uni(-300.0f, 300.0f); in[1] = uni(-300.0f, 300.0f);'),
    near('physics-angles-unrounded', OU + 'PhysicsUpdate.cpp', 'xfrm.In_Place_Pre_Rotate_X( -roll );', 0, 2, 3, 9,
         'Real yaw = in[0], pitch = in[1], roll = in[2]; Matrix3D xfrm(1); xfrm.In_Place_Pre_Rotate_X( -roll );', 'for (int i = 0; i < 9; ++i) out[i] = xfrm[i / 3][i %% 3];',
         'in[0] = uni(-3.1415927f, 3.1415927f); in[1] = uni(-1.5f, 1.5f); in[2] = uni(-3.1415927f, 3.1415927f);', same_outs=[6]),
]
for leaf, line in (('DefaultProductionExitUpdate.cpp', 'Default'), ('QueueProductionExitUpdate.cpp', 'Queue'), ('SupplyCenterProductionExitUpdate.cpp', 'SupplyCenter')):
    SITES += [
        rows('productionexit-create-rows', PX + leaf, 'Coord3D createPoint;', 7, key='productionexit-create-rows ' + leaf, same=(1, 2)),
        rows('productionexit-position-rows', PX + leaf, 'const %sProductionExitUpdateModuleData *md = get%sProductionExitUpdateModuleData();' % (line, line), 3, key='productionexit-position-rows ' + leaf),
        rows('productionexit-rally-rows', PX + leaf, 'const Matrix3D *transform = getObject()->getTransformMatrix();', 0, var='p', key='productionexit-rally-rows ' + leaf)]
SITES += [
    rows('productionexit-supply-rally-rows', PX + 'SupplyCenterProductionExitUpdate.cpp', 'p.Z = md->m_naturalRallyPoint.z;', 2, var='p'),
    rows('boobytrap-place-rows', '/GameLogicScriptEngine/ScriptActions.cpp', 'void ScriptActions::doNamedSetBoobytrapped( const AsciiString& thingTemplateName, const AsciiString& unitName )', 21, var='pos', games=ZH),
    rows('boobytrap-place-rows', '/GameLogicScriptEngine/ScriptActions.cpp', 'void ScriptActions::doTeamSetBoobytrapped( const AsciiString& thingTemplateName, const AsciiString& teamName )', 28, var='pos', games=ZH, key='boobytrap-place-rows team'),
    rows('water-grid-corner-rows', MAP, 'v.Set( p[ i ].x, p[ i ].y, p[ i ].z );', 0, var='v', games=('core',), pre='const Matrix3D &transform = m_transform;'),
]
# Amounts whose constant divisor VC6 multiplies by, and products it takes in
# another order (batch 49b; the health words of the Windows replays showed the
# first ones): a fixed max health and a rate from the INI.
AMOUNT = ('enum { LOGICFRAMES_PER_SECOND = 30 }; static const Real SECONDS_PER_LOGICFRAME_REAL = 1.0f / 30.0f; static const Int HEAL_RATE_FRAMES = LOGICFRAMES_PER_SECOND / 5;\n'
          'struct Bd { Real m; Real getMaxHealth() const { return m; } }; struct Ob { Bd b; const Bd *getBodyModule() const { return &b; } };\n'
          'struct Md { Real m_healthRegen, m_holeHealthRegenPercentPerSecond, m_healthPercentToDrainPerSecond, m_repairRatePerSecond, m_selfSpinUpdateAmount, m_healAmount, m_baseRegenHealthPercentPerSecond, m_oclLifetimePerSecond; };\n'
          'struct Amount { Real m_amount; }; struct Info { Amount in; };\n')
AMOUNT_PRE = 'const Real k = in[1]; const Md md = {k, k, k, k, k, k, k, k}; const Md *data = &md, *modData = &md, *moduleData = &md, *d = &md, *TheGlobalData = &md; const Ob ob = {{in[0]}}, *obj = &ob; const Bd *body = &ob.b; (void)data; (void)modData; (void)moduleData; (void)d; (void)TheGlobalData; (void)obj; (void)body; '
CONTAIN, OBH, SE, GAI = '/GameLogicContain/', '/GameLogicObjectBehavior/', '/GameLogicScriptEngine/', '/GameLogicAI/'


def amount(name, file, line, skip, result, lo=0.001, hi=5.0, pre='', take=1, games=('zh', 'generals'), gen='', **more):
    return near(name, file, line, skip, take, 2, 1, AMOUNT_PRE + pre, 'out[0] = %s;' % result,
                gen or 'in[0] = (float)(int)uni(50.0f, 5000.0f); in[1] = uni(%rf, %rf);' % (lo, hi), games, types=AMOUNT, **more)


def heal(name, file, line, skip, **more):
    """One DamageInfo's amount (the info's name is the text's)."""
    return amount(name, file, line, skip, 'healInfo.in.m_amount + healingInfo.in.m_amount + damageInfo.in.m_amount', pre='Info healInfo = {{0}}, healingInfo = {{0}}, damageInfo = {{0}};', **more)


SITES += [
    near('activebody-initial-recip', '/GameLogicObjectBody/ActiveBody.cpp', 'void ActiveBody::setInitialHealth(Int initialPercent)', 5, 1, 1, 1,
         'const Int initialPercent = (Int)in[0];', 'out[0] = factor;', 'in[0] = (float)(int)uni(0.0f, 101.0f);'),
    near('locomotor-fix-kill-velocity-order', LOCO, 'dot = WWMath::Sqrt(-dot);', 0, 2, 4, 2, 'Physics ph = {in[0]}; Physics *physics = &ph; Coord3D correctionNormalized = {in[1], in[2], 0.0f}; const Real dot = in[3];',
         'out[0] = correctionNormalized.x; out[1] = correctionNormalized.y;', 'in[0] = (float)(int)uni(5.0f, 100.0f); const float a = uni(-3.1415927f, 3.1415927f); in[1] = (float)cos(a); in[2] = (float)sin(a); in[3] = uni(0.01f, 2.0f);'),
    amount('transport-regen-recip', CONTAIN + 'TransportContain.cpp', '//Calculate the health to be regenerated on each unit.', 0, 'regen'),
    amount('mobnexus-regen-recip', CONTAIN + 'MobNexusContain.cpp', '//Calculate the health to be regenerated on each unit.', 0, 'regen'),
    amount('propaganda-heal-recip', OBH + 'PropagandaTowerBehavior.cpp', 'healthPercent = modData->m_autoHealPercentPerSecond;', 1, 'amount', pre='const Real healthPercent = in[1];'),
    heal('rebuildhole-heal-recip', OBH + 'RebuildHoleBehavior.cpp', '// do some healing', 0, take=2),
    heal('minefield-drain-recip', OBH + 'MinefieldBehavior.cpp', 'damageInfo.in.m_sourceID = obj->getID();', -2),
    heal('overcharge-drain-recip', OBH + 'OverchargeBehavior.cpp', 'BodyModuleInterface *body = us->getBodyModule();', 1),
    amount('slaved-repair-recip', OU + 'SlavedUpdate.cpp', '//Calculate the repair rate per frame.', 0, 'repairAmount'),
    amount('helicopterdeath-spin-up-recip', OU + 'HelicopterSlowDeathUpdate.cpp', "// we're going towards the max self spin, increase it", 0, 'm_selfSpin', pre='Real m_selfSpin = in[0];',
           gen='in[0] = uni(0.0f, 1.0f); in[1] = uni(0.01f, 1.0f);'),
    amount('helicopterdeath-spin-down-recip', OU + 'HelicopterSlowDeathUpdate.cpp', "// we're going towards the min self spin, decrease it", 0, 'm_selfSpin', pre='Real m_selfSpin = in[0];',
           gen='in[0] = uni(0.0f, 1.0f); in[1] = uni(0.01f, 1.0f);'),
    heal('parking-heal-order', OBH + 'ParkingPlaceBehavior.cpp', 'healInfo.in.m_sourceID = getObject()->getID();', 0, hi=50.0),
    heal('flightdeck-heal-order', OBH + 'FlightDeckBehavior.cpp', 'healInfo.in.m_sourceID = getObject()->getID();', 0, hi=50.0, games=ZH),
    amount('baseregen-heal-recip', OU + 'BaseRenerateUpdate.cpp', '// do some healing', 0, 'amount', hi=0.05, pre='const Int HEAL_RATE = 3;', take=2),
    amount('fireocl-lifetime-order', OU + 'FireOCLAfterWeaponCooldownUpdate.cpp', 'Real seconds = (now - m_startFrame) * SECONDS_PER_LOGICFRAME_REAL;', 0, 'seconds', pre='Real seconds = in[0] * SECONDS_PER_LOGICFRAME_REAL;',
           gen='in[0] = (float)(int)uni(1.0f, 900.0f); in[1] = (float)(int)uni(1.0f, 3000.0f);'),
    amount('uplink-drive-speed-recip', OU + 'ParticleUplinkCannonUpdate.cpp', '//Convert speed to speed per frame.', 0, 'speed', pre='Real speed = in[0];', gen='in[0] = uni(5.0f, 60.0f); in[1] = 0.0f;'),
    near('scripts-power-percent-recip', SE + 'ScriptConditions.cpp', 'Real powerRatio = pPlayer->getEnergy()->getEnergySupplyRatio();', 0, 1, 1, 1,
         'struct { Real r; Int getInt() const { return (Int)r; } } parm = {in[0]}, *pPercentParm = &parm;', 'out[0] = testRatio;', 'in[0] = (float)(int)uni(0.0f, 301.0f);'),
    # The share of a team, before its Int (Zero Hour) or ceiling (Generals).
    near('scripts-partial-button-recip', SE + 'ScriptActions.cpp', 'if (commandButton->isValidToUseOn(obj, nullptr, nullptr, CMD_FROM_SCRIPT)) {', 4, 1, 2, 1,
         'struct { Real n; int size() const { return (int)n; } } objList = {in[0]}; const Real percentage = in[1];', 'out[0] = numObjs;',
         'in[0] = (float)(int)uni(1.0f, 60.0f); in[1] = (float)(int)uni(1.0f, 101.0f);', types='#define Int Real\n#define REAL_TO_INT_CEIL(x) (x)\n', tail='\n#undef Int\n#undef REAL_TO_INT_CEIL\n'),
    # Comparisons: a limit at or next to the text's.
    near('aistates-pursue-speed-recip', GAI + 'AIStates.cpp', "return false; // we can't catch them.", 1, 1, 2, 1, 'const Real ourMaxSpeed = in[0], victimSpeed = in[1]; float r = 0.0f;', 'r = 1.0f; } out[0] = r;',
         'in[0] = uni(0.3f, 4.0f); in[1] = in[0] * 0.1f; in[1] = nextafterf(in[1], (rnd() & 256) ? 0.0f : 9.0f);'),
] + [
    near('aiskirmish-grid-%s-%s' % (a, n), GAI + 'AISkirmishPlayer.cpp', 'Int gridIndex = 0;', skip, 1, 3, 1,
         'struct Pt { Real x, y; }; struct { Pt lo; Real w; Real width() const { return w; } Real height() const { return w; } } bounds = {{in[0], in[0]}, in[1]}; const Pt startPos = {in[2], in[2]}; float r = 0.0f;', 'r = 1.0f; } out[0] = r;',
         'in[0] = uni(0.0f, 100.0f); in[1] = uni(500.0f, 5000.0f); in[2] = in[0] + in[1] * (%s / 3); in[2] = nextafterf(in[2], (rnd() & 256) ? 0.0f : 9999.0f);' % f)
    for a, n, skip, f in (('x', 'third', 0, '1.0f'), ('x', 'two-thirds', 3, '2.0f'), ('y', 'third', 7, '1.0f'), ('y', 'two-thirds', 10, '2.0f'))
] + [
    near('aiplayer-superweapon-step-recip', GAI + 'AIPlayer.cpp', line, skip, 2, 5, 2, 'struct { Real x, y; } pos, bestPos = {in[0], in[1]}; const Real weaponRadius = in[2]; const Int %s = (Int)in[3], %s = (Int)in[4]; (void)%s;' % (x, y, y),
         'out[0] = pos.x; out[1] = pos.y;', 'in[0] = uni(0.0f, 100.0f); in[1] = uni(0.0f, 100.0f); in[2] = uni(50.0f, 300.0f); in[3] = (float)(int)uni(0.0f, 11.0f); in[4] = (float)(int)uni(0.0f, 11.0f);',
         (game,), key='aiplayer-superweapon-step-recip ' + game)
    for game, line, skip, x, y in (('zh', 'for( y = 0; y < yCount; y++ )', 1, 'x', 'y'), ('generals', 'xCount = 11;', 5, 'i', 'j'))
]
# Not a shadow: D3DX's math as Utility/d3dx8math_compat.h (and the D3D8 shim's
# d3dx8math.h) evaluate it natively, against the order the source text gives it
# (BezierSegment.h's USE_DETERMINISTIC_MATH branch); the pins are the Windows
# build's (D3DX's SSE path, VC6's inline dot).
D3DX_BASIS = 'const float basis[16] = {-1, 3, -3, 1, 3, -6, 3, 0, -3, 3, 0, 0, 1, 0, 0, 0};'
SITES += [
    dict(name='d3dx-vec4-transform', direct=('::D3DXVec4Transform(&o, &v, &m);',
         'const float x = v.x, y = v.y, z = v.z, w = v.w;\n'
         'o.x = ((x * m.m[0][0] + y * m.m[1][0]) + z * m.m[2][0]) + w * m.m[3][0];\n'
         'o.y = ((x * m.m[0][1] + y * m.m[1][1]) + z * m.m[2][1]) + w * m.m[3][1];\n'
         'o.z = ((x * m.m[0][2] + y * m.m[1][2]) + z * m.m[2][2]) + w * m.m[3][2];\n'
         'o.w = ((x * m.m[0][3] + y * m.m[1][3]) + z * m.m[2][3]) + w * m.m[3][3];'),
         games=['core'], ins=20, outs=4,
         body=body('D3DXVECTOR4 v(in[0], in[1], in[2], in[3]), o; D3DXMATRIX m; for (int k = 0; k < 16; ++k) m.m[k / 4][k %% 4] = in[4 + k];',
                   'out[0] = o.x; out[1] = o.y; out[2] = o.z; out[3] = o.w;'),
         gen=D3DX_BASIS + ' for (int k = 0; k < 4; ++k) in[k] = uni(-3000.0f, 3000.0f); const bool b = (rnd() & 1) != 0; for (int k = 0; k < 16; ++k) in[4 + k] = b ? basis[k] : uni(-3.0f, 3.0f);'),  # the basis' zeros hide y, z and w's order
    dict(name='d3dx-vec4-dot', direct=('r = ::D3DXVec4Dot(&a, &b);', 'r = ((a.x * b.x + a.y * b.y) + a.z * b.z) + a.w * b.w;'),
         games=['core'], ins=8, outs=1,
         body=body('D3DXVECTOR4 a(in[0], in[1], in[2], in[3]), b(in[4], in[5], in[6], in[7]); float r;', 'out[0] = r;'),
         gen='const float t = uni(0.0f, 1.0f); for (int k = 0; k < 4; ++k) in[k] = uni(-3000.0f, 3000.0f); in[4] = t * t * t; in[5] = t * t; in[6] = t; in[7] = 1.0f;'),
]

# Batch 51b's: compares that meet a NaN in play. VC6 tests C0 or C3 of the x87
# status word alone, both set when unordered, so its "a > b" (b < a) is true
# for a NaN where native code's is false: the six locomotors' force clamp
# (m_brakingFactor 0/0), the lift's brake distance and a rectangle's "point
# inside" (a sphere sliced to a NaN radius). The inputs: a NaN in one place or
# another (x87's default NaN 0xffc00000 and the plain 0x7fc00000), else numbers.
# The results as vc6_exec reads them from VC6's code: the clamped force; the
# lift's 1 (the full acceleration) or -1 (another branch); the count of
# points inside (an Int's bits).
SITES += [
    near('locomotor-force-clamp-nan', LOCO, 'Real maxForceNeeded = mass * speedDelta;', 0, 2, 2, 1, 'Real accelForce = in[0], maxForceNeeded = in[1];',
         'out[0] = accelForce;', 'in[0] = nanOr(uni(-400.0f, 400.0f)); in[1] = nanOr(uni(-400.0f, 400.0f));',
         key='locomotor-force-clamp-nan ' + which, nth=nth)
    for nth, which in enumerate(('treads', 'wheels', 'legs', 'climb', 'other', 'hover'))
] + [
    near('locomotor-lift-brake-nan', LOCO, 'Real brakeDist = (sqr(curVelZ) / WWMath::Fabs(maxAccel));', 0, 1, 2, 1,
         'Real brakeDist = in[0], deltaZ = in[1]; float r = -1.0f;', 'r = 1.0f; out[0] = r;',
         'in[0] = nanOr(uni(0.0f, 40.0f)); in[1] = nanOr(uni(-40.0f, 40.0f));'),
    near('partition-rect-points-nan', '/GameLogicObject/PartitionManager.cpp', 'Real pty_new = (Real)WWMath::Fabs(ptx*s + pty*c);', 7, 1, 4, 1,
         'Real ptx_new = in[0], pty_new = in[1], major = in[2], minor = in[3]; Int avgTot = 0;', '++avgTot; memcpy(out, &avgTot, 4);',
         # (ptx_new and pty_new NaN together or not at all, batch 51c: vc6_exec
         # runs the loop from the point before its rotation, cos 1 and sin 0,
         # where a NaN in either coordinate makes both rotated ones NaN, the
         # only states the game's code can reach from a NaN point)
         'in[0] = nanOr(uni(0.0f, 40.0f)); in[1] = in[0] != in[0] ? ((rnd() & 1) ? fl(0xffc00000u) : fl(0x7fc00000u)) : uni(0.0f, 40.0f); '
         'in[2] = nanOr(uni(0.0f, 40.0f)); in[3] = nanOr(uni(0.0f, 40.0f));'),
]

# Batch 51c's: the tracked and wheeled locomotors' braking compares (a NaN
# slowDownDist, 0/0 for a unit with Braking 0 at speed 0) and every
# locomotor's "speedDelta != 0" (C3 alone). The inputs (onPathDistToGoal,
# slowDownDist), (effectiveSlowDownDist) or (speedDelta): a NaN or a number,
# the numbers often on the compare's edge; the result 1 when the code enters
# the statement, -1 when not (vc6_exec reads VC6's branch from the status
# word). The stop's VC6 run starts after "onPathDistToGoal > 10", so its
# distance is a number above 10.
BRAKE_PRE = 'Real onPathDistToGoal = in[0], slowDownDist = in[1]; float r = -1.0f;'
BRAKE_TYPES = '#define getFlag(x) false\n#define PATHFIND_CELL_SIZE_F 10.0f\n#define PATHFIND_CELL_SIZE 10u\n'
BRAKE_TAIL = '#undef getFlag\n#undef PATHFIND_CELL_SIZE_F\n#undef PATHFIND_CELL_SIZE\n'
SITES += [
    near('locomotor-brake-start-nan', LOCO, 'goalSpeed = actualSpeed*0.6f;', 2, 2, 2, 1, BRAKE_PRE, 'r = 1.0f; } out[0] = r;',
         'in[0] = nanOr(uni(0.0f, 400.0f)); in[1] = nanOr((rnd() & 256) ? in[0] : uni(0.0f, 400.0f));', types=BRAKE_TYPES, tail=BRAKE_TAIL),
] + [
    near('locomotor-brake-stop-nan', LOCO, 'm_brakingFactor = 1.1f;', skip, 2, 2, 1, BRAKE_PRE, 'r = 1.0f; } out[0] = r;',
         'in[0] = uni(10.5f, 400.0f); in[1] = nanOr((rnd() & 256) ? in[0] * 0.5f : uni(0.0f, 300.0f));', types=BRAKE_TYPES, tail=BRAKE_TAIL,
         key='locomotor-brake-stop-nan ' + which, nth=nth)
    for nth, which, skip in ((0, 'treads', 2), (1, 'wheels', 3))
] + [
    near('locomotor-brake-half-nan', LOCO, 'if (goalSpeed<0.0f) goalSpeed= 0.0f;', 0, 1, 2, 1, BRAKE_PRE + ' if (false) {', 'r = 1.0f; } out[0] = r;',
         'in[0] = nanOr(uni(0.0f, 400.0f)); in[1] = nanOr((rnd() & 256) ? in[0] * 0.75f : uni(0.0f, 300.0f));', types=BRAKE_TYPES, tail=BRAKE_TAIL,
         key='locomotor-brake-half-nan ' + which, nth=nth)
    for nth, which in enumerate(('treads', 'wheels'))
] + [
    near('locomotor-wheels-slowdown-floor-nan', LOCO, 'Real effectiveSlowDownDist = slowDownDist;', 0, 1, 1, 1,
         'Real effectiveSlowDownDist = in[0]; float r = -1.0f;', 'r = 1.0f; } out[0] = r;',
         'in[0] = nanOr((rnd() & 256) ? 10.0f : uni(0.0f, 30.0f));', types=BRAKE_TYPES, tail=BRAKE_TAIL),
] + [
    near('locomotor-speed-delta-nan', LOCO, 'Real speedDelta = goalSpeed - actualSpeed;', skip, 2, 1, 1, 'Real speedDelta = in[0]; float r = -1.0f;',
         'r = 1.0f; } out[0] = r;', 'in[0] = nanOr((rnd() & 256) ? ((rnd() & 512) ? -0.0f : 0.0f) : uni(-5.0f, 5.0f));',
         key='locomotor-speed-delta-nan ' + which, nth=nth)
    for nth, which, skip in ((0, 'treads', 0), (1, 'wheels', 3), (2, 'legs', 0), (3, 'climb', 3), (4, 'other', 0))
]

# The other ways to sum the same terms (batch 47b, from the review of batch 47:
# an order that is neither the text's nor VC6's passed, when the pinned inputs
# only told those two apart). Each three-term sum in the shadow's text, one at a
# time, with each other term added last; the pinned inputs must tell every one
# of them from the shadow's. Four terms (D3DX's) have 15 orders.
TERM = r'(?:sqr\([\w.>-]+\)|[\w.]+ ?\* ?[\w.]+|\bv[xyz]\b)'
SUM3 = re.compile(r'\((%s) ?\+ ?(%s)\) ?\+ ?(%s)(?![\w.(]| ?\*)|(%s) ?\+ ?(%s) ?\+ ?(%s)(?![\w.(]| ?\*)' % ((TERM,) * 6))


def orders4(terms):
    out = []
    for i in range(4):
        for j in range(i + 1, 4):
            k, m = [n for n in range(4) if n not in (i, j)]
            out.append('((%s + %s) + %s) + %s' % tuple(terms[n] for n in (i, j, k, m)))
            out.append('((%s + %s) + %s) + %s' % tuple(terms[n] for n in (i, j, m, k)))
            if i == 0:
                out.append('(%s + %s) + (%s + %s)' % tuple(terms[n] for n in (i, j, k, m)))
    return out


def wrong_orders(site, text):
    if site['name'] == 'd3dx-vec4-dot':  # ((w + z) + y) + x is VC6's
        return ['r = %s;' % e for e in orders4(['a.%s * b.%s' % (c, c) for c in 'xyzw']) if e != '((a.z * b.z + a.w * b.w) + a.y * b.y) + a.x * b.x']
    if site['name'] == 'd3dx-vec4-transform':  # (x + y) + (z + w) is D3DX's; each result one at a time
        good = '::D3DXVec4Transform(&o, &v, &m); '
        return [good + 'o.%s = %s;' % ('xyzw'[c], e) for c in range(4)
                for e in orders4(['v.%s * m.m[%d][%d]' % ('xyzw'[r], r, c) for r in range(4)])
                if not e.startswith('(v.x * m.m[0][%d] + v.y' % c)]
    text = '\n'.join(line.split('// native shadow')[0] for line in text.split('\n'))
    out = []

    def put(m, new):
        out.append(text[:m.start()] + new + text[m.end():])
    for m in SUM3.finditer(text):
        a, b, c = m.groups()[:3] if m.group(1) else m.groups()[3:]
        put(m, '((%s + %s) + %s)' % (b, c, a))
        put(m, '((%s + %s) + %s)' % (a, c, b))
    for m in re.finditer(r'(sum3Last|products3Last)<(\d)>', text):
        for n in '012':
            if n != m.group(2):
                put(m, '%s<%s>' % (m.group(1), n))
    for m in re.finditer(r'transformRows<(\d), (\d), (\d)>', text):
        for k in range(3):
            for n in '012':
                if n != m.group(k + 1):
                    put(m, 'transformRows<%s>' % ', '.join(n if i == k else m.group(i + 1) for i in range(3)))
    for m in re.finditer(r'rts_vc6_expr::(normalizeZYX|normalizedCrossZYX|dotZYX)\(', text):
        for n in (1, 2):
            put(m, m.group(1).replace('ZYX', 'Last') + '<%d>(' % n)
    for m in re.finditer(r'rts_vc6_expr::lengthLast<(\d)>\(', text):
        for n in '012':
            if n != m.group(1):
                put(m, 'lengthLast<%s>(' % n)
    for m in re.finditer(r'rts_vc6_expr::(lengthZYX|coordNormalizeZYX)\(', text):
        for n in (1, 2):
            put(m, m.group(1).replace('ZYX', 'Last') + '<%d>(' % n)
    return out


# The pinned inputs and the shadow's results (bits; Data/shadow_vc6_sites.json,
# from --search): {site: [[inputs], [results]], ...}.
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'Data', 'shadow_vc6_sites.json')) as f:
    PINS = {name: [([int(v, 16) for v in ins], [int(v, 16) for v in outs]) for ins, outs in pins] for name, pins in json.load(f).items()}

build = os.path.realpath(build)
shadows = {}
with open(os.path.join(build, 'native_shadow', 'shadows.txt')) as f:
    for line in f:
        parts = line.rstrip('\n').split('|')
        if len(parts) == 3:
            shadows[parts[1]] = parts[0]


def find(site, game):
    for shadow, original in shadows.items():
        rel = shadow[len(os.path.join(build, 'native_shadow')) + 1:]
        if rel.startswith(game + '/') and rel.endswith(site['file']):
            return original, shadow
    return None, None


def extract(path, site):
    with open(path, encoding='latin-1') as f:
        lines = f.read().split('\n')
    at = [i for i, line in enumerate(lines) if re.search(site['anchor'], line)]
    if site.get('count', 1) is None:
        at = at[:1]
    if 'nth' in site:	# the anchor's NTH line (one of several copies of the statement)
        at = at[site['nth']:site['nth'] + 1]
    if len(at) != 1:
        return None
    start = at[0] + 1 + site['skip']
    return '\n'.join(lines[start:start + site['take']])


# The compiler and flags of one shadowed unit: Thing.cpp's (the probe needs
# WWMath's shadowed headers and the engine's float flags, not the unit's
# precompiled headers).
with open(os.path.join(build, 'compile_commands.json')) as f:
    commands = json.load(f)
unit = [c for c in commands if c['file'].endswith('/native_shadow/zh/GameEngineThing/Thing.cpp')]
check(len(unit) == 1, 'the shadowed Thing.cpp is in compile_commands.json')
if len(unit) != 1:
    sys.exit(1)
argv = shlex.split(unit[0]['command'])
flags = []
i = 1
while i < len(argv):
    a = argv[i]
    if argv[i:i + 1] + argv[i + 2:i + 3] == ['-Xclang', '-Xclang'] and argv[i + 1] in ('-include', '-include-pch'):
        i += 4      # (CMake's precompiled header with Apple Clang)
        continue
    if a in ('-o', '-c', '-MF', '-MT', '-MQ', '-include'):
        i += 2
        continue
    if a in ('-MD', '-MMD', '-Winvalid-pch') or a.startswith('-Wsuggest'):
        i += 1
        continue
    flags.append(a)
    i += 1
cxx = argv[0]

parts = ['#include "Precompiled/CppMacros.h"', '#include "Precompiled/unichar.h"', '#include <stdint.h>', '#include "Lib/BaseType.h"', '#include "WWMath/vector3.h"', '#include "WWMath/matrix3d.h"', '#include "WWMath/plane.h"', '#include <Utility/d3dx8math_compat.h>', '#include "Lib/VC6Expr.h"', '#include "Lib/VC6CrtMath.h"',
         '#include <math.h>', '#include <stdio.h>', '#include <string.h>', '#include <stdlib.h>',
         '// Coord3D, RGBColor, Real and Int: Lib/BaseType.h (through vector3.h); Sin and Cos: the shadowed Trig.cpp, linked in.',
         'struct Physics { Real mass; Real getMass() const { return mass; } };',
         'static unsigned int seed = 12345u; static unsigned int rnd() { seed = seed * 1664525u + 1013904223u; return seed; }',
         'static float uni(float lo, float hi) { return lo + (hi - lo) * (float)((rnd() >> 8) * (1.0 / 16777216.0)); }',
         'static unsigned int bits(float f) { unsigned int u; memcpy(&u, &f, 4); return u; }',
         'static float fl(unsigned int u) { float f; memcpy(&f, &u, 4); return f; }',
         'static float nanOr(float v) { switch ((rnd() >> 8) % 4) { case 0: return fl(0xffc00000u); case 1: return fl(0x7fc00000u); default: return v; } }',
         'typedef void (*Fn)(const float *, float *);',
         '// The shadow helpers of Lib/VC6Expr.h with another term added last (wrong_orders).',
         'template <int LAST, class V> static float dotLast(const V &a, const V &b) { return rts_vc6_expr::sum3Last<LAST>(a.X * b.X, a.Y * b.Y, a.Z * b.Z); }',
         'template <int LAST, class V, class I> static void normalizeLast(V &v, I inv) { const float l = dotLast<LAST>(v, v); if (l != 0.0f) { const float o = inv(l); v.X *= o; v.Y *= o; v.Z *= o; } }',
         'template <int LAST, class V, class I> static void normalizedCrossLast(const V &a, const V &b, V *r, I inv) { r->X = (a.Y * b.Z - a.Z * b.Y); r->Y = (a.Z * b.X - a.X * b.Z); r->Z = (a.X * b.Y - a.Y * b.X); normalizeLast<LAST>(*r, inv); }',
         'template <int LAST, class C> static float lengthLast(const C &c) { return sqrtf(rts_vc6_expr::sum3Last<LAST>(c.x * c.x, c.y * c.y, c.z * c.z)); }',
         'template <int LAST, class C> static void coordNormalizeLast(C &c) { const float l = lengthLast<LAST>(c); if (l != 0.0f) { c.x /= l; c.y /= l; c.z /= l; } }',
         'struct Site { const char *name; int ins, outs; Fn shadow, original; void (*gen)(float *); int intin; const Fn *wrong; int wrongs; };']
table = []
count = 0
for site in SITES:
    for game in site['games']:
        label = '%s (%s)' % (site.get('key', site['name']), game)
        if 'direct' in site:
            original, shadow = 'direct', 'direct'
        else:
            original, shadow = find(site, game)
        if not check(original is not None, label + ': a native shadow (shadows.txt)'):
            continue
        if 'direct' in site:
            new, old = site['direct']
        else:
            new, old = extract(shadow, site), extract(original, site)
        if not check(new is not None and old is not None, label + ': one anchor line in the shadow and in the original'):
            continue
        if site.get('same'):
            check(new == old, label + ': the text is the original\'s here')
        else:
            check(new != old, label + ': the shadow\'s text differs from the original\'s here')
        n = count
        count += 1
        tail = '\n' + site.get('tail', '')
        parts.append('namespace s%d { %s }' % (n, site['body'].replace('F(', 'shadow(', 1) % new) + tail)
        parts.append('namespace o%d { %s }' % (n, site['body'].replace('F(', 'original(', 1) % old) + tail)
        parts.append('static void gen%d(float *in) { %s }' % (n, site['gen']))
        wrong = wrong_orders(site, new)[site.get('wrongs', slice(None))]
        for k, text in enumerate(wrong):
            parts.append('namespace w%d_%d { %s }' % (n, k, site['body'].replace('F(', 'wrong(', 1) % text) + tail)
        parts.append('static const Fn wrong%d[] = {%s};' % (n, ', '.join(['w%d_%d::wrong' % (n, k) for k in range(len(wrong))] + ['0'])))
        table.append((n, label, site, wrong))
parts.append('static const Site sites[] = {%s};' % ', '.join(
    '{"%s", %d, %d, s%d::shadow, o%d::original, gen%d, %d, wrong%d, %d}' % (label, s['ins'], s['outs'], n, n, n, 1 if s.get('intin') else 0, n, len(w))
    for n, label, s, w in table))
parts.append(r'''
int main(int argc, char **argv)
{
	// --search: per site, the first 3 inputs where the shadow and the original differ.
	if (argc > 1 && strcmp(argv[1], "--search") == 0)
	{
		for (const Site &s : sites)
		{
			// And per result, the first input where that result differs (review of 44b: a
			// patch's second line, feeding only the second result, went unpinned).
			int found = 0;
			bool covered[32] = {false}, seen[128] = {false};
			for (int t = 0; t < 2000000; ++t)
			{
				float in[32], a[32], b[32];
				s.gen(in);
				s.shadow(in, a);
				s.original(in, b);
				bool fresh = found < 3, any = false;
				for (int k = 0; k < s.outs; ++k)
					if (bits(a[k]) != bits(b[k]))
					{
						any = true;
						if (!covered[k])
							fresh = true;
					}
				// And each wrong order of a sum, the first input where its results differ.
				for (int w = 0; w < s.wrongs; ++w)
				{
					if (seen[w])
						continue;
					float c[32];
					s.wrong[w](in, c);
					for (int k = 0; k < s.outs; ++k)
						if (bits(a[k]) != bits(c[k]))
							seen[w] = any = fresh = true;
				}
				if (!any || !fresh)
					continue;
				for (int k = 0; k < s.outs; ++k)
					if (bits(a[k]) != bits(b[k]))
						covered[k] = true;
				++found;
				printf("%s|", s.name);
				for (int k = 0; k < s.ins; ++k)
					printf("%s0x%08x", k ? "," : "", bits(in[k]));
				printf("|");
				for (int k = 0; k < s.outs; ++k)
					printf("%s0x%08x", k ? "," : "", bits(a[k]));
				printf("\n");
			}
			if (!found)	// a site whose text needs no patch: any 3 inputs
				for (int t = 0; t < 3; ++t)
				{
					float in[32], a[32];
					s.gen(in);
					s.shadow(in, a);
					printf("%s|", s.name);
					for (int k = 0; k < s.ins; ++k)
						printf("%s0x%08x", k ? "," : "", bits(in[k]));
					printf("|");
					for (int k = 0; k < s.outs; ++k)
						printf("%s0x%08x", k ? "," : "", bits(a[k]));
					printf("|no difference\n");
				}
			for (int w = 0; w < s.wrongs; ++w)
				if (!seen[w])
					printf("%s|wrong order %d|not seen\n", s.name, w);
		}
		return 0;
	}
	// --random N: per site, N inputs and the shadow's results.
	if (argc > 2 && strcmp(argv[1], "--random") == 0)
	{
		for (const Site &s : sites)
			for (int t = 0; t < atoi(argv[2]); ++t)
			{
				float in[32], a[32];
				s.gen(in);
				s.shadow(in, a);
				printf("%s|", s.name);
				for (int k = 0; k < s.ins; ++k)
					printf("%s0x%08x", k ? "," : "", bits(in[k]));
				printf("|");
				for (int k = 0; k < s.outs; ++k)
					printf("%s0x%08x", k ? "," : "", bits(a[k]));
				printf("\n");
			}
		return 0;
	}
	// name|input bits: the shadow's and the original's results.
	char line[4096];
	while (fgets(line, sizeof(line), stdin))
	{
		char *bar = strchr(line, '|');
		if (!bar)
			continue;
		*bar = 0;
		for (const Site &s : sites)
		{
			if (strcmp(s.name, line) != 0)
				continue;
			float in[32] = {0}, a[32], b[32];
			char *p = bar + 1;
			for (int k = 0; k < s.ins; ++k)
			{
				in[k] = fl((unsigned int)strtoul(p, &p, 16));
				if (*p == ',')
					++p;
			}
			s.shadow(in, a);
			s.original(in, b);
			printf("%s|", s.name);
			for (int k = 0; k < s.outs; ++k)
				printf("%s0x%08x", k ? "," : "", bits(a[k]));
			printf("|");
			for (int k = 0; k < s.outs; ++k)
				printf("%s0x%08x", k ? "," : "", bits(b[k]));
			printf("|");
			for (int w = 0; w < s.wrongs; ++w)	// 1: this wrong order gives other results here
			{
				float c[32];
				bool other = false;
				s.wrong[w](in, c);
				for (int k = 0; k < s.outs; ++k)
					other = other || bits(a[k]) != bits(c[k]);
				printf("%d", other ? 1 : 0);
			}
			printf("\n");
		}
	}
	return 0;
}
''')
os.makedirs(work, exist_ok=True)
src = os.path.join(work, 'shadow_vc6_sites.cpp')
exe = os.path.join(work, 'shadow_vc6_sites')
with open(src, 'w') as f:
    f.write('\n'.join(parts) + '\n')
trig = [shadow for shadow in shadows if shadow.endswith('/native_shadow/core/Lib/Trig.cpp')]
check(len(trig) == 1, 'the shadowed Trig.cpp (Sin, Cos) is in shadows.txt')
trigobj = os.path.join(work, 'Trig.o')
r = subprocess.run([cxx] + flags + ['-include', 'Lib/BaseType.h', '-c', '-o', trigobj] + trig[:1], capture_output=True, text=True)
if r.returncode == 0:
    r = subprocess.run([cxx] + flags + ['-o', exe, src, trigobj, '-lm'], capture_output=True, text=True)
if not check(r.returncode == 0, 'the probe compiles (%s)' % src):
    print('\n'.join([line for line in r.stderr.splitlines() if ' error: ' in line][:20]) or r.stderr[-4000:])
    sys.exit(1)

if search:
    print(subprocess.run([exe, '--search'], capture_output=True, text=True, check=True).stdout, end='')
    sys.exit(0)
if '--random' in sys.argv:
    sys.exit(subprocess.run([exe, '--random', sys.argv[sys.argv.index('--random') + 1]]).returncode)

query = []
for n, label, site, wrong in table:
    for ins, outs in PINS.get(site.get('key', site['name']), []):
        query.append('%s|%s' % (label, ','.join('0x%08x' % v for v in ins)))
r = subprocess.run([exe], input='\n'.join(query) + '\n', capture_output=True, text=True, check=True)
results = {}
for line in r.stdout.splitlines():
    label, shadow, original, others = line.split('|')
    results.setdefault(label, []).append(([int(v, 16) for v in shadow.split(',')], [int(v, 16) for v in original.split(',')], others))
for n, label, site, wrong in table:
    pins = PINS.get(site.get('key', site['name']), [])
    got = results.get(label, [])
    if not check(len(pins) > 0 and len(got) == len(pins), label + ': %d pinned inputs run' % len(pins)):
        continue
    same = all(g[0] == p[1] for g, p in zip(got, pins))
    check(same, label + ': the shadow gives the pinned results')
    if not same:
        for (shadow, original, _), (ins, outs) in zip(got, pins):
            print('     in %s: shadow %s, pinned %s' % (','.join('0x%08x' % v for v in ins), ','.join('0x%08x' % v for v in shadow), ','.join('0x%08x' % v for v in outs)))
    if site.get('same'):
        continue
    check(any(g[1] != p[1] for g, p in zip(got, pins)), label + ': the original gives other results on these inputs')
    # Each result the patch can change must differ on some pinned input, so that reverting any one
    # of a patch's lines is seen (review of 44b). same_outs: results no input changes.
    for k in range(site['outs']):
        if k in site.get('same_outs', []):
            continue
        check(any(g[1][k] != p[1][k] for g, p in zip(got, pins)), label + ': the original gives another result %d on these inputs' % k)
    if wrong:
        unseen = [w for k, w in enumerate(wrong) if not any(g[2][k] == '1' for g in got)]
        check(not unseen, label + ': each of the %d other orders of its sums gives other results on these inputs' % len(wrong))
        for w in unseen:
            print('     not told apart: %s' % ' '.join(w.split()))
print('FAILED' if failures else 'PASSED')
sys.exit(1 if failures else 0)
