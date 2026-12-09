"""native_shadow_vc6_sites: the batch 44 native shadows that no Windows replay
holds (batch 44b, from the review of batch 44: reverting any of them left
every replay's pins and first mismatch unchanged), each pinned by its own
statement.

    shadow_vc6_sites.py BUILD_DIR WORK_DIR [--search]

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

  trig-crt-asin             Trig.cpp ASin: _CIasin as Wine's msvcrt (Lib/VC6CrtMath.h)
  ini-rgb                   INI::parseRGBColor: * (1.0f / 255.0f)
  thing-unit-direction-zyx  Thing::getUnitDirectionVector3D: Normalize summed z first
  locomotor-angle-minspeed  locoUpdate_moveTowardsAngle: fcos/fsin unrounded times minSpeed
  locomotor-recip-treads-slowdown, locomotor-recip-wheels-slowdown,
  locomotor-recip-fix-position  divisions by 1.5 and 5 as reciprocal products
  locomotor-cross-zyx       tryToRotateVector3D: Normalized_Cross_Product summed z first
  weapon-damage-cone-zyx    (Zero Hour) the damage cone: Normalize and dot z first, Cos unrounded
  productionexit-offset-zyx the three production exits' offset Normalize, z first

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
         body='static void F(const float *in, float *out) { Vector3 curDir(in[0], in[1], in[2]), goalDir(in[3], in[4], in[5]); curDir.Normalize(); goalDir.Normalize(); Vector3 objCrossGoal;\n%s\n out[0] = objCrossGoal.X; out[1] = objCrossGoal.Y; out[2] = objCrossGoal.Z; }',
         gen='for (int k = 0; k < 6; ++k) in[k] = uni(-1.0f, 1.0f);'),
    dict(name='weapon-damage-cone-zyx', file='/GameLogicObject/Weapon.cpp',
         anchor=r'^\s*sourceVector\.Normalize\(\);\s*$', skip=-1, take=7,
         games=['zh'], ins=7, outs=4, same_outs=[3],  # off the edge only the vector differs; the edge site below pins inside
         body='static void F(const float *in, float *out) { Vector3 sourceVector(in[0], in[1], in[2]); Vector3 damageVector(in[3], in[4], in[5]); Real allowedAngle = in[6]; float inside = 0.0f;\n for (int once = 0; once < 1; ++once) {\n%s\n inside = 1.0f; }\n out[0] = damageVector.X; out[1] = damageVector.Y; out[2] = damageVector.Z; out[3] = inside; }',
         gen='for (int k = 0; k < 3; ++k) in[k] = uni(-1.0f, 1.0f); for (int k = 3; k < 6; ++k) in[k] = uni(-300.0f, 300.0f); in[6] = uni(0.1f, 1.5f);'),
]
# The damage cone's edge: a victim at the allowed angle's edge, where the dot
# product meets Cos's result (unrounded in VC6's comparison).
SITES.append(dict(SITES[-1], key='weapon-damage-cone-zyx edge', same_outs=[0, 1, 2],  # pins inside; the vector is the site above's
                  gen='const float a = uni(0.1f, 1.5f); const float e = a + uni(-2e-7f, 2e-7f); const float r = uni(5.0f, 300.0f); '
                      'in[0] = 1.0f; in[1] = 0.0f; in[2] = 0.0f; in[3] = (float)(r * cos((double)e)); in[4] = (float)(r * sin((double)e)); in[5] = 0.0f; in[6] = a;'))
for f in ('DefaultProductionExitUpdate.cpp', 'QueueProductionExitUpdate.cpp', 'SupplyCenterProductionExitUpdate.cpp'):
    SITES.append(dict(name='productionexit-offset-zyx ' + f, file='/GameLogicProductionExit/' + f,
                      anchor=r'^\s*Vector3 offset = p;\s*$', skip=0, take=1, games=['zh', 'generals'], ins=3, outs=3,
                      body='static void F(const float *in, float *out) { Vector3 offset(in[0], in[1], in[2]);\n%s\n out[0] = offset.X; out[1] = offset.Y; out[2] = offset.Z; }',
                      gen='in[0] = uni(-60.0f, 60.0f); in[1] = uni(-60.0f, 60.0f); in[2] = uni(-5.0f, 5.0f);'))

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
    if a in ('-o', '-c', '-MF', '-MT', '-MQ', '-include'):
        i += 2
        continue
    if a in ('-MD', '-MMD', '-Winvalid-pch') or a.startswith('-Wsuggest'):
        i += 1
        continue
    flags.append(a)
    i += 1
cxx = argv[0]

parts = ['#include "WWMath/vector3.h"', '#include "Lib/VC6Expr.h"', '#include "Lib/VC6CrtMath.h"',
         '#include <math.h>', '#include <stdio.h>', '#include <string.h>', '#include <stdlib.h>',
         '// Coord3D, RGBColor, Real and Int: Lib/BaseType.h (through vector3.h); Sin and Cos: the shadowed Trig.cpp, linked in.',
         'struct Physics { Real mass; Real getMass() const { return mass; } };',
         'static unsigned int seed = 12345u; static unsigned int rnd() { seed = seed * 1664525u + 1013904223u; return seed; }',
         'static float uni(float lo, float hi) { return lo + (hi - lo) * (float)((rnd() >> 8) * (1.0 / 16777216.0)); }',
         'static unsigned int bits(float f) { unsigned int u; memcpy(&u, &f, 4); return u; }',
         'static float fl(unsigned int u) { float f; memcpy(&f, &u, 4); return f; }',
         'typedef void (*Fn)(const float *, float *);',
         'struct Site { const char *name; int ins, outs; Fn shadow, original; void (*gen)(float *); int intin; };']
table = []
count = 0
for site in SITES:
    for game in site['games']:
        original, shadow = find(site, game)
        label = '%s (%s)' % (site.get('key', site['name']), game)
        if not check(original is not None, label + ': a native shadow (shadows.txt)'):
            continue
        new, old = extract(shadow, site), extract(original, site)
        if not check(new is not None and old is not None, label + ': one anchor line in the shadow and in the original'):
            continue
        check(new != old, label + ': the shadow\'s text differs from the original\'s here')
        n = count
        count += 1
        parts.append('namespace s%d { %s }' % (n, site['body'].replace('F(', 'shadow(', 1) % new))
        parts.append('namespace o%d { %s }' % (n, site['body'].replace('F(', 'original(', 1) % old))
        parts.append('static void gen%d(float *in) { %s }' % (n, site['gen']))
        table.append((n, label, site))
parts.append('static const Site sites[] = {%s};' % ', '.join(
    '{"%s", %d, %d, s%d::shadow, o%d::original, gen%d, %d}' % (label, s['ins'], s['outs'], n, n, n, 1 if s.get('intin') else 0)
    for n, label, s in table))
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
			bool covered[8] = {false};
			for (int t = 0; t < 2000000; ++t)
			{
				float in[8], a[8], b[8];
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
			if (!found)
				printf("%s|none\n", s.name);
		}
		return 0;
	}
	// name|input bits: the shadow's and the original's results.
	char line[512];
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
			float in[8] = {0}, a[8], b[8];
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
    print(r.stderr[-4000:])
    sys.exit(1)

if search:
    print(subprocess.run([exe, '--search'], capture_output=True, text=True, check=True).stdout, end='')
    sys.exit(0)

query = []
for n, label, site in table:
    for ins, outs in PINS.get(site.get('key', site['name']), []):
        query.append('%s|%s' % (label, ','.join('0x%08x' % v for v in ins)))
r = subprocess.run([exe], input='\n'.join(query) + '\n', capture_output=True, text=True, check=True)
results = {}
for line in r.stdout.splitlines():
    label, shadow, original = line.split('|')
    results.setdefault(label, []).append(([int(v, 16) for v in shadow.split(',')], [int(v, 16) for v in original.split(',')]))
for n, label, site in table:
    pins = PINS.get(site.get('key', site['name']), [])
    got = results.get(label, [])
    if not check(len(pins) > 0 and len(got) == len(pins), label + ': %d pinned inputs run' % len(pins)):
        continue
    same = all(g[0] == p[1] for g, p in zip(got, pins))
    check(same, label + ': the shadow gives the pinned results')
    if not same:
        for (shadow, original), (ins, outs) in zip(got, pins):
            print('     in %s: shadow %s, pinned %s' % (','.join('0x%08x' % v for v in ins), ','.join('0x%08x' % v for v in shadow), ','.join('0x%08x' % v for v in outs)))
    check(any(g[1] != p[1] for g, p in zip(got, pins)), label + ': the original gives other results on these inputs')
    # Each result the patch can change must differ on some pinned input, so that reverting any one
    # of a patch's lines is seen (review of 44b). same_outs: results no input changes.
    for k in range(site['outs']):
        if k in site.get('same_outs', []):
            continue
        check(any(g[1][k] != p[1][k] for g, p in zip(got, pins)), label + ': the original gives another result %d on these inputs' % k)
print('FAILED' if failures else 'PASSED')
sys.exit(1 if failures else 0)
